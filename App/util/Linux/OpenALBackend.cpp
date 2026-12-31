/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */

// Linux OpenAL Soft backend core; see OpenALBackend.h for scope and
// for what is deliberately not implemented (decoding, EFX effects,
// SoundService wiring). Compiled only on Linux: the CMakeLists.txt in
// this directory creates the SoundOpenAL OBJECT library under
// RBX_LINUX, and the guard below keeps the translation unit empty if
// it is ever globbed into a non-Linux build by mistake.

#if defined(RBX_LINUX) && defined(RBX_AUDIO_OPENAL)

#include "OpenALBackend.h"

#include <AL/al.h>
#include <AL/alc.h>

#include <cmath>
#include <sstream>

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

// ---------------------------------------------------------------- Buffer

Buffer::Buffer() : buffer_(0), durationSeconds_(0.0)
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
    lastError_.clear();
    return true;
}

bool Buffer::decodeFile(const char* path)
{
    // Honest failure, per the no-fake-stubs rule: OpenAL has no file
    // decoding and no decoder library is linked yet. The decision
    // (system libsndfile vs vendored single-file decoders, after
    // inventorying content/ asset formats) is recorded in
    // docs/linux-dependencies.md and remains Phase 16 work.
    lastError_ = std::string("Buffer::decodeFile: not implemented "
                             "(no audio decoder linked yet); cannot load ") +
                 (path ? path : "(null)");
    return false;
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
} // namespace Soundscape
} // namespace RBX

#endif // RBX_LINUX && RBX_AUDIO_OPENAL
