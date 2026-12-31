# R2K16 Linux audit — platform assumptions inventory (Phase 0)

Inventory of every platform assumption found in the build system and module
layout of `havaianasdestruido/R2K16`, branch `linux-main`, as the Phase 0
deliverable defined in `PHASES.md` ("Inventory every platform assumption …
and publish the inventory in `docs/linux-audit.md`").

## Method and scope

- Read as text through the GitHub API (`get_file_contents`, ref
  `refs/heads/linux-main`) on 2026-12-31. No clone, no checkout, no compile:
  nothing here is a build result, and no claim below says a target builds.
- Files read in full: `PHASES.md`, `CMakeLists.txt`, `Base/CMakeLists.txt`,
  `Rendering/GfxCore/CMakeLists.txt`, `ClientShared/CMakeLists.txt`,
  `Network/CMakeLists.txt`, `Rendering/CMakeLists.txt`,
  `boostlibs/CMakeLists.txt`, `App.BulletPhysics/CMakeLists.txt` (head),
  all 17 files in `cmake/Modules/`, `Base/include/RbxPlatform.h`,
  `Base/include/rbx/SystemUtil.h`.
- `App/CMakeLists.txt` (59 KB, 1,229 lines, ~1,181 `list(APPEND …)` lines)
  was read for structure and platform conditionals only, not line by line.
- Directory listings read: repo root, `WindowsClient/`, `RobloxStudio/`,
  `RCCService/`, `Android/`, `Rendering/GfxCore/GL/`, `ClientShared/`
  (+ `Win/`, `Mac/`, `Mobile/`), `Base/rbx/` (+ `Unix/`, `Darwin/`),
  `Library/`, `fmod/`, `.github/workflows/`.
- Each row: **assumption** found, **file** where it lives, **impact on
  Linux**, and the **phase** in `PHASES.md` that resolves it. Rows are
  numbered per section; the total count is at the end.

## Already guarded on `linux-main` (commit `d3a4c90e` and follow-ups)

These were Android-shaped on `main` and are already partially fixed; they are
listed so later phases do not redo them, with what is still missing noted in
the tables below.

- `RBX_LINUX` is defined when `CMAKE_SYSTEM_NAME STREQUAL "Linux"`
  (root `CMakeLists.txt`); the "Unsupported platform" warning no longer
  fires on Linux because Linux is `UNIX`.
- `add_subdirectory(Android)` and `$<TARGET_OBJECTS:Android>` are now
  `ANDROID`-only; the final `roblox` shared library is assembled from a
  `RBX_OBJECT_LIBRARIES` list.
- Non-Android UNIX no longer links `-lGLESv2` on Linux: Linux links
  `-lGL -lX11 -ldl -lpthread -lrt` explicitly.
- `-lfmod`/`-lfmodL` is never requested on Linux, and `FMOD.cmake` only adds
  the `fmod/Android/${ANDROID_ABI}` link directory under `ANDROID`.
- `Boost.cmake`, `Curl.cmake`, `SSL.cmake`, `SDL2.cmake` use
  `find_package(…)` (system libraries) on Linux; the contrib paths
  (`boost_1_55_0`, `android/arm/curl/curl-7.43.0`,
  `android/arm/openssl/openssl-1.0.2c`, contrib `SDL2`) remain for other
  platforms. `tbb.cmake` looks for system oneTBB headers on Linux instead
  of `tbb_mac_30_056`.

Everything below is what is **still** assumed, missing, or unverified after
those guards.

## 1. Root build (`CMakeLists.txt`)

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 1.1 | `cmake_minimum_required(VERSION 3.5.0)` + `cmake_policy(SET CMP0194 OLD)` | `CMakeLists.txt` | Ancient baseline; modern CMake (≥3.27 distros) warns/refuses old policies, presets/toolchain features unavailable | 3 |
| 1.2 | `CONTRIB_PATH` env var expected; warning when unset, still prepended to `CMAKE_PREFIX_PATH` | `CMakeLists.txt` | Configure on a clean Linux box warns and pollutes prefix path; Phase 1 gate is "configure succeeds with no `CONTRIB_PATH`" — not yet true without warnings | 1, 2 |
| 1.3 | `RBX_STL_INCLUDE_DIRS` must be set by the caller (Android STL dirs); warning otherwise | `CMakeLists.txt` | Meaningless on Linux (system libstdc++), but the warning and the `SystemHeaders` glob over `${CMAKE_SYSROOT}/usr/include/*.h` still run | 1, 2 |
| 1.4 | Global flags: `-fvisibility=hidden`, `-Wall` + selective `-Wno-*`, `-std=gnu++11` forced via `CMAKE_CXX_FLAGS` cache | `CMakeLists.txt` | C++11/GNU extensions pinned globally, not per-target; cache-forced flags fight presets and compiler switching (GCC vs Clang) | 3, 4 |
| 1.5 | Eclipse generator arguments hardcoded (`CMAKE_ECLIPSE_MAKE_ARGUMENTS`) | `CMakeLists.txt` | Dead weight; signals the UNIX path was an IDE-export build, not a maintained one | 2, 9 |
| 1.6 | `APPLE`/`APPLE_IOS` derived from `CMAKE_SYSTEM_NAME`/`PROCESSOR` matching `Darwin`/`arm`; no equivalent `RBX_LINUX`-style variables beyond the one define | `CMakeLists.txt` | Module conditionals key on `ANDROID`/`WIN32`/`APPLE`/`UNIX`; Linux falls into generic `UNIX` buckets written for Android/macOS (see §2–§6) | 1, 29 |
| 1.7 | Subdirectories are unconditional except `Android`: `boostlibs`, `ClientShared`, `Base`, `Rendering`, `Network`, `App`, `App.BulletPhysics` | `CMakeLists.txt` | Every one of them must configure on Linux even before it compiles; `CSG/` is not in the graph at all (its `CMakeLists.txt` is effectively empty, 4 bytes) | 9, 18, 34 |
| 1.8 | External deps are a global `DEPENDENCIES` string of raw `-l` flags, stripped and passed to `target_link_libraries(roblox …)` | `CMakeLists.txt` | No imported targets; on Linux only `-lGL -lX11 -ldl -lpthread -lrt -lz` are linked — system Boost/curl/OpenSSL/SDL2/oneTBB found by `find_package` are **never linked** anywhere in the audited files | 9, 10–14 |
| 1.9 | Linker flags `-Wl,--no-whole-archive,--no-gc-sections` for all UNIX | `CMakeLists.txt` | GNU-ld-specific, applied without checking linker (lld/mold) or need; interacts with hidden visibility and dead-stripping of object libraries | 4, 9, 39 |
| 1.10 | Only one product: `add_library(roblox SHARED …)` from object libraries; no client, Studio, RCC, or test executable targets | `CMakeLists.txt` | There is nothing to run on Linux even if it links; shells are separate `.vcxproj`/`.xcodeproj` worlds (§7) | 39, 50, 67, 71 |
| 1.11 | Android block prints NDK variables and sets `-mfloat-abi=softfp`, `-g` in release | `CMakeLists.txt` | Correctly `ANDROID`-guarded; listed to confirm no leak into Linux flags was found | — (verified guarded) |

## 2. CMake modules (`cmake/Modules/*.cmake`, all 17 read)

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 2.1 | `Boost.cmake`: Linux `find_package(Boost REQUIRED)` sets `boost_ROOT` to the system **include** dir | `cmake/Modules/Boost.cmake` + `boostlibs/CMakeLists.txt` | `boostlibs` then globs `${boost_ROOT}/include/*.h` and compiles `${boost_ROOT}/libs/…` sources that do not exist in a distro Boost install — configure/generate breakage or empty lists, and system Boost libs are not linked (1.8) | 10 |
| 2.2 | `boostlibs` compiles pthread thread sources **and** `windows_file_codecvt.cpp` unconditionally | `boostlibs/CMakeLists.txt` | Windows-only source in the Linux graph; component set (chrono, iostreams, signals, filesystem, thread, system) is the vendored-Boost 1.55 set, not matched to system Boost version/API | 10 |
| 2.3 | `SSL.cmake`/`Curl.cmake`: Linux `find_package(OpenSSL/CURL REQUIRED)`, include dirs only | `cmake/Modules/SSL.cmake`, `Curl.cmake` | Headers found, libraries never linked (1.8); TLS behaviour vs the vendored OpenSSL 1.0.2c the code was written against is unverified | 11, 63 |
| 2.4 | `SDL2.cmake`: Linux `find_package(SDL2 REQUIRED)`, include dirs only | `cmake/Modules/SDL2.cmake` | Same link gap; `ClientShared/SDLGameController.cpp` is not in any audited source list (§4), so SDL2 currently feeds nothing | 12, 52 |
| 2.5 | `tbb.cmake`: Linux only `find_path(tbb/tbb.h)`, warning if missing, no link | `cmake/Modules/tbb.cmake` | Configure succeeds without oneTBB and fails later at compile/link; oneTBB API drift vs TBB 3.0 (`tbb_mac_30_056`/`tbb_win_30_056`) unverified | 14 |
| 2.6 | `FMOD.cmake`: headers from `fmod/include` always exposed; binaries exist only in `fmod/Android/` and `fmod/xbox/` | `cmake/Modules/FMOD.cmake`, `fmod/` listing | Sound code compiles against FMOD headers with no Linux library behind them — link failure or silent no-audio until a backend is chosen | 15, 16, 54 |
| 2.7 | `Breakpad.cmake`: unguarded contrib paths, incl. `android/arm/google-breakpad/20MAY2014/lib` as `BREAKPAD_LIB_ROOT` | `cmake/Modules/Breakpad.cmake` | Only `include()`d under `ANDROID` in the root file today, but the module itself has no Linux branch; no Linux crash reporting exists | 17, 58 |
| 2.8 | `VMProtect.cmake`: `vmprotect_ROOT = ${CONTRIB_PATH}/VMProtectWin`, included by `App` and `Network` unconditionally | `cmake/Modules/VMProtect.cmake`, `App/CMakeLists.txt`, `Network/CMakeLists.txt` | Windows-only protector headers injected into the Linux include path (empty `CONTRIB_PATH` → `/VMProtectWin`); any `#include` of it breaks, and its purpose (anti-tamper) needs a Linux decision | 38, 87 |
| 2.9 | `libwww.cmake`: `libwww_ROOT = ${CONTRIB_PATH}/w3c-libwww-5.4.0/Library/src`, included by `App` unconditionally | `cmake/Modules/libwww.cmake`, `App/CMakeLists.txt` | Four libwww C files (`HTList.c`, `HTMemory.c`, `HTParse.c`, `HTString.c`) are compiled from the contrib tree; with no `CONTRIB_PATH` they do not exist. A vendored copy exists in `Library/w3c-libwww` but is not what CMake points at | 13, 30 |
| 2.10 | `VrApi.cmake`: link directory `Rendering/VrApi/Libs/Android/${ANDROID_ABI}`, unguarded | `cmake/Modules/VrApi.cmake` | Not referenced by any audited CMake file, but is an Android-only trap if included; VR SDKs (LibOVR/OpenVR/VrApi) have no Linux story | 46 |
| 2.11 | Include-dir modules (`App.cmake`, `Base.cmake`, `ClientShared.cmake`, `Network.cmake`, `Rendering.cmake`) use global `include_directories()`; `Base.cmake` adds `Log/include` (Log target disabled) and Android headers under `ANDROID` | `cmake/Modules/*.cmake` | Global include pollution, no target-scoped usage requirements; every module sees every other module's headers, hiding missing dependencies | 9 |
| 2.12 | `Rendering.cmake` defines `GLEW_NO_GLU` only on Android | `cmake/Modules/Rendering.cmake` | Desktop Linux GL build keeps GLU assumptions in vendored GLEW (§6) | 41 |
| 2.13 | `IncludeProjectFiles.cmake` globs headers into `${target}_unbuilt` custom targets for IDE listing | `cmake/Modules/IncludeProjectFiles.cmake` | Harmless but means "listed in CMake" ≠ "compiled"; source-list parity vs `.vcxproj`/`.xcodeproj` is unmeasured | 6 |

## 3. Base (`Base/CMakeLists.txt`, `Base/include/…`)

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 3.1 | Platform sources: Android → `rbx/Android/SystemUtil.cpp` + `ifaddrs.c`; Win32 → `rbx/Win/SystemUtil.cpp`, `WindowsUtil.cpp`, `rbx/Crypt.cpp`, `util/RegistryUtil.cpp`; Apple → `rbx/Darwin/SystemUtil.cpp`. **No Linux branch** | `Base/CMakeLists.txt` | `RBX::SystemUtil::*` (14 functions declared in `Base/include/rbx/SystemUtil.h`: CPU, RAM, OS, GPU, resolution) has no Linux implementation — link errors for every caller | 20, 22 |
| 3.2 | `rbx/Unix/Crypt.cpp` compiled for all `UNIX` (incl. Linux); Windows uses `rbx/Crypt.cpp` | `Base/CMakeLists.txt`, `Base/rbx/Unix/` (only file there) | Crypto exists on paper for Linux; completeness vs OpenSSL EVP and legacy MD5/DES handling unverified | 24 |
| 3.3 | `RbxPlatform.h` comment: "obviously, it only supports windows at this time"; body is `#ifdef WIN32` + `<windows.h>`/`<intrin.h>` | `Base/include/RbxPlatform.h` | No Linux platform header content; anything relying on it for OS types/macros gets nothing on Linux | 29 |
| 3.4 | `SystemUtil.h` typedefs `uint64_t` only under `_WIN32` (`unsigned __int64`) | `Base/include/rbx/SystemUtil.h` | On Linux the header relies on some other header having defined `uint64_t` first — include-order fragility | 20, 29 |
| 3.5 | `include/util/RegistryUtil.h` listed unconditionally, `util/RegistryUtil.cpp` only on Win32 | `Base/CMakeLists.txt` | Registry-shaped settings API with no Linux (XDG) implementation behind it | 23 |
| 3.6 | Base compiles `../ClientShared/Mobile/CookiesEngine.cpp` (+ `SimpleJSON.cpp`, `format_string.cpp`) into the Base object library | `Base/CMakeLists.txt` | The **Mobile** cookies engine is what Linux would get today; session storage semantics/paths are a mobile assumption, not desktop Linux | 55 |
| 3.7 | Threading/time/CPU sources compiled unconditionally: `CEvent.cpp`, `TaskScheduler*.cpp`, `Time.cpp`, `cpucount.cpp`, `ProcessPerfCounter.cpp`, `Profiler.cpp`, `RbxCrash.cpp` | `Base/CMakeLists.txt` | Their internal `#ifdef`s (MSVC-isms, `Sleep`, `CRITICAL_SECTION`, affinity, `/proc`) were not audited here; they are the Phase 21/22 surface | 21, 22 |
| 3.8 | `include(Boost)`, `include(tbb)`, `include(Base)` at top; global `include_directories(include)` | `Base/CMakeLists.txt` | Inherits 2.1/2.5/2.11; Base cannot configure standalone against system deps yet | 9, 10, 14 |

## 4. ClientShared (`ClientShared/CMakeLists.txt`)

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 4.1 | Compiles **Win + Mac + Mobile** `CookiesEngine.cpp` together | `ClientShared/CMakeLists.txt` | Three platform implementations in one list; only saved by being unbuilt (4.2). No Linux `CookiesEngine` exists (`ClientShared/` has `Win/`, `Mac/`, `Mobile/` only) | 55 |
| 4.2 | Target is `add_custom_target(ClientShared_unbuilt …)` — "Will not be built, but it will list all project files in the IDE" | `ClientShared/CMakeLists.txt` | ClientShared has no real CMake target; its sources reach the build only via other modules' lists (Base: 3.6; App: `DataModelSerialize.cpp`, `RobloxServicesTools.cpp`) | 9, 29 |
| 4.3 | `SDLGameController.cpp/.h` and `InfluxDbHelper.cpp/.h` exist in the directory but are absent from the CMake lists | `ClientShared/` listing vs `ClientShared/CMakeLists.txt` | Gamepad and counters code is outside the CMake graph — parity drift (2.13) with a functional cost on Linux | 6, 52 |
| 4.4 | Vendored `rapidjson` headers listed from the module tree | `ClientShared/CMakeLists.txt` | Fine on Linux, but version/maintenance is vendored-tree policy, not system | 13 |

## 5. App (`App/CMakeLists.txt`, structure/conditionals only)

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 5.1 | Platform block is `ANDROID` / `WIN32` / `APPLE` only: `FileSystem`, `MemoryStats`, `StringConv`, `MachineIdUploader` each have Android/Win/Darwin variants, **none for Linux** | `App/CMakeLists.txt` lines 35–65 | Linux gets no `FileSystem` (only `util/FileSystemIndependent.cpp` in the common list), no platform `StringConv`, no `MachineIdUploader` variant, no `MemoryStats` variant — missing symbols or missing behaviour | 20, 23, 24, 30 |
| 5.2 | `util/Unix/ProgramMemoryChecker.cpp` is the only `UNIX` source; Windows gets `util/ProgramMemoryChecker.cpp` | `App/CMakeLists.txt` lines 31–33 | The one place Linux is served by a UNIX branch; correctness on Linux (vs Android/macOS) unverified | 22, 30 |
| 5.3 | `v8datamodel/SleepingJob.cpp` only on Win32 and non-iOS Apple | `App/CMakeLists.txt` lines 41–64 | Sleeping/idle job absent on Linux — behaviour difference, possibly missing symbols | 30, 47 |
| 5.4 | `util/md5.c` only on Win32/Apple | `App/CMakeLists.txt` lines 45, 57 | MD5 users on Linux have no implementation in the list (and legacy-crypto policy applies) | 24, 30 |
| 5.5 | `if(ANDROID OR UNIX)` forces C files to compile as C++ (`-xc++ -std=gnu++11`) via global `CMAKE_C_FLAGS` | `App/CMakeLists.txt` lines 15–18 | Global flag mutation from a subdirectory; Lua/libwww C sources get C++ treatment with GNU extensions on Linux | 4, 18, 32 |
| 5.6 | Includes `Curl`, `Base`, `Rendering`, `VMProtect`, `libwww` modules; global include dirs for `Lua-5.1.4/src`, `../ClientShared`, `../Network/include`, `../App.BulletPhysics` | `App/CMakeLists.txt` lines 1–11 | Inherits 2.3/2.8/2.9/2.11; Lua 5.1.4 is vendored in-tree (`Lua-5.1.4/`, 30 sources in list) | 9, 18, 32 |
| 5.7 | ~545 `SOURCES` appends in one flat list (`v8datamodel` 206, `util` 105, `v8world` 74, Lua 30, `tool` 28, `script` 20, `humanoid` 17, …), `add_library(App OBJECT …)`, one `-Wno-maybe-uninitialized` | `App/CMakeLists.txt` | No per-area targets; parity with `App.vcxproj` unmeasured; first Linux compile will surface errors in bulk, to be fixed one class per commit | 6, 30 |
| 5.8 | Common list includes `security/` sources (2) and `CookiesEngineService.cpp` | `App/CMakeLists.txt` | Golden-hash/security checks and cookie service assume platform services audited in 3.6/4.1/2.8 | 38, 55 |

## 6. Network and Rendering

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 6.1 | `CrashReporter.cpp` compiled only on Win32 | `Network/CMakeLists.txt` | No crash reporting in the Linux network stack | 17, 58 |
| 6.2 | RakNet sources via `file(GLOB raknet/Source/*.cpp)`; includes `tbb`, `VMProtect`, `App`, `Rendering` modules | `Network/CMakeLists.txt` | Glob hides the real source list (parity, 2.13); inherits 2.5/2.8; RakNet socket/threading portability to Linux unverified | 6, 14, 60 |
| 6.3 | `include/network/WebChatFilter.h` appended to `SOURCES` (a header as a source) | `Network/CMakeLists.txt` | Harmless to compilers, symptomatic of unmaintained lists | 6 |
| 6.4 | GL context selection: Android → `ContextGLAndroid.cpp`, Win32 → `ContextGLWin32.cpp`, Apple → `ContextGLEAGL.mm` + `ContextGLNSGL.mm`. **No Linux (GLX/EGL/SDL) context** | `Rendering/GfxCore/CMakeLists.txt` | GfxCore on Linux has no way to create a GL context — the single hardest rendering blocker | 40 |
| 6.5 | The Apple context files named in CMake (`ContextGLEAGL.mm`, `ContextGLNSGL.mm`) do not exist in `Rendering/GfxCore/GL/`; the directory has `ContextGLMac.mm` and `ContextGLiOS.mm` instead | `Rendering/GfxCore/CMakeLists.txt` vs `GL/` listing | CMake lists are stale even for existing platforms — parity drift is real, not hypothetical | 6 |
| 6.6 | `GL/CardboardVRGL.cpp` compiled unconditionally; `GL/GearVRGL.cpp` exists but is not listed | `Rendering/GfxCore/CMakeLists.txt`, `GL/` listing | Mobile-VR code in the desktop Linux graph; GearVR drift | 46 |
| 6.7 | Vendored GLEW (`glew/glew.cpp`, `glew/GL/{glew,glxew,wglew}.h`) compiled into GfxCore | `Rendering/GfxCore/CMakeLists.txt` | Old GLEW vs modern Mesa/core-profile loading; `wglew.h` (Windows) in the header list | 41 |
| 6.8 | `pix.cpp`/`pix.h` (PIX, the Windows GPU debugger) in the common list | `Rendering/GfxCore/CMakeLists.txt` | Windows-tooling assumption in cross-platform list; needs guard or honest stub | 41, 49 |
| 6.9 | `Rendering/CMakeLists.txt` adds `g3d`, `AppDraw`, `RbxG3D`, `GfxBase`, `GfxCore`, `GfxRender` unconditionally; none of their CMake files (spot-checked) contain platform conditionals | `Rendering/CMakeLists.txt` + submodule files | D3D9/D3D11 backends are **not** in the CMake graph at all (Windows-only via `.vcxproj`); GL backend portability inside the sources is unaudited | 41, 43, 49 |
| 6.10 | Shader build is `buildshaders.bat` + `buildshaders.sh` at repo root; vendored `Library/glsl-optimizer` and `Library/hlsl2glslfork` | root listing, `Library/` listing | HLSL→GLSL pipeline has a shell script whose Linux viability is unverified; shader cache location is not XDG-shaped | 42 |

## 7. Shells: client, Studio, RCC (no CMake at all)

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 7.1 | Client shell is `WindowsClient/` — Win32 (`main.cpp`, `Application.cpp`, `View.cpp`, `UserInput.cpp`, `RenderJob.cpp`, `WebBrowserAxDialog.cpp` (ActiveX), `ReleasePatcher.cpp`, `WindowsClient.rc`, `.vcxproj`) | `WindowsClient/` listing | No Linux client shell exists; window/input/main-loop/DataModel boot must be written (SDL2-based per plan) | 50–59 |
| 7.2 | Mac/iOS/Android/Xbox shells are separate trees (`Mac/`, `RobloxMac/`, `iOS/`, `Android/`, `XboxClient/`, `MacClient.xcodeproj`) | root listing | Confirms per-platform shell pattern; Linux follows it rather than porting Win32 | 50 |
| 7.3 | Studio is `RobloxStudio/` Qt with `.vcxproj` + `.xcodeproj`, `QTitanRibbon/`, vendored Qt in `Library/Qt` (4.8.5 per PHASES.md), plus `.mm` Mac files (`AppleCrashReporter.mm`, `BreakpadCrashReporter.mm`, `StudioMacUtilities.mm`) and `RobloxStudio.rc` | `RobloxStudio/` listing, `Library/` listing | No CMake target; Qt 4.8.5 is unmaintainable on modern distros; ribbon replacement/removal undecided | 70–74 |
| 7.4 | `RCCService/` is a Windows service (`RCCService.vcxproj`, `Message.mc`, `RCCService.rc`, `DummyWindow.cpp`, gSOAP tree) | `RCCService/` listing | Headless Linux daemon (systemd, EGL surfaceless) must be built from service-shaped code | 67, 68 |
| 7.5 | Installer/updater trees are Windows-shaped (`Installer/`, `*.PrepForUpload/`, `ScriptSigner/`, `PrepAllForUpload/`) | root listing | No Linux packaging/install layout exists | 57, 80–83 |
| 7.6 | Test trees exist (`Base.UnitTest*`, `App.UnitTest*`, `RobloxTest*`, `tests/`) but no audited CMake file references them | root listing | No CTest wiring; unit tests unchecked even on Windows per PHASES.md | 75 |

## 8. Vendored dependencies and CI

| # | Assumption | File | Impact on Linux | Phase |
|---|---|---|---|---|
| 8.1 | `Library/` vendors: `boost`, `Qt`, `SDL2`, `curl`, `zlib`, `VMProtect`, `w3c-libwww`, `glsl-optimizer`, `hlsl2glslfork`, `cpp-netlib`, `xulrunner`, `DSBaseClasses`, `Mesa`, `SDK`, `cabsdk` | `Library/` listing | Policy is system-libs-first on Linux; each vendored tree needs a keep/replace decision, and several (xulrunner, DSBaseClasses, cabsdk) are Windows-era | 10–19, 88 |
| 8.2 | FMOD binaries only for Android and Xbox | `fmod/` listing | See 2.6 — audio backend decision is on the critical path | 15, 16 |
| 8.3 | CI workflows: `docs-deploy`, `label`, `msvc`, `osv-scanner`, `scorecard`, `semgrep`, `stale`, `sync` — **no `linux.yml`**; `msvc.yml` only configures + static analysis per PHASES.md | `.github/workflows/` listing | Nothing compiles the engine in CI today, on any platform; every Linux gate in PHASES.md depends on this existing | 5, 78 |
| 8.4 | Build definitions are triple: CMake (Android/UNIX), `Roblox.sln` + `.vcxproj` (Windows), `.xcodeproj` (Apple), plus `CustomBuildRules.*`/`PropertySheets/` | root listing | Source-list drift between the three is guaranteed and unmeasured (proven in 6.5) | 6 |
| 8.5 | `App.BulletPhysics` is a flat vendored Bullet list, `add_library(… OBJECT …)`, no platform conditionals in the audited head | `App.BulletPhysics/CMakeLists.txt` | Likely portable; GCC/Clang x86_64 build unverified | 18, 33 |

## Count

**65 inventoried assumptions**: §1 root build 11, §2 CMake modules 13,
§3 Base 8, §4 ClientShared 4, §5 App 8, §6 Network/Rendering 10,
§7 shells 6, §8 vendored/CI 5. Of these, 1 (1.11) is verified already
guarded and the rest are open. The blockers on the critical path to
"anything runs on Linux" are 3.1 (no Linux `SystemUtil`), 5.1 (no Linux
App platform sources), 6.4 (no GL context), 7.1 (no client shell),
2.1/1.8 (system deps found but not linked / `boostlibs` pointing into a
distro Boost), and 2.6/8.2 (no FMOD).

## What was NOT verified

- **No build was attempted.** Configure/compile/link status of every target
  on Linux is unknown; this audit is text-only by design (Phase 0 gate is
  the inventory, Phase 1+ gates are builds).
- **Source-level `#ifdef` inventory not done.** `WIN32`/`_WIN32`/`__APPLE__`/
  `ANDROID`/`TARGET_OS_*` occurrences inside `.cpp`/`.h` files (Base
  threading/time, RakNet sockets, GfxCore GL sources, App `util/`) were not
  counted; PHASES.md Phase 0 names this inventory and it still needs a
  grep-based pass over a checkout or code search. Rows 3.7, 5.2, 6.2, 6.9
  mark the known hot spots.
- **`App/CMakeLists.txt` read for structure only** — individual source
  entries beyond the platform block and the top-directory counts were not
  checked for existence or case-sensitivity (Phases 6–8).
- **Case-sensitive include sweep, backslash paths, CRLF, `MAX_PATH`**
  (Phases 7–8): not checked.
- **`.vcxproj`/`.xcodeproj` vs CMake parity** (Phase 6): only the two
  proven drifts (6.5, 4.3) were found by listing comparison; no systematic
  diff was run.
- **Vendored trees not opened**: versions inside `Library/boost`,
  `Library/Qt`, `Library/SDL2`, etc. are taken from PHASES.md/README claims
  (Boost 1.55, Qt 4.8.5), not re-verified file by file.
- **D3D9/D3D11 backend location** not confirmed beyond "not in the audited
  CMake graph" (6.9).
- **`main` vs `linux-main` diff** not re-derived; the "already guarded"
  section is from reading `linux-main` as-is plus the `d3a4c90e` summary in
  PHASES.md. Files identical on both branches were not cross-checked
  against `main`.
