# StringConv on Linux (Phase 27)

Wave 18 F2, on `linux-main` at `77f8ab80`. Closes the StringConv
link gap registered in `docs/linux-error-audit.md` (wave 17 F4):
desktop Linux had no `RBX::utf8_encode` / `RBX::utf8_decode`
implementation, and `ClientShared/StringConv.cpp` included
`<windows.h>` unguarded.

## The gap

`ClientShared/StringConv.h` declares, in `namespace RBX`:

- `std::string utf8_encode(const SysPathString &path)`
- `SysPathString utf8_decode(const std::string &path)`

with `SysPathString` typedef'd to `std::wstring` on `_WIN32` and to
`std::string` everywhere else ("assume we're on Linux / Unix, which
usually don't require conversions").

Each platform supplies the definitions in its own file, selected by
the platform block in `App/CMakeLists.txt`: Windows in
`ClientShared/StringConv.cpp` (`WideCharToMultiByte` /
`MultiByteToWideChar` against `CP_UTF8`), Darwin in
`App/util/Darwin/StringConv.cpp`, Android in
`App/util/Android/StringConv.cpp`. The `RBX_LINUX` branch listed
only `util/Linux/FileSystem.cpp` (Phase 23), so on desktop Linux the
symbols were simply absent.

That is a link-time gap, not a compile error, because the callers
are common App sources that compile fine and only fail when the
`roblox` link resolves them: `App/util/MD5Hasher.cpp`
(`CollectMd5Hash` opens `utf8_decode(fileName).c_str()`),
`App/gui/ProfanityFilter.cpp`, `App/util/Sound.cpp`,
`App/v8datamodel/SafeChat.cpp` and `App/script/CoreScript.cpp` --
all in the common App source list, all on the Studio/player path.

## The Linux implementation

`App/util/Linux/StringConv.cpp`, wired into the `RBX_LINUX` branch
of `App/CMakeLists.txt` next to `FileSystem.cpp`, guarded the same
way as the other Linux App files:
`#if (defined(RBX_LINUX) || defined(__linux__)) && !defined(__ANDROID__)`
(Android also defines `__linux__` and keeps its own file).

The conversion is the identity, and that is the real semantics, not
a placeholder: off Windows `SysPathString` *is* `std::string`, Linux
pathnames are byte strings, and the engine treats those bytes as
UTF-8 end to end (Phase 27), so the system-path form and the UTF-8
form are the same bytes. Darwin and Android do exactly this. No
locale transcoding is applied on purpose -- converting through the
process locale would corrupt non-UTF-8 filenames that
`open()`/`ifstream` otherwise handle byte-transparently and would
make results depend on `LC_ALL`. Bytes are preserved verbatim,
including invalid UTF-8 sequences and embedded NULs.

## The ClientShared guard

`ClientShared/StringConv.cpp` is the Windows implementation; it now
sits inside `#if defined(_WIN32)`. Today the file is only in the
unbuilt ClientShared IDE list, so nothing compiled the unguarded
`<windows.h>` -- but adding it to any non-Windows target would have
failed on the include. The guard deliberately does **not** provide
the symbols off Windows: a platform that forgets its own
implementation still fails to link, instead of silently picking up
an empty or wrong one. Windows tokens inside the guard are
unchanged.

## Validation

Sandbox only; full build pending (no `linux.yml` CI yet), as in
every wave so far.

- Real compile (GCC 13.3, `-std=gnu++11 -Wall -Wextra -Werror`):
  the new Linux file plus the real `ClientShared/StringConv.h` and
  a harness exercising identity, empty strings, pt-BR UTF-8
  round-trip, invalid-UTF-8/embedded-NUL byte transparency, a long
  path, and the MD5Hasher pattern
  (`std::ifstream(utf8_decode(name).c_str())` on a UTF-8 filename):
  11/11 checks, also clean under ASan/UBSan.
- `nm` on the Linux object: exactly `RBX::utf8_encode` and
  `RBX::utf8_decode` exported. Compiled with `__ANDROID__` defined
  the TU is empty, so Android cannot pick up a duplicate.
- The guarded `ClientShared/StringConv.cpp` compiles on Linux as an
  empty TU exporting no `utf8_*` symbols; a token comparison proves
  the `_WIN32` body is identical to the original file.
- `App/CMakeLists.txt` minus the added block is byte-identical to
  the original; Android/Darwin/Win32 branches untouched.

Build pendente declarado: no full build, `linux.yml` not pasted,
Phase 27 gate (pt-BR text round-trips through save/load and chat)
remains open -- this front only removes the missing-symbol gap.
