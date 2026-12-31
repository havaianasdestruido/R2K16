// App-scoped XDG directories (PHASES.md Phase 23); see
// Base/include/rbx/Linux/XdgPathsLinux.h for the contract. The base
// directories themselves come from the Phase 20 helpers in
// Base/rbx/Linux/SystemUtil.cpp -- this file only appends the
// application component and creates directories on request.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "rbx/Linux/XdgPathsLinux.h"
#include "rbx/Linux/SystemUtilLinux.h"

#include <cerrno>
#include <string>

#include <sys/stat.h>
#include <sys/types.h>

namespace
{

bool isDirectory(const std::string& path)
{
    struct stat info;
    return ::stat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode);
}

std::string joinComponent(const std::string& base, const std::string& component)
{
    if (base.empty() || !RBX::SystemUtil::Linux::isValidPathComponent(component))
        return std::string();
    std::string trimmed = base;
    while (trimmed.size() > 1 && trimmed[trimmed.size() - 1] == '/')
        trimmed.erase(trimmed.size() - 1);
    if (trimmed == "/")
        return "/" + component;
    return trimmed + "/" + component;
}

bool ensureAppDir(const std::string& resolved, std::string& out)
{
    out = resolved;
    if (out.empty())
        return false;
    return RBX::SystemUtil::Linux::ensureDirectory(out);
}

} // namespace

namespace RBX
{
namespace SystemUtil
{
namespace Linux
{

bool isValidPathComponent(const std::string& name)
{
    if (name.empty() || name == "." || name == "..")
        return false;
    for (std::string::size_type i = 0; i < name.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (c == '/' || c < 0x20 || c == 0x7f)
            return false;
    }
    return true;
}

std::string appConfigDir(const std::string& appName)
{
    return joinComponent(configDir(), appName);
}

std::string appDataDir(const std::string& appName)
{
    return joinComponent(dataDir(), appName);
}

std::string appCacheDir(const std::string& appName)
{
    return joinComponent(cacheDir(), appName);
}

std::string appStateDir(const std::string& appName)
{
    return joinComponent(stateDir(), appName);
}

bool ensureDirectory(const std::string& path)
{
    if (path.empty())
    {
        errno = EINVAL;
        return false;
    }

    // Walk component by component so every missing level is created
    // (and checked) instead of trusting one mkdir call. "." levels
    // are skipped; ".." is refused outright so a settings path can
    // never climb out of the directory it was resolved under.
    std::string current;
    std::string::size_type pos = 0;
    if (path[0] == '/')
    {
        current = "/";
        pos = 1;
    }
    while (pos <= path.size())
    {
        const std::string::size_type slash = path.find('/', pos);
        const std::string component =
            path.substr(pos, slash == std::string::npos ? std::string::npos : slash - pos);
        if (component == "..")
        {
            errno = EINVAL;
            return false;
        }
        if (!component.empty() && component != ".")
        {
            if (!current.empty() && current[current.size() - 1] != '/')
                current += '/';
            current += component;
            if (::mkdir(current.c_str(), 0700) != 0)
            {
                if (errno != EEXIST)
                    return false;
                if (!isDirectory(current))
                {
                    errno = ENOTDIR;
                    return false;
                }
            }
        }
        if (slash == std::string::npos)
            break;
        pos = slash + 1;
    }

    if (current.empty())
        current = "."; // path was "." or "./" style
    if (!isDirectory(current))
    {
        errno = ENOTDIR;
        return false;
    }
    return true;
}

bool ensureAppConfigDir(const std::string& appName, std::string& out)
{
    return ensureAppDir(appConfigDir(appName), out);
}

bool ensureAppDataDir(const std::string& appName, std::string& out)
{
    return ensureAppDir(appDataDir(appName), out);
}

bool ensureAppCacheDir(const std::string& appName, std::string& out)
{
    return ensureAppDir(appCacheDir(appName), out);
}

bool ensureAppStateDir(const std::string& appName, std::string& out)
{
    return ensureAppDir(appStateDir(appName), out);
}

} // namespace Linux
} // namespace SystemUtil
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
