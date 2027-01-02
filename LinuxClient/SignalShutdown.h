#pragma once

// Signal policy for the Phase 50 LinuxClient shell: the client
// adoption of the Phase 26 policy Studio already runs
// (Base/include/rbx/Linux/SignalPolicyLinux.h, docs/linux-signals.md).
// This file is only the shell's thin wrapper over that module --
// install/check/wait/exit-code/uninstall in shell terms -- so the
// client, Studio and RCC share one mechanism instead of drifting
// into three: SIGPIPE ignored (a write to a closed socket or pipe
// fails with EPIPE, which networking code already handles, instead
// of killing the process), SIGINT/SIGTERM blocked and delivered on
// a signalfd the shell reacts to from normal control flow, the
// first termination signal releasing both so a second one kills a
// teardown that hangs, and core dumps left to the user/distro.
//
// Where main() installs it, and why not first thing like Studio:
// after argument parsing, --help/--version/--capabilities, the
// place-file check and the crash-consent prompt, and before the
// crash reporter, SDL and any thread. Before that point the shell
// has no state to flush, no window and no thread, so the default
// disposition is the correct outcome; the terminal consent prompt
// stays Ctrl-C-able instead of having SIGINT blocked underneath a
// blocking getline, and --help piped into head keeps the standard
// SIGPIPE behaviour every Unix CLI has. Everything that can need
// graceful teardown -- the reporter, the window, and later the
// DataModel main loop -- starts after installation.
//
// Crash-reporter coexistence: the Phase 17 fatal set
// (SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT) is disjoint from this
// policy set (SIGPIPE/SIGINT/SIGTERM). Install order is signal
// policy first, crash reporter second; uninstall is the exact
// reverse, so the reporter is still up while a signal-driven
// teardown runs and a crash inside that teardown is still
// reported and still dies by the original fatal signal.
//
// This directory is desktop-Linux-only by construction
// (LinuxClient/CMakeLists.txt returns on every other platform),
// so unlike the Base headers there is no platform fence here;
// Windows/macOS clients never see these files.

namespace RBX
{
namespace LinuxClient
{

/// Install the Phase 26 policy for the shell: ignore SIGPIPE,
/// block SIGINT/SIGTERM onto the signalfd. Call before the crash
/// reporter, SDL and any thread (the block is per-thread and
/// inherited by threads created afterwards). Returns false,
/// changing nothing, when already installed (errno = EALREADY)
/// or when a step fails (errno from the failing call). Failure is
/// not fatal to the shell -- main() announces it on stderr and
/// continues with default dispositions -- but it must be
/// announced, because the fallback is SIGPIPE/SIGTERM killing the
/// process the old way.
bool installSignalShutdown();

/// True between a successful installSignalShutdown() and
/// uninstallSignalShutdown().
bool signalShutdownInstalled();

/// The non-blocking, close-on-exec signalfd SIGINT/SIGTERM arrive
/// on, for a future main loop to watch with poll/epoll beside its
/// other fds, or -1 when the policy is not installed. Owned by
/// the policy module: do not close it, and stop watching it
/// before uninstallSignalShutdown().
int signalShutdownFd();

/// Non-blocking checkpoint: if a termination signal is pending,
/// consume it, release SIGINT/SIGTERM (a second signal now kills
/// a hung teardown, including one already pending) and return the
/// signal number. Returns 0 when none is pending or the policy
/// is not installed, -1 on a signalfd read error (errno set).
/// The diagnostic-window pump calls this every iteration; main()
/// calls it once right after install for a signal that arrived
/// during startup/consent.
int checkTerminationSignal();

/// Blocking form of checkTerminationSignal() for a shell stage
/// with nothing else to wait on: poll the signalfd for up to
/// timeoutMs milliseconds (-1 waits indefinitely), then behave
/// exactly like the checkpoint. Returns the signal number, 0 on
/// timeout, or -1 on error (errno set; not installed is ENOTCONN,
/// because blocking on a policy that never installed would hang
/// a shutdown path forever).
int waitTerminationSignal(int timeoutMs);

/// "SIGTERM" / "SIGINT" for messages, "signal" for anything else.
/// Never NULL.
const char* terminationSignalName(int signo);

/// Shell exit code for a graceful signal shutdown: 128 + signo
/// (130 for SIGINT, 143 for SIGTERM), the encoding scripts
/// already read as "ended because of this signal", while the
/// teardown itself ran to completion. 0 for signo == 0.
int terminationExitCode(int signo);

/// Uninstall in reverse order of installation -- main() calls
/// this after uninstallClientCrashReporter(). A termination
/// signal still pending at this point is drained and returned
/// (0 when none) instead of being delivered by the restored
/// mask as a surprise kill during an otherwise normal exit; the
/// caller logs it as "arrived during exit". A signal arriving
/// after the drain, while the process is already exiting, is the
/// sender forcing the issue and acts the default way. Restores
/// the SIGPIPE disposition and, unless a signal was already
/// accepted and released, the exact previous signal mask. A
/// no-op returning 0 when not installed.
int uninstallSignalShutdown();

} // namespace LinuxClient
} // namespace RBX
