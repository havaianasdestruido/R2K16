/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */

#pragma once

#include "v8tree/Service.h"
#include "v8datamodel/DataModel.h"
#include "v8datamodel/Stats.h"
#include "util/SoundWorld.h"
#include "util/SoundChannel.h"
#include "reflection/Event.h"
#include "util/IHasLocation.h"

#include "util/SoundBackend.h"

// Phase 16: no FMOD headers (and no FMOD version pin) in this public
// header any more. The backend behind SoundBackend::System is FMOD
// 1.07.02 on Windows/Android/macOS, OpenAL Soft on Linux by default,
// or the loudly-failing none backend; see Util/SoundBackend.h.


namespace RBX 
{
	typedef enum 
	{
		FADE_STATUS_NONE = 0,
		FADE_STATUS_IN,
		FADE_STATUS_OUT
	} FadeStatus;

	namespace Soundscape
	{
		class SoundJob;
		class SoundChannel;
		class Sound;
		class SoundId;

		enum ReverbType
		{
			NoReverb = 0,
			GenericReverb,
			PaddedCell,
			Room,
			Bathroom,
			LivingRoom,
			StoneRoom,
			Auditorium,
			ConcertHall,
			Cave,
			Arena,
			Hangar,
			CarpettedHallway,
			Hallway,
			StoneCorridor,
			Alley,
			Forest,
			City,
			Mountains,
			Quarry,
			Plain,
			ParkingLot,
			SewerPipe,
			UnderWater
		};

		enum ListenerType
		{
			CameraListener = 0,
			CFrame,
			ObjectPosition,
			ObjectCFrame
		};

		struct listenerValues
		{
			CoordinateFrame listenCFrame;
			shared_ptr<IHasLocation> listenObject;
		};

		extern const char* const sSoundService;
	
		class SoundService 
			: public DescribedCreatable<SoundService, Instance, sSoundService, Reflection::ClassDescriptor::PERSISTENT_HIDDEN>
			, public Service
		{
		private:
			typedef DescribedCreatable<SoundService, Instance, sSoundService, Reflection::ClassDescriptor::PERSISTENT_HIDDEN> Super;
			typedef boost::unordered_set<SoundChannel*> SoundChannels;
			friend class SoundChannel;
			shared_ptr<SoundBackend::System> system;
			typedef boost::unordered_map<SoundType, shared_ptr<SoundChannel> > StockSounds;
			StockSounds stockSounds;
			float  dopplerscale;
			float  distancefactor;
			float  rolloffscale;
			ListenerType currentListenerType;
			listenerValues currentListenerValues;
			shared_ptr<Instance> statsItem;
			ReverbType ambientReverb;
			SoundChannels soundChannels;
			// Master volume/mute live inside the backend (FMOD
			// master channel group / OpenAL listener gain); there
			// is no master channel object to name here any more.

			shared_ptr<SoundJob> soundJob;

			rbx::signals::scoped_connection gameSettingsChangedConnection;

			Time nextGarbageCollectTime;
			typedef boost::unordered_map<SoundId, shared_ptr<Sound> > LoadedSounds;
			LoadedSounds loadedSounds;
			LoadedSounds loaded3DSounds;

			float masterChannelFadeTimeMsec;
			FadeStatus masterChannelFadeStatus;

			bool initialized;
			bool muted;

			void openBackend();
			void closeBackend();
			void garbageCollectSounds();
			static void gcSounds(LoadedSounds& sounds);
			static void getSoundStats(const LoadedSounds& sounds, unsigned int& numSounds, unsigned int& numUnusedSounds);
			void updateSoundChannels(const Time::Interval& timeSinceLastStep);
			void updateMasterFade(const Time::Interval& timeSinceLastStep);

			void update3DSettings();
			void on3DSettingChanged(const Reflection::PropertyDescriptor&) { update3DSettings(); }
			void updateAmbientReverb();

		protected:
			///////////////////////////////////////////////////////////////////////////////////////////////
			// Instance Overrides
			//////////////////////////////////////////////////////////////////////////////
			/*override*/ void onServiceProvider(ServiceProvider* oldProvider, ServiceProvider* newProvider);

		public:
			static bool soundDisabled;		// Used to suppress all backend calls by builds that don't play sound (like web service)

			shared_ptr<Sound> loadSound(SoundId id, bool is3D);

			bool enabled() const { return initialized; }
			SoundService();
			~SoundService();
			void playSound(SoundType sound);

			// Backend-specific custom effect (was createDSP taking
			// an FMOD_DSP_DESCRIPTION&). On FMOD, backendDescription
			// must point at an FMOD_DSP_DESCRIPTION and the effect
			// is attached to the master group; other backends
			// return NULL and log why. Caller owns the effect.
			SoundBackend::Effect* createCustomEffect(void* backendDescription);
			int getSampleRate();

			// Backend version word where the backend has one
			// (FMOD); 0 when it does not (OpenAL/none).
			unsigned int getBackendVersion() const;
			// Historical name kept for callers; same value.
			unsigned int getfmod_version() const { return getBackendVersion(); }
			void getSoundStats(unsigned int& numSounds, unsigned int& numUnusedSounds) const;
			void getChannelsPlaying(int& value) const;
			void muteAllChannels(bool mute);
			bool isMuted();

			void setListener(ListenerType listenerType, shared_ptr<const RBX::Reflection::Tuple> value);
			shared_ptr<const RBX::Reflection::Tuple> getListener();
			CoordinateFrame getListenCFrame(Camera* camera);
			void setMasterVolume(float value);
			float getMasterVolume();

			void setMasterVolumeFadeOut(float timeToFadeMsec);
			void setMasterVolumeFadeIn(float timeToFadeMsec);

			void gameSettingsChanged(const Reflection::PropertyDescriptor* propertyDescriptor);


			struct CpuStats
			{
				float total;
				float dsp;
				float stream;
				float geometry;
				float update;
			};
			void getCpuStats(CpuStats& stats) const;

			ReverbType getAmbientReverb() const { return ambientReverb; }
			void setAmbientReverb(const ReverbType& value);

			static Reflection::BoundProp<float> prop_dopplerscale;
			static Reflection::BoundProp<float> prop_distancefactor;
			static Reflection::BoundProp<float> prop_rolloffscale;
			static Reflection::EnumPropDescriptor<SoundService, ReverbType> prop_AmbientReverb;

			void registerSoundChannel(SoundChannel *soundChannel);
			void unregisterSoundChannel(SoundChannel *soundChannel);

            void step(const Time::Interval& timeSinceLastStep);

            // Backend error handling: ok=false logs (NoThrow) or
            // throws (checkBackendResult) with the backend's own
            // error string, replacing the FMOD_RESULT versions.
            static void checkBackendResultNoThrow(bool ok, const char* operation, const void *parent, const void *backendObject, const std::string& error);
            static void checkBackendResult(bool ok, const char* operation, const void *parent, const void *backendObject, const std::string& error);

            static bool convert(const G3D::Vector3& src, SoundBackend::Vec3& dst);

            // Backend memory statistics where available; false when
            // the backend exposes none (OpenAL/none).
            bool getMemoryStats(int& currentBytes, int& maxBytes) const;
		};


		// Responsible for updating all sound logic
		class SoundJob : public DataModelJob
		{
		private:
			SoundService* const soundService;
			const double fps;
		public:
			SoundJob(SoundService* soundService)
				:DataModelJob("Sound", DataModelJob::Write, false,
				shared_from_dynamic_cast<DataModel>(DataModel::get(soundService)), Time::Interval(0.003))
				,fps(30)
				,soundService(soundService)
			{
				cyclicExecutive = true;
			}

			Time::Interval sleepTime(const Stats& stats)
			{
				return computeStandardSleepTime(stats, fps);
			}

			virtual Job::Error error(const Stats& stats)
			{
				return computeStandardErrorCyclicExecutiveSleeping(stats, fps);
			}

			TaskScheduler::StepResult stepDataModelJob(const Stats& stats)
			{
				soundService->step(stats.timespanSinceLastStep);

				return TaskScheduler::Stepped;
			}
		};

		class SoundServiceStatsItem : public Stats::Item
		{
			const SoundService* service;
			size_t currentalloced;
			size_t maxalloced;
			unsigned int numSounds;
			unsigned int numUnusedSounds;
			int channelsPlaying;
			SoundService::CpuStats cpuStats;
		public:
			SoundServiceStatsItem(const SoundService* service)
				:service(service),currentalloced(0),maxalloced(0)
			{
				setName("Sound");
			}

			static shared_ptr<SoundServiceStatsItem> create(const SoundService* service)
			{
				shared_ptr<SoundServiceStatsItem> result = Creatable<Instance>::create<SoundServiceStatsItem>(service);
				Stats::Item* cpu = result->createBoundPercentChildItem("CPU", result->cpuStats.total);
				cpu->createBoundPercentChildItem("Dsp", result->cpuStats.dsp);
				cpu->createBoundPercentChildItem("Stream", result->cpuStats.stream);
				cpu->createBoundPercentChildItem("Geometry", result->cpuStats.geometry);
				cpu->createBoundPercentChildItem("Update", result->cpuStats.update);
				result->createBoundChildItem("ChannelsPlaying", result->channelsPlaying);
				result->createBoundMemChildItem("Current", result->currentalloced);
				result->createBoundMemChildItem("Max", result->maxalloced);
				result->createBoundChildItem("# Sounds", result->numSounds);
				result->createBoundChildItem("# Unused", result->numUnusedSounds);
				return result;
			}
            
			/*override*/ void update()
            {
				if (service->enabled())
				{
					this->formatValue(service->getBackendVersion(), "%s %08x", SoundBackend::backendName(), service->getBackendVersion());
					int a, b;
					if (service->getMemoryStats(a, b))
					{
						currentalloced = (size_t) a;
						maxalloced = (size_t) b;
					}
					service->getSoundStats(numSounds, numUnusedSounds);
					service->getChannelsPlaying(channelsPlaying);
					service->getCpuStats(cpuStats);
				}
				else
				{
					this->setValue(0, "-disabled-");
				}
			}
		};


	} // namespace Soundscape
} // namespace RBX