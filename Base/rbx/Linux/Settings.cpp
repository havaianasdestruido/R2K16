// Linux settings storage (PHASES.md Phase 23); see
// Base/include/rbx/Linux/SettingsLinux.h for the contract and the
// file format. No registry emulation: one readable key=value file
// under the app's XDG config directory.

#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)

#include "rbx/Linux/SettingsLinux.h"
#include "rbx/Linux/XdgPathsLinux.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace
{

bool isValidKey(const std::string& key)
{
    if (key.empty())
        return false;
    for (std::string::size_type i = 0; i < key.size(); ++i)
    {
        const char c = key[i];
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
        if (!ok)
            return false;
    }
    return true;
}

std::string escapeValue(const std::string& value)
{
    static const char* hex = "0123456789abcdef";
    std::string out;
    for (std::string::size_type i = 0; i < value.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        switch (c)
        {
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20 || c == 0x7f)
            {
                out += "\\x";
                out += hex[c >> 4];
                out += hex[c & 0x0f];
            }
            else
            {
                out += static_cast<char>(c);
            }
            break;
        }
    }
    return out;
}

bool hexDigit(char c, int& value)
{
    if (c >= '0' && c <= '9') { value = c - '0'; return true; }
    if (c >= 'a' && c <= 'f') { value = c - 'a' + 10; return true; }
    if (c >= 'A' && c <= 'F') { value = c - 'A' + 10; return true; }
    return false;
}

bool unescapeValue(const std::string& text, std::string& out)
{
    std::string result;
    for (std::string::size_type i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (c != '\\')
        {
            result += c;
            continue;
        }
        if (++i >= text.size())
            return false;
        switch (text[i])
        {
        case '\\': result += '\\'; break;
        case 'n': result += '\n'; break;
        case 'r': result += '\r'; break;
        case 't': result += '\t'; break;
        case 'x':
        {
            int hi = 0, lo = 0;
            if (i + 2 >= text.size() || !hexDigit(text[i + 1], hi) ||
                !hexDigit(text[i + 2], lo))
                return false;
            result += static_cast<char>((hi << 4) | lo);
            i += 2;
            break;
        }
        default:
            return false; // unknown escape: malformed, not guessed at
        }
    }
    out = result;
    return true;
}

bool parseInt32(const std::string& text, std::int32_t& out)
{
    if (text.empty())
        return false;
    std::string::size_type i = 0;
    bool negative = false;
    if (text[i] == '-')
    {
        negative = true;
        ++i;
    }
    if (i >= text.size())
        return false;
    // Accumulate the magnitude; 2147483648 is representable here and
    // only valid when negative.
    std::uint64_t magnitude = 0;
    for (; i < text.size(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
            return false;
        magnitude = magnitude * 10 + static_cast<std::uint64_t>(text[i] - '0');
        if (magnitude > 2147483648ULL)
            return false;
    }
    if (!negative && magnitude > 2147483647ULL)
        return false;
    out = negative ? static_cast<std::int32_t>(-static_cast<std::int64_t>(magnitude))
                   : static_cast<std::int32_t>(magnitude);
    return true;
}

bool writeAll(int fd, const std::string& data)
{
    std::string::size_type written = 0;
    while (written < data.size())
    {
        const ssize_t n = ::write(fd, data.data() + written, data.size() - written);
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            return false;
        }
        written += static_cast<std::string::size_type>(n);
    }
    return true;
}

std::string parentDir(const std::string& path)
{
    const std::string::size_type slash = path.find_last_of('/');
    if (slash == std::string::npos)
        return std::string(); // bare file name: current directory
    if (slash == 0)
        return "/";
    return path.substr(0, slash);
}

} // namespace

namespace RBX
{
namespace Linux
{

SettingsFile::SettingsFile()
{
}

SettingsFile::SettingsFile(const std::string& path)
    : path_(path)
{
}

bool SettingsFile::forApp(const std::string& appName,
                          const std::string& fileName,
                          SettingsFile& out)
{
    if (!SystemUtil::Linux::isValidPathComponent(fileName))
        return false;
    const std::string dir = SystemUtil::Linux::appConfigDir(appName);
    if (dir.empty())
        return false;
    out = SettingsFile(dir + "/" + fileName);
    return true;
}

bool SettingsFile::load()
{
    if (path_.empty())
        return false;
    const int fd = ::open(path_.c_str(), O_RDONLY);
    if (fd < 0)
    {
        if (errno == ENOENT)
        {
            values_.clear();
            return true; // no settings yet is a state, not an error
        }
        return false;
    }
    std::string contents;
    char buffer[4096];
    for (;;)
    {
        const ssize_t n = ::read(fd, buffer, sizeof(buffer));
        if (n < 0)
        {
            if (errno == EINTR)
                continue;
            ::close(fd);
            return false;
        }
        if (n == 0)
            break;
        contents.append(buffer, static_cast<std::string::size_type>(n));
    }
    ::close(fd);

    // Parse into a fresh map: a malformed file must not half-apply.
    std::map<std::string, std::string> parsed;
    std::string::size_type pos = 0;
    while (pos <= contents.size())
    {
        const std::string::size_type newline = contents.find('\n', pos);
        std::string line = contents.substr(
            pos, newline == std::string::npos ? std::string::npos : newline - pos);
        if (!line.empty() && line[line.size() - 1] == '\r')
            line.erase(line.size() - 1); // tolerate CRLF hand edits
        if (!line.empty() && line[0] != '#')
        {
            const std::string::size_type eq = line.find('=');
            if (eq == std::string::npos)
                return false;
            const std::string key = line.substr(0, eq);
            std::string value;
            if (!isValidKey(key) || parsed.count(key) != 0 ||
                !unescapeValue(line.substr(eq + 1), value))
                return false;
            parsed[key] = value;
        }
        if (newline == std::string::npos)
            break;
        pos = newline + 1;
    }
    values_ = parsed;
    return true;
}

bool SettingsFile::save() const
{
    if (path_.empty())
        return false;
    const std::string parent = parentDir(path_);
    if (!parent.empty() && !SystemUtil::Linux::ensureDirectory(parent))
        return false;

    std::string contents = "# R2K16 settings (Linux, XDG config)\n";
    for (std::map<std::string, std::string>::const_iterator it = values_.begin();
         it != values_.end(); ++it)
    {
        contents += it->first;
        contents += '=';
        contents += escapeValue(it->second);
        contents += '\n';
    }

    // Atomic replace: temporary file in the same directory (so the
    // rename stays on one filesystem), fsync, rename over the old
    // file, fsync the directory so the rename itself is durable.
    std::vector<char> tmpTemplate(path_.begin(), path_.end());
    const char suffix[] = ".tmp.XXXXXX";
    tmpTemplate.insert(tmpTemplate.end(), suffix, suffix + sizeof(suffix));
    const int fd = ::mkstemp(&tmpTemplate[0]);
    if (fd < 0)
        return false;
    const std::string tmpPath(&tmpTemplate[0]);
    bool ok = writeAll(fd, contents) && ::fsync(fd) == 0;
    if (::close(fd) != 0)
        ok = false;
    if (ok && ::rename(tmpPath.c_str(), path_.c_str()) != 0)
        ok = false;
    if (!ok)
    {
        ::unlink(tmpPath.c_str());
        return false;
    }
    const int dirFd = ::open(parent.empty() ? "." : parent.c_str(),
                             O_RDONLY | O_DIRECTORY);
    if (dirFd < 0)
        return false;
    ok = ::fsync(dirFd) == 0;
    ::close(dirFd);
    return ok;
}

bool SettingsFile::hasKey(const std::string& key) const
{
    return values_.count(key) != 0;
}

bool SettingsFile::getString(const std::string& key, std::string& out) const
{
    const std::map<std::string, std::string>::const_iterator it = values_.find(key);
    if (it == values_.end())
        return false;
    out = it->second;
    return true;
}

bool SettingsFile::getInt32(const std::string& key, std::int32_t& out) const
{
    std::string text;
    return getString(key, text) && parseInt32(text, out);
}

bool SettingsFile::setString(const std::string& key, const std::string& value)
{
    if (!isValidKey(key))
        return false;
    values_[key] = value;
    return true;
}

bool SettingsFile::setInt32(const std::string& key, std::int32_t value)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(value));
    return setString(key, buffer);
}

bool SettingsFile::removeKey(const std::string& key)
{
    return values_.erase(key) != 0;
}

} // namespace Linux
} // namespace RBX

#endif // (RBX_LINUX || __linux__) && !__ANDROID__
