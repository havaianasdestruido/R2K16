# Linux client shell (Phase 50, first step)

Phase 50: "`LinuxClient` shell. New SDL2-based shell mirroring what
`WindowsClient/Application.cpp` does: window, main loop, DataModel
boot, place loading from CLI. Gate: empty baseplate opens and
renders."

**The gate is not met.** What exists after this step is the honest
outer layer of the shell, and it declares the rest missing instead
of faking a client:

- `LinuxClient/main.cpp` — entry point. Parses arguments, checks a
  given place file exists, resolves crash-reporting consent,
  installs the local crash reporter when consented, then exits 3
  naming what is not implemented. No empty window that looks like
  a client.
- `LinuxClient/ShellOptions.h` + `.cpp` — pure argument parser
  (no I/O, so `--help` and usage errors are side-effect free) and
  the usage/version/capability texts.
- `LinuxClient/CrashConsentPrompt.h` + `.cpp` — the Phase 58
  first-run consent prompt (terminal, because there is no window
  yet), on top of the wave-15 helper in
  `ClientShared/Linux/ClientCrashReporterLinux.h`.
- `LinuxClient/CMakeLists.txt` — opt-in target, guarded like
  Studio's (below).

Not done, and said so by the binary itself (`--capabilities` prints
one `name=implemented|not-implemented` line per capability for
scripts): SDL window, main loop, DataModel boot, place loading,
rendering, input, audio, networking, authentication. A place file
is existence-checked and then reported as **not loaded**. Options
only a real client could honour — the Windows client's join/auth
arguments, window size, graphics settings — are rejected as
unknown (exit 2) instead of accepted and ignored. SDL2 is
deliberately not linked yet; it joins with the window step that
actually calls it. Clients stay deprioritised behind Studio
without breaking any of them, which is why this step is truthful
rather than impressive: the next Phase 50 steps replace the loud
stop in `main.cpp` with window/loop/DataModel wiring behind the
same entry point, in their own commits.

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
- `--` — rest is positional.

Exit codes: 0 = `--help`/`--version`/`--capabilities`, 2 = bad
arguments or missing place file, 3 = arguments fine but the client
itself is not implemented yet. Parsing and the place check run
before the consent prompt and reporter install, so help and usage
errors never prompt, write settings or create a crash log.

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
failure itself is non-fatal and never gates startup. A GUI prompt
belongs with the window step; until then the terminal prompt is
the real one, not a placeholder dialog.

## Building

Opt-in, mirroring `RBX_BUILD_STUDIO`:

```
cmake -S . -B build -DRBX_BUILD_LINUX_CLIENT=ON
cmake --build build --target LinuxClient   # produces RobloxPlayer
```

OFF (the default) adds no target, define or link input anywhere;
ON outside desktop Linux is a root configure error naming the
supported path. The target links the `roblox` shared library for
the exported Phase 58 helper symbols and adds
`ClientShared/Linux` to its include path for the helper header;
no new link input beyond that. `LinuxClient/CMakeLists.txt` also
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

Build pending: no full-repo configure/build has run (the
`linux.yml` CI workflow is not in place yet), so the shell linking
the real `libroblox.so` from a root configure is proven by diff,
mini-CMake and the sandbox link above, not by a repo build. The
Phase 50 gate (empty baseplate opens and renders) remains open
for the window/DataModel steps.
