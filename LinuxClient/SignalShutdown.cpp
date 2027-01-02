#include "SignalShutdown.h"

// Thin shell wrapper over the Phase 26 policy module; see
// SignalShutdown.h for the contract and the install-point
// reasoning. All mechanism lives in SignalPolicyLinux.cpp --
// SIGPIPE ignore, SIGINT/SIGTERM block + signalfd, release on
// first signal, rollback on install failure -- so Studio, the
// client shell and RCC cannot drift apart. What is added here is
// only shell semantics: checkpoint/wait that releases on accept,
// the 128 + signo exit code, and drain-on-uninstall.

#include "rbx/Linux/SignalPolicyLinux.h"

#include <cerrno>
#include <csignal>

#include <poll.h>

namespace RBX
{
namespace LinuxClient
{
namespace
{

using namespace RBX::Process::Linux;

int acceptTerminationSignal(int signo)
{
    if (signo > 0)
    {
        // Graceful shutdown is under way from here: give both
        // signals back so a second SIGINT/SIGTERM -- including
        // one already pending -- kills a teardown that hangs
        // instead of being queued behind the first.
        releaseTerminationSignals();
    }
    return signo;
}

} // namespace

bool installSignalShutdown()
{
    return installSignalPolicy();
}

bool signalShutdownInstalled()
{
    return isSignalPolicyInstalled();
}

int signalShutdownFd()
{
    return terminationSignalFd();
}

int checkTerminationSignal()
{
    if (!isSignalPolicyInstalled())
        return 0;
    return acceptTerminationSignal(readTerminationSignal());
}

int waitTerminationSignal(int timeoutMs)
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
            return checkTerminationSignal();
        if (ready == 0)
            return 0; // timeout, nothing pending
        if (errno == EINTR)
            continue; // a fatal-set signal is the reporter's, not ours
        return -1;
    }
}

const char* terminationSignalName(int signo)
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

int terminationExitCode(int signo)
{
    return signo > 0 ? 128 + signo : 0;
}

int uninstallSignalShutdown()
{
    if (!isSignalPolicyInstalled())
        return 0;

    // Drain before uninstalling: uninstallSignalPolicy() restores
    // the previous mask, and a signal still pending on the fd
    // would then be delivered the default way -- a surprise kill
    // during an exit that was already happening. Draining turns
    // it into a fact the caller can log. If a signal was already
    // accepted, the signals are released and a pending second
    // signal kills before it can be drained here, which is the
    // documented force-escape, not a race to paper over.
    const int drained = readTerminationSignal();
    uninstallSignalPolicy();
    return drained > 0 ? drained : 0;
}

} // namespace LinuxClient
} // namespace RBX
