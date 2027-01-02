#pragma once

// Native crash reporting for desktop Linux (PHASES.md Phase 17).
//
// Phase 17 asks for a Linux minidump via the Breakpad client or a
// libunwind/backtrace fallback, with symbol handling documented and a
// deliberate crash producing a readable stack trace as the gate.
// Breakpad is not available to link here: the only Breakpad in the
// tree is the 2014 contrib copy cmake/Modules/Breakpad.cmake points
// at for Android (google-breakpad/20MAY2014 under $CONTRIB_PATH),
// bootstrap-linux.sh installs no system Breakpad package, and
// vendoring a new copy would contradict the system-libraries rule.
// So this is the fallback the phase names: glibc backtrace() +
// backtrace_symbols_fd() from a signal handler, writing module +
// offset frames that symbolicate offline against the unstripped
// binary (docs/linux-crash-reporting.md). No minidump is produced
// and nothing is uploaded; the report is a local text file, which
// also fits the offline-Studio priority.
//
// The handler is async-signal-safe by construction: the log file is
// opened once at install time, the handler only calls write(),
// backtrace(), backtrace_symbols_fd() and fdatasync(), and it runs
// on an alternate signal stack so a stack-overflow SIGSEGV still
// gets a report. After writing, it restores the default disposition
// and re-raises, so the process still dies by the original signal
// (core dump, shell exit status and any supervisor see the crash
// exactly as if no handler existed). It never chains to a previous
// handler: these signals are fatal, and chaining into unknown code
// from a crashed process is how crash reporters hang.
//
// Scope is deliberately narrow. Only the fatal synchronous signals
// are handled (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT). SIGPIPE,
// SIGTERM and graceful-shutdown policy are Phase 26
// (rbx/Linux/SignalPolicyLinux.h, docs/linux-signals.md). The
// fatal set here is disjoint from the policy set, and every
// entry point installs the policy first, this reporter second,
// and uninstalls in exact reverse, so the reporter covers a
// crash inside signal-driven teardown: Studio
// (RobloxStudio/main.cpp, first thing in main() on RBX_LINUX),
// the LinuxClient shell (Phase 58 helper, after consent), and
// RCC (RccShutdownLinux.h contract, Phase 67 daemon).

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include <string>

// The root build compiles UNIX targets with -fvisibility=hidden and
// the reporter reaches the Studio executable through the shared
// roblox library (Base objects), so these four entry points need
// default visibility or the executable cannot link them. Guarded to
// the same Linux fence as the rest of the header; nothing here is
// declared on Windows/macOS/Android.
#define RBX_CRASH_LINUX_API __attribute__((visibility("default")))

namespace RBX
{
namespace Crash
{
namespace Linux
{

/// Install the fatal-signal handler, appending reports to
/// `logFilePath` (created owner-only, 0600, if missing; the parent
/// directory must already exist). An empty path means stderr only.
/// Returns false, installing nothing, when already installed
/// (errno = EALREADY) or when the file cannot be opened (errno from
/// open()). Installing overrides any previous handler for the fatal
/// signals, including SIG_IGN; uninstall() restores what was there.
RBX_CRASH_LINUX_API bool install(const std::string& logFilePath);

/// install() with the log at "<xdg state dir>/<appName>/crash.log",
/// creating the app state directory (0700) via the Phase 23 XDG
/// helpers. False when appName is not a valid path component, the
/// state directory cannot be resolved/created, or the file cannot
/// be opened; nothing is installed in any of those cases.
RBX_CRASH_LINUX_API bool installForApp(const std::string& appName);

/// True between a successful install() and uninstall().
RBX_CRASH_LINUX_API bool isInstalled();

/// Restore the handlers that predated install() and close the log
/// file. A no-op when not installed. Not async-signal-safe; call it
/// from normal control flow only.
RBX_CRASH_LINUX_API void uninstall();

} // namespace Linux
} // namespace Crash
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
