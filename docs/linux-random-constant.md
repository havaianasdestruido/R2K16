# RandomConstant.h / RBX_BUILDSEED: generated per build tree

`App/include/security/RandomConstant.h` does not exist in the
repository, and that is by design: `.gitignore` lists it (next to
`App/AlreadyBuiltRandomConstant.h`) because the original build
generated it per build. It defines one thing, `RBX_BUILDSEED`, the
compile-time constant behind:

- `LINE_RAND4` / `LINE_RAND1` in
  `App/include/v8datamodel/HackDefines.h` -- the template keys for
  `RBX::Security::setHackFlagVmp` / `getHackFlag` / `getIndirectly`;
- `RBX_JUNK` in `App/include/security/JunkCode.h` (Windows player
  junk-code selection);
- the add/subtract pointer-offset obfuscation in
  `App/include/security/ApiSecurity.h` (`rbxGetNtdll`).

`ProgramMemoryChecker.h` also includes it. Until now a fresh checkout
therefore could not compile any of those headers on any platform --
registered as a residual in `docs/linux-program-memory-checker.md`
(wave 18 F1) -- and `App/CMakeLists.txt` listed the missing path in
`HEADERS`, which fails CMake generation outright.

## What the CMake build does now

`cmake/Modules/RandomConstant.cmake`, included from the root
`CMakeLists.txt` before any `add_subdirectory()` so every target
(App, Base, Network, ClientShared, Studio) resolves the include the
same way:

1. **Existing source-tree header wins, untouched.** If
   `App/include/security/RandomConstant.h` is present (an external or
   per-platform generation step put it there, as before), it is used
   as-is and nothing is generated. Platforms with their own
   generation build exactly as they did.
2. **Otherwise it is generated into the build tree** at
   `generated/include/security/RandomConstant.h` from
   `cmake/Modules/RandomConstant.h.in`, and `generated/include` joins
   the include path. The seed is random per build tree and then
   pinned in the CMake cache (`RBX_BUILDSEED_GENERATED`): reconfigures
   and incremental rebuilds keep it, deleting the build tree re-rolls
   it -- the same contract as the old `AlreadyBuiltRandomConstant.h`
   marker. `App/CMakeLists.txt` lists the header the build actually
   uses instead of the absent source path.
3. **`-DRBX_BUILDSEED=<value>` pins it** (decimal or `0x` hex) for
   reproducible builds or bisecting a seed-dependent bug.

Two invariants the consumers impose, both enforced:

- **Same seed in every translation unit.** A
  `setHackFlagVmp<LINE_RAND4>` in one TU and the matching
  `getHackFlag` in another only agree if `RBX_BUILDSEED` agrees, so
  the value is chosen once per build tree -- never per TU (no
  `__TIME__`/`__DATE__`) and never re-rolled on reconfigure, which
  would mix seeds across incrementally rebuilt objects.
- **`(seed & 0xFF)` and `(seed & 0x3FFFF)` non-zero**, or
  `LINE_RAND1`/`LINE_RAND4` collapse to 0 at every line. Generated
  seeds force an odd low nibble, which guarantees both; an explicit
  override is validated at configure time and rejected with the
  reason named.

The include spelling in the three headers that still said
`"Security/RandomConstant.h"` (`ApiSecurity.h`, `JunkCode.h`,
`HackDefines.h`, plus `ApiSecurity.h`'s `"Security/FuzzyTokens.h"`)
is now the lowercase `security/` that matches the tree and that
`ProgramMemoryChecker.h` already used; the old spelling only resolved
on case-insensitive filesystems. Caller files elsewhere still use
old-case includes -- that remains the repo-wide case front, not this
one.

## What the seed is not

It is per-build obfuscation spreading, not a secret and not a
security boundary. Knowing it (it is in the generated header; case 3
above pins it on purpose) weakens only the spreading of hack-flag
keys and junk-code selection. No golden hash, server check or Studio
behaviour depends on it: Studio, the offline priority, already runs
the hack-flag templates as plain flag ORs off Windows, and the Linux
player has no issued golden hash (see
`docs/linux-program-memory-checker.md`). Committing one fixed seed
for every platform was rejected for exactly this reason: it would
have made the Windows player's spreading a published constant while
buying nothing the generation above does not.

## Residuals

- A standalone `cmake -S RobloxStudio` configure does not run the
  root module, so it still needs a source-tree header or the root
  build (`-DRBX_BUILD_STUDIO=ON`); that configure is syntax/guard
  checking only and does not link the engine anyway.
- Non-CMake builds (the Windows/macOS IDE projects) are unchanged:
  they keep expecting their external generation step to supply the
  source-tree header, which case 1 above then honours.

## Validation

Sandbox only; full-repo build pending (no `linux.yml` CI yet). A
mini-CMake project using the real module, template and headers
(`HackDefines.h`, `ApiSecurity.h`, `JunkCode.h` with a stub
`boost/thread/mutex.hpp` for `FuzzyTokens.h`):

- fresh configure generates the header; two translation units
  including the real headers agree on `RBX_BUILDSEED`, `LINE_RAND4`
  template keys set/get a hack flag correctly, and the seed
  constraints hold;
- reconfigure keeps the same seed (cache pin), a second build tree
  gets its own;
- `-DRBX_BUILDSEED=0x12345679` is honoured verbatim, and unusable
  overrides (0, low byte zero, non-numeric, >32 bits) fail configure
  with the reason;
- with a source-tree header present it wins byte-identical and
  nothing is generated;
- before the change, the same harness fails: `security/RandomConstant.h`
  not found, and the old `"Security/..."` spelling fails on this
  case-sensitive filesystem even with the generated header present.
