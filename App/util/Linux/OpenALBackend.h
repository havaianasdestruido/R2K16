/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#pragma once

// Linux OpenAL Soft audio backend core (Phase 15/16).
//
// Why this exists and what it is not:
// docs/linux-dependencies.md chose system OpenAL Soft as the default
// Linux backend (FMOD only as an optional user-supplied SDK; this repo
// ships no Linux FMOD binary, and SDL_mixer was rejected). The existing
// sound interface cannot be re-pointed at OpenAL in one step: FMOD
// types leak through App/include/util/SoundService.h (shared_ptr<
// FMOD::System>, FMOD::ChannelGroup*, FMOD_DSP_DESCRIPTION, a hard
// #error unless FMOD_VERSION == 0x00010702), Sound.h (FMOD::Sound*),
// SoundChannel.h (FMOD::Channel*) and SoundEffect.h (FMOD::DSP*,
// attach/detach/createDSP taking FMOD::System*/Channel*). Removing
// those from the headers is the Phase 16 abstraction work.
//
// Phase 16 update: the abstraction now exists
// (App/include/util/SoundBackend.h) and OpenALBackend.cpp implements
// it on top of this layer, so SoundService/SoundChannel/Sound/
// SoundEffect are wired to OpenAL on Linux. This file remains the
// small FMOD-free device/buffer/source layer underneath, covering
// what maps directly from SoundService/SoundChannel semantics
// (listener, master gain, 3D position/velocity, min/max distance,
// volume, pitch, looping, play/pause/stop, playback offset). It
// deliberately does NOT pretend to cover the rest:
//   - no reverb (SoundService::ReverbType) and no distortion
//     (DistortionSoundEffect) -- those need OpenAL EFX effect slots
//     and parameter tuning, and applyReverb()/applyDistortion() fail
//     loudly until then.
//
// Decoding is wired (wave 7) and streaming is real (wave 8):
// OpenAL plays PCM only, so the system-libsndfile decoder in
// AudioDecode.{h,cpp} (docs/linux-audio-decode.md) feeds it.
// createSoundFromMemory() decodes whole-buffer through
// Buffer::decodeMemory()/loadPcm(), capped by
// AudioDecode::DecodeOptions::maxPcmBytes (256 MiB).
// createStreamFromFile() no longer decodes whole-file under that
// cap: each playing channel owns an AudioDecode::StreamReader and
// a queue of OpenAL buffers refilled by the pump in
// System::update(), so a file of any length streams in constant
// memory, with manual loop wrap at EOF (AL_LOOPING does not loop
// queued buffers), decoder seek, and position translated from the
// queue offset. See docs/linux-audio.md for the semantics and the
// limits that remain.
//
// Error model: every operation returns bool (or a queryable state) and
// records a human-readable message in lastError() on failure. No
// operation reports success for work it did not do.

#include <cstddef>
#include <string>

namespace RBX {
namespace Soundscape {
namespace OpenALBackend {

// PCM sample formats loadPcm() accepts. Channel count is part of the
// format because OpenAL buffers are typed that way; note OpenAL only
// spatializes mono sources, so 3D sounds must be mono (the FMOD path
// had the same practical constraint via FMOD_3D mono downmix rules
// differing per asset -- callers must not assume stereo 3D works).
enum PcmFormat
{
    PcmMono8,
    PcmMono16,
    PcmStereo8,
    PcmStereo16
};

enum SourceState
{
    SourceInitial,
    SourcePlaying,
    SourcePaused,
    SourceStopped,
    SourceUnknown // no source, or OpenAL reported an error
};

struct Vec3
{
    float x, y, z;
    Vec3() : x(0.0f), y(0.0f), z(0.0f) {}
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
};

// Owns the OpenAL device + context. One per process is the expected
// use (SoundService is a singleton service); constructing more than
// one and making contexts current on multiple threads is the caller's
// problem, exactly as with alcMakeContextCurrent generally.
class Device
{
public:
    Device();
    ~Device();

    // Opens the default playback device and makes a context current.
    // deviceName == NULL means the system default (PipeWire/PulseAudio/
    // ALSA selection is OpenAL Soft's job, not ours).
    bool open(const char* deviceName = NULL);
    void close();
    bool isOpen() const { return device_ != NULL; }

    // SoundService equivalents: setMasterVolume/getMasterVolume map to
    // listener gain; setListener/getListenCFrame map to listener
    // position/velocity/orientation (forward + up, both normalized by
    // OpenAL; a zero forward vector is rejected here instead of
    // silently producing undefined panning).
    bool setMasterGain(float gain);
    float masterGain() const;
    bool setListenerPosition(const Vec3& position);
    bool setListenerVelocity(const Vec3& velocity);
    bool setListenerOrientation(const Vec3& forward, const Vec3& up);

    // SoundService dopplerscale / distancefactor / rolloffscale.
    // OpenAL has doppler factor and speed of sound but no direct
    // distance-factor knob: distance factor is folded into source
    // reference distances by callers (see Source::setDistances), so
    // only doppler is applied here; the other two are stored for the
    // Phase 16 wiring and reported, not silently dropped.
    bool setDopplerFactor(float factor);
    void setDistanceFactor(float factor) { distanceFactor_ = factor; }
    float distanceFactor() const { return distanceFactor_; }
    void setRolloffScale(float scale) { rolloffScale_ = scale; }
    float rolloffScale() const { return rolloffScale_; }

    int sampleRate() const; // context output rate, 0 if not open
    std::string deviceName() const; // "" if not open

    // SoundService distancefactor: engine units per metre. Listener
    // and source positions stay in engine units, so the speed of
    // sound is scaled by the same factor to keep doppler ratios
    // (velocity / speed of sound) identical to the FMOD path.
    bool setSpeedOfSound(float unitsPerSecond);

    const std::string& lastError() const { return lastError_; }

private:
    Device(const Device&);
    Device& operator=(const Device&);

    bool fail(const char* operation); // records AL/ALC error, returns false

    void* device_;  // ALCdevice*, kept void* so this header needs no AL headers
    void* context_; // ALCcontext*
    float distanceFactor_;
    float rolloffScale_;
    mutable std::string lastError_;
};

// One decoded sound in an OpenAL buffer (the FMOD::Sound analogue
// for the static/memory path). Streaming channels use several of
// these as queue slots, refilled chunk by chunk; the asset-level
// streaming state lives in OpenALBackend.cpp's SoundBackend layer,
// not here.
class Buffer
{
public:
    Buffer();
    ~Buffer();

    // Uploads already-decoded interleaved PCM. data may be freed by
    // the caller afterwards (OpenAL copies it).
    bool loadPcm(PcmFormat format, const void* data, std::size_t byteCount,
                 int sampleRate);

    // Decodes a whole file / memory buffer with libsndfile
    // (AudioDecode) and uploads it via loadPcm(). downmixToMono
    // averages all channels into one; the SoundBackend layer sets it
    // for 3D sounds because OpenAL only spatialises mono sources, so
    // a stereo 3D asset would otherwise play head-locked. Without it,
    // mono/stereo keep their channels and a >2-channel asset is
    // retried once downmixed (OpenAL core buffers have no layout for
    // it; playing it mono beats failing the load). Corrupt,
    // unsupported, empty and over-cap input fail with the cause in
    // lastError(); never a silent/empty buffer pretending it loaded.
    // The memory variant borrows the caller's buffer for the call
    // only. Both fail loudly in a build without
    // RBX_AUDIO_DECODE_SNDFILE (cmake/Modules/SndFile.cmake defines
    // it whenever the OpenAL backend is selected).
    bool decodeFile(const char* path, bool downmixToMono = false);
    bool decodeMemory(const void* data, std::size_t size,
                      bool downmixToMono = false);

    void release();
    bool isLoaded() const { return buffer_ != 0; }
    // Raw ALuint (0 = none), for queue bookkeeping: unqueueBuffers
    // reports ids, and the streaming pump maps them back to slots.
    unsigned int id() const { return buffer_; }
    double durationSeconds() const { return durationSeconds_; }
    int sampleRate() const { return sampleRate_; } // 0 if not loaded
    const std::string& lastError() const { return lastError_; }

private:
    Buffer(const Buffer&);
    Buffer& operator=(const Buffer&);
    friend class Source;

    unsigned int buffer_; // ALuint, 0 = none
    double durationSeconds_;
    int sampleRate_;
    mutable std::string lastError_;
};

// One playing voice (the FMOD::Channel analogue for the subset
// SoundChannel actually drives: volume, pitch, looped, min/max
// distance, 3D position, play/pause/stop, time position).
class Source
{
public:
    Source();
    ~Source();

    bool create(); // requires a current context (Device::open first)
    void destroy();
    bool isCreated() const { return source_ != 0; }

    bool attachBuffer(const Buffer& buffer);
    // Streaming queue primitives (the pump in OpenALBackend.cpp's
    // SoundBackend layer drives these; this layer stays a thin,
    // honest wrapper). queueBuffer appends one loaded buffer to the
    // source queue: the source must not have a static buffer
    // attached (detachBuffer first) and AL_LOOPING must be off --
    // OpenAL does not loop queued buffers, the pump wraps the
    // decoder itself. A queued buffer's data must not be replaced
    // (Buffer::loadPcm) until it has been unqueued again.
    bool queueBuffer(const Buffer& buffer);
    // Removes count processed buffers, writing their ids to
    // bufferIds. Only buffers OpenAL reports processed may be
    // unqueued while playing; after stop() all queued buffers are
    // processed, which is how seek/stop drain the queue.
    bool unqueueBuffers(unsigned int* bufferIds, int count);
    int buffersProcessed() const; // -1 on error/no source
    int buffersQueued() const;    // -1 on error/no source
    // Playback position in frames relative to the beginning of all
    // queued buffers (OpenAL 1.1 offset semantics; for a static
    // buffer, relative to that buffer). -1 on error/no source.
    // The pump translates this through its per-buffer frame records
    // into a file position; the raw value alone is not one.
    int sampleOffsetFrames() const;
    bool detachBuffer(); // AL_BUFFER = 0; queue must be empty
    bool play();
    bool pause();
    bool stop();
    SourceState state() const;
    bool isPlaying() const { return state() == SourcePlaying; }

    bool setLooping(bool looped);
    bool setGain(float gain);   // SoundChannel volume
    bool setPitch(float pitch); // SoundChannel pitch (frequency ratio)
    bool setPosition(const Vec3& position);
    bool setVelocity(const Vec3& velocity);
    // SoundChannel minDistance/maxDistance (+ rollOff mode): maps to
    // AL_REFERENCE_DISTANCE / AL_MAX_DISTANCE. OpenAL's inverse-distance
    // model is the default; Linear rolloff has no exact OpenAL twin
    // (AL_LINEAR_DISTANCE_CLAMPED is the closest) and selecting it is
    // reported via lastError() as an approximation, not hidden.
    bool setDistances(float minDistance, float maxDistance, bool linearRolloff);
    bool setRelative(bool relative); // head-locked (2D/UI) sounds
    bool setRolloffFactor(float factor); // SoundService rolloffscale

    bool setOffsetSeconds(float seconds);
    float offsetSeconds() const;

    // NOT IMPLEMENTED (OpenAL EFX): always fail loudly. See header.
    bool applyReverb(int reverbType);       // SoundService::ReverbType
    bool applyDistortion(float level);      // DistortionSoundEffect level

    const std::string& lastError() const { return lastError_; }

private:
    Source(const Source&);
    Source& operator=(const Source&);

    bool fail(const char* operation) const;

    unsigned int source_; // ALuint, 0 = none
    mutable std::string lastError_;
};

} // namespace OpenALBackend
} // namespace Soundscape
} // namespace RBX
