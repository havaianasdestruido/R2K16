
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
