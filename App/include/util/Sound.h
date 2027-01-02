/* Copyright 2003-2014 ROBLOX Corporation, All Rights Reserved */

#pragma once

#include "v8tree/Instance.h"
#include "reflection/Event.h"
#include "util/SoundBackend.h"

#define SOUND_RESOURCES_FREED_STRING "Sound backend already closed.  Resources previously freed."
// Historical name, kept for any caller still using it; the string no
// longer names FMOD because the backend is not always FMOD.
#define FMOD_RESOURCES_FREED_STRING SOUND_RESOURCES_FREED_STRING

namespace RBX 
{
	namespace Soundscape
	{
		// A wrapper of contentId we expose to lua as a type
		class SoundId : public ContentId
		{
		public:
			SoundId(const ContentId& id):ContentId(id) {}
			SoundId(const char* id):ContentId(id) {}
			SoundId(const std::string& id):ContentId(id) {}
			SoundId() {}
		};

		// Essentially a wrapper for a backend sound buffer with some
		// extra info. The buffer is owned here and deleted on
		// release(); refCount is the manual acquire/unacquire count
		// SoundChannel maintains (shared_ptr cannot manage it because
		// SoundService garbage-collects by reference count).
		class Sound : boost::noncopyable
		{
			SoundBackend::Buffer* buffer;
			shared_ptr<SoundBackend::System> const system;
			int refCount;
			bool isStreaming;

		public:
			SoundId const id;
			bool const is3D;
			Sound(shared_ptr<SoundBackend::System>& system, SoundId id, bool is3D):buffer(0),system(system),id(id),is3D(is3D),refCount(0),isStreaming(false) {}
			~Sound() { release(); }
			SoundBackend::Buffer* get() {return buffer;}
			SoundBackend::Buffer* tryLoad(const RBX::Instance* context);
			// Drops the buffer pointer without releasing it. Only for
			// teardown paths where the backend is already gone; the
			// historical spelling is kept.
			void detatch() { buffer = 0; }
			void release();

			bool isReferenced() const { return refCount > 0; }
			void acquire() { ++refCount; }
			void unacquire() { refCount = std::max(0, refCount - 1); }

			bool getIsStreaming() const { return isStreaming; }
		};
	} // namespace Soundscape
} // namespace RBX