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
scripts/bootstrap-linux.sh --check   # report only, installs nothing; exit 1 if anything is missing
scripts/bootstrap-linux.sh --print-packages apt   # Phase 19 lockfile: exact list, one per line, no sudo
scripts/bootstrap-linux.sh           # install (sudo command is shown)
scripts/build-studio.sh --check
scripts/build-studio.sh --dry-run    # print the exact configure/build commands, run nothing
scripts/build-studio.sh              # Linux: Studio (Qt 6, native ribbon) + shared core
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
OpenAL Soft (Phase 15 audio), libsndfile (the OpenAL backend's
decoder), EGL/GL/X11 development files on Linux (`ContextGLLinux`),
libpng/freetype/fontconfig, and **system Qt 6 >= 6.2** on Linux
(Phase 70/71: `RobloxStudio/CMakeLists.txt` asks for Core, Gui,
Widgets, Network, Xml, PrintSupport and Concurrent under
`RBX_STUDIO_QT_MAJOR=6`; all ship in each distro's Qt6 base
development package — `qt6-base-dev` + `qt6-base-dev-tools` on
apt/Ubuntu, `qt6-qtbase-devel` on dnf, `qt6-base` on pacman,
`qt6-base-devel` on zypper, the non-apt names being the usual
equivalents, not yet proven on those distros). No QtWebEngine: web
views go to the system browser (Phase 70 decision). On Linux these
are distro system libraries, per the `PHASES.md` rule; vendored
trees stay for the platforms that still use them. The exact list per
package manager is the script itself:
`scripts/bootstrap-linux.sh --print-packages <apt|dnf|pacman|zypper>`
(Phase 19 lockfile in machine-readable form; unknown arguments are a
usage error, exit 2, never a silent install).

On Linux `build-studio.sh` configures with
`-DRBX_BUILD_STUDIO=ON -DRBX_STUDIO_QT_MAJOR=6
-DRBX_STUDIO_RIBBON=native` and builds the `RobloxStudio` target,
failing loudly if that target does not exist after configure instead
of silently building something else. Extra cmake args come after the
defaults, so `-DRBX_STUDIO_RIBBON=qtitan
-DRBX_STUDIO_QTITANRIBBON_LIBRARY=...` selects the opt-in
QTitanRibbon backend and `-DRBX_BUILD_STUDIO=OFF` a core-only
configure. On macOS the root CMake rejects `RBX_BUILD_STUDIO=ON`
(Studio there is `RobloxStudio.xcodeproj`), so the script builds the
shared core only and says so.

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
- The CMake Studio target is `RobloxStudio`; `build-studio.sh`
  (Linux) builds exactly that target and fails if it is missing
  after configure. The Windows script still tries candidate names.
- `scripts/test_bootstrap_studio.py` covers the scripts' observable
  contract (package lists per manager incl. Qt6, no QtWebEngine,
  `--check` exit code, `--dry-run` Studio flags) by running them;
  it does not prove a full configure/build, which still needs the
  Linux CI workflow or a real machine run.
- Xbox/Android/iOS have no bootstrap script yet: clients are
  deprioritized (they need a server) and those platforms keep their
  existing project files untouched.
