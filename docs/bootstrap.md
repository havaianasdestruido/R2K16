# Bootstrap — dependencies and Studio build per platform

One entry point per platform, so nobody hunts zips, source tarballs or
prebuilt packages by hand. Priorities (see `PHASES.md`): **Studio
offline on Windows/macOS/Linux is the heart**; Linux stability first
with GCC; Windows/macOS performance primary; dependency bumps small
and earned; no platform regresses.

| Platform | Bootstrap | Build | Toolchain | Deps come from |
|---|---|---|---|---|
| Linux | `scripts/bootstrap-linux.sh` | `scripts/build-studio.sh` | GCC + CMake + Ninja | distro packages (apt/dnf/pacman/zypper auto-detected) |
| macOS | `scripts/bootstrap-macos.sh` | `scripts/build-studio.sh` | Xcode CLT (Clang) + CMake + Ninja | Homebrew |
| Windows | `scripts/bootstrap-windows.ps1` | `scripts/build-studio.ps1` | VS2022 Build Tools + CMake + Ninja | winget/Chocolatey + vcpkg |

## Usage

```sh
scripts/bootstrap-linux.sh --check   # report only, installs nothing
scripts/bootstrap-linux.sh           # install (sudo command is shown)
scripts/build-studio.sh --check
scripts/build-studio.sh              # configure + build Studio/core
```

```powershell
scripts\bootstrap-windows.ps1 -Check
scripts\bootstrap-windows.ps1
scripts\build-studio.ps1
```

Every bootstrap script is idempotent (safe to re-run), prints the exact
install command before running it, never uses silent sudo, and ends
with a verification pass. Build scripts log to
`build/build-studio-<preset>.log` and fail loudly with the first error.

## What gets installed

The set the CMake modules look for today: Boost (without the removed
`signals`/`system` components), OpenSSL, libcurl, SDL2, zlib, oneTBB,
OpenAL Soft (Phase 15 audio), EGL/GL/X11 development files on Linux
(`ContextGLLinux`), plus libpng/freetype/fontconfig. On Linux these are
distro system libraries, per the `PHASES.md` rule; vendored trees stay
for the platforms that still use them.

## Honest status — what is NOT proven yet

- **No full engine/Studio build has been verified on any platform from
  these scripts.** Local build in the agent environment is blocked and
  the Linux CI workflow is not in the repo yet (see `PHASES.md`); build
  gates are declared pending in the commits that added these scripts.
- `bootstrap-linux.sh --check` and `build-studio.sh --check` were run
  on Ubuntu 24.04 (GCC 13.3, CMake 3.28) and correctly reported the
  missing pieces (ninja, SDL2, oneTBB, OpenAL, Boost headers...).
  The install path itself was not executed there.
- macOS and Windows scripts are syntax-reviewed only; they have not run
  on a real Mac/Windows machine yet.
- **Windows legacy route:** the historical build is VS2019 + v140_xp
  toolset with manually built Boost and Qt 4.8.5. The Windows bootstrap
  prepares the modern VS2022/vcpkg toolchain the CMake path is moving
  to; it does not claim VS2022 compiles the whole legacy codebase
  today, and the legacy route remains the documented fallback.
- The CMake Studio target name is not final; `build-studio.*` tries
  `RobloxStudio`/`Studio`/`roblox-studio` and otherwise builds the
  default target so configure/compile errors surface instead of hiding.
- Xbox/Android/iOS have no bootstrap script yet: clients are
  deprioritized (they need a server) and those platforms keep their
  existing project files untouched.
