#include "ShellOptions.h"

#include <cstring>

namespace RBX
{
namespace LinuxClient
{
namespace
{

bool startsWith(const char* text, const char* prefix)
{
    return std::strncmp(text, prefix, std::strlen(prefix)) == 0;
}

ParseResult failure(const std::string& error)
{
    ParseResult result;
    result.ok = false;
    result.error = error;
    return result;
}

} // namespace

ParseResult parseShellOptions(int argc, const char* const* argv)
{
    ParseResult result;
    ShellOptions& options = result.options;
    bool positionalOnly = false;

    for (int i = 1; i < argc; ++i)
    {
        const char* arg = argv[i];
        if (arg == NULL || arg[0] == '\0')
            return failure("empty argument");

        if (!positionalOnly && std::strcmp(arg, "--") == 0)
        {
            positionalOnly = true;
            continue;
        }

        if (!positionalOnly && arg[0] == '-' && arg[1] != '\0')
        {
            if (std::strcmp(arg, "-h") == 0 ||
                std::strcmp(arg, "--help") == 0)
            {
                options.help = true;
            }
            else if (std::strcmp(arg, "--version") == 0)
            {
                options.version = true;
            }
            else if (std::strcmp(arg, "--capabilities") == 0)
            {
                options.capabilities = true;
            }
            else if (std::strcmp(arg, "--no-prompt") == 0)
            {
                options.noPrompt = true;
            }
            else if (std::strcmp(arg, "--window") == 0)
            {
                if (options.window)
                    return failure("--window may be given only once");
                options.window = true;
            }
            else if (startsWith(arg, "--window-timeout-ms="))
            {
                const char* value =
                    arg + std::strlen("--window-timeout-ms=");
                if (options.windowTimeoutMs != 0)
                    return failure(
                        "--window-timeout-ms may be given only once");
                // Digits only, bounded: no sign, no suffix, no
                // overflow games -- a smoke-test knob, not a
                // general duration parser.
                long parsed = 0;
                bool valid = value[0] != '\0';
                for (const char* p = value; *p != '\0'; ++p)
                {
                    if (*p < '0' || *p > '9')
                    {
                        valid = false;
                        break;
                    }
                    parsed = parsed * 10 + (*p - '0');
                    if (parsed > 3600000L)
                    {
                        valid = false;
                        break;
                    }
                }
                if (!valid || parsed < 1)
                    return failure(
                        std::string("--window-timeout-ms=") + value +
                        " is not a timeout: use whole milliseconds "
                        "from 1 to 3600000");
                options.windowTimeoutMs = static_cast<int>(parsed);
            }
            else if (std::strcmp(arg, "--place") == 0)
            {
                if (i + 1 >= argc)
                    return failure("--place needs a place file path");
                if (options.hasPlace)
                    return failure("only one place file may be given");
                options.hasPlace = true;
                options.placePath = argv[++i];
            }
            else if (startsWith(arg, "--place="))
            {
                if (options.hasPlace)
                    return failure("only one place file may be given");
                options.hasPlace = true;
                options.placePath = arg + std::strlen("--place=");
                if (options.placePath.empty())
                    return failure("--place= needs a place file path");
            }
            else if (startsWith(arg, "--crash-reporting="))
            {
                const char* value =
                    arg + std::strlen("--crash-reporting=");
                if (options.crashChoice != kCrashChoiceUnset)
                    return failure(
                        "--crash-reporting may be given only once");
                if (std::strcmp(value, "local-only") == 0)
                    options.crashChoice = kCrashChoiceLocalOnly;
                else if (std::strcmp(value, "off") == 0)
                    options.crashChoice = kCrashChoiceOff;
                else
                    return failure(
                        std::string("--crash-reporting=") + value +
                        " is not a choice: use local-only or off "
                        "(there is no upload mode to consent to)");
            }
            else
            {
                // Unknown options fail loudly. In particular the
                // Windows client's join/auth arguments and any
                // window/graphics option are not silently swallowed
                // by a shell that cannot honour them yet.
                return failure(std::string("unknown option: ") + arg);
            }
            continue;
        }

        // Single positional argument: the place file.
        if (options.hasPlace)
            return failure(
                std::string("unexpected extra argument: ") + arg +
                " (only one place file may be given)");
        options.hasPlace = true;
        options.placePath = arg;
    }

    if (options.windowTimeoutMs != 0 && !options.window)
        return failure(
            "--window-timeout-ms needs --window: there is no "
            "window to time out otherwise");

    result.ok = true;
    return result;
}

std::string versionText()
{
    // No invented release version: this is the incomplete Phase 50
    // shell, and the string says so wherever it is pasted. The
    // window wording follows the compile-time opt-in so the
    // string never claims a window this binary does not have.
#ifdef RBX_LINUX_CLIENT_HAVE_SDL2
    return "RobloxPlayer Linux shell (Phase 50, incomplete: "
           "diagnostic SDL2 window only, no DataModel, place "
           "loading or rendering yet)\n";
#else
    return "RobloxPlayer Linux shell (Phase 50, incomplete: no "
           "window compiled in, no DataModel or place loading "
           "yet)\n";
#endif
}

std::string capabilitiesText()
{
    return
        "shell=implemented\n"
        "argument-parsing=implemented\n"
        "crash-reporting-consent-prompt=implemented\n"
        "crash-reporting=local-only-no-upload\n"
#ifdef RBX_LINUX_CLIENT_HAVE_SDL2
        // Minimal diagnostic window/event pump only (SdlWindow.h):
        // opening it proves the windowing layer, not a client.
        // Rendering stays not-implemented below on purpose.
        "window=minimal-sdl2-diagnostic\n"
        "main-loop=minimal-sdl2-event-pump\n"
#else
        "window=not-implemented\n"
        "main-loop=not-implemented\n"
#endif
        "datamodel=not-implemented\n"
        "place-loading=not-implemented\n"
        "rendering=not-implemented\n"
        "input=not-implemented\n"
        "audio=not-implemented\n"
        "networking=not-implemented\n"
        "authentication=not-implemented\n";
}

std::string usageText()
{
    return
        "Usage: RobloxPlayer [--place <place-file>] [options]\n"
        "       RobloxPlayer <place-file> [options]\n"
        "\n"
        "Phase 50 Linux client shell. This build is the honest "
        "outer layer\n"
        "only: it parses arguments, asks once about local crash "
        "reporting,\n"
        "installs the local crash reporter when consented, and "
        "then stops\n"
        "(or, with --window, opens a minimal SDL2 diagnostic "
        "window).\n"
        "It does NOT boot a DataModel, load a place, render,\n"
        "play audio, or connect to any server yet (Phase 50 gate "
        "not met;\n"
        "see docs/linux-client.md). A place file is checked to "
        "exist and\n"
        "then reported as not loaded, never silently ignored.\n"
        "\n"
        "Options:\n"
        "  -h, --help               Show this text and exit.\n"
        "      --version            Show the shell version and "
        "exit.\n"
        "      --capabilities       Machine-readable capability "
        "list.\n"
        "      --place <file>       Place file to open (not "
        "loaded yet).\n"
        "      --crash-reporting=local-only|off\n"
        "                           Record the crash-reporting "
        "choice and\n"
        "                           apply it from this run. "
        "local-only\n"
        "                           writes a report on this disk "
        "only;\n"
        "                           nothing is ever sent. off "
        "installs no\n"
        "                           crash handler at all.\n"
        "      --window             Open the minimal SDL2 "
        "diagnostic window\n"
        "                           (event pump only; no "
        "DataModel, place\n"
        "                           loading or rendering). "
        "Close it with\n"
        "                           the window button, Escape "
        "or Q. Only\n"
        "                           in builds compiled with "
        "RBX_LINUX_\n"
        "                           CLIENT_SDL_WINDOW=ON; "
        "otherwise the\n"
        "                           run exits 3 saying so.\n"
        "      --window-timeout-ms=<n>\n"
        "                           With --window: close the "
        "window after\n"
        "                           <n> milliseconds "
        "(1..3600000), for\n"
        "                           unattended smoke runs.\n"
        "      --no-prompt          Never ask about crash "
        "reporting; use the\n"
        "                           recorded choice, the "
        "RBX_CRASH_REPORTING\n"
        "                           environment variable, or the "
        "local-only\n"
        "                           default.\n"
        "  --                       Treat the rest as positional "
        "arguments.\n"
        "\n"
        "Exit codes: 0 = --help/--version/--capabilities or "
        "--window closed\n"
        "cleanly, 2 = bad arguments or missing place file, "
        "3 = arguments\n"
        "fine but the client (or the SDL2 window) is not "
        "implemented yet,\n"
        "4 = --window was compiled in but SDL2 could not open "
        "a window,\n"
        "130/143 = SIGINT/SIGTERM received and the shell shut "
        "down gracefully\n"
        "(send the signal again during teardown to force).\n";
}

} // namespace LinuxClient
} // namespace RBX
