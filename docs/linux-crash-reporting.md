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
  `SIGPIPE`/`SIGTERM`/graceful shutdown are Phase 26
  (`docs/linux-signals.md`), handled there, not here.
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

## Phase 58 — crash reporting in the client

Phase 58: "Phase 17 reporting wired with user consent prompt and
local-only default. Gate: forced crash produces a report the user
can inspect before sending."

The entry point is the Phase 50 `LinuxClient` shell
(`LinuxClient/main.cpp`, `docs/linux-client.md`): it parses
arguments side-effect free, resolves consent through the shell's
first-run terminal prompt (`LinuxClient/CrashConsentPrompt.cpp`),
installs the reporter when consented, and only then does startup
work. `WindowsClient/main.cpp` is a Win32 `_tWinMain` that no Linux
configure compiles, and `RCCService/RCCService.cpp` is a Windows
service (its Linux daemon is Phase 67, and it is not the client);
both files remain untouched, and clients stay deprioritised
without breaking any of them. The shell is incomplete by
declaration (no window, DataModel or place loading yet, exit 3),
but the consent prompt and reporter install in it are real, not
placeholders.

What is wired:

- `ClientShared/Linux/ClientCrashReporterLinux.h` + `.cpp` — the
  client entry-point helper. `installClientCrashReporter()` honours
  consent (below), guards against double install, and calls
  `installForApp("RobloxPlayer")` (log at
  `<xdg state>/RobloxPlayer/crash.log`; the name matches the macOS
  client's `com.roblox.RobloxPlayer` identity the way
  `RobloxStudio` matches Studio's).
  `uninstallClientCrashReporter()` is its before-exit counterpart,
  `clientCrashReportPath()` gives the shell the path to show the
  user, and `crashReportingConsentNeedsPrompt()` is the single
  decision the prompt keys off: true only with no valid
  `RBX_CRASH_REPORTING` override, no persisted choice and a
  readable settings store, so a recorded choice is never re-asked
  and a malformed record fails closed without a prompt papering
  over it. Install is non-fatal by contract: the return status
  (`Installed` / `AlreadyInstalled` / `Disabled` / `Failed` with
  `errno`) is for logging, never a startup gate — an unwritable
  state directory or an opt-out must not stop the offline client
  from opening, mirroring the Studio wiring above.
- `ClientShared/CMakeLists.txt` compiles the helper into the
  `ClientShared` OBJECT library on `RBX_LINUX` only, next to
  `SDLGameController.cpp`, so it rides the existing
  `$<TARGET_OBJECTS:ClientShared>` append into the `roblox` shared
  library. Its Base dependencies (`CrashReporterLinux`,
  `SettingsLinux`, `XdgPathsLinux`) already reach that link through
  Base; no new link input, and other platforms gain no target,
  source or define. The helper's entry points carry
  `__attribute__((visibility("default")))` for the same
  `-fvisibility=hidden` reason as the reporter's own: the client
  executable reaches them through `libroblox.so`.
- The shell prompt (terminal, because the shell has no window
  yet) names the report path, says nothing is sent, and offers
  `off`; Enter records local-only through
  `setCrashReportingConsent()`, as does
  `--crash-reporting=local-only|off`. An unanswered prompt,
  `--no-prompt` and non-interactive runs persist nothing. If
  recording an explicit `off` fails, the shell does not install
  the reporter that run. A GUI prompt belongs with the Phase 50
  window step.

Consent model — local-only default, and nothing is ever sent:

- There is no upload path in this code at all, so there is nothing
  to consent to sending. "Inspect before sending" holds
  structurally: the report is a plain-text, owner-only (0600) file
  on the user's disk, and sharing it is the user's own act. An
  uploader added later needs its own consent decision and must not
  treat this default as permission to send; the consent enum
  deliberately has no "upload" value to inherit.
- The user can turn even the local report off. The choice persists
  via the Phase 23 settings store at
  `<xdg config>/RobloxPlayer/crash-reporting.settings`
  (`crashReportingConsent=local-only|off`), written through
  `setCrashReportingConsent()` by the shell's first-run terminal
  prompt or `--crash-reporting=local-only|off`. The settings file
  remains hand-editable plain text.
- `RBX_CRASH_REPORTING=off|local-only` overrides the persisted
  choice for one run (support escape hatch); an unrecognised value
  is ignored. A settings file that exists but is unreadable,
  malformed, or holds an unrecognised value fails closed to `off`:
  a broken consent record must not silently re-enable reporting
  the user may have turned off. A missing file is the local-only
  default.

Gate status: proven in a sandbox harness compiling the real helper
plus the real `CrashReporterLinux.cpp` / `XdgPaths.cpp` /
`Settings.cpp` / `SystemUtil.cpp` into a shared library with
`-fvisibility=hidden` (`g++ -std=gnu++11 -Wall -Wextra -Werror`),
with a separate executable linking only the exported helper
symbols (`nm -D` shows all five). API checks passed 15/15: default
consent is local-only, report path resolves under `RobloxPlayer`
without creating anything, install creates `crash.log` mode 0600,
double install is guarded, persisted `off` disables install, the
environment override beats the persisted choice in both
directions, a bogus environment value is ignored, and persisting
back to `local-only` round-trips. The forced-crash gate: with the
default consent a deliberate `SIGSEGV` after
`installClientCrashReporter()` died by the signal (exit 139) and
left a readable `RBX Linux crash: signal 11` report with frames at
`<xdg state>/RobloxPlayer/crash.log`; with consent `off` (env) and
with a malformed consent record, the same crash left no report
file at all. A mini-CMake configure of the real
`ClientShared/CMakeLists.txt` (App/SDL2 modules stubbed in the
harness only) put `ClientCrashReporterLinux.cpp.o` in the
`ClientShared` OBJECT library.

Shell update (Phase 50 first step): the same sandbox chain with
the updated helper (six exported symbols, including
`crashReportingConsentNeedsPrompt`) linked the real shell sources;
behavioural checks 20/20 (help/capabilities side-effect free,
usage errors exit 2, not-implemented exit 3, recorded/env/
`--no-prompt`/malformed consent branches), a pty first-run prompt
(off recorded with no log, no re-prompt on the second run, Enter
records local-only), and a forced `SIGSEGV` after the prompted
decision (readable local report with local-only, no report file
with off; exit 139 both ways). Full detail in
`docs/linux-client.md`.

Build pending: no full-repo configure/build has run (the
`linux.yml` CI workflow is not in place yet), so the helper riding
the `ClientShared` OBJECT library into `libroblox.so` and the
shell linking it from a root configure are proven by diff,
mini-CMake and the sandbox links above, not a repo build.

## Not done here (named follow-ups)

- The Phase 50 window/DataModel steps and a GUI consent prompt
  with them; the shell's terminal prompt is the real prompt until
  a window exists.
- RCCService crash reporting belongs with its Phase 67 Linux
  daemon, using the same `installForApp` seam under its own app
  name; the Windows service entry point is untouched.
- `Network/CrashReporter.cpp` is still Win32-only (audit 6.1); its
  upload behaviour is not ported and, per the no-upload decision
  above, should not be without a separate privacy decision.
- Minidumps, if ever wanted, wait on a system Breakpad package
  decision; the install API is the seam.
