# Linux time, timers and CPU count (Phases 22 and 91)

Phase 22 of `PHASES.md`: "`rbxTime`, `cpucount.cpp`,
`HardwareInfo.cpp` on Linux (`clock_gettime`, `sched_getaffinity`,
`/proc`). Gate: values sane under `taskset` and in a container."
Phase 91 (CPU: simulation and replication) later folded the cgroup
CPU quota into the usable-core count, closing the limitation Phase
22 recorded below; the quota section is marked as such.

This matters for Studio first: `RBX::Time` is the clock under the
task scheduler, animation, physics stepping and every frame
interval, and the CPU count sizes the thread pools. On desktop Linux
none of the three files actually worked before this phase.

## What was broken

- `Base/rbx/Time.cpp`: the POSIX clock branch was guarded by
  `__ANDROID__` only. Desktop Linux fell off the end of both
  `tick_frequency_helper()` and `Time::getTickCount()` — undefined
  behaviour (GCC: `no return statement in function returning
  non-void`), and `Time::Interval::sleep()` called `usleep` without
  `<unistd.h>` in scope on Linux at all.
- `Base/cpucount.cpp`: `RbxTotalUsableCoreCount` returned the
  physical core count on every non-Windows platform, ignoring CPU
  affinity. Under `taskset -c 0` or a container cpuset, Studio would
  still size its pools for the whole host and oversubscribe the one
  CPU it may use. The `defaultValue` parameter was also ignored
  off Windows.
- `Base/HardwareInfo.cpp`: `RBX::CPUCount` was implemented through
  GeekInfo (`geekinfo.h`, not present for Linux) and the file was
  not in `Base/CMakeLists.txt` at all, so the symbol was undefined
  in the Linux build. The GeekInfo implementation also dereferenced
  all three out-parameters unconditionally.

## Decisions

### Clock: `CLOCK_MONOTONIC`, nanosecond ticks

The Linux branch now shares the Android semantics (Android also
defines `__linux__`): ticks are nanoseconds, `tick_resolution()` is
`1e-9`, and `getTickCount()` uses integer arithmetic instead of the
old `tv_sec * 1e9` double multiplication, which loses nanosecond
precision as uptime grows.

`CLOCK_MONOTONIC` rather than `CLOCK_REALTIME` (steps under NTP or
admin clock changes, which would corrupt frame intervals) and
rather than `CLOCK_MONOTONIC_RAW` (no NTP frequency discipline;
nothing here needs raw hardware time). Monotonic excludes suspend
time, so a Studio session resumed from sleep does not observe one
giant interval. `Time::now<Fast>` and `now<Multimedia>` keep their
existing non-Windows behaviour of falling back to `Precise`; the
Windows multimedia-timer interpolation and speed-hack checks are
untouched, and `isSpeedCheater()`/`isDebugged()` keep returning
`false` off Windows — no claim is fabricated for Linux.

An unsupported platform now hits a compile-time `#error` in both
functions instead of silently falling off the end. Windows, Apple
and Linux/Android are the covered branches; a future platform must
add its clock deliberately.

### Sleep: `nanosleep` with EINTR resume

`Interval::sleep()` off Windows uses `nanosleep` in a loop:
`usleep` took an `int` of microseconds (overflow at ~2147 s,
truncation below 1 µs, undefined for negative values) and returned
early on any signal. Negative and NaN intervals now return
immediately, intervals above 1e9 s (~31 years) are clamped rather
than overflowing `time_t`, and `EINTR` resumes with the remaining
time the kernel reports. The Windows `Sleep` path is unchanged.

### Usable cores: physical cores capped by affinity and quota

`RbxTotalUsableCoreCount(defaultValue)` on Linux returns
`min(physical cores, affinity CPUs)`, where the affinity count
comes from `sched_getaffinity` with a dynamically grown mask
(`CPU_ALLOC`, so >1024-CPU machines are not truncated). With no
pinning, affinity equals the logical count, which is at least the
physical count, so the historical unpinned result is unchanged.
Pinned to one CPU, the answer is 1 — the Phase 22 gate. If every
query fails, `defaultValue` is honoured (now on every non-Windows
platform, not just Windows).

Phase 22 deliberately did not fold cgroup CPU *quota* (bandwidth
throttling) into the count and recorded that as a limitation: a
quota-only container kept full affinity and still reported host
cores. Phase 91 closes it, because that is exactly the container
shape that oversubscribes Studio's thread pools -- 32 threads of
pool on a 2-CPU bandwidth budget, all queueing behind the throttle.

#### Quota ceiling (Phase 91)

`RbxTotalUsableCoreCount` on Linux now returns
`min(physical cores, affinity CPUs, quota ceiling)`, where the
quota ceiling is `ceil(quota / period)`, minimum 1. Ceil rather
than floor: a 2.5-CPU quota really supplies two and a half CPUs of
work, so 3 threads can use it (the third runs half the time) while
2 would strand half a CPU, and a 0.5 quota still needs its 1
thread. The fractional oversubscription is the same trade-off the
affinity cap already makes with hyperthreads.

Both hierarchies are read, from the process's own cgroup as named
by `/proc/self/cgroup`:

- **v2**: the `0::/path` line; `cpu.max` (`<quota|max> <period>`,
  microseconds) under `/sys/fs/cgroup`, or under
  `/sys/fs/cgroup/unified` on a hybrid mount.
- **v1**: the `cpu` controller line; `cpu.cfs_quota_us` /
  `cpu.cfs_period_us` under `/sys/fs/cgroup/cpu` or
  `/sys/fs/cgroup/cpu,cpuacct`. Quota `-1` is v1's unlimited.

Ancestors are walked up to the hierarchy root and the effective
ceiling is the minimum over every level that sets one, because the
binding quota is often on a parent (a systemd slice or a
container's parent cgroup throttles the whole subtree). On a
hybrid system v1 and v2 throttle independently, so the smaller
ceiling wins; the absent hierarchy contributes nothing.

"No ceiling" is the answer for every non-quota case -- `max`,
`-1`, a missing/unreadable/malformed file, an unparseable
`/proc/self/cgroup`, a path that would escape the hierarchy -- and
a machine without a quota gets exactly the Phase 22 result. The
quota only ever caps: it never raises the count (a quota may
legitimately exceed the host's cores) and never stands in for an
unknown physical count, though it does bound the caller's
`defaultValue` fallback, since a measured hard limit should bound
a guess. Nothing is invented from a failed read. The whole
implementation lives in `Base/cpucount.cpp` (anonymous namespace,
paths parameterised for fixture testing); no new file, header or
CMake entry was needed, and non-Linux platforms are untouched.

### `RBX::CPUCount`: SystemUtil-backed on Linux

`HardwareInfo.cpp` gains a Linux implementation answering from the
Phase 20 queries in `Base/rbx/Linux/SystemUtil.cpp` — logical =
online processors (`sysconf`), core = unique (physical id, core
id) pairs from `/proc/cpuinfo`, physical = packages, each with its
documented fallback — and `Base/CMakeLists.txt` compiles the file
only in the `RBX_LINUX` branch, so other platforms' build inputs
are unchanged. A NULL out-parameter returns status 1 instead of
crashing; values are clamped to `unsigned int`. The GeekInfo path
remains for the platforms that have it.

## Gate status

Proven in a sandbox harness (modified `Time.cpp`/`cpucount.cpp`/
`HardwareInfo.cpp` compiled with GCC `-Wall -Wextra -Werror`
against stub `FastLog`/`debug`/`atomic` headers and a stub
SystemUtil returning logical/core/physical = 8/4/1, so the affinity
cap is observable): tick count advances in nanoseconds, a 60 ms
`Interval::sleep` sleeps ~60 ms and `Time::now<Precise>` tracks it,
negative/NaN sleeps return immediately, `CPUCount` reports 8/4/1
and rejects NULL, and `RbxTotalUsableCoreCount` returns 4 unpinned,
2 under `taskset -c 0,1` and 1 under `taskset -c 0`.

Phase 91 quota, proven in a sandbox harness the same way (the
modified `cpucount.cpp` compiled with GCC 13.3
`-std=c++11 -Wall -Wextra -Werror` against stub `CPUCount.h` /
`rbx/SystemUtil.h`, quota parsing exercised against fixture
`/proc/self/cgroup` + sysfs trees in a temporary directory):
50/50 checks pass -- v2 `max` = no ceiling, quota 2.0 -> 2,
0.5 -> 1, 2.5 -> 3 (ceil), missing/garbage/zero-period/overflow
files = no ceiling, parent and root quotas bind, the `unified`
hybrid base is found, a `..` path is rejected; v1 equivalents
(2.0 -> 2, 0.5 -> 1, 2.5 -> 3, `-1` = no ceiling, missing period
= no ceiling, `cpu,cpuacct` base, parent binds); hybrid v1+v2
takes the smaller ceiling; and the combination rule
`min(physical, affinity, quota)` including no-quota = the Phase 22
result unchanged and quota never raising the count. On this
machine (affinity 4, no quota present) the real query returns 4
with a stubbed 32 physical cores, 2 under `taskset -c 0,1` and 1
under `taskset -c 0`. The v2-only step was proven separately at
36/36 before the v1 step landed on top of it.

Not proven: the full repo build. There is still no `linux.yml` CI
(the `workflows` permission blocker), so `Base` as a whole has not
compiled in either phase; each commit says so. The container half
of the gate is covered for cpusets by affinity and for quotas by
the fixture trees above; no real quota-limited container was
available in the sandbox (this machine's own cgroup has no
`cpu.max`), so a live Docker/systemd quota run remains unproven
and is not claimed.

## Follow-ups

- Phase 21 (threading/atomics, TaskScheduler tests) is the natural
  next consumer of a sane usable-core count.
- Phase 91 (CPU: simulation and replication) owns any affinity
  policy beyond counting and re-measuring thread sizing against
  frame time; the quota ceiling itself landed in this document's
  Phase 91 section. A live quota-limited container run is the
  remaining proof for it.
- `Time::now<Fast>` on Linux is exactly `Precise`; if profiling
  (Phase 90) shows the `clock_gettime` vDSO call matters, that is
  where a cached/coarser fast clock belongs, with numbers.
