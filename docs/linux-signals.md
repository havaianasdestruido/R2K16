# Linux signal policy (Phase 26)

Status: implemented for Studio and the LinuxClient shell, plus
the RCC shutdown component for the Phase 67 daemon; build
pendente. No full-repo build has run (the `linux.yml` CI workflow
is not in place); the policy module, the Qt wiring pattern, the
client shell and the RCC component were compiled and exercised in
sandbox harnesses against the real sources, described below. The
Phase 26 gate -- kill/restart test for a headless binary -- is met
by those harnesses for the module, the shell and the component,
not yet by built Studio/client/RCC binaries from the repo build.
There is no Linux RCC daemon yet (Phase 67); nothing here claims
one.

## What Phase 26 asked

SIGPIPE ignored where RakNet expects it, SIGTERM graceful shutdown,
core-dump policy. The Phase 17 crash reporter
(`docs/linux-crash-reporting.md`) deliberately handled only the
fatal synchronous signals and left this phase the rest; until now
nothing in the Linux build touched SIGPIPE or SIGTERM, so a write
to a closed socket killed Studio outright and session logout /
`systemctl stop` / Ctrl-C terminated it mid-teardown, with no
chance to flush settings or prompt about unsaved work.

## Design

`Base/include/rbx/Linux/SignalPolicyLinux.h` +
`Base/rbx/Linux/SignalPolicyLinux.cpp`, compiled into Base beside
the crash reporter. Three entry points adopt the same module --
Studio, the LinuxClient shell and RCC -- through thin wrappers
that add only entry-point semantics, so the policy cannot drift
into three variants.

No signal handlers. SIGPIPE is set to `SIG_IGN`: writes to closed
sockets/pipes fail with `EPIPE`, which networking code already has
to handle, instead of killing the process. SIGINT and SIGTERM are
blocked (`pthread_sigmask`) and delivered through a non-blocking,
close-on-exec `signalfd`; Studio watches it with a
`QSocketNotifier` and reacts from the event loop, where teardown,
save prompts and destructors are all safe to run. Standard signals
coalesce while blocked -- one pending SIGTERM is the whole
request, which is all a shutdown request needs.

On the first termination signal Studio, in order:

1. prints which signal arrived (and that sending it again forces),
2. releases the signals (`releaseTerminationSignals()`: previous
   dispositions restored, both unblocked) so a second
   SIGINT/SIGTERM -- including one already pending -- kills a
   shutdown that hangs or a prompt nobody can answer,
3. closes the windows through the normal path
   (`QApplication::closeAllWindows()`), so MainWindow close
   handling, including any unsaved-changes prompt, decides;
   cancelling the prompt keeps Studio running, with the signals
   already released. With no visible window yet (signal during
   startup) it quits directly. It does not rely on
   `quitOnLastWindowClosed`: if every window really closed it
   quits, if one remains visible it stays.

Failure to install is not fatal -- offline-first, Studio still
opens -- but it is announced on stderr, because the fallback is
the old behaviour: SIGPIPE kills, SIGTERM kills mid-teardown.

### Studio

`RobloxStudio/main.cpp` installs first thing in `main()` on
`RBX_LINUX`, before the crash reporter, QApplication and any
thread, and watches the signalfd with a `QSocketNotifier` as
described above.

### LinuxClient shell (Phase 50 adoption)

`LinuxClient/SignalShutdown.{h,cpp}` wraps the module for the
shell. `LinuxClient/main.cpp` installs it after argument parsing,
`--help`/`--version`/`--capabilities`, the place-file check and
the crash-consent prompt, and before the crash reporter, SDL and
any thread. That install point is deliberate and differs from
Studio: before it the shell has no state to flush, no window and
no thread, so the default disposition is the correct outcome;
the terminal consent prompt stays Ctrl-C-able instead of having
SIGINT blocked under a blocking `getline`; and `--help` piped
into `head` keeps standard SIGPIPE behaviour. A checkpoint right
after install catches a signal that arrived during startup.

The diagnostic-window pump (`LinuxClient/SdlWindow.cpp`) checks
the signalfd on every iteration; its existing 250 ms
blocking-wait slices bound the shutdown latency, with no spin
and no extra thread. On SIGINT/SIGTERM it destroys the window,
quits SDL, and main uninstalls the crash reporter then the
policy (reverse order) and exits `128 + signo` -- 130/143 -- so
scripts see the cause while teardown still ran. SDL's own
SIGINT/SIGTERM handlers are disabled via
`SDL_HINT_NO_SIGNAL_HANDLERS` only while the policy is installed,
so they cannot fight the signalfd or resurrect behind the
released second signal; if policy installation failed, SDL's
handler stays as the graceful fallback (it converts the signal
to `SDL_QUIT`). The no-SDL2 stub checks the same checkpoint, so
`--window` under SIGTERM reports termination, not "not compiled
in". When the real DataModel main loop lands it should watch
`signalShutdownFd()` in its poll/epoll set instead of the pump
slices, and flush settings/place state on the first signal.

### RCC (Phase 67 adoption, component only)

`RCCService/Linux/RccShutdownLinux.{h,cpp}` is the shutdown
component the Linux RCC daemon will link, with its guarded
opt-in OBJECT-library CMake (`RBX_BUILD_LINUX_RCC_SHUTDOWN`,
default OFF). It is not a daemon and does not pretend to be one:
`RCCService/RCCService.cpp` is a Windows-service file no Linux
configure compiles, and there is no Linux RCC target in the root
build yet. The daemon contract is in the header: install the
policy first in the daemon `main()` (before any thread), then
the Phase 17 crash reporter (`installForApp("RCCService")`),
watch `rccTerminationSignalFd()` in the job/soap poll loop beside
the listening sockets (or block in `waitForRccShutdownSignal()`
while idle), on the first signal stop accepting work and drain
or fail in-flight jobs in normal control flow, uninstall reporter
then policy, and exit 0 -- the clean `systemctl stop` outcome,
where the interactive client deliberately exits `128 + signo`
instead. A second signal kills a hung drain by the signal
itself; the future systemd unit's `TimeoutStopSec` is the outer
bound behind that. Root-CMake wiring and the daemon `main()`
belong to Phase 67.

### Crash-reporter coexistence (all three)

The Phase 17 fatal set (SIGSEGV/SIGBUS/SIGILL/SIGFPE/SIGABRT) is
disjoint from the policy set (SIGPIPE/SIGINT/SIGTERM). Install
order is signal policy first, crash reporter second; uninstall
is the exact reverse, so the reporter is still installed through
a signal-driven teardown and a crash inside that teardown is
still reported and still dies by the original fatal signal.
Uninstalling the policy drains a still-pending termination
signal and reports it, instead of letting the restored mask
deliver it as a surprise kill during a normal exit; a signal
arriving after the drain is the sender forcing the issue and
acts the default way.

## Core-dump policy

Untouched, on purpose. `RLIMIT_CORE` and the systemd coredump
policy belong to the user and the distro. The crash reporter
already restores the default disposition and re-raises, so
whether a core is written (and where `coredumpctl` finds it) stays
exactly as the system was configured. The application neither
raises the limit to force cores the user opted out of nor lowers
it to suppress cores the user asked for. The harness asserts the
soft limit is identical before install, while installed, and
after uninstall.

## Stated limits

- Install order matters: the block is per-thread, inherited by
  threads created after installation. A thread created before
  installation does not have SIGINT/SIGTERM blocked, and a signal
  delivered to it kills the process before the signalfd sees it.
  Studio installs before QApplication and before any thread of
  its own; library users of the module must do the same.
- Ignored dispositions survive `exec`, so child processes (the
  system browser via `xdg-open`, helpers) inherit SIGPIPE
  ignored. Usual for GUI-launched children, but a real side
  effect, recorded here rather than discovered later.
- SIGHUP is not intercepted: closing the terminal still ends the
  process the default way. Only SIGINT/SIGTERM are graceful.
- The Linux RCC daemon does not exist yet (Phase 67): the RCC
  component and its contract are in, root-CMake wiring, the
  daemon `main()`, the job drain and the systemd unit are not.
  The client shell's DataModel main loop likewise does not exist
  yet; the diagnostic-window pump is the only loop checking the
  signalfd today, at 250 ms slice granularity.
- A termination signal that arrives while a modal dialog other
  than the close prompt is up goes through `closeAllWindows()`
  like any close request; if that cannot complete, the second
  signal is the documented escape.

## Validation (sandbox, real sources)

`g++ -std=gnu++11 -Wall -Wextra -Werror` (GCC 13.3) compiled the
real `SignalPolicyLinux.cpp`; a headless harness linked it and
ran the kill/restart gate as child processes:

- SIGPIPE: child with the policy writes to a closed pipe, gets
  `EPIPE`, exits 0; control child without the policy dies by
  SIGPIPE. After `uninstallSignalPolicy()` the previous
  disposition is back (child dies by SIGPIPE again).
- SIGTERM/SIGINT: child installs, parent sends the signal, child
  reads it from the signalfd, runs its teardown marker and exits
  0 -- not killed by the signal. A second signal after
  `releaseTerminationSignals()` kills the child by that signal,
  including when it was already pending while blocked.
- Double install fails with `EALREADY` and changes nothing;
  `readTerminationSignal()` with nothing pending returns 0;
  `terminationSignalFd()` is -1 before install and after
  uninstall; the fd is close-on-exec (absent after `exec`).
- `RLIMIT_CORE` soft limit unchanged across install/uninstall.
- Threads created after install inherit the block: SIGTERM sent
  to the process while a worker thread runs is still delivered
  via the signalfd, not to the worker.
- Qt wiring: the exact `QSocketNotifier` pattern from `main.cpp`
  (real header, system Qt 6.4.2, offscreen) with a visible
  window: SIGTERM to self closes the window through its
  `closeEvent` and `exec()` returns 0. With the close cancelled
  in `closeEvent`, the application keeps running after SIGTERM
  and a second SIGTERM kills it by the signal.
- Preprocessor simulation: non-Linux tokens of
  `RobloxStudio/main.cpp` identical to the original; the Linux
  branch contains the install, notifier and uninstall in order.
- ASan/UBSan clean on the headless harness.

Client/RCC adoption (wave 18), same compiler and flags, real
`SignalShutdown.cpp` + `RccShutdownLinux.cpp` +
`SignalPolicyLinux.cpp` + `CrashReporterLinux.cpp` (with its
XDG/SystemUtil dependencies): a child-process harness passed
14/14 -- API contract (ENOTCONN before install, EALREADY on
double install, close-on-exec fd, wait timeout, 130/143 exit
codes), control child dying by SIGPIPE while policy children
(client and RCC) get `EPIPE` and exit 0, a pending SIGTERM
drained on uninstall instead of killing, client SIGTERM/SIGINT
graceful exits 143/130, the signalfd watched through `poll()`
then accepted at the checkpoint, a second signal killing a hung
client teardown and a hung RCC drain, RCC SIGTERM/SIGINT
graceful exits 0, and a SIGSEGV raised inside signal teardown
still writing the crash report and dying by SIGSEGV. ASan/UBSan
run also 14/14. The real shell sources (stub Phase 58 helper,
real policy; SDL2 2.30 headers extracted from the libsdl2-dev
package, runtime library from the system) built in both
variants: `--help` exit 0 naming 130/143, bare run exit 3,
`--window` stub exit 3, `--window --window-timeout-ms=400` under
the dummy video driver exit 0, and SIGTERM/SIGINT sent to a
running `--window` process closed it gracefully at exits
143/130. Mini-CMake with a stub `roblox` target built and linked
the shell with the wrapper and the RCC OBJECT library; RCC
standalone OFF declares no target, ON builds the component, and
the RCC header/translation unit compile empty with
`__ANDROID__` defined (0 symbols).

Not compiled: `RobloxStudio/main.cpp`, Base as a whole, and any
repo-build client/RCC binary (no full build; `linux.yml` not
pasted). The notifier lambda is Linux/Qt6-only code inside
`#ifdef RBX_LINUX`, so Windows/macOS preprocess it away
entirely, which the simulation checks. The Phase 50 and Phase 67
gates stay open.
