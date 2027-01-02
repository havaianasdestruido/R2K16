
#include "rbx/Debug.h"
#include "rbx/CEvent.h"

#ifndef _WIN32
	const int RBX::CEvent::cWAIT_OBJECT_0;
	const int RBX::CEvent::cWAIT_TIMEOUT;
	const int RBX::CEvent::cINFINITE;
#endif


void RBX::CEvent::Wait()
{
	WaitForSingleObject(*this, cINFINITE);
}

bool RBX::CEvent::Wait(int milliseconds)
{
	return WaitForSingleObject(*this, milliseconds) == cWAIT_OBJECT_0;
}

#ifdef RBX_CEVENT_BOOST

#ifdef RBX_CEVENT_PTHREAD_MONOTONIC

#include <errno.h>
#include <time.h>

// Phase 21 (wave 16): CLOCK_MONOTONIC deadline. The boost path
// below waits against boost::get_system_time() (wall clock), so a
// clock step could return a timeout early or hold a waiter far
// past its milliseconds. pthread_condattr_setclock binds the
// condition variable itself to the monotonic clock, and the
// deadline is computed from that same clock. Predicate loop and
// auto/manual-reset semantics match the boost path exactly,
// including spurious wakeups and a non-positive timeout polling
// isSet once. CLOCK_MONOTONIC is mandatory on Linux/glibc; the
// setclock result is asserted because silently falling back to
// the default (realtime) clock while computing a monotonic
// deadline would be worse than failing loudly in debug builds.
RBX::CEvent::~CEvent() throw()
{
	pthread_cond_destroy(&cond);
	pthread_mutex_destroy(&mut);
}

RBX::CEvent::CEvent(bool bManualReset ):manualReset(bManualReset),isSet(false)
{
	pthread_mutex_init(&mut, NULL);
	pthread_condattr_t attr;
	if (pthread_condattr_init(&attr) == 0)
	{
		const int setclockResult = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
		RBXASSERT(setclockResult == 0);
		(void)setclockResult; // RBXASSERT is a no-op in release; the call above must not be
		pthread_cond_init(&cond, &attr);
		pthread_condattr_destroy(&attr);
	}
	else
	{
		pthread_cond_init(&cond, NULL);
	}
}

void RBX::CEvent::Set() throw()
{
	pthread_mutex_lock(&mut);
	isSet = true;
	if (manualReset)
		pthread_cond_broadcast(&cond);
	else
		pthread_cond_signal(&cond);
	pthread_mutex_unlock(&mut);
}

int RBX::CEvent::WaitForSingleObject(CEvent& event, int milliseconds)
{
	pthread_mutex_lock(&event.mut);
	if (milliseconds == cINFINITE)
	{
		while (!event.isSet)
			pthread_cond_wait(&event.cond, &event.mut);
	}
	else
	{
		struct timespec deadline;
		clock_gettime(CLOCK_MONOTONIC, &deadline);
		deadline.tv_sec += milliseconds / 1000;
		deadline.tv_nsec += (long)(milliseconds % 1000) * 1000000L;
		if (deadline.tv_nsec >= 1000000000L)
		{
			deadline.tv_sec += 1;
			deadline.tv_nsec -= 1000000000L;
		}
		else if (deadline.tv_nsec < 0)
		{
			deadline.tv_sec -= 1;
			deadline.tv_nsec += 1000000000L;
		}
		while (!event.isSet)
		{
			if (pthread_cond_timedwait(&event.cond, &event.mut, &deadline) == ETIMEDOUT)
				break;
		}
	}
	bool result = event.isSet;
	if (result && !event.manualReset)
		event.isSet = false;
	pthread_mutex_unlock(&event.mut);
	return result ? cWAIT_OBJECT_0 : cWAIT_TIMEOUT;
}

#else // RBX_CEVENT_PTHREAD_MONOTONIC

RBX::CEvent::~CEvent() throw()
{
}

// Init order follows declaration order in CEvent.h (manualReset, isSet)
// to silence -Wreorder on GCC; semantics unchanged.
RBX::CEvent::CEvent(bool bManualReset ):manualReset(bManualReset),isSet(false) {}

void RBX::CEvent::Set() throw()
{
	boost::unique_lock<boost::mutex> lock(mut);
	if (manualReset)
	{
		isSet = true;
		cond.notify_all();
	}
	else
	{
		isSet = true;
		cond.notify_one();
	}
}

int RBX::CEvent::WaitForSingleObject(CEvent& event, int milliseconds)
{
	if (milliseconds == cINFINITE)
	{
		boost::unique_lock<boost::mutex> lock(event.mut);
		// Phase 21: loop on the predicate. A single wait() returns on a
		// spurious wakeup too, which made Wait() report "signalled" for
		// an event nobody set (and cleared an auto-reset event).
		while (!event.isSet)
			event.cond.wait(lock);
		if (!event.manualReset)
			event.isSet = false;
		return cWAIT_OBJECT_0;
	}
	else
	{
		boost::system_time const time = boost::get_system_time() + boost::posix_time::milliseconds(milliseconds);
		boost::unique_lock<boost::mutex> lock(event.mut);
		// Phase 21: same spurious-wakeup loop against the deadline;
		// timed_wait returning true only means "notified", not "set".
		while (!event.isSet && event.cond.timed_wait(lock, time))
		{
		}
		bool result = event.isSet;
		if (result && !event.manualReset)
			event.isSet = false;
		return result ? cWAIT_OBJECT_0 : cWAIT_TIMEOUT;
	}

}

#endif // RBX_CEVENT_PTHREAD_MONOTONIC

#else

static void WINAPI RbxThrowLastWin32()
{
	DWORD dwError = ::GetLastError();
	HRESULT hr = HRESULT_FROM_WIN32( dwError );
	throw RBX::runtime_error("HRESULT = 0x%.8X", hr); 
}


RBX::CEvent::~CEvent() throw()
{
	if( m_h != NULL )
	{
		BOOL result = ::CloseHandle( m_h );
		RBXASSERT(result != 0);
		m_h = NULL;
	}
}


RBX::CEvent::CEvent(bool bManualReset )
:m_h( NULL )
{
	m_h = ::CreateEvent( NULL, bManualReset ? TRUE : FALSE, FALSE, NULL );
	if (!m_h)
		RbxThrowLastWin32();
}



void RBX::CEvent::Set() throw()
{
	if (m_h && !::SetEvent(m_h))
		RbxThrowLastWin32();
}

int RBX::CEvent::WaitForSingleObject(CEvent& event, int milliseconds)
{
	return ::WaitForSingleObject(event.m_h, milliseconds);
}

#endif
