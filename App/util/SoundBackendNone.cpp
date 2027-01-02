/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#include "stdafx.h"

// Silent-build implementation of the neutral sound backend
// (Phase 16), selected on Linux when RBX_AUDIO_BACKEND=none (no
// RBX_AUDIO_OPENAL define). This is not a fake backend: open() fails
// loudly with the reason, SoundService therefore stays disabled
// (enabled() == false, the same state as a machine with no sound
// driver), and every other operation fails the same way instead of
// reporting success for sound that was never played. The default
// Linux backend is OpenAL Soft; this exists so a build without the
// OpenAL package is an explicit choice, not a silent accident.

#include "util/SoundBackend.h"

#if RBX_SOUND_BACKEND_NONE

namespace RBX {
namespace Soundscape {
namespace SoundBackend {
namespace {

const char* const kNoneError =
	"no audio backend in this build (RBX_AUDIO_BACKEND=none); "
	"rebuild with -DRBX_AUDIO_BACKEND=openal and OpenAL Soft "
	"(libopenal-dev / openal / openal-soft-devel) for sound";

class NoneSystem : public System
{
public:
	NoneSystem() : lastError_(kNoneError) {}

	virtual bool open(int, bool, float, char*, int)
	{
		lastError_ = kNoneError;
		return false;
	}
	virtual bool version(unsigned int&) { return fail(); }
	virtual bool sampleRate(int&) { return fail(); }
	virtual bool cpuUsagePercent(float&, float&, float&, float&, float&)
	{
		return fail();
	}
	virtual bool memoryStats(int&, int&) { return fail(); }
	virtual bool channelsPlaying(int&) { return fail(); }
	virtual bool masterVolume(float&) { return fail(); }
	virtual bool setMasterVolume(float) { return fail(); }
	virtual bool masterMuted(bool&) { return fail(); }
	virtual bool setMasterMuted(bool) { return fail(); }
	virtual bool set3DSettings(float, float, float) { return fail(); }
	virtual bool setListener(const Vec3&, const Vec3&, const Vec3&,
		const Vec3&)
	{
		return fail();
	}
	virtual bool update() { return fail(); }
	virtual bool setReverb(int) { return fail(); }
	virtual bool createSoundFromMemory(const char*, std::size_t, bool,
		Buffer** out)
	{
		*out = NULL;
		return fail();
	}
	virtual bool createStreamFromFile(const char*, bool, Buffer** out)
	{
		*out = NULL;
		return fail();
	}
	virtual bool play(Buffer*, bool, Channel** out)
	{
		*out = NULL;
		return fail();
	}
	virtual bool createDistortionEffect(float, Effect** out)
	{
		*out = NULL;
		return fail();
	}
	virtual bool createCustomEffect(void*, Effect** out)
	{
		*out = NULL;
		return fail();
	}
	virtual const std::string& lastError() const { return lastError_; }

private:
	bool fail()
	{
		lastError_ = kNoneError;
		return false;
	}
	std::string lastError_;
};

} // namespace

System* createSystem()
{
	return new NoneSystem();
}

const char* backendName()
{
	return "none";
}

} // namespace SoundBackend
} // namespace Soundscape
} // namespace RBX

#endif // RBX_SOUND_BACKEND_NONE
