/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */

// Linux OpenAL Soft backend core plus the Phase 16 implementation of
// the neutral SoundBackend interface on top of it; see
// OpenALBackend.h for scope and for what is deliberately not
// implemented (EFX effects). Asset decoding is wired through
// AudioDecode (system libsndfile): whole-buffer into
// Buffer::loadPcm() for the memory path, and a queued-buffer
// streaming pump (StreamReader per channel, refilled from
// System::update) for the file path.
// Compiled only on Linux: the
// CMakeLists.txt in
// this directory creates the SoundOpenAL OBJECT library under
// RBX_LINUX, and the guard below keeps the translation unit empty if
// it is ever globbed into a non-Linux build by mistake.

#if defined(RBX_LINUX) && defined(RBX_AUDIO_OPENAL)

#include "OpenALBackend.h"
#include "Util/SoundBackend.h"
// Unconditional: AudioDecode.h needs no libsndfile headers, and
// StreamReader is linkable (loud-failure stub) even in a build
// without RBX_AUDIO_DECODE_SNDFILE. Only the whole-file
// decodeFile/decodeMemory symbols are define-gated, and their
// callers below stay gated with them.
#include "AudioDecode.h"

#include <AL/al.h>
#include <AL/alc.h>

#include <cmath>
#include <cstring>
#include <deque>
#include <set>
#include <sstream>
#include <vector>

namespace RBX {
namespace Soundscape {
namespace OpenALBackend {

namespace {

std::string alErrorString(ALenum error)
{
    const char* text = alGetString(error);
    std::ostringstream ss;
    ss << "OpenAL error 0x" << std::hex << error;
    if (text)
        ss << " (" << text << ")";
    return ss.str();
}

bool checkAl(const char* operation, std::string& lastError)
{
    const ALenum error = alGetError();
    if (error == AL_NO_ERROR)
        return true;
    lastError = std::string(operation) + ": " + alErrorString(error);
    return false;
}

ALenum toAlFormat(PcmFormat format, int& bytesPerFrame)
{
    switch (format)
    {
    case PcmMono8:    bytesPerFrame = 1; return AL_FORMAT_MONO8;
    case PcmMono16:   bytesPerFrame = 2; return AL_FORMAT_MONO16;
    case PcmStereo8:  bytesPerFrame = 2; return AL_FORMAT_STEREO8;
    case PcmStereo16: bytesPerFrame = 4; return AL_FORMAT_STEREO16;
    }
    bytesPerFrame = 0;
    return AL_NONE;
}

#if defined(RBX_AUDIO_DECODE_SNDFILE)
// decode -> loadPcm, shared by Buffer::decodeFile/decodeMemory.
// Exactly one of path/data is used, selected by fromMemory. A
// >2-channel asset decoded without downmix is retried once averaged
// to mono: OpenAL core buffers are mono/stereo, and the alternative
// is failing a load FMOD would have played. The retry is gated on
// AudioDecode's own downmix hint in the error text so corrupt or
// over-cap input is not decoded twice just to fail again.
bool decodeAndLoad(Buffer& buffer, bool fromMemory, const char* path,
                   const void* data, std::size_t size,
                   bool downmixToMono, std::string& lastError)
{
    AudioDecode::DecodeOptions options;
    options.downmixToMono = downmixToMono;
    AudioDecode::DecodedPcm decoded;
    std::string error;
    bool ok = fromMemory
        ? AudioDecode::decodeMemory(data, size, decoded, error, options)
        : AudioDecode::decodeFile(path, decoded, error, options);
    if (!ok && !downmixToMono &&
        error.find("downmixToMono") != std::string::npos)
    {
        options.downmixToMono = true;
        ok = fromMemory
            ? AudioDecode::decodeMemory(data, size, decoded, error,
                                        options)
            : AudioDecode::decodeFile(path, decoded, error, options);
    }
    if (!ok)
    {
        lastError = error;
        return false;
    }
    if (!buffer.loadPcm(decoded.openALFormat(), decoded.data(),
                        decoded.byteCount(), decoded.sampleRate))
    {
        lastError = buffer.lastError();
        return false;
    }
    lastError.clear();
    return true;
}
#endif // RBX_AUDIO_DECODE_SNDFILE

} // namespace

// ---------------------------------------------------------------- Device

Device::Device()
    : device_(NULL), context_(NULL), distanceFactor_(1.0f), rolloffScale_(1.0f)
{
}

Device::~Device()
{
    close();
}

bool Device::fail(const char* operation)
{
    ALCdevice* device = static_cast<ALCdevice*>(device_);
    const ALCenum error = alcGetError(device);
    std::ostringstream ss;
    ss << operation << ": OpenAL context error 0x" << std::hex << error;
    if (device)
    {
        const char* text = alcGetString(device, error);
        if (text)
            ss << " (" << text << ")";
    }
    lastError_ = ss.str();
    return false;
}

bool Device::open(const char* deviceName)
{
    if (device_)
    {
        lastError_ = "Device::open: already open";
        return false;
    }
    ALCdevice* device = alcOpenDevice(deviceName);
    if (!device)
    {
        // No device handle to query an error from; name the likely
        // causes instead of returning a bare failure.
        lastError_ = "alcOpenDevice failed: no playback device available "
                     "(check PipeWire/PulseAudio/ALSA, or ALSOFT_DRIVERS)";
        return false;
    }
    ALCcontext* context = alcCreateContext(device, NULL);
    if (!context)
    {
        device_ = device;
        fail("alcCreateContext");
        alcCloseDevice(device);
        device_ = NULL;
        return false;
    }
    if (!alcMakeContextCurrent(context))
    {
        device_ = device;
        fail("alcMakeContextCurrent");
        alcDestroyContext(context);
        alcCloseDevice(device);
        device_ = NULL;
        return false;
    }
    device_ = device;
    context_ = context;
    // Match the engine's expectations: inverse-distance attenuation is
    // SoundChannel's default RollOffMode, and clamped so maxDistance
    // actually caps audibility instead of only shaping the curve.
    alDistanceModel(AL_INVERSE_DISTANCE_CLAMPED);
    if (!checkAl("alDistanceModel", lastError_))
    {
        close();
        return false;
    }
    lastError_.clear();
    return true;
}

void Device::close()
{
    if (context_)
    {
        alcMakeContextCurrent(NULL);
        alcDestroyContext(static_cast<ALCcontext*>(context_));
        context_ = NULL;
    }
    if (device_)
    {
        alcCloseDevice(static_cast<ALCdevice*>(device_));
        device_ = NULL;
    }
}

bool Device::setMasterGain(float gain)
{
    if (!context_)
    {
        lastError_ = "Device::setMasterGain: device not open";
        return false;
    }
    if (gain < 0.0f)
        gain = 0.0f;
    alListenerf(AL_GAIN, gain);
    return checkAl("alListenerf(AL_GAIN)", lastError_);
}

float Device::masterGain() const
{
    if (!context_)
        return 0.0f;
    ALfloat gain = 0.0f;
    alGetListenerf(AL_GAIN, &gain);
    return gain;
}

bool Device::setListenerPosition(const Vec3& position)
{
    if (!context_)
    {
        lastError_ = "Device::setListenerPosition: device not open";
        return false;
    }
    alListener3f(AL_POSITION, position.x, position.y, position.z);
    return checkAl("alListener3f(AL_POSITION)", lastError_);
}

bool Device::setListenerVelocity(const Vec3& velocity)
{
    if (!context_)
    {
        lastError_ = "Device::setListenerVelocity: device not open";
        return false;
    }
    alListener3f(AL_VELOCITY, velocity.x, velocity.y, velocity.z);
    return checkAl("alListener3f(AL_VELOCITY)", lastError_);
}

bool Device::setListenerOrientation(const Vec3& forward, const Vec3& up)
{
    if (!context_)
    {
        lastError_ = "Device::setListenerOrientation: device not open";
        return false;
    }
    const float forwardLength =
        std::sqrt(forward.x * forward.x + forward.y * forward.y +
                  forward.z * forward.z);
    if (forwardLength <= 0.0f)
    {
        lastError_ = "Device::setListenerOrientation: zero forward vector";
        return false;
    }
    const ALfloat orientation[6] = { forward.x, forward.y, forward.z,
                                     up.x, up.y, up.z };
    alListenerfv(AL_ORIENTATION, orientation);
    return checkAl("alListenerfv(AL_ORIENTATION)", lastError_);
}

bool Device::setDopplerFactor(float factor)
{
    if (!context_)
    {
        lastError_ = "Device::setDopplerFactor: device not open";
        return false;
    }
    if (factor < 0.0f)
        factor = 0.0f;
    alDopplerFactor(factor);
    return checkAl("alDopplerFactor", lastError_);
}

int Device::sampleRate() const
{
    if (!device_)
        return 0;
    ALCint rate = 0;
    alcGetIntegerv(static_cast<ALCdevice*>(device_), ALC_FREQUENCY, 1, &rate);
    return rate;
}

std::string Device::deviceName() const
{
    if (!device_)
        return std::string();
    const ALCchar* name = alcGetString(
        static_cast<ALCdevice*>(device_), ALC_DEVICE_SPECIFIER);
    return name ? std::string(name) : std::string();
}

bool Device::setSpeedOfSound(float unitsPerSecond)
{
    if (!context_)
    {
        lastError_ = "Device::setSpeedOfSound: device not open";
        return false;
    }
    if (unitsPerSecond <= 0.0f)
    {
        lastError_ = "Device::setSpeedOfSound: speed must be positive";
        return false;
    }
    alSpeedOfSound(unitsPerSecond);
    return checkAl("alSpeedOfSound", lastError_);
}

// ---------------------------------------------------------------- Buffer

Buffer::Buffer() : buffer_(0), durationSeconds_(0.0), sampleRate_(0)
{
}

Buffer::~Buffer()
{
    release();
}

bool Buffer::loadPcm(PcmFormat format, const void* data,
                     std::size_t byteCount, int sampleRate)
{
    if (!data || byteCount == 0 || sampleRate <= 0)
    {
        lastError_ = "Buffer::loadPcm: empty data or invalid sample rate";
        return false;
    }
    if (!alcGetCurrentContext())
    {
        lastError_ = "Buffer::loadPcm: no current OpenAL context "
                     "(Device::open first)";
        return false;
    }
    int bytesPerFrame = 0;
    const ALenum alFormat = toAlFormat(format, bytesPerFrame);
    if (alFormat == AL_NONE || bytesPerFrame == 0)
    {
        lastError_ = "Buffer::loadPcm: unsupported PCM format";
        return false;
    }
    if (buffer_ == 0)
    {
        ALuint buffer = 0;
        alGenBuffers(1, &buffer);
        if (!checkAl("alGenBuffers", lastError_))
            return false;
        buffer_ = buffer;
    }
    alBufferData(buffer_, alFormat, data,
                 static_cast<ALsizei>(byteCount),
                 static_cast<ALsizei>(sampleRate));
    if (!checkAl("alBufferData", lastError_))
        return false;
    durationSeconds_ =
        static_cast<double>(byteCount / bytesPerFrame) / sampleRate;
    sampleRate_ = sampleRate;
    lastError_.clear();
    return true;
}

bool Buffer::decodeFile(const char* path, bool downmixToMono)
{
#if defined(RBX_AUDIO_DECODE_SNDFILE)
    return decodeAndLoad(*this, false, path, NULL, 0, downmixToMono,
                         lastError_);
#else
    // Honest failure, per the no-fake-stubs rule: this build has
    // OpenAL but no decoder. cmake/Modules/SndFile.cmake defines
    // RBX_AUDIO_DECODE_SNDFILE whenever the OpenAL backend is
    // selected and fails configure without libsndfile, so reaching
    // here means the translation unit was built outside that wiring.
    (void)downmixToMono;
    lastError_ = std::string("Buffer::decodeFile: built without "
                             "RBX_AUDIO_DECODE_SNDFILE (no libsndfile "
                             "decoder); cannot load ") +
                 (path ? path : "(null)");
    return false;
#endif
}

bool Buffer::decodeMemory(const void* data, std::size_t size,
                          bool downmixToMono)
{
#if defined(RBX_AUDIO_DECODE_SNDFILE)
    return decodeAndLoad(*this, true, NULL, data, size, downmixToMono,
                         lastError_);
#else
    (void)data;
    (void)size;
    (void)downmixToMono;
    lastError_ = "Buffer::decodeMemory: built without "
                 "RBX_AUDIO_DECODE_SNDFILE (no libsndfile decoder); "
                 "sound not loaded";
    return false;
#endif
}

void Buffer::release()
{
    if (buffer_ != 0)
    {
        // Deleting a buffer still attached to a source is an OpenAL
        // error; callers must stop/detach first. If the context is
        // already gone there is nothing meaningful to delete into.
        if (alcGetCurrentContext())
        {
            ALuint buffer = buffer_;
            alDeleteBuffers(1, &buffer);
            checkAl("alDeleteBuffers", lastError_);
        }
        buffer_ = 0;
        durationSeconds_ = 0.0;
        sampleRate_ = 0;
    }
}

// ---------------------------------------------------------------- Source

Source::Source() : source_(0)
{
}

Source::~Source()
{
    destroy();
}

bool Source::fail(const char* operation) const
{
    return checkAl(operation, lastError_);
}

bool Source::create()
{
    if (source_ != 0)
    {
        lastError_ = "Source::create: already created";
        return false;
    }
    if (!alcGetCurrentContext())
    {
        lastError_ = "Source::create: no current OpenAL context "
                     "(Device::open first)";
        return false;
    }
    ALuint source = 0;
    alGenSources(1, &source);
    if (!fail("alGenSources"))
        return false;
    source_ = source;
    lastError_.clear();
    return true;
}

void Source::destroy()
{
    if (source_ != 0)
    {
        if (alcGetCurrentContext())
        {
            ALuint source = source_;
            alSourceStop(source);
            alDeleteSources(1, &source);
            checkAl("alDeleteSources", lastError_);
        }
        source_ = 0;
    }
}

bool Source::attachBuffer(const Buffer& buffer)
{
    if (source_ == 0)
    {
        lastError_ = "Source::attachBuffer: source not created";
        return false;
    }
    if (!buffer.isLoaded())
    {
        lastError_ = "Source::attachBuffer: buffer not loaded";
        return false;
    }
    alSourcei(source_, AL_BUFFER, static_cast<ALint>(buffer.buffer_));
    return fail("alSourcei(AL_BUFFER)");
}

bool Source::queueBuffer(const Buffer& buffer)
{
    if (source_ == 0)
    {
        lastError_ = "Source::queueBuffer: source not created";
        return false;
    }
    if (!buffer.isLoaded())
    {
        lastError_ = "Source::queueBuffer: buffer not loaded";
        return false;
    }
    ALuint id = buffer.buffer_;
    alSourceQueueBuffers(source_, 1, &id);
    return fail("alSourceQueueBuffers");
}

bool Source::unqueueBuffers(unsigned int* bufferIds, int count)
{
    if (source_ == 0)
    {
        lastError_ = "Source::unqueueBuffers: source not created";
        return false;
    }
    if (!bufferIds || count <= 0)
    {
        lastError_ = "Source::unqueueBuffers: empty request";
        return false;
    }
    alSourceUnqueueBuffers(source_, count,
                           reinterpret_cast<ALuint*>(bufferIds));
    return fail("alSourceUnqueueBuffers");
}

int Source::buffersProcessed() const
{
    if (source_ == 0 || !alcGetCurrentContext())
        return -1;
    ALint processed = 0;
    alGetSourcei(source_, AL_BUFFERS_PROCESSED, &processed);
    if (alGetError() != AL_NO_ERROR)
        return -1;
    return processed;
}

int Source::buffersQueued() const
{
    if (source_ == 0 || !alcGetCurrentContext())
        return -1;
    ALint queued = 0;
    alGetSourcei(source_, AL_BUFFERS_QUEUED, &queued);
    if (alGetError() != AL_NO_ERROR)
        return -1;
    return queued;
}

int Source::sampleOffsetFrames() const
{
    if (source_ == 0 || !alcGetCurrentContext())
        return -1;
    ALint offset = 0;
    alGetSourcei(source_, AL_SAMPLE_OFFSET, &offset);
    if (alGetError() != AL_NO_ERROR)
        return -1;
    return offset;
}

bool Source::detachBuffer()
{
    if (source_ == 0)
    {
        lastError_ = "Source::detachBuffer: source not created";
        return false;
    }
    alSourcei(source_, AL_BUFFER, 0);
    return fail("alSourcei(AL_BUFFER, 0)");
}

bool Source::play()
{
    if (source_ == 0)
    {
        lastError_ = "Source::play: source not created";
        return false;
    }
    alSourcePlay(source_);
    return fail("alSourcePlay");
}

bool Source::pause()
{
    if (source_ == 0)
    {
        lastError_ = "Source::pause: source not created";
        return false;
    }
    alSourcePause(source_);
    return fail("alSourcePause");
}

bool Source::stop()
{
    if (source_ == 0)
    {
        lastError_ = "Source::stop: source not created";
        return false;
    }
    alSourceStop(source_);
    return fail("alSourceStop");
}

SourceState Source::state() const
{
    if (source_ == 0 || !alcGetCurrentContext())
        return SourceUnknown;
    ALint state = AL_INITIAL;
    alGetSourcei(source_, AL_SOURCE_STATE, &state);
    if (alGetError() != AL_NO_ERROR)
        return SourceUnknown;
    switch (state)
    {
    case AL_INITIAL: return SourceInitial;
    case AL_PLAYING: return SourcePlaying;
    case AL_PAUSED:  return SourcePaused;
    case AL_STOPPED: return SourceStopped;
    default:         return SourceUnknown;
    }
}

bool Source::setLooping(bool looped)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setLooping: source not created";
        return false;
    }
    alSourcei(source_, AL_LOOPING, looped ? AL_TRUE : AL_FALSE);
    return fail("alSourcei(AL_LOOPING)");
}

bool Source::setGain(float gain)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setGain: source not created";
        return false;
    }
    if (gain < 0.0f)
        gain = 0.0f;
    alSourcef(source_, AL_GAIN, gain);
    return fail("alSourcef(AL_GAIN)");
}

bool Source::setPitch(float pitch)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setPitch: source not created";
        return false;
    }
    if (pitch <= 0.0f)
    {
        lastError_ = "Source::setPitch: pitch must be positive";
        return false;
    }
    alSourcef(source_, AL_PITCH, pitch);
    return fail("alSourcef(AL_PITCH)");
}

bool Source::setPosition(const Vec3& position)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setPosition: source not created";
        return false;
    }
    alSource3f(source_, AL_POSITION, position.x, position.y, position.z);
    return fail("alSource3f(AL_POSITION)");
}

bool Source::setVelocity(const Vec3& velocity)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setVelocity: source not created";
        return false;
    }
    alSource3f(source_, AL_VELOCITY, velocity.x, velocity.y, velocity.z);
    return fail("alSource3f(AL_VELOCITY)");
}

bool Source::setDistances(float minDistance, float maxDistance,
                          bool linearRolloff)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setDistances: source not created";
        return false;
    }
    if (minDistance < 0.0f || maxDistance <= minDistance)
    {
        lastError_ = "Source::setDistances: need 0 <= minDistance < maxDistance";
        return false;
    }
    // The distance model is context-global in OpenAL, unlike FMOD's
    // per-channel rolloff mode, so a per-source linear/inverse choice
    // cannot be honoured exactly for mixed scenes. Apply the distances
    // (which do map) and say plainly when linear was requested, rather
    // than flipping the global model under other sources.
    alSourcef(source_, AL_REFERENCE_DISTANCE, minDistance);
    if (!fail("alSourcef(AL_REFERENCE_DISTANCE)"))
        return false;
    alSourcef(source_, AL_MAX_DISTANCE, maxDistance);
    if (!fail("alSourcef(AL_MAX_DISTANCE)"))
        return false;
    if (linearRolloff)
    {
        lastError_ = "Source::setDistances: linear rolloff approximated by "
                     "the context inverse-distance model (OpenAL distance "
                     "model is global, FMOD rolloff is per-channel)";
    }
    else
    {
        lastError_.clear();
    }
    return true;
}

bool Source::setRelative(bool relative)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setRelative: source not created";
        return false;
    }
    alSourcei(source_, AL_SOURCE_RELATIVE, relative ? AL_TRUE : AL_FALSE);
    return fail("alSourcei(AL_SOURCE_RELATIVE)");
}

bool Source::setRolloffFactor(float factor)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setRolloffFactor: source not created";
        return false;
    }
    if (factor < 0.0f)
        factor = 0.0f;
    alSourcef(source_, AL_ROLLOFF_FACTOR, factor);
    return fail("alSourcef(AL_ROLLOFF_FACTOR)");
}

bool Source::setOffsetSeconds(float seconds)
{
    if (source_ == 0)
    {
        lastError_ = "Source::setOffsetSeconds: source not created";
        return false;
    }
    if (seconds < 0.0f)
        seconds = 0.0f;
    alSourcef(source_, AL_SEC_OFFSET, seconds);
    return fail("alSourcef(AL_SEC_OFFSET)");
}

float Source::offsetSeconds() const
{
    if (source_ == 0 || !alcGetCurrentContext())
        return 0.0f;
    ALfloat offset = 0.0f;
    alGetSourcef(source_, AL_SEC_OFFSET, &offset);
    if (alGetError() != AL_NO_ERROR)
        return 0.0f;
    return offset;
}

bool Source::applyReverb(int reverbType)
{
    std::ostringstream ss;
    ss << "Source::applyReverb: not implemented (OpenAL EFX reverb "
          "presets for ReverbType "
       << reverbType << " are Phase 16 work)";
    lastError_ = ss.str();
    return false;
}

bool Source::applyDistortion(float level)
{
    std::ostringstream ss;
    ss << "Source::applyDistortion: not implemented (OpenAL EFX "
          "distortion, level "
       << level << ", is Phase 16 work; FMOD DSP parity must be tuned)";
    lastError_ = ss.str();
    return false;
}

} // namespace OpenALBackend

// ------------------------------------------------------------------
// Phase 16: neutral SoundBackend interface on OpenAL Soft.
//
// Mapping notes (FMOD semantics -> OpenAL):
//   - master channel group volume/mute -> listener gain, with the
//     unmuted volume remembered separately because SoundService reads
//     master volume while muted during fades;
//   - channel priority, CPU/memory stats, custom DSP -> no OpenAL
//     equivalent, return false with the reason (callers log and
//     continue; nothing is faked);
//   - reverb/distortion -> EFX effect slots, not implemented yet,
//     return false (NoReverb is a genuine no-op success);
//   - asset decoding -> OpenAL plays PCM only, so assets decode
//     with system libsndfile (AudioDecode, per
//     docs/linux-audio-decode.md). 3D assets are downmixed to mono
//     (OpenAL only spatialises mono); 2D assets keep stereo.
//     createSoundFromMemory decodes whole-buffer under
//     AudioDecode's PCM cap. createStreamFromFile is a real
//     stream (wave 8): the buffer asset only probes the file, and
//     each channel opens its own StreamReader and queues chunks
//     into OpenAL buffers, refilled by System::update() -- the
//     per-step pump SoundService already calls. No PCM cap on
//     that path; loop wraps the decoder at EOF inside the chunk
//     being filled (gapless, AL_LOOPING stays off), seek goes
//     through the decoder before the queue is touched, and
//     position is translated from AL_SAMPLE_OFFSET through the
//     per-buffer frame records (docs/linux-audio.md).
//   - ended notification -> OpenAL has no callback, so
//     Channel::pollEnded() reports the stopped state once and
//     SoundChannel polls it from updateListenState.
//   - voice budget -> FMOD virtualizes/steals channels past the
//     init count; OpenAL sources are real, so play() past the budget
//     fails loudly instead of silently dropping a sound.

namespace SoundBackend {
namespace {

OpenALBackend::Vec3 toOpenAlVec3(const Vec3& v)
{
    return OpenALBackend::Vec3(v.x, v.y, v.z);
}

class OpenAlBuffer : public Buffer
{
public:
    explicit OpenAlBuffer(bool is3D)
        : is3D_(is3D), streaming_(false), streamDownmix_(false),
          streamChannels_(0), streamSampleRate_(0),
          streamTotalFrames_(-1)
    {
    }
    virtual ~OpenAlBuffer() { release(); }

    bool is3D() const { return is3D_; }
    const OpenALBackend::Buffer& openAlBuffer() const { return buffer_; }

    // Streaming asset state. A streaming buffer holds no PCM: it is
    // the probe result (path, format, length) each channel opens
    // its own StreamReader from, because the asset is shareable
    // between channels and a decode position is not.
    bool isStreaming() const { return streaming_; }
    const std::string& streamPath() const { return streamPath_; }
    bool streamDownmix() const { return streamDownmix_; }
    int streamChannels() const { return streamChannels_; }
    int streamSampleRate() const { return streamSampleRate_; }
    long long streamTotalFrames() const { return streamTotalFrames_; }

    // The real OpenAL upload path (Buffer::loadPcm), for callers
    // that already hold decoded PCM. Asset creation below goes
    // through decodeMemory, which ends here via Buffer::loadPcm
    // inside decodeAndLoad.
    bool loadPcm(OpenALBackend::PcmFormat format, const void* data,
                 std::size_t byteCount, int sampleRate)
    {
        if (!buffer_.loadPcm(format, data, byteCount, sampleRate))
        {
            lastError_ = buffer_.lastError();
            return false;
        }
        lastError_.clear();
        return true;
    }

    bool decodeMemory(const void* data, std::size_t size)
    {
        // is3D_ decides the downmix: OpenAL spatialises mono only.
        if (!buffer_.decodeMemory(data, size, is3D_))
        {
            lastError_ = buffer_.lastError();
            return false;
        }
        lastError_.clear();
        return true;
    }

    // Opens the file as a stream: probe only, no whole-file decode
    // and no PCM cap. The probe validates the container and reads
    // one chunk of proof, so corrupt/empty input fails at load --
    // the same point whole-file decode used to fail -- instead of
    // at first play. Playback reopens the file per channel; if it
    // has vanished or changed format by then, play() fails loudly.
    bool openStream(const char* path)
    {
        AudioDecode::StreamReader probe;
        std::string error;
        bool downmix = is3D_;
        if (!probe.openFile(path, downmix, error))
        {
            // Same >2-channel retry as the whole-file path: playing
            // it mono beats failing a load FMOD would have played.
            if (downmix ||
                error.find("downmixToMono") == std::string::npos ||
                !probe.openFile(path, true, error))
            {
                lastError_ = error;
                return false;
            }
            downmix = true;
        }
        if (probe.totalFrames() == 0)
        {
            lastError_ = std::string("createStreamFromFile: ")
                + path + " contains no audio frames";
            return false;
        }
        short proof[4096 * 2]; // channels() is 1 or 2 here
        const long long got = probe.readFrames(proof, 4096, error);
        if (got < 0)
        {
            lastError_ = error;
            return false;
        }
        if (got == 0)
        {
            lastError_ = std::string("createStreamFromFile: ")
                + path + " contains no audio frames";
            return false;
        }
        streaming_ = true;
        streamPath_ = path;
        streamDownmix_ = downmix;
        streamChannels_ = probe.channels();
        streamSampleRate_ = probe.sampleRate();
        // totalFrames() may have become known from the proof read
        // hitting EOF on a short file; otherwise it is the header /
        // seek-measured total, or -1 when the container does not
        // say and cannot be measured.
        streamTotalFrames_ = probe.totalFrames();
        lastError_.clear();
        return true;
    }

    virtual bool release()
    {
        buffer_.release();
        // Channels hold their own path/reader copies, so releasing
        // a streaming asset does not cut off voices already
        // playing it; it only stops new ones from starting.
        streaming_ = false;
        streamPath_.clear();
        streamChannels_ = 0;
        streamSampleRate_ = 0;
        streamTotalFrames_ = -1;
        if (buffer_.isLoaded())
        {
            lastError_ = buffer_.lastError();
            return false;
        }
        return true;
    }

    virtual bool lengthMs(unsigned int& length)
    {
        if (streaming_)
        {
            if (streamTotalFrames_ < 0 || streamSampleRate_ <= 0)
            {
                // Honest unknown: the container reported no frame
                // count and was not seekable enough to measure.
                // Playback, loop and seek still work; only the
                // length does not, and SoundChannel already treats
                // a failed lengthMs as length 0.
                lastError_ = "lengthMs: stream length unknown "
                             "(container reports no frame count "
                             "and is not seekable)";
                return false;
            }
            const long long ms = streamTotalFrames_ / streamSampleRate_
                    * 1000
                + streamTotalFrames_ % streamSampleRate_ * 1000
                    / streamSampleRate_;
            length = ms > 0xFFFFFFFFLL
                ? 0xFFFFFFFFu : static_cast<unsigned int>(ms);
            return true;
        }
        if (!buffer_.isLoaded())
        {
            lastError_ = "lengthMs: buffer not loaded";
            return false;
        }
        length = static_cast<unsigned int>(
            buffer_.durationSeconds() * 1000.0);
        return true;
    }

    virtual bool defaultFrequency(float& frequencyHz)
    {
        if (streaming_)
        {
            if (streamSampleRate_ <= 0)
            {
                lastError_ = "defaultFrequency: stream not open";
                return false;
            }
            frequencyHz = static_cast<float>(streamSampleRate_);
            return true;
        }
        if (!buffer_.isLoaded() || buffer_.sampleRate() <= 0)
        {
            lastError_ = "defaultFrequency: buffer not loaded";
            return false;
        }
        frequencyHz = static_cast<float>(buffer_.sampleRate());
        return true;
    }

    virtual const std::string& lastError() const { return lastError_; }

private:
    OpenALBackend::Buffer buffer_;
    bool is3D_;
    bool streaming_;
    bool streamDownmix_;
    std::string streamPath_;
    int streamChannels_;
    int streamSampleRate_;
    long long streamTotalFrames_;
    mutable std::string lastError_;
};

class OpenAlSystem;

class OpenAlChannel : public Channel
{
public:
    OpenAlChannel(OpenAlSystem* system, bool is3D, float defaultFrequency,
                  float rolloffScale)
        : system_(system), is3D_(is3D),
          defaultFrequency_(defaultFrequency), rolloffScale_(rolloffScale),
          userData_(NULL), callback_(NULL), started_(false),
          paused_(true), looped_(false), endedReported_(false),
          linearRolloff_(false), minDistance_(1.0f),
          maxDistance_(100000.0f),
          streaming_(false), streamDownmix_(false),
          streamChannels_(0), streamSampleRate_(0),
          streamTotalFrames_(-1), streamEof_(false),
          streamFailed_(false), streamErrorReported_(false)
    {
    }

    virtual ~OpenAlChannel();

    bool init(const OpenAlBuffer& buffer)
    {
        if (!source_.create())
        {
            lastError_ = source_.lastError();
            return false;
        }
        if (buffer.isStreaming())
        {
            streaming_ = true;
            streamPath_ = buffer.streamPath();
            streamDownmix_ = buffer.streamDownmix();
            streamChannels_ = buffer.streamChannels();
            streamSampleRate_ = buffer.streamSampleRate();
            streamTotalFrames_ = buffer.streamTotalFrames();
            if (!ensureReaderOpen())
                return false;
            // The file may have been replaced since the asset
            // probe; playing it at the probe's rate/channels would
            // be wrong pitch or wrong layout, so say so instead.
            if (reader_.channels() != streamChannels_ ||
                reader_.sampleRate() != streamSampleRate_)
            {
                lastError_ = "play: stream file changed format "
                             "since load: " + streamPath_;
                return false;
            }
            chunkPcm_.assign(
                static_cast<std::size_t>(kStreamChunkFrames)
                    * streamChannels_, 0);
            // AL_LOOPING does not loop queued buffers; the pump
            // wraps the decoder at EOF itself.
            if (!source_.setLooping(false))
            {
                lastError_ = source_.lastError();
                return false;
            }
        }
        else if (!source_.attachBuffer(buffer.openAlBuffer()))
        {
            lastError_ = source_.lastError();
            return false;
        }
        // 2D/UI sounds are head-locked; 3D sounds live in the world.
        if (!source_.setRelative(!is3D_))
        {
            lastError_ = source_.lastError();
            return false;
        }
        if (!source_.setRolloffFactor(rolloffScale_))
        {
            lastError_ = source_.lastError();
            return false;
        }
        if (is3D_ && !applyDistances())
            return false;
        // Prime the queue now, while still paused, so a file that
        // cannot actually decode fails play() instead of the first
        // unpause. setLooping/setPositionMs after this (the
        // SoundChannel order) adjust from a known-good queue.
        if (streaming_ && !primeStream())
            return false;
        return true;
    }

    void detachFromSystem() { system_ = NULL; }
    bool isPlayingNow() const
    {
        return source_.state() == OpenALBackend::SourcePlaying;
    }
    bool applyRolloffScale(float scale)
    {
        rolloffScale_ = scale;
        if (!source_.setRolloffFactor(scale))
        {
            lastError_ = source_.lastError();
            return false;
        }
        return true;
    }

    // Streaming pump, called from System::update() every
    // SoundService step. Refills processed queue buffers from the
    // decoder, restarts the source after an underrun (or a loop
    // drain), and reports a decode failure exactly once through
    // its return value so System::update() can log it without
    // spamming every frame. Static channels have nothing to pump.
    bool pump()
    {
        if (!streaming_ || !started_ || streamErrorReported_)
            return true;
        if (!pumpStream())
        {
            streamErrorReported_ = true;
            return false;
        }
        return true;
    }

    virtual bool setPaused(bool paused)
    {
        if (paused)
        {
            if (source_.state() == OpenALBackend::SourcePlaying &&
                !source_.pause())
            {
                lastError_ = source_.lastError();
                return false;
            }
            paused_ = true;
            return true;
        }
        if (streaming_)
        {
            // A stopped streaming source must not simply be played:
            // OpenAL would restart the queue from its beginning,
            // replaying already-processed buffers. Refill/restart
            // through the pump first (underrun, loop drain), and
            // prime from the decoder when the queue is empty
            // (after stop/seek/end, queue is drained lazily).
            if (started_ &&
                source_.state() == OpenALBackend::SourceStopped &&
                !queue_.empty() && !pumpStream())
                return false;
            if (queue_.empty() && !primeStream())
                return false;
            if (queue_.empty())
            {
                // Decoder was at EOF (ended, or seeked to the end):
                // playing again restarts from the beginning, which
                // is what the SoundChannel replay path asks for
                // with setPositionMs(0) before unpausing.
                std::string error;
                if (!reader_.rewind(error))
                {
                    lastError_ = error;
                    return false;
                }
                streamEof_ = false;
                if (!primeStream() || queue_.empty())
                {
                    if (lastError_.empty())
                        lastError_ = "setPaused: stream contains no "
                                     "audio frames: " + streamPath_;
                    return false;
                }
            }
        }
        // alSourcePlay on an already-playing source restarts it;
        // unpausing twice (or after the pump already restarted an
        // underrun above) must not rewind the sound.
        if (source_.state() != OpenALBackend::SourcePlaying &&
            !source_.play())
        {
            lastError_ = source_.lastError();
            return false;
        }
        started_ = true;
        paused_ = false;
        endedReported_ = false;
        streamFailed_ = false;
        streamErrorReported_ = false;
        return true;
    }

    virtual bool getPaused(bool& paused)
    {
        paused = paused_ ||
            source_.state() == OpenALBackend::SourcePaused;
        return true;
    }

    virtual bool isPlaying(bool& playing)
    {
        playing = isPlayingNow();
        return true;
    }

    virtual bool getPositionMs(unsigned int& positionMs)
    {
        if (!streaming_)
        {
            positionMs = static_cast<unsigned int>(
                source_.offsetSeconds() * 1000.0f);
            return true;
        }
        const long long frame = streamPositionFrame();
        long long ms = streamSampleRate_ > 0
            ? frame * 1000 / streamSampleRate_ : 0;
        if (ms < 0)
            ms = 0;
        positionMs = ms > 0xFFFFFFFFLL
            ? 0xFFFFFFFFu : static_cast<unsigned int>(ms);
        return true;
    }

    virtual bool setPositionMs(unsigned int positionMs)
    {
        if (!streaming_)
        {
            if (!source_.setOffsetSeconds(positionMs / 1000.0f))
            {
                lastError_ = source_.lastError();
                return false;
            }
            endedReported_ = false;
            return true;
        }
        // Streaming seek. The decoder seeks FIRST: if the format
        // cannot seek there, the error is clear and the playing
        // queue is untouched. Only then is the source stopped and
        // the queue drained; refilling is immediate if it was
        // playing, lazy (next unpause) if paused/ended, so a seek
        // while paused does not decode chunks nobody hears yet.
        if (!ensureReaderOpen())
            return false;
        long long targetFrame = streamSampleRate_ > 0
            ? static_cast<long long>(positionMs) * streamSampleRate_
                  / 1000
            : 0;
        if (streamTotalFrames_ > 0)
            targetFrame %= streamTotalFrames_;
        std::string error;
        if (!reader_.seekFrame(targetFrame, error))
        {
            lastError_ = error;
            return false;
        }
        const bool wasPlaying = isPlayingNow();
        if (!drainQueue())
            return false;
        streamEof_ = false;
        streamFailed_ = false;
        streamErrorReported_ = false;
        endedReported_ = false;
        if (wasPlaying)
        {
            if (!primeStream())
                return false;
            if (queue_.empty())
            {
                // Seeked to/past the real end (header total lied
                // high): nothing to play, report the end through
                // pollEnded instead of pretending to play silence.
                streamEof_ = true;
                return true;
            }
            if (!source_.play())
            {
                lastError_ = source_.lastError();
                return false;
            }
        }
        return true;
    }

    virtual bool setVolume(float volume)
    {
        if (!source_.setGain(volume))
        {
            lastError_ = source_.lastError();
            return false;
        }
        return true;
    }

    virtual bool setFrequencyHz(float frequencyHz)
    {
        if (defaultFrequency_ <= 0.0f)
        {
            lastError_ = "setFrequencyHz: buffer has no default frequency";
            return false;
        }
        // SoundChannel pitch 0 reaches here as 0 Hz. FMOD treats that
        // as a frozen channel; OpenAL pitch must be positive, so say
        // so instead of clamping to an audible pitch the script did
        // not ask for.
        if (frequencyHz <= 0.0f)
        {
            lastError_ = "setFrequencyHz: OpenAL pitch must be positive "
                         "(pitch 0 is not representable)";
            return false;
        }
        if (!source_.setPitch(frequencyHz / defaultFrequency_))
        {
            lastError_ = source_.lastError();
            return false;
        }
        return true;
    }

    virtual bool setLooping(bool looped)
    {
        if (streaming_)
        {
            // Manual loop: the fill path wraps the decoder at EOF.
            // Toggling loop on after EOF buffers are queued still
            // loops -- the pump refills from a rewind instead of
            // draining. Toggling it off after wrapped audio is
            // already queued plays out that queued wrap (at most
            // the queue length, ~1.5 s) before ending; documented
            // in docs/linux-audio.md, not hidden.
            looped_ = looped;
            return true;
        }
        if (!source_.setLooping(looped))
        {
            lastError_ = source_.lastError();
            return false;
        }
        looped_ = looped;
        return true;
    }

    virtual bool setLongSoundPriority(bool)
    {
        lastError_ = "setLongSoundPriority: OpenAL has no channel "
                     "priority model; long sounds are not protected "
                     "from the voice budget";
        return false;
    }

    virtual bool set3DAttributes(const Vec3& position, const Vec3& velocity)
    {
        if (!source_.setPosition(toOpenAlVec3(position)) ||
            !source_.setVelocity(toOpenAlVec3(velocity)))
        {
            lastError_ = source_.lastError();
            return false;
        }
        return true;
    }

    virtual bool set3DMinMaxDistance(float minDistance, float maxDistance)
    {
        minDistance_ = minDistance;
        maxDistance_ = maxDistance;
        return applyDistances();
    }

    virtual bool setLinearRolloff(bool linear)
    {
        linearRolloff_ = linear;
        // Returns true with the approximation recorded in lastError_
        // (see Source::setDistances): the distances are applied, the
        // curve is the context inverse-distance model. Failing here
        // would make SoundChannel log an error every frame for a
        // documented approximation.
        return applyDistances();
    }

    virtual bool setUserData(void* userData)
    {
        userData_ = userData;
        return true;
    }

    virtual bool getUserData(void** userData)
    {
        *userData = userData_;
        return true;
    }

    virtual bool setEndedCallback(EndedCallback callback)
    {
        // Stored for interface symmetry; OpenAL never invokes it.
        // SoundChannel polls pollEnded() instead (see header).
        callback_ = callback;
        return true;
    }

    virtual bool pollEnded()
    {
        if (!started_ || looped_ || paused_ || endedReported_)
            return false;
        if (source_.state() != OpenALBackend::SourceStopped)
            return false;
        if (streaming_)
        {
            // Stopped alone is not ended for a stream: an underrun
            // stops the source with more audio behind it, and the
            // pump (later in the same SoundService step) restarts
            // it. Ended is EOF reached (or a decode failure) with
            // every queued buffer processed.
            if (!streamEof_ && !streamFailed_)
                return false;
            const int queued = source_.buffersQueued();
            const int processed = source_.buffersProcessed();
            if (queued > 0 && processed >= 0 && processed < queued)
                return false;
        }
        endedReported_ = true;
        return true;
    }

    virtual bool addEffect(Effect*)
    {
        lastError_ = "addEffect: OpenAL EFX effects are not "
                     "implemented yet (Phase 16 distortion parity)";
        return false;
    }

    virtual bool removeEffect(Effect*)
    {
        lastError_ = "removeEffect: OpenAL EFX effects are not "
                     "implemented yet (Phase 16 distortion parity)";
        return false;
    }

    virtual bool stop()
    {
        if (!source_.stop())
        {
            lastError_ = source_.lastError();
            return false;
        }
        started_ = false;
        paused_ = true;
        if (streaming_)
        {
            // Reset to the beginning for a possible replay of this
            // channel, without priming: SoundChannel deletes the
            // channel right after stop(), so decoding chunks here
            // would usually be wasted. Next unpause primes.
            if (!drainQueue())
                return false;
            std::string error;
            if (!reader_.rewind(error))
            {
                // Keep the failure loud but the channel stopped:
                // closing the reader makes the next play reopen
                // the file from the start instead of resuming
                // mid-stream.
                reader_.close();
                lastError_ = error;
                streamEof_ = false;
                return false;
            }
            streamEof_ = false;
            streamFailed_ = false;
            streamErrorReported_ = false;
        }
        return true;
    }

    virtual const std::string& lastError() const { return lastError_; }

private:
    // 4 buffers x 16384 frames: ~0.37 s per buffer at 44.1 kHz,
    // ~1.5 s queued, ~256 KiB of PCM per stereo channel. The pump
    // runs every SoundService step, so this is several steps of
    // slack against a hitch, at a bounded decode cost per step
    // (only processed buffers refill).
    enum { kStreamBufferCount = 4, kStreamChunkFrames = 16384 };

    struct QueuedChunk
    {
        unsigned int id;
        long long startFrame; // file frame of this chunk's start
        long long frames;
    };

    bool applyDistances()
    {
        if (!source_.setDistances(minDistance_, maxDistance_,
                                  linearRolloff_))
        {
            lastError_ = source_.lastError();
            return false;
        }
        lastError_ = source_.lastError(); // linear-rolloff note, if any
        return true;
    }

    bool ensureReaderOpen()
    {
        if (reader_.isOpen())
            return true;
        std::string error;
        if (!reader_.openFile(streamPath_.c_str(), streamDownmix_,
                              error))
        {
            lastError_ = error;
            return false;
        }
        return true;
    }

    int slotIndexForId(unsigned int id) const
    {
        for (int i = 0; i < kStreamBufferCount; ++i)
            if (streamSlots_[i].id() == id)
                return i;
        return -1;
    }

    // Decodes one chunk into a free slot and queues it. Sets
    // queued=false (and streamEof_) when the decoder is at EOF and
    // not looping. With looping on, EOF inside the chunk rewinds
    // and keeps filling the same buffer, so the loop point has no
    // gap -- including a file shorter than one chunk, which wraps
    // several times per buffer.
    bool fillAndQueue(int slot, bool& queued)
    {
        queued = false;
        if (!ensureReaderOpen())
            return false;
        const long long startFrame = reader_.positionFrame();
        long long filled = 0;
        while (filled < kStreamChunkFrames)
        {
            std::string error;
            const long long got = reader_.readFrames(
                &chunkPcm_[static_cast<std::size_t>(filled)
                           * streamChannels_],
                kStreamChunkFrames - filled, error);
            if (got < 0)
            {
                lastError_ = error;
                streamFailed_ = true;
                return false;
            }
            if (got == 0)
            {
                // EOF. The position here is the true frame count,
                // whatever the header claimed; record it so loop
                // position math uses reality.
                const long long actualTotal = reader_.positionFrame();
                if (actualTotal > 0)
                    streamTotalFrames_ = actualTotal;
                if (!looped_)
                {
                    streamEof_ = true;
                    break;
                }
                if (actualTotal <= 0)
                {
                    lastError_ = "stream contains no audio frames: "
                        + streamPath_;
                    streamFailed_ = true;
                    return false;
                }
                if (!reader_.rewind(error))
                {
                    lastError_ = error;
                    streamFailed_ = true;
                    return false;
                }
                continue;
            }
            filled += got;
        }
        if (reader_.totalFrames() >= 0 && streamTotalFrames_ < 0)
            streamTotalFrames_ = reader_.totalFrames();
        if (filled == 0)
            return true; // EOF, nothing queued
        OpenALBackend::Buffer& buffer = streamSlots_[slot];
        if (!buffer.loadPcm(reader_.openALFormat(), &chunkPcm_[0],
                            static_cast<std::size_t>(filled)
                                * streamChannels_ * sizeof(short),
                            streamSampleRate_))
        {
            lastError_ = buffer.lastError();
            streamFailed_ = true;
            return false;
        }
        if (!source_.queueBuffer(buffer))
        {
            lastError_ = source_.lastError();
            streamFailed_ = true;
            return false;
        }
        QueuedChunk chunk;
        chunk.id = buffer.id();
        chunk.startFrame = startFrame;
        chunk.frames = filled;
        queue_.push_back(chunk);
        queued = true;
        return true;
    }

    // Fills every free slot. Assumes the queue holds only slots
    // already recorded in queue_ (prime after init/seek/stop has
    // an empty queue; the pump refills individual slots itself).
    bool primeStream()
    {
        for (int slot = 0; slot < kStreamBufferCount; ++slot)
        {
            if (slotIndexQueued(streamSlots_[slot].id()))
                continue;
            bool queued = false;
            if (!fillAndQueue(slot, queued))
                return false;
            if (!queued)
                break; // EOF: queue holds the tail
        }
        return true;
    }

    bool slotIndexQueued(unsigned int id) const
    {
        if (id == 0)
            return false;
        for (std::deque<QueuedChunk>::const_iterator it =
                 queue_.begin();
             it != queue_.end(); ++it)
            if (it->id == id)
                return true;
        return false;
    }

    // Stops the source and unqueues everything. After stop() every
    // queued buffer is processed, so this can always drain.
    bool drainQueue()
    {
        if (!source_.stop())
        {
            lastError_ = source_.lastError();
            return false;
        }
        for (;;)
        {
            const int queued = source_.buffersQueued();
            if (queued < 0)
            {
                lastError_ = "drainQueue: cannot query queued buffers";
                return false;
            }
            if (queued == 0)
                break;
            unsigned int ids[kStreamBufferCount];
            const int count = queued < kStreamBufferCount
                ? queued : kStreamBufferCount;
            if (!source_.unqueueBuffers(ids, count))
            {
                lastError_ = source_.lastError();
                return false;
            }
        }
        queue_.clear();
        return true;
    }

    bool pumpStream()
    {
        int processed = source_.buffersProcessed();
        if (processed < 0)
        {
            lastError_ = "stream pump: cannot query processed "
                         "buffers";
            streamFailed_ = true;
            return false;
        }
        while (processed > 0 && !queue_.empty())
        {
            unsigned int id = 0;
            if (!source_.unqueueBuffers(&id, 1))
            {
                lastError_ = source_.lastError();
                streamFailed_ = true;
                return false;
            }
            // OpenAL unqueues in queue order; drop the matching
            // record (front in practice).
            if (!queue_.empty() && queue_.front().id == id)
                queue_.pop_front();
            else
            {
                for (std::deque<QueuedChunk>::iterator it =
                         queue_.begin();
                     it != queue_.end(); ++it)
                {
                    if (it->id == id)
                    {
                        queue_.erase(it);
                        break;
                    }
                }
            }
            --processed;
            if (streamEof_ && !looped_)
                continue; // draining the tail, nothing to refill
            if (streamEof_ && looped_)
            {
                // Loop was switched on after EOF was queued:
                // rewind and keep the stream going.
                std::string error;
                if (!reader_.rewind(error))
                {
                    lastError_ = error;
                    streamFailed_ = true;
                    return false;
                }
                streamEof_ = false;
            }
            const int slot = slotIndexForId(id);
            if (slot < 0)
            {
                lastError_ = "stream pump: unqueued unknown buffer";
                streamFailed_ = true;
                return false;
            }
            bool queued = false;
            if (!fillAndQueue(slot, queued))
                return false;
        }
        // Underrun / loop drain: the source stopped because the
        // queue ran dry, not because the sound ended. Restart it
        // now that refilled buffers are queued. A genuinely ended
        // stream (EOF, not looping) stays stopped for pollEnded.
        if (started_ && !paused_ &&
            source_.state() == OpenALBackend::SourceStopped)
        {
            if (!queue_.empty())
            {
                if (!source_.play())
                {
                    lastError_ = source_.lastError();
                    streamFailed_ = true;
                    return false;
                }
            }
            else if (looped_ && !streamFailed_)
            {
                std::string error;
                if (!reader_.rewind(error))
                {
                    lastError_ = error;
                    streamFailed_ = true;
                    return false;
                }
                streamEof_ = false;
                if (!primeStream())
                    return false;
                if (!queue_.empty() && !source_.play())
                {
                    lastError_ = source_.lastError();
                    streamFailed_ = true;
                    return false;
                }
            }
        }
        return true;
    }

    // File frame currently playing, in [0, total) when the total
    // is known -- the range SoundChannel's loop detection (raw
    // position decreasing) and its fmod both expect.
    long long streamPositionFrame() const
    {
        long long frame;
        if (queue_.empty())
        {
            // Drained/lazy state: the decoder position is the
            // seek target, the stop reset (0), or EOF (total).
            frame = reader_.isOpen() ? reader_.positionFrame() : 0;
        }
        else
        {
            // AL_SAMPLE_OFFSET counts from the beginning of all
            // queued buffers; walk the chunk records to the one
            // it lands in. A chunk that wrapped the loop point
            // starts near the end and runs past the total, which
            // the modulo below folds back.
            int offset = source_.sampleOffsetFrames();
            if (offset < 0)
                offset = 0;
            frame = queue_.back().startFrame + queue_.back().frames;
            for (std::deque<QueuedChunk>::const_iterator it =
                     queue_.begin();
                 it != queue_.end(); ++it)
            {
                if (offset < it->frames)
                {
                    frame = it->startFrame + offset;
                    break;
                }
                offset -= static_cast<int>(it->frames);
            }
        }
        if (streamTotalFrames_ > 0 && frame >= streamTotalFrames_)
            frame %= streamTotalFrames_;
        if (frame < 0)
            frame = 0;
        return frame;
    }

    OpenAlSystem* system_;
    OpenALBackend::Source source_;
    bool is3D_;
    float defaultFrequency_;
    float rolloffScale_;
    void* userData_;
    EndedCallback callback_;
    bool started_;
    bool paused_;
    bool looped_;
    bool endedReported_;
    bool linearRolloff_;
    float minDistance_;
    float maxDistance_;
    // Streaming state (unused for static/memory channels).
    bool streaming_;
    bool streamDownmix_;
    std::string streamPath_;
    int streamChannels_;
    int streamSampleRate_;
    long long streamTotalFrames_;
    bool streamEof_;
    bool streamFailed_;
    bool streamErrorReported_;
    AudioDecode::StreamReader reader_;
    OpenALBackend::Buffer streamSlots_[kStreamBufferCount];
    std::deque<QueuedChunk> queue_;
    std::vector<short> chunkPcm_;
    mutable std::string lastError_;
};

class OpenAlSystem : public System
{
public:
    OpenAlSystem()
        : opened_(false), maxChannels_(0), masterVolume_(1.0f),
          muted_(false), rolloffScale_(1.0f)
    {
    }

    virtual ~OpenAlSystem()
    {
        // Channels normally die before the system (SoundService
        // close order); if any outlive it, stop them pointing here.
        for (std::set<OpenAlChannel*>::iterator it = channels_.begin();
             it != channels_.end(); ++it)
            (*it)->detachFromSystem();
        device_.close();
    }

    void unregisterChannel(OpenAlChannel* channel)
    {
        channels_.erase(channel);
    }

    virtual bool open(int maxChannels, bool profiling, float masterVolume,
                      char* deviceName, int deviceNameSize)
    {
        if (opened_)
        {
            lastError_ = "open: system already open";
            return false;
        }
        if (!device_.open(NULL))
        {
            lastError_ = device_.lastError();
            return false;
        }
        // profiling has no OpenAL equivalent; it only ever enabled
        // FMOD diagnostics, never audible behaviour, so it is
        // accepted and documented here rather than failing the open.
        (void)profiling;
        maxChannels_ = maxChannels;
        masterVolume_ = masterVolume;
        muted_ = false;
        if (!device_.setMasterGain(masterVolume_))
        {
            lastError_ = device_.lastError();
            device_.close();
            return false;
        }
        if (deviceName && deviceNameSize > 0)
        {
            std::strncpy(deviceName, device_.deviceName().c_str(),
                         deviceNameSize - 1);
            deviceName[deviceNameSize - 1] = '\0';
        }
        opened_ = true;
        lastError_.clear();
        return true;
    }

    virtual bool version(unsigned int&)
    {
        lastError_ = "version: OpenAL has no FMOD-style version word";
        return false;
    }

    virtual bool sampleRate(int& sampleRate)
    {
        sampleRate = device_.sampleRate();
        if (sampleRate <= 0)
        {
            lastError_ = "sampleRate: device not open";
            return false;
        }
        return true;
    }

    virtual bool cpuUsagePercent(float&, float&, float&, float&, float&)
    {
        lastError_ = "cpuUsagePercent: OpenAL Soft exposes no CPU "
                     "usage counters";
        return false;
    }

    virtual bool memoryStats(int&, int&)
    {
        lastError_ = "memoryStats: OpenAL Soft exposes no memory "
                     "statistics";
        return false;
    }

    virtual bool channelsPlaying(int& value)
    {
        value = 0;
        for (std::set<OpenAlChannel*>::const_iterator it =
                 channels_.begin();
             it != channels_.end(); ++it)
        {
            if ((*it)->isPlayingNow())
                ++value;
        }
        return true;
    }

    virtual bool masterVolume(float& volume)
    {
        volume = masterVolume_;
        return true;
    }

    virtual bool setMasterVolume(float volume)
    {
        masterVolume_ = volume;
        if (muted_)
            return true; // applied on unmute, as with the FMOD group
        if (!device_.setMasterGain(volume))
        {
            lastError_ = device_.lastError();
            return false;
        }
        return true;
    }

    virtual bool masterMuted(bool& muted)
    {
        muted = muted_;
        return true;
    }

    virtual bool setMasterMuted(bool muted)
    {
        muted_ = muted;
        if (!device_.setMasterGain(muted_ ? 0.0f : masterVolume_))
        {
            lastError_ = device_.lastError();
            return false;
        }
        return true;
    }

    virtual bool set3DSettings(float dopplerScale, float distanceFactor,
                               float rolloffScale)
    {
        device_.setDistanceFactor(distanceFactor);
        device_.setRolloffScale(rolloffScale);
        rolloffScale_ = rolloffScale;
        if (!device_.setDopplerFactor(dopplerScale))
        {
            lastError_ = device_.lastError();
            return false;
        }
        // Positions/velocities stay in engine units; scaling the
        // speed of sound by units-per-metre keeps doppler ratios
        // identical to FMOD's distancefactor handling. 343.3 m/s is
        // OpenAL's default speed of sound.
        if (distanceFactor > 0.0f &&
            !device_.setSpeedOfSound(343.3f * distanceFactor))
        {
            lastError_ = device_.lastError();
            return false;
        }
        for (std::set<OpenAlChannel*>::iterator it = channels_.begin();
             it != channels_.end(); ++it)
            (*it)->applyRolloffScale(rolloffScale_);
        return true;
    }

    virtual bool setListener(const Vec3& position, const Vec3& velocity,
                             const Vec3& forward, const Vec3& up)
    {
        if (!device_.setListenerPosition(toOpenAlVec3(position)) ||
            !device_.setListenerVelocity(toOpenAlVec3(velocity)) ||
            !device_.setListenerOrientation(toOpenAlVec3(forward),
                                           toOpenAlVec3(up)))
        {
            lastError_ = device_.lastError();
            return false;
        }
        return true;
    }

    virtual bool update()
    {
        // The streaming pump. SoundService::step calls this every
        // step, after updateSoundChannels/pollEnded, which is the
        // cadence the queue sizing assumes (~1.5 s queued). Static
        // channels pump as a no-op; OpenAL Soft mixes on its own
        // thread either way. A channel decode failure is reported
        // once (its pump() then stays quiet) and does not stop
        // the other channels from being pumped.
        bool ok = true;
        for (std::set<OpenAlChannel*>::iterator it = channels_.begin();
             it != channels_.end(); ++it)
        {
            if (!(*it)->pump() && ok)
            {
                lastError_ = (*it)->lastError();
                ok = false;
            }
        }
        if (ok)
            lastError_.clear();
        return ok;
    }

    virtual bool setReverb(int reverbType)
    {
        if (reverbType == 0) // NoReverb: nothing to apply
            return true;
        std::ostringstream ss;
        ss << "setReverb: OpenAL EFX reverb presets are not "
              "implemented yet (ReverbType "
           << reverbType << ", Phase 16)";
        lastError_ = ss.str();
        return false;
    }

    virtual bool createSoundFromMemory(const char* data,
                                       std::size_t length, bool is3D,
                                       Buffer** out)
    {
        *out = NULL;
        if (!opened_)
        {
            lastError_ = "createSoundFromMemory: system not open";
            return false;
        }
        if (!data || length == 0)
        {
            lastError_ = "createSoundFromMemory: empty memory buffer";
            return false;
        }
        // The shape Sound::tryLoad uses for everything under
        // MinSoundStreamSizeBytes, i.e. every shipped asset: sniff
        // and decode the container from the bytes (MP3 for 97 of
        // the 99 shipped sounds), then upload the PCM. The caller's
        // buffer is borrowed for this call only; OpenAL copies the
        // decoded samples in loadPcm.
        OpenAlBuffer* buffer = new OpenAlBuffer(is3D);
        if (!buffer->decodeMemory(data, length))
        {
            lastError_ = buffer->lastError();
            delete buffer;
            return false;
        }
        lastError_.clear();
        *out = buffer;
        return true;
    }

    virtual bool createStreamFromFile(const char* path, bool is3D,
                                      Buffer** out)
    {
        *out = NULL;
        if (!opened_)
        {
            lastError_ = "createStreamFromFile: system not open";
            return false;
        }
        if (!path || !*path)
        {
            lastError_ = "createStreamFromFile: empty file path";
            return false;
        }
        // Real streaming (wave 8): Sound::tryLoad routes files
        // at/above MinSoundStreamSizeBytes (512000) here expecting
        // FMOD_CREATESTREAM. The asset only probes the file
        // (validate + one proof chunk, so corrupt/empty fails at
        // load as before); each channel then opens its own
        // StreamReader and queues decoded chunks into OpenAL
        // buffers, refilled by update(). There is no whole-file
        // PCM and no 256 MiB cap on this path any more -- a file
        // of any length streams in ~256 KiB per channel. Loop,
        // seek, position and end semantics are in OpenAlChannel
        // and docs/linux-audio.md.
        OpenAlBuffer* buffer = new OpenAlBuffer(is3D);
        if (!buffer->openStream(path))
        {
            lastError_ = buffer->lastError();
            delete buffer;
            return false;
        }
        lastError_.clear();
        *out = buffer;
        return true;
    }

    virtual bool play(Buffer* buffer, bool paused, Channel** out)
    {
        *out = NULL;
        OpenAlBuffer* openAlBuffer = dynamic_cast<OpenAlBuffer*>(buffer);
        if (!openAlBuffer)
        {
            lastError_ = "play: not an OpenAL sound buffer";
            return false;
        }
        if (maxChannels_ > 0 &&
            static_cast<int>(channels_.size()) >= maxChannels_)
        {
            std::ostringstream ss;
            ss << "play: voice budget exceeded (" << maxChannels_
               << " channels); FMOD would virtualize, OpenAL sources "
                  "are real";
            lastError_ = ss.str();
            return false;
        }
        float defaultFrequency = 0.0f;
        openAlBuffer->defaultFrequency(defaultFrequency);
        OpenAlChannel* channel = new OpenAlChannel(
            this, openAlBuffer->is3D(), defaultFrequency, rolloffScale_);
        if (!channel->init(*openAlBuffer))
        {
            lastError_ = channel->lastError();
            delete channel;
            return false;
        }
        channels_.insert(channel);
        if (!paused && !channel->setPaused(false))
        {
            lastError_ = channel->lastError();
            channels_.erase(channel);
            delete channel;
            return false;
        }
        *out = channel;
        return true;
    }

    virtual bool createDistortionEffect(float level, Effect** out)
    {
        *out = NULL;
        std::ostringstream ss;
        ss << "createDistortionEffect: OpenAL EFX distortion is not "
              "implemented yet (level "
           << level << ", Phase 16 DSP parity must be tuned by ear)";
        lastError_ = ss.str();
        return false;
    }

    virtual bool createCustomEffect(void*, Effect** out)
    {
        *out = NULL;
        lastError_ = "createCustomEffect: custom DSP descriptions are "
                     "FMOD-specific; no OpenAL equivalent";
        return false;
    }

    virtual const std::string& lastError() const { return lastError_; }

private:
    OpenALBackend::Device device_;
    std::set<OpenAlChannel*> channels_;
    bool opened_;
    int maxChannels_;
    float masterVolume_;
    bool muted_;
    float rolloffScale_;
    mutable std::string lastError_;
};

OpenAlChannel::~OpenAlChannel()
{
    if (system_)
        system_->unregisterChannel(this);
    // Destroy the source before releasing the streaming slot
    // buffers: deleting a buffer still queued on a source is an
    // OpenAL error and leaks the buffer. Member destruction order
    // alone would release the slots first, hence the explicit
    // calls. Note the difference from FMOD, where deleting the
    // wrapper detached and let the voice finish: an OpenAL source
    // cannot outlive its owner, so releasing a channel stops it.
    // SoundChannel only releases channels it is done with
    // (stop/teardown/replace).
    source_.destroy();
    for (int i = 0; i < kStreamBufferCount; ++i)
        streamSlots_[i].release();
    reader_.close();
}

} // namespace

System* createSystem()
{
    return new OpenAlSystem();
}

const char* backendName()
{
    return "OpenAL Soft";
}

} // namespace SoundBackend
} // namespace Soundscape
} // namespace RBX

#endif // RBX_LINUX && RBX_AUDIO_OPENAL
