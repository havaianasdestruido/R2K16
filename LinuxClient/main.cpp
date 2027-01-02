// Phase 50 LinuxClient shell entry point.
//
// What this is: the honest outer layer of the Linux client --
// argument parsing (ShellOptions), the first-run crash-reporting
// consent prompt (CrashConsentPrompt, Phase 58), installation of
// the local-only Phase 17 crash reporter through the ClientShared
// helper, and then either a loud stop or, only when the user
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
// the consent prompt and reporter install, so --help, --version,
// --capabilities and usage errors are side-effect free (no prompt,
// no settings write, no crash.log). Everything after that -- the
// prompt, the install, and all future startup work -- runs with
// the reporter installed when the user consented. Install failure
// is non-fatal by the helper's contract and never gates startup.

#include "CrashConsentPrompt.h"
#include "SdlWindow.h"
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

    if (consent.installReporter)
        logInstallStatus(
            RBX::Client::Linux::installClientCrashReporter());
    else
        std::cerr << "crash reporting: reporter not installed\n";

    if (options.window)
    {
        // Opt-in diagnostic window, after consent + reporter
        // install so a crash inside SDL is reported like any
        // other startup crash. The reporter is uninstalled on
        // every outcome below.
        const WindowResult window =
            runDiagnosticWindow(options.windowTimeoutMs);
        std::cerr << "RobloxPlayer: " << window.message << "\n";
        if (options.hasPlace)
            std::cerr << "Place file was checked but NOT loaded: "
                      << options.placePath << "\n";
        RBX::Client::Linux::uninstallClientCrashReporter();
        switch (window.status)
        {
        case kWindowClosedCleanly:
            return kExitOk;
        case kWindowNotCompiledIn:
            return kExitNotImplemented;
        case kWindowFailed:
            return kExitWindowFailed;
        }
        return kExitWindowFailed;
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

    RBX::Client::Linux::uninstallClientCrashReporter();
    return kExitNotImplemented;
}
