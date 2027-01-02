# Linux signal policy (Phase 26)

Status: implemented for Studio, build pendente. No full-repo build
has run (the `linux.yml` CI workflow is not in place); the policy
module and the Qt wiring pattern were compiled and exercised in a
sandbox harness against the real sources, described below. The
Phase 26 gate -- kill/restart test for a headless binary -- is met
by that harness for the module, not yet by a built Studio binary.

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
the crash reporter, installed by `RobloxStudio/main.cpp` first
thing in `main()` on `RBX_LINUX`, before the crash reporter,
QApplication and any thread.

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
- The client shell (Phase 50) and RCCService (Phase 67) do not
  install this yet; the module is deliberately not client- or
  Studio-specific so both can adopt it unchanged. RCC in
  particular wants exactly this SIGTERM behaviour under systemd.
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

Not compiled: `RobloxStudio/main.cpp` and Base as a whole (no
full build; `linux.yml` not pasted). The notifier lambda is
Linux/Qt6-only code inside `#ifdef RBX_LINUX`, so Windows/macOS
preprocess it away entirely, which the simulation checks.
