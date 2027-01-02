# Linux App platform block — silent-absence audit (wave 19 F4)

Base: `linux-main` `df103a70`. Question: the `App/CMakeLists.txt`
platform block (`ANDROID` / `WIN32` / `APPLE` / `RBX_LINUX`) is where
each platform supplies the implementations the common App sources
link against. FileSystem (Phase 23) and StringConv (Phase 27) were
added for Linux in earlier waves; which entries were still missing
for desktop Linux, and was each one a real gap, a declared absence,
or dead code?

Method and limits, same shape as `docs/linux-error-audit.md`:
`search_code` does not index this fork, so callers were discovered
in upstream `SANS3R66/roblox-2016-source-code` and every file below
was re-read in R2K16 at the base SHA via `get_file_contents`. The
audit covers exactly the platform block's source lists compared
branch by branch, plus the common sources that call into them. It
does not cover silent absences elsewhere in App (empty `#else`
branches inside common files are a different sweep).

## The block, branch by branch

| Implementation | Android | Win32 | Apple | Linux before | Linux after |
|---|---|---|---|---|---|
| FileSystem | `util/Android/` | `util/Win/` | `util/Darwin/*.mm` | `util/Linux/` | unchanged |
| StringConv | `util/Android/` | ClientShared (Win) | `util/Darwin/` | `util/Linux/` | unchanged |
| MemoryStats | `util/Android/` | `util/MemoryStats.cpp` | `util/Darwin/` | **missing** | `util/Linux/MemoryStats.cpp` |
| MachineIdUploader | `util/Android/` (returns false) | `util/MachineIdUploader_Windows.cpp` | `util/Darwin/MachineIdUploader_OSX.cpp` | **missing** | `util/Linux/MachineIdUploader.cpp` |
| md5.c | **missing** | listed | listed | **missing** | listed |
| SleepingJob | — | listed | listed (non-iOS) | missing | still missing, declared below |
| ProgramMemoryChecker | — | `util/` (Win TU) | Unix TU | Unix TU (`if(UNIX)`) | unchanged; declared absence since wave 18 F1 |

## Real gaps, fixed in this wave

- **MemoryStats** — `util/MemoryStatsCommon.cpp` is in the common
  list and calls `usedMemoryBytes` / `freeMemoryBytes` /
  `totalMemoryBytes` from `slowCheckMemoryLevel` /
  `minTargetMemoryBytes`, so Linux failed to link. The Linux
  implementation follows the Windows/Darwin semantics
  MemoryStatsCommon assumes: used = process RSS
  (`/proc/self/statm`), free = `MemAvailable` with the Android
  MemFree+Buffers+Cached formula as the pre-3.14 fallback, total =
  `MemTotal`. Unreadable `/proc` returns 0, the declared failure
  Darwin returns on Mach/sysctl errors — no placeholder defaults
  (Android seeds 1/1/1/3 KB, so a failed read there silently
  reports a 3 KB machine; that shape was not copied).
- **MachineIdUploader** — `util/MachineIdUploader.cpp` is common
  and calls `fillMachineId` from `uploadMachineId` and
  `getMachineId`; `uploadMachineId` is called from
  `RobloxStudio/AuthenticationHelper.cpp` at Studio startup. A
  missing implementation failed to link, and the only stub shape
  available (Android's `return false`) is treated by
  `uploadMachineId` as `RESULT_MachineAccepted` — a silent bypass
  of the banned-machine check, which Phase 38 forbids. The Linux
  implementation enumerates real addresses via `getifaddrs`
  AF_PACKET entries: `ARPHRD_ETHER`, 6-byte, non-loopback,
  non-zero, de-duplicated. True when enumeration succeeded (even
  with no qualifying interface, as on Darwin; the existing
  empty-list branch in `uploadMachineId` then decides), false only
  when `getifaddrs` fails.
- **md5.c** — `util/MD5Hasher.cpp` is common and calls
  `MD5_Init/Update/Final`; only Win32 and Apple listed the portable
  public-domain `util/md5.c`, so Linux failed to link. Now listed
  in the Linux branch. Its `#include "Util/md5.h"` also became
  `"util/md5.h"`: the directory on disk is `util/`, so the old
  spelling did not compile on a case-sensitive filesystem at all
  (verified). The corrected spelling is right on every platform.

## Declared absences, not fixed here

- **SleepingJob** (`v8datamodel/SleepingJob.cpp`, Win32 + non-iOS
  Apple only) — no caller constructs it: upstream search for
  `SleepingJob(` finds only its own header and implementation, and
  `DebugSettings.cpp` / `Stats.cpp` reference only
  `TaskScheduler::numSleepingJobs()`. It is dead code on the
  platforms that compile it, so its absence on Linux changes no
  behaviour and wiring it would only add a dead TU (whose
  `#include "V8DataModel/SleepingJob.h"` case also belongs to the
  repo-wide include-case front). If a future front revives
  SleepingJob, Linux should join the Win/Apple branches then.
- **md5.c on Android** — Android also lacks it while compiling the
  common MD5Hasher, the same link gap Linux had. Left untouched:
  Android keeps working as before is the rule, and whether its
  build resolves MD5 some other way (HAVE_OPENSSL) is that
  platform's front to prove, not a Linux wave's to change blind.

## Verification

Sandbox only; full build pending (no `linux.yml` CI yet), as in
every wave so far.

- Real compile + run: the two new Linux sources and the real
  `md5.c` (compiled `-xc++ -std=gnu++11`, the UNIX C flags from
  App/CMakeLists, and also as plain C) against the real
  `util/MemoryStats.h` / `util/MachineIdUploader.h` / `util/md5.h`,
  stub `standardout.h` / `FastLog.h` / `boost/cstdint.hpp`,
  `-Wall -Wextra -Werror`. Harness asserts observable behaviour
  against independent oracles: total equals `MemTotal` read
  directly from `/proc/meminfo`; used RSS grows by at least
  32 MiB after touching a 64 MiB allocation; `fillMachineId`
  returns exactly the sysfs ethernet addresses
  (`/sys/class/net/*/address`, type 1, non-loopback, non-zero),
  de-duplicated; MD5 matches the RFC 1321 test vectors
  (`""`, `"abc"`, quick-brown-fox).
- Original as oracle: the same harness without the new files fails
  to link with undefined references to all three MemoryStats
  functions, `fillMachineId` and `MD5_Init/Update/Final`; the
  original `md5.c` fails to compile on this case-sensitive
  filesystem (`Util/md5.h: No such file or directory`).
- CMake: the real platform block extracted from the edited
  `App/CMakeLists.txt` and executed under `cmake -P` with
  `RBX_LINUX` set yields exactly FileSystem, StringConv,
  MemoryStats, MachineIdUploader and md5.c, and no other
  platform's sources; the original block fails the same check
  (`missing util/Linux/MemoryStats.cpp`).
- Guard: both new sources compile to empty objects with
  `-D__ANDROID__` (Android also defines `__linux__`).
- Not proven: the full App/Studio configure and link (build
  pendente), `fillMachineId` on a machine with several physical
  NICs / bonding, and `MemAvailable` fallback on a pre-3.14 kernel
  (code path read, not run).
