// Process signal policy for desktop Linux (PHASES.md Phase 26);
// see Base/include/rbx/Linux/SignalPolicyLinux.h for the contract.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "rbx/Linux/SignalPolicyLinux.h"

#include <cerrno>
#include <cstring>

#include <pthread.h>
#include <signal.h>
#include <sys/signalfd.h>
#include <unistd.h>

namespace
{

const int kTerminationSignals[] = { SIGINT, SIGTERM };
const int kTerminationSignalCount =
    static_cast<int>(sizeof(kTerminationSignals) /
                     sizeof(kTerminationSignals[0]));

// Written only from normal control flow (install / release /
// uninstall). No handler ever reads these: there is no handler.
bool g_installed = false;
bool g_terminationReleased = false;
int g_signalFd = -1;
struct sigaction g_previousPipe;
struct sigaction g_previousTermination[kTerminationSignalCount];
sigset_t g_previousMask;

sigset_t terminationSet()
{
    sigset_t set;
    sigemptyset(&set);
    for (int i = 0; i < kTerminationSignalCount; ++i)
        sigaddset(&set, kTerminationSignals[i]);
    return set;
}

} // namespace

namespace RBX
{
namespace Process
{
namespace Linux
{

bool installSignalPolicy()
{
    if (g_installed)
    {
        errno = EALREADY;
        return false;
    }

    // Remember the SIGINT/SIGTERM dispositions without changing
    // them: blocking is the mechanism, and release/uninstall put
    // back exactly what was there.
    for (int i = 0; i < kTerminationSignalCount; ++i)
    {
        if (::sigaction(kTerminationSignals[i], NULL,
                        &g_previousTermination[i]) != 0)
            return false;
    }

    struct sigaction ignorePipe;
    std::memset(&ignorePipe, 0, sizeof(ignorePipe));
    ignorePipe.sa_handler = SIG_IGN;
    sigemptyset(&ignorePipe.sa_mask);
    if (::sigaction(SIGPIPE, &ignorePipe, &g_previousPipe) != 0)
        return false;

    const sigset_t set = terminationSet();
    const int maskError =
        ::pthread_sigmask(SIG_BLOCK, &set, &g_previousMask);
    if (maskError != 0)
    {
        ::sigaction(SIGPIPE, &g_previousPipe, NULL);
        errno = maskError;
        return false;
    }

    const int fd = ::signalfd(-1, &set, SFD_NONBLOCK | SFD_CLOEXEC);
    if (fd < 0)
    {
        const int savedErrno = errno;
        ::pthread_sigmask(SIG_SETMASK, &g_previousMask, NULL);
        ::sigaction(SIGPIPE, &g_previousPipe, NULL);
        errno = savedErrno;
        return false;
    }

    g_signalFd = fd;
    g_terminationReleased = false;
    g_installed = true;
    return true;
}

bool isSignalPolicyInstalled()
{
    return g_installed;
}

int terminationSignalFd()
{
    return g_installed ? g_signalFd : -1;
}

int readTerminationSignal()
{
    if (!g_installed || g_signalFd < 0)
    {
        errno = ENOTCONN;
        return -1;
    }

    for (;;)
    {
        struct signalfd_siginfo info;
        const ssize_t count = ::read(g_signalFd, &info, sizeof(info));
        if (count == static_cast<ssize_t>(sizeof(info)))
            return static_cast<int>(info.ssi_signo);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
            return 0;
        if (count >= 0)
            errno = EIO; // short read: cannot happen for signalfd
        return -1;
    }
}

void releaseTerminationSignals()
{
    if (!g_installed || g_terminationReleased)
        return;
    g_terminationReleased = true;

    for (int i = 0; i < kTerminationSignalCount; ++i)
        ::sigaction(kTerminationSignals[i],
                    &g_previousTermination[i], NULL);

    // Unblock explicitly rather than restoring the previous mask:
    // the point is that a second signal now acts, even if it is
    // already pending. A caller that had these blocked before
    // installing gets them unblocked here; that is the documented
    // trade for an escapable graceful shutdown.
    const sigset_t set = terminationSet();
    ::pthread_sigmask(SIG_UNBLOCK, &set, NULL);
}

void uninstallSignalPolicy()
{
    if (!g_installed)
        return;
    g_installed = false;

    if (!g_terminationReleased)
    {
        // Nothing was released, so put the mask back exactly as it
        // was. The dispositions were never changed. Any signal
        // still pending on the fd is discarded with it; if the
        // restored mask unblocks it, the kernel delivers it the
        // default way, which is what uninstalling means.
        ::pthread_sigmask(SIG_SETMASK, &g_previousMask, NULL);
    }
    g_terminationReleased = false;

    ::sigaction(SIGPIPE, &g_previousPipe, NULL);

    if (g_signalFd >= 0)
        ::close(g_signalFd);
    g_signalFd = -1;
}

} // namespace Linux
} // namespace Process
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
