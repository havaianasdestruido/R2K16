// Linux implementation of RBX::FileSystem::getUserDirectory and
// getLogsDirectory (PHASES.md Phase 23: settings and per-user paths on
// XDG, no registry emulation). The other platforms resolve these in
// util/Win/FileSystem.cpp (SHGetFolderPathAndSubDirW, CSIDL_LOCAL_APPDATA
// and friends, "Roblox" subfolder), util/Darwin/FileSystem.mm
// (~/Library/Roblox, ~/Pictures/Roblox, ~/Movies/Roblox, logs under
// ~/Library/Logs/Roblox) and util/Android/FileSystem.cpp (cache-relative
// names). Linux had no implementation at all, which is the path
// GlobalSettings.cpp uses for GlobalSettings_13.xml /
// GlobalBasicSettings_13.xml (getUserDirectory(true, DirAppData)).
//
// Mapping, on top of the Phase 23 layer in Base (XdgPathsLinux.h /
// SystemUtilLinux.h, which honour $XDG_*_HOME and create nothing):
//   DirAppData -> appDataDir("Roblox")    ($XDG_DATA_HOME/Roblox, the
//                                          non-roaming counterpart of
//                                          CSIDL_LOCAL_APPDATA)
//   DirPicture -> <XDG pictures user dir>/Roblox
//   DirVideo   -> <XDG videos user dir>/Roblox
//   DirExe     -> directory of executablePath() (/proc/self/exe)
//   logs       -> appStateDir("Roblox")/logs (XDG state is where logs
//                 and history belong), falling back to the cache
//                 directory exactly like the Darwin implementation.
//
// Nothing fabricates a location: an unresolvable base, an invalid
// subDirectory or a failed creation returns an empty path. There is no
// fallback to /tmp or to the current directory for user data.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "util/FileSystem.h"

#include <fstream>
#include <string>

#include <boost/filesystem.hpp>

#include "rbx/Linux/SystemUtilLinux.h"
#include "rbx/Linux/XdgPathsLinux.h"

namespace
{

// One XDG user directory (freedesktop user-dirs spec): the value of
// `key` in $XDG_CONFIG_HOME/user-dirs.dirs, with a leading $HOME or
// ${HOME} expanded, when it resolves to an absolute path; otherwise
// homeDir() + "/" + fallbackName. Empty when there is no home and no
// usable entry. The directory is not created here.
std::string userDir(const char* key, const char* fallbackName)
{
    using namespace RBX::SystemUtil::Linux;

    const std::string home = homeDir();
    const std::string config = configDir();
    if (!config.empty())
    {
        std::ifstream in((config + "/user-dirs.dirs").c_str());
        std::string line;
        const std::string prefix = std::string(key) + "=";
        while (std::getline(in, line))
        {
            if (line.compare(0, prefix.size(), prefix) != 0)
                continue;

            std::string value = line.substr(prefix.size());
            if (value.size() >= 2 && value[0] == '"' &&
                value[value.size() - 1] == '"')
                value = value.substr(1, value.size() - 2);

            if (!home.empty() &&
                value.compare(0, 6, "$HOME/") == 0)
                value = home + value.substr(5);
            else if (!home.empty() &&
                     value.compare(0, 8, "${HOME}/") == 0)
                value = home + value.substr(7);

            if (!value.empty() && value[0] == '/')
                return value;
            break; // present but unusable: fall through to the default
        }
    }

    if (home.empty())
        return std::string();
    return home + "/" + fallbackName;
}

// Append a caller-supplied subDirectory, refusing anything that would
// escape the base (absolute paths, ".." components). The call sites
// pass simple names such as "logs". False leaves `path` untouched.
bool appendSubDirectory(boost::filesystem::path& path,
                        const char* subDirectory)
{
    if (!subDirectory || !*subDirectory)
        return true;
    if (subDirectory[0] == '/')
        return false;

    const std::string sub(subDirectory);
    std::string::size_type pos = 0;
    while (pos <= sub.size())
    {
        const std::string::size_type slash = sub.find('/', pos);
        const std::string component = sub.substr(
            pos, slash == std::string::npos ? std::string::npos
                                            : slash - pos);
        if (component == "..")
            return false;
        if (slash == std::string::npos)
            break;
        pos = slash + 1;
    }

    path /= sub;
    return true;
}

} // namespace

namespace RBX
{
namespace FileSystem
{

boost::filesystem::path getUserDirectory(bool create, FileSystemDir dir,
                                         const char* subDirectory)
{
    using namespace RBX::SystemUtil::Linux;

    boost::filesystem::path path;
    switch (dir)
    {
    case DirAppData:
        path = appDataDir("Roblox");
        break;
    case DirPicture:
    {
        const std::string pictures = userDir("XDG_PICTURES_DIR", "Pictures");
        if (!pictures.empty())
            path = boost::filesystem::path(pictures) / "Roblox";
        break;
    }
    case DirVideo:
    {
        const std::string videos = userDir("XDG_VIDEOS_DIR", "Videos");
        if (!videos.empty())
            path = boost::filesystem::path(videos) / "Roblox";
        break;
    }
    case DirExe:
    {
        const std::string exe = executablePath();
        if (!exe.empty())
            path = boost::filesystem::path(exe).parent_path();
        break;
    }
    default:
        return boost::filesystem::path();
    }

    if (path.empty() || !appendSubDirectory(path, subDirectory))
        return boost::filesystem::path();

    // Same contract as Darwin: create=true creates the chain and a
    // failure is an empty path, create=false only resolves.
    if (create && !ensureDirectory(path.string()))
        return boost::filesystem::path();

    return path;
}

boost::filesystem::path getLogsDirectory()
{
    using namespace RBX::SystemUtil::Linux;

    const std::string state = appStateDir("Roblox");
    if (!state.empty())
    {
        const boost::filesystem::path path =
            boost::filesystem::path(state) / "logs";
        if (ensureDirectory(path.string()))
            return path;
    }

    // Default to the cache directory, as the Darwin implementation does
    // when its logs directory cannot be created.
    return getCacheDirectory(true, "Logs");
}

} // namespace FileSystem
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
