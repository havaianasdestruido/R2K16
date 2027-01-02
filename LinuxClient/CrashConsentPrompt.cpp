#include "CrashConsentPrompt.h"

#include "ClientCrashReporterLinux.h"

#include <cctype>
#include <istream>
#include <ostream>

namespace RBX
{
namespace LinuxClient
{
namespace
{

using RBX::Client::Linux::CrashReportingConsent;
using RBX::Client::Linux::CrashReportingLocalOnly;
using RBX::Client::Linux::CrashReportingOff;

ConsentDecision recordChoice(CrashReportingChoice choice,
                             const char* how)
{
    ConsentDecision decision;
    const bool off = (choice == kCrashChoiceOff);
    const CrashReportingConsent consent =
        off ? CrashReportingOff : CrashReportingLocalOnly;
    if (RBX::Client::Linux::setCrashReportingConsent(consent))
    {
        decision.outcome =
            off ? kConsentRecordedOff : kConsentRecordedLocalOnly;
        decision.installReporter = true;
        decision.message = std::string("crash reporting: ") +
            (off ? "off" : "local-only") + " (" + how + ", recorded)";
    }
    else if (off)
    {
        decision.outcome = kConsentRecordFailedOff;
        decision.installReporter = false;
        decision.message =
            "crash reporting: off for this run, but the choice "
            "could not be recorded; not installing the reporter";
    }
    else
    {
        decision.outcome = kConsentRecordFailedLocalOnly;
        decision.installReporter = true;
        decision.message =
            "crash reporting: local-only for this run, but the "
            "choice could not be recorded";
    }
    return decision;
}

std::string trimmedLower(const std::string& text)
{
    std::string out;
    for (std::string::size_type i = 0; i < text.size(); ++i)
    {
        const unsigned char c =
            static_cast<unsigned char>(text[i]);
        if (std::isspace(c))
            continue;
        out += static_cast<char>(std::tolower(c));
    }
    return out;
}

void printPrompt(std::ostream& err)
{
    const std::string path =
        RBX::Client::Linux::clientCrashReportPath();
    err << "Crash reporting (first run)\n"
        << "If this client crashes, it can write a plain-text "
           "report to\n"
        << "  " << (path.empty() ? "<xdg state>/RobloxPlayer/crash.log"
                                 : path)
        << "\n"
        << "on this computer only. Nothing is sent anywhere: "
           "there is no\n"
        << "upload code in this client, and sharing the file is "
           "always your\n"
        << "own decision after inspecting it. You can change "
           "this later with\n"
        << "--crash-reporting=off or --crash-reporting=local-only.\n"
        << "Write the local crash report? [L]ocal-only (default) "
           "/ [o]ff: ";
    err.flush();
}

} // namespace

ConsentDecision resolveCrashConsent(const ShellOptions& options,
                                    bool interactive,
                                    std::istream& in,
                                    std::ostream& err)
{
    if (options.crashChoice != kCrashChoiceUnset)
        return recordChoice(options.crashChoice, "command line");

    ConsentDecision decision;
    if (!RBX::Client::Linux::crashReportingConsentNeedsPrompt())
    {
        decision.outcome = kConsentAlreadyDecided;
        decision.installReporter = true;
        decision.message =
            "crash reporting: recorded choice or "
            "RBX_CRASH_REPORTING override applies (an unreadable "
            "consent record fails closed to off)";
        return decision;
    }

    if (options.noPrompt || !interactive)
    {
        decision.outcome = kConsentNotAsked;
        decision.installReporter = true;
        decision.message =
            "crash reporting: local-only default applies for this "
            "run (nothing recorded; run interactively or pass "
            "--crash-reporting=off to choose)";
        return decision;
    }

    for (int attempt = 0; attempt < 3; ++attempt)
    {
        printPrompt(err);
        std::string line;
        if (!std::getline(in, line))
        {
            decision.outcome = kConsentUnanswered;
            decision.installReporter = true;
            decision.message =
                "crash reporting: prompt unanswered, nothing "
                "recorded; local-only default applies for this run";
            return decision;
        }
        const std::string answer = trimmedLower(line);
        if (answer.empty() || answer == "l" || answer == "local" ||
            answer == "local-only" || answer == "y" ||
            answer == "yes")
            return recordChoice(kCrashChoiceLocalOnly, "prompt");
        if (answer == "o" || answer == "off" || answer == "n" ||
            answer == "no")
            return recordChoice(kCrashChoiceOff, "prompt");
        err << "Please answer L for local-only or o for off.\n";
    }

    decision.outcome = kConsentUnanswered;
    decision.installReporter = true;
    decision.message =
        "crash reporting: prompt not understood, nothing "
        "recorded; local-only default applies for this run";
    return decision;
}

} // namespace LinuxClient
} // namespace RBX
