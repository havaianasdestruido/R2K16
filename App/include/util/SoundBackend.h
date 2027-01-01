/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#pragma once

// Neutral sound backend interface (Phase 16).
//
// Why this exists: FMOD types used to leak through the public sound
// headers -- SoundService.h included fmod.h/fmod.hpp/fmod_errors.h and
// hard-errored unless FMOD_VERSION == 0x00010702, Sound.h stored an
// FMOD::Sound*, SoundChannel.h an FMOD::Channel*, SoundEffect.h an
// FMOD::DSP* with attach/detach/createDSP taking FMOD::System*/Channel*.
// The repo ships no Linux FMOD binary (docs/linux-dependencies.md chose
// system OpenAL Soft as the default Linux backend, FMOD only as an
// optional user-supplied SDK), so every translation unit that included
// a sound header needed FMOD headers and the Linux build had nothing
// to link. This header is the seam: SoundService/SoundChannel/Sound/
// SoundEffect name only the opaque types below, and exactly one backend
// implementation is compiled per build:
//
//   RBX_SOUND_BACKEND_OPENAL  Linux + RBX_AUDIO_OPENAL (the default
//                             Linux selection; cmake/Modules/OpenAL.cmake
//                             defines RBX_AUDIO_OPENAL). Implemented in
//                             App/util/Linux/OpenALBackend.cpp on top of
//                             the Phase 15 OpenAL Soft device/buffer/
//                             source layer.
//   RBX_SOUND_BACKEND_NONE    Linux without RBX_AUDIO_OPENAL
//                             (RBX_AUDIO_BACKEND=none). Implemented in
//                             App/util/SoundBackendNone.cpp: opening the
//                             system fails loudly, so SoundService stays
//                             disabled instead of pretending to play.
//   RBX_SOUND_BACKEND_FMOD    Everywhere else (Windows/Android/macOS,
//                             including the .vcxproj/.xcodeproj builds
//                             that define neither RBX_LINUX nor
//                             RBX_AUDIO_OPENAL). Implemented in
//                             App/util/SoundBackendFmod.cpp, the only
//                             first-party sound file that includes FMOD
//                             headers; the 1.07.02 version pin lives
//                             there now, not in a public header.
//
// Contract:
//   - Ownership: createSystem() returns a heap System owned by the
//     caller (SoundService holds it in a shared_ptr; deleting it
//     releases the backend). Buffer/Channel/Effect objects returned
//     through the out-parameters are owned by the caller and must be
//     deleted by the caller; deleting a Channel stops/detaches that
//     voice, deleting a Buffer/Effect releases the backend object.
//     release() exists so callers that historically checked the
//     backend result (Sound::release, SoundEffect::detach) still can;
//     it is idempotent and the destructor calls it if needed.
//   - Errors: every operation returns bool. False means the work was
//     not done; lastError() on the object (or on the System for the
//     create* calls) holds a human-readable reason. Nothing in this
//     interface reports success for work it did not do: operations a
//     backend cannot perform yet (OpenAL: EFX reverb/distortion,
//     custom DSP, CPU/memory stats) return false with the reason
//     named. File/memory decoding is NOT in that list anymore: since
//     wave 7 the OpenAL backend decodes through system libsndfile
//     (App/util/Linux/AudioDecode.{h,cpp}, docs/linux-audio.md).
//   - Threading: the ended callback may run on a backend thread (FMOD)
//     or not at all (OpenAL has no callback; Channel::pollEnded() is
//     polled from SoundChannel::updateListenState on the job thread).
//     Callbacks must not assume the DataModel thread; the existing
//     SoundChannel::onChannelEnd already hops via submitTask.
//   - Units: positions/velocities are engine units (studs, studs/s),
//     volumes are linear 0..1, frequency is Hz, time positions are
//     milliseconds. Reverb is the SoundService::ReverbType ordinal,
//     passed as int so this header does not include SoundService.h.

#include <cstddef>
#include <string>

#if defined(RBX_LINUX) && defined(RBX_AUDIO_OPENAL)
#	define RBX_SOUND_BACKEND_OPENAL 1
#	define RBX_SOUND_BACKEND_FMOD 0
#	define RBX_SOUND_BACKEND_NONE 0
#elif defined(RBX_LINUX)
#	define RBX_SOUND_BACKEND_OPENAL 0
#	define RBX_SOUND_BACKEND_FMOD 0
#	define RBX_SOUND_BACKEND_NONE 1
#else
#	define RBX_SOUND_BACKEND_OPENAL 0
#	define RBX_SOUND_BACKEND_FMOD 1
#	define RBX_SOUND_BACKEND_NONE 0
#endif

namespace RBX {
namespace Soundscape {
namespace SoundBackend {

struct Vec3
{
	float x, y, z;
	Vec3() : x(0.0f), y(0.0f), z(0.0f) {}
	Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
};

class Buffer;
class Channel;
class Effect;
class System;

// Called when a non-looped channel reaches its end. userData is the
// pointer set with Channel::setUserData; channel is the wrapper that
// ended (identity comparison only -- the caller owns and deletes it).
typedef void (*EndedCallback)(void* userData, Channel* channel);

// One decoded/streaming sound asset (the old FMOD::Sound).
class Buffer
{
public:
	virtual ~Buffer() {}
	virtual bool release() = 0;
	virtual bool lengthMs(unsigned int& lengthMs) = 0;
	// Native playback rate in Hz; SoundChannel pitch is applied as
	// pitch * defaultFrequency, exactly as with FMOD getDefaults.
	virtual bool defaultFrequency(float& frequencyHz) = 0;
	virtual const std::string& lastError() const = 0;

protected:
	Buffer() {}

private:
	Buffer(const Buffer&);
	Buffer& operator=(const Buffer&);
};

// One DSP effect instance (the old FMOD::DSP). The only concrete
// effect the engine creates today is distortion; custom effects are
// backend-specific by definition (see System::createCustomEffect).
class Effect
{
public:
	virtual ~Effect() {}
	virtual bool release() = 0;
	virtual bool setBypass(bool bypass) = 0;
	// Distortion level 0..1. False on effects that are not distortion
	// and on backends without distortion support.
	virtual bool setDistortionLevel(float level) = 0;
	virtual const std::string& lastError() const = 0;

protected:
	Effect() {}

private:
	Effect(const Effect&);
	Effect& operator=(const Effect&);
};

// One playing voice (the old FMOD::Channel).
class Channel
{
public:
	virtual ~Channel() {}
	virtual bool setPaused(bool paused) = 0;
	virtual bool getPaused(bool& paused) = 0;
	virtual bool isPlaying(bool& playing) = 0;
	virtual bool getPositionMs(unsigned int& positionMs) = 0;
	virtual bool setPositionMs(unsigned int positionMs) = 0;
	virtual bool setVolume(float volume) = 0;
	virtual bool setFrequencyHz(float frequencyHz) = 0;
	virtual bool setLooping(bool looped) = 0;
	// FMOD channel priority for long sounds (they must not be stolen
	// by short ones). Backends without a priority model return false;
	// callers log and continue, the sound still plays.
	virtual bool setLongSoundPriority(bool longSound) = 0;
	virtual bool set3DAttributes(const Vec3& position, const Vec3& velocity) = 0;
	virtual bool set3DMinMaxDistance(float minDistance, float maxDistance) = 0;
	// false = inverse-distance rolloff (the default), true = linear.
	virtual bool setLinearRolloff(bool linear) = 0;
	virtual bool setUserData(void* userData) = 0;
	virtual bool getUserData(void** userData) = 0;
	virtual bool setEndedCallback(EndedCallback callback) = 0;
	// True exactly once when the voice has ended on a backend without
	// an ended callback (OpenAL). FMOD always returns false here: its
	// callback is authoritative and polling a finished FMOD channel
	// would only produce invalid-handle errors.
	virtual bool pollEnded() = 0;
	// Attach/detach an effect at the head of this channel's chain.
	// The caller keeps ownership of the effect.
	virtual bool addEffect(Effect* effect) = 0;
	virtual bool removeEffect(Effect* effect) = 0;
	virtual bool stop() = 0;
	virtual const std::string& lastError() const = 0;

protected:
	Channel() {}

private:
	Channel(const Channel&);
	Channel& operator=(const Channel&);
};

// The audio device + mixer (the old FMOD::System plus its master
// channel group, which is an implementation detail of the FMOD
// backend and no longer named by SoundService).
class System
{
public:
	virtual ~System() {}

	// Opens the default playback device. maxChannels is the voice
	// budget (FMOD init argument; OpenAL sources are created on
	// demand and the budget is recorded, not enforced -- see the
	// OpenAL implementation). profiling enables backend profiling
	// where supported. masterVolume is applied before returning.
	// deviceName (when non-NULL) receives the output device name for
	// diagnostics, truncated to deviceNameSize.
	virtual bool open(int maxChannels, bool profiling, float masterVolume,
		char* deviceName, int deviceNameSize) = 0;

	virtual bool version(unsigned int& version) = 0;
	virtual bool sampleRate(int& sampleRate) = 0;
	// CPU usage in percent (0..100), FMOD getCPUUsage semantics.
	virtual bool cpuUsagePercent(float& dsp, float& stream, float& geometry,
		float& update, float& total) = 0;
	virtual bool memoryStats(int& currentBytes, int& maxBytes) = 0;
	virtual bool channelsPlaying(int& value) = 0;

	virtual bool masterVolume(float& volume) = 0;
	virtual bool setMasterVolume(float volume) = 0;
	virtual bool masterMuted(bool& muted) = 0;
	virtual bool setMasterMuted(bool muted) = 0;

	// SoundService DopplerScale/DistanceFactor/RolloffScale.
	virtual bool set3DSettings(float dopplerScale, float distanceFactor,
		float rolloffScale) = 0;
	virtual bool setListener(const Vec3& position, const Vec3& velocity,
		const Vec3& forward, const Vec3& up) = 0;
	// Per-frame backend pump (FMOD System::update; on OpenAL this
	// refills the queued streaming buffers -- mixing itself is done
	// by the library).
	virtual bool update() = 0;
	// SoundService::ReverbType ordinal.
	virtual bool setReverb(int reverbType) = 0;

	// Asset creation. is3D selects positional playback. The memory
	// variant copies/decodes from the caller's buffer (the caller may
	// free it on return); the file variant may stream from disk on
	// FMOD and on OpenAL, where each channel decodes incrementally
	// through libsndfile into a queued-buffer pump refilled by
	// update() (docs/linux-audio.md). The memory variant decodes
	// whole, under a 256 MiB decoded-PCM cap, and fails loudly
	// over it.
	virtual bool createSoundFromMemory(const char* data, std::size_t length,
		bool is3D, Buffer** out) = 0;
	virtual bool createStreamFromFile(const char* path, bool is3D,
		Buffer** out) = 0;

	// Starts a voice for buffer, paused or playing, already routed
	// through the master volume/mute. The caller owns the channel;
	// the buffer must outlive the channel.
	virtual bool play(Buffer* buffer, bool paused, Channel** out) = 0;

	virtual bool createDistortionEffect(float level, Effect** out) = 0;
	// Backend-specific custom DSP. On FMOD, backendDescription must
	// point at an FMOD_DSP_DESCRIPTION (the caller includes the FMOD
	// headers itself) and the effect is attached to the master group,
	// preserving the old SoundService::createDSP behaviour. Other
	// backends return false: there is no portable custom-DSP
	// description, and inventing one is out of scope for Phase 16.
	virtual bool createCustomEffect(void* backendDescription, Effect** out) = 0;

	virtual const std::string& lastError() const = 0;

protected:
	System() {}

private:
	System(const System&);
	System& operator=(const System&);
};

// Creates the backend selected above. Never returns NULL: the NONE
// backend returns a system whose open() fails loudly.
System* createSystem();

// "FMOD", "OpenAL Soft" or "none", for logs and the stats item.
const char* backendName();

} // namespace SoundBackend
} // namespace Soundscape
} // namespace RBX
