# ProgramMemoryChecker on desktop Linux: declared absence

`App/util/Unix/ProgramMemoryChecker.cpp` is compiled on every UNIX
(`App/CMakeLists.txt`: `if(UNIX)`), but its hashing path called the
Mach-O helpers `machODynamicBaseAddress()` / `machOTextSize()`
(`App/include/util/MachOBaseAddr.h`) under a guard that only excluded
Studio, Android and iOS. On desktop Linux that meant a player build
would fail to link -- or, worse, hash whatever region a stray
implementation returned. This was registered in
`docs/linux-error-audit.md` (wave 17 F4) as needing "an ELF
base-address implementation or an honest declared absence".

## Decision: declared absence, same state as Studio/Android/iOS

Desktop Linux now joins the platforms where program-memory hashing
does not run, selected by
`(defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)`
(Android also defines `__linux__`; `RBX_LINUX` is defined by the root
`CMakeLists.txt` only for `CMAKE_SYSTEM_NAME=Linux`). The four
hashing guards in the file collapse into one
`RBX_PMC_HASHING_ENABLED` macro, and `MachOBaseAddr.h` is only
included when hashing is enabled, so a Linux translation unit has no
Mach-O references at all.

In the absence state the checker is well-defined, not a fake hash:

- `scanningRegions` is empty, `bytesPerStep` is 0 (it was previously
  uninitialized in this state, as were the HSCE hash fields; all
  three are now initialized in the constructor).
- `getLastCompletedHash()` / `getLastGoldenHash()` /
  `hashScanningRegions()` return 0, `step()` returns 0 and never
  signals `kAllDone`, and `getLastHashes()` clears its output vector
  instead of leaving a caller's stale hashes in place.
- `pmcHash.hash` stays empty. Direct callers already tolerate this
  state because Studio, Android and iOS run in it today:
  `ClientReplicator::MemoryCheckerJob` compares `firstHash` and
  `getLastCompletedHash()` against `initialProgramHash` (0 outside
  WindowsClient), so absence reads as "no change", not as a hack
  flag; `Network/Client.cpp` only calls
  `areMemoryPagePermissionsSetupForHacking()`, unchanged.

## Why not hash the ELF text segment now

Hashing the real `.text` via `dl_iterate_phdr` is possible, but on
its own it would make things worse, not better:

1. No golden hash has been issued for a Linux build, so no server
   could validate the result -- the same reason the Linux player
   security key is empty and fail-closed (wave 17 F4).
2. `initialProgramHash` is only wired in `WindowsClient`. A real
   Linux hash would differ from the 0 baseline and
   `MemoryCheckerJob` would add the memory-hash-changed hack flag on
   every step.
3. The existing region type is 32-bit (`uint32_t` base, `unsigned
   int` size), so a 64-bit ELF implementation also needs the
   address/size plumbing revisited, not just a new base lookup.

Enabling hashing on Linux is therefore a package: ELF `PT_LOAD`
text-region lookup, `initialProgramHash` wired in the Linux player
startup, and a golden hash issued for the Linux build. Until then,
absence is declared in code and here, and Studio (the offline
priority) is unaffected -- it was already in the absence state.

Windows (`App/util/ProgramMemoryChecker.cpp`, untouched), macOS
desktop (hashing path unchanged), Xbox/Durango, Android and iOS
behavior are unchanged, apart from the constructor initializing
fields that were previously uninitialized in the absence state and
`getLastHashes()` clearing instead of leaving stale output there.

## Also fixed on the way

Include case in the two ProgramMemoryChecker files
(`Util/` -> `util/`, `Security/` -> `security/`): the directories on
disk are lowercase, so the old spelling only worked on
case-insensitive filesystems and the Unix translation unit did not
compile on Linux at all. The corrected spelling is right on every
platform. Caller files still include `"Util/ProgramMemoryChecker.h"`
(and much else) with the old case; that is a repo-wide
case-sensitivity front, not this one. Separately,
`App/include/security/RandomConstant.h` -- included by
`ProgramMemoryChecker.h` and listed in `App/CMakeLists.txt` -- does
not exist in the repository at the base of this change, so a full
repo build of this header is blocked on that regardless of platform.
(Update, wave 19 F1: it is gitignored because the original build
generated it per build; the CMake build now generates it into the
build tree when no source-tree copy exists -- see
`docs/linux-random-constant.md`.)

## Validation

Sandbox only; full-repo build pending (no `linux.yml` CI yet).
The real Unix source was compiled with g++ 13, `-std=gnu++11 -Wall
-Wextra -Werror` (pre-existing sign-compare/unused-parameter warnings
in the untouched hashing path demoted), against stub dependency
headers, the real `ProgramMemoryChecker.h` and `xxhash.h`, and a
poison `MachOBaseAddr.h` that `#error`s if included:

- Linux (`-DRBX_LINUX`), plain `__linux__`, Linux Studio, Android
  sim, iOS sim and macOS Studio sim: absence state asserted
  (no regions, zero hashes, `step()` 0, hashes cleared); Linux also
  clean under AddressSanitizer, and `nm` shows no Mach-O symbols.
- macOS-desktop sim (hashing enabled, Mach-O helpers returning an
  `mmap(MAP_32BIT)` region): 12 scanning regions, full hash cycle in
  the constructor, stable hash across a further `kSteps` steps --
  the enabled path still works as before.
- Before the fix, the original file does not compile on a
  case-sensitive filesystem, and with only the include-case fix it
  compiles but leaves `machODynamicBaseAddress` / `machOTextSize`
  undefined -- the link trap this change removes.
