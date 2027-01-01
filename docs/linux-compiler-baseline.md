# Linux compiler baseline (Phase 4)

Status: inventory + configure-time report. The full-repo Linux
configure has not run yet in this environment (see
`docs/linux-configure-attempt.md`), so nothing here claims the tree
compiles; the report below exists so the first real configure log
names its compiler without a second run. Build pending.

## Decision already recorded (PHASES.md, priorities)

- GCC first, until the Linux phases close: distro default, most
  tolerant with the legacy C++11 codebase, Linux stability first.
- Clang afterwards, as its own `CLANG-PHASES.md` (0-50) correction
  pass, focused on Linux/macOS; Windows clang-cl only if painless.
- No compiler is rejected at configure time by this phase. A Clang
  configure today is unsupported-but-not-blocked, and the report
  makes it visible in the log instead of silently different.

## What the root CMakeLists.txt sets today (audited at 4cb495d1)

All of these are set once, inside `if(NOT RBX_SETTINGS_INITIALIZED)`,
as `CACHE ... FORCE` strings. Consequence: an existing build tree
keeps its old flags when these lines change; a fresh build directory
is the only way to pick up a flag change. That is pre-existing
behaviour, recorded here because it bites exactly when someone tries
to test a new warning flag.

| Setting | Where | Scope |
| --- | --- | --- |
| `-fvisibility=hidden` (C and CXX) | root, `if(UNIX)` | every UNIX platform, incl. Linux/Android/macOS |
| `-mfloat-abi=softfp -MMD -MP`, `-g` | root, `if(ANDROID)` | Android only, untouched |
| `-Wall` | root, unconditional in the block | **C only** (`CMAKE_C_FLAGS`) |
| `-Wno-unknown-pragmas -Wno-unused-variable -Wno-unused-local-typedefs -Wno-main` | root | C only |
| `-Wno-reorder -Wno-unused-local-typedefs` | root | CXX only |
| `-std=gnu++11` | root | CXX, global cache flag |

Findings from that table, in the order a follow-up should take them:

1. **C++ has no `-Wall`.** The comment above the block says "try to
   get all warnings", but only the C flags got `-Wall`; the C++ flags
   only got two `-Wno-*` suppressions. The engine and Studio are
   overwhelmingly C++, so the warning inventory Phase 4 asks for is
   mostly not being produced. Adding `-Wall` to the CXX flags on
   Linux only (guarded, no `-Werror`) is the obvious next small
   commit, but it should land with a real configure/build log to
   count what it surfaces, not blind.
2. **The C++ standard is a global flag, not a per-target pin.**
   `-std=gnu++11` in `CMAKE_CXX_FLAGS` cache applies to every target
   and cannot be raised module by module, which is what Phase 4
   prescribes ("start at gnu++11, raise module by module"). Moving
   to `target_compile_features(... cxx_std_11)` per target is a
   build-graph change (Phase 9 territory) and is not done here.
3. **Suppressions have no recorded reason.** `-Wno-reorder`,
   `-Wno-unused-local-typedefs`, `-Wno-unused-variable`,
   `-Wno-unknown-pragmas` and `-Wno-main` are global and uncommented.
   Phase 4 says none suppressed globally without a comment; each one
   needs either a reason or a narrowing to the targets that need it,
   once a build log shows which targets actually emit them.

## Configure-time report

On Linux only (`RBX_LINUX`), the root `CMakeLists.txt` now prints,
on every configure:

```
-- RBX compiler baseline (Phase 4): C=<id> <version> (<path>)
-- RBX compiler baseline (Phase 4): CXX=<id> <version> (<path>)
-- RBX compiler baseline (Phase 4): C++ standard flag=-std=gnu++11 (global cache flag, not per-target yet)
-- RBX compiler baseline (Phase 4): CMAKE_C_FLAGS=<...>
-- RBX compiler baseline (Phase 4): CMAKE_CXX_FLAGS=<...>
```

Report only: no flag changes, no compiler rejection, and
Windows/macOS/Android configures print nothing new. Verified with a
mini-CMake project including the extracted block verbatim: with
`RBX_LINUX=ON` it prints the five lines (GNU 13.3.0 in the sandbox),
with `RBX_LINUX=OFF` it prints none. Full-repo configure/build not
run (build pending); the Phase 4 gate also wants this report in CI,
which waits on `.github/workflows/linux.yml` existing.

## Gate status (Phase 4)

- [x] Compiler-id report at configure time (Linux).
- [x] Flags/warnings inventoried (this file).
- [ ] GCC and Clang both configure the full tree (needs a real
      configure; Clang is the later CLANG-PHASES pass by decision).
- [ ] C++ standard pinned per-target (Phase 9 build-graph split).
- [ ] `-Wall` for C++ on Linux, with the warning count recorded.
- [ ] Every global `-Wno-*` commented or narrowed.
