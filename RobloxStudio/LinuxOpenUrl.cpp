/**
 * LinuxOpenUrl.cpp
 *
 * Implementation of the Linux system-browser layer declared in
 * LinuxOpenUrl.h. See that header and docs/linux-webview.md for
 * the decision this implements (system browser via xdg-open,
 * offline-first, no Qt WebEngine) and the result semantics.
 *
 * Safety shape, in order:
 *   1. The URL is validated before anything is launched. Only
 *      http/https with a real host passes; this also means the
 *      argument handed to xdg-open can never start with '-', so
 *      it cannot be parsed as an xdg-open option.
 *   2. xdg-open is reached by fork + execvp with the URL as one
 *      argv entry. No shell (no system(), no popen(), no
 *      "/bin/sh -c"), so quotes, ';', '$()' and friends inside a
 *      URL are inert data for the browser, never commands.
 *   3. An exec-failure pipe (write end close-on-exec) reports the
 *      child's errno back to Studio, so a missing xdg-open is a
 *      clear named error instead of a silent no-op. There is no
 *      fake stub and no guessed fallback browser.
 *   4. The launcher is double-forked and setsid()'d with its
 *      stdio redirected to /dev/null: Studio does not block on
 *      the browser, does not reap it, and does not die with it.
 */

#include "LinuxOpenUrl.h"

#ifdef RBX_LINUX

#include <cerrno>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace RBX {
namespace LinuxOpenUrl {

namespace {

void setMessage(std::string* out, const std::string& message)
{
	if (out)
		*out = message;
}

bool startsWithCaseInsensitive(const std::string& text,
			       const char* prefix)
{
	const std::size_t prefixLength = std::strlen(prefix);
	if (text.size() < prefixLength)
		return false;
	for (std::size_t i = 0; i < prefixLength; ++i)
	{
		if (std::tolower(static_cast<unsigned char>(text[i])) !=
		    std::tolower(static_cast<unsigned char>(prefix[i])))
			return false;
	}
	return true;
}

bool isValidPort(const std::string& port)
{
	if (port.empty() || port.size() > 5)
		return false;
	long value = 0;
	for (std::size_t i = 0; i < port.size(); ++i)
	{
		if (!std::isdigit(static_cast<unsigned char>(port[i])))
			return false;
		value = value * 10 + (port[i] - '0');
	}
	return value >= 1 && value <= 65535;
}

// Host part of the authority, already split from any :port.
// Accepts a reg-name (letters, digits, '.', '-', '_'), an IPv4
// literal (same character set) or a bracketed IPv6 literal.
// Anything else -- notably '@' userinfo, which is rejected by
// the caller before this runs -- does not pass.
bool isValidHost(const std::string& host)
{
	if (host.empty())
		return false;
	if (host[0] == '[')
	{
		// Bracketed IPv6 literal: [hex, ':' and '.' inside].
		if (host.size() < 4 || host[host.size() - 1] != ']')
			return false;
		bool sawColon = false;
		for (std::size_t i = 1; i + 1 < host.size(); ++i)
		{
			const unsigned char c =
				static_cast<unsigned char>(host[i]);
			if (host[i] == ':')
				sawColon = true;
			else if (!std::isxdigit(c) && host[i] != '.')
				return false;
		}
		return sawColon;
	}
	for (std::size_t i = 0; i < host.size(); ++i)
	{
		const unsigned char c = static_cast<unsigned char>(host[i]);
		if (!std::isalnum(c) && host[i] != '.' && host[i] != '-' &&
		    host[i] != '_')
			return false;
	}
	// A host of only dots/dashes is not a host.
	return std::isalnum(static_cast<unsigned char>(host[0])) != 0;
}

} // namespace

bool isOpenableUrl(const std::string& url, std::string* reason)
{
	// Browsers and xdg-open both get confused by very long URLs;
	// nothing Studio legitimately opens comes near this.
	const std::size_t kMaxUrlLength = 8192;
	if (url.empty() || url.size() > kMaxUrlLength)
	{
		setMessage(reason, "the URL is empty or unreasonably long");
		return false;
	}

	for (std::size_t i = 0; i < url.size(); ++i)
	{
		const unsigned char c = static_cast<unsigned char>(url[i]);
		if (c <= 0x20 || c == 0x7f || url[i] == '\\' ||
		    url[i] == '"' || url[i] == '<' || url[i] == '>' ||
		    url[i] == '`')
		{
			setMessage(reason,
				   "the URL contains whitespace or "
				   "control characters");
			return false;
		}
	}

	std::size_t authorityStart;
	if (startsWithCaseInsensitive(url, "http://"))
		authorityStart = 7;
	else if (startsWithCaseInsensitive(url, "https://"))
		authorityStart = 8;
	else
	{
		setMessage(reason,
			   "only http:// and https:// URLs can be "
			   "opened in the system browser");
		return false;
	}

	// Authority runs to the first '/', '?' or '#'.
	std::size_t authorityEnd = url.find_first_of("/?#", authorityStart);
	if (authorityEnd == std::string::npos)
		authorityEnd = url.size();
	const std::string authority =
		url.substr(authorityStart, authorityEnd - authorityStart);
	if (authority.empty())
	{
		setMessage(reason, "the URL has no host");
		return false;
	}
	if (authority.find('@') != std::string::npos)
	{
		// user:pass@host is a credential leak and a phishing
		// shape; Studio never needs it.
		setMessage(reason,
			   "URLs with embedded credentials are not opened");
		return false;
	}

	std::string host = authority;
	std::string port;
	if (authority[0] == '[')
	{
		const std::size_t close = authority.find(']');
		if (close == std::string::npos)
		{
			setMessage(reason, "the URL host is malformed");
			return false;
		}
		host = authority.substr(0, close + 1);
		if (close + 1 < authority.size())
		{
			if (authority[close + 1] != ':')
			{
				setMessage(reason,
					   "the URL host is malformed");
				return false;
			}
			port = authority.substr(close + 2);
		}
	}
	else
	{
		const std::size_t colon = authority.rfind(':');
		if (colon != std::string::npos)
		{
			host = authority.substr(0, colon);
			port = authority.substr(colon + 1);
			if (host.find(':') != std::string::npos)
			{
				setMessage(reason,
					   "the URL host is malformed");
				return false;
			}
		}
	}

	if (!isValidHost(host))
	{
		setMessage(reason, "the URL host is malformed");
		return false;
	}
	if (!port.empty() && !isValidPort(port))
	{
		setMessage(reason, "the URL port is malformed");
		return false;
	}
	return true;
}

Result openUrlInSystemBrowser(const std::string& url,
			      std::string* errorMessage)
{
	std::string reason;
	if (!isOpenableUrl(url, &reason))
	{
		setMessage(errorMessage,
			   "Not opening URL in the system browser: " +
				   reason + ".");
		return InvalidUrl;
	}

	// Exec-failure pipe: the write end is close-on-exec, so a
	// successful execvp closes it and the parent reads EOF; a
	// failed execvp writes its errno through it first. This is
	// how a missing xdg-open becomes a named error instead of
	// a silent no-op, without Studio waiting on the browser.
	int pipeFds[2];
	if (::pipe(pipeFds) != 0)
	{
		setMessage(errorMessage,
			   std::string("Could not launch xdg-open: ") +
				   std::strerror(errno) + ".");
		return LaunchFailed;
	}
	for (int i = 0; i < 2; ++i)
	{
		const int flags = ::fcntl(pipeFds[i], F_GETFD);
		if (flags >= 0)
			::fcntl(pipeFds[i], F_SETFD, flags | FD_CLOEXEC);
	}

	const pid_t child = ::fork();
	if (child < 0)
	{
		const int savedErrno = errno;
		::close(pipeFds[0]);
		::close(pipeFds[1]);
		setMessage(errorMessage,
			   std::string("Could not launch xdg-open: ") +
				   std::strerror(savedErrno) + ".");
		return LaunchFailed;
	}

	if (child == 0)
	{
		// Intermediate child: fork the real launcher and exit
		// at once so it is reparented and Studio never has to
		// reap the browser. Only async-signal-safe calls and
		// _exit from here on.
		::close(pipeFds[0]);
		const pid_t launcher = ::fork();
		if (launcher != 0)
			::_exit(launcher < 0 ? 1 : 0);

		::setsid();
		const int devNull = ::open("/dev/null", O_RDWR);
		if (devNull >= 0)
		{
			::dup2(devNull, STDIN_FILENO);
			::dup2(devNull, STDOUT_FILENO);
			::dup2(devNull, STDERR_FILENO);
			if (devNull > STDERR_FILENO)
				::close(devNull);
		}

		// No shell: xdg-open is exec'd directly and the URL
		// is a single argv entry, inert whatever it contains.
		char* const argv[] = {
			const_cast<char*>("xdg-open"),
			const_cast<char*>(url.c_str()),
			NULL
		};
		::execvp("xdg-open", argv);

		// execvp only returns on failure: report errno to the
		// parent through the pipe, then die.
		const int execErrno = errno;
		const char* cursor =
			reinterpret_cast<const char*>(&execErrno);
		std::size_t remaining = sizeof(execErrno);
		while (remaining > 0)
		{
			const ssize_t written =
				::write(pipeFds[1], cursor, remaining);
			if (written <= 0)
				break;
			cursor += written;
			remaining -= static_cast<std::size_t>(written);
		}
		::_exit(127);
	}

	// Parent: reap the intermediate child (it exits immediately),
	// then read the pipe. EOF with no errno means execvp
	// succeeded and the write end closed on exec.
	::close(pipeFds[1]);
	int status = 0;
	while (::waitpid(child, &status, 0) < 0 && errno == EINTR)
	{
	}

	int execErrno = 0;
	std::size_t received = 0;
	char* cursor = reinterpret_cast<char*>(&execErrno);
	while (received < sizeof(execErrno))
	{
		const ssize_t count = ::read(pipeFds[0], cursor + received,
					     sizeof(execErrno) - received);
		if (count == 0)
			break; // EOF: exec succeeded.
		if (count < 0)
		{
			if (errno == EINTR)
				continue;
			break;
		}
		received += static_cast<std::size_t>(count);
	}
	::close(pipeFds[0]);

	if (received == sizeof(execErrno) && execErrno != 0)
	{
		if (execErrno == ENOENT)
		{
			setMessage(errorMessage,
				   "Could not open the URL: xdg-open was "
				   "not found on PATH. Install xdg-utils "
				   "(or your distro's equivalent) so "
				   "Studio can open links in your system "
				   "browser.");
			return XdgOpenNotFound;
		}
		setMessage(errorMessage,
			   std::string("Could not launch xdg-open: ") +
				   std::strerror(execErrno) + ".");
		return LaunchFailed;
	}
	if (received != 0)
	{
		setMessage(errorMessage,
			   "Could not launch xdg-open: the launcher "
			   "failed without reporting why.");
		return LaunchFailed;
	}
	return Opened;
}

} // namespace LinuxOpenUrl
} // namespace RBX

#endif // RBX_LINUX
