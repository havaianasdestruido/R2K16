#pragma once

// App-scoped XDG directories for Linux (PHASES.md Phase 23).
//
// SystemUtilLinux.h (Phase 20) resolves the per-user XDG base
// directories (configDir()/dataDir()/cacheDir()/stateDir(), honouring
// $XDG_*_HOME with the ~/.config, ~/.local/share, ~/.cache and
// ~/.local/state fallbacks) and deliberately does not create them.
// This header is the first real consumer of those helpers: it appends
// one validated application component and, only when the caller asks
// through an ensure* function, creates the directory chain.
//
// Nothing here fabricates success: an unresolvable base directory or
// an invalid application name yields an empty string / false, and a
// failed mkdir/stat yields false with errno left from the failing
// call. There is no fallback to /tmp or to the current directory.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include <string>

namespace RBX
{
namespace SystemUtil
{
namespace Linux
{

/// True when `name` is usable as a single path component for an
/// application directory or settings file: non-empty, not "." or
/// "..", and containing no '/' and no control characters. This is
/// what stops an application name such as "../evil" from escaping
/// the XDG base directory.
bool isValidPathComponent(const std::string& name);

/// "<xdg base>/<appName>" for each base directory, with any trailing
/// slashes on the base normalised away. Empty string when appName is
/// not a valid component or the base directory cannot be resolved
/// (no valid $XDG_*_HOME and no home directory). The directory is
/// NOT created by these functions.
std::string appConfigDir(const std::string& appName); // configDir()/appName
std::string appDataDir(const std::string& appName);   // dataDir()/appName
std::string appCacheDir(const std::string& appName);  // cacheDir()/appName
std::string appStateDir(const std::string& appName);  // stateDir()/appName

/// mkdir -p for `path`: creates every missing component with mode
/// 0700 (the freedesktop basedir spec's permission for directories
/// an application creates under the XDG bases; the umask may only
/// restrict it further). Existing components must be directories
/// (a symlink to a directory counts). Returns true only when the
/// full path exists as a directory afterwards; false on any failure
/// (empty path, a ".." component, a non-directory in the way, a
/// permission error), with errno from the failing call where one
/// was made. Relative paths are accepted and resolved against the
/// current directory by the OS, as usual.
bool ensureDirectory(const std::string& path);

/// ensureDirectory() for the app-scoped directories above. `out` is
/// set to the resolved path whenever one could be resolved, even if
/// creation then fails, so the caller can report where it tried;
/// `out` is empty when nothing could be resolved. Returns true only
/// when the directory exists afterwards.
bool ensureAppConfigDir(const std::string& appName, std::string& out);
bool ensureAppDataDir(const std::string& appName, std::string& out);
bool ensureAppCacheDir(const std::string& appName, std::string& out);
bool ensureAppStateDir(const std::string& appName, std::string& out);

} // namespace Linux
} // namespace SystemUtil
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
