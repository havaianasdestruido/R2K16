# Roblox Studio Qt 6 migration plan (Phase 70, wave 8)

> **Status: steps 1-4 executed (wave 9); steps 5-8 pending.**
> Step 1 (CMake Qt 6 target beside the Qt 4 guard) landed with
> `RBX_STUDIO_QT_MAJOR=4|6`, default 4 unchanged, AUTOMOC /
> AUTOUIC / AUTORCC and C++17 on the Qt 6 target only, and a
> configure-time warning that the web-view (step 5) and ribbon
> (step 6) sources do not compile against Qt 6 yet. No default
> has flipped and no Qt 4 path has been deleted: that is step 8.
> Decision (wave 7, `docs/linux-studio.md`): Qt 6 system packages
> on Linux, no Qt 5 stepping stone. Inventory:
> `docs/linux-qt6-inventory.md`. This plan sequences the port so
> each step is one commit with a build gate, per the project
> method, and so Windows/macOS keep working at every step. > The guarded CMake target changes only as each step lands.

## Ground rules

- **Linux only, behind the existing guard.** Every step lands
  behind `RBX_BUILD_STUDIO` on desktop Linux. Windows
  (`RobloxStudio.vcxproj`, vendored Qt 4.8.5) and macOS
  (`RobloxStudio.xcodeproj`) builds must stay byte-identical in
  behaviour; shared source edits must compile under Qt 4.8.5 too,
  or be fenced with `#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)`.
  Whether Windows/macOS later follow to Qt 6 is a separate
  decision after Linux Studio builds (wave 7 record).
- **One commit per step, build per step.** A step that does not
  build goes back for correction in its own commit. Push only
  with Pato's permission, as always.
- **No Qt 5, no vendored Qt.** System packages only; the minimum
  Qt 6 version is the oldest the target distros ship (this
  machine: 6.4.2) unless a step proves it needs newer.
- **String-based connect stays.** The 440 `SIGNAL()`/`SLOT()`
  call sites compile in Qt 6. Converting them is a later cleanup
  with its own inventory, not a Phase 70 gate.
- **Revisit trigger (from wave 7):** if the WebKit or ribbon
  decision (steps 5–6) makes the single port disproportionate,
  Phase 70 reopens the decision record with that evidence instead
  of silently landing on Qt 5.

## Decisions needed before step 5 (not before step 1)

Resolved 2027-01-01 (Pato): decision 1 is (b) -- web view via the
system browser on Linux, no embedded WebEngine; decision 2
(ribbon) stays open. Steps 5-6 execute those outcomes; steps 1-4
below were written to be valuable under every outcome and are
unaffected by the choice.

Steps 1–4 need no product decision. These two do, and the plan
is written so they can be decided while steps 1–4 run:

1. **Web view on Linux** (111 `QWeb*` occurrences, 13 files;
   inventory §QtWebKit). Options:
   a. *Qt WebEngine* (`qt6-webengine-dev`): keeps embedded
      browser doc/dialogs, costs a Chromium dependency and an
      async redesign of the 17 `QWebFrame`/`QWebElement` DOM/JS
      call sites plus WebChannel bridging.
   b. *No embedded web view on Linux* (recommended starting
      point, offline-first): browser doc and web dialogs stubbed
      or removed behind the Linux guard, URLs open in the system
      browser via `QDesktopServices::openUrl` (already used 31×).
      Upload/import-asset flows get a native file-dialog fallback
      or are declared unavailable on Linux until scoped.
   c. *Reduced embedded view* (e.g. `QTextBrowser` for help
      pages only, 3 occurrences already): only if (b) loses a
      flow that must work offline.
2. **Ribbon on Linux** (32 files reference ribbon types; no
   Qt 6/Linux QTitanRibbon in repo). Options:
   a. *Plain QtWidgets toolbars/menus* replacing the ribbon main
      window on Linux, reusing the same `QAction`s (429
      occurrences — actions are the shared currency either way).
   b. *No ribbon, minimal main window* first (Phase 71 gate is
      "Studio opens an empty place", not ribbon parity), ribbon
      replacement scoped after Studio builds.

Recommendation recorded for the decider, not decided here:
1(b) + 2(b) get a building Studio fastest with the least new
dependency surface; both keep the door open to 1(a)/2(a) later
without redoing steps 1–4.

## Steps

### Step 1 — CMake: Qt 6 target beside the Qt 4 guard

`RobloxStudio/CMakeLists.txt`: `find_package(Qt6 COMPONENTS Core
Gui Widgets Network Xml PrintSupport Concurrent)`, AUTOMOC /
AUTOUIC / AUTORCC on, link `Qt6::Widgets` etc. Keep the Qt 4 path
selectable (e.g. `RBX_STUDIO_QT_MAJOR=4|6`, default unchanged)
until the Qt 6 target builds, then flip the default and delete
the Qt 4 path in its own commit. Generated files stay in the
build tree. Gate: configure succeeds with system Qt 6.4.2 and
fails with a clear message when Qt 6 is absent; OFF and non-Linux
configures unchanged (same mini-CMake guard scenarios as wave 7,
extended).

### Step 2 — Mechanical removed-API fixes (compile under both)

The bounded list from the inventory, each edit Qt 4-compatible
or version-fenced: wrong-case includes (`QToolbar`,
`QPushbutton`, `QTextstream`), `setResizeMode` →
`setSectionResizeMode` (13), `toAscii()` → `toLatin1()` (28),
`QString::null` → `QString()` (3), `qSort` → `std::sort` (5),
`QStyleOptionViewItemV4` → `QStyleOptionViewItem` (14),
`QWheelEvent::delta()` → `angleDelta().y()` (3, fenced),
umbrella includes `<QtGui>`/`<QtWebKit>` → per-class includes.
Gate: Windows/macOS source still compiles against Qt 4.8.5
headers (syntax check where a full IDE build is unavailable,
declared as such), Linux Qt 6 compile errors shrink to steps
3–6 only.

Executed (wave 9): new `RobloxStudio/QtCompat.h` carries the
fenced shims (`RBXStyleOptionViewItem` alias,
`rbxSetHeaderResizeMode`, `rbxWheelEventDelta`) so call sites
stay single-version. `toAscii()` (27 of 28; the remaining one
is in the step 5 web-view file `RobloxWebDoc.cpp`),
`QString::null` (3), `qSort`/`qStableSort` (5, to
`std::sort`/`std::stable_sort`), wrong-case includes (2 of 3;
`QToolbar` sits in the step 6 ribbon header) and the `<QtGui>`
umbrella in `stdafx.h` (fenced to `<QtWidgets>` on Qt 6) are
done. `QListView::setResizeMode` (3) is a different function
that still exists in Qt 6 and was left alone; the 10
`QHeaderView` sites go through the shim because
`setSectionResizeMode` does not exist in Qt 4.8.
`QAbstractItemView::viewOptions()` (removed in Qt 6, adjacent
to a V4 site in `RobloxReportView.cpp`) is fenced to
`initViewItemOption()`. Declared build state: `QtCompat.h`
plus equivalent call-site shapes compile and run against the
system Qt 6.4.2 in isolation; the Studio target itself does
not build yet (steps 3-6 sites remain) and no Qt 4 IDE build
was run -- Qt 4 compatibility is by construction (old call in
the `#else` branch, or an API present in both versions).

### Step 3 — Platform macros and screen geometry

`Q_WS_MAC`/`Q_WS_WIN32`/`Q_WS_WIN` (56) → `Q_OS_MACOS`/`Q_OS_WIN`,
normalising existing `Q_OS_WIN32`/`Q_OS_MAC`/`Q_OS_MACX`
spellings; `QDesktopWidget` + `QApplication::desktop()` (8 + 9)
→ `QScreen` (`primaryScreen()` / `screens()`), fenced so Qt 4
keeps the old path. Gate: same as step 2; no behaviour change on
Windows/macOS by construction (macro equivalence reviewed per
site, listed in the commit body).

Executed (wave 9), with one spelling deviation from the text
above, for dual-version correctness: `Q_WS_MAC` became
`Q_OS_MACX`, not `Q_OS_MACOS`, because `Q_OS_MACOS` does not
exist in Qt 4.8 (an `#ifdef` on it would silently disable the
macOS code in the IDE build), while `Q_OS_MACX` is defined by
Qt 4.8 on Mac OS X and by Qt 6 exactly when `Q_OS_MACOS` is.
`Q_WS_WIN`/`Q_WS_WIN32`/`Q_OS_WIN32` became `Q_OS_WIN` (defined
by both versions on Windows, 32- and 64-bit), and existing
`Q_OS_MAC` became `Q_OS_MACX` (in Qt 6 `Q_OS_MAC` means any
Darwin, including iOS; Studio is desktop-only). Two headers
whose Windows-only `Q_OBJECT` class/slots sit under the guard
(`RobloxStudioVerbs.h`, `RbxWorkspace.h`, both carrying a
"must be Q_WS_WIN32 so moc picks it up" comment) keep a dual
`#if defined(Q_OS_WIN) || defined(Q_WS_WIN32)` guard: moc
predefines no platform macro (verified with system Qt 6.4.2
moc), AUTOMOC passes the target's compile definitions (step 1
defines `Q_OS_LINUX` for exactly this), and the Qt 4 MSBuild
moc rule's view was not provable from here, so the old spelling
stays as a fallback instead of risking a silently un-moc'd
class on Windows. Remaining `Q_WS_*` sites are the step 5
web-view file (1) and the step 6 ribbon file (5).
`QDesktopWidget`/`desktop()` sites (9 calls, 8 includes) go
through `rbxScreenGeometry`/`rbxAvailableGeometry`/
`rbxPhysicalDpiX` in `QtCompat.h` (QScreen on Qt 6, the old
calls on Qt 4; include-only files just lost the include).
Declared build state: the helpers compile and run against
system Qt 6.4.2 (offscreen) in isolation; no Studio target
build and no Qt 4 IDE build was run.

### Step 4 — QRegExp → QRegularExpression

72 occurrences in 15 files, including `indexIn`/`cap`/
`exactMatch` (14). Rewrite per call site with syntax review
(anchoring and greediness differ); do **not** bridge with
Qt5Compat unless a site proves untranslatable — a bridge package
is a dependency the offline install then carries forever, and
the count is small enough to finish. Fence with `QT_VERSION` if
the Qt 4 IDE builds must keep compiling the same files. Gate:
unit-testable sites (script syntax highlighting, intellisense)
get before/after match checks; declared where no test exists.

Executed (wave 9): `RBXRegExp` alias in `QtCompat.h`
(`QRegularExpression` on Qt 6, `QRegExp` on Qt 4, no Qt5Compat
bridge) carries every site that only passes the object to
`QString`/`QTextDocument` methods; the stateful API
(`indexIn`/`lastIndexIn` + `cap()`/`matchedLength()`,
`setCaseSensitivity`, `setPatternSyntax(FixedString)`,
`QRegExp::escape`, `isEmpty()`) goes through
`rbxRegExpMatch`/`rbxRegExpSetCaseSensitivity`/
`rbxRegExpSetFixedString`/`rbxRegExpEscape`/
`pattern().isEmpty()`. All 15 inventory files are converted;
no `QRegExp` remains outside `QtCompat.h`'s Qt 4 branch.
Backward search is implemented by trying start positions from
the offset down, preserving `lastIndexIn`'s overlapping-match
behaviour. Patterns were reviewed per site: all are PCRE
compatible, none used `exactMatch` or minimal matching; one
pre-existing greediness quirk was found and preserved, not
fixed (the gameserver pattern in `RobloxIDEDoc.cpp` captures
only the last digit of its second group under both engines).
Declared build state: `QtCompat.h` plus the actual patterns
from the intellisense, fold-comment, URL-matcher, gameserver,
debugger, fixed-string find, filename-escape, backward-search
and `QTextDocument::find` sites compile and pass match/capture
assertions against system Qt 6.4.2 in isolation; there is no
in-tree unit test for these sites, the Studio target does not
build yet (steps 5-6), and no Qt 4 IDE build was run.

### Step 5 — Web view decision executed

Implement decision 1. If (b): `RobloxBrowser`, `RobloxWebPage`,
`RobloxWebDoc`, `WebDialog` excluded from the Linux source set
(or stubbed to system-browser behaviour), references in the 9
referencing files fenced, upload/import flows given their
declared fallback. If (a): add `WebEngineWidgets` component,
port the 4 implementation files, redesign DOM/JS sites to
async `runJavaScript` + WebChannel, package notes updated.
Either way the Qt 4 IDE builds keep QtWebKit untouched. Gate:
Linux Studio links without QtWebKit; the chosen behaviour is
documented in `docs/linux-studio.md`.

### Step 6 — Ribbon decision executed

Implement decision 2. Linux source set excludes
`RobloxRibbonMainWindow`/`GalleryItemColor` Qtitan includes;
main window comes from `RBXMainWindow.ui` with plain
toolbars/menus over the existing actions, or the minimal window
if 2(b). `RBX_STUDIO_QTITANRIBBON_LIBRARY` escape hatch removed
or kept explicitly, not silently. Gate: Studio main window
opens on Linux (feeds Phase 71), actions reachable, no Qtitan
symbol in the Linux link.

### Step 7 — Forms, resources, runtime smoke

AUTOUIC over the 7 `.ui` files, AUTORCC over
`RobloxStudio.qrc` (369 files), font loading via
`QFontDatabase`, image-format plugins from the system Qt.
Smoke: Studio starts, opens an empty place (Phase 71 gate),
Explorer/Properties/toolbox skeleton visible. Gate: recorded
run on this machine's Qt 6.4.2, declared as one distro data
point, not "Linux works".

### Step 8 — Close-out

Flip `RBX_STUDIO_QT_MAJOR` default to 6 and delete the Qt 4
CMake path; update `docs/linux-studio.md` (decision executed,
packages per distro family, minimum Qt 6 version), `PHASES.md`
Phase 70 gate marked with evidence links; packaging notes for
Phase 81 (runtime deps: Qt6 Widgets/Network/Xml/PrintSupport,
plus WebEngine only if decision 1(a)). Gate: fresh configure
with only system Qt 6 present builds Studio; Qt 4 absence is no
longer an error path.

## Explicitly out of scope

- Converting 440 string-based `connect()` / 121 `invokeMethod`
  sites (later cleanup, own inventory).
- Windows/macOS Qt 6 (separate decision after Linux builds).
- Qt Quick/QML, Svg, Sql, multimedia — unused today, not added.
- Any change to shared core for Qt's sake; Qt stays in the
  Studio executable target.
- Performance work on Studio UI (Linux stability first, per
  priorities; Windows/macOS performance is their own track).

## Risks, named

- **First-compile surprise:** inventory is textual (221/224 files
  fetched); the real error list appears at step 1–2 and may add
  sites. The step structure absorbs that; the counts say it is
  bounded, not zero.
- **Behaviour drift:** `QRegExp` semantics, `QScreen` geometry
  vs `QDesktopWidget`, SSL error signatures in Network — each
  has a named step and gate above.
- **Distro spread:** verified package facts are Qt 6.4.2 on this
  machine. Older/newer Qt 6 and other distro package names are
  step 8 documentation work, not assumed here.
- **Web/ribbon scope creep:** decisions 1–2 are the only places
  this port can balloon; the revisit trigger exists for exactly
  that, and steps 1–4 are valuable under every outcome.
