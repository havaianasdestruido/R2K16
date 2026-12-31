#pragma once

// Linux-only helpers that have no counterpart in the cross-platform
// RBX::SystemUtil contract (Base/include/rbx/SystemUtil.h declares CPU,
// memory, OS, GPU and resolution queries only -- no paths, no user/host,
// no process info). PHASES.md Phase 20 asks for those three areas on
// Linux, and later phases are the consumers (Phase 23 settings/XDG,
// Phase 55 cookies/session storage, the Linux client shell), so they
// live here instead of widening the shared contract for one platform.
//
// Implemented in Base/rbx/Linux/SystemUtil.cpp. Every function is a real
// query against the OS; where the information genuinely does not exist
// the return is the documented empty/zero sentinel, never a fabricated
// value.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include <cstdint>
#include <string>

namespace RBX
{
namespace SystemUtil
{
namespace Linux
{

/// Home directory of the current user: $HOME when set and absolute,
/// otherwise the passwd entry for the real uid. Empty string when
/// neither source knows a home (no fake fallback such as /tmp).
std::string homeDir();

/// XDG base directories (freedesktop.org basedir spec): the matching
/// XDG_*_HOME variable when set and absolute, otherwise the spec
/// default under homeDir(). Empty string when homeDir() is empty and
/// no valid XDG override is set. The directories are NOT created;
/// creating them is the caller's decision.
std::string configDir(); // $XDG_CONFIG_HOME or ~/.config
std::string dataDir();   // $XDG_DATA_HOME   or ~/.local/share
std::string cacheDir();  // $XDG_CACHE_HOME  or ~/.cache
std::string stateDir();  // $XDG_STATE_HOME  or ~/.local/state

/// Login name of the current user from the passwd entry for the real
/// uid, falling back to $USER / $LOGNAME. Empty when unknown.
std::string userName();

/// Host name from gethostname(2). Empty when the call fails.
std::string hostName();

/// Absolute path of the running executable, from /proc/self/exe
/// (a trailing " (deleted)" marker is stripped). Empty when the
/// symlink cannot be read.
std::string executablePath();

/// Process id of the current process (getpid(2)).
int processId();

/// Resident set size of the current process in bytes, from VmRSS in
/// /proc/self/status. 0 when it cannot be read.
uint64_t processMemoryBytes();

} // namespace Linux
} // namespace SystemUtil
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
