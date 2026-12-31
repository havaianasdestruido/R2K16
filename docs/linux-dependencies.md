# R2K16 on Linux — dependency inventory (Phases 10–19)

Status: **inventory and decision record only.** Nothing in this document was
compiled, linked or run. It was audited on 2026-12-31 by reading the
`linux-main` branch of `havaianasdestruido/R2K16` through the GitHub API
(no clone, no checkout, no build). Every version below was read from a file
in the repo; where the repo disagrees with itself, both values are listed
and flagged instead of picking one silently.

Policy (from `PHASES.md`): prefer system libraries on Linux (distro
packages) over vendored copies; vendored trees are only kept when there is
no system equivalent, with the reason written down.

## What is already wired on `linux-main` (and what is not)

Reading the current modules shows partial Phase 10–14 work already landed,
but it is **not** complete and must not be read as "done":

- `cmake/Modules/Boost.cmake`, `SSL.cmake`, `Curl.cmake`, `SDL2.cmake` and
  `tbb.cmake` already branch on `CMAKE_SYSTEM_NAME STREQUAL "Linux"` and use
  `find_package(...)` / a header search for the system copy. The non-Linux
  branches still point at the Android contrib tree (`CONTRIB_PATH`).
- `cmake/Modules/FMOD.cmake` already refuses to leak the Android path on
  Linux: it only exposes `fmod/include` headers and adds the Android link
  directory under `ANDROID`. Root `CMakeLists.txt` likewise never asks the
  Linux linker for `-lfmod`/`-lfmodL`.
- Root `CMakeLists.txt` on Linux links only `-lGL -lX11 -ldl -lpthread -lrt`
  plus `-lz`. It does **not** yet link the system Boost/OpenSSL/curl/SDL2
  libraries that the modules now find, and `Curl.cmake`/`Breakpad.cmake` are
  only `include()`d inside the `ANDROID` block. Finding a package is not the
  same as linking it: Phases 10–13 still owe the `target_link_libraries`
  side (Phase 9's build-graph split is the natural place).
- `boostlibs/CMakeLists.txt` is broken on Linux as written: `Boost.cmake`
  sets `boost_ROOT` to the system include directory, and `boostlibs` then
  lists sources such as `${boost_ROOT}/libs/chrono/src/chrono.cpp`, which
  do not exist in a distro `-dev` package. Phase 10 must skip `boostlibs`
  on Linux (or reduce it to components with no system equivalent) instead
  of compiling vendored `.cpp` files against system headers.
- `tbb.cmake` on Linux only searches for `tbb/tbb.h` and warns if missing;
  it does not find or link the oneTBB library. Phase 14 still owes a real
  `find_package(TBB)` (or documented fallback scheduler) plus linking.

## Main table — Phases 10–19

Package names are the expected distro names and are **to be confirmed in
the Phase 19 container test**; they were not verified by installing
anything. "Vendored" means the copy in the repo stays and is built from
source on Linux.

| Dependency | Version / origin in repo today | Linux: system (apt / pacman / dnf) or vendored | Phase |
|---|---|---|---|
| Boost | Vendored `Library/boost` is **1.74.0** (`BOOST_VERSION 107400` in `Library/boost/boost/version.hpp`; README agrees). But `Boost.cmake` non-Linux branch expects contrib `boost_1_55_0`, and `Library/README.md` points at a 1.56.0 download — three different versions, see discrepancies. Components compiled by `boostlibs`: chrono, iostreams (gzip/zlib), signals, filesystem, thread, system | System: `libboost-all-dev` (or the per-component `libboost-*-dev`) / `boost` / `boost-devel`. Skip `boostlibs` on Linux | 10 |
| OpenSSL | No vendored copy in `Library/`; `SSL.cmake` non-Linux branch hardcodes Android contrib `openssl-1.0.2c`. README does not list a version | System: `libssl-dev` / `openssl` / `openssl-devel`. Never the 1.0.2c Android build | 11 |
| libcurl | Vendored `Library/curl` headers say **7.71.1-DEV** (`LIBCURL_VERSION`); README says v7.71.0; `Curl.cmake` non-Linux branch hardcodes Android contrib `curl-7.43.0` | System: `libcurl4-openssl-dev` / `curl` / `libcurl-devel` | 11 |
| SDL2 | Vendored `Library/SDL2` is **2.0.12** (`SDL_version.h`; README agrees). Used by `ClientShared/SDLGameController.cpp` | System: `libsdl2-dev` / `sdl2` / `SDL2-devel`. Vendored copy untouched for other platforms | 12 |
| zlib | Vendored `Library/zlib` (include/lib only). README says "v1.12.11", which does not match any zlib release numbering (presumably 1.2.11 — **unverified**, the header grep did not confirm it). Root CMake already links `-lz` on UNIX | System: `zlib1g-dev` / `zlib` / `zlib-devel` | 13 |
| libpng | **Not found in the repo** in this audit: no `Library/` entry, no CMake module. Phase 13 names it, so either it is pulled in transitively (Qt vendored tree has its own 3rdparty) or the phase is anticipating the texture path. Confirm actual usage before adding the package | System (if confirmed): `libpng-dev` / `libpng` / `libpng-devel` | 13 |
| FreeType | No first-party vendored copy found; only inside vendored Qt (`Library/Qt/src/3rdparty/freetype`). Needed for GUI text measurement (Phase 36) | System: `libfreetype-dev` / `freetype2` / `freetype-devel` | 13 |
| Fontconfig | Not present in the repo today; needed so Linux font lookup is not hardcoded paths | System: `libfontconfig1-dev` / `fontconfig` / `fontconfig-devel` | 13 |
| TBB / oneTBB | `tbb.cmake` points UNIX at contrib `tbb_mac_30_056` and WIN32 at `tbb_win_30_056` (TBB 3.0-era contrib trees, not in `Library/`). Included by `Network/CMakeLists.txt` | System oneTBB: `libtbb-dev` / `onetbb` / `tbb-devel` (the first and third are the names already written in `tbb.cmake`). API drift from TBB 3.0 to oneTBB must be audited in Phase 14; fallback scheduler is the documented alternative in `PHASES.md` | 14 |
| FMOD (audio) | Headers in `fmod/include`, `FMOD_VERSION 0x00010702` (FMOD Studio-era 1.07.02); `App/include/util/SoundService.h` hard-errors on any other version. Binaries only for Android (`fmod/Android/`, contains only `fmod.jar` in the listing) and Xbox (`fmod/xbox/{include,lib}`). **No Linux binary, no Windows binary in `fmod/` either** | **Decision required — see audio section below. Recommendation: OpenAL Soft (system) as the Linux backend; FMOD Linux SDK only as an optional, user-supplied proprietary alternative** | 15–16 |
| Breakpad | `Breakpad.cmake` points at contrib `google-breakpad/20MAY2014` (source) and Android ARM libs. Only included under `ANDROID` in root CMake | System if available (`libgoogle-breakpad-dev` on Debian-family — **name to confirm**, Arch/Fedora availability unclear), otherwise vendored client built from source, or `libunwind`+`backtrace` fallback per `PHASES.md`: `libunwind-dev` / `libunwind` / `libunwind-devel` | 17 |
| Lua | Vendored `App/Lua-5.1.4`, compiled as part of `App` (`App/CMakeLists.txt` lists the 5.1.4 sources). README checklist still has "Lua 5.3" unchecked | **Vendored, keep.** System Lua 5.1 (`liblua5.1-0-dev` / `lua51` / `lua-devel`) exists but the engine patches/bindings assume this exact tree; swapping is a separate decision, not a Phase 18 requirement. Phase 18 only proves it builds with GCC/Clang on x86_64 | 18 |
| RakNet | Vendored `Network/raknet/Source`, `RAKNET_VERSION "4.036"`, protocol version 5 (`RakNetVersion.h`). Compiled into `Network` via glob | **Vendored, keep.** No maintained system package; protocol compatibility with the Windows build is the whole point | 18 (network freeze is Phase 60–69) |
| Bullet Physics | Vendored `App.BulletPhysics/` (BulletCollision/Dynamics/SoftBody/MultiThreaded/MiniCL), own `CMakeLists.txt`, object library in root build. Version not read in this audit — do not quote one | **Vendored, keep** for Phase 18. A system Bullet (`libbullet-dev` / `bullet` / `bullet-devel`) exists but version/API drift vs this tree is unmeasured; evaluate later, not in Block B | 18 |
| CSG (`sgCore`) | Vendored `CSG/` + `CSG/sgCore`, first-party (`CSGKernel.cpp`) | **Vendored / first-party, keep.** No system equivalent | 18 |
| LZ4 | Vendored `App/lz4` (`lz4.c`, `lz4hc.c` compiled into `App`). Version not read in this audit | Vendored for now; system `liblz4-dev` / `lz4` / `lz4-devel` is a trivial later swap if wanted | 18 (adjacent) |
| rapidjson | Vendored `ClientShared/rapidjson` | Vendored (header-only); system package exists but no reason to churn in Block B | 18 (adjacent) |
| OpenGL + X11 (+ EGL later) | Root CMake Linux branch links `-lGL -lX11 -ldl -lpthread -lrt`; non-Android UNIX historically linked `-lGLESv2` | System: `libgl1-mesa-dev libx11-dev` (EGL: `libegl1-mesa-dev`) / `mesa libx11` / `mesa-libGL-devel libX11-devel`. Desktop GL, not GLES. Context work itself is Phase 40/96 | 13/19 (link line exists; rendering is Block E) |
| Toolchain | Root CMake requires CMake 3.5.0 minimum, C++ is `-std=gnu++11`, `-fvisibility=hidden` on UNIX | System: `build-essential cmake pkg-config` / `base-devel cmake pkgconf` / `gcc-c++ cmake pkgconf-pkg-config`. Exact minimums get pinned in Phase 3/19, not here | 19 |

## Vendored trees with no Linux system equivalent (keep, build from source)

| Tree | What it is (as read) | Linux disposition |
|---|---|---|
| `Library/glsl-optimizer` | `VERSION` file says `10.4.0-devel` (Mesa-derived). README marks it out of date (`*`) | Keep vendored; shader pipeline is Phase 42. No distro package of this fork |
| `Library/hlsl2glslfork` | HLSL→GLSL translator fork, own CMakeLists | Keep vendored; Phase 42 |
| `App/Lua-5.1.4`, `Network/raknet`, `App.BulletPhysics`, `CSG/sgCore` | See main table | Keep vendored; Phase 18 gate is "four object libraries build" |

## Windows/Android-only or dead weight — exclude from the Linux build

These must not leak into the Linux build graph or the Phase 19 package list.
Excluding them on Linux is not deleting them from the repo; Windows/Android
keep using them.

| Tree / module | Evidence | Linux disposition |
|---|---|---|
| VMProtect (`Library/VMProtect`, `cmake/Modules/VMProtect.cmake`) | Module points at `${CONTRIB_PATH}/VMProtectWin`; README lists VMProtect v2.1.3 `*`. `Network/CMakeLists.txt` includes the module unconditionally — that include must become platform-guarded | Exclude. Windows packer/protector; no Linux equivalent needed (Phase 38 covers security checks honestly) |
| VrApi (`Rendering/VrApi`, `cmake/Modules/VrApi.cmake`) | Module links `Rendering/VrApi/Libs/Android/${ANDROID_ABI}`; `Libs/` contains only `Android/` | Exclude on Linux desktop; VR is Phase 46 (LibOVR/OpenVR optional) |
| `Library/Qt` 4.8.5 | README: Qt 4.8.5 `*`, Windows build instructions configure `win32-msvc2015`. `Library/README.md` says the in-repo copy is broken and points at a replacement download (not fetched in this audit) | Do **not** build vendored Qt on Linux. Studio Qt decision is Phase 70 (system Qt 5/6); nothing in Block B depends on Qt |
| `Library/Mesa` 7.8.1 `*` (README) | Ancient vendored Mesa under `Library/Mesa/lib` | Exclude; system Mesa provides GL (Phase 40–48) |
| `Library/xulrunner` (xulrunner-sdk 1.9.0.11 win32, README) | Windows SDK tree (`bin/idl/include/lib/sdk`) | Exclude |
| `Library/SDK`, `Library/DSBaseClasses`, `Library/cabsdk` | Windows/DirectX SDK, DirectShow base classes, cabinet SDK (README lists Windows/DirectX SDK and cabsdk `*`) | Exclude |
| `Library/cpp-netlib` v0.13.0-final (README) | Present in `Library/`, but no CMake module references it and root CMake does not include it | Presumed dead on every CMake platform; confirm no first-party include before Phase 19, then exclude. Do not add a system package for it |
| `Library/w3c-libwww` + `cmake/Modules/libwww.cmake` | README says w3c-libwww v5.4.2; module points at contrib `w3c-libwww-5.4.0`. Root CMake never includes `libwww.cmake` | Same as cpp-netlib: confirm usage, exclude from Linux unless proven needed. libcurl is the HTTP stack (Phase 11/63) |
| `fmod/xbox`, `fmod/Android` binaries | Only FMOD binaries in the repo | Exclude; see audio decision |

## Version discrepancies found (fix the docs, not just the build)

1. **Boost: 1.74.0 vs 1.56.0 vs 1.55.0.** Vendored tree and README say
   1.74.0; `Library/README.md` points at a 1.56.0 replacement download and
   says the in-repo copy is broken; `Boost.cmake`'s contrib path is
   `boost_1_55_0`. On Linux this is moot once system Boost is used, but
   Windows/contrib builds are reading three different truths. Phase 10
   should record which one Windows actually builds against.
2. **libcurl: 7.71.1-DEV vs 7.71.0 vs 7.43.0.** Vendored headers, README,
   and the Android contrib path respectively. Linux uses system libcurl;
   the Android number is the one that must never reach a Linux build.
3. **OpenSSL 1.0.2c** exists only as an Android contrib path in
   `SSL.cmake`. It is long past end-of-life; the Linux branch already
   avoids it, and Phase 11's gate (TLS 1.2+ verification preserved) is
   about the system OpenSSL behaviour, not this tree.
4. **zlib "v1.12.11"** in the README matches no zlib release; treat as a
   typo until someone reads `ZLIB_VERSION` from the vendored header.
5. **w3c-libwww 5.4.2 (README) vs 5.4.0 (module path).**
6. **FMOD is pinned exactly**: `SoundService.h` contains
   `#error Wrong version of fmod` unless `FMOD_VERSION == 0x00010702`.
   Any backend change — including a newer FMOD — has to touch that check
   deliberately; it will not compile by accident.

## Audio / FMOD decision (Phase 15, implementation Phase 16)

### The problem, precisely

- The repo ships FMOD headers (`fmod/include`, version `0x00010702`) and
  binaries only for Android and Xbox. There is nothing to link on Linux,
  and root CMake already (correctly) refuses `-lfmod` there.
- FMOD types leak into first-party headers, so this is not a link-line
  swap: `App/include/util/SoundService.h` includes `fmod.h`/`fmod.hpp`
  directly and hard-errors on version mismatch;
  `App/include/util/SoundEffect.h` stores an `FMOD::DSP*` and its
  `attach`/`detach`/`createDSP` signatures take `FMOD::System*` and
  `FMOD::Channel*`. `App/util/SoundEffect.cpp` uses
  `createDSPByType(FMOD_DSP_TYPE_DISTORTION)`, `addDSP`/`removeDSP`,
  `setBypass` and `FMOD_DSP_DISTORTION_LEVEL`. The only concrete effect
  today is `DistortionSoundEffect` (level, default 0.75), plus the
  `ReverbType` enum (GenericReverb … UnderWater) in `SoundService.h`.
  Phase 16's gate is looping sound + distortion toggle parity.
- Therefore every option below includes the same prerequisite work:
  put the sound interface behind a backend abstraction (or a thin
  FMOD-shaped shim) so `SoundService`/`SoundChannel`/`SoundEffect` stop
  naming `FMOD::` types in headers. That work is Phase 16, not done, and
  not claimed here.

### Option A — Official FMOD Linux SDK

- **Pros:** Closest to current behaviour. FMOD Core API still exists in
  current FMOD Engine (2.x) and the concepts used here (System, Channel,
  DSP distortion, reverb presets, 3D positioning, built-in MP3/Ogg/WAV
  decoding) all have direct equivalents. Least DSP re-implementation;
  distortion/reverb would sound like the Windows build.
- **Cons:**
  - **Not drop-in.** The code pins FMOD `0x00010702` (1.07-era); the
    current SDK is 2.x. Headers, the version check, and any changed
    Core API signatures must be ported and re-tested. Nobody has done
    that port; do not estimate it as zero.
  - **Proprietary, account-gated download.** The SDK is not in
    apt/pacman/dnf and cannot be fetched by CI without an FMOD account.
    That directly fights Phase 19 (fresh container builds from documented
    commands) and Phase 83 (distro packages with declared dependencies):
    a `.deb`/AUR package cannot depend on a library the user must
    register to download.
  - **Licence:** FMOD is proprietary (Firelight Technologies). Per
    fmod.com/licensing and the EULA as read 2026-12-31: free Indie
    licence only while development budget is under US$600k **and** gross
    revenue/funding under US$200k/year, project registered in an FMOD
    profile, in-game FMOD credit line required; otherwise per-game fees
    (Indie US$2,000 / Basic US$6,000 / Premium US$18,000). The EULA also
    restricts redistribution of SDK files (runtime `.so` excepted), so
    committing the Linux SDK into this repo the way Android/Xbox
    binaries were committed is not clearly permitted. Non-commercial use
    is free, but "free for this hobby fork" is a licence position someone
    has to consciously take and register, not a default.
  - Vendoring a prebuilt `.so` also breaks arm64 (Phase 98) unless
    Firelight ships that build, and makes reproducible builds (Phase 79)
    depend on a binary blob.
- **Verdict:** viable only as an **optional, user-supplied** backend
  (`-DRBX_AUDIO_BACKEND=fmod` with a user-provided SDK path), never the
  default and never a CI/package dependency.

### Option B — OpenAL Soft (recommended default)

- **Pros:**
  - System package everywhere: `libopenal-dev` / `openal` /
    `openal-soft-devel`. Fits the Phase 19 lockfile and Phase 83
    packaging with a declared dependency. Works on x86_64 and arm64,
    PipeWire/PulseAudio/ALSA backends handled by the library (Phase 54
    gate).
  - Real 3D positional audio (distance attenuation, doppler, listener/
    source model) — the thing `SoundWorld`/`SoundChannel` actually need,
    unlike a plain mixer.
  - EFX extension provides the effects this codebase uses: environmental
    reverb (maps to the `ReverbType` presets), distortion, chorus,
    flanger, echo, equalizer, compressor, pitch shifter. Distortion
    parity for Phase 16 is achievable, though parameter curves will not
    be sample-identical to FMOD's DSP and must be tuned by ear/test.
  - **Licence:** LGPL-2.0-or-later (openal-soft.org / upstream COPYING;
    default HRTF dataset Apache-2.0). Dynamic linking against the system
    library keeps obligations minimal and is distro-package friendly.
- **Cons:**
  - **No built-in file decoding.** OpenAL plays PCM buffers; MP3/Ogg/WAV
    decoding must come from somewhere else — add a decoder dependency
    (e.g. system `libsndfile1-dev` / `libsndfile` / `libsndfile-devel`,
    which covers WAV/FLAC/Ogg Vorbis/Opus and MP3 in recent versions) or
    vendor single-file decoders. This is a real extra dependency FMOD
    and SDL_mixer would not need, and the exact asset formats in
    `content/` must be inventoried in Phase 15 before choosing.
  - EFX effect slots are a finite resource and the routing model
    (auxiliary sends) differs from FMOD's per-channel DSP chain;
    `SoundEffect::attach/detach` semantics (priority, bypass, head-of-
    chain) need mapping, not transliteration.
  - Reverb presets will approximate, not match, FMOD's. If exact parity
    is ever required, only Option A provides it.
- **Verdict:** **recommended default Linux backend.** It is the only
  option that satisfies system-package policy, CI reproducibility,
  distro packaging, arm64, and the Phase 16 distortion gate at the same
  time.

### Option C — SDL_mixer (SDL2_mixer)

- **Pros:** System package (`libsdl2-mixer-dev` / `sdl2_mixer` /
  `SDL2_mixer-devel`), zlib licence, decodes WAV/MP3/Ogg/FLAC/Opus out of
  the box, and SDL2 is already a Phase 12 dependency, so device handling
  is consistent with the client shell (Phase 50).
- **Cons:**
  - Positional audio is explicitly basic: SDL_mixer's own docs describe
    its distance/panning effect as a simple 2D approximation and point
    users who need precise positional audio at OpenAL. A 3D engine with
    `SoundWorld` listener semantics would outgrow it immediately.
  - No built-in distortion or reverb DSP comparable to
    `FMOD_DSP_TYPE_DISTORTION` / the `ReverbType` presets; Phase 16 parity
    would mean writing and maintaining custom DSP via
    `Mix_RegisterEffect`, i.e. building the effects layer ourselves.
  - Channel model (fixed mixing channels + one music channel in the 2.x
    API) fits a 2D game, not per-`SoundChannel` 3D sources with effects.
- **Verdict:** rejected as the primary backend. Reasonable only as a
  throwaway bring-up path to hear *something* before Phase 16, and even
  then it creates code that gets deleted. Do not build the abstraction
  around it.

### Recommendation

1. **Phase 15 decision: OpenAL Soft is the default (and only required)
   Linux audio backend**, plus one decoder dependency chosen after
   inventorying the actual sound asset formats (libsndfile preferred,
   system-packaged). Record the decision in `docs/linux-audio.md` as
   `PHASES.md` requires; this section is the input to that file, not a
   substitute for the merged decision.
2. Keep the door open for an **optional FMOD backend** behind a CMake
   option with a user-supplied SDK path, for anyone who registers for the
   Indie licence and wants exact DSP parity. It must never be required
   to build, test in CI, or package.
3. **SDL_mixer: no**, for the positional-audio and DSP reasons above.
4. Until Phase 16 lands, the honest state stays what the code already
   does: headers visible, **no `-lfmod` on Linux, no audio backend, no
   stub pretending to play sound** (per the no-fake-stubs rule). Any
   interim stub returns an error and is tracked by Phase 16.

## Phase 19 draft package list (untested — the phase gate is the test)

Debian/Ubuntu (apt), build dependencies only:

```sh
sudo apt install build-essential cmake pkg-config \
  libboost-all-dev libssl-dev libcurl4-openssl-dev libsdl2-dev \
  zlib1g-dev libpng-dev libfreetype-dev libfontconfig1-dev \
  libtbb-dev libopenal-dev libsndfile1-dev \
  libgl1-mesa-dev libegl1-mesa-dev libx11-dev libunwind-dev
```

Arch (pacman):

```sh
sudo pacman -S --needed base-devel cmake pkgconf \
  boost openssl curl sdl2 zlib libpng freetype2 fontconfig \
  onetbb openal libsndfile mesa libx11 libunwind
```

Fedora (dnf):

```sh
sudo dnf install gcc-c++ cmake pkgconf-pkg-config \
  boost-devel openssl-devel libcurl-devel SDL2-devel \
  zlib-devel libpng-devel freetype-devel fontconfig-devel \
  tbb-devel openal-soft-devel libsndfile-devel \
  mesa-libGL-devel mesa-libEGL-devel libX11-devel libunwind-devel
```

Caveats that Phase 19 must resolve by actually running these in a fresh
container: exact package names per release, whether `libpng` is really
needed (see table), whether Breakpad comes from the system or the
`libunwind` fallback, the decoder choice from the audio decision, and
minimum versions (especially Boost and oneTBB, where the code predates
current releases by a decade). No version floor is asserted here because
none has been tested.

## Exit gates recap (from PHASES.md, Block B)

- Phase 10: Base configures against system Boost (and `boostlibs` no
  longer compiles vendored sources against system headers).
- Phase 11: HTTPS smoke test against system OpenSSL/libcurl.
- Phase 12: SDL2 init/quit smoke binary, headless dummy driver.
- Phase 13: configure report lists every dependency and its source
  (system vs vendored) — this document is the expected content of that
  report, generated by CMake instead of by hand.
- Phase 14: Network configures without `CONTRIB_PATH`.
- Phase 15: audio decision merged in `docs/linux-audio.md`; no `-lfmod`
  on Linux until the backend exists.
- Phase 16: looping sound + distortion toggle test.
- Phase 17: deliberate crash produces a readable stack trace.
- Phase 18: Lua, RakNet, Bullet, CSG object libraries build.
- Phase 19: fresh container builds from the documented commands only.

## Sources read for this inventory

`PHASES.md` (Block B, Phases 10–19), `README.md` (Build + Libraries
sections), root `CMakeLists.txt`, `cmake/Modules/{Boost,SSL,Curl,SDL2,
FMOD,tbb,Breakpad,VMProtect,VrApi,libwww}.cmake`, `Library/` and `fmod/`
listings, `Library/README.md`, `boostlibs/CMakeLists.txt`,
`Network/CMakeLists.txt`, `App/CMakeLists.txt` (Lua/LZ4/Sound entries),
`App/include/util/SoundService.h`, `App/include/util/SoundEffect.h`,
`App/util/SoundEffect.cpp` (DSP usage), version headers for Boost, SDL2,
libcurl, FMOD and RakNet. Licence facts: fmod.com/licensing and
fmod.com/legal, openal-soft.org and the OpenAL Soft upstream licence
statement, SDL_mixer upstream (zlib licence; positional-audio limitation
from its own effect documentation) — all read 2026-12-31.
