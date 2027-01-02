// Phase 50 LinuxClient shell entry point.
//
// What this is: the honest outer layer of the Linux client --
// argument parsing (ShellOptions), the first-run crash-reporting
// consent prompt (CrashConsentPrompt, Phase 58), the Phase 26
// signal policy (SignalShutdown: SIGPIPE ignored, SIGINT/SIGTERM
// graceful via signalfd), installation of the local-only Phase 17
// crash reporter through the ClientShared helper, and then either
// a loud stop or, only when the user
// passes --window and the build opted into
// RBX_LINUX_CLIENT_SDL_WINDOW, the minimal SDL2 diagnostic
// window (SdlWindow.h: opens, pumps events, closes cleanly).
// What it is not: a client. There is no DataModel boot, place
// loading, engine rendering, input beyond close/Escape/Q, audio,
// networking or authentication here, and the Phase 50 gate
// ("empty baseplate opens and renders") is not met. A run
// without --window therefore still exits kExitNotImplemented (3)
// after naming what is missing; --window in a build without the
// SDL2 opt-in exits 3 saying the window is not compiled in;
// --window that cannot open exits kExitWindowFailed (4); only a
// diagnostic window that opened and closed cleanly exits 0, and
// it says on stderr that no client ran. DataModel wiring lands
// in later Phase 50 steps behind this same entry point; clients
// are deprioritised behind Studio without breaking any of them,
// so this shell must stay truthful rather than impressive.
//
// Ordering: parsing and the place-file existence check run before
// the consent prompt, signal policy and reporter install, so
// --help, --version, --capabilities and usage errors are
// side-effect free (no prompt, no settings write, no crash.log,
// no signal disposition changed -- --help piped into head keeps
// standard SIGPIPE behaviour). The signal policy installs after
// the consent prompt and before the crash reporter, SDL and any
// thread: before that point there is no state to flush, so the
// default disposition is correct, and the terminal prompt stays
// Ctrl-C-able instead of having SIGINT blocked under a blocking
// getline. The crash reporter installs after the policy and
// uninstalls before it (disjoint signal sets, Phase 17 vs 26), so
// it is still up through a signal-driven teardown. Both installs
// are non-fatal and announced on stderr when they fail; neither
// gates startup. A graceful SIGINT/SIGTERM shutdown exits
// 128 + signo (130/143) after teardown, so scripts see the cause.

#include "CrashConsentPrompt.h"
#include "SdlWindow.h"
#include "SignalShutdown.h"
#include "ShellOptions.h"

#include "ClientCrashReporterLinux.h"

#include <cerrno>
#include <cstring>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>

namespace
{

using namespace RBX::LinuxClient;

void logInstallStatus(RBX::Client::Linux::ClientCrashReporterStatus status)
{
    using namespace RBX::Client::Linux;
    switch (status)
    {
    case ClientCrashReporterInstalled:
    {
        const std::string path = clientCrashReportPath();
        std::cerr << "crash reporting: local reporter installed"
                  << (path.empty() ? "" : " (" + path + ")") << "\n";
        break;
    }
    case ClientCrashReporterAlreadyInstalled:
        std::cerr << "crash reporting: reporter already installed\n";
        break;
    case ClientCrashReporterDisabled:
        std::cerr << "crash reporting: off, no reporter installed\n";
        break;
    case ClientCrashReporterFailed:
        std::cerr << "crash reporting: reporter install failed ("
                  << std::strerror(errno)
                  << "); continuing without it\n";
        break;
    }
}

/// Teardown in exact reverse order of installation: crash
/// reporter first, signal policy last, so the reporter covers a
/// crash inside signal-driven teardown. Returns the exit code
/// unchanged, for `return teardown(code);` at every exit after
/// the policy installs. A termination signal that arrived during
/// exit is drained by uninstallSignalShutdown() and logged here
/// instead of killing the process through the restored mask.
int teardown(int exitCode)
{
    RBX::Client::Linux::uninstallClientCrashReporter();
    const int drained = uninstallSignalShutdown();
    if (drained > 0)
        std::cerr << "RobloxPlayer: " << terminationSignalName(drained)
                  << " arrived during exit; already shutting down\n";
    return exitCode;
}

} // namespace

int main(int argc, char* argv[])
{
    const ParseResult parsed = parseShellOptions(argc, argv);
    if (!parsed.ok)
    {
        std::cerr << "RobloxPlayer: " << parsed.error << "\n\n"
                  << usageText();
        return kExitUsage;
    }
    const ShellOptions& options = parsed.options;

    if (options.help)
    {
        std::cout << usageText();
        return kExitOk;
    }
    if (options.version)
    {
        std::cout << versionText();
        return kExitOk;
    }
    if (options.capabilities)
    {
        std::cout << capabilitiesText();
        return kExitOk;
    }

    if (options.hasPlace)
    {
        struct stat st;
        if (::stat(options.placePath.c_str(), &st) != 0)
        {
            std::cerr << "RobloxPlayer: place file not found: "
                      << options.placePath << " ("
                      << std::strerror(errno) << ")\n";
            return kExitUsage;
        }
        if (!S_ISREG(st.st_mode))
        {
            std::cerr << "RobloxPlayer: place path is not a file: "
                      << options.placePath << "\n";
            return kExitUsage;
        }
    }

    const bool interactive =
        ::isatty(STDIN_FILENO) && ::isatty(STDERR_FILENO);
    const ConsentDecision consent = resolveCrashConsent(
        options, interactive, std::cin, std::cerr);
    std::cerr << consent.message << "\n";

    // Phase 26 policy, before the crash reporter, SDL and any
    // thread (SignalShutdown.h has the ordering reasoning).
    // Failure is announced and non-fatal: the shell still opens,
    // with default dispositions -- SIGPIPE/SIGTERM kill the old
    // way, and SDL's own handler remains the window fallback.
    if (!installSignalShutdown())
        std::cerr << "signals: could not install the SIGPIPE/"
                     "SIGTERM policy ("
                  << std::strerror(errno)
                  << "); continuing with default signal handling\n";

    if (consent.installReporter)
        logInstallStatus(
            RBX::Client::Linux::installClientCrashReporter());
    else
        std::cerr << "crash reporting: reporter not installed\n";

    // A termination signal that arrived during startup
    // stops the shell here, gracefully, instead of opening a
    // window or printing the not-implemented stop. Accepting it
    // released both signals, so a second one forces the exit.
    const int earlySigno = checkTerminationSignal();
    if (earlySigno > 0)
    {
        std::cerr << "RobloxPlayer: shutting down gracefully on "
                  << terminationSignalName(earlySigno)
                  << " (send it again to force)\n";
        return teardown(terminationExitCode(earlySigno));
    }

    if (options.window)
    {
        // Opt-in diagnostic window, after consent + signal policy
        // + reporter install so a crash inside SDL is reported
        // like any other startup crash and SIGTERM closes the
        // window gracefully. Reporter and policy are uninstalled
        // on every outcome below, in reverse order.
        const WindowResult window =
            runDiagnosticWindow(options.windowTimeoutMs);
        std::cerr << "RobloxPlayer: " << window.message << "\n";
        if (options.hasPlace)
            std::cerr << "Place file was checked but NOT loaded: "
                      << options.placePath << "\n";
        switch (window.status)
        {
        case kWindowClosedCleanly:
            return teardown(kExitOk);
        case kWindowTerminatedBySignal:
            return teardown(
                terminationExitCode(window.terminationSignal));
        case kWindowNotCompiledIn:
            return teardown(kExitNotImplemented);
        case kWindowFailed:
            return teardown(kExitWindowFailed);
        }
        return teardown(kExitWindowFailed);
    }

    // The honest stop. Later Phase 50 steps replace this block
    // with DataModel boot behind the window; until then the
    // shell declares the missing pieces and exits 3 so no script
    // or user mistakes it for a working client.
    std::cerr
        << "RobloxPlayer: the Linux client is not implemented yet "
           "(Phase 50 shell only).\n";
    if (sdlWindowCompiledIn())
        std::cerr
            << "A minimal SDL2 diagnostic window is compiled in: "
               "run with\n"
            << "--window to open it (event pump only, still no "
               "client).\n"
            << "Not done: DataModel, place loading, rendering, "
               "input, audio,\n"
            << "networking, authentication. ";
    else
        std::cerr
            << "Not done: window (not compiled in), main loop, "
               "DataModel, place\n"
            << "loading, rendering, input, audio, networking, "
               "authentication. ";
    std::cerr << "Run with --capabilities\n"
              << "for the machine-readable list.\n";
    if (options.hasPlace)
        std::cerr << "Place file was checked but NOT loaded: "
                  << options.placePath << "\n";

    return teardown(kExitNotImplemented);
}
