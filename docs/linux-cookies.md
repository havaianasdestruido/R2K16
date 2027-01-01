# Linux CookiesEngine (Phase 55, file-backed step)

`ClientShared/CookiesEngine.h` had Win/Mac/Mobile implementations only.
Base compiled the Mobile one on Linux, whose every operation silently
returned empty/-1 — exactly the fake-stub shape PHASES.md bans
(docs/linux-studio-offline.md, auth/cookies section). This adds
`ClientShared/Linux/CookiesEngine.cpp`, a real implementation of the
same contract. It is the file-backed step of Phase 55, not the whole
gate: the file is still plaintext (owner-only), and libsecret/keyring
storage with an encrypted fallback remains Phase 55 work. Nothing here
pretends otherwise, and no session is fabricated anywhere.

## Contract, as the other platforms define it

- Format on disk is byte-compatible with Win/Mac: `key=value&` pairs
  concatenated, no escaping. A value may contain `=`; a key may not
  contain `&`/`=` and a value may not contain `&`. Win/Mac silently
  corrupt the file on such input; Linux rejects it (`SetValue` -1,
  `reportValue` false) and leaves the store intact.
- `reportValue` retries `SetValue` 11 times, 50 ms apart, like Win/Mac.
- `SetValue`/`DeleteValue` return 0/-1; `GetValue` sets `*exists` and
  `*errorCode` (0, or -1 on a real failure). A missing store is an
  honest empty store (`exists=false`, `errorCode=0`), not an error and
  not a fabricated value. Deleting an absent key is a no-op success,
  as on Win/Mac.
- Path strings cross the API as `std::wstring` through
  `convert_s2w`/`convert_w2s` (`ClientShared/format_string.cpp`,
  compiled via Base), which widen/narrow byte by byte off Windows, so
  UTF-8 path bytes round-trip exactly — the same convention the Mac
  implementation uses.

## Where the file lives

Windows keeps the cookie file path in the registry
(`HKCU\Software\ROBLOX Corporation\Roblox`, `CPath`); macOS keeps it in
CFPreferences (`com.roblox.RobloxPlayer`, `CPath`), written by the
bootstrapper. Linux mirrors that with a pointer file:

- `setCookiesFilePath(path)` writes the absolute path to
  `$XDG_CONFIG_HOME/Roblox/cookies-path` (fallback
  `~/.config/Roblox/cookies-path`). A relative path is refused with a
  message on stderr and the pointer is left unchanged.
- `getCookiesFilePath()` returns the pointer target if the pointer
  file exists, else the default
  `$XDG_DATA_HOME/Roblox/cookies.txt` (fallback
  `~/.local/share/Roblox/cookies.txt`). Relative XDG values are
  ignored per the XDG spec. With no absolute `HOME`/XDG, or an invalid
  pointer file, it returns an empty path and says why on stderr;
  operations on an empty path fail with -1/`errorCode=-1` instead of
  writing session cookies somewhere nobody chose. Resolving the path
  creates the parent directories, like the Mac implementation.
- The constructor creates the file if missing (Win/Mac `fopen "a"`
  behaviour); an empty constructor path resolves the default above.

This is separate from the Studio Qt cookie jar
(`$XDG_CONFIG_HOME/RobloxStudio/RobloxStudioBrowser.ini`, wave 6):
that one is QtWebKit's jar, this one is the engine's key/value store.

## Permissions and write safety

The file holds session cookies, so:

- The `Roblox` directory is created `0700` and tightened to `0700`;
  the cookie and pointer files are created `0600` and tightened to
  `0600` on every access (a pre-existing `0644` file is fixed, not
  just newly created ones). Missing intermediate directories are
  created `0700`; existing shared XDG bases are not chmodded, and a
  caller-chosen parent directory outside `Roblox/` is not chmodded
  either — the `0600` file is the guarantee there.
- A symlinked cookie/pointer file, a non-regular file, or a file
  owned by another user is refused, never followed.
- Writes are atomic: serialize to a `0600` temp file in the same
  directory, fsync, rename over the target, fsync the directory. No
  space-padded truncation (the Win/Mac `FlushContent` failure mode),
  no half-written store after a crash.
- Operations serialize on `flock()` of the parent directory — a stable
  inode across the atomic rename, unlike the cookie file itself —
  replacing the Win named mutex and the Mac absence of locking.

## Build wiring, and the one follow-up that must land with linking

`ClientShared/CMakeLists.txt` lists `Linux/CookiesEngine.cpp` in the
unbuilt IDE source list and adds it to the Linux-only `ClientShared`
OBJECT library (compile-check, alongside `SDLGameController.cpp`).
Other platforms are untouched.

**Do not link that OBJECT library into the final `roblox` library
yet.** `Base/CMakeLists.txt` still compiles
`../ClientShared/Mobile/CookiesEngine.cpp`; linking both would
duplicate every `CookiesEngine` symbol. The change that wires
`RBX_OBJECT_LIBRARIES` in the root CMakeLists must, in the same
commit, switch Base on `RBX_LINUX` from the Mobile stub to
`../ClientShared/Linux/CookiesEngine.cpp`. That file is outside this
front's ownership, so it is recorded here and in the CMake comment
instead of being patched drive-by.

## Verification

Build pendente declarado for the repo as a whole: no R2K16 build was
run (local clone/build blocked; root wiring and the Base switch above
are still pending, and Studio-offline remains the priority — this
store serves the shared core without inventing an account).

What was verified, in a sandbox with a temporary `HOME`/`XDG_*` and a
shim header/shim `convert_*` (byte widen/narrow, same convention),
compiling only the new translation unit:

```text
g++ -std=gnu++11 -Wall -Wextra -c ClientShared/Linux/CookiesEngine.cpp
# COMPILE-OK, no warnings
```

Round-trip harness against that object: default XDG path resolution,
missing-key `exists=false/errorCode=0`, set/get including a value
containing `=`, `reportValue`, persistence across instances, file
mode `0600` and directory mode `0700` (checked with `stat`: `600` /
`700`), delimiter-bearing keys/values rejected with the store intact,
delete + idempotent delete, `setCookiesFilePath` pointer round-trip
to a custom path (with a space in it), relative path refused with the
pointer unchanged, legacy `a=1&b=2&   ` content parsed and a `0644`
file tightened to `0600`, symlinked cookie file refused
(`errorCode=-1`, `SetValue` -1), and no `HOME`/XDG yielding an empty
path with operations failing clearly. All checks passed.
