#pragma once

// Linux settings storage (PHASES.md Phase 23: "RegistryUtil and
// every settings read/write mapped to XDG config files; no registry
// emulation layer").
//
// This is the Linux-native replacement for the shape of
// Base/include/util/RegistryUtil.h (which exists only under _WIN32):
// string and 32-bit-integer values under named keys, persisted in
// one plain-text file under the app's XDG config directory instead
// of a Windows registry hive. It is deliberately not a registry
// emulation: keys are flat names in a file the user can read and
// edit, there are no hives, no binary blobs and no
// HKEY_* path syntax. Call sites that still speak RegistryUtil
// migrate to this API (or to their own XDG file) in their own
// phases; nothing here pretends their registry keys work on Linux.
//
// File format: one "key=value" per line, keys sorted, '#' comment
// lines and blank lines ignored on load. Values escape backslash,
// newline, carriage return, tab and other control bytes, so any
// byte string -- embedded NULs included, via \x00 -- round-trips
// exactly. Keys
// are [A-Za-z0-9_.-]+ so the file stays unambiguous.
//
// Failure is reported, never papered over: a missing file loads as
// "no settings yet", a malformed file fails load() and leaves the
// in-memory values untouched, and save() writes atomically
// (temporary file in the same directory, fsync, rename, fsync of
// the directory) returning false if any step fails.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace RBX
{
namespace Linux
{

class SettingsFile
{
public:
    SettingsFile();
    explicit SettingsFile(const std::string& path);

    /// Settings file for an application:
    /// appConfigDir(appName) + "/" + fileName, both validated as
    /// single path components. Resolves the path only; the
    /// directory and file are created by save(), not here.
    /// Returns false (and leaves `out` untouched) when the XDG
    /// config directory cannot be resolved or a component is
    /// invalid.
    static bool forApp(const std::string& appName,
                       const std::string& fileName,
                       SettingsFile& out);

    const std::string& path() const { return path_; }

    /// Replace the in-memory values with the file's contents. A
    /// missing file is not an error: it loads as zero settings and
    /// returns true. Any other failure (unreadable file, malformed
    /// line, duplicate key, bad escape) returns false and leaves
    /// the previous in-memory values unchanged.
    bool load();

    /// Persist the in-memory values atomically, creating the parent
    /// directory chain (mode 0700) if needed. The file is created
    /// with mode 0600. Returns false on any failure; a failure
    /// before the rename leaves the previous file, if any, in
    /// place (a failure fsyncing the directory afterwards means
    /// the new file is there but its durability is unconfirmed).
    bool save() const;

    bool hasKey(const std::string& key) const;
    std::size_t size() const { return values_.size(); }
    void clear() { values_.clear(); }

    /// False when the key is absent (out untouched) -- there is no
    /// fabricated default; callers supply their own.
    bool getString(const std::string& key, std::string& out) const;

    /// False when the key is absent or its value is not a strict
    /// decimal int32 (optional '-', digits only, in range).
    bool getInt32(const std::string& key, std::int32_t& out) const;

    /// False when the key is not [A-Za-z0-9_.-]+. In-memory only
    /// until save().
    bool setString(const std::string& key, const std::string& value);
    bool setInt32(const std::string& key, std::int32_t value);

    /// True when the key existed and was removed.
    bool removeKey(const std::string& key);

private:
    std::string path_;
    std::map<std::string, std::string> values_;
};

} // namespace Linux
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
