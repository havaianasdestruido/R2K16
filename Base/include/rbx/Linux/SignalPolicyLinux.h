#pragma once

// Process signal policy for desktop Linux (PHASES.md Phase 26).
//
// Phase 26 asks for SIGPIPE ignored where RakNet expects it, SIGTERM
// graceful shutdown, and a core-dump policy, gated on a kill/restart
// test of a headless binary. The Phase 17 crash reporter deliberately
// left all of this out (it handles only the fatal synchronous
// signals); this is the other half. Studio installs both first
// thing in main() on RBX_LINUX; the LinuxClient shell adopts the
// same policy through LinuxClient/SignalShutdown.h (installed
// after parsing/consent, before its crash reporter and SDL), and
// RCC through RCCService/Linux/RccShutdownLinux.h (the Phase 67
// daemon component; no Linux RCC daemon exists yet). Nothing
// here is entry-point-specific.
//
// Design: no signal handlers at all. SIGPIPE is set to SIG_IGN, so a
// write to a closed socket or pipe fails with EPIPE -- which the
// networking code already has to handle -- instead of killing the
// process outright. SIGINT and SIGTERM are blocked and delivered
// through a signalfd, so the application reacts to them from its
// normal event loop (QSocketNotifier in Studio) with full access to
// teardown, save prompts and destructors, instead of from async
// signal context where almost nothing is safe to call. Standard
// signals coalesce while blocked, which is fine: one pending
// SIGTERM is the whole request.
//
// Contract and limits, stated plainly:
//  - Call installSignalPolicy() before spawning threads and before
//    QApplication exists. The block is per-thread; threads created
//    afterwards inherit it, threads created before do not, and a
//    termination signal delivered to an unblocked thread kills the
//    process before the signalfd ever sees it.
//  - Ignored dispositions survive exec, so child processes (the
//    system browser via xdg-open, helpers) inherit SIGPIPE ignored.
//    That is the usual expectation for GUI-launched children, but it
//    is a real, visible side effect, not a free lunch.
//  - Core dumps are not touched. RLIMIT_CORE and the systemd
//    coredump policy belong to the user and the distro; the crash
//    reporter already restores the default disposition and
//    re-raises, so whether a core is written stays exactly as the
//    system was configured. Raising or lowering the limit from
//    inside the application would override that choice.
//  - SIGHUP is not intercepted: closing the terminal still ends the
//    process the default way. Only SIGINT/SIGTERM are graceful.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

// Same visibility reasoning as CrashReporterLinux.h: the root build
// compiles UNIX targets with -fvisibility=hidden and this reaches
// the Studio executable through the shared roblox library (Base
// objects), so the entry points need default visibility to link.
#define RBX_SIGNAL_LINUX_API __attribute__((visibility("default")))

namespace RBX
{
namespace Process
{
namespace Linux
{

/// Ignore SIGPIPE, block SIGINT/SIGTERM and open the signalfd they
/// are delivered on. Returns false, changing nothing, when already
/// installed (errno = EALREADY) or when any step fails (errno from
/// the failing call, previous dispositions and mask restored).
/// Overrides a previous SIGPIPE handler, including SIG_IGN;
/// uninstall() restores what was there. The SIGINT/SIGTERM
/// dispositions themselves are never changed by installing -- the
/// signals are blocked, not handled.
RBX_SIGNAL_LINUX_API bool installSignalPolicy();

/// True between a successful installSignalPolicy() and uninstall().
RBX_SIGNAL_LINUX_API bool isSignalPolicyInstalled();

/// The non-blocking, close-on-exec signalfd SIGINT/SIGTERM arrive
/// on, for the event loop to watch (QSocketNotifier), or -1 when
/// the policy is not installed. Owned by this module: do not close
/// it, and stop watching it before uninstall().
RBX_SIGNAL_LINUX_API int terminationSignalFd();

/// Read one pending termination signal from the signalfd. Returns
/// the signal number (SIGINT or SIGTERM), 0 when none is pending,
/// or -1 on error (errno set; not installed counts as an error).
/// Call it when terminationSignalFd() is readable; draining more
/// than one pending signal is the caller's choice.
RBX_SIGNAL_LINUX_API int readTerminationSignal();

/// Give SIGINT/SIGTERM back: restore the dispositions that predated
/// installSignalPolicy() and unblock both signals. Call this once
/// the first termination signal has been accepted and graceful
/// shutdown is under way, so a second SIGINT/SIGTERM -- including
/// one already pending -- acts the way it would have without the
/// policy (normally: kills a shutdown that is stuck). Idempotent;
/// a no-op when not installed. SIGPIPE stays ignored until
/// uninstall().
RBX_SIGNAL_LINUX_API void releaseTerminationSignals();

/// Restore the SIGPIPE disposition and (unless
/// releaseTerminationSignals() already ran) the signal mask that
/// predated installSignalPolicy(), and close the signalfd. A no-op
/// when not installed. Not async-signal-safe; normal control flow
/// only, and stop watching terminationSignalFd() first.
RBX_SIGNAL_LINUX_API void uninstallSignalPolicy();

} // namespace Linux
} // namespace Process
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
