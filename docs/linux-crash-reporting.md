# Linux crash reporting (Phase 17)

Phase 17 (PHASES.md, Block B): "Breakpad → native crash reporting.
Linux minidump via Breakpad client or `libunwind`+`backtrace`
fallback; symbol upload documented. Gate: deliberate crash produces
a readable stack trace."

## Decision: the backtrace fallback, no Breakpad on Linux

Breakpad cannot be linked on desktop Linux today, for three
independent reasons:

- The only Breakpad in the tree is the 2014 contrib copy
  `cmake/Modules/Breakpad.cmake` points at for Android
  (`$CONTRIB_PATH/google-breakpad/20MAY2014`, client archive under
  `android/arm/...`). There is no Linux build of it, and the module
  had no Linux branch at all (audit item 2.7 in
  `docs/linux-audit.md`): including it on Linux, where
  `CONTRIB_PATH` is normally empty, would put a bogus absolute path
  (`/google-breakpad/20MAY2014/src`) on the global include path.
- `scripts/bootstrap-linux.sh` installs no system Breakpad package
  on any supported distro, so there is no system copy to find the
  way Phase 10–16 dependencies are found.
- Vendoring a fresh Breakpad would break the system-libraries rule
  for a dependency the phase explicitly allows a fallback for.

So Linux uses the named fallback: glibc `backtrace()` +
`backtrace_symbols_fd()` (`execinfo.h`, in libc — nothing to find,
nothing to link, no bootstrap change). If a distro Breakpad package
is ever adopted, `RBX_CRASH_LINK_LIBRARIES` in
`cmake/Modules/Breakpad.cmake` is where its client library lands
and a minidump writer replaces the text report behind the same
install API.

## What landed

- `Base/include/rbx/Linux/CrashReporterLinux.h` +
  `Base/rbx/Linux/CrashReporterLinux.cpp` —
  `RBX::Crash::Linux::install(logFilePath)`,
  `installForApp(appName)` (log at
  `<xdg state dir>/<appName>/crash.log`, directory created 0700 via
  the Phase 23 XDG helpers, file created 0600), `isInstalled()`,
  `uninstall()`.
- `Base/CMakeLists.txt` compiles both into the Base object library
  on `RBX_LINUX` only, next to the Phase 20/23 Linux sources.
- `cmake/Modules/Breakpad.cmake` gains a Linux branch: sets
  `RBX_CRASH_LINK_LIBRARIES` (empty), prints the Phase 17 configure
  report line, and returns before any contrib path is formed. The
  Android paths below it are byte-identical.
- Root `CMakeLists.txt` includes Breakpad in the `RBX_LINUX`
  root-scope block (after GraphicsDeps) and aggregates
  `RBX_CRASH_LINK_LIBRARIES` into `RBX_LINUX_LINK_LIBRARIES`.
- `RobloxStudio/main.cpp` installs the reporter first thing in
  `main()` on `RBX_LINUX`, before `QApplication` exists, via
  `installForApp("RobloxStudio")` (log at
  `<xdg state>/RobloxStudio/crash.log`), guarded against double
  install, and uninstalls it after teardown, just before exit.
  Install failure warns on stderr and Studio continues without a
  reporter: an unwritable state directory must not stop the
  offline Studio from opening. Windows/macOS are unchanged (their
  Breakpad/Apple reporters keep their existing call sites).
- The four reporter entry points carry
  `__attribute__((visibility("default")))` in the header: the root
  build compiles UNIX targets with `-fvisibility=hidden`, and the
  Studio executable reaches the reporter through the shared
  `roblox` library, so without the attribute the symbols would not
  be in its dynamic symbol table and the executable could not link
  them.

## Handler contract

- Signals: `SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`, `SIGABRT` only.
  `SIGPIPE`/`SIGTERM`/graceful shutdown are Phase 26 and are not
  touched.
- Async-signal-safe: the log fd is opened at install time; the
  handler only calls `write()`, `backtrace()`,
  `backtrace_symbols_fd()` and `fdatasync()`, formats the header by
  hand, and runs on a 64 KiB alternate signal stack so a
  stack-overflow `SIGSEGV` still reports. `backtrace()` is warmed
  up at install so its first-call libgcc loading never happens
  inside the handler.
- The report goes to the log file and to stderr. After writing,
  the handler restores `SIG_DFL`, unblocks the signal and
  re-raises: the process dies by the original signal, so core
  dumps, shell exit status (139/134) and supervisors see the crash
  exactly as if no handler existed. It never chains to a previous
  handler; `uninstall()` restores whatever predated `install()`.
- Honest failure: a log path that cannot be opened, an invalid app
  name, or a double install returns `false` with `errno` set and
  installs nothing. There is no silent stderr-only degradation
  when a file was requested.
- No upload, no network: the report is a local text file. That is
  deliberate for the offline-Studio priority and for privacy (a
  stack trace can contain paths and symbol names).

## Symbolication (the "symbol upload" half of the gate)

There is no symbol server and nothing is uploaded. A report frame
looks like:

```
RBX Linux crash: signal 11 pid 8782
./crash_harness(_Z14deliberateSegvv+0x4)[0x579e2bcfcc0d]
./crash_harness(_Z8callSegvv+0x9)[0x579e2bcfcc22]
./crash_harness(main+0xee)[0x579e2bcfcd11]
```

Frames in the main executable and in exported symbols of shared
libraries carry (mangled) names; frames inside `libroblox.so`
behind `-fvisibility=hidden` may show only module + offset.
Symbolicate those offline against the unstripped binary from the
same build, using the offset in parentheses:

```sh
addr2line -e libroblox.so -f -C 0x<offset>
# or, with the core dump the re-raise preserved:
gdb -batch -ex bt ./RobloxStudio core
```

Release packaging must therefore keep the unstripped binaries (or
their `.debug` split files) next to the shipped ones, keyed by
build-id (`readelf -n`), or offsets in user reports are
unresolvable. That retention is a packaging obligation (Phase
80–83), recorded here so it is not discovered after the first
stripped release.

## Gate status

Proven in a sandbox harness (deliberate crash, the Phase 17 gate):
the reporter compiled with `g++ -std=gnu++11 -Wall -Wextra -Werror`
against the real Phase 20/23 `SystemUtil.cpp`/`XdgPaths.cpp`;
`SIGSEGV` and `SIGABRT` children wrote readable traces naming the
crashing function and still died by the signal (exit 139/134);
`installForApp` created `<xdg state>/r2k16test/crash.log` mode
0600; the API checks (bad path → `ENOENT` and nothing installed,
invalid app name, double install → `EALREADY`, uninstall/reinstall)
passed 11/11. A mini-CMake configure including only
`Breakpad.cmake` printed the report line with
`RBX_CRASH_LINK_LIBRARIES=[]` and no `BREAKPAD_SRC_ROOT` on Linux,
and formed the original contrib paths with
`CMAKE_SYSTEM_NAME=Android`.

Build pending: no full-repo configure/build has run (the
`linux.yml` CI workflow is not in place yet), so Base carrying the
new translation unit, the root aggregation and the Studio entry
wiring are proven by diff, mini-CMake and sandbox compile/link/run
of the reporter plus the exact guarded wiring blocks, not by a
repo build. In particular the sandbox proves the visibility
attribute is load-bearing: with `-fvisibility=hidden` the
pre-wiring header leaves `installForApp` out of the shared
library's dynamic symbols and an executable calling it fails to
link; with the attribute it links, installs, and a deliberate
`SIGSEGV` writes `<xdg state>/RobloxStudio/crash.log`.

## Not done here (named follow-ups)

- The client shell still does not install the reporter; that is
  Phase 58 ("crash reporting in the client"). Studio installs it
  (above); the client gets the same two guarded calls in its own
  entry point when that phase runs.
- `Network/CrashReporter.cpp` is still Win32-only (audit 6.1); its
  upload behaviour is not ported and, per the no-upload decision
  above, should not be without a separate privacy decision.
- Minidumps, if ever wanted, wait on a system Breakpad package
  decision; the install API is the seam.
