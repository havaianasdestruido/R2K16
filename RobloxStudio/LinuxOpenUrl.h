/**
 * LinuxOpenUrl.h
 *
 * Open an http/https URL in the user's system browser on Linux.
 *
 * Decision (Pato, 2027-01-01): the Phase 70 web view on Linux is the
 * system browser (offline-first), not Qt WebEngine. There is no
 * embedded web view on Linux; anything that used to render a web
 * page inside Studio either opens in the system browser through
 * this layer or stays unavailable until it gets a native fallback.
 * Design and consequences: docs/linux-webview.md.
 *
 * This header is deliberately Qt-free (std::string in, enum +
 * message out) so the layer compiles and is testable without Qt,
 * and so callers in the Qt 4/Qt 6 Studio sources only need a
 * QString -> std::string conversion at the call site.
 *
 * Everything is fenced behind RBX_LINUX (defined by the root CMake
 * build on desktop Linux). On Windows/macOS this header declares
 * nothing and LinuxOpenUrl.cpp is an empty translation unit; the
 * IDE projects do not list either file and are unchanged.
 */

#pragma once

#ifdef RBX_LINUX

#include <string>

namespace RBX {
namespace LinuxOpenUrl {

enum Result
{
	// xdg-open was exec'd with the URL as its single argument.
	// This means the launcher started, not that a browser window
	// is guaranteed to be visible: xdg-open and the browser run
	// detached, and their later failures are theirs to report.
	Opened,

	// The URL was rejected before anything was launched: not an
	// http/https URL, no host, embedded whitespace/control
	// characters, userinfo in the authority, or a bad port.
	// Only http and https are ever handed to the system browser;
	// file:, javascript:, data: and friends never leave Studio
	// through this layer.
	InvalidUrl,

	// No xdg-open executable was found on PATH (execvp failed
	// with ENOENT). The error message names the missing tool so
	// the user can install xdg-utils; nothing is silently
	// swallowed and no fallback browser is guessed.
	XdgOpenNotFound,

	// Launching failed for another reason (fork/pipe failure, or
	// execvp failed with an errno other than ENOENT). The error
	// message carries the errno description.
	LaunchFailed
};

// Validate a URL for openUrlInSystemBrowser without launching
// anything. Returns true only for http:// or https:// URLs with a
// non-empty host and no whitespace/control characters, backslashes
// or userinfo. When reason is non-null and the URL is rejected,
// *reason says why, in words fit to show the user or log.
bool isOpenableUrl(const std::string& url, std::string* reason);

// Validate, then open the URL in the system browser by fork/exec
// of xdg-open with the URL as a single argv entry. No shell is
// involved at any point, so URL metacharacters cannot become
// commands. The launcher is detached (double fork + setsid), so
// Studio neither blocks on it nor accumulates zombie children.
// When errorMessage is non-null and the result is not Opened,
// *errorMessage carries a clear, user-presentable explanation.
Result openUrlInSystemBrowser(const std::string& url,
			      std::string* errorMessage);

} // namespace LinuxOpenUrl
} // namespace RBX

#endif // RBX_LINUX
