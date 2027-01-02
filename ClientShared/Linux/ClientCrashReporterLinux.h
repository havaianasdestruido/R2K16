#pragma once

// Client crash reporting on desktop Linux (PHASES.md Phase 58:
// "Phase 17 reporting wired with user consent prompt and local-only
// default. Gate: forced crash produces a report the user can inspect
// before sending.").
//
// The Linux client entry point is the Phase 50 LinuxClient shell
// (LinuxClient/main.cpp); WindowsClient/main.cpp is a Win32
// _tWinMain that no Linux configure compiles, and RCCService is a
// Windows service (its Linux daemon is Phase 67, and it is not the
// client), so neither of those files is wired. This entry-point
// helper is compiled into the roblox shared library through the
// ClientShared OBJECT library on RBX_LINUX
// (ClientShared/CMakeLists.txt), and the shell calls it after
// argument parsing and the consent prompt, before any startup work
// that could crash (argument parsing itself is side-effect free so
// --help never installs a reporter or writes a log):
//
//     #ifdef RBX_LINUX
//         RBX::Client::Linux::installClientCrashReporter();
//     #endif
//     ... shell startup, main loop ...
//     #ifdef RBX_LINUX
//         RBX::Client::Linux::uninstallClientCrashReporter();
//     #endif
//     return exitCode;
//
// install is deliberately non-fatal and returns a status the shell
// may log but must not gate startup on: an unwritable state directory
// or a user who opted out must never stop the offline client from
// opening, mirroring the Studio wiring in RobloxStudio/main.cpp.
//
// Consent model (local-only default, nothing is ever sent):
//   - The Phase 17 reporter writes a plain-text report to
//     <xdg state>/RobloxPlayer/crash.log (owner-only) and to stderr.
//     There is no upload path in this code at all, so there is
//     nothing to consent to sending; "inspect before sending" is
//     satisfied structurally -- the report stays on the user's disk
//     until the user themselves chooses to share the file. Adding an
//     uploader later requires a separate consent decision and must
//     not reuse this default as permission to send.
//   - The user can turn even the local report off. The choice is
//     persisted with the Phase 23 settings store at
//     <xdg config>/RobloxPlayer/crash-reporting.settings
//     (crashReportingConsent=local-only|off), which is the file the
//     Phase 50 shell's consent prompt writes through
//     setCrashReportingConsent() below; the prompt itself is the
//     shell's first-run terminal prompt
//     (LinuxClient/CrashConsentPrompt.cpp). There is no GUI prompt
//     yet, because the shell has no window yet.
//   - RBX_CRASH_REPORTING=off|local-only in the environment overrides
//     the persisted choice for that run (support/diagnostics escape
//     hatch, and how the sandbox gate exercises both branches). An
//     unrecognised value is ignored, not treated as consent or as an
//     opt-out.
//   - A settings file that exists but cannot be read or parsed, or
//     holds an unrecognised value, fails closed to "off": a corrupt
//     consent record must not silently re-enable reporting. A missing
//     file is the documented local-only default.
//
// "RobloxPlayer" matches the macOS client's com.roblox.RobloxPlayer
// identity (see ClientShared/Linux/CookiesEngine.cpp) the way
// "RobloxStudio" matches Studio's; renaming the app directory later
// is the one constant in the .cpp.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include <string>

// Same reason as RBX_CRASH_LINUX_API in CrashReporterLinux.h: the
// root build compiles UNIX targets with -fvisibility=hidden and the
// client executable reaches this helper through the shared
// roblox library, so the entry points need default visibility or the
// executable cannot link them.
#define RBX_CLIENT_CRASH_LINUX_API __attribute__((visibility("default")))

namespace RBX
{
namespace Client
{
namespace Linux
{

/// The persisted consent choice. There is intentionally no "upload"
/// value: no sending code exists, and inventing the enum value now
/// would invite a later uploader to treat it as granted consent.
enum CrashReportingConsent
{
    CrashReportingLocalOnly, ///< Write the local report; send nothing.
    CrashReportingOff        ///< Do not install the handler at all.
};

/// Outcome of installClientCrashReporter(), so the shell can log why
/// there is no reporter without treating any of these as fatal.
enum ClientCrashReporterStatus
{
    ClientCrashReporterInstalled,      ///< Handler installed by this call.
    ClientCrashReporterAlreadyInstalled, ///< A reporter was already up.
    ClientCrashReporterDisabled,       ///< Consent is off; nothing installed.
    ClientCrashReporterFailed          ///< Install failed; errno says why.
};

/// Effective consent for this run: environment override first, then
/// the persisted settings file, then the local-only default. A
/// present-but-unreadable/malformed settings file or an unrecognised
/// persisted value yields CrashReportingOff (fail closed, see above).
RBX_CLIENT_CRASH_LINUX_API CrashReportingConsent crashReportingConsent();

/// True only when the shell should ask the user: no valid
/// RBX_CRASH_REPORTING override for this run, no persisted choice,
/// and a readable settings store to record the answer in. A
/// malformed/unreadable consent record returns false (consent fails
/// closed to off and the prompt must not paper over a broken
/// record; setCrashReportingConsent() would refuse to overwrite it
/// anyway), and a recorded choice or environment override is never
/// re-asked. The Phase 50 shell prompts only when this is true and
/// it is running interactively; otherwise the documented local-only
/// default applies for that run and nothing is persisted.
RBX_CLIENT_CRASH_LINUX_API bool crashReportingConsentNeedsPrompt();

/// Persist the consent choice for future runs (the call the Phase 50
/// shell's prompt makes). Preserves any other keys already in the
/// settings file. Returns false when the file cannot be loaded or
/// saved; the previous persisted choice is then still in effect.
/// Does not install or uninstall the handler in this process: a
/// running client keeps the state it started with, and the new
/// choice applies from the next launch.
RBX_CLIENT_CRASH_LINUX_API bool setCrashReportingConsent(
    CrashReportingConsent consent);

/// Where the report lands: "<xdg state>/RobloxPlayer/crash.log", or
/// an empty string when the state directory cannot be resolved. The
/// directory is not created by this call. This is the path the shell
/// shows the user so they can inspect the report.
RBX_CLIENT_CRASH_LINUX_API std::string clientCrashReportPath();

/// First-thing-in-main() entry point for the Linux client shell.
/// Honours consent, guards against double install, and installs the
/// Phase 17 reporter for "RobloxPlayer". Never throws and never
/// blocks startup: every outcome is reported through the return
/// value (with errno set on ClientCrashReporterFailed) and the
/// caller continues either way.
RBX_CLIENT_CRASH_LINUX_API ClientCrashReporterStatus
installClientCrashReporter();

/// Last-thing-before-exit counterpart. A no-op when no reporter is
/// installed (consent off, or install failed at startup).
RBX_CLIENT_CRASH_LINUX_API void uninstallClientCrashReporter();

} // namespace Linux
} // namespace Client
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
