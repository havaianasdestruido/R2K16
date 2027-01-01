// Native crash reporting for desktop Linux (PHASES.md Phase 17);
// see Base/include/rbx/Linux/CrashReporterLinux.h for the contract
// and for why this is the backtrace fallback rather than Breakpad.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "rbx/Linux/CrashReporterLinux.h"
#include "rbx/Linux/XdgPathsLinux.h"

#include <cerrno>
#include <cstring>
#include <string>

#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>

namespace
{

const int kFatalSignals[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
const int kFatalSignalCount =
    static_cast<int>(sizeof(kFatalSignals) / sizeof(kFatalSignals[0]));

// Written by install()/uninstall() from normal control flow, read by
// the handler. sig_atomic_t / plain fd: no lock is taken in the
// handler, and install/uninstall are not required to race a crash.
volatile sig_atomic_t g_installed = 0;
int g_logFd = -1;
struct sigaction g_previous[kFatalSignalCount];

// Alternate signal stack: a SIGSEGV from stack overflow cannot run
// a handler on the exhausted stack. Static storage, never freed.
char g_altStack[64 * 1024];

void writeAll(int fd, const char* data, size_t length)
{
    while (length > 0)
    {
        ssize_t written = ::write(fd, data, length);
        if (written <= 0)
            return;
        data += written;
        length -= static_cast<size_t>(written);
    }
}

// Manual integer formatting: snprintf is not async-signal-safe.
size_t appendUnsigned(char* out, unsigned value)
{
    char reversed[16];
    size_t digits = 0;
    do
    {
        reversed[digits++] = static_cast<char>('0' + (value % 10));
        value /= 10;
    } while (value != 0);
    for (size_t i = 0; i < digits; ++i)
        out[i] = reversed[digits - 1 - i];
    return digits;
}

void writeReport(int fd, int sig)
{
    char header[96];
    const char prefix[] = "RBX Linux crash: signal ";
    size_t length = 0;
    std::memcpy(header + length, prefix, sizeof(prefix) - 1);
    length += sizeof(prefix) - 1;
    length += appendUnsigned(header + length, static_cast<unsigned>(sig));
    const char middle[] = " pid ";
    std::memcpy(header + length, middle, sizeof(middle) - 1);
    length += sizeof(middle) - 1;
    length += appendUnsigned(header + length,
                             static_cast<unsigned>(::getpid()));
    header[length++] = '\n';
    writeAll(fd, header, length);

    void* frames[64];
    int count = ::backtrace(frames, 64);
    if (count > 0)
        ::backtrace_symbols_fd(frames, count, fd);
}

void crashHandler(int sig)
{
    int savedErrno = errno;
    if (g_logFd >= 0)
    {
        writeReport(g_logFd, sig);
        ::fdatasync(g_logFd);
    }
    if (g_logFd != STDERR_FILENO)
        writeReport(STDERR_FILENO, sig);
    errno = savedErrno;

    // Die by the original signal: default disposition, unblock it
    // (it is blocked while its handler runs), re-raise. Core dump
    // and exit status are then the kernel's, not ours.
    struct sigaction action;
    std::memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    ::sigaction(sig, &action, NULL);
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, sig);
    ::sigprocmask(SIG_UNBLOCK, &set, NULL);
    ::raise(sig);
    ::_exit(128 + sig);
}

} // namespace

namespace RBX
{
namespace Crash
{
namespace Linux
{

bool install(const std::string& logFilePath)
{
    if (g_installed)
    {
        errno = EALREADY;
        return false;
    }

    int fd = -1;
    if (!logFilePath.empty())
    {
        fd = ::open(logFilePath.c_str(),
                    O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
        if (fd < 0)
            return false; // errno from open(); nothing installed
    }

    // Warm up backtrace(): its first call may load libgcc unwind
    // machinery, which must not happen for the first time inside a
    // signal handler on a crashed process.
    void* warmup[4];
    (void)::backtrace(warmup, 4);

    stack_t altStack;
    std::memset(&altStack, 0, sizeof(altStack));
    altStack.ss_sp = g_altStack;
    altStack.ss_size = sizeof(g_altStack);
    altStack.ss_flags = 0;
    if (::sigaltstack(&altStack, NULL) != 0)
    {
        int savedErrno = errno;
        if (fd >= 0)
            ::close(fd);
        errno = savedErrno;
        return false;
    }

    struct sigaction action;
    std::memset(&action, 0, sizeof(action));
    action.sa_handler = &crashHandler;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_ONSTACK;
    for (int i = 0; i < kFatalSignalCount; ++i)
    {
        if (::sigaction(kFatalSignals[i], &action, &g_previous[i]) != 0)
        {
            int savedErrno = errno;
            for (int j = 0; j < i; ++j)
                ::sigaction(kFatalSignals[j], &g_previous[j], NULL);
            if (fd >= 0)
                ::close(fd);
            errno = savedErrno;
            return false;
        }
    }

    g_logFd = fd;
    g_installed = 1;
    return true;
}

bool installForApp(const std::string& appName)
{
    std::string stateDir;
    if (!RBX::SystemUtil::Linux::ensureAppStateDir(appName, stateDir))
        return false;
    return install(stateDir + "/crash.log");
}

bool isInstalled()
{
    return g_installed != 0;
}

void uninstall()
{
    if (!g_installed)
        return;
    for (int i = 0; i < kFatalSignalCount; ++i)
        ::sigaction(kFatalSignals[i], &g_previous[i], NULL);
    if (g_logFd >= 0)
        ::close(g_logFd);
    g_logFd = -1;
    g_installed = 0;
}

} // namespace Linux
} // namespace Crash
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
