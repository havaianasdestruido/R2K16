// RCC adoption of the Phase 26 signal policy; see
// RccShutdownLinux.h for the daemon contract. All mechanism
// lives in SignalPolicyLinux.cpp -- SIGPIPE ignore,
// SIGINT/SIGTERM block + signalfd, release on first signal,
// rollback on install failure -- shared with Studio and the
// LinuxClient shell. What is added here is only daemon
// semantics: checkpoint/wait that releases on accept, and
// drain-on-uninstall before the clean exit 0.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "RccShutdownLinux.h"

#include "rbx/Linux/SignalPolicyLinux.h"

#include <cerrno>
#include <csignal>

#include <poll.h>

namespace RBX
{
namespace RCC
{
namespace Linux
{
namespace
{

using namespace RBX::Process::Linux;

int acceptShutdownSignal(int signo)
{
    if (signo > 0)
    {
        // Drain is under way from here: give both signals back
        // so a second SIGINT/SIGTERM -- including one already
        // pending -- kills a drain that hangs (a wedged job, a
        // socket that never closes) instead of queueing behind
        // the first signal until systemd's TimeoutStopSec.
        releaseTerminationSignals();
    }
    return signo;
}

} // namespace

bool installRccSignalPolicy()
{
    return installSignalPolicy();
}

bool rccSignalPolicyInstalled()
{
    return isSignalPolicyInstalled();
}

int rccTerminationSignalFd()
{
    return terminationSignalFd();
}

int checkRccShutdownSignal()
{
    if (!isSignalPolicyInstalled())
        return 0;
    return acceptShutdownSignal(readTerminationSignal());
}

int waitForRccShutdownSignal(int timeoutMs)
{
    const int fd = terminationSignalFd();
    if (fd < 0)
    {
        errno = ENOTCONN;
        return -1;
    }

    for (;;)
    {
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        const int ready = ::poll(&pfd, 1, timeoutMs);
        if (ready > 0)
            return checkRccShutdownSignal();
        if (ready == 0)
            return 0; // timeout, nothing pending
        if (errno == EINTR)
            continue; // a fatal-set signal is the reporter's, not ours
        return -1;
    }
}

const char* rccShutdownSignalName(int signo)
{
    switch (signo)
    {
    case SIGTERM:
        return "SIGTERM";
    case SIGINT:
        return "SIGINT";
    default:
        return "signal";
    }
}

int uninstallRccSignalPolicy()
{
    if (!isSignalPolicyInstalled())
        return 0;

    // Drain before uninstalling: uninstallSignalPolicy() restores
    // the previous mask, and a signal still pending on the fd
    // would then be delivered the default way -- a surprise kill
    // during a stop that was already clean. Draining turns it
    // into a fact the caller can log before exiting 0. If a
    // signal was already accepted, the signals are released and
    // a pending second signal kills before it can be drained
    // here, which is the documented force-escape.
    const int drained = readTerminationSignal();
    uninstallSignalPolicy();
    return drained > 0 ? drained : 0;
}

} // namespace Linux
} // namespace RCC
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
