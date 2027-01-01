# Roblox Studio build audit (wave 6 at `8491c918`, root wiring wave 7 at `bcb7f878`)

> **Status: audit + guarded CMake target, now wired into the root
> build. Studio does not build on Linux yet, and nothing here claims
> otherwise.** No Qt bump is made or implied by the wiring: the
> Phase 70 Qt decision is recorded below (Qt 6 system packages when
> Phase 70 executes, no Qt 5 stepping stone), and until that port
> starts Qt 4 remains the only supported major in the CMake target.

Studio is the heart of the project (offline Windows/macOS/Linux, see
`PHASES.md`), so this audit records exactly how it builds today and how the
guarded Linux target is wired into the root build.

## How Studio builds today

### Windows: `RobloxStudio/RobloxStudio.vcxproj`

- Application, `v140_xp` toolset, Win32 only
  (Debug/NoOpt/ReleaseTest/Release), output `RobloxStudioBeta.exe`.
- Qt is the vendored tree: headers from `Library/Qt/include`
  (QtCore, QtGui, ActiveQt, QtWebKit, QtNetwork, QtXml), libraries
  `qtmain/QtGui4/QtCore4/QtNetwork4/QtXml4/QtWebKit4` from
  `Library/Qt/lib`, image-format plugins copied post-build from
  `Library/Qt/plugins`. This is the Qt 4.8.5 vendoring `PHASES.md`
  and `docs/linux-audit.md` already record; there are no Linux Qt
  binaries or `moc`/`uic`/`rcc` tools in that tree to reuse.
- Code generation is MSBuild custom rules, not CMake:
  `RobloxStudio/QtBuildRules.props` runs `Library/Qt/bin/moc.exe`,
  `uic.exe` and `rcc.exe` into the project directory, which is why
  72 `moc_*.cpp` files and `qrc_RobloxStudio.cpp` are listed as
  `ClCompile` inputs (73 generated files of the 185 listed).
- Item counts in the project: 185 `ClCompile` (99 local Studio
  sources including `filewatcher/`, 6 shared sources from
  `App/script`, `ClientShared` and `ClientBase`, 7 Windows-only
  sources from `Win/`, 73 generated), 72 `Moc` headers, 7 `Uic`
  forms, 1 `Rcc` (`RobloxStudio.qrc`, 369 embedded files), 40
  `ClInclude`, 1 `ResourceCompile` (`RobloxStudio.rc`).
- 12 `ProjectReference`s supply the engine: App, Base, Network,
  App.BulletPhysics, boost.static, CSG, Log, graphics3D, GfxBase,
  GfxCore, GfxRender, RbxG3D. Non-Qt link inputs include SDL2,
  `qtnribbon3` (QTitanRibbon), `sgCore`, zlib, libcurl and
  `fmod_vc`.
- Defines that matter off Windows: `RBX_STUDIO_BUILD`,
  `QT_ROBLOX_STUDIO`, `QT_NO_KEYWORDS`, `QT_THREAD_SUPPORT`,
  `MACONLY_ADVANCED_DOCK_WIDGETS`, `USE_PCH_HEADERS` (stdafx PCH;
  `stdafx.h` itself guards its Windows includes with `_WIN32`).

### macOS: `RobloxStudio/RobloxStudio.xcodeproj`

- `MACOSX_DEPLOYMENT_TARGET` 10.6, product `RobloxStudio`.
- Qt 4.8.5 frameworks from the contrib tree
  (`Qt/4.8.5/mac/Frameworks`: QtCore, QtGui, QtNetwork, QtXml,
  QtWebKit, phonon), plus Carbon/Cocoa/IOKit/OpenGL/SDL2/Breakpad
  frameworks and static `libApp.BulletPhysics/libAppDraw/libBase/
  libCSG/libG3D/libGfxBase/libGfxCore/libGfxRender/libRbxG3D`,
  boost 1.55, curl/ssl/crypto archives.
- `moc`/`uic`/`rcc` run as shell-script build rules against
  `$QT_DIR_PATH/Tools`, generating into
  `$DERIVED_FILE_DIR/Qt-AutoGen` — the Mac equivalent of the
  Windows custom rules above, and the model the CMake target
  follows (generated files belong in the build tree, never the
  source tree).
- Defines mirror Windows (`RBX_STUDIO_BUILD`, `QT_ROBLOX_STUDIO`,
  `QT_NO_KEYWORDS`, `MACONLY_ADVANCED_DOCK_WIDGETS`).

### Linux: nothing, until waves 6-7

- The root `CMakeLists.txt` builds one product, the `roblox` shared
  library from OBJECT libraries; there is no client/RCC executable
  target. Wave 6 added the guarded Studio target in
  `RobloxStudio/CMakeLists.txt` and wave 7 wired it into the root
  (below); with the option off the root build is exactly that one
  product, as before.
- `RobloxStudio/` itself is 238 top-level entries (107 headers,
  98 sources, 7 `.ui`, 1 `.qrc`, the two IDE projects, `images/`,
  `fonts/`, `content/`, `mac/`, `filewatcher/`, `Tests/`); with
  subdirectories it is the ~1,042-file tree earlier waves measured,
  mostly images. A Linux file watcher already exists
  (`filewatcher/FileWatcherLinux.cpp`) and is listed in the
  `.vcxproj` next to the Win32/OSX variants.
- Modern distros no longer ship Qt 4, and the vendored Qt is
  Windows/macOS binaries only. That is the Phase 70 decision,
  recorded below; per the current priorities no Qt bump rides along
  with the build-system wiring — the decision is written down, the
  port is not started here.

## What wave 6 added and wave 7 wired

`RobloxStudio/CMakeLists.txt`: a Linux-only, opt-in
(`RBX_BUILD_STUDIO=OFF` by default) `RobloxStudio` executable target
that

- returns immediately on non-Linux and when the option is off, so
  Windows/macOS/Android configure exactly as before;
- requires a system Qt 4 (`QtCore QtGui QtNetwork QtXml QtWebKit`,
  the same modules the IDE projects link) and fails with a message
  naming the open Phase 70 decision when it is absent — it never
  silently substitutes Qt 5/6;
- compiles the same source set as the `.vcxproj` minus the
  Windows-only `Win/` sources, the Win32/OSX file watchers and the
  checked-in generated files, and regenerates `moc`/`uic`/`rcc`
  output into the build tree via `qt4_wrap_cpp/ui/resources`;
- uses the Studio defines above minus the Windows/PCH ones, and the
  include directories the IDE projects use minus the vendored
  Windows trees (`Library/Qt`, `Library/SDL2`, `Library/boost`,
  `Win`, DSBaseClasses, SDK);
- links the root `roblox` target when it exists, plus Qt 4; the
  QTitanRibbon archive has no Linux build in the repo, so it is an
  explicit cache path (`RBX_STUDIO_QTITANRIBBON_LIBRARY`) that warns
  when unset instead of pretending the ribbon linked.

Wave 7 wired it into the root `CMakeLists.txt`, after the `roblox`
target (which the Studio target links): the root declares
`RBX_BUILD_STUDIO` (OFF by default) so the guard is visible on every
platform, and only an explicit `-DRBX_BUILD_STUDIO=ON` on desktop
Linux (`RBX_LINUX`) runs `add_subdirectory(RobloxStudio)`. OFF adds
no target, define or link input on any platform -- the only trace is
the option's cache entry -- so existing Windows/macOS/Android/Linux
configures are unchanged. ON outside desktop Linux is a root-level
configure error naming the IDE projects (Windows/macOS) instead of a
silent no-op; ON on Linux without a system Qt 4 fails inside
`RobloxStudio/CMakeLists.txt` with the Phase 70 message above. The
target can still be configured standalone for syntax checking, but a
real Studio link needs the root build's OBJECT libraries, i.e. the
root configure with the option ON.

## Phase 70 Qt decision (recorded wave 7, not yet executed)

**Decision: when Phase 70 executes, Studio moves to Qt 6 system
packages on Linux, skipping Qt 5. Until then nothing changes** -- the
guarded CMake target keeps requiring a system Qt 4, the vendored
Qt 4.8.5 keeps serving the Windows/macOS IDE projects, and no source
is ported in this wave. This records the choice and its reasons; the
Phase 70 gate itself (widget inventory + scoped port plan, below) is
still to run before any port code lands.

Options considered, against the `PHASES.md` priorities (Studio is the
heart; every existing platform keeps working; dependency bumps are
small and earned -- no major jump that forces readapting the whole
codebase without real security/performance/stability gain; Linux
stability first; prefer the distro/system version on Linux):

| Option | What it buys | What it costs / why not |
| --- | --- | --- |
| Qt 4 system packages (status quo in CMake) | Zero port; same API/modules the IDE projects link, incl. QtWebKit | Qt 4.8.7 (2015) is the final Qt 4 and upstream support ended in 2015; modern distros dropped Qt 4, so `-DRBX_BUILD_STUDIO=ON` cannot configure on a current distro (this environment has only Qt 6). A target nobody can configure is a guard, not a build. Kept only as the interim guarded state. |
| Vendored Qt 4 built for Linux | Reproducible, offline, same API as Windows/macOS | The repo vendors Windows/macOS binaries and headers, not Qt sources, so this means importing and building all of Qt 4 + its WebKit with a modern GCC, then owning security maintenance for an EOL toolkit and an ancient WebKit ourselves, forever. That is the opposite of a small, earned bump: maximum maintenance for zero upstream fixes. Rejected. |
| Qt 5 system packages | Smaller first port than Qt 6 (QtWidgets split is the main move) | Qt 5.15 is the final Qt 5; standard support ended in 2023 and even commercial extended support ended in 2025, and distros are removing it -- so Qt 5 is a second EOL landing zone and would force a second port to Qt 6 soon after. Worse, QtWebKit was already removed in Qt 5.6, so the WebKit problem (below) must be solved in the Qt 5 port anyway: Qt 5 does not even buy deferring the hard part. Rejected as a stepping stone. |
| Qt 6 system packages (chosen) | The distro/system Qt on current Linux, upstream-supported, one port instead of two; security fixes come from the distro | The largest single port of the four: QtWidgets split, removed/renamed APIs since Qt 4, no QtWebKit, QTitanRibbon has no Qt 6 Linux build. Accepted because the alternatives either cannot configure, saddle us with an EOL toolkit, or pay the port twice. The size is managed by the gate below, not by pretending it is small. |

Why this does not violate the small-bump rule: the rule rejects a
major jump that forces readapting the whole codebase *without* real
gain. Here staying is not free -- Qt 4 cannot configure on modern
distros at all, which blocks the project's stated heart (Studio
offline on Linux) -- and the gain is concrete: a supported,
distro-packaged toolkit with upstream security fixes. The port is
also scoped to `RobloxStudio/` plus the ribbon, not the shared core:
Qt is linked by the Studio executable target, not by the root
`roblox` target, and the whole path is behind the Linux-only
`RBX_BUILD_STUDIO` guard, so Windows/macOS/Android builds are
untouched by it. The Qt 4 CMake path stays until the Qt 6 target
actually builds.

Known hard parts the Phase 70 gate must scope before port code:

- **Widget/module inventory** (the Phase 70 gate in `PHASES.md`):
  every Qt class/module Studio uses (today QtCore, QtGui, QtNetwork,
  QtXml, QtWebKit per the IDE projects), mapped to its Qt 6 home or
  removal, with counts -- this sizes the port instead of guessing.
- **QtWebKit**: removed upstream since Qt 5.6, so `RobloxWebDoc`/
  `RobloxWebPage` and friends need Qt WebEngine, a reduced embedded
  view, or removal of the web-doc feature on Linux. Offline-first
  priorities favour not dragging a browser engine in for pages that
  mostly fail offline anyway; the inventory decides.
- **QTitanRibbon**: no Linux/Qt 6 build in the repo; replace with
  plain QtWidgets toolbars/menus or remove the ribbon on Linux
  (`RBX_STUDIO_QTITANRIBBON_LIBRARY` stays the explicit escape hatch
  until then).
- **Build rules**: `qt4_wrap_cpp/ui/resources` become the Qt 6
  AUTOMOC/AUTOUIC/AUTORCC equivalents; generated files stay in the
  build tree, never the source tree, as wave 6 set up.
- **Windows/macOS**: unchanged by this decision. Whether they later
  follow to Qt 6 (performance is the driver there, per priorities)
  is a separate decision after Linux Studio builds; the vendored
  Qt 4.8.5 IDE builds keep working meanwhile.

Revisit trigger: if the widget inventory shows a Qt 6 blocker that
makes the single port disproportionate (e.g. a WebKit dependency
with no acceptable replacement), Phase 70 reopens this record with
that evidence instead of silently landing on Qt 5.

## SoundBackend in the IDE projects

Phase 16 split sound behind `App/include/util/SoundBackend.h`, with
`App/util/SoundBackendFmod.cpp` as the Windows/macOS/Android
implementation. `App/CMakeLists.txt` lists both, but neither
`App/App.vcxproj` nor `App/App.xcodeproj` did, so the Windows and
macOS Studio builds would fail to link
`RBX::SoundBackend::createSystem`. This wave adds the header and the
FMOD implementation to both projects (all four Xcode targets:
App, App Studio, App Test, App iOS, following the existing
SoundEffect entries). `SoundBackendNone.cpp` is Linux-only
selection and is deliberately not added to either IDE project.
The Studio projects themselves compile no App sources (they take
App as a project reference / static library), so they need no
SoundBackend entries of their own.

## Still pending (declared, not done)

- A real Linux Studio configure/compile from the root: needs a Qt 4
  install this environment does not have (only Qt 6 is present, and
  using it would be the Phase 70 bump), so `-DRBX_BUILD_STUDIO=ON`
  currently stops at the Qt 4 check by design. The guard paths
  (OFF on Linux, ON without Qt 4, ON/OFF with a simulated Darwin
  system name) are verified with a throwaway mini-CMake project
  using the real root block and the real `RobloxStudio/CMakeLists.txt`;
  see the commit message. A full repo build is still pending and is
  not claimed.
- Phase 70 execution (widget inventory, then the Qt 6 port recorded
  above), QTitanRibbon on Linux, `SharedLauncher`
  and other `Win/`-only Studio dependencies, packaging (Phase 81).
