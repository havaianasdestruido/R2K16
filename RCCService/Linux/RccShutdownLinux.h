#pragma once

// Signal policy for the Linux RCCService daemon (PHASES.md
// Phase 67: "RCCService headless. Server rendering/compute
// service as a Linux daemon: systemd unit, config file, no
// Windows-service assumptions."): the RCC adoption of the
// Phase 26 policy Studio and the LinuxClient shell already run
// (Base/include/rbx/Linux/SignalPolicyLinux.h,
// docs/linux-signals.md). One mechanism for all three entry
// points, so they cannot drift: SIGPIPE ignored (a write to a
// closed soap/client socket fails with EPIPE, which the service
// code already handles, instead of killing the daemon),
// SIGINT/SIGTERM blocked and delivered on a signalfd the daemon
// reacts to from normal control flow, the first termination
// signal releasing both so a second one kills a hung drain, and
// core dumps left to the user/distro (RLIMIT_CORE and the
// systemd coredump policy are not touched).
//
// What this is not: a daemon. RCCService/RCCService.cpp is a
// Windows-service file no Linux configure compiles, and there is
// no Linux RCC target in the root build yet; this component is
// the real, tested shutdown half the Phase 67 daemon links, and
// nothing here pretends a thumbnail job can run. The Phase 67
// gate (RCC renders a thumbnail job headless) stays open.
//
// The daemon contract this component exists for:
//
//     int main(int argc, char* argv[])
//     {
//         // 1. Signal policy first, before any thread: the
//         //    SIGINT/SIGTERM block is per-thread and inherited
//         //    by threads created afterwards; a worker created
//         //    before installation would take the signal the
//         //    default way and kill the daemon mid-job.
//         if (!RBX::RCC::Linux::installRccSignalPolicy())
//             log("signal policy failed; SIGTERM will kill "
//                 "mid-teardown"); // announced, not fatal
//         // 2. Crash reporter second (Phase 17). The fatal set
//         //    (SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT) is disjoint
//         //    from the policy set, so the two coexist; the
//         //    reporter stays up through signal-driven teardown
//         //    and a crash inside the drain is still reported
//         //    and still dies by the original fatal signal.
//         RBX::Crash::Linux::installForApp("RCCService");
//         // 3. Job loop: watch rccTerminationSignalFd() in the
//         //    same poll/epoll set as the listening sockets, or
//         //    block in waitForRccShutdownSignal(-1) while idle.
//         //    On the first signal: stop accepting work, drain
//         //    or fail in-flight jobs in normal control flow.
//         //    A second SIGINT/SIGTERM now kills a hung drain
//         //    by the signal itself; the systemd unit's
//         //    TimeoutStopSec is the outer bound behind that.
//         // 4. Uninstall in exact reverse order, exit 0: the
//         //    clean `systemctl stop` outcome. (The interactive
//         //    client exits 128 + signo instead, so scripts see
//         //    the cause; a daemon under systemd should report
//         //    a requested stop as success.)
//         RBX::Crash::Linux::uninstall();
//         RBX::RCC::Linux::uninstallRccSignalPolicy();
//         return 0;
//     }
//
// SIGHUP is deliberately not intercepted, here as everywhere in
// this policy: a daemon has no terminal to close, and systemd's
// default stop signal is SIGTERM. Children inherit SIGPIPE
// ignored across exec; recorded, not hidden.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

namespace RBX
{
namespace RCC
{
namespace Linux
{

/// Install the Phase 26 policy for the daemon: ignore SIGPIPE,
/// block SIGINT/SIGTERM onto the signalfd. First thing in the
/// daemon main(), before the crash reporter and any thread.
/// Returns false, changing nothing, when already installed
/// (errno = EALREADY) or when a step fails (errno from the
/// failing call). Failure must be announced by the caller, not
/// treated as fatal: the fallback is default dispositions, and a
/// daemon that refuses to serve because it could not block
/// SIGTERM is worse than one that serves and dies the old way.
bool installRccSignalPolicy();

/// True between a successful installRccSignalPolicy() and
/// uninstallRccSignalPolicy().
bool rccSignalPolicyInstalled();

/// The non-blocking, close-on-exec signalfd SIGINT/SIGTERM arrive
/// on, to watch in the daemon's poll/epoll loop beside the
/// listening sockets, or -1 when the policy is not installed.
/// Owned by the policy module: do not close it, and stop
/// watching it before uninstallRccSignalPolicy().
int rccTerminationSignalFd();

/// Non-blocking checkpoint for the job loop: if a termination
/// signal is pending, consume it, release SIGINT/SIGTERM (a
/// second signal now kills a hung drain, including one already
/// pending) and return the signal number -- the daemon then
/// stops accepting work and drains. Returns 0 when none is
/// pending or the policy is not installed, -1 on a signalfd
/// read error (errno set).
int checkRccShutdownSignal();

/// Blocking form for an idle daemon with nothing else to wait
/// on: poll the signalfd for up to timeoutMs milliseconds
/// (-1 waits indefinitely), then behave exactly like
/// checkRccShutdownSignal(). Returns the signal number, 0 on
/// timeout, or -1 on error (errno set; not installed is
/// ENOTCONN, because blocking on a policy that never installed
/// would hang the daemon's shutdown path forever).
int waitForRccShutdownSignal(int timeoutMs);

/// "SIGTERM" / "SIGINT" for log lines, "signal" for anything
/// else. Never NULL.
const char* rccShutdownSignalName(int signo);

/// Uninstall in reverse order of installation -- the daemon
/// calls this after the crash reporter's uninstall, before
/// exiting 0. A termination signal still pending is drained and
/// returned (0 when none) instead of being delivered by the
/// restored mask as a surprise kill during an otherwise clean
/// stop; the caller logs it. A signal arriving after the drain
/// is the sender forcing the issue and acts the default way. A
/// no-op returning 0 when not installed.
int uninstallRccSignalPolicy();

} // namespace Linux
} // namespace RCC
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
