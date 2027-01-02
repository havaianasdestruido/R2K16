# TaskScheduler idle wait on Linux (Phase 21, wave 17)

Idle pool threads used to nap 1 ms and re-take the scheduler mutex
(~1000 wakeups/s/thread; wave 16 made the nap unconditional so the
disabled/arbiter-conflict case stopped busy-spinning). They now wait
on a condition variable and wake on signal.

## Why not wait on the scheduler mutex / CEvent

- `RBX::mutex` keeps its `pthread_mutex_t` private with no accessor
  (`Base/include/rbx/threadsafe.h`), so `pthread_cond_wait` cannot
  release the scheduler mutex. The idle wait has its own
  mutex/condvar pair in `TaskScheduler` (Linux only).
- `CEvent` is the wrong shape: auto/manual-reset event semantics, no
  broadcast-to-many with a predicate, and at the wave-17 base its
  timed wait still used the wall clock. Not touched by this wave.

## No lost wakeup

A waiter snapshots `idleGeneration` **before** looking for a job
under the scheduler mutex, then waits for the generation to change.
A signal landing between the snapshot and the wait is caught by the
predicate; a signal after the wait starts broadcasts. Signallers
broadcast, never signal-one: the single woken thread might be
disabled (parallel-run participant) while another idle thread could
run the job.

Signal sites: `scheduleJob()` (all three outcomes: cyclic available,
waiting now, sleeping added — the last so waiters recompute their
timeout against a possibly sooner `wakeTime`), `add()`/`reschedule()`
cyclic paths, `releaseJob()` (arbiter freed / cyclic released on the
remove-requested path), `enableThreads()`, `setThreadCount()`
(re-check `shouldDropThread()`), `cancelCyclicExecutive()`, and
`Thread::end()` (join/drop wake promptly).

Lock order is scheduler mutex -> idle mutex everywhere. The idle
mutex is never held while taking the scheduler mutex
(`pthread_cond_timedwait` releases it), so the pair cannot deadlock.
`end()` signals without the scheduler mutex; the loop's `done` check
under the mutex covers a signal that lands before the snapshot.

## Timeout: bounded, monotonic, no busy-spin

The wait deadline is `CLOCK_MONOTONIC` (condattr setclock, same
choice as the CEvent timed wait) and the earliest of:

- the next sleeping job's due time (`nextWakeTime`, now read under
  the scheduler mutex — the nap path read it unlocked),
- the cyclic-executive frame boundary (time-based, nobody signals),
- a 10 ms cap bounding eligibility that changes with time alone and
  has no signaller: waiting-job error turning positive on the
  periodic recalculation, arbiter throttling decaying, a job enabled
  outside the scheduler.

A 0.1 ms floor and a 1 ms-nap fallback on condvar failure mean the
wait can never degenerate into a busy-spin. Spurious wakeups
re-check the predicate against the same absolute deadline.

## Lifetime

Idle members are declared before `threads` so they outlive the
`Thread` objects whose destructors may signal during teardown, and
are intentionally never explicitly destroyed: the scheduler is a
singleton and an explicit `pthread_cond_destroy` in
`~TaskScheduler` would make a later `~Thread` signal
use-after-destroy. Pre-existing hazard, not fixed here: a dropped
thread is not joined by `endAllThreads()`, so it can still touch the
scheduler after destruction — that predates the condvar (it already
re-took the scheduler mutex) and wants shared ownership of the
scheduler, out of this wave's scope.

## Validation

Sandbox harness (GCC 13.3, gnu++11, -Wall -Wextra -Werror): the idle
methods extracted verbatim from `TaskScheduler.cpp` plus a declared
replica of the loop's idle path, 17/17 checks in 3 runs plus
ASan/UBSan and TSan clean — idle iterations 20 vs 189 per 200 ms
(nap baseline), signal-to-run latency ~0.02 ms, pre-wait signal
caught by the predicate, spurious broadcast re-waits to deadline,
broadcast with one disabled waiter consumes exactly once, 4 workers
x 10000 jobs exact counters/sum, `end()` wakes a parked waiter.
Preprocessor simulation: with `__linux__` undefined all three files
reduce token-for-token to the originals (Windows/macOS unchanged).
Build pendente: no full build ran; `linux.yml` not pasted; Phase 21
gate (TaskScheduler unit tests) stays open.
