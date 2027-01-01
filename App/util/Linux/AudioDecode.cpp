/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */

// Linux audio decoding via system libsndfile (Phase 15/16). See
// AudioDecode.h for the contract and docs/linux-audio-decode.md for
// the decision (MP3 inventory, >= 1.1.0 floor, alternatives rejected).
//
// The decoder is compiled only in a Linux build with it enabled by
// cmake/Modules/SndFile.cmake, the same guard pattern as
// OpenALBackend.cpp: other platforms keep FMOD decoding and never
// see libsndfile. A Linux build without the define gets only the
// loud-failure StreamReader stub at the bottom.

#if defined(RBX_LINUX) && defined(RBX_AUDIO_DECODE_SNDFILE)

#include "AudioDecode.h"

#include <sndfile.h>

#include <cctype>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace RBX {
namespace Soundscape {
namespace AudioDecode {
namespace {

// RAII close: every exit path after a successful open must release the
// libsndfile handle, including the error paths below.
struct SndFileHandle
{
    SNDFILE* file;
    explicit SndFileHandle(SNDFILE* f) : file(f) {}
    ~SndFileHandle() { if (file) sf_close(file); }
private:
    SndFileHandle(const SndFileHandle&);
    SndFileHandle& operator=(const SndFileHandle&);
};

bool fail(DecodedPcm& out, std::string& error, const std::string& message)
{
    out.clear();
    error = message;
    return false;
}

// Sound.cpp's guard, replicated: "both ogg and mp3 containers allow
// mostly arbitrary data before a sync word. People were uploading
// audio as a model/plugin." libsndfile's MP3 parser skips leading
// garbage the same way FMOD's did, so the check belongs here too, not
// only in the FMOD path. Error text matches the engine's.
bool startsWithModelHeader(const unsigned char* data, std::size_t size)
{
    return size >= 7 && std::memcmp(data, "<roblox", 7) == 0;
}

bool fileStartsWithModelHeader(const char* path)
{
    std::FILE* f = std::fopen(path, "rb");
    if (!f)
        return false; // sf_open below reports the real open error
    unsigned char buf[7];
    const std::size_t got = std::fread(buf, 1, sizeof(buf), f);
    std::fclose(f);
    return startsWithModelHeader(buf, got);
}

std::string lowerExtension(const char* path)
{
    if (!path)
        return std::string();
    const char* dot = std::strrchr(path, '.');
    const char* slash = std::strrchr(path, '/');
    if (!dot || (slash && dot < slash))
        return std::string();
    std::string ext;
    for (const char* p = dot + 1; *p; ++p)
        ext += static_cast<char>(std::tolower(static_cast<unsigned char>(*p)));
    return ext;
}

// MP3 sniff for the memory path, where there is no filename to hint
// from: an ID3v2 tag, or an MPEG audio frame sync (0xFF, then the top
// three bits of the next byte set, layer bits non-zero). Only used to
// pick the error message, never to accept/reject input -- libsndfile
// already decided that.
bool looksLikeMp3(const unsigned char* data, std::size_t size)
{
    if (size >= 3 && std::memcmp(data, "ID3", 3) == 0)
        return true;
    return size >= 2 && data[0] == 0xFF && (data[1] & 0xE0) == 0xE0
        && (data[1] & 0x06) != 0;
}

std::string openError(const std::string& what, bool mp3Hint)
{
    std::ostringstream oss;
    oss << "AudioDecode: cannot decode " << what << ": "
        << sf_strerror(NULL);
    if (mp3Hint && !libsndfileSupportsMp3())
    {
        // The one failure mode that must not read as "corrupt file":
        // this libsndfile build cannot decode MP3 at all (pre-1.1.0,
        // or >= 1.1.0 built without its MP3 option), and MP3 is 97
        // of the 99 shipped sounds.
        oss << " (this libsndfile build, " << libsndfileVersion()
            << ", has no MP3 support; MP3 decoding requires libsndfile "
               ">= 1.1.0 built with MP3 enabled -- see "
               "docs/linux-audio-decode.md)";
    }
    else
    {
        oss << " (unsupported or corrupt audio format; this decoder "
               "handles whatever the linked libsndfile was built "
               "with, normally WAV/MP3/FLAC/Ogg Vorbis/Opus)";
    }
    return oss.str();
}

// Stream-parameter validation shared by the whole-file read loop
// and StreamReader::openFile, so both reject the same inputs with
// the same messages (including the "downmixToMono" hint callers
// retry on for >2-channel assets).
bool validateInfo(const SF_INFO& info, const std::string& what,
                  bool downmixToMono, std::string& error)
{
    if (info.samplerate <= 0 || info.channels <= 0)
    {
        std::ostringstream oss;
        oss << "AudioDecode: " << what << " reports invalid stream "
            << "parameters (sampleRate=" << info.samplerate
            << ", channels=" << info.channels << ")";
        error = oss.str();
        return false;
    }
    if (info.channels > 2 && !downmixToMono)
    {
        std::ostringstream oss;
        oss << "AudioDecode: " << what << " has " << info.channels
            << " channels; OpenAL core buffers are mono/stereo. "
               "Decode with downmixToMono to average it to mono.";
        error = oss.str();
        return false;
    }
    return true;
}

// Shared read loop for both entry points, once libsndfile has the
// input open and sniffed. Reads in bounded chunks so the size cap is
// enforced while decoding, not after a giant allocation.
bool readAll(SNDFILE* file, const SF_INFO& info, const std::string& what,
             DecodedPcm& out, std::string& error,
             const DecodeOptions& options)
{
    if (!validateInfo(info, what, options.downmixToMono, error))
    {
        out.clear();
        return false;
    }

    const int outChannels = options.downmixToMono ? 1 : info.channels;
    const sf_count_t chunkFrames = 8192;
    std::vector<short> chunk(
        static_cast<std::size_t>(chunkFrames) * info.channels);

    out.clear();
    out.channels = outChannels;
    out.sampleRate = info.samplerate;
    // Reserve from the header frame count when it is sane and under
    // the cap; MP3 headers can lie or report 0, so this is only a
    // hint and the cap check in the loop is the real bound.
    if (info.frames > 0)
    {
        const std::size_t hinted = static_cast<std::size_t>(info.frames)
            * static_cast<std::size_t>(outChannels) * sizeof(short);
        if (hinted <= options.maxPcmBytes)
            out.samples.reserve(hinted / sizeof(short));
    }

    for (;;)
    {
        const sf_count_t got =
            sf_readf_short(file, &chunk[0], chunkFrames);
        if (got < 0 || (got == 0 && sf_error(file) != SF_ERR_NO_ERROR))
        {
            return fail(out, error,
                        "AudioDecode: error while decoding " + what
                            + ": " + sf_strerror(file));
        }
        if (got == 0)
            break; // clean EOF

        const std::size_t addSamples =
            static_cast<std::size_t>(got) * outChannels;
        if ((out.samples.size() + addSamples) * sizeof(short)
            > options.maxPcmBytes)
        {
            std::ostringstream oss;
            oss << "AudioDecode: " << what << " decodes to more than "
                << options.maxPcmBytes << " bytes of PCM, over the "
                << "whole-file in-memory decode cap; use "
                   "AudioDecode::StreamReader for uncapped "
                   "incremental decode (docs/linux-audio.md)";
            return fail(out, error, oss.str());
        }

        if (!options.downmixToMono)
        {
            out.samples.insert(out.samples.end(), chunk.begin(),
                               chunk.begin() + addSamples);
        }
        else
        {
            for (sf_count_t frame = 0; frame < got; ++frame)
            {
                int sum = 0;
                for (int ch = 0; ch < info.channels; ++ch)
                    sum += chunk[static_cast<std::size_t>(frame)
                                     * info.channels + ch];
                // Average, not sum: summing stereo would clip on
                // every loud passage. Integer division truncates
                // toward zero, inaudible at 16-bit.
                out.samples.push_back(
                    static_cast<short>(sum / info.channels));
            }
        }
        if (got < chunkFrames)
        {
            if (sf_error(file) != SF_ERR_NO_ERROR)
            {
                return fail(out, error,
                            "AudioDecode: error while decoding " + what
                                + ": " + sf_strerror(file));
            }
            break;
        }
    }

    if (out.samples.empty())
    {
        return fail(out, error,
                    "AudioDecode: " + what
                        + " contains no audio frames");
    }
    error.clear();
    return true;
}

// Virtual IO over the caller's memory buffer, for decodeMemory().
// libsndfile seeks while sniffing containers, so this is a real
// seekable reader, not a stream shim; writes are refused (read-only).
struct MemoryReader
{
    const unsigned char* data;
    sf_count_t size;
    sf_count_t pos;
};

sf_count_t memoryGetFilelen(void* userData)
{
    return static_cast<MemoryReader*>(userData)->size;
}

sf_count_t memorySeek(sf_count_t offset, int whence, void* userData)
{
    MemoryReader* reader = static_cast<MemoryReader*>(userData);
    sf_count_t next = reader->pos;
    if (whence == SEEK_SET)
        next = offset;
    else if (whence == SEEK_CUR)
        next = reader->pos + offset;
    else if (whence == SEEK_END)
        next = reader->size + offset;
    if (next < 0)
        next = 0;
    if (next > reader->size)
        next = reader->size;
    reader->pos = next;
    return reader->pos;
}

sf_count_t memoryRead(void* ptr, sf_count_t count, void* userData)
{
    MemoryReader* reader = static_cast<MemoryReader*>(userData);
    const sf_count_t available = reader->size - reader->pos;
    if (count > available)
        count = available;
    if (count <= 0)
        return 0;
    std::memcpy(ptr, reader->data + reader->pos,
                static_cast<std::size_t>(count));
    reader->pos += count;
    return count;
}

sf_count_t memoryWrite(const void*, sf_count_t, void*)
{
    return 0; // read-only; libsndfile only writes in SFM_WRITE mode
}

sf_count_t memoryTell(void* userData)
{
    return static_cast<MemoryReader*>(userData)->pos;
}

} // namespace

bool decodeFile(const char* path, DecodedPcm& out, std::string& error,
                const DecodeOptions& options)
{
    out.clear();
    if (!path || !*path)
        return fail(out, error, "AudioDecode: empty file path");
    if (fileStartsWithModelHeader(path))
    {
        return fail(out, error,
                    std::string("AudioDecode: sound format invalid: ")
                        + path + " is a Roblox model file, not audio");
    }

    SF_INFO info;
    std::memset(&info, 0, sizeof(info));
    SndFileHandle handle(sf_open(path, SFM_READ, &info));
    if (!handle.file)
        return fail(out, error,
                    openError(path, lowerExtension(path) == "mp3"));
    return readAll(handle.file, info, path, out, error, options);
}

bool decodeMemory(const void* data, std::size_t size, DecodedPcm& out,
                  std::string& error, const DecodeOptions& options)
{
    out.clear();
    if (!data || size == 0)
        return fail(out, error, "AudioDecode: empty memory buffer");
    const unsigned char* bytes = static_cast<const unsigned char*>(data);
    if (startsWithModelHeader(bytes, size))
    {
        return fail(out, error,
                    "AudioDecode: sound format invalid: memory buffer "
                    "is a Roblox model file, not audio");
    }

    MemoryReader reader;
    reader.data = bytes;
    reader.size = static_cast<sf_count_t>(size);
    reader.pos = 0;

    SF_VIRTUAL_IO vio;
    std::memset(&vio, 0, sizeof(vio));
    vio.get_filelen = &memoryGetFilelen;
    vio.seek = &memorySeek;
    vio.read = &memoryRead;
    vio.write = &memoryWrite;
    vio.tell = &memoryTell;

    SF_INFO info;
    std::memset(&info, 0, sizeof(info));
    SndFileHandle handle(sf_open_virtual(&vio, SFM_READ, &info, &reader));
    if (!handle.file)
    {
        std::ostringstream oss;
        oss << "memory buffer (" << size << " bytes)";
        return fail(out, error,
                    openError(oss.str(), looksLikeMp3(bytes, size)));
    }
    std::ostringstream what;
    what << "memory buffer (" << size << " bytes)";
    return readAll(handle.file, info, what.str(), out, error, options);
}

// ------------------------------------------------------------ StreamReader

StreamReader::StreamReader()
    : file_(NULL), inChannels_(0), outChannels_(0), sampleRate_(0),
      totalFrames_(-1), positionFrame_(0), seekable_(false),
      downmixToMono_(false), eof_(false)
{
}

StreamReader::~StreamReader()
{
    close();
}

void StreamReader::close()
{
    if (file_)
    {
        sf_close(static_cast<SNDFILE*>(file_));
        file_ = NULL;
    }
    inChannels_ = 0;
    outChannels_ = 0;
    sampleRate_ = 0;
    totalFrames_ = -1;
    positionFrame_ = 0;
    seekable_ = false;
    eof_ = false;
    // path_/downmixToMono_ survive close() so rewind() can reopen a
    // non-seekable file; openFile() overwrites both.
}

bool StreamReader::openFile(const char* path, bool downmixToMono,
                            std::string& error)
{
    close();
    if (!path || !*path)
    {
        error = "AudioDecode::StreamReader: empty file path";
        return false;
    }
    if (fileStartsWithModelHeader(path))
    {
        error = std::string("AudioDecode: sound format invalid: ")
            + path + " is a Roblox model file, not audio";
        return false;
    }

    SF_INFO info;
    std::memset(&info, 0, sizeof(info));
    SNDFILE* file = sf_open(path, SFM_READ, &info);
    if (!file)
    {
        error = openError(path, lowerExtension(path) == "mp3");
        return false;
    }
    if (!validateInfo(info, path, downmixToMono, error))
    {
        sf_close(file);
        return false;
    }

    // Frame count: the header's when it reports one. Some
    // containers (MP3 with a lying/absent Xing header) report 0 for
    // a non-empty file, so measure by seeking to the end when the
    // format allows it, then seek back. If neither works the total
    // stays unknown (-1) and only length reporting is lost.
    long long totalFrames = info.frames > 0
        ? static_cast<long long>(info.frames) : -1;
    if (totalFrames < 0 && info.seekable)
    {
        const sf_count_t end = sf_seek(file, 0, SEEK_END);
        if (end >= 0)
        {
            if (sf_seek(file, 0, SEEK_SET) != 0)
            {
                error = std::string("AudioDecode::StreamReader: ")
                    + path + ": measured length by seeking to the "
                    "end but could not seek back to the start: "
                    + sf_strerror(file);
                sf_close(file);
                return false;
            }
            totalFrames = static_cast<long long>(end);
        }
        // end < 0: seekable in name only; total stays unknown and
        // the read position is still the start (a failed seek to
        // SEEK_END does not consume audio). seekFrame() will fail
        // loudly if a caller actually tries to seek.
    }
    // Header 0 + non-seekable stays unknown (-1), not empty: the
    // two are indistinguishable here, and guessing "empty" would
    // reject a valid stream whose container simply does not
    // report a count. Callers that must reject empty input read a
    // proof chunk (openStream does); a measured total of exactly
    // 0 above is a genuinely empty file.

    file_ = file;
    path_ = path;
    inChannels_ = info.channels;
    outChannels_ = downmixToMono ? 1 : info.channels;
    sampleRate_ = info.samplerate;
    totalFrames_ = totalFrames;
    positionFrame_ = 0;
    seekable_ = info.seekable != 0;
    downmixToMono_ = downmixToMono;
    eof_ = totalFrames_ == 0;
    error.clear();
    return true;
}

long long StreamReader::readFrames(short* out, long long maxFrames,
                                   std::string& error)
{
    if (!file_)
    {
        error = "AudioDecode::StreamReader::readFrames: not open";
        return -1;
    }
    if (!out || maxFrames <= 0)
    {
        error = "AudioDecode::StreamReader::readFrames: empty output "
                "request";
        return -1;
    }
    if (eof_)
    {
        error.clear();
        return 0;
    }

    SNDFILE* file = static_cast<SNDFILE*>(file_);
    // Bounded staging chunk, same size as the whole-file loop, so a
    // caller asking for a huge chunk cannot force a huge scratch
    // allocation on the downmix path.
    const long long chunkFrames = 8192;
    long long done = 0;
    while (done < maxFrames)
    {
        const long long want = maxFrames - done < chunkFrames
            ? maxFrames - done : chunkFrames;
        short* dest = out + done * outChannels_;
        sf_count_t got;
        if (!downmixToMono_)
        {
            got = sf_readf_short(file, dest,
                                 static_cast<sf_count_t>(want));
        }
        else
        {
            const std::size_t need =
                static_cast<std::size_t>(want) * inChannels_;
            if (scratch_.size() < need)
                scratch_.resize(need);
            got = sf_readf_short(file, &scratch_[0],
                                 static_cast<sf_count_t>(want));
            for (sf_count_t frame = 0; frame < got; ++frame)
            {
                int sum = 0;
                for (int ch = 0; ch < inChannels_; ++ch)
                    sum += scratch_[static_cast<std::size_t>(frame)
                                        * inChannels_ + ch];
                dest[frame] = static_cast<short>(sum / inChannels_);
            }
        }
        if (got < 0 || (got == 0 && sf_error(file) != SF_ERR_NO_ERROR))
        {
            positionFrame_ += done;
            error = "AudioDecode::StreamReader: error while "
                    "decoding " + path_ + ": " + sf_strerror(file);
            return -1;
        }
        done += got;
        if (got < want)
        {
            if (sf_error(file) != SF_ERR_NO_ERROR)
            {
                positionFrame_ += done;
                error = "AudioDecode::StreamReader: error while "
                        "decoding " + path_ + ": "
                        + sf_strerror(file);
                return -1;
            }
            eof_ = true; // clean short read is EOF
            // The EOF position is the true total when we got here
            // by reading: record it so length/loop math stops
            // depending on a header that may have lied. Only when
            // the total was unknown -- a header total larger than
            // what decoded is a truncated file, and rewriting the
            // length would hide that from lengthMs callers.
            if (totalFrames_ < 0)
                totalFrames_ = positionFrame_ + done;
            break;
        }
    }
    positionFrame_ += done;
    // Deliberately no "position reached the header total, so EOF":
    // a header frame count can underestimate (MP3 estimates), and
    // trusting it here would truncate real audio. EOF is only the
    // short/zero read above.
    error.clear();
    return done;
}

bool StreamReader::seekFrame(long long frame, std::string& error)
{
    if (!file_)
    {
        error = "AudioDecode::StreamReader::seekFrame: not open";
        return false;
    }
    if (frame < 0)
    {
        error = "AudioDecode::StreamReader::seekFrame: negative "
                "frame";
        return false;
    }
    if (frame == positionFrame_ && !eof_)
    {
        error.clear();
        return true;
    }
    SNDFILE* file = static_cast<SNDFILE*>(file_);
    const sf_count_t landed =
        sf_seek(file, static_cast<sf_count_t>(frame), SEEK_SET);
    if (landed < 0)
    {
        // Leave the reader where it was: a failed seek must not
        // silently change what plays next. If restoring also
        // fails, close rather than decode from an unknown spot.
        const std::string cause = sf_strerror(file);
        if (sf_seek(file, static_cast<sf_count_t>(positionFrame_),
                    SEEK_SET) < 0)
        {
            close();
            error = "AudioDecode::StreamReader: seek in " + path_
                + " failed (" + cause + ") and the previous "
                  "position could not be restored; reader closed";
            return false;
        }
        std::ostringstream oss;
        oss << "AudioDecode::StreamReader: cannot seek to frame "
            << frame << " in " << path_ << ": " << cause
            << (seekable_ ? "" : " (format is not seekable)");
        error = oss.str();
        return false;
    }
    positionFrame_ = static_cast<long long>(landed);
    eof_ = false; // next read decides; header totals can lie low
    error.clear();
    return true;
}

bool StreamReader::rewind(std::string& error)
{
    if (file_ && seekFrame(0, error))
        return true;
    if (path_.empty())
    {
        if (error.empty())
            error = "AudioDecode::StreamReader::rewind: not open";
        return false;
    }
    // Non-seekable format (or a seek that failed): reopening the
    // file is a real rewind, not a fake. This is the loop path for
    // formats libsndfile cannot seek in.
    const std::string path = path_;
    const bool downmix = downmixToMono_;
    return openFile(path.c_str(), downmix, error);
}

bool libsndfileSupportsMp3()
{
    // Enumerate the linked library's format subtypes. This is the
    // only honest probe: MP3 arrived in libsndfile 1.1.0 and stays a
    // build-time option after that, so neither the version string nor
    // the header this was compiled against proves runtime support.
    // Subtypes, not major formats: the MPEG major format's extension
    // is "m1a", while "mp3" is the MPEG Layer III subtype.
    int count = 0;
    sf_command(NULL, SFC_GET_FORMAT_SUBTYPE_COUNT, &count, sizeof(count));
    for (int i = 0; i < count; ++i)
    {
        SF_FORMAT_INFO formatInfo;
        std::memset(&formatInfo, 0, sizeof(formatInfo));
        formatInfo.format = i;
        sf_command(NULL, SFC_GET_FORMAT_SUBTYPE, &formatInfo,
                   sizeof(formatInfo));
        if (formatInfo.extension
            && std::strcmp(formatInfo.extension, "mp3") == 0)
            return true;
    }
    return false;
}

std::string libsndfileVersion()
{
    const char* version = sf_version_string();
    return version ? version : "unknown libsndfile version";
}

} // namespace AudioDecode
} // namespace Soundscape
} // namespace RBX

#elif defined(RBX_LINUX)

// No decoder in this build. cmake/Modules/SndFile.cmake defines
// RBX_AUDIO_DECODE_SNDFILE whenever the OpenAL backend is selected
// and fails configure without libsndfile, so this branch is only
// reachable when the translation unit is built outside that wiring.
// StreamReader stays linkable and fails loudly naming the missing
// define, instead of the streaming path failing to link or, worse,
// pretending to stream silence. The whole-file entry points keep
// their existing behaviour (no symbols; OpenALBackend only calls
// them under the define).

#include "AudioDecode.h"

namespace RBX {
namespace Soundscape {
namespace AudioDecode {

StreamReader::StreamReader()
    : file_(NULL), inChannels_(0), outChannels_(0), sampleRate_(0),
      totalFrames_(-1), positionFrame_(0), seekable_(false),
      downmixToMono_(false), eof_(false)
{
}

StreamReader::~StreamReader() {}

void StreamReader::close() { file_ = NULL; }

bool StreamReader::openFile(const char* path, bool,
                            std::string& error)
{
    error = std::string("AudioDecode::StreamReader: built without "
                        "RBX_AUDIO_DECODE_SNDFILE (no libsndfile "
                        "decoder); cannot stream ")
        + (path ? path : "(null)");
    return false;
}

long long StreamReader::readFrames(short*, long long,
                                   std::string& error)
{
    error = "AudioDecode::StreamReader::readFrames: built without "
            "RBX_AUDIO_DECODE_SNDFILE (no libsndfile decoder)";
    return -1;
}

bool StreamReader::seekFrame(long long, std::string& error)
{
    error = "AudioDecode::StreamReader::seekFrame: built without "
            "RBX_AUDIO_DECODE_SNDFILE (no libsndfile decoder)";
    return false;
}

bool StreamReader::rewind(std::string& error)
{
    error = "AudioDecode::StreamReader::rewind: built without "
            "RBX_AUDIO_DECODE_SNDFILE (no libsndfile decoder)";
    return false;
}

} // namespace AudioDecode
} // namespace Soundscape
} // namespace RBX

#endif // defined(RBX_LINUX) && defined(RBX_AUDIO_DECODE_SNDFILE)
