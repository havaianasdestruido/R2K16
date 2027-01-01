# Building R2K16 on Linux (`linux-main`)

> **Status: NOT verified with a real build yet.**
>
> This guide has **not** been proven by a successful local build or by CI.
> Two blockers are open:
>
> 1. The local security-verification step blocked running a real
>    clone/configure/build in the environment where this guide was written,
>    so no command below has been executed end to end against this branch.
> 2. The Linux CI workflow (`.github/workflows/linux.yml`, PHASES.md
>    Phase 5) is still waiting to be added: the GitHub app used for this
>    work does not have the `workflows` permission, so the file has to be
>    pasted in manually by the repository owner before CI can prove
>    anything.
>
> Treat every command here as "expected to be the right shape", derived
> from reading `PHASES.md`, the root `CMakeLists.txt`, the
> `cmake/Modules/*.cmake` dependency modules and the README Build section
> on `linux-main` — not as a tested recipe. When a real build or the CI
> workflow first goes green, update this banner with the date, distro,
> compiler and CMake versions that were actually used, and remove the
> parts that turned out to be wrong.

Native Linux support is being built phase by phase on the `linux-main`
branch. `PHASES.md` is the plan: Phase 0 is the audit/plan, Phase 100 is
the native-performance release gate. The Windows build (Visual Studio
2019 + v140_xp toolset, vendored Qt 4.8.5 — see the README) is a separate
path and is not covered here.

## What you get today

Reading the current tree, the Linux-specific pieces that already exist
are build-system guards, not a runnable client:

- The root `CMakeLists.txt` detects Linux, sets `RBX_LINUX` and defines
  `-DRBX_LINUX`, so Linux patches stay guarded and the
  Windows/Android/macOS builds stay unchanged (Phase 1).
- Android pieces (`add_subdirectory(Android)`,
  `$<TARGET_OBJECTS:Android>`, `-lGLESv2`, `-lfmod`) are only pulled in
  where they belong; on Linux desktop the `roblox` shared library links
  `-lGL -lX11 -ldl -lpthread -lrt` and `-lz` instead (Phase 2).
- Dependency modules prefer system libraries on Linux:
  `find_package(Boost)`, `find_package(OpenSSL)`, `find_package(SDL2)`
  and `find_package(CURL)`, plus a system oneTBB header lookup that only
  warns when missing (Phases 10–14, in progress).
- FMOD exposes headers only on Linux. There is no Linux FMOD binary in
  the repo, and nothing links `-lfmod` on Linux (Phase 15 decides the
  audio backend).

There is **no Linux client shell yet** (that is Phase 50), no Linux GL
context yet (Phase 40), and no Linux Studio (Studio is Qt 4.8.5
vendored; see Troubleshooting). A configure/build attempt today is a
build-system experiment: expect it to stop at the first module that has
not been ported yet, and treat that stop point as information for the
phase that owns it — not as a mistake in your setup.

## Known environment

The environment this guide was written against (packages installed, but
build not run — see the banner):

- Ubuntu (apt-based), GCC 13.3, CMake 3.28.
- The root `CMakeLists.txt` only requires CMake 3.5.0
  (`cmake_minimum_required(VERSION 3.5.0)`) and compiles C++ as
  `gnu++11` with `-fvisibility=hidden`. CMake presets
  (`linux-debug`, `linux-release`, `linux-asan`) are Phase 3 and are
  **not** assumed to exist yet; the commands below use plain
  `-S`/`-B` configure instead.
- The exact apt package list for that environment is kept in a reinstall
  script (`r2k16-linux-setup.sh` in the maintainer's workspace, because
  the VM can be replaced and installed packages lost). The apt command
  below is that list, verbatim.

## Dependencies

### Ubuntu / Debian (apt)

This is the known list — the same packages the setup script installs:

```sh
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential cmake ninja-build pkg-config git \
  libboost-all-dev libssl-dev libcurl4-openssl-dev \
  libsdl2-dev libtbb-dev zlib1g-dev \
  libopenal-dev libsndfile1-dev \
  libgl1-mesa-dev libegl1-mesa-dev libx11-dev \
  libpng-dev libfreetype-dev libfontconfig1-dev \
  qt6-base-dev qt6-base-dev-tools
```

Why each group is there:

- `build-essential cmake pkg-config git` — compiler, build system,
  dependency lookup, source checkout.
- `libboost-all-dev` — system Boost for `find_package(Boost)` (Phase 10;
  the vendored `Library/boost` stays for Windows).
- `libssl-dev libcurl4-openssl-dev` — system OpenSSL and libcurl
  (Phase 11; the contrib paths in `SSL.cmake`/`Curl.cmake` are Android
  builds and must never be used on Linux desktop).
- `libsdl2-dev` — system SDL2 for `find_package(SDL2)` (Phase 12; the
  vendored `Library/SDL2` is untouched).
- `libtbb-dev` — system oneTBB headers (Phase 14). `tbb.cmake` only
  warns if they are missing, but install them anyway.
- `zlib1g-dev libpng-dev libfreetype-dev libfontconfig1-dev` — Phase 13
  system packages, wired via pkg-config/CMake as that phase lands.
- `libgl1-mesa-dev libegl1-mesa-dev libx11-dev` — desktop GL/EGL/X11
  headers for the `-lGL -lX11` link line today and the Phase 40 GL
  context later.
- `libopenal-dev libsndfile1-dev` — Phase 15/16 audio: OpenAL Soft
  backend plus the libsndfile decoder it loads through.
- `qt6-base-dev qt6-base-dev-tools` — system Qt 6 >= 6.2 for Studio
  (Phase 70/71, `RBX_STUDIO_QT_MAJOR=6`): Core/Gui/Widgets/Network/
  Xml/PrintSupport/Concurrent plus moc/uic/rcc. No QtWebEngine (web
  views use the system browser). `scripts/bootstrap-linux.sh`
  installs this same list; `--print-packages apt` prints it exactly.

### Arch (pacman) — equivalents, not tested

Package names below are the usual Arch equivalents of the apt list.
They have **not** been tested against this branch; if a name is wrong
for your Arch flavour, fix it here in the same commit that proves it.

```sh
sudo pacman -S --needed \
  base-devel cmake pkgconf git \
  boost openssl curl \
  sdl2 onetbb zlib openal libsndfile \
  mesa libglvnd libx11 \
  libpng freetype2 fontconfig qt6-base
```

### Fedora (dnf) — equivalents, not tested

Same warning: usual Fedora equivalents, not tested against this branch.

```sh
sudo dnf install \
  gcc gcc-c++ make cmake pkgconf-pkg-config git \
  boost-devel openssl-devel libcurl-devel \
  SDL2-devel tbb-devel zlib-devel openal-soft-devel libsndfile-devel \
  mesa-libGL-devel mesa-libEGL-devel libX11-devel \
  libpng-devel freetype-devel fontconfig-devel qt6-qtbase-devel
```

Phase 19 is the dependency lockfile: the exact apt list for the CI image
in this file, plus Arch/Fedora equivalents, with the gate "a fresh
container builds from the documented commands only". Until that gate
runs, the pacman/dnf lists above are best-effort translations, and the
apt list is "installed on the known machine", not "proven sufficient".

## Clone the branch

```sh
git clone --branch linux-main https://github.com/havaianasdestruido/R2K16.git
cd R2K16
```

`linux-main` is branched from `main`. Linux patches are guarded
(`RBX_LINUX` / `CMAKE_SYSTEM_NAME STREQUAL "Linux"`) or are portable
fixes, so `main` (Windows/Android/macOS) must never break because of
work here.

## Configure

```sh
cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Debug
```

Expected output, based on the root `CMakeLists.txt` as read (not from a
real run):

- `CONTRIB_PATH=` followed by a warning that `CONTRIB_PATH is not set`
  if you did not set it. On Linux that warning is expected and harmless
  for now — see Troubleshooting. Do **not** point `CONTRIB_PATH` at an
  Android contrib tree to silence it.
- A warning that `RBX_STL_INCLUDE_DIRS must be set to stdlib
  directories` if you did not set it. That variable feeds an IDE
  file-listing helper (`include_project_files(SystemHeaders ...)`); it
  is not known yet whether a plain command-line build needs it. If
  configure fails there, that is a Phase 1/3 finding to record, not
  something to paper over.
- `CMAKE_SYSROOT=` and `CMAKE_PREFIX_PATH=` status lines.

If `find_package(Boost)`, `find_package(OpenSSL)`,
`find_package(SDL2)` or `find_package(CURL)` fails, the matching
`-dev` package from the dependency list is missing or not visible to
CMake. Those four are `REQUIRED` on Linux, so configure stops there by
design.

## Build

```sh
cmake --build build-linux -j"$(nproc)"
```

What this is expected to do, and where it is expected to stop:

- The top-level target is a shared library, `roblox`, assembled from
  per-module object libraries (`boost`, `Base`, `App`, `Network`,
  `G3D`, `AppDraw`, `RbxG3D`, `GfxBase`, `GfxCore`, `GfxRender`,
  `App.BulletPhysics`, `ClientShared`, `Rendering`, …). There is no
  Linux executable target yet.
- Modules that have not been ported yet will fail to compile or link.
  Known gaps from the Phase 0 audit: no Linux `SystemUtil` in `Base`
  (Phase 20), no GLX/EGL/SDL GL context in `Rendering/GfxCore`
  (Phase 40), no Linux `CookiesEngine` in `ClientShared` (Phase 55),
  and `App/CMakeLists.txt` source lists not yet reconciled with the
  `.vcxproj` (Phase 30).
- One commit per feature/fix, build after every phase: a phase that
  does not build goes back for correction in its own commit, never
  "fixed later". If you are working on a phase, your build result —
  including the exact first error — belongs in that phase's commit
  message or PR description.

Until the CI workflow exists and a local build is verified, there is no
honest "it builds" claim to make here. The first person to get a green
configure (Phase 1 gate: "configure succeeds on Ubuntu with no
`CONTRIB_PATH` set") should record the exact commands and versions in
this file.

## Troubleshooting (known issues)

### `CONTRIB_PATH is not set` warning

`CONTRIB_PATH` is the historical pointer to contrib trees (Android
OpenSSL 1.0.2c, Android curl 7.43.0, `boost_1_55_0`, `tbb_mac_30_056`,
…). On Linux the dependency modules deliberately ignore it and use
system packages instead. The warning comes from the root
`CMakeLists.txt`, which still reads the environment variable
unconditionally. Leave it unset on Linux. If a Linux configure ever
*requires* `CONTRIB_PATH`, or an Android path (`android/arm/...`,
`fmod/Android/...`, `tbb_mac_30_056`) shows up in the generated build
files, that is a Phase 2 regression: generated build files must contain
no Android paths on Linux.

### FMOD is absent on Linux

The repo ships FMOD binaries only for Android and Xbox. On Linux,
`FMOD.cmake` exposes `fmod/include` headers only, and the root
CMakeLists never asks the Linux linker for `-lfmod`/`-lfmodL`. Code
that calls FMOD will compile against the headers but has nothing to
link against yet — that is expected until Phase 15 picks the audio
backend (official FMOD Linux SDK with licence checked, OpenAL Soft, or
SDL_mixer; decision recorded in `docs/linux-audio.md`) and Phase 16
implements it, including `DistortionSoundEffect` DSP parity. Do not
"fix" this by linking an Android `.so` or by adding fake stubs that
pretend to work; a stub must return an error and be tracked by the
phase that replaces it.

### Qt 4.8.5 / Studio does not build on Linux

Studio is built on vendored Qt 4.8.5. The README's Qt instructions are
Windows-only (VS2015 x86 Native Tools prompt, `win32-msvc2015`,
`nmake`, and even there Qt only *partially* compiles — far enough to
produce the needed libraries). There is no Linux Qt build in this repo,
Qt 4.8.5 is long past end of life, and distro Qt packages will not match
it. Do not try to build Studio on Linux yet, and do not install a
system Qt expecting it to satisfy the Studio target. The Linux client
shell (Phase 50) is SDL2-based and does not depend on Qt; Studio on
Linux is a later, separate decision.

### `find_package(...)` failures (Boost / OpenSSL / SDL2 / CURL)

These four are `REQUIRED` on Linux. A failure means the system package
is missing — install the `-dev`/`-devel` package from the dependency
list for your distro and re-run configure in a clean build directory
(`rm -rf build-linux`) so CMake does not cache the failed lookup.

### oneTBB headers not found

`tbb.cmake` warns (`oneTBB headers not found; install libtbb-dev
(Phase 14)`) instead of failing. Install `libtbb-dev` (apt),
`onetbb` (pacman) or `tbb-devel` (dnf). The old UNIX path pointed at
`tbb_mac_30_056`; if that string appears in a Linux build, it is a
Phase 14 regression.

### Case-sensitive include errors

Code that only ever built on Windows/macOS can have `#include` paths
whose case does not match the file on disk. Linux filesystems are
case-sensitive, so these fail here first. Fixing them is Phase 7, with
a CI check that fails on case mismatch. Fix the include to match the
file (a portable fix), do not rename files casually — other platforms'
project files list them by name.

### Old C++ standard vs. modern GCC

The build pins `-std=gnu++11`. With GCC 13.3 that is still accepted,
but expect warnings (and possibly errors) from 2016-era code meeting a
2024 compiler: removed headers, stricter template rules, `-Wall`
findings. Phase 4 pins the standard per-target and inventories
warnings; none are suppressed globally without a comment. Record new
error classes per module instead of adding global `-Wno-...` flags.

## What each phase unlocks

From `PHASES.md` Blocks A and B (foundation and dependencies). "Gate"
is the exit condition that must be green in CI before the next phase
starts; gates are cumulative. Being listed here does not mean a phase
is done — check the branch history and CI for that.

### Block A — Foundation and build system (0–9)

| Phase | Unlocks | Gate |
|---|---|---|
| 0 — Plan and audit | `PHASES.md` itself plus the platform-assumption inventory in `docs/linux-audit.md` | Audit merged on `linux-main`, branch created from `main` |
| 1 — `RBX_LINUX` detection | Root CMake recognises Linux, defines `RBX_LINUX`, no more "Unsupported platform" warning | Configure succeeds on Ubuntu with no `CONTRIB_PATH` set |
| 2 — De-Android the root CMake | Android subdir/objects, `-lGLESv2` and `-lfmod` only where they belong; Linux links GL/X11/dl/pthread/rt | Generated build files contain no Android paths on Linux |
| 3 — CMake presets + toolchain | `CMakePresets.json` (`linux-debug`, `linux-release`, `linux-asan`) and `cmake/Toolchains/linux.cmake` | `cmake --preset linux-debug` configures |
| 4 — Compiler baseline | GCC and Clang both configure; C++ standard pinned per-target | Configure + compiler-id report in CI |
| 5 — Linux CI skeleton | `.github/workflows/linux.yml`: configure, build what exists, upload logs | Workflow runs green on configure |
| 6 — Source-list parity | Script comparing `.vcxproj`/`.xcodeproj` lists against CMake lists | Script in CI, drift list only shrinking |
| 7 — Case-sensitive sweep | Every `#include` case fixed for Linux filesystems | Zero case-mismatched includes in first-party code |
| 8 — Path/line-ending hygiene | Backslash paths, CRLF-only files, `MAX_PATH` and drive-letter logic fixed where portable | Grep gate in CI for `\` in include paths |
| 9 — Build graph split | Object libraries with explicit `target_link_libraries`, no global `DEPENDENCIES` string or global include dirs | `cmake --graphviz` output committed, no global include dirs left |

### Block B — Dependencies (10–19)

| Phase | Unlocks | Gate |
|---|---|---|
| 10 — Boost from the system | `find_package(Boost)` on Linux; vendored Boost stays for Windows | `Base` configures against system Boost |
| 11 — OpenSSL + curl from the system | `find_package(OpenSSL/CURL)` on Linux, TLS 1.2+ verification preserved | HTTPS smoke test |
| 12 — SDL2 from the system | Distro SDL2; `SDLGameController.cpp` compiles against it | SDL2 init/quit smoke binary runs headless (dummy driver) |
| 13 — zlib, libpng, freetype, fontconfig | System packages via pkg-config/CMake; vendored copies excluded on Linux | Configure report lists every dependency and its source |
| 14 — TBB/oneTBB | System oneTBB instead of `tbb_mac_30_056` | `Network` configures without `CONTRIB_PATH` |
| 15 — FMOD decision | Audio backend chosen and recorded in `docs/linux-audio.md`; no `-lfmod` on Linux until it exists | Decision merged |
| 16 — Audio backend | The Phase 15 choice behind the existing sound interface, incl. distortion DSP parity | Looping sound + distortion toggle test |
| 17 — Crash reporting | Linux minidump (Breakpad client or `libunwind`+`backtrace` fallback) | Deliberate crash produces a readable stack trace |
| 18 — Lua, RakNet, Bullet, CSG | Vendored components confirmed building with GCC/Clang on x86_64 | Four object libraries build |
| 19 — Dependency lockfile | Exact apt list for CI in this file, plus Arch/Fedora equivalents | Fresh container builds from the documented commands only |

### After Block B (summary)

Blocks C–H continue in `PHASES.md`: OS platform layer (20–29, incl.
the missing Linux `SystemUtil`), engine core (30–39, ending with
`libroblox.so` linking), rendering (40–49, Linux GL context first),
Linux client shell/input/audio (50–59, first runnable client),
Studio and RCCService, packaging (AppImage/Flatpak/distro packages),
and the Phase 100 release gate (native performance, complete Linux
rendering/OS support, packages shipped). Performance claims need
numbers — frame time, startup time, memory, on a named machine/distro,
before/after in the commit message.

## Updating this guide

When any of these become true, update the banner at the top in the same
commit: a local configure/build verified (record distro, GCC/Clang and
CMake versions, and the exact commands), `linux.yml` added and green,
presets landing (Phase 3), or the pacman/dnf lists being tested. A
guide that claims more than has been proven is worse than one that
admits the gap.
