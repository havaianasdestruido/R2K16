/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#pragma once

// Linux audio file decoding for the OpenAL Soft backend (Phase 15/16).
//
// Why this exists: OpenAL plays PCM buffers and decodes nothing.
// This is the decoder that fills that gap, per
// docs/linux-audio-decode.md:
// system libsndfile (>= 1.1.0; MP3 support only exists from 1.1.0 and
// 97 of the 99 shipped sounds in content/sounds/ are MP3, the other
// two in content/music/ are WAV). User audio reaches the same code by
// ContentId with no extension whitelist (App/util/Sound.cpp), so
// decoding sniffs the container from the bytes, exactly as FMOD did,
// and Ogg Vorbis/FLAC/Opus user content decodes too where the linked
// libsndfile was built with those formats.
//
// Two entry points because Sound::tryLoad has two shapes: a filename
// for files at/above MinSoundStreamSizeBytes (512000), and an
// in-memory string (FMOD_OPENMEMORY) for everything smaller, which is
// every shipped asset. decodeMemory() borrows the caller's buffer for
// the duration of the call only.
//
// Output is always interleaved signed 16-bit PCM, ready for
// OpenALBackend::Buffer::loadPcm(decoded.openALFormat(), decoded.data(),
// decoded.byteCount(), decoded.sampleRate). The callers are
// OpenALBackend::Buffer::decodeFile()/decodeMemory(), which the
// neutral SoundBackend implementation in OpenALBackend.cpp reaches
// from createSoundFromMemory()/createStreamFromFile() -- so this is
// on the live asset-load path, not a nucleus waiting for wiring.
// docs/linux-audio.md describes the whole chain and its limits.
//
// Error model, same as OpenALBackend: bool plus a human-readable error
// string. Unsupported/corrupt input, an MP3 on a libsndfile build
// without MP3 support, an empty file, too many channels and over-cap
// files all fail with the cause named and the output cleared. No
// operation returns silent/empty PCM pretending the file loaded.
//
// Limits, stated plainly (docs/linux-audio-decode.md has the long
// version): the whole-file entry points are capped by
// DecodeOptions::maxPcmBytes, checked while reading. Long files go
// through StreamReader below instead: the libsndfile handle stays
// alive and frames are decoded incrementally into queued OpenAL
// buffers (the streaming pump in OpenALBackend.cpp), so there is no
// PCM-size cap on that path, only the chunk the caller asks for.
// No resampling (OpenAL does it), no loop points or metadata (no
// caller reads them).

#include <cstddef>
#include <string>
#include <vector>

#include "OpenALBackend.h"

namespace RBX {
namespace Soundscape {
namespace AudioDecode {

// One decoded sound: interleaved signed 16-bit PCM.
struct DecodedPcm
{
    std::vector<short> samples; // interleaved by channel
    int channels;               // 1 (mono) or 2 (stereo) on success
    int sampleRate;             // Hz, as stored in the file

    DecodedPcm() : channels(0), sampleRate(0) {}

    void clear()
    {
        samples.clear();
        channels = 0;
        sampleRate = 0;
    }

    bool empty() const { return samples.empty() || channels <= 0; }
    long long frames() const
    {
        return channels > 0
            ? static_cast<long long>(samples.size()) / channels : 0;
    }
    std::size_t byteCount() const { return samples.size() * sizeof(short); }
    const void* data() const
    {
        return samples.empty() ? NULL : static_cast<const void*>(&samples[0]);
    }
    double durationSeconds() const
    {
        return sampleRate > 0
            ? static_cast<double>(frames()) / sampleRate : 0.0;
    }
    // The OpenALBackend format loadPcm() expects for this PCM. Only
    // meaningful on success (channels is 1 or 2 then; anything else
    // was rejected or downmixed during decoding).
    OpenALBackend::PcmFormat openALFormat() const
    {
        return channels == 2 ? OpenALBackend::PcmStereo16
                             : OpenALBackend::PcmMono16;
    }
};

struct DecodeOptions
{
    // Hard cap on decoded PCM size, enforced incrementally while
    // reading so a crafted header cannot force a giant allocation.
    // 256 MiB is roughly 25 minutes of stereo 44.1 kHz; shipped assets
    // decode to well under 1 MiB. Over-cap input is an error naming
    // StreamReader as the uncapped path, never a truncated
    // "success". The cap only guards this whole-file decode; the
    // streaming file path does not use DecodeOptions at all.
    std::size_t maxPcmBytes;
    // Average all channels into mono. Required to use a stereo (or
    // wider) asset as a 3D source, since OpenAL only spatialises
    // mono, and the only way files with >2 channels decode at all
    // (OpenAL core buffers are mono/stereo).
    bool downmixToMono;

    DecodeOptions()
        : maxPcmBytes(256u * 1024u * 1024u), downmixToMono(false) {}
};

// Decode a whole file / memory buffer into out. On failure out is
// cleared and error says why. A leading "<roblox" model file is
// rejected as "sound format invalid", mirroring Sound.cpp: both MP3
// and Ogg containers allow arbitrary data before a sync word, and
// libsndfile's parser skips leading garbage just like FMOD's did.
bool decodeFile(const char* path, DecodedPcm& out, std::string& error,
                const DecodeOptions& options = DecodeOptions());
bool decodeMemory(const void* data, std::size_t size, DecodedPcm& out,
                  std::string& error,
                  const DecodeOptions& options = DecodeOptions());

// Incremental file decoder for the streaming pump: the libsndfile
// handle stays open and the caller pulls bounded chunks of
// interleaved signed 16-bit PCM, so a file of any length streams in
// constant memory. One reader per playing channel -- the asset
// (SoundBackend::Buffer) is shareable, a decode position is not.
//
// Same error model and same container sniffing as decodeFile(),
// including the "<roblox" rejection, the no-MP3-support message and
// the >2-channel error whose text carries the "downmixToMono" hint
// callers retry on. downmixToMono averages all channels into one,
// exactly as the whole-file path does.
//
// totalFrames() is -1 when the container does not report a frame
// count and the file is not seekable enough to measure it; playback
// still works then, only length reporting does not. A known total
// of 0 is an empty file: openFile() succeeds and the first
// readFrames() reports EOF, so the caller decides whether empty is
// a load failure (the streaming buffer creation does).
//
// seekFrame() is honest about formats that cannot seek: it fails
// with the cause named and leaves the read position where it was
// (restoring it if the failed seek moved it; if even that fails the
// reader closes itself rather than decoding from an unknown
// position). rewind() is seekFrame(0) plus, for non-seekable
// formats, closing and reopening the file -- which is what makes
// looping work even then. There is deliberately no
// decode-and-discard seek: seeking near the end of a huge
// non-seekable file would burn decode time proportional to the
// offset, so that case is a clear error instead.
//
// In a build without RBX_AUDIO_DECODE_SNDFILE (only possible
// outside the CMake wiring, which defines it whenever the OpenAL
// backend is selected) openFile() fails loudly naming the missing
// define; the class is always linkable so callers need no #if.
class StreamReader
{
public:
    StreamReader();
    ~StreamReader();

    bool openFile(const char* path, bool downmixToMono,
                  std::string& error);
    void close();
    bool isOpen() const { return file_ != NULL; }

    int channels() const { return outChannels_; } // 1 or 2 if open
    int sampleRate() const { return sampleRate_; } // Hz, 0 if closed
    long long totalFrames() const { return totalFrames_; } // -1 ?
    bool seekable() const { return seekable_; }
    // Frame the next readFrames() will return first.
    long long positionFrame() const { return positionFrame_; }
    bool atEof() const { return eof_; }
    OpenALBackend::PcmFormat openALFormat() const
    {
        return outChannels_ == 2 ? OpenALBackend::PcmStereo16
                                 : OpenALBackend::PcmMono16;
    }

    // Reads up to maxFrames frames into out (interleaved,
    // channels() samples per frame; out must hold
    // maxFrames * channels() shorts). Returns frames read, 0 at
    // clean EOF, -1 on decode error with error set. A short return
    // is EOF, not an error. positionFrame() advances by the frames
    // actually read, including before a mid-call error.
    long long readFrames(short* out, long long maxFrames,
                         std::string& error);
    bool seekFrame(long long frame, std::string& error);
    bool rewind(std::string& error);

private:
    StreamReader(const StreamReader&);
    StreamReader& operator=(const StreamReader&);

    void* file_; // SNDFILE*, void* so this header needs no sndfile.h
    std::string path_;
    std::vector<short> scratch_; // downmix staging, bounded chunk
    int inChannels_;
    int outChannels_;
    int sampleRate_;
    long long totalFrames_;
    long long positionFrame_;
    bool seekable_;
    bool downmixToMono_;
    bool eof_;
};

// Runtime truth about the linked libsndfile, for diagnostics and for
// the Phase 19/83 packaging checks: MP3 is a build-time option of
// libsndfile even in >= 1.1.0, so the version alone does not prove
// the 97 shipped MP3s will decode. libsndfileSupportsMp3() enumerates
// the library's major formats instead of guessing from the version.
bool libsndfileSupportsMp3();
std::string libsndfileVersion();

} // namespace AudioDecode
} // namespace Soundscape
} // namespace RBX
