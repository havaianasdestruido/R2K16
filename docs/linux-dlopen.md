# Linux dynamic loading — Phases 25/32 (wave 18 F4)

Base: `linux-main` `77f8ab80`. Phase 25 asks for `dlopen` paths for
Studio/built-in plugins, `.so` naming and an RPATH policy
(`$ORIGIN`, no absolute build-tree paths in binaries); Phase 32 asks
for Lua 5.1.4 + the RBX bindings building and running on Linux with
the same sandbox semantics as Windows. This wave closes the part of
both that was silently stubbed, without touching the sandbox.

## What was stubbed

`App/Lua-5.1.4/src/luaconf.h` selects its POSIX/dlopen configuration
only when the build defines `LUA_USE_LINUX` (or `LUA_USE_MACOSX`).
Nothing in the CMake graph defines either — verified by reading the
root and App `CMakeLists.txt` at the base SHA — so on desktop Linux:

- `loadlib.c` compiled its final `#else` branch: every
  `package.loadlib` / C-module load returned
  `dynamic libraries not enabled; check your Lua installation`,
  even though the root CMake already links `${CMAKE_DL_LIBS}` into
  the `roblox` library and the default `package.cpath` in the same
  header already searches `./?.so` and `loadall.so`.
- `os.tmpname` used `tmpnam()` (the linker warns about it) instead
  of the POSIX `mkstemp` form.
- `LUA_API` was a plain `extern`, and the root CMake compiles UNIX
  targets with `-fvisibility=hidden`, so every `lua_`/`luaopen_`
  symbol was hidden inside `libroblox.so`: a dlopened `.so` plugin
  could not resolve the Lua API from its host at all. The Linux
  crash reporter and signal policy entry points already carry
  default visibility for exactly this reason; the Lua API did not.
- No target set any RPATH policy: an installed Studio/`libroblox.so`
  pair had no `$ORIGIN` rule, so the Phase 80 install layout would
  have inherited whatever absolute build-tree paths CMake baked in.

## What changed

1. `luaconf.h` (desktop Linux only:
   `(RBX_LINUX || __linux__) && !__ANDROID__`) now defines
   `LUA_USE_POSIX` and `LUA_USE_DLOPEN` directly. `LUA_USE_LINUX`
   itself is deliberately not defined: it also pulls
   `LUA_USE_READLINE`, which only the stand-alone interpreter
   (`lua.c`, not in the App source list) uses, and would add a
   readline dependency the engine does not need. In the compiled
   source list the POSIX selection changes `os.tmpname` to the
   `mkstemp` form; `lua_popen` stays the Roblox no-op macro, and
   the `_longjmp` branch stays inactive because Lua is compiled as
   C++ on UNIX (`-xc++` in `App/CMakeLists.txt`), so error handling
   keeps using C++ exceptions exactly as before. `LUA_API` becomes
   `__attribute__((visibility("default"))) extern` on ELF/GCC
   desktop Linux; `LUAI_FUNC` internals stay hidden. Android keeps
   its previous configuration (it also defines `__linux__`, hence
   the fence); Windows/macOS/iOS/Durango never see either block.
2. RPATH policy: the `roblox` shared library (root
   `CMakeLists.txt`, `RBX_LINUX` only) and the `RobloxStudio`
   executable (`RobloxStudio/CMakeLists.txt`, a Linux-only file)
   get `INSTALL_RPATH "$ORIGIN"` with
   `INSTALL_RPATH_USE_LINK_PATH FALSE`. Install RPATH only — the
   build-tree RPATH is untouched, so running from the build
   directory is unchanged. The install layout itself is Phase 80.

## Sandbox semantics unchanged

This does not expose `package.loadlib` to scripts. `ScriptContext`
does not open the package library (the `luaopen_package` load is
commented out there), and nothing here changes that. The dlopen
loader becomes real for the host — built-in/native plugin loading
(Phase 25) and any host-side `luaL_openlibs` consumer — instead of
a stub pretending the platform cannot load `.so` files. Plugin
discovery paths under XDG dirs remain Phase 74 work; `.so` naming
was already the default C path.

## Verification

Sandbox only; full build pending (no `linux.yml` CI yet), as in
every wave so far. The real vendored Lua sources from the App
source list were compiled as C++ `gnu++11` with
`-fvisibility=hidden` (the root CMake UNIX flags), once with the
original `luaconf.h` and once with the fixed one, against stub
headers for the Roblox include graph (`verify/stubs/`):

- Original: 0 exported `lua_`/`luaopen_` symbols (`nm -D`); a host
  harness cannot even link the shared library. Linked against the
  objects directly, `package.loadlib` on a probe `.so` returns
  `nil, "dynamic libraries not enabled; check your Lua
  installation"` and `os.tmpname()` returns the `tmpnam` form.
- Fixed: 90 exported `lua_`/`luaopen_` symbols, no `luaG_`
  internals exported; the harness loads the probe `.so` through
  the real `package.loadlib` path, the probe resolves the Lua API
  from the host and `answer()` returns 42; `os.tmpname()` returns
  the `/tmp/lua_XXXXXX` mkstemp form. `package.cpath` already
  listed `.so` templates in both builds.
- RPATH: the exact property block was exercised in a minimal CMake
  project; `readelf -d` on the staged artifacts shows
  `RUNPATH [$ORIGIN]` on both the executable and the library, no
  absolute path, and the staged executable runs against its
  sibling library.
- Preprocessor simulation: only desktop Linux selects the new
  branches; Android/Windows/macOS/iOS select what they selected
  before.

Not proven: the whole App/Studio build (build pendente), a real
built-in plugin loading inside Studio, and the Phase 25
`readelf -d` gate on the real artifacts — all need the first full
Linux build in CI.
