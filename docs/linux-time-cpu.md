# Linux time, timers and CPU count (Phase 22)

Phase 22 of `PHASES.md`: "`rbxTime`, `cpucount.cpp`,
`HardwareInfo.cpp` on Linux (`clock_gettime`, `sched_getaffinity`,
`/proc`). Gate: values sane under `taskset` and in a container."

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

### Usable cores: physical cores capped by affinity

`RbxTotalUsableCoreCount(defaultValue)` on Linux returns
`min(physical cores, affinity CPUs)`, where the affinity count
comes from `sched_getaffinity` with a dynamically grown mask
(`CPU_ALLOC`, so >1024-CPU machines are not truncated). With no
pinning, affinity equals the logical count, which is at least the
physical count, so the historical unpinned result is unchanged.
Pinned to one CPU, the answer is 1 — the Phase 22 gate. If every
query fails, `defaultValue` is honoured (now on every non-Windows
platform, not just Windows).

Cgroup CPU *quota* (bandwidth throttling, e.g. `cpu.max`) is
deliberately not folded into the count: a quota throttles rather
than removes CPUs, and sizing thread pools to a fractional quota
is scheduler tuning (Phase 91), not a count. A container with a
cpuset is covered by the affinity cap; a container with only a
quota still reports host cores, and that limitation is recorded
here rather than papered over.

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

Not proven: the full repo build. There is still no `linux.yml` CI
(the `workflows` permission blocker), so `Base` as a whole has not
compiled in this phase; each commit says so. The container half of
the gate is covered only insofar as a cpuset presents as affinity;
a quota-only container is the recorded limitation above.

## Follow-ups

- Phase 21 (threading/atomics, TaskScheduler tests) is the natural
  next consumer of a sane usable-core count.
- Phase 91 (CPU: simulation and replication) owns quota-aware
  thread sizing and any affinity policy beyond counting.
- `Time::now<Fast>` on Linux is exactly `Precise`; if profiling
  (Phase 90) shows the `clock_gettime` vDSO call matters, that is
  where a cached/coarser fast clock belongs, with numbers.
