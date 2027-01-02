# Linux client shell (Phase 50)

Phase 50: "`LinuxClient` shell. New SDL2-based shell mirroring what
`WindowsClient/Application.cpp` does: window, main loop, DataModel
boot, place loading from CLI. Gate: empty baseplate opens and
renders."

**The gate is not met.** What exists is the honest outer layer of
the shell plus an opt-in minimal SDL2 diagnostic window, and it
declares the rest missing instead of faking a client:

- `LinuxClient/main.cpp` — entry point. Parses arguments, checks a
  given place file exists, resolves crash-reporting consent,
  installs the Phase 26 signal policy and the local crash
  reporter when consented, then either
  exits 3 naming what is not implemented or, only with
  `--window` in a build that opted into the SDL2 window, opens
  the diagnostic window below. No empty window that looks like
  a client by default.
- `LinuxClient/SdlWindow.h` + `.cpp` — the minimal SDL2 window:
  opens (960×540, resizable, title says it is a diagnostic shell
  window with no engine yet), pumps events with a blocking wait,
  closes cleanly on the window close button, Escape, Q or the
  `--window-timeout-ms` smoke timeout, and destroys the window /
  quits SDL on every path. The surface is cleared to one solid
  colour so a mapped window is visible; that fill is not a
  renderer. Compiled in only with
  `RBX_LINUX_CLIENT_SDL_WINDOW=ON`; otherwise the same entry
  points are a stub reporting "not compiled in".
- `LinuxClient/ShellOptions.h` + `.cpp` — pure argument parser
  (no I/O, so `--help` and usage errors are side-effect free) and
  the usage/version/capability texts.
- `LinuxClient/SignalShutdown.h` + `.cpp` — the shell's wrapper
  over the Phase 26 signal policy (`docs/linux-signals.md`):
  SIGPIPE ignored, SIGINT/SIGTERM graceful via signalfd, second
  signal forces a hung teardown, exit 130/143 after teardown.
  Installed after parsing/consent and before the crash reporter
  and SDL, so `--help` and the terminal prompt keep standard
  signal behaviour.
- `LinuxClient/CrashConsentPrompt.h` + `.cpp` — the Phase 58
  first-run consent prompt (terminal, because there is no window
  yet), on top of the wave-15 helper in
  `ClientShared/Linux/ClientCrashReporterLinux.h`.
- `LinuxClient/CMakeLists.txt` — opt-in target, guarded like
  Studio's (below).

Not done, and said so by the binary itself (`--capabilities` prints
one `name=value` line per capability for scripts): DataModel boot,
place loading, engine rendering, input beyond close/Escape/Q,
audio, networking, authentication. The window and main-loop lines
follow the build: `window=not-implemented` /
`main-loop=not-implemented` in a default build, and
`window=minimal-sdl2-diagnostic` /
`main-loop=minimal-sdl2-event-pump` when the SDL2 window was
compiled in — while `rendering=not-implemented` either way. A
place file is existence-checked and then reported as **not
loaded**, including alongside `--window`. Options only a real
client could honour — the Windows client's join/auth arguments,
window size, graphics settings — are rejected as unknown (exit 2)
instead of accepted and ignored. Clients stay deprioritised
behind Studio without breaking any of them, which is why this is
truthful rather than impressive: the next Phase 50 steps wire
DataModel boot behind this same entry point and window, in their
own commits.

## Command line

```
RobloxPlayer [--place <place-file>] [options]
RobloxPlayer <place-file> [options]
```

- `-h`, `--help` — usage, including the not-implemented list.
- `--version` — says "incomplete" in the string; no invented
  release version.
- `--capabilities` — machine-readable capability list.
- `--place <file>` / positional — place file, checked to exist
  and be a regular file, not loaded yet.
- `--crash-reporting=local-only|off` — record the consent choice
  and apply it from this run. There is no `upload` value; asking
  for one is a usage error naming why.
- `--no-prompt` — never ask; recorded choice, `RBX_CRASH_REPORTING`
  or the local-only default applies, nothing new persisted.
- `--window` — open the minimal SDL2 diagnostic window (event
  pump only; still no DataModel, place loading or rendering).
  In a build without `RBX_LINUX_CLIENT_SDL_WINDOW=ON` the run
  exits 3 saying the window is not compiled in and naming the
  rebuild flags.
- `--window-timeout-ms=<n>` — with `--window`, close the window
  after `<n>` milliseconds (1..3600000) for unattended smoke
  runs. Without `--window` it is a usage error, as are
  non-numeric, zero and out-of-range values.
- `--` — rest is positional.

Exit codes: 0 = `--help`/`--version`/`--capabilities`, or
`--window` opened and closed cleanly (stderr still says no client
ran), 2 = bad arguments or missing place file, 3 = arguments fine
but the client (or the SDL2 window) is not implemented yet,
4 = `--window` was compiled in but SDL2 could not open a window
(the `SDL_GetError()` text is printed), 130/143 = SIGINT/SIGTERM
received and the shell shut down gracefully (send the signal
again during teardown to force). Parsing and the place
check run before the consent prompt, signal policy and reporter
install, so help and usage errors never prompt, write settings,
create a crash log or change a signal disposition; the window
opens after consent, policy and reporter install, so a crash
inside SDL is reported like any other startup crash and SIGTERM
closes the window gracefully instead of killing the shell.

## Crash-reporting consent (Phase 58 prompt)

Local-only default, nothing is ever sent: the Phase 17 reporter
writes `<xdg state>/RobloxPlayer/crash.log` (owner-only) and
stderr, and no upload path exists in this code
(`docs/linux-crash-reporting.md`). The prompt is shown only on the
first interactive run with no recorded choice and no valid
`RBX_CRASH_REPORTING` override — the helper's
`crashReportingConsentNeedsPrompt()` is the single source of that
decision, so a recorded choice is never re-asked and a malformed
consent record fails closed to off without a prompt papering over
it. The prompt names the report path, says nothing is sent, and
offers `off`; Enter records local-only. An unanswered prompt (EOF
or three unrecognised answers) persists nothing — the default
applies for that run and the question returns next launch, rather
than recording consent nobody gave. Non-interactive runs and
`--no-prompt` likewise persist nothing. If recording an explicit
`off` fails, the reporter is not installed that run, so the choice
the user just made is never overridden by the default; install
failure itself is non-fatal and never gates startup. The
diagnostic window does not change the prompt: it is still the
terminal prompt, shown before any window opens; a GUI prompt
belongs with a real client window, not this diagnostic one.

## Building

Opt-in, mirroring `RBX_BUILD_STUDIO`:

```
cmake -S . -B build -DRBX_BUILD_LINUX_CLIENT=ON
cmake --build build --target LinuxClient   # produces RobloxPlayer
```

OFF (the default) adds no target, define or link input anywhere;
ON outside desktop Linux is a root configure error naming the
supported path. The target links the `roblox` shared library for
the exported Phase 58 helper symbols and the Phase 26 signal
policy symbols, and adds `ClientShared/Linux` and `Base/include`
to its include path for their headers.

The SDL2 diagnostic window is a second opt-in inside that one:

```
cmake -S . -B build -DRBX_BUILD_LINUX_CLIENT=ON \
      -DRBX_LINUX_CLIENT_SDL_WINDOW=ON
```

`RBX_LINUX_CLIENT_SDL_WINDOW` defaults OFF, so a plain client
build gains no SDL2 dependency. ON requires SDL2 development
files (`find_package(SDL2 REQUIRED)` — a loud configure error
when they are missing, never a silently windowless build),
defines `RBX_LINUX_CLIENT_HAVE_SDL2` for the `LinuxClient`
target only (the capability text and `SdlWindow.cpp` key off
it, so they cannot disagree) and links SDL2 to that target
only, via the `SDL2::SDL2` imported target when available and
the older `SDL2_INCLUDE_DIRS`/`SDL2_LIBRARIES` variables
otherwise. `LinuxClient/CMakeLists.txt` also
configures standalone for guard checking, warning that without the
root build's `roblox` target the executable cannot link the
helper. The binary is named `RobloxPlayer`, matching the app
identity the crash helper already uses for its XDG directories.

## Validation and build status

Sandbox (real sources, not a repo build): the real
`CrashReporterLinux.cpp` / `Settings.cpp` / `XdgPaths.cpp` /
`SystemUtil.cpp` plus the updated helper compiled into a shared
library with `g++ -std=gnu++11 -Wall -Wextra -Werror
-fvisibility=hidden` (`nm -D` shows all six exported helper
symbols, including the new `crashReportingConsentNeedsPrompt`),
and the shell linked only those. Behavioural checks 20/20:
help/version/capabilities exit 0 with no settings or crash log
created; unknown and join-style options and
`--crash-reporting=upload` exit 2; missing place exits 2 without
prompting or installing; existing place exits 3 reported not
loaded; non-interactive first run installs the local reporter
(`crash.log` mode 0600) and records nothing; `--crash-reporting=off`
records off and creates no log, and stays off next run;
`local-only` round-trips; `RBX_CRASH_REPORTING=off` and
`--no-prompt` record nothing; a malformed consent record fails
closed. Under a pty: the first-run prompt shows the local-only /
nothing-sent text, answering `o` records off with no log, the
second run does not re-prompt, Enter records local-only, and an
unrecognised answer re-asks. A harness calling the real consent
resolution then raising `SIGSEGV`: with the prompted local-only
choice it died by the signal (exit 139) leaving a readable
`RBX Linux crash: signal 11` report at
`<xdg state>/RobloxPlayer/crash.log`; with prompted `off`, no
report file. EOF and three bad answers persisted nothing, and a
forced recording failure for `off` left the reporter uninstalled.
Mini-CMake: the real `LinuxClient/CMakeLists.txt` configured OFF
(no target), ON against a stub `roblox` target built from the real
Base/helper sources (built and ran `--capabilities`), and
standalone OFF; the root option block configured OFF and failed
loudly when forced ON without `RBX_LINUX`.

Window step (wave 17), sandbox with real sources and a stub
Phase 58 helper: both variants compiled `-std=gnu++11 -Wall
-Wextra -Werror` — without SDL2 (stub) and with SDL2 2.30
headers extracted from the `libsdl2-dev` package (not installed
system-wide on the sandbox; the runtime library was already
present). Behavioural checks 19/19: stub build reports
`window=not-implemented`, `--window` exits 3 naming the rebuild
flags, bare run exits 3; SDL build reports
`window=minimal-sdl2-diagnostic` with
`rendering=not-implemented`, bare run still exits 3 pointing at
`--window`; `--window --window-timeout-ms=400` under
`SDL_VIDEODRIVER=dummy` and under Xvfb (real X11) opened, pumped
and closed cleanly at exit 0; with a place file it still reported
the place **not loaded**; an invalid video driver exited 4 with
the SDL error; timeout without `--window`, zero/non-numeric/
oversized timeouts, a repeated `--window` and join-style options
all exited 2. A harness pushing `SDL_QUIT` into the running
window closed it cleanly as "closed by user" in ~0.4s against an
8s timeout. Mini-CMake with the real `LinuxClient/CMakeLists.txt`
and a stub `roblox` target: client OFF produced no `LinuxClient`
target and no window cache entry; client ON without the window
option built with `window=not-implemented` and no SDL linked;
client ON + window ON against the extracted SDL2 config built,
reported the diagnostic capability and ran the dummy-driver
window to a clean exit 0 (one sandbox-only include flag was
needed because the extracted package prefix is not on the
compiler's default multiarch search path; an installed
`libsdl2-dev` does not need it); window ON with SDL2 finding
disabled failed configure loudly at the `find_package` line.

Build pending: no full-repo configure/build has run (the
`linux.yml` CI workflow is not in place yet), so the shell linking
the real `libroblox.so` from a root configure, and the window
building against a system-installed SDL2 from that configure, are
proven by diff, mini-CMake and the sandbox links above, not by a
repo build. The Phase 50 gate (empty baseplate opens and renders)
remains open for the DataModel steps.
