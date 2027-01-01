# Roblox Studio build audit (wave 6, at `linux-main` 8491c918)

> **Status: audit + guarded CMake target only. Studio does not build on
> Linux yet, and nothing here claims otherwise.** No Qt bump is made or
> implied: the Phase 70 Qt decision in `PHASES.md` is still open, and
> this document deliberately keeps Qt 4 as the only supported major
> until that decision is taken.

Studio is the heart of the project (offline Windows/macOS/Linux, see
`PHASES.md`), so this audit records exactly how it builds today before
any Linux target is wired into the root build.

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

### Linux: nothing, until now

- The root `CMakeLists.txt` builds one product, the `roblox` shared
  library from OBJECT libraries; there is no Studio (or client/RCC)
  executable target and no `add_subdirectory(RobloxStudio)`.
- `RobloxStudio/` itself is 238 top-level entries (107 headers,
  98 sources, 7 `.ui`, 1 `.qrc`, the two IDE projects, `images/`,
  `fonts/`, `content/`, `mac/`, `filewatcher/`, `Tests/`); with
  subdirectories it is the ~1,042-file tree earlier waves measured,
  mostly images. A Linux file watcher already exists
  (`filewatcher/FileWatcherLinux.cpp`) and is listed in the
  `.vcxproj` next to the Win32/OSX variants.
- Modern distros no longer ship Qt 4, and the vendored Qt is
  Windows/macOS binaries only. That is the Phase 70 decision
  (Qt 5/6 system packages + QTitanRibbon replacement/removal);
  per the current priorities it is **not** taken here — no big Qt
  bump rides along with a build-system audit.

## What this wave adds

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

It is **not** wired into the root `CMakeLists.txt` yet: that file is
outside this front's ownership, and adding
`add_subdirectory(RobloxStudio)` after the `roblox` target (guarded
by `RBX_LINUX`) is the one-line follow-up for the root owner. Until
then the target can be configured standalone for syntax checking,
but a real Studio link needs the root build's OBJECT libraries.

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

- Root `add_subdirectory(RobloxStudio)` wiring (root owner).
- A real Linux Studio configure/compile: needs a Qt 4 install this
  environment does not have (only Qt 6 is present, and using it
  would be the Phase 70 bump). Verified instead with a throwaway
  mini-CMake project replicating the guard/option/Qt4-missing
  paths; see the commit message.
- Phase 70 Qt decision, QTitanRibbon on Linux, `SharedLauncher`
  and other `Win/`-only Studio dependencies, packaging (Phase 81).
