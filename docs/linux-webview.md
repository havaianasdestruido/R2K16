# Linux web view: system browser, no embedded engine (Phase 70)

> **Decision (Pato, 2027-01-01):** on Linux, Studio has **no embedded
> web view**. URLs open in the user's **system browser** through
> `xdg-open`, offline-first. Qt WebEngine is not adopted, and no
> Chromium is dragged into the install for pages that mostly fail
> offline anyway. This resolves option 1(b) in
> `docs/linux-qt6-plan.md` ("Decisions needed before step 5") and
> the QtWebKit row of `docs/linux-qt6-inventory.md`. Windows/macOS
> keep QtWebKit from the vendored Qt 4.8.5, unchanged.

## Why this was the open question

QtWebKit was removed upstream in Qt 5.6; there is no Qt 6 home for
`QWebView`/`QWebPage`/`QWebFrame`/`QWebElement`. The wave 8
inventory counted 111 `QWeb*` occurrences in 13 `RobloxStudio/`
files: 4 implementation files (`RobloxBrowser`, `RobloxWebPage`,
`RobloxWebDoc`, `WebDialog`) and 9 referencing files
(`RbxWorkspace`, `RobloxContextualHelp`, `RobloxMainWindow`,
`RobloxToolBox`, `RobloxTutorials`, `UpdateUIManager`, and
friends). Qt WebEngine would have covered view/page/navigation at
a coarse level but not the synchronous DOM/JS-bridge API this code
uses (17 `QWebFrame`/`QWebElement` call sites become an async
redesign), and it costs a full browser engine dependency. The
offline-first priority — Studio's heart is opening and editing
places offline on Windows/macOS/Linux — points the other way:
the Start Page already opens an empty place offline (wave 6), so
nothing in the core loop needs a web page rendered in-process.

## The layer: `RobloxStudio/LinuxOpenUrl.{h,cpp}`

One small, Qt-free layer is the only sanctioned way for Linux
Studio code to open a URL:

- **API:** `RBX::LinuxOpenUrl::openUrlInSystemBrowser(url, &error)`
  returning `Opened` / `InvalidUrl` / `XdgOpenNotFound` /
  `LaunchFailed`, plus `isOpenableUrl(url, &reason)` for
  validation without launching. `std::string` in, enum + message
  out; Qt callers convert `QString` at the call site. No Qt
  dependency means the layer compiles and is testable on its own
  and survives the Qt 4 → Qt 6 move untouched.
- **Scheme validation first:** only `http://` and `https://` with
  a non-empty, well-formed host (reg-name, IPv4 or bracketed
  IPv6, optional valid port) are opened. `file:`, `javascript:`,
  `data:` and every other scheme are rejected before anything is
  launched, as are whitespace/control characters, backslashes and
  `user:pass@host` userinfo. A side effect worth naming: the
  argument handed to `xdg-open` can never start with `-`, so it
  cannot be parsed as an `xdg-open` option.
- **No shell, ever:** `fork` + `execvp("xdg-open", ...)` with the
  URL as a single argv entry. No `system()`, no `popen()`, no
  `/bin/sh -c`; `;`, `$()`, quotes and friends inside a URL are
  inert data for the browser, never commands.
- **Missing `xdg-open` is a clear error, not a stub:** an
  exec-failure pipe (write end close-on-exec) carries the child's
  `errno` back to Studio. `ENOENT` becomes `XdgOpenNotFound` with
  a message naming `xdg-open`/`xdg-utils`; other failures become
  `LaunchFailed` with the `errno` description. Nothing silently
  no-ops and no fallback browser is guessed.
- **Detached:** double fork + `setsid`, stdio to `/dev/null`.
  Studio does not block on the browser, does not reap it, and
  does not die with it. `Opened` therefore means "`xdg-open` was
  exec'd", not "a browser window is guaranteed visible" — later
  browser failures are the browser's to report.
- **Guarded:** everything sits behind `RBX_LINUX` (defined by the
  root CMake build on desktop Linux). Off Linux the header
  declares nothing and the `.cpp` is an empty translation unit;
  the Windows/macOS IDE projects do not list either file.

Callers must surface a non-`Opened` result (log or dialog) using
the returned message; ignoring it re-creates the silent no-op
this layer exists to remove.

## What has no embedded web view on Linux, and what happens instead

| Surface (today, QtWebKit) | On Linux |
| --- | --- |
| Start Page web content | Not rendered in-process. The offline Start Page already opens an empty place (wave 6); any web link from it goes through `LinuxOpenUrl` to the system browser. |
| `RobloxWebDoc` browser document (address bar, in-Studio browsing) | No in-Studio browser document. URLs that would open one open in the system browser instead. |
| `WebDialog` / `UploadDialog` (`/Game/Upload.aspx`) / `ImportAssetDialog` | The embedded dialog does not exist on Linux. These flows read a result element out of the page DOM (`#DialogResult`), which a system browser cannot hand back, so they are **unavailable on Linux until scoped a native fallback** (native file dialog + the existing HTTP layer). Opening the upload page in the system browser is possible for a human, but Studio must not pretend it can observe the outcome. |
| `RobloxContextualHelp` (wiki help pane, JS DOM restyle) | No embedded help pane. A help topic opens `http://wiki.roblox.com/index.php/<topic>` in the system browser through the layer. |
| `RobloxTutorials` (embedded tutorial frames) | No embedded frames. Tutorial/“See All” links open in the system browser; the first such call site is wired in this wave. |
| `RobloxToolBox` web view (DOM-scraped toolbox items) | The DOM-scraping path has no Linux equivalent; toolbox content needs a native/API path, scoped separately. Not faked with a browser window Studio cannot read. |
| Web auth / cookies (`AuthenticationHelper` keeps the HTTP layer and the WebKit user in sync) | There is no WebKit user to sync on Linux. HTTP-layer authentication stands on its own; any flow that depended on logging in inside an embedded page needs its own scoped design (system-browser login cannot return cookies to Studio by itself). This document does not claim auth is solved — it names the gap. |
| `RobloxBrowser`/`RobloxWebPage` popups, link delegation, JS window objects | Gone with the embedded view; link clicks that survive as Studio UI actions route through `LinuxOpenUrl`. |

The pattern is deliberate: **open-in-browser where a human
reading a page is the whole flow; declared unavailable where
Studio was reading the page back.** No fake stub returns success
for a flow that did not happen.

## Wiring status and remaining integration

- The layer and this document land first; `LinuxOpenUrl.cpp`
  still needs one line in `RBX_STUDIO_SOURCES` in
  `RobloxStudio/CMakeLists.txt` (owned by the CMake/Qt 6 front,
  not edited here).
- Existing `QDesktopServices::openUrl` call sites (31 occurrences
  in 11 files per the wave 8 inventory) are **not** bulk-replaced:
  they keep working under Qt 6, and each migrates to this layer
  when its file is touched by the Qt 6 port (plan step 5), so the
  scheme validation and named `xdg-open` error apply uniformly
  without a flag-day diff. New Linux URL-opening code uses the
  layer directly.
- Plan step 5 then excludes `RobloxBrowser`, `RobloxWebPage`,
  `RobloxWebDoc` and `WebDialog` from the Linux source set and
  fences the 9 referencing files; this layer is what those
  fences call where a link survives.
- Runtime dependency introduced: `xdg-open` (`xdg-utils`) at run
  time only — not a build dependency, and its absence is the
  named `XdgOpenNotFound` error above, which packaging notes
  (Phase 81) should list as a recommended runtime package.

## Verification

The layer is Qt-free C++11 and was compiled standalone
(`g++ -std=gnu++11 -DRBX_LINUX -Wall -Wextra -Werror`) with a
harness covering scheme/host/port/userinfo/whitespace rejection,
a fake `xdg-open` on `PATH` receiving a metacharacter-laden URL
as exactly one argv entry (no shell interpretation), and the
missing-`xdg-open` error. The full Studio build remains pending
the Qt 6 port; nothing here claims Studio links yet.
