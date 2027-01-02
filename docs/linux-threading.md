# Linux threading and atomics (Phase 21)

Wave 15, front F4. Base: `linux-main` at `962e6351`, read as text via the
GitHub API. No full build has ever run on this branch (`linux.yml` is not
pasted yet, and `.github/workflows/*` is never pushed from here), so every
claim below is either a sandbox compile/run of the real files or reading.
The Phase 21 gate — TaskScheduler unit tests green — stays **open** until
CI or a local full build exists. Build pendente declarado.

## Why Phase 21, and what was skipped

Studio offline is the heart; the shared core under it is what this front
can unblock. In `PHASES.md` order, before 21:

- Phase 4 (compiler baseline): already recorded in
  `docs/linux-compiler-baseline.md` (wave 10).
- Phase 5 (Linux CI skeleton): requires `.github/workflows/linux.yml`,
  which only Pato can paste (the GitHub app lacks `workflows`
  permission). Decision/action of Pato, skipped.
- Phase 8 (path/line-ending hygiene): the inventory and fixes are a
  repo-wide sweep; without a checkout (code search does not index this
  repo) only a checker script could land, with no sweep behind it and
  its CI gate blocked by the same workflow problem as Phase 5. It also
  unblocks nothing in Studio/core by itself. Skipped for now, not done.
  (Three include-case fixes that belong to Phase 7/8 territory were
  still taken here because they sit in the exact threading files this
  phase touches and block their compilation on a case-sensitive
  filesystem.)
- Phase 9 (build-graph split): rewiring every module's link graph
  without a configure/build to prove it would be blind. Needs the full
  build. Skipped.
- Phases 10–17, 19, 20, 22, 23: done in earlier waves (see
  `docs/linux-*.md` and the wave status). Phase 18 (Lua/RakNet/Bullet/
  CSG object libraries build) needs the full build to prove four
  libraries; skipped until CI exists.

Phase 21 is next, is core (TaskScheduler drives Studio play-solo and
every job), and was executable by reading plus sandbox. It also turned
out to contain a hard compile blocker, below.

## Findings (all in `Base/`, read at `962e6351`)

1. **`rbx/atomic.h` had no Linux branch.** iOS/macOS/Android used
   `__sync_*`, Windows used Boost interlocked, everything else hit
   `#error "not supported"`. Reproduced in sandbox: including the
   header on Linux/GCC fails at that `#error`. Since `threadsafe.h` and
   `TaskScheduler.h` include it, the whole core threading layer did not
   compile on Linux. Fixed with a `__linux__` branch using `__atomic_*`
   builtins, sequentially consistent, same API and same
   previous-value return from `compare_and_swap`/`swap`/postfix ops.
   Plain load/store are real atomic ops in the Linux branch (the
   `__sync` branch's plain accesses are a data race the concurrency
   catchers rely on not happening); other platforms are byte-identical.
2. **Include case that only worked on Windows/macOS** in the threading
   files: `rbx/RbxTime.h` (on disk: `rbxTime.h`) in `CEvent.h`;
   `rbx/boost.hpp` + `rbx/ThreadSafe.h` (on disk: `Boost.hpp`,
   `threadsafe.h`) in `ThreadSafe.cpp` and `TaskScheduler.h`;
   `rbx/boost.hpp` in `TaskScheduler.Thread.cpp`. Fixed to on-disk case
   (portable-correct everywhere).
3. **`CEvent` boost path trusted a single wakeup.** Infinite wait did
   one `cond.wait()` and timed wait treated `timed_wait() == true` as
   "set"; a spurious wakeup therefore reported signalled for an event
   nobody set and cleared an auto-reset event. Both now loop on the
   `isSet` predicate (timed against the same deadline). Constructor
   init order also fixed to declaration order (`-Wreorder`). The Win32
   path is untouched.
4. **`GetCurrentThreadId()` truncated `pthread_self()` to 32 bits**
   (`Boost.hpp`, non-Windows). On 64-bit Linux `pthread_t` is a
   pointer; two live threads could compare equal, and the reentrant
   concurrency catcher keys "same thread" off this value. Now cast via
   `uintptr_t` to `unsigned long` (pointer-sized on LP64), with
   `<sched.h>`/`<stdint.h>` actually included. The one caller storing
   it in signed `long` (`ThreadSafe.cpp`) now uses `unsigned long`.
5. **`RBX::mutex::scoped_lock` ran unlocked on lock failure.** The
   pthread branch ignored `pthread_mutex_lock` errors and fell through
   into the critical section. It now throws `std::runtime_error`, like
   the constructor already did for `pthread_mutex_init`. Unlock in the
   destructor stays best-effort (destructors must not throw).
6. **`spin_mutex` spun forever at full CPU**, in both `lock()` and its
   `scoped_lock`. Now a bounded spin (64 tries) then `SwitchToThread()`
   (Win32 API on Windows, `sched_yield()` via `Boost.hpp` elsewhere),
   and `scoped_lock` shares `lock()`. This matters on Linux where the
   TaskScheduler pool is sized from the CPU count: a pure spin can
   starve the lock holder.
7. **TaskScheduler idle nap used `usleep()`**, removed from
   POSIX.1-2008 and hidden under strict feature macros. Non-Windows
   now uses `nanosleep()` with `<time.h>` included; same 1 ms nap,
   `EINTR` just re-checks for work.
8. **`TaskScheduler::Thread::done`/`enabled` were `volatile bool`**
   written by other threads (`end()`, `disableThreads()`/
   `enableThreads()`) and read lock-free in `loop()` — a data race,
   and `volatile` orders nothing under GCC/Linux. They are now
   `rbx::atomic<int>`; every use site in the file keeps the same
   syntax. (The class is private to `TaskScheduler.Thread.cpp`, so no
   other file sees the type change.)

## Found, not fixed here (recorded, not hidden)

- `Thread::join()` ignores the `timed_join` result: after the 20 s
  timeout the `boost::scoped_ptr<boost::thread>` destructor runs on a
  still-joinable thread, which terminates the process. Choosing
  detach-vs-abort-vs-wait-forever is a behaviour decision, not a port
  fix; left for a deliberate change.
- `Thread::loop()` busy-spins (no nap at all) when there is no job and
  `getShortestSleepTime()` is not positive. Pre-existing on every
  platform; a condition-variable wakeup is the real fix and belongs
  with TaskScheduler unit tests to prove it.
- `CEvent` timed wait uses `boost::get_system_time()` (wall clock), so
  a clock step can shorten/lengthen a wait. Switching to a steady
  clock changes the boost API surface used; recorded for the same
  test-backed pass.
- `spin_mutex::unlock()` CASes 1→0 and ignores failure (unlocking an
  unlocked spin mutex is a silent no-op), and `safe_queue::size()`/
  `empty()` read the queue without the lock (documented in the header
  as "lock and spin-free"). Both pre-existing, all platforms.
- Repo-wide `volatile`-as-synchronisation and include-case sweeps are
  Phase 7/8/29 territory and need a checkout; this phase only audited
  `atomic.h`, `CEvent.*`, `threadsafe.h`, `ThreadSafe.cpp`,
  `Boost.hpp`, `TaskScheduler.h`, `TaskScheduler.Thread.cpp`.

## Validation (exact, sandbox vs reading)

Sandbox: GCC 13.3, `-std=gnu++11 -Wall -Wextra`, the **real** final
`atomic.h`, `CEvent.h/.cpp`, `threadsafe.h`, `ThreadSafe.cpp` and
`Boost.hpp` compiled against minimal local stubs for the Boost headers
(no Boost headers on this machine; stubs wrap `std::mutex`/
`std::condition_variable` and alias `shared_ptr` etc. — so Boost's own
behaviour is not what was proven, the repo code's logic is).

- Before the fix: `#include "rbx/atomic.h"` on Linux fails with
  `#error "not supported"` (reproduced). After: compiles warning-free.
- Behaviour harness, 32/32 checks, 5 consecutive runs: atomic
  semantics (pre/post inc/dec, CAS success/failure previous-value,
  swap, assign/load), 8 threads × 50k increments = exactly 400000,
  CAS-contention counter = exactly 100000, thread ids exact vs
  `pthread_self()` and distinct across 16 threads, `CEvent`
  auto-reset (timeout, wake-on-set, consumed), manual-reset broadcast
  to 4 waiters and stays set, `RBX::mutex` and `spin_mutex` counters
  exact at 160000 under 8 threads, `safe_queue` FIFO, concurrency
  catchers (reentrant same-thread nesting passes; double-lock in a
  forked child dies with `SIGABRT` as designed).
- Same harness under ASan+UBSan: clean. Under TSan: clean (run via
  `setarch -R`; plain TSan dies in this container with an unrelated
  "unexpected memory mapping" fatal before `main`).
- `TaskScheduler.Thread.cpp` was **not** compiled (its include graph
  needs the full core). Its three changes were validated by reading
  plus isolated snippets with the real `atomic.h` (done/enabled
  read/write syntax) and a strict `-std=c++11 -Werror` `nanosleep`
  snippet. Reading-only for that file; declared as such.

## Gate status

Phase 21 gate (TaskScheduler unit tests pass) is **not closed**: no
full build, no CI (`linux.yml` not pasted). What this wave removes is
the compile blocker and the threading defects above; the first CI
configure/build is the proof still owed. Windows/macOS/Android paths
are unchanged except portable-correct fixes (include case, thread-id
width on non-Windows, spin yield, mutex throw on non-Windows,
`nanosleep` on non-Windows, atomic done/enabled via the existing
per-platform `rbx::atomic`).
