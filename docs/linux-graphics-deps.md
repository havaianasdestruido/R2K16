# Linux graphics dependencies — Phase 13 (zlib, libpng, FreeType, Fontconfig)

Phase 13 of `PHASES.md`: *"zlib, libpng, freetype, fontconfig. System
packages wired via pkg-config/CMake; vendored copies excluded on
Linux. Gate: configure report lists every dependency and its source
(system vs vendored)."*

## What was already true, and the gap

- **zlib** was already wired in the root `CMakeLists.txt`:
  `find_package(ZLIB REQUIRED)`, `ZLIB::ZLIB` (legacy variable
  fallback on old CMake), aggregated into `RBX_LINUX_LINK_LIBRARIES`.
  The vendored `Library/zlib` is not consulted on Linux.
- **libpng, FreeType and Fontconfig** were installed by
  `scripts/bootstrap-linux.sh` on every supported distro (apt
  `libpng-dev libfreetype-dev libfontconfig1-dev`, and the
  dnf/pacman/zypper equivalents) but **nothing in CMake searched for
  them**, and `bootstrap-linux.sh --check` did not probe them either.
  A configure could therefore pass with them missing or mismatched,
  `--check` could report "all present" on a machine configure should
  reject, and the failure would surface later and obscurely in the
  first consumer: GUI text measurement (Phase 36 — FreeType metrics
  plus Fontconfig font lookup instead of hardcoded font paths) and
  the texture path (Phase 45 — libpng).
- There is no first-party vendored copy to fall back to, and none is
  used: the only FreeType in the tree lives inside the vendored Qt
  (`Library/Qt/src/3rdparty/freetype`), and the Phase 0 audit found
  no first-party libpng or Fontconfig at all
  (`docs/linux-dependencies.md`). On Linux the system packages are
  the only source, not a preference. Windows/macOS/Android keep
  their vendored/contrib paths byte-identical; nothing here runs
  off Linux.

## What this phase adds

- `cmake/Modules/GraphicsDeps.cmake` — system discovery for the
  three, following the `SDL2.cmake` / `OpenAL.cmake` /
  `SndFile.cmake` convention:
  - CMake find module first (`PNG::PNG`, `Freetype::Freetype`,
    `Fontconfig::Fontconfig` when the running CMake provides them),
    pkg-config fallback (`libpng.pc`, `freetype2.pc`,
    `fontconfig.pc`). The Fontconfig fallback is first-class, not a
    rescue path: `FindFontconfig` only exists since CMake 3.14 and
    the Linux floor is 3.12, so on 3.12/3.13 pkg-config is the only
    discovery that can succeed.
  - **Required, not optional.** Bootstrap already installs all
    three, and every other Phase 10–16 system dependency fails
    configure when missing. A missing package is a configure error
    naming the distro packages, not a silent continue.
  - Outputs `RBX_PNG_LINK_LIBRARIES`, `RBX_FREETYPE_LINK_LIBRARIES`,
    `RBX_FONTCONFIG_LINK_LIBRARIES` (plus `*_INCLUDE_DIRS` /
    `*_VERSION`), include dirs added globally like the other system
    dependencies (Phase 9 removes the global mechanism), and one
    configure-report line naming all three with source and version.
  - Non-Linux: no-op, nothing searched, outputs empty.
- Root `CMakeLists.txt` includes it in the `RBX_LINUX` root-scope
  block (imported targets are directory-scoped, same reason as
  Curl/tbb/OpenAL/SndFile) and aggregates the three link lists into
  `RBX_LINUX_LINK_LIBRARIES` for the `roblox` target. Until a
  consumer references their symbols the linker may drop them again
  (`--as-needed`); that is expected — the configure-time guarantee
  and the link line are what Phase 13 owes, Phase 36/45 add the
  callers.
- `scripts/bootstrap-linux.sh --check` now probes
  `libpng`, `freetype2` and `fontconfig` via pkg-config alongside
  the modules it already checked, so `--check` and configure agree.
  The package lists did not change: they already contained the
  three on apt/dnf/pacman/zypper.
- `scripts/test_bootstrap_studio.py` asserts the lockfile keeps the
  three packages per manager and that `--check` always probes them
  (present or missing), by running the script — observable
  behaviour, not source grepping.

## Configure report: every dependency and its source (gate)

On Linux, after this phase, configure names each of these with its
source. "System" means a distro package found by CMake/pkg-config;
"vendored" means the in-tree copy still builds on Linux because no
phase has replaced it yet.

| Dependency | Source on Linux | Found by | Phase |
| --- | --- | --- | --- |
| Boost | system | `cmake/Modules/Boost.cmake` (`find_package(Boost)`, no `signals`/`system` component) | 10 |
| OpenSSL | system | `cmake/Modules/SSL.cmake` (`OpenSSL::SSL`/`Crypto`) | 11 |
| libcurl | system | `cmake/Modules/Curl.cmake` (`CURL::libcurl`) | 11 |
| SDL2 | system | `cmake/Modules/SDL2.cmake` (config package or `sdl2.pc`) | 12 |
| zlib | system | root `CMakeLists.txt` (`ZLIB::ZLIB`) | 13 |
| libpng | system | `cmake/Modules/GraphicsDeps.cmake` (`PNG::PNG` or `libpng.pc`) | 13 |
| FreeType | system | `cmake/Modules/GraphicsDeps.cmake` (`Freetype::Freetype` or `freetype2.pc`) | 13 |
| Fontconfig | system | `cmake/Modules/GraphicsDeps.cmake` (`Fontconfig::Fontconfig` or `fontconfig.pc`) | 13 |
| oneTBB | system | `cmake/Modules/tbb.cmake` (`TBB::tbb`) | 14 |
| OpenAL Soft | system | `cmake/Modules/OpenAL.cmake` (default backend; FMOD only as user-supplied SDK, `none` for silent) | 15/16 |
| libsndfile ≥ 1.1.0 | system | `cmake/Modules/SndFile.cmake` (decoder for the OpenAL backend) | 15/16 |
| OpenGL/EGL, X11, Threads, dl, rt | system | root `CMakeLists.txt` (`OpenGL::GL`, `X11::X11`, `Threads::Threads`, …) | 2/40 |
| Qt 6 (Studio, opt-in) | system | `RobloxStudio/CMakeLists.txt` (`RBX_STUDIO_QT_MAJOR=6`; no QtWebEngine — system browser) | 70/71 |
| Lua 5.1.4, RakNet, Bullet, CSG/sgCore | vendored | in-tree sources, GCC build to be confirmed | 18 |
| FMOD | not linked on Linux | no Linux binary in repo; optional user SDK only | 15 |
| Breakpad | not wired on Linux | `cmake/Modules/Breakpad.cmake` still points at contrib/Android paths; native crash reporting is Phase 17 | 17 |

The exact apt package list is the Phase 19 lockfile:
`scripts/bootstrap-linux.sh --print-packages apt` (dnf/pacman/zypper
equivalents are the usual names, not yet proven on those distros).

## Validation

- Mini-CMake project including only `GraphicsDeps.cmake` configured
  and built a smoke binary that calls libpng, FreeType and
  Fontconfig APIs through the exposed link lists, and ran it
  (versions printed from the libraries themselves). A second
  configure with `CMAKE_SYSTEM_NAME` forced to a non-Linux value
  proved the no-op branch: nothing searched, outputs empty.
- `bootstrap-linux.sh --check` and
  `python3 scripts/test_bootstrap_studio.py` run green on the
  validation machine.
- **Build pending:** the full repo build/configure has still never
  run (no `linux.yml` CI yet, local clone/build blocked in earlier
  waves), so the root `CMakeLists.txt` wiring is proven by the
  mini-project plus diff inspection, not by a real `roblox`
  configure. The Phase 13 gate closes when CI configure prints the
  report line above on a clean machine.

## Next consumers (not this phase)

- Phase 36: `GuiText` measurement via FreeType, font resolution via
  Fontconfig (no hardcoded `/usr/share/fonts` paths).
- Phase 45: texture upload path via libpng where the mesh/texture
  formats need it.
- Phase 9: replace the global `include_directories()` these modules
  still use with per-target usage requirements.
