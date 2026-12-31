/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */
#include "stdafx.h"

#include "Util/SoundService.h"

#include "Util/SoundChannel.h"
#include "V8DataModel/ContentProvider.h"

#include "V8DataModel/DataModel.h"
#include "V8DataModel/Workspace.h"
#include "V8DataModel/PartInstance.h"
#include "V8DataModel/Camera.h"

#include "util/standardout.h"
#include "V8DataModel/GameSettings.h"
#include "V8DataModel/DebugSettings.h"
#include "V8DataModel/PlayerGui.h"
#include "V8DataModel/GameBasicSettings.h"
#include "Network/Players.h"

#include "FastLog.h"
#include "rbx/RbxDbgInfo.h"

// Historical fast-int name kept so existing configuration still
// applies; it is the backend voice budget on every backend.
FASTINTVARIABLE(FMODSoundChannels, 100);

using namespace RBX;
using namespace RBX::Soundscape;

// Log group name kept as FMOD for existing log configuration; it
// now carries sound-backend errors on every backend.
LOGVARIABLE(FMOD, 0)
LOGVARIABLE(Sound, 0)
DYNAMIC_LOGVARIABLE(SoundTiming, 0)
DYNAMIC_LOGVARIABLE(SoundTrace, 0)

FASTFLAGVARIABLE(DebugBreakOnFMODErrors, true)

namespace
{
void writeBackendLog(const char *error, const std::string &operation, const void *parent, const void *backendObject)
{
    std::stringstream ss;
    ss << "Sound backend (" << SoundBackend::backendName() << ") object: " << backendObject << ", parent: " << parent << ", operation: " << operation << ", error: " << error;
    FASTLOGS(FLog::FMOD, "%s", ss.str().c_str());
}
} // namespace

namespace RBX
{
namespace Soundscape
{
const char* const sSoundService = "SoundService";
const char* const sSoundChannel = "Sound";

bool SoundService::soundDisabled = false;

} // namespace Soundscape

namespace Reflection
{
template<>
EnumDesc<ReverbType>::EnumDesc()
	:EnumDescriptor("ReverbType")
{
	addPair(NoReverb, "NoReverb");
	addPair(GenericReverb, "GenericReverb");
	addPair(PaddedCell, "PaddedCell");
	addPair(Room, "Room");
	addPair(Bathroom, "Bathroom");
	addPair(LivingRoom, "LivingRoom");
	addPair(StoneRoom, "StoneRoom");
	addPair(Auditorium, "Auditorium");
	addPair(ConcertHall, "ConcertHall");
	addPair(Cave, "Cave");
	addPair(Arena, "Arena");
	addPair(Hangar, "Hangar");
	addPair(CarpettedHallway, "CarpettedHallway");
	addPair(Hallway, "Hallway");
	addPair(StoneCorridor, "StoneCorridor");
	addPair(Alley, "Alley");
	addPair(Forest, "Forest");
	addPair(City, "City");
	addPair(Mountains, "Mountains");
	addPair(Quarry, "Quarry");
	addPair(Plain, "Plain");
	addPair(ParkingLot, "ParkingLot");
	addPair(SewerPipe, "SewerPipe");
	addPair(UnderWater, "UnderWater");
}
template<>
EnumDesc<ListenerType>::EnumDesc()
	:EnumDescriptor("ListenerType")
{
	addPair(CameraListener, "Camera");
	addPair(CFrame, "CFrame");
	addPair(ObjectPosition, "ObjectPosition");
	addPair(ObjectCFrame, "ObjectCFrame");
}
template<>
RBX::Soundscape::ListenerType& Variant::convert<RBX::Soundscape::ListenerType>(void)
{
	return genericConvert<RBX::Soundscape::ListenerType>();
}
} //namespace Reflection
template<>
bool StringConverter<RBX::Soundscape::ListenerType>::convertToValue(const std::string& text, RBX::Soundscape::ListenerType& value)
{
	return Reflection::EnumDesc<RBX::Soundscape::ListenerType>::singleton().convertToValue(text.c_str(),value);
}
} //namespace RBX

static const Time::Interval gcTime(5);		// GC the sounds every 5 seconds
static const float decay = 0.7;

Reflection::BoundProp<float> SoundService::prop_dopplerscale("DopplerScale", category_Data, &SoundService::dopplerscale, &SoundService::on3DSettingChanged);
Reflection::BoundProp<float> SoundService::prop_distancefactor("DistanceFactor", category_Data, &SoundService::distancefactor, &SoundService::on3DSettingChanged);
Reflection::BoundProp<float> SoundService::prop_rolloffscale("RolloffScale", category_Data, &SoundService::rolloffscale, &SoundService::on3DSettingChanged);
Reflection::EnumPropDescriptor<SoundService, ReverbType> SoundService::prop_AmbientReverb("AmbientReverb", category_Data, &SoundService::getAmbientReverb, &SoundService::setAmbientReverb);
Reflection::BoundFuncDesc<SoundService, void(SoundType)> func_playSound(&SoundService::playSound, "PlayStockSound", "sound", Security::RobloxScript);
Reflection::BoundFuncDesc<SoundService, void(ListenerType, shared_ptr<const RBX::Reflection::Tuple>)> func_setListener(&SoundService::setListener, "SetListener", "listenerType", "listener", Security::None);
Reflection::BoundFuncDesc<SoundService, shared_ptr<const RBX::Reflection::Tuple>()> func_getListener(&SoundService::getListener, "GetListener", Security::None);

SoundService::SoundService()
	:dopplerscale(1.0f) 
	,distancefactor(10.0f)
	,rolloffscale(1.0f)
	,ambientReverb(NoReverb)
	,currentListenerType(CameraListener)
    ,masterChannelFadeTimeMsec(0)
	,masterChannelFadeStatus(FADE_STATUS_NONE)
	,initialized(false)
    ,muted(false)
{
	setName(sSoundService);
}

unsigned int SoundService::getBackendVersion() const
{
    unsigned int version = 0;
    if (system)
        system->version(version); // 0 where the backend has no version word
    return version;
}

void SoundService::openBackend()
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::openBackend(%p)", this);
	if (!soundDisabled && RBX::GameSettings::singleton().soundEnabled)
	{
		try
        {
            FASTLOG(FLog::Sound, "Opening sound backend...");

            system.reset(SoundBackend::createSystem());

            // Driver selection, format negotiation and master
            // volume are backend work now (FMOD: driver 0, 48000 Hz
            // stereo, master channel group; OpenAL: default device,
            // listener gain; none: fails loudly below).
            if (!system->open(FInt::FMODSoundChannels,
                    DebugSettings::singleton().fmodProfiling,
                    RBX::GameBasicSettings::singleton().getMasterVolume(),
                    RBX::RbxDbgInfo::s_instance.AudioDeviceName,
                    DBG_STRING_MAX))
            {
                FASTLOG(FLog::Error, "Sound backend failed to open");
                StandardOut::singleton()->printf(MESSAGE_WARNING, "No active sound driver detected (%s: %s)", SoundBackend::backendName(), system->lastError().c_str());
                throw std::runtime_error(system->lastError());
            }

			// listen for master volume changes
			gameSettingsChangedConnection = RBX::GameBasicSettings::singleton().propertyChangedSignal.connect(boost::bind(&SoundService::gameSettingsChanged,this,_1));

			update3DSettings();
			if (ambientReverb!=NoReverb)
				updateAmbientReverb();

			initialized = true;

			FASTLOG(FLog::Sound, "Sound backend initialization complete!");
		}
		catch (const RBX::base_exception&)
		{
			initialized = false;

			// Failed to initialize sound system
			if (system)
			{
                system.reset();
			}
		}
	}
}

SoundBackend::Effect* SoundService::createCustomEffect(void* backendDescription)
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::createCustomEffect(%p)", this);
	SoundBackend::Effect* effect = NULL;
	try
	{
		StandardOut::singleton()->printf(MESSAGE_INFO, "SoundService::createCustomEffect: system value = %p, enabled value = %d", system.get(), (int)enabled());

		if (!system || !system->createCustomEffect(backendDescription, &effect))
		{
			// Loud, not silent: custom DSP is FMOD-specific and the
			// OpenAL/none backends have no equivalent.
			StandardOut::singleton()->printf(MESSAGE_ERROR, "SoundService::createCustomEffect: %s",
				system ? system->lastError().c_str() : "sound backend not open");
			return NULL;
		}
	}
	catch (const RBX::base_exception& ex)
	{
		StandardOut::singleton()->printf(MESSAGE_ERROR, "SoundService::createCustomEffect: %s", ex.what());
		if (effect)
		{
			effect->release();
			delete effect;
		}
		effect = NULL;
	}
	return effect;
}

int SoundService::getSampleRate()
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::getSampleRate(%p)", this);
	try
	{
		StandardOut::singleton()->printf(MESSAGE_INFO, "SoundService::getSampleRate: system value = %p, enabled value = %d", system.get(), (int)enabled());

		int samplerate = -1;
		if (!system || !system->sampleRate(samplerate))
		{
			StandardOut::singleton()->printf(MESSAGE_ERROR, "SoundService::getSampleRate: %s",
				system ? system->lastError().c_str() : "sound backend not open");
			return -1;
		}

		StandardOut::singleton()->printf(MESSAGE_INFO, "SoundService::getSampleRate: result = %d", samplerate);
		return samplerate;
	}
	catch (const RBX::base_exception& ex)
	{
		StandardOut::singleton()->printf(MESSAGE_ERROR, "SoundService::getSampleRate: %s", ex.what());
		return -1;
	}
}

SoundService::~SoundService()
{
	RBXASSERT(stockSounds.size()==0);
	RBXASSERT(loadedSounds.size()==0);
	RBXASSERT(loaded3DSounds.size()==0);
	RBXASSERT(!system);
	RBXASSERT(!soundJob);
}

static void releaseSound(const std::pair<SoundId, boost::shared_ptr<Sound> >& p)
{
	FASTLOGS(DFLog::SoundTrace, "releaseSound(%s)", p.first.c_str());
	p.second->release();	// Let the backend clean things up
}

void SoundService::closeBackend()
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::closeBackend(%p)", this);
	FASTLOG(FLog::Sound, "Closing sound backend.");

	gameSettingsChangedConnection.disconnect();

	// Effects must be released before the backend system is closed.
	for (SoundChannels::iterator it = soundChannels.begin(); it != soundChannels.end(); ++it)
		(*it)->clearEffects();

	stockSounds.clear();
	this->removeAllChildren();

	std::for_each(loadedSounds.begin(), loadedSounds.end(), releaseSound);
	std::for_each(loaded3DSounds.begin(), loaded3DSounds.end(), releaseSound);

	loadedSounds.clear();
	loaded3DSounds.clear();

	if (system)
	{
        system.reset();
	}

	initialized = false;

	FASTLOG(FLog::Sound, "Sound backend closed.");
}

void SoundService::updateAmbientReverb()
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::updateAmbientReverb(%p)", this);
	if (!system)
		return;

	// Reverb presets live in the backend (FMOD preset table; OpenAL
	// EFX presets are not implemented yet and fail loudly here,
	// except NoReverb which is a genuine no-op).
	checkBackendResultNoThrow(system->setReverb(static_cast<int>(ambientReverb)), "setReverb", this, system.get(), system->lastError());
}

void SoundService::update3DSettings()
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::update3DSettings(%p)", this);
	if (system)
		checkBackendResultNoThrow(system->set3DSettings(dopplerscale, distancefactor, rolloffscale), "set3DSettings", this, system.get(), system->lastError());
}

void SoundService::setAmbientReverb(const ReverbType& value)
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::setAmbientReverb(%p)", this);
	if (value!=ambientReverb)
	{
		ambientReverb = value;
		raisePropertyChanged(prop_AmbientReverb);
		updateAmbientReverb();
	}
}

void SoundService::setListener(ListenerType listenerType, shared_ptr<const RBX::Reflection::Tuple> value)
{
	if (!((value && value->values.size() > 0) || listenerType == CameraListener))
	{
		throw RBX::runtime_error("SoundService:SetListener called with an incorrect argument.");
		return;
	}

	if (listenerType == CFrame)
	{
		Reflection::ValueArray valueArray = value->values;
		Reflection::ValueArray::iterator tupleIter = valueArray.begin();
		if (tupleIter->isType<CoordinateFrame>())
		{
			currentListenerValues.listenCFrame = tupleIter->cast<CoordinateFrame>();
		}
		else
		{
			throw RBX::runtime_error("SoundService:SetListener value given is not a valid CFrame when given Enum.ListenerType.CFrame");
			return;
		}
	}
	else if (listenerType == ObjectPosition || listenerType == ObjectCFrame)
	{
		Reflection::ValueArray valueArray = value->values;
		Reflection::ValueArray::iterator tupleIter = valueArray.begin();
		if (tupleIter->isType<shared_ptr<Instance> >())
		{
			shared_ptr<Instance> instance = tupleIter->cast<shared_ptr<Instance> >();
			if (shared_ptr<IHasLocation> location = shared_dynamic_cast<IHasLocation>(instance))
			{
				currentListenerValues.listenObject = location;
			}
			else
			{
				throw RBX::runtime_error("SoundService:SetListener value given does not have a location");
				return;
			}
		}
		else
		{
			throw RBX::runtime_error("SoundService:SetListener value given is not a valid instance");
			return;
		}
	}
	currentListenerType = listenerType;
}

shared_ptr<const RBX::Reflection::Tuple> SoundService::getListener()
{
	shared_ptr<RBX::Reflection::Tuple> result(new RBX::Reflection::Tuple(2));
	result->values[0] = currentListenerType;
	if (currentListenerType == CFrame)
	{
		result->values[1] = currentListenerValues.listenCFrame;
	}
	else if (currentListenerType == ObjectPosition || currentListenerType == ObjectCFrame)
	{
		result->values[1] = shared_dynamic_cast<Instance>(currentListenerValues.listenObject);
	}
	return result;
}

void SoundService::playSound(SoundType soundType)
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::playSound(%p)", this);
	StockSounds::iterator iter = stockSounds.find(soundType);
	if (iter!=stockSounds.end())
	{
		if (DFLog::SoundTrace)
		{
			std::stringstream ss;
			ss << reinterpret_cast<void*>(iter->second.get()) << ") with soundId = " << iter->second->getSoundId().toString() << ", isLoaded = " << iter->second->isSoundLoaded();
			FASTLOGS(DFLog::SoundTrace, "SoundService::playSound(%s", ss.str().c_str());
		}
		iter->second->play();
	}
}

void SoundService::onServiceProvider(ServiceProvider* oldProvider, ServiceProvider* newProvider)
{
	FASTLOG3(DFLog::SoundTrace, "SoundService::onServiceProvider(%p, %p, %p)", this, oldProvider, newProvider);
	TaskScheduler::singleton().removeBlocking(soundJob);
	soundJob.reset();

	if (statsItem) {
		statsItem->setParent(NULL);
		statsItem.reset();
	}

	if (oldProvider)
		closeBackend();

	Super::onServiceProvider(oldProvider, newProvider);

	if (newProvider)
	{
		if (!soundDisabled)
		{
			openBackend();

			soundJob = shared_ptr<SoundJob>(new SoundJob(this));
			TaskScheduler::singleton().add(soundJob);
		}
	}

	Stats::StatsService* stats = ServiceProvider::create<Stats::StatsService>(newProvider);
	if (stats) {
		statsItem = SoundServiceStatsItem::create(this);
		statsItem->setParent(stats);
	}
}


bool SoundService::convert(const G3D::Vector3& src, SoundBackend::Vec3& dst)
{
	G3D::Vector3 filter = src;

	if (Math::isDenormal(filter.x))
		filter.x = 0;
	if (Math::isDenormal(filter.y))
		filter.y = 0;
	if (Math::isDenormal(filter.z))
		filter.z = 0;

	if (Math::isNanInfDenormVector3(filter))
		return false;

	filter = filter.clamp(-100000, 100000);
	dst.x = filter.x;
	dst.y = filter.y;
	dst.z = filter.z;

	return true;
}

CoordinateFrame SoundService::getListenCFrame(Camera* camera)
{
	CoordinateFrame cf = camera->getCameraCoordinateFrame();
	if (currentListenerType == CFrame)
	{
		cf = currentListenerValues.listenCFrame;
	}
	else if (currentListenerType == ObjectPosition)
	{
		cf.translation = currentListenerValues.listenObject->getLocation().translation;
	}
	else if (currentListenerType == ObjectCFrame)
	{
		cf = currentListenerValues.listenObject->getLocation();
	}
	return cf;
}

void SoundService::step(const Time::Interval& timeSinceLastStep)
{
	if (enabled())
	{
		Workspace* workspace = ServiceProvider::find<Workspace>(this);
		if (workspace!=NULL)
		{
			Camera* camera = workspace->getCamera();
			if (camera!=NULL)
			{
				CoordinateFrame cf = getListenCFrame(camera);
			
				SoundBackend::Vec3 listener_pos;
				if (convert(cf.translation, listener_pos))
				{
					SoundBackend::Vec3 listener_forward;
					if (convert(-cf.lookVector(), listener_forward))
					{
						SoundBackend::Vec3 listener_up;
						if (convert(cf.upVector(), listener_up))
						{
							SoundBackend::Vec3 listener_vel;
							listener_vel.x = listener_vel.y = listener_vel.z = 0;
							RBX::PVInstance* pv = dynamic_cast<PVInstance*>(camera->getCameraSubject());
							RBX::PartInstance* part = pv ? pv->getPrimaryPart() : NULL;
							if (part)
								convert(part->getVelocity().linear, listener_vel);

							// TODO: Get camera velocity
							if (!system->setListener(listener_pos, listener_vel, listener_forward, listener_up)) // don't overlog during traces
							{
								checkBackendResultNoThrow(false, "setListener", this, system.get(), system->lastError());     // update 'ears'
							}
						}
					}
				}
			}
		}

		garbageCollectSounds();
	}

	updateMasterFade(timeSinceLastStep);
	updateSoundChannels(timeSinceLastStep);

	if (enabled())
	{
		if (!system->update()) // don't overlog during traces
		{
			checkBackendResultNoThrow(false, "update", this, system.get(), system->lastError());
		}
	}
}

void SoundService::updateMasterFade(const Time::Interval& timeSinceLastStep)
{
	if (!system || masterChannelFadeStatus == FADE_STATUS_NONE)
	{
		return;
	}

	const bool muting = (masterChannelFadeStatus == FADE_STATUS_OUT);
	const float storedMasterVolume = muting ? getMasterVolume() : RBX::GameBasicSettings::singleton().getMasterVolume();

	float volumeStep = 0.0f;
	if (masterChannelFadeTimeMsec <= 0.0f)
	{
		volumeStep = getMasterVolume() * (muting ? -1.0f : 1.0f);
	}
	else
	{
		volumeStep = ( (masterChannelFadeTimeMsec/timeSinceLastStep.msec() * storedMasterVolume)/masterChannelFadeTimeMsec ) * (muting ? -1.0f : 1.0f);
	}

	if (!muting)
	{
		muteAllChannels(false);
	}

	if ( muting ? (getMasterVolume() > 0.0f) : (getMasterVolume() < storedMasterVolume))
	{
		float newMasterVolume = getMasterVolume() + volumeStep;
		if (fabs(newMasterVolume) <= 0.01f)
			newMasterVolume = 0.0f;
		else if(newMasterVolume >= 0.99f)
			newMasterVolume = 1.0f;

		setMasterVolume(newMasterVolume);
	}

	if (getMasterVolume() <= 0.0f && muting)
	{
		muteAllChannels(true);
		masterChannelFadeStatus = FADE_STATUS_NONE;
	}
	else if (!muting && getMasterVolume() >= storedMasterVolume)
	{
		setMasterVolume(storedMasterVolume);
		masterChannelFadeStatus = FADE_STATUS_NONE;
	}
}

void SoundService::updateSoundChannels(const Time::Interval& timeSinceLastStep)
{
	FASTLOG1(DFLog::SoundTiming, "Number of channels = %d", soundChannels.size());
	for (SoundChannels::iterator it = soundChannels.begin(); soundChannels.end() != it; ++it)
	{
		SoundChannel *soundChannel = *it;
		soundChannel->updateListenState(timeSinceLastStep);
	}
}


void SoundService::getCpuStats(CpuStats& stats) const
{
	stats.dsp = 0;
	stats.stream = 0;
	stats.geometry = 0;
	stats.update = 0;
	stats.total = 0;
	if (!system)
	{
		return;
	}

	// Backends without CPU counters (OpenAL) leave the zeroes above;
	// the failure is not logged per stats refresh.
	CpuStats stats100;
	if (!system->cpuUsagePercent(stats100.dsp, stats100.stream, stats100.geometry, stats100.update, stats100.total))
	{
		return;
	}
	stats.dsp = 0.01 * stats100.dsp;
	stats.geometry = 0.01 * stats100.geometry;
	stats.stream = 0.01 * stats100.stream;
	stats.total = 0.01 * stats100.total;
	stats.update = 0.01 * stats100.update;
}

bool SoundService::getMemoryStats(int& currentBytes, int& maxBytes) const
{
	if (!system)
		return false;
	return system->memoryStats(currentBytes, maxBytes);
}

void SoundService::getSoundStats(const LoadedSounds& sounds, unsigned int& numSounds, unsigned int& numUnusedSounds)
{
	for (LoadedSounds::const_iterator iter = sounds.begin(); iter!=sounds.end(); ++iter)
	{
		++numSounds;
		if (!iter->second->isReferenced())
			++numUnusedSounds;
	}
}

void SoundService::getSoundStats(unsigned int& numSounds, unsigned int& numUnusedSounds) const
{
	numSounds = numUnusedSounds = 0;
	getSoundStats(loadedSounds, numSounds, numUnusedSounds);
	getSoundStats(loaded3DSounds, numSounds, numUnusedSounds);
}

void SoundService::getChannelsPlaying(int& value) const
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::getChannelsPlaying(%p)", this);
	value = 0;
	if (system)
		checkBackendResultNoThrow(system->channelsPlaying(value), "getChannelsPlaying", this, system.get(), system->lastError());
}

bool SoundService::isMuted()
{
	if (system)
	{
		bool isMuted = false;
		if (system->masterMuted(isMuted))
			return isMuted;
	}
	return false;
}

void SoundService::muteAllChannels(bool mute)
{
	FASTLOG1(DFLog::SoundTrace, "SoundService::muteAllChannels(%p)", this);

	if (system)
	{
		checkBackendResult(system->setMasterMuted(mute), "setMute", this, system.get(), system->lastError());
	}
}

void SoundService::gameSettingsChanged(const Reflection::PropertyDescriptor* propertyDescriptor)
{
	if (propertyDescriptor == &RBX::GameBasicSettings::singleton().prop_masterVolume)
	{
		setMasterVolume(RBX::GameBasicSettings::singleton().getMasterVolume());
	}
}

void SoundService::setMasterVolume(float value)
{
	if (system)
	{
		bool muted = false;
		system->masterMuted(muted);

		if (!muted)
		{
			system->setMasterVolume(value);
		}
	}
}

float SoundService::getMasterVolume()
{
	float volume = -1;
	if (system)
	{
		system->masterVolume(volume);
	}
	return volume;
}

void SoundService::setMasterVolumeFadeIn(float timeToFadeMsec)
{
	masterChannelFadeTimeMsec = G3D::clamp(timeToFadeMsec, 0.0f, 100000.0f);
	masterChannelFadeStatus = FADE_STATUS_IN;
	}
void SoundService::setMasterVolumeFadeOut(float timeToFadeMsec)
{
	masterChannelFadeTimeMsec = G3D::clamp(timeToFadeMsec, 0.0f, 100000.0f);
	masterChannelFadeStatus = FADE_STATUS_OUT;
}

void SoundService::gcSounds(LoadedSounds& sounds)
{
	for (LoadedSounds::iterator iter = sounds.begin(); iter!=sounds.end();)
	{
		if (!iter->second->isReferenced() && G3D::uniformRandom()>=decay)
		{
			FASTLOGS(DFLog::SoundTrace, "Garbage collecting soundId = %s", iter->second->id.c_str());
			iter->second->release();
			sounds.erase(iter++);
		}
		else
		{
			++iter;
		}
	}
}

void SoundService::garbageCollectSounds()
{
	if (nextGarbageCollectTime > Time::now<Time::Fast>())
		return;

	// Now flush the loadedSounds database of empty items
	gcSounds(loadedSounds);
	gcSounds(loaded3DSounds);

	nextGarbageCollectTime = Time::now<Time::Fast>() + gcTime;
}

void SoundService::registerSoundChannel(SoundChannel *soundChannel)
{
	if (FLog::Sound)
	{
		std::stringstream ss;
		ss << "soundChannel = " << reinterpret_cast<void*>(soundChannel) << ", soundId = " << soundChannel->getSoundId().c_str();
		FASTLOGS(FLog::Sound, "Registering with SoundService: %s", ss.str().c_str());
	}

	soundChannels.insert(soundChannel);
}

void SoundService::unregisterSoundChannel(SoundChannel *soundChannel)
{
	SoundChannels::iterator iter = soundChannels.find(soundChannel);
	if (soundChannels.end() != iter)
	{
		if (FLog::Sound)
		{
			SoundChannel *soundChannel = *iter;
			std::stringstream ss;
			ss << "soundChannel = " << reinterpret_cast<void*>(soundChannel) << ", soundId = " << soundChannel->getSoundId().c_str();
			FASTLOGS(FLog::Sound, "Unregistering from SoundService: %s", ss.str().c_str());
		}
		soundChannels.erase(iter);
	}
}

shared_ptr<Sound> SoundService::loadSound(SoundId id, bool is3D)
{
	LoadedSounds& database(is3D ? loaded3DSounds : loadedSounds);

	LoadedSounds::iterator iter = database.find(id);
	// don't return this sound object if we are streaming, each stream needs a new object
	if (iter!=database.end() && !iter->second->getIsStreaming())
	{
		return iter->second;
	}
	shared_ptr<Sound> result(new Sound(system, id, is3D));
	database[id] = result;
	return result;
}

void SoundService::checkBackendResultNoThrow(bool ok, const char* operation, const void *parent, const void *backendObject, const std::string& error)
{
    if (!ok)
    {
        if (DebugSettings::singleton().soundWarnings || FLog::FMOD)
        {
            if (DebugSettings::singleton().soundWarnings)
            {
                StandardOut::singleton()->printf(MESSAGE_WARNING, "Sound backend (%s) error during %s: %s", SoundBackend::backendName(), operation, error.c_str());
            }
            writeBackendLog(error.c_str(), operation, parent, backendObject);
            RBXASSERT(!FFlag::DebugBreakOnFMODErrors || ok);
        }
    }
}

void SoundService::checkBackendResult(bool ok, const char* operation, const void *parent, const void *backendObject, const std::string& error)
{
    if (!ok)
    {
        std::string message = RBX::format("Sound backend (%s) error during %s: %s", SoundBackend::backendName(), operation, error.c_str());
        StandardOut::singleton()->print(MESSAGE_WARNING, message.c_str());
        writeBackendLog(error.c_str(), operation, parent, backendObject);
        throw std::runtime_error(message);
    }
}
