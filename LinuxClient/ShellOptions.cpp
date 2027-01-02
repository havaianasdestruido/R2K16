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

    result.ok = true;
    return result;
}

std::string versionText()
{
    // No invented release version: this is the incomplete Phase 50
    // shell, and the string says so wherever it is pasted.
    return "RobloxPlayer Linux shell (Phase 50, incomplete: no "
           "window, DataModel or place loading yet)\n";
}

std::string capabilitiesText()
{
    return
        "shell=implemented\n"
        "argument-parsing=implemented\n"
        "crash-reporting-consent-prompt=implemented\n"
        "crash-reporting=local-only-no-upload\n"
        "window=not-implemented\n"
        "main-loop=not-implemented\n"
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
        "then stops.\n"
        "It does NOT open a window, boot a DataModel, load a "
        "place, render,\n"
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
        "Exit codes: 0 = --help/--version/--capabilities, "
        "2 = bad arguments\n"
        "or missing place file, 3 = arguments fine but the "
        "client itself is\n"
        "not implemented yet.\n";
}

} // namespace LinuxClient
} // namespace RBX
