#!/usr/bin/env bash
# R2K16 bootstrap — Linux (GCC first, stability first; see PHASES.md).
# Installs the toolchain + system dependencies the CMake build asks for
# today, so nobody has to hunt zips/source/prebuilt packages by hand.
# Idempotent: safe to re-run. --check only reports, installs nothing
# (exit 1 when something is missing, so CI can gate on it).
# --print-packages [apt|dnf|pacman|zypper] prints the exact package
# list for that manager (default: the detected one), one per line,
# installs nothing and never calls sudo: the Phase 19 dependency
# lockfile in machine-readable form, so CI and docs stop re-typing it.
# sudo is never silent: the exact command is printed before it runs.
set -u
CHECK=0; PRINT=0; PRINT_PM=""
case "${1:-}" in
  --check) CHECK=1 ;;
  --print-packages) PRINT=1; PRINT_PM="${2:-}" ;;
  "") ;;
  *) printf 'bootstrap-linux: unknown argument %s (want --check or --print-packages [apt|dnf|pacman|zypper])\n' "$1" >&2; exit 2 ;;
esac
say() { printf '%s\n' "$*"; }
die() { printf 'bootstrap-linux: %s\n' "$*" >&2; exit 1; }

# --- distro detection ---------------------------------------------------
PM=""; DISTRO="unknown"
if [ -r /etc/os-release ]; then
  # shellcheck disable=SC1091
  . /etc/os-release; DISTRO="${PRETTY_NAME:-$ID}"
  case " ${ID:-} ${ID_LIKE:-} " in
    *" debian "*|*" ubuntu "*) PM=apt ;;
    *" fedora "*|*" rhel "*|*" centos "*) PM=dnf ;;
    *" arch "*) PM=pacman ;;
    *" suse "*) PM=zypper ;;
  esac
fi
[ -n "$PM" ] || for c in apt-get dnf pacman zypper; do
  command -v "$c" >/dev/null 2>&1 && { PM="${c%-get}"; break; }
done
[ -n "$PM" ] || die "no supported package manager found (apt/dnf/pacman/zypper). Install manually: GCC, CMake>=3.12, Ninja, Boost, OpenSSL, libcurl, SDL2, zlib, oneTBB, OpenAL Soft, EGL/GL/X11 dev packages."
[ "$PRINT" = 1 ] || say "distro: $DISTRO (package manager: $PM)"

# --- package lists per manager ------------------------------------------
# Mirrors what the CMake modules look for: Boost (no signals/system
# component), OpenSSL, libcurl, SDL2, zlib, oneTBB, OpenAL Soft
# (Phase 15), EGL/GL/X11 (ContextGLLinux), png/freetype/fontconfig,
# libsndfile >= 1.1.0 (SndFile.cmake, the OpenAL backend's decoder;
# without it configure dies in SndFile), and system Qt 6 >= 6.2
# (Phase 70/71: RobloxStudio/CMakeLists.txt find_package(Qt6 Core Gui
# Widgets Network Xml PrintSupport Concurrent) under
# RBX_STUDIO_QT_MAJOR=6; all of those components ship in each
# distro's Qt6 base development package, plus moc/uic/rcc tools on
# apt). No QtWebEngine: the Phase 70 decision is the system browser.
# dnf/pacman/zypper names are the usual equivalents, not yet proven
# on those distros; apt names are the known Ubuntu 24.04 ones.
packages_for() {
case "$1" in
  apt)    echo "build-essential cmake ninja-build pkg-config git libboost-all-dev libssl-dev libcurl4-openssl-dev libsdl2-dev zlib1g-dev libtbb-dev libopenal-dev libsndfile1-dev libgl1-mesa-dev libegl1-mesa-dev libx11-dev libpng-dev libfreetype-dev libfontconfig1-dev qt6-base-dev qt6-base-dev-tools" ;;
  dnf)    echo "gcc gcc-c++ make cmake ninja-build pkgconf-pkg-config git boost-devel openssl-devel libcurl-devel SDL2-devel zlib-devel tbb-devel openal-soft-devel libsndfile-devel mesa-libGL-devel mesa-libEGL-devel libX11-devel libpng-devel freetype-devel fontconfig-devel qt6-qtbase-devel" ;;
  pacman) echo "base-devel cmake ninja pkgconf git boost openssl curl sdl2 zlib onetbb openal libsndfile mesa libglvnd libx11 libpng freetype2 fontconfig qt6-base" ;;
  zypper) echo "gcc gcc-c++ make cmake ninja pkg-config git libboost_headers-devel libboost_system-devel libopenssl-devel libcurl-devel libSDL2-devel zlib-devel tbb-devel openal-soft-devel libsndfile-devel Mesa-libGL-devel Mesa-libEGL-devel libX11-devel libpng16-devel freetype2-devel fontconfig-devel qt6-base-devel" ;;
  *) return 1 ;;
esac
}
PKGS="$(packages_for "$PM")" || die "no package list for package manager: $PM"
if [ "$PRINT" = 1 ]; then
  list="$(packages_for "${PRINT_PM:-$PM}")" || {
    printf 'bootstrap-linux: unknown package manager %s (want apt, dnf, pacman or zypper)\n' "$PRINT_PM" >&2; exit 2; }
  # shellcheck disable=SC2086 # word splitting is the point: one per line
  printf '%s\n' $list
  exit 0
fi

# --- check mode ----------------------------------------------------------
check_tools() {
  miss=0
  for t in gcc g++ cmake ninja pkg-config git; do
    if command -v "$t" >/dev/null 2>&1; then say "  ok      $t $($t --version 2>/dev/null | head -1)"
    else say "  MISSING $t"; miss=1; fi
  done
  # libpng/freetype2/fontconfig included: GraphicsDeps.cmake (Phase 13)
  # fails configure without them, so --check must probe them too --
  # it installed them for a while without ever checking, which let
  # --check report "all present" on a machine configure would reject.
  for pc in openssl libcurl sdl2 zlib tbb openal sndfile egl gl x11 libpng freetype2 fontconfig; do
    if pkg-config --exists "$pc" 2>/dev/null; then say "  ok      pkg-config $pc $(pkg-config --modversion "$pc" 2>/dev/null)"
    else say "  MISSING pkg-config $pc"; miss=1; fi
  done
  qt6cfg=""
  for d in /usr/lib/*/cmake/Qt6 /usr/lib64/cmake/Qt6 /usr/lib/cmake/Qt6 \
           /usr/local/lib/cmake/Qt6 /usr/local/lib64/cmake/Qt6; do
    [ -f "$d/Qt6Config.cmake" ] && { qt6cfg="$d/Qt6Config.cmake"; break; }
  done
  if [ -n "$qt6cfg" ]; then say "  ok      Qt6 CMake config ($qt6cfg)"
  else say "  MISSING Qt6 CMake config (Studio needs system Qt >= 6.2; see docs/linux-qt6-plan.md)"; miss=1; fi
  [ -f /usr/include/boost/version.hpp ] && say "  ok      boost headers" || { say "  MISSING boost headers"; miss=1; }
  return $miss
}
if [ "$CHECK" = 1 ]; then
  say "check only, nothing will be installed:"
  if check_tools; then say "all present."; exit 0
  else say "some missing — run without --check to install."; exit 1; fi
fi

# --- install (sudo shown, never silent) ----------------------------------
SUDO=""; [ "$(id -u)" -ne 0 ] && SUDO="sudo"
run() { say "+ $*"; "$@"; }
case "$PM" in
  apt)    run $SUDO apt-get update && run $SUDO apt-get install -y --no-install-recommends $PKGS ;;
  dnf)    run $SUDO dnf install -y $PKGS ;;
  pacman) run $SUDO pacman -Sy --needed --noconfirm $PKGS ;;
  zypper) run $SUDO zypper --non-interactive install $PKGS ;;
esac || die "package install failed; the command above is the one to debug."
say "installed. verifying:"
check_tools || die "install finished but check still reports missing items (see above)."
say "done. Next: scripts/build-studio.sh"
