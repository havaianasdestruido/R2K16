# Studio offline on Linux — inventory (wave 6, F4)

What stops Roblox Studio from opening and editing a local place with no
network and no account on Linux, audited at `linux-main` `8491c918`
(re-checked against `d4946429`; none of the files below changed between
the two). Read as text through the GitHub API; no build was run.

Priorities (PHASES.md, confirmed by Pato 2026-12-31): Studio offline is
the heart, Linux stability/GCC first, small earned bumps only, no
platform regresses. Rule for auth: **no fake stub** — either a real
session or an honest "not logged in / offline" state with a clear error.

Already done before this wave: Studio settings on XDG
(`RobloxSettings` -> `$XDG_CONFIG_HOME/RobloxStudio/RobloxSettings.ini`,
temp location -> `$XDG_DATA_HOME/Roblox`, commit `88a50392`), App
`FileSystem` XDG user/cache/logs dirs (`50ad4e81`), XDG path layer
(Phase 23). This inventory is what remains around them.

## Startup sequence, in order (RobloxMainWindow ctor)

| # | Blocker | Where | Offline behaviour today | Fix / phase |
|---|---------|-------|-------------------------|-------------|
| 1 | No Studio CMake target; Qt 4.8.5 vendored, `QTitanRibbon`, `.vcxproj`/`.xcodeproj` only | `RobloxStudio/`, audit §7.3 | Nothing to run at all | Phase 70-71. **Achado for F2** (Studio CMake target is F2's posse), not patched here |
| 2 | `checkUpdater()` non-Mac branch uses ATL `CEvent` unguarded | `RobloxStudio/RobloxMainWindow.cpp` `checkUpdater` | Does not compile off Windows/Mac; conceptually a bootstrapper handshake Linux does not have (Phase 57: no Windows patcher port) | **Patched this wave**: Win32 branch kept, other non-Mac platforms return true (nothing to signal) |
| 3 | Client settings fetched over HTTP and waited on (`settingsFuture.get()`) before the UI exists | `RobloxMainWindow.cpp` ctor; `Roblox.cpp` `globalInit` AB-test fetch + `waitForHttpAuthentication()` | Failure is caught and logged, but startup latency is bounded by HTTP timeouts, not by local work; fast flags silently fall back to defaults | Inventory only: needs a cached-settings / explicit offline default decision (Phase 63/66), not a drive-by |
| 4 | `authenticateUserAsync(urlArg, ticketArg)` runs unconditionally, even IDE mode with no ticket | `RobloxMainWindow.cpp` ctor -> `AuthenticationHelper::authenticateUserAsync` | With no `.ROBLOSECURITY` cookie it still fires `authenticateQtWebkitSession()` -> `GET game/GetCurrentUser.ashx` (10 s wait in the future); result is "not logged in" discovered via network timeout offline | **Patched this wave** (Linux): no ticket + no cookie = honest local "not authenticated", no request. With a cookie, the existing flow is unchanged |
| 5 | Analytics on the startup path: InfluxDB init, Google Analytics lottery init, retention dates, internet probe (`roblox.com` + `google.com`) | `RobloxMainWindow.cpp` ctor, `checkInternetConnectionSendCounter` | Fire-and-forget, but offline Studio still phones home / probes; retention uses `QSettings("Roblox","Retention")` (Qt default location, not the XDG ini the rest of Studio now uses) | Inventory only: consent/opt-out is Phase 17/58 territory; do not silently delete telemetry in a porting patch |
| 6 | No file argument -> web Start Page (`/My/Places.aspx`), after blocking on `waitForQtWebkitAuthentication()` | `RobloxMainWindow::handleCommandLineOptions`, `openStartPage` | **The** offline blocker: double-clicking Studio (IDE mode, `main.cpp` defaults to IDE with no args) opens a login web page instead of an empty place; offline it is a dead page | **Patched this wave** (Linux): no place opened + no script + no auth ticket -> open `NEW_PLACE_FILENAME` (empty local place, same as File > New). Website-launch arguments keep the old behaviour |
| 7 | `validateMachine()` uploads MAC addresses to `game/validate-machine` | `AuthenticationHelper::validateMachine`, `App/util/MachineIdUploader.cpp` | No caller found in the Studio sources read for this inventory; if wired in, offline failure is already non-fatal (`RESULT_MachineAccepted` on exception/empty id) | Inventory only; confirm caller before Phase 71 gate |

## Auth / login / cookies

- There is no local/offline account concept: identity is the
  `.ROBLOSECURITY` cookie plus `game/GetCurrentUser.ashx`
  (`AuthenticationHelper::getLoggedInUserUrl`, `RobloxUser`). Offline
  editing must therefore be the *unauthenticated* state, with
  publish/upload/team-create failing clearly — never a fabricated user.
  `RobloxUser::getUserId()` blocks on `waitForHttpAuthentication()` and
  a future `.get()`; with patch 4 there is no pending future to wait on
  when there is no session.
- `RobloxCookieJar` persists cookies (including `.ROBLOSECURITY`) in
  plaintext via `QSettings("Roblox", "RobloxStudioBrowser")` — Qt's
  default location, outside the XDG config dir Studio settings moved
  to, with default file permissions. **Patched this wave** (Linux):
  `$XDG_CONFIG_HOME/RobloxStudio/RobloxStudioBrowser.ini`, tightened to
  owner-only after sync. Still plaintext — libsecret/keyring is
  Phase 55, and this patch does not pretend otherwise.
- `ClientShared/CookiesEngine` has Win/Mac/Mobile implementations only;
  `ClientShared/CMakeLists.txt` lists all three (unbuilt custom target)
  and Base compiles the Mobile one, whose every operation silently
  returns empty/-1. That is exactly the fake-stub shape PHASES.md bans:
  on Linux it must either be a real Phase 55 implementation or fail
  loudly. **Achado** (CMake wiring is F2/F3 posse); not patched here.
- SSL errors are ignored for `.robloxlabs.com` in
  `AuthenticationHelper::onSSLErrors`. Pre-existing, all platforms;
  noted, not changed in a Linux wave.

## Paths / content / settings

- `AppSettings.xml` is read only from the executable directory, and the
  shipped `ContentFolder` is `..\..\..\content` (backslashes). On Linux
  that path never resolves, and if the file is missing both
  `m_contentFolder` and `m_baseURL` stay silently empty —
  `RobloxSettings::recoverAssets()` then installs an empty asset folder
  and empty base URL into `ContentProvider`. **Patched this wave**
  (Linux): separator normalisation, lookup also in
  `<exe>/../share/RobloxStudio` and `$XDG_DATA_HOME/RobloxStudio`
  (installed layout), and a loud `qWarning` naming the paths tried
  instead of silent emptiness. Windows/macOS lookup unchanged.
- Content itself is local: `content/` in the repo,
  `RobloxStudio/content/FirstPlace*.rbxl`, and File > New opens an
  empty in-memory place (`NEW_PLACE_FILENAME` -> `fileToOpen = ""`), so
  an empty place needs no network and no content download. Asset ids in
  an opened place still resolve through `ContentProvider` (HTTP for
  uncached ids) — offline that must degrade to placeholders/errors per
  asset, Phase 35/45, not block opening the place.
- Web-backed docks (Toolbox, Game Explorer, Team Create, tutorials,
  plugin manage page) all build URLs from `RobloxSettings::getBaseURL()`
  and will be dead offline; they must not block the editor. Inventory
  only — each needs its own empty-state pass in Phase 71-74.
- `AuthoringSettings`: `pluginsDir`/`modelPluginsDir` derive from
  `tempLocation()` (now XDG data — good), but `defaultScriptFileDir`,
  `recentSavesDir` and `autoSaveDir` are `Documents/ROBLOX/...` via
  `QDesktopServices::DocumentsLocation`. Usable on Linux, but autosaves
  in Documents is a Mac/Windows assumption; moving them is a
  user-visible location change for Phase 74, not a drive-by.
- Built-in plugins folder is derived by string-replacing `content`
  with `BuiltInPlugins` in the content path (`RobloxSettings.cpp`);
  works only while the installed layout keeps that sibling relationship.
  Noted; the separator patch keeps the derivation intact on Linux.

## What "offline Studio opens" still needs after this wave

1. F2: Studio CMake target + Qt decision (Phase 70-71) — nothing runs
   without it. F3: root CMake wiring. F1: sound (not an offline
   blocker; `SoundService` already has a silent backend).
2. Cached client settings / explicit offline fast-flag defaults (#3).
3. Phase 55 cookies/session storage (keyring), replacing the Mobile
   `CookiesEngine` stub in the Linux build.
4. Empty states for web-backed docks; per-asset offline degradation in
   `ContentProvider`.
5. Telemetry consent/opt-out on Linux (#5).

Build pendente declarado: no R2K16 build was run for this inventory or
the patches that follow it in this wave (local clone/build blocked);
verification is diff/guard inspection against the `linux-main` sources
read through the GitHub API.
