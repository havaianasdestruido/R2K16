// Linux CookiesEngine: the real implementation behind the contract in
// ../CookiesEngine.h, replacing the Mobile stub (every operation silently
// returned empty/-1) in the Linux build. PHASES.md bans fake stubs and
// Phase 55 owns cookies/session storage; this is the file-backed step of
// that phase, not the whole gate.
//
// Storage model, mirroring the other platforms:
//   - Windows keeps the cookie file path in the registry
//     (HKCU\Software\ROBLOX Corporation\Roblox, value "CPath") and the
//     bootstrapper writes it via setCookiesFilePath().
//   - macOS keeps it in CFPreferences (com.roblox.RobloxPlayer, "CPath"),
//     written by the bootstrapper; setCookiesFilePath() is a no-op there.
//   - Linux keeps it in $XDG_CONFIG_HOME/Roblox/cookies-path (owner-only),
//     written by setCookiesFilePath(). With no pointer file, the default
//     cookie file is $XDG_DATA_HOME/Roblox/cookies.txt.
//   - The on-disk format is byte-compatible with Win/Mac: "key=value&"
//     pairs concatenated, no escaping. Keys therefore may not contain
//     '&' or '=' and values may not contain '&'; such input is rejected
//     with -1/false instead of corrupting the file the way Win/Mac do.
//
// Hardening over the Win/Mac implementations, because this file holds
// session cookies:
//   - The Roblox directory is created 0700 and tightened to 0700; the
//     cookie file (and the pointer file) is created 0600 and tightened
//     to 0600 on every access. A symlinked cookie file, a non-regular
//     file, or a file owned by another user is refused, never followed.
//   - Writes are atomic: serialize to a 0600 temp file in the same
//     directory, fsync, rename over the target, fsync the directory.
//     A crash mid-write leaves either the old or the new content, never
//     the space-padded truncation the Win/Mac FlushContent can leave.
//   - Operations serialize on flock() of the parent directory (a stable
//     inode across the atomic rename, unlike the cookie file itself),
//     replacing the Win named mutex / the Mac lack of locking.
//   - Nothing is fabricated: an unresolvable XDG/HOME, an invalid pointer
//     file, or an unwritable path yields an empty path / -1 / errorCode
//     -1 (and a message on stderr from the path functions), never a
//     silent empty store pretending to work.
//
// Still plaintext on disk, owner-only: libsecret/keyring storage with an
// encrypted fallback is the rest of Phase 55 and is not claimed here.
//
// Path strings cross the API as std::wstring through convert_s2w /
// convert_w2s (ClientShared/format_string.cpp, compiled via Base), which
// on non-Windows widen/narrow byte by byte. That preserves UTF-8 path
// bytes exactly, matching how the Mac implementation passes paths.

#include "../CookiesEngine.h"
#include "../format_string.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

namespace
{

bool isAbsolutePath(const std::string &path)
{
	return !path.empty() && path[0] == '/';
}

std::string parentDirOf(const std::string &path)
{
	std::string::size_type slash = path.rfind('/');
	if (slash == std::string::npos)
		return std::string();
	if (slash == 0)
		return std::string("/");
	return path.substr(0, slash);
}

std::string baseNameOf(const std::string &path)
{
	std::string::size_type slash = path.rfind('/');
	if (slash == std::string::npos)
		return path;
	return path.substr(slash + 1);
}

// XDG base directories: a relative value is invalid per the XDG spec and
// is ignored; without an absolute HOME there is no honest default.
std::string xdgBaseDir(const char *envName, const char *homeSuffix)
{
	const char *value = std::getenv(envName);
	if (value && isAbsolutePath(value))
		return std::string(value);
	const char *home = std::getenv("HOME");
	if (home && isAbsolutePath(home))
		return std::string(home) + homeSuffix;
	return std::string();
}

std::string defaultCookiesPath()
{
	std::string base = xdgBaseDir("XDG_DATA_HOME", "/.local/share");
	if (base.empty())
		return std::string();
	return base + "/Roblox/cookies.txt";
}

std::string pointerFilePath()
{
	std::string base = xdgBaseDir("XDG_CONFIG_HOME", "/.config");
	if (base.empty())
		return std::string();
	return base + "/Roblox/cookies-path";
}

void reportPathError(const char *what, const std::string &path)
{
	std::fprintf(stderr, "CookiesEngine: %s '%s': %s\n", what,
		path.c_str(), std::strerror(errno));
}

// Create every missing component of dir with mode 0700. Existing
// intermediate directories are left alone (they may be shared XDG
// bases); the leaf is tightened to 0700 when tightenLeaf is set and we
// own it. A symlinked leaf is refused: session cookies do not get
// redirected through a link somebody else may have planted.
bool ensureDirectoryChain(const std::string &dir, bool tightenLeaf)
{
	if (!isAbsolutePath(dir))
	{
		errno = EINVAL;
		return false;
	}

	std::string current;
	std::string::size_type pos = 0;
	while (pos < dir.size())
	{
		std::string::size_type next = dir.find('/', pos);
		if (next == std::string::npos)
			next = dir.size();
		if (next > pos)
		{
			current += '/';
			current += dir.substr(pos, next - pos);
			bool leaf = (next == dir.size());
			struct stat st;
			if (::lstat(current.c_str(), &st) != 0)
			{
				if (errno != ENOENT)
					return false;
				if (::mkdir(current.c_str(), 0700) != 0)
				{
					if (errno != EEXIST)
						return false;
				}
				else if (::chmod(current.c_str(), 0700) != 0)
				{
					return false;
				}
				if (::lstat(current.c_str(), &st) != 0)
					return false;
			}
			if (leaf && S_ISLNK(st.st_mode))
			{
				errno = ELOOP;
				return false;
			}
			if (!S_ISDIR(st.st_mode))
			{
				errno = ENOTDIR;
				return false;
			}
			if (leaf && tightenLeaf)
			{
				if (st.st_uid != ::geteuid())
				{
					errno = EPERM;
					return false;
				}
				if (::chmod(current.c_str(), 0700) != 0)
					return false;
			}
		}
		pos = next + 1;
	}
	return true;
}

// Our own app directory gets the 0700 tightening; a caller-chosen
// parent (bootstrapper path elsewhere) is created 0700 where missing
// but an existing directory there is not chmodded behind its owner.
bool ensureParentDir(const std::string &filePath)
{
	std::string dir = parentDirOf(filePath);
	if (dir.empty())
	{
		errno = EINVAL;
		return false;
	}
	return ensureDirectoryChain(dir, baseNameOf(dir) == "Roblox");
}

bool parentDirExists(const std::string &filePath)
{
	std::string dir = parentDirOf(filePath);
	struct stat st;
	return !dir.empty() && ::stat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// Serializes cookie operations across processes and threads. The lock
// is taken on the parent directory because the cookie file's inode is
// replaced by the atomic rename on every write.
struct DirLock
{
	int fd;
	explicit DirLock(const std::string &dir) : fd(-1)
	{
		fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
		if (fd >= 0 && ::flock(fd, LOCK_EX) != 0)
		{
			int saved = errno;
			::close(fd);
			fd = -1;
			errno = saved;
		}
	}
	~DirLock()
	{
		if (fd >= 0)
			::close(fd); // closing releases the flock
	}
	bool locked() const { return fd >= 0; }
private:
	DirLock(const DirLock &);
	DirLock &operator=(const DirLock &);
};

// Read a whole owner-only regular file. Returns false on error with
// errno set; a missing file is reported through missing=true and is
// not an error (an empty store, honestly empty).
bool readOwnerOnlyFile(const std::string &path, std::string &content, bool &missing)
{
	content.clear();
	missing = false;
	int fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW);
	if (fd < 0)
	{
		if (errno == ENOENT)
		{
			missing = true;
			return true;
		}
		return false;
	}
	struct stat st;
	if (::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != ::geteuid())
	{
		int saved = errno ? errno : EPERM;
		::close(fd);
		errno = saved;
		return false;
	}
	if ((st.st_mode & 0077) != 0 && ::fchmod(fd, 0600) != 0)
	{
		int saved = errno;
		::close(fd);
		errno = saved;
		return false;
	}
	char buf[4096];
	for (;;)
	{
		ssize_t n = ::read(fd, buf, sizeof(buf));
		if (n < 0)
		{
			if (errno == EINTR)
				continue;
			int saved = errno;
			::close(fd);
			errno = saved;
			return false;
		}
		if (n == 0)
			break;
		content.append(buf, (std::string::size_type)n);
	}
	::close(fd);
	return true;
}

bool writeAllFd(int fd, const std::string &content)
{
	std::string::size_type done = 0;
	while (done < content.size())
	{
		ssize_t n = ::write(fd, content.data() + done, content.size() - done);
		if (n < 0)
		{
			if (errno == EINTR)
				continue;
			return false;
		}
		done += (std::string::size_type)n;
	}
	return true;
}

// Atomic replace: 0600 temp file in the same directory, fsync, rename,
// fsync the directory so the rename itself is durable.
bool writeFileAtomic(const std::string &path, const std::string &content)
{
	std::string dir = parentDirOf(path);
	std::string pattern = dir + "/.cookies.XXXXXX";
	std::vector<char> tmp(pattern.begin(), pattern.end());
	tmp.push_back('\0');
	int fd = ::mkstemp(&tmp[0]);
	if (fd < 0)
		return false;
	bool ok = ::fchmod(fd, 0600) == 0 && writeAllFd(fd, content) &&
		::fsync(fd) == 0;
	int saved = errno;
	if (::close(fd) != 0 && ok)
	{
		ok = false;
		saved = errno;
	}
	if (ok && ::rename(&tmp[0], path.c_str()) != 0)
	{
		ok = false;
		saved = errno;
	}
	if (!ok)
	{
		::unlink(&tmp[0]);
		errno = saved;
		return false;
	}
	int dirFd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY);
	if (dirFd >= 0)
	{
		::fsync(dirFd);
		::close(dirFd);
	}
	return true;
}

void parseInto(std::map<std::string, std::string> &values, const std::string &data)
{
	values.clear();
	std::string::size_type s = 0;
	while (s < data.size())
	{
		std::string::size_type e = data.find('&', s);
		if (e == std::string::npos)
			break; // trailing partial pair (incl. legacy space padding)
		std::string pair = data.substr(s, e - s);
		std::string::size_type m = pair.find('=');
		if (m != std::string::npos && m > 0)
			values[pair.substr(0, m)] = pair.substr(m + 1);
		s = e + 1;
	}
}

std::string serializeValues(const std::map<std::string, std::string> &values)
{
	std::string out;
	for (std::map<std::string, std::string>::const_iterator i = values.begin();
		i != values.end(); ++i)
	{
		out += i->first;
		out += '=';
		out += i->second;
		out += '&';
	}
	return out;
}

bool validKeyValue(const std::string &key, const std::string &value)
{
	return !key.empty() &&
		key.find('&') == std::string::npos &&
		key.find('=') == std::string::npos &&
		key.find('\0') == std::string::npos &&
		value.find('&') == std::string::npos &&
		value.find('\0') == std::string::npos;
}

// Load values under an already-held DirLock. Missing file = empty.
bool loadValues(const std::string &path,
	std::map<std::string, std::string> &values)
{
	std::string content;
	bool missing = false;
	if (!readOwnerOnlyFile(path, content, missing))
		return false;
	parseInto(values, content);
	return true;
}

} // namespace

bool CookiesEngine::reportValue(CookiesEngine &engine, std::string key, std::string value)
{
	if (!validKeyValue(key, value))
		return false;
	int rCounter = 10;
	while (rCounter >= 0)
	{
		if (engine.SetValue(key, value) == 0)
			break;
		::usleep(1000 * 50);
		rCounter--;
	}
	return rCounter >= 0;
}

std::wstring CookiesEngine::getCookiesFilePath()
{
	std::string pointer = pointerFilePath();
	std::string target;
	if (!pointer.empty() && parentDirExists(pointer))
	{
		std::string content;
		bool missing = false;
		if (!readOwnerOnlyFile(pointer, content, missing))
		{
			reportPathError("cannot read cookie path pointer", pointer);
			return std::wstring();
		}
		if (!missing)
		{
			while (!content.empty() &&
				(content[content.size() - 1] == '\n' ||
				 content[content.size() - 1] == '\r'))
				content.erase(content.size() - 1);
			if (!isAbsolutePath(content) ||
				content.find('\n') != std::string::npos ||
				content.find('\0') != std::string::npos)
			{
				std::fprintf(stderr,
					"CookiesEngine: invalid cookie path in '%s'\n",
					pointer.c_str());
				return std::wstring();
			}
			target = content;
		}
	}
	if (target.empty())
		target = defaultCookiesPath();
	if (target.empty())
	{
		std::fprintf(stderr,
			"CookiesEngine: no XDG_DATA_HOME/HOME to place the cookie file\n");
		return std::wstring();
	}
	// Like the Mac implementation, resolving the path creates the
	// parent directories (0700) so the constructor can create the file.
	if (!ensureParentDir(target))
	{
		reportPathError("cannot create cookie directory for", target);
		return std::wstring();
	}
	return convert_s2w(target);
}

void CookiesEngine::setCookiesFilePath(std::wstring &path)
{
	std::string target = convert_w2s(path);
	if (!isAbsolutePath(target) ||
		target.find('\n') != std::string::npos ||
		target.find('\0') != std::string::npos)
	{
		std::fprintf(stderr,
			"CookiesEngine: refusing non-absolute cookie path '%s'\n",
			target.c_str());
		return;
	}
	std::string pointer = pointerFilePath();
	if (pointer.empty() || !ensureParentDir(pointer))
	{
		reportPathError("cannot create cookie path pointer directory for",
			pointer.empty() ? target : pointer);
		return;
	}
	DirLock lock(parentDirOf(pointer));
	if (!lock.locked() || !writeFileAtomic(pointer, target + "\n"))
		reportPathError("cannot write cookie path pointer", pointer);
}

CookiesEngine::CookiesEngine(std::wstring path)
{
	fileName = path.empty() ? getCookiesFilePath() : path;
	if (fileName.empty())
	{
		std::fprintf(stderr,
			"CookiesEngine: no cookie file path; operations will fail\n");
		return;
	}
	// Win/Mac create the file in the constructor (fopen "a"); do the
	// same, owner-only, so a later GetValue sees an honest empty store.
	std::string narrow = convert_w2s(fileName);
	if (!ensureParentDir(narrow))
	{
		reportPathError("cannot create cookie directory for", narrow);
		return;
	}
	DirLock lock(parentDirOf(narrow));
	if (!lock.locked())
	{
		reportPathError("cannot lock cookie directory for", narrow);
		return;
	}
	std::string content;
	bool missing = false;
	if (!readOwnerOnlyFile(narrow, content, missing))
	{
		reportPathError("cannot open cookie file", narrow);
		return;
	}
	if (missing && !writeFileAtomic(narrow, std::string()))
		reportPathError("cannot create cookie file", narrow);
}

void CookiesEngine::ParseFileContent(std::fstream &f)
{
	f.seekg(0, std::ios::end);
	std::streamoff len = f.tellg();
	if (len < 0)
	{
		values.clear();
		return;
	}
	std::vector<char> buf((std::vector<char>::size_type)len);
	f.seekg(0, std::ios::beg);
	if (len > 0)
		f.read(&buf[0], len);
	parseInto(values, std::string(buf.begin(), buf.end()));
}

void CookiesEngine::FlushContent(std::fstream &f)
{
	// Stream-level helper kept for the header contract; the operations
	// below write through writeFileAtomic instead, which also truncates
	// and fsyncs -- something an fstream alone cannot do.
	f.seekp(0, std::ios::beg);
	f << serializeValues(values);
	f.flush();
}

int CookiesEngine::SetValue(std::string key, std::string value)
{
	if (fileName.empty() || !validKeyValue(key, value))
		return -1;
	std::string path = convert_w2s(fileName);
	if (!ensureParentDir(path))
		return -1;
	DirLock lock(parentDirOf(path));
	if (!lock.locked())
		return -1;
	if (!loadValues(path, values))
		return -1;
	values[key] = value;
	return writeFileAtomic(path, serializeValues(values)) ? 0 : -1;
}

std::string CookiesEngine::GetValue(std::string key, int *errorCode, bool *exists)
{
	if (!errorCode || !exists)
		return std::string();
	*exists = false;
	*errorCode = 0;
	if (fileName.empty())
	{
		*errorCode = -1;
		return std::string();
	}
	std::string path = convert_w2s(fileName);
	if (!parentDirExists(path))
		return std::string(); // no store yet: honestly empty
	DirLock lock(parentDirOf(path));
	if (!lock.locked() || !loadValues(path, values))
	{
		*errorCode = -1;
		return std::string();
	}
	std::map<std::string, std::string>::const_iterator i = values.find(key);
	if (i == values.end())
		return std::string();
	*exists = true;
	return i->second;
}

int CookiesEngine::DeleteValue(std::string key)
{
	if (fileName.empty() || key.empty())
		return -1;
	std::string path = convert_w2s(fileName);
	if (!parentDirExists(path))
		return 0; // nothing stored, nothing to delete
	DirLock lock(parentDirOf(path));
	if (!lock.locked() || !loadValues(path, values))
		return -1;
	if (values.erase(key) == 0)
		return 0;
	return writeFileAtomic(path, serializeValues(values)) ? 0 : -1;
}
