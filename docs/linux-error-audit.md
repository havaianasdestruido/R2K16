# Linux `#error` audit — wave 17 F4

Base: `linux-main` `69a0031b`. Question: after `rbx/atomic.h`
(Phase 21) and `Base/rbx/Unix/Crypt.cpp` (Phase 24, wave 16 F4)
turned out to `#error` on desktop Linux, which remaining `#error`s
in the core/Studio build graph still fall on Linux, and which are
already guarded?

## How this was searched, and its limits

- `search_code` does not index this fork: `repo:havaianasdestruido/R2K16`
  and `user:havaianasdestruido` return 0 even for symbols known to
  exist (`machODynamicBaseAddress`, `RBX_BUILD_CRYPT`). GitHub code
  search indexes the upstream `SANS3R66/roblox-2016-source-code`
  instead, so discovery ran there (`"#error" path:<dir>` for
  `App`, `Base`, `Rendering`, `Network`, `ClientShared`,
  `RobloxStudio`, `App.BulletPhysics`, plus phrase searches for
  `error Unsupported platform` / `error Unknown platform` /
  `error Unsupported` / `error Unknown`), and **every hit was then
  re-read in R2K16 at the base SHA** via `get_file_contents`
  before being classified. Upstream-only or already-fixed hits do
  not count.
- That means files that exist only in this fork (everything under
  `LinuxClient/`, `*/Linux/`, `docs/linux-*.md`, the Studio native
  toolbar) are invisible to the discovery step. They were covered
  by reading the CMake source lists instead: every file named in
  `Base/CMakeLists.txt` (87 entries) was fetched and grepped, as
  were the platform-named and platform-adjacent files in the
  `App` (1,185 entries), `Network`, `Rendering/*`, `ClientShared`
  and `RobloxStudio` lists. The full App/Studio lists were not
  fetched file by file; a `#error` in a fork-only edit to an
  otherwise upstream App file, with wording none of the phrase
  searches match, would be missed. That is the declared limit.
- "Falls on Linux" means: the file is in a target the root CMake
  builds on desktop Linux (`Base`, `App`, `Network`, `Rendering/*`,
  `App.BulletPhysics`, `ClientShared` OBJECT, `RobloxStudio` when
  `RBX_BUILD_STUDIO` is on), and the preprocessor chain containing
  the `#error` selects it with `__linux__`/`RBX_LINUX` defined and
  `_WIN32`/`__APPLE__`/`__ANDROID__`/`RBX_PLATFORM_*` undefined.

## Fell on Linux — fixed in this wave

| File | Guard before | Fix |
|---|---|---|
| `Base/include/rbx/Boost.hpp` | `#error` unless `ROBLOX_BOOST_CONFIGS`, a marker only the vendored contrib `boost/config/user.hpp` defines; desktop Linux uses the system Boost (Phase 10), so every TU including this header failed | Marker check kept everywhere except desktop Linux (Android, which also defines `__linux__`, keeps it) |
| `App/include/util/RbxStringTable.h` | `getStringById` declared for `_WIN32` / `__APPLE__ \|\| __ANDROID__`, `#else #error` | `__linux__` joins the `__attribute__((noinline))` branch |
| `App/v8datamodel/DebugSettings.cpp` | `processCores()`: Durango/Win/Apple/Android, `#else #error` | Linux joins Android: `SystemUtil::getCPULogicalCount()` (already implemented in `Base/rbx/Linux/SystemUtil.cpp`) |
| `App/util/ContentProvider.cpp` | `setAssetFolder`: Durango/iOS/Apple+Win/Android, `#else #error` | Desktop Linux (not Android) joins Apple/Win: `../PlatformContent/pc/` — `PlatformContent/` has `pc/`, `ios/`, `android/`, `durango/` only |
| `App/v8datamodel/Game.cpp` | `globalInit` cookie policy: iOS/Android, Durango, Win/Apple, `#else #error` | Desktop Linux joins Win/Apple (file-backed Phase 55 cookie store, `docs/linux-cookies.md`); `Http::init` already took the curl branch off Windows |
| `Network/API.cpp` | `initVersion1` security key: internal/Win/Apple-i386, `#else #error` | Desktop Linux leaves `securityKey` empty — no issued Linux key exists and reusing another platform's would impersonate it; the server rejects an empty key (`ID_SECURITYKEY_MISMATCH`), so this fails closed until a real key is issued. Studio never calls this path (`initWithoutSecurity`) |

## Already guarded / does not fall on Linux

- `Base/include/rbx/atomic.h` — Linux branch since Phase 21; the
  `#error "not supported"` is the unknown-platform tail.
- `Base/rbx/Unix/Crypt.cpp` — still `#error`s at this base; owned
  by wave 16 F4 (Phase 24), not touched here.
- `Rendering/g3d/include/g3d/platform.h` — `__linux__` defines
  `G3D_LINUX` before the `#error Unknown platform` tail; the
  Linux compiler check accepts GCC (and Clang, which also defines
  `__GNUC__`).
- `Base/include/RbxBase.h` — `_SECURE_SCL` is undefined on Linux,
  so `#if _SECURE_SCL != 0` is false; no error.
- `Base/include/rbx/signal.h` — bare `#error` is inside
  `#ifdef _WIN32` + `#ifdef max`.
- `Base/rbx/Android/SystemUtil.cpp`,
  `Base/rbx/Darwin/SystemUtil.cpp` — only compiled on their
  platforms (`Base/CMakeLists.txt` platform block).
- `App/Lua-5.1.4/src/luaconf.h` — `LUAI_BITSINT` auto-detects 32
  on Linux x86_64; the `#error` is the undetectable-int tail.
- `Network/API.cpp` `RAKNET_PROTOCOL_VERSION` check — version
  guard, not platform; passes with the vendored RakNet.
- Vendored trees (`Rendering/GfxRender/freetype`,
  `Rendering/ShaderCompiler`, `Rendering/OpenVR`,
  `Rendering/LibOVR`, `App.BulletPhysics` arch tails,
  `Network/raknet/Source/cat`, `Base/include/microprofile`) —
  their `#error`s are config/architecture guards (PIC modules,
  unknown vector arch, include-order) or in code the Linux CMake
  graph does not compile (OpenVR/LibOVR, microprofile is in no
  CMake list). None selects on desktop Linux x86_64 as configured.
- `RobloxStudio/` and `ClientShared/` — no `#error` hits upstream
  and none in the files read here; the one Studio `#error`
  mentioned in `RobloxStudio/CMakeLists.txt` (NativeToolBar is
  Qt 6 only) is already turned into a configure-time
  `FATAL_ERROR` with the way out.

## Registered, not fixed here

- `Network/API.cpp` on 64-bit macOS (`__APPLE__` without
  `__i386`/`__arm__`/`__aarch64__`) still hits the same `#error`.
  Pre-existing, not Linux; fixing it needs the same issued-key
  decision as Linux.
- `App/util/Unix/ProgramMemoryChecker.cpp` compiles on every
  UNIX (`App/CMakeLists.txt`) but calls the Mach-O
  `machODynamicBaseAddress()`/`machOTextSize()` on desktop Linux
  (guard is only `!RBX_STUDIO_BUILD && !__ANDROID__ &&
  !RBX_PLATFORM_IOS`). No `#error`, so outside this audit's fix
  scope, but it is the same shape of trap: a Linux player build
  would fail to link (or worse, hash the wrong region). Needs an
  ELF base-address implementation or an honest declared absence,
  as its own front.
- `ClientShared/StringConv.cpp` includes `<windows.h>`
  unguarded, but no CMake target compiles it (ClientShared is an
  unbuilt IDE list plus the narrow Linux OBJECT library), and
  Linux has no `StringConv` implementation in the App platform
  block (Android/Darwin only) while `App/util/MD5Hasher.cpp`
  includes `StringConv.h`. Link-time gap, not a `#error`;
  registered for the phase that wires MD5Hasher consumers.

## Verification

Sandbox only; full build pending (no `linux.yml` CI yet), as in
every wave so far.

- Real compile: `App/util/RbxStringTable.cpp` + a `main` calling
  `getStringById(LuaStringStringId)` — original header fails with
  `#error Unsupported Platform.` on this Linux machine, fixed
  header compiles `-Wall -Wextra -Werror` and prints `Lua`.
- Real compile: `Base/include/rbx/Boost.hpp` against stub
  system-Boost headers (no marker) — original `#error`s, fixed
  header compiles; with `-D__ANDROID__` and no marker the fixed
  header still `#error`s (contrib check preserved); original with
  `-DROBLOX_BOOST_CONFIGS` compiles (marker path unchanged).
- Preprocessor simulation over the six edited files: for macro
  sets linux/win/apple/apple-i386/ios/android/durango, the
  original selects the `#error` branch exactly on Linux, the
  fixed file never does, and every non-Linux platform selects the
  same branch as the original (this caught Android initially
  selecting the new `PlatformContent/pc/` branch in
  ContentProvider, since Android also defines `__linux__`; the
  branch is now desktop-Linux-only).
- `DebugSettings.cpp`, `ContentProvider.cpp`, `Game.cpp` and
  `Network/API.cpp` as whole TUs did not compile here (core
  include graph, no system Boost on the sandbox machine);
  classification is by reading plus the simulation above.
