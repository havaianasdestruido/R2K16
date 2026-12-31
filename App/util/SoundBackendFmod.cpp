/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#include "stdafx.h"

// FMOD implementation of the neutral sound backend (Phase 16).
//
// This is the only first-party sound translation unit that includes
// FMOD headers. Before Phase 16 the FMOD includes and the exact
// version pin lived in App/include/util/SoundService.h, so every file
// that included a sound header needed the FMOD SDK and Linux (which
// ships no FMOD binary in this repo) could not compile the sound
// layer at all. The pin moved here unchanged: this backend still
// requires FMOD 1.07.02 exactly, and a newer SDK (2.x) is a separate
// port, not something that compiles by accident.
//
// Behaviour preservation: the call sequences below are the ones
// SoundService/SoundChannel/Sound/SoundEffect used to make inline
// (driver selection, 48000 Hz software format, master channel group,
// reverb presets, distortion DSP at the head of the channel chain,
// ended callback through channel user data). The two deliberate
// differences are documented where they happen: the channel is added
// to the master group inside play() instead of by SoundChannel after
// callback setup (the channel is still paused at that point, so
// nothing audible changes), and deleting a Channel wrapper clears
// the FMOD user data so a late ended callback cannot dereference a
// dead SoundChannel.

#include "Util/SoundBackend.h"

#if RBX_SOUND_BACKEND_FMOD

#include "fmod.h"
#include "fmod.hpp"
#include "fmod_errors.h"
#include "fmod_dsp_effects.h"

#include <cstring>
#include <sstream>

#if FMOD_VERSION != 0x00010702
#	error Wrong version of fmod.
#endif

namespace RBX {
namespace Soundscape {
namespace SoundBackend {
namespace {

std::string fmodError(const char* operation, FMOD_RESULT result)
{
	std::ostringstream ss;
	ss << operation << ": FMOD " << static_cast<int>(result) << ": "
		<< FMOD_ErrorString(result);
	return ss.str();
}

// Records the error and returns whether the call succeeded, so call
// sites read as `return check("setVolume", channel_->setVolume(v));`
bool check(const char* operation, FMOD_RESULT result, std::string& lastError)
{
	if (result == FMOD_OK)
		return true;
	lastError = fmodError(operation, result);
	return false;
}

FMOD_VECTOR toFmodVector(const Vec3& v)
{
	FMOD_VECTOR result;
	result.x = v.x;
	result.y = v.y;
	result.z = v.z;
	return result;
}

class FmodBuffer : public Buffer
{
public:
	explicit FmodBuffer(FMOD::Sound* sound) : sound_(sound) {}
	virtual ~FmodBuffer() { release(); }

	FMOD::Sound* fmodSound() const { return sound_; }

	virtual bool release()
	{
		if (!sound_)
			return true;
		FMOD::Sound* sound = sound_;
		sound_ = NULL;
		return check("release sound", sound->release(), lastError_);
	}

	virtual bool lengthMs(unsigned int& length)
	{
		if (!sound_)
		{
			lastError_ = "lengthMs: sound already released";
			return false;
		}
		return check("getLength",
			sound_->getLength(&length, FMOD_TIMEUNIT_MS), lastError_);
	}

	virtual bool defaultFrequency(float& frequencyHz)
	{
		if (!sound_)
		{
			lastError_ = "defaultFrequency: sound already released";
			return false;
		}
		return check("getDefaults",
			sound_->getDefaults(&frequencyHz, NULL), lastError_);
	}

	virtual const std::string& lastError() const { return lastError_; }

private:
	FMOD::Sound* sound_;
	mutable std::string lastError_;
};

class FmodEffect : public Effect
{
public:
	explicit FmodEffect(FMOD::DSP* dsp) : dsp_(dsp) {}
	virtual ~FmodEffect() { release(); }

	FMOD::DSP* fmodDsp() const { return dsp_; }

	virtual bool release()
	{
		if (!dsp_)
			return true;
		FMOD::DSP* dsp = dsp_;
		dsp_ = NULL;
		return check("release effect", dsp->release(), lastError_);
	}

	virtual bool setBypass(bool bypass)
	{
		if (!dsp_)
		{
			lastError_ = "setBypass: effect already released";
			return false;
		}
		return check("setBypass", dsp_->setBypass(bypass), lastError_);
	}

	virtual bool setDistortionLevel(float level)
	{
		if (!dsp_)
		{
			lastError_ = "setDistortionLevel: effect already released";
			return false;
		}
		return check("set distortion level",
			dsp_->setParameterFloat(FMOD_DSP_DISTORTION_LEVEL, level),
			lastError_);
	}

	virtual const std::string& lastError() const { return lastError_; }

private:
	FMOD::DSP* dsp_;
	mutable std::string lastError_;
};

class FmodChannel : public Channel
{
	// What the FMOD channel user data actually points at. The old
	// code stored the SoundChannel* directly and the ended callback
	// recovered it; the wrapper also needs to hand the caller the
	// Channel* identity, so both ride in this struct, owned by the
	// wrapper. Deleting the wrapper clears the user data first, so
	// the callback can never see a dangling struct.
	struct UserData
	{
		void* user;
		FmodChannel* channel;
		EndedCallback callback;
		UserData() : user(NULL), channel(NULL), callback(NULL) {}
	};

public:
	explicit FmodChannel(FMOD::Channel* channel) : channel_(channel)
	{
		userData_.channel = this;
		if (channel_)
			channel_->setUserData(&userData_);
	}

	virtual ~FmodChannel()
	{
		if (channel_)
		{
			// Detach the callback plumbing. The FMOD channel object
			// itself is owned by FMOD and is not released here; if
			// it is still playing it finishes without us, exactly
			// as the old releaseChannel() behaved.
			channel_->setUserData(NULL);
			channel_->setCallback(NULL);
		}
	}

	FMOD::Channel* fmodChannel() const { return channel_; }

	virtual bool setPaused(bool paused)
	{
		return check("setPaused", channel_->setPaused(paused), lastError_);
	}

	virtual bool getPaused(bool& paused)
	{
		return check("getPaused", channel_->getPaused(&paused), lastError_);
	}

	virtual bool isPlaying(bool& playing)
	{
		return check("isPlaying", channel_->isPlaying(&playing), lastError_);
	}

	virtual bool getPositionMs(unsigned int& positionMs)
	{
		return check("getPosition",
			channel_->getPosition(&positionMs, FMOD_TIMEUNIT_MS), lastError_);
	}

	virtual bool setPositionMs(unsigned int positionMs)
	{
		return check("setPosition",
			channel_->setPosition(positionMs, FMOD_TIMEUNIT_MS), lastError_);
	}

	virtual bool setVolume(float volume)
	{
		return check("setVolume", channel_->setVolume(volume), lastError_);
	}

	virtual bool setFrequencyHz(float frequencyHz)
	{
		return check("setFrequency",
			channel_->setFrequency(frequencyHz), lastError_);
	}

	virtual bool setLooping(bool looped)
	{
		// The old SoundChannel::updateLooped mode dance, verbatim:
		// flip the loop bits without disturbing the rest of the mode
		// (3D rolloff bits live there too), then set the loop count.
		FMOD_MODE mode;
		if (!check("getMode", channel_->getMode(&mode), lastError_))
			return false;
		mode |= (looped ? FMOD_LOOP_NORMAL : FMOD_LOOP_OFF);
		mode &= (looped ? ~FMOD_LOOP_OFF : ~FMOD_LOOP_NORMAL);
		if (!check("setMode", channel_->setMode(mode), lastError_))
			return false;
		return check("setLoopCount",
			channel_->setLoopCount(looped ? -1 : 0), lastError_);
	}

	virtual bool setLongSoundPriority(bool longSound)
	{
		// FMOD default channel priority is 128; long sounds got
		// 128 - 16 so short sounds cannot steal their channels.
		return check("setPriority",
			channel_->setPriority(longSound ? 128 - 16 : 128), lastError_);
	}

	virtual bool set3DAttributes(const Vec3& position, const Vec3& velocity)
	{
		FMOD_VECTOR pos = toFmodVector(position);
		FMOD_VECTOR vel = toFmodVector(velocity);
		return check("set3DAttributes",
			channel_->set3DAttributes(&pos, &vel), lastError_);
	}

	virtual bool set3DMinMaxDistance(float minDistance, float maxDistance)
	{
		return check("set3DMinMaxDistance",
			channel_->set3DMinMaxDistance(minDistance, maxDistance),
			lastError_);
	}

	virtual bool setLinearRolloff(bool linear)
	{
		return check("setMode rolloff",
			channel_->setMode(linear ? FMOD_3D_LINEARROLLOFF
				: FMOD_3D_INVERSEROLLOFF),
			lastError_);
	}

	virtual bool setUserData(void* userData)
	{
		userData_.user = userData;
		return true;
	}

	virtual bool getUserData(void** userData)
	{
		*userData = userData_.user;
		return true;
	}

	virtual bool setEndedCallback(EndedCallback callback)
	{
		userData_.callback = callback;
		return check("setCallback",
			channel_->setCallback(&FmodChannel::channelControlCallback),
			lastError_);
	}

	virtual bool pollEnded()
	{
		// The FMOD ended callback is authoritative (see header).
		return false;
	}

	virtual bool addEffect(Effect* effect)
	{
		FmodEffect* fmodEffect = dynamic_cast<FmodEffect*>(effect);
		if (!fmodEffect || !fmodEffect->fmodDsp())
		{
			lastError_ = "addEffect: not an FMOD effect";
			return false;
		}
		return check("addDSP",
			channel_->addDSP(FMOD_CHANNELCONTROL_DSP_HEAD,
				fmodEffect->fmodDsp()),
			lastError_);
	}

	virtual bool removeEffect(Effect* effect)
	{
		FmodEffect* fmodEffect = dynamic_cast<FmodEffect*>(effect);
		if (!fmodEffect || !fmodEffect->fmodDsp())
		{
			lastError_ = "removeEffect: not an FMOD effect";
			return false;
		}
		return check("removeDSP",
			channel_->removeDSP(fmodEffect->fmodDsp()), lastError_);
	}

	virtual bool stop()
	{
		return check("stop", channel_->stop(), lastError_);
	}

	virtual const std::string& lastError() const { return lastError_; }

private:
	static FMOD_RESULT F_CALLBACK channelControlCallback(
		FMOD_CHANNELCONTROL* channelControl,
		FMOD_CHANNELCONTROL_TYPE type,
		FMOD_CHANNELCONTROL_CALLBACK_TYPE callbackType,
		void* /*commandData1*/, void* /*commandData2*/)
	{
		if (type == FMOD_CHANNELCONTROL_CHANNEL &&
			callbackType == FMOD_CHANNELCONTROL_CALLBACK_END)
		{
			// TODO (carried over from the old callbackChannelEnd):
			// not all channels call this, which is why some sounds
			// were reported as leaked by getSoundStats().
			FMOD_CHANNEL* channel =
				reinterpret_cast<FMOD_CHANNEL*>(channelControl);
			UserData* userData = NULL;
			FMOD_RESULT result = FMOD_Channel_GetUserData(channel,
				reinterpret_cast<void**>(&userData));
			if (result == FMOD_OK && userData && userData->callback)
				userData->callback(userData->user, userData->channel);
		}
		return FMOD_OK;
	}

	FMOD::Channel* channel_;
	UserData userData_;
	mutable std::string lastError_;
};

// Reverb presets by SoundService::ReverbType ordinal (NoReverb ..
// UnderWater), moved verbatim from SoundService.cpp -- including
// Room mapping to the padded-cell preset, which is what the old code
// did; changing it is a tuning decision, not part of this port.
const FMOD_REVERB_PROPERTIES& reverbPreset(int reverbType)
{
	static FMOD_REVERB_PROPERTIES presets[23];
	static bool initialized = false;
	if (!initialized)
	{
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_OFF; presets[0] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_GENERIC; presets[1] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_PADDEDCELL; presets[2] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_PADDEDCELL; presets[3] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_BATHROOM; presets[4] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_LIVINGROOM; presets[5] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_STONEROOM; presets[6] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_AUDITORIUM; presets[7] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_CONCERTHALL; presets[8] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_CAVE; presets[9] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_ARENA; presets[10] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_HANGAR; presets[11] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_CARPETTEDHALLWAY; presets[12] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_HALLWAY; presets[13] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_STONECORRIDOR; presets[14] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_ALLEY; presets[15] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_FOREST; presets[16] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_CITY; presets[17] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_MOUNTAINS; presets[18] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_QUARRY; presets[19] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_PLAIN; presets[20] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_PARKINGLOT; presets[21] = p; }
		{ FMOD_REVERB_PROPERTIES p = FMOD_PRESET_UNDERWATER; presets[22] = p; }
		initialized = true;
	}
	if (reverbType < 0)
		reverbType = 0;
	if (reverbType > 22)
		reverbType = 22;
	return presets[reverbType];
}

class FmodSystem : public System
{
public:
	FmodSystem() : system_(NULL), channelMaster_(NULL) {}

	virtual ~FmodSystem()
	{
		// The old FMODSystemRelease deleter: release the system and
		// let FMOD clean up the master channel group with it (the
		// group was never released separately).
		if (system_)
			system_->release();
	}

	virtual bool open(int maxChannels, bool profiling, float masterVolume,
		char* deviceName, int deviceNameSize)
	{
		if (system_)
		{
			lastError_ = "open: system already open";
			return false;
		}
		if (!check("System_Create", FMOD::System_Create(&system_),
				lastError_))
			return false;

		unsigned int version = 0;
		if (!check("getVersion", system_->getVersion(&version), lastError_))
			return failOpen();
		if (version < FMOD_VERSION)
		{
			lastError_ = "Incorrect FMODEX DLL version";
			return failOpen();
		}

		int numDrivers = 0;
		check("getNumDrivers", system_->getNumDrivers(&numDrivers),
			lastError_);
		if (numDrivers)
		{
			int driver = -1;
			check("setDriver", system_->setDriver(0), lastError_);
			check("getDriver", system_->getDriver(&driver), lastError_);
			if (driver >= 0 && deviceName && deviceNameSize > 0)
			{
				check("getDriverInfo",
					system_->getDriverInfo(driver, deviceName,
						deviceNameSize, NULL, NULL, NULL, NULL),
					lastError_);
			}
		}
		else
		{
			lastError_ = "No active sound driver detected";
			return failOpen();
		}

		FMOD_INITFLAGS flags = FMOD_INIT_NORMAL;
		if (profiling)
			flags |= FMOD_INIT_PROFILE_ENABLE;

		// Force stereo output so video recording is not confused by
		// more than 2 audio channels (old comment, still true).
		if (!check("setSoftwareFormat",
				system_->setSoftwareFormat(48000,
					FMOD_SPEAKERMODE_DEFAULT, 0),
				lastError_))
			return failOpen();
		// maxChannels is simultaneous voices, not output channels.
		if (!check("init", system_->init(maxChannels, flags, 0),
				lastError_))
			return failOpen();
		if (!check("createChannelGroup",
				system_->createChannelGroup(NULL, &channelMaster_),
				lastError_))
			return failOpen();
		channelMaster_->setVolume(masterVolume);
		return true;
	}

	virtual bool version(unsigned int& version)
	{
		return check("getVersion", system_->getVersion(&version),
			lastError_);
	}

	virtual bool sampleRate(int& sampleRate)
	{
		FMOD_SPEAKERMODE speakermode;
		int numRawSpeakers = 0;
		return check("getSoftwareFormat",
			system_->getSoftwareFormat(&sampleRate, &speakermode,
				&numRawSpeakers),
			lastError_);
	}

	virtual bool cpuUsagePercent(float& dsp, float& stream, float& geometry,
		float& update, float& total)
	{
		return check("getCPUUsage",
			system_->getCPUUsage(&dsp, &stream, &geometry, &update,
				&total),
			lastError_);
	}

	virtual bool memoryStats(int& currentBytes, int& maxBytes)
	{
		return check("Memory_GetStats",
			FMOD::Memory_GetStats(&currentBytes, &maxBytes), lastError_);
	}

	virtual bool channelsPlaying(int& value)
	{
		return check("getChannelsPlaying",
			system_->getChannelsPlaying(&value), lastError_);
	}

	virtual bool masterVolume(float& volume)
	{
		if (!channelMaster_)
		{
			lastError_ = "masterVolume: no master channel group";
			return false;
		}
		return check("getVolume", channelMaster_->getVolume(&volume),
			lastError_);
	}

	virtual bool setMasterVolume(float volume)
	{
		if (!channelMaster_)
		{
			lastError_ = "setMasterVolume: no master channel group";
			return false;
		}
		return check("setVolume", channelMaster_->setVolume(volume),
			lastError_);
	}

	virtual bool masterMuted(bool& muted)
	{
		if (!channelMaster_ || !masterGroupAlive())
		{
			lastError_ = "masterMuted: no master channel group";
			return false;
		}
		return check("getMute", channelMaster_->getMute(&muted),
			lastError_);
	}

	virtual bool setMasterMuted(bool muted)
	{
		if (!channelMaster_ || !masterGroupAlive())
		{
			lastError_ = "setMasterMuted: no master channel group";
			return false;
		}
		return check("setMute", channelMaster_->setMute(muted),
			lastError_);
	}

	virtual bool set3DSettings(float dopplerScale, float distanceFactor,
		float rolloffScale)
	{
		return check("set3DSettings",
			system_->set3DSettings(dopplerScale, distanceFactor,
				rolloffScale),
			lastError_);
	}

	virtual bool setListener(const Vec3& position, const Vec3& velocity,
		const Vec3& forward, const Vec3& up)
	{
		FMOD_VECTOR pos = toFmodVector(position);
		FMOD_VECTOR vel = toFmodVector(velocity);
		FMOD_VECTOR fwd = toFmodVector(forward);
		FMOD_VECTOR upVector = toFmodVector(up);
		return check("set3DListenerAttributes",
			system_->set3DListenerAttributes(0, &pos, &vel, &fwd,
				&upVector),
			lastError_);
	}

	virtual bool update()
	{
		return check("update", system_->update(), lastError_);
	}

	virtual bool setReverb(int reverbType)
	{
		FMOD_REVERB_PROPERTIES properties = reverbPreset(reverbType);
		return check("setReverbProperties",
			system_->setReverbProperties(0, &properties), lastError_);
	}

	virtual bool createSoundFromMemory(const char* data, std::size_t length,
		bool is3D, Buffer** out)
	{
		*out = NULL;
		FMOD_MODE mode = (is3D ? FMOD_3D : FMOD_DEFAULT) | FMOD_OPENMEMORY;
		FMOD_CREATESOUNDEXINFO info;
		std::memset(&info, 0, sizeof(info));
		info.cbsize = sizeof(info);
		info.length = static_cast<unsigned int>(length);
		FMOD::Sound* sound = NULL;
		if (!check("createSound",
				system_->createSound(data, mode, &info, &sound),
				lastError_))
			return false;
		*out = new FmodBuffer(sound);
		return true;
	}

	virtual bool createStreamFromFile(const char* path, bool is3D,
		Buffer** out)
	{
		*out = NULL;
		FMOD_MODE mode = (is3D ? FMOD_3D : FMOD_DEFAULT)
			| FMOD_CREATESTREAM;
		FMOD::Sound* sound = NULL;
		if (!check("createStream",
				system_->createStream(path, mode, NULL, &sound),
				lastError_))
			return false;
		*out = new FmodBuffer(sound);
		return true;
	}

	virtual bool play(Buffer* buffer, bool paused, Channel** out)
	{
		*out = NULL;
		FmodBuffer* fmodBuffer = dynamic_cast<FmodBuffer*>(buffer);
		if (!fmodBuffer || !fmodBuffer->fmodSound())
		{
			lastError_ = "play: not an FMOD sound buffer";
			return false;
		}
		FMOD::Channel* channel = NULL;
		if (!check("playSound",
				system_->playSound(fmodBuffer->fmodSound(), NULL, paused,
					&channel),
				lastError_))
			return false;
		// Route through the master group here (the channel is still
		// paused if the caller asked for that); SoundChannel used to
		// do this after wiring its callback, with the same result.
		if (channelMaster_)
			channel->setChannelGroup(channelMaster_);
		*out = new FmodChannel(channel);
		return true;
	}

	virtual bool createDistortionEffect(float level, Effect** out)
	{
		*out = NULL;
		FMOD::DSP* dsp = NULL;
		if (!check("createDSPByType",
				system_->createDSPByType(FMOD_DSP_TYPE_DISTORTION, &dsp),
				lastError_))
			return false;
		FmodEffect* effect = new FmodEffect(dsp);
		if (!effect->setDistortionLevel(level))
		{
			lastError_ = effect->lastError();
			delete effect;
			return false;
		}
		*out = effect;
		return true;
	}

	virtual bool createCustomEffect(void* backendDescription, Effect** out)
	{
		*out = NULL;
		if (!backendDescription)
		{
			lastError_ = "createCustomEffect: NULL FMOD_DSP_DESCRIPTION";
			return false;
		}
		// The old SoundService::createDSP, verbatim: create from the
		// caller's description, un-bypass, attach to the master group.
		FMOD::ChannelGroup* masterChannel = NULL;
		if (!check("getMasterChannelGroup",
				system_->getMasterChannelGroup(&masterChannel),
				lastError_))
			return false;
		FMOD::DSP* dsp = NULL;
		if (!check("createDSP",
				system_->createDSP(
					static_cast<FMOD_DSP_DESCRIPTION*>(backendDescription),
					&dsp),
				lastError_))
			return false;
		FmodEffect* effect = new FmodEffect(dsp);
		if (!effect->setBypass(false) ||
			!check("addDSP master", masterChannel->addDSP(0, dsp),
				lastError_))
		{
			if (lastError_.empty())
				lastError_ = effect->lastError();
			delete effect;
			return false;
		}
		*out = effect;
		return true;
	}

	virtual const std::string& lastError() const { return lastError_; }

private:
	bool failOpen()
	{
		// The old openFmod threw and reset the shared_ptr, releasing
		// the half-open system. Same here: no half-open backend is
		// left for callers to trip over.
		if (system_)
		{
			system_->release();
			system_ = NULL;
			channelMaster_ = NULL;
		}
		return false;
	}

	// The old isMuted/muteAllChannels guard: only trust the master
	// group while its system object is still reachable.
	bool masterGroupAlive()
	{
		FMOD::System* systemCheck = NULL;
		FMOD_RESULT result =
			channelMaster_->getSystemObject(&systemCheck);
		return result == FMOD_OK && systemCheck != NULL;
	}

	FMOD::System* system_;
	FMOD::ChannelGroup* channelMaster_;
	mutable std::string lastError_;
};

} // namespace

System* createSystem()
{
	return new FmodSystem();
}

const char* backendName()
{
	return "FMOD";
}

} // namespace SoundBackend
} // namespace Soundscape
} // namespace RBX

#endif // RBX_SOUND_BACKEND_FMOD
