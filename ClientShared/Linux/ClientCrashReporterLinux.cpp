// Client crash reporting on desktop Linux (PHASES.md Phase 58);
// see ClientCrashReporterLinux.h for the consent model, why this
// helper exists instead of a call in WindowsClient/RCCService, and
// the exact two lines the Phase 50 LinuxClient shell adds to main().

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "ClientCrashReporterLinux.h"

#include "rbx/Linux/CrashReporterLinux.h"
#include "rbx/Linux/SettingsLinux.h"
#include "rbx/Linux/XdgPathsLinux.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{

// One place to rename if the Phase 50 shell settles on a different
// application directory name; see the header for why RobloxPlayer.
const char kAppName[] = "RobloxPlayer";
const char kSettingsFileName[] = "crash-reporting.settings";
const char kConsentKey[] = "crashReportingConsent";
const char kConsentLocalOnly[] = "local-only";
const char kConsentOff[] = "off";
const char kConsentEnvVar[] = "RBX_CRASH_REPORTING";

bool parseConsent(const std::string& value,
                  RBX::Client::Linux::CrashReportingConsent& out)
{
    if (value == kConsentLocalOnly)
    {
        out = RBX::Client::Linux::CrashReportingLocalOnly;
        return true;
    }
    if (value == kConsentOff)
    {
        out = RBX::Client::Linux::CrashReportingOff;
        return true;
    }
    return false;
}

// Load the persisted settings file. Returns false when the path
// cannot be resolved or an existing file cannot be read/parsed; a
// missing file loads as zero settings (SettingsFile::load contract),
// which the caller reads as "no choice recorded yet".
bool loadSettings(::RBX::Linux::SettingsFile& settings)
{
    if (!::RBX::Linux::SettingsFile::forApp(kAppName, kSettingsFileName,
                                          settings))
        return false;
    return settings.load();
}

} // namespace

namespace RBX
{
namespace Client
{
namespace Linux
{

CrashReportingConsent crashReportingConsent()
{
    // Environment override for this run only. An unrecognised value
    // is ignored (falls through to the persisted choice) rather than
    // guessed at in either direction.
    const char* env = std::getenv(kConsentEnvVar);
    if (env != NULL)
    {
        CrashReportingConsent fromEnv;
        if (parseConsent(env, fromEnv))
            return fromEnv;
    }

    ::RBX::Linux::SettingsFile settings;
    if (!loadSettings(settings))
    {
        // The consent record exists (or its directory should) but
        // cannot be read: fail closed. Reporting the user may have
        // turned off must not come back because a file broke.
        return CrashReportingOff;
    }

    std::string value;
    if (!settings.getString(kConsentKey, value))
        return CrashReportingLocalOnly; // documented default

    CrashReportingConsent persisted;
    if (!parseConsent(value, persisted))
        return CrashReportingOff; // unrecognised record: fail closed
    return persisted;
}

bool crashReportingConsentNeedsPrompt()
{
    const char* env = std::getenv(kConsentEnvVar);
    if (env != NULL)
    {
        CrashReportingConsent fromEnv;
        if (parseConsent(env, fromEnv))
            return false; // explicit per-run override: do not ask
    }

    ::RBX::Linux::SettingsFile settings;
    if (!loadSettings(settings))
        return false; // broken record: fail closed, do not prompt over it

    std::string value;
    return !settings.getString(kConsentKey, value);
}

bool setCrashReportingConsent(CrashReportingConsent consent)
{
    ::RBX::Linux::SettingsFile settings;
    if (!loadSettings(settings))
        return false;
    if (!settings.setString(kConsentKey,
                            consent == CrashReportingOff
                                ? kConsentOff
                                : kConsentLocalOnly))
        return false;
    return settings.save();
}

std::string clientCrashReportPath()
{
    const std::string stateDir = SystemUtil::Linux::appStateDir(kAppName);
    if (stateDir.empty())
        return std::string();
    return stateDir + "/crash.log";
}

ClientCrashReporterStatus installClientCrashReporter()
{
    if (Crash::Linux::isInstalled())
        return ClientCrashReporterAlreadyInstalled;

    if (crashReportingConsent() == CrashReportingOff)
        return ClientCrashReporterDisabled;

    errno = 0;
    if (!Crash::Linux::installForApp(kAppName))
        return ClientCrashReporterFailed; // errno from installForApp
    return ClientCrashReporterInstalled;
}

void uninstallClientCrashReporter()
{
    Crash::Linux::uninstall();
}

} // namespace Linux
} // namespace Client
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
