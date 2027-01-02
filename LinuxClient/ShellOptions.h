#pragma once

// Command-line surface of the Phase 50 LinuxClient shell
// (PHASES.md Phase 50: "New SDL2-based shell mirroring what
// WindowsClient/Application.cpp does: window, main loop, DataModel
// boot, place loading from CLI. Gate: empty baseplate opens and
// renders.").
//
// The shell is deliberately only the honest outer layer:
// argument parsing, the crash-reporting consent prompt
// (CrashConsentPrompt.h), an opt-in minimal SDL2 diagnostic
// window (SdlWindow.h, --window, compiled in only with
// RBX_LINUX_CLIENT_SDL_WINDOW=ON) and a capability declaration.
// It has no DataModel, no place loading and no engine rendering
// yet, so the Phase 50 gate (empty baseplate opens and renders)
// is NOT met by this code and nothing here pretends otherwise: a
// run that would need the client exits with kExitNotImplemented
// after saying exactly what is missing, and --capabilities
// reports the window as not-implemented unless it was compiled
// in. Options that only a real client could honour (window
// size, join/auth arguments, graphics settings) are rejected as
// unknown instead of being accepted and ignored.

#include <string>

namespace RBX
{
namespace LinuxClient
{

/// Exit codes, also printed by --help. Distinct so scripts and the
/// future CI smoke test can tell "shell ran and declared itself
/// incomplete" (3) from "you called it wrong" (2) and success (0).
/// A graceful SIGINT/SIGTERM shutdown (SignalShutdown.h) exits
/// 128 + signo (130/143) instead of an enum value here, the
/// encoding scripts already read as "ended because of this
/// signal", with teardown still run to completion.
enum ShellExitCode
{
    kExitOk = 0,             ///< --help / --version / --capabilities,
                             ///< or --window closed cleanly.
    kExitUsage = 2,          ///< Bad arguments or missing place file.
    kExitNotImplemented = 3, ///< Parsed fine; client (or the SDL2
                             ///< window) not built yet.
    kExitWindowFailed = 4    ///< --window compiled in but SDL2
                             ///< could not open a window.
};

/// Crash-reporting choice given on the command line. Unset means
/// "use the recorded choice / environment / local-only default,
/// prompting on first interactive run"; the other two are explicit
/// choices the shell persists through the Phase 58 helper.
enum CrashReportingChoice
{
    kCrashChoiceUnset,
    kCrashChoiceLocalOnly,
    kCrashChoiceOff
};

struct ShellOptions
{
    ShellOptions()
        : help(false), version(false), capabilities(false),
          noPrompt(false), crashChoice(kCrashChoiceUnset),
          hasPlace(false), window(false), windowTimeoutMs(0)
    {
    }

    bool help;
    bool version;
    bool capabilities;
    /// Never prompt for crash-reporting consent; the recorded
    /// choice, RBX_CRASH_REPORTING, or the local-only default
    /// applies and nothing new is persisted.
    bool noPrompt;
    CrashReportingChoice crashChoice;
    bool hasPlace;
    /// Place file from --place or the single positional argument.
    /// Parsed and existence-checked by the shell; not loaded (place
    /// loading is the unbuilt part of Phase 50).
    std::string placePath;
    /// Open the minimal SDL2 diagnostic window (SdlWindow.h)
    /// instead of stopping at the not-implemented exit. Still no
    /// DataModel, place loading or rendering; a place file given
    /// alongside is reported not loaded. When the window was not
    /// compiled in the run exits kExitNotImplemented saying so.
    bool window;
    /// With --window: close the diagnostic window after this
    /// many milliseconds (1..3600000) so smoke runs can prove
    /// open/pump/close unattended. 0 waits for the user. Giving
    /// the timeout without --window is a usage error.
    int windowTimeoutMs;
};

struct ParseResult
{
    ParseResult() : ok(false) {}

    bool ok;
    ShellOptions options;
    /// Human-readable reason when ok is false; empty otherwise.
    std::string error;
};

/// Parse argv (argv[0] is skipped). Pure: no I/O, no environment,
/// no filesystem, so --help and usage errors have no side effects
/// and the parser is unit-testable without the engine.
ParseResult parseShellOptions(int argc, const char* const* argv);

std::string usageText();
std::string versionText();
/// One "name=value" line per capability, value "implemented" or
/// "not-implemented", so a script can probe the shell without
/// scraping prose. The prose version is usageText().
std::string capabilitiesText();

} // namespace LinuxClient
} // namespace RBX
