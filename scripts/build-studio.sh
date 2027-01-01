#!/usr/bin/env bash
# R2K16 build — Studio + shared core only (Studio is the heart; game
# clients are deprioritized, see PHASES.md). Linux/macOS.
# Configure + build, full log to a file, fail loudly with the first cause.
#   scripts/build-studio.sh [--check|--dry-run] [extra cmake args...]
# --check only verifies the toolchain, builds nothing.
# --dry-run prints the exact configure/build commands, runs nothing
# (the testable contract for what this script would do).
# Extra args pass to cmake configure AFTER the defaults below, so a
# later -D wins: e.g. -DRBX_STUDIO_RIBBON=qtitan
# -DRBX_STUDIO_QTITANRIBBON_LIBRARY=/path/to/lib.a for the opt-in
# QTitanRibbon backend (docs/linux-ribbon.md), or
# -DRBX_BUILD_STUDIO=OFF for a core-only configure.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OS="$(uname -s)"
# Not a CMake preset name: CMakePresets.json ships linux-debug /
# linux-release / linux-asan (Unix Makefiles, core only, Phase 3).
# This script configures explicitly with Ninja, so it names its own
# build dir instead of borrowing a preset name it does not use.
case "$OS" in
  Linux)  BUILD_NAME=linux-studio ;;
  Darwin) BUILD_NAME=macos-core ;;
  *) echo "build-studio: unsupported OS $OS (Windows: scripts\\build-studio.ps1)" >&2; exit 1 ;;
esac
BUILD="$ROOT/build/$BUILD_NAME"
LOG="$ROOT/build/build-studio-$BUILD_NAME.log"

# Studio defaults, Linux only: the root CMakeLists.txt rejects
# RBX_BUILD_STUDIO=ON off desktop Linux (Windows/macOS build Studio
# from RobloxStudio.vcxproj/.xcodeproj), so Darwin must not pass it.
# Qt 6 + native ribbon are the Phase 70 decisions (system browser for
# web views, native toolbar by default, QTitanRibbon opt-in); the
# CMake defaults (QT_MAJOR=4) stay untouched for other configures.
STUDIO_ARGS=()
if [ "$OS" = Linux ]; then
  STUDIO_ARGS=(-DRBX_BUILD_STUDIO=ON -DRBX_STUDIO_QT_MAJOR=6
               -DRBX_STUDIO_RIBBON=native)
fi

qt6_config() {
  local d
  for d in /usr/lib/*/cmake/Qt6 /usr/lib64/cmake/Qt6 /usr/lib/cmake/Qt6 \
           /usr/local/lib/cmake/Qt6 /usr/local/lib64/cmake/Qt6; do
    [ -f "$d/Qt6Config.cmake" ] && { printf '%s\n' "$d/Qt6Config.cmake"; return 0; }
  done
  return 1
}

if [ "${1:-}" = "--check" ]; then
  miss=0
  for t in cmake ninja git; do command -v "$t" >/dev/null 2>&1 && echo "  ok      $t" || { echo "  MISSING $t"; miss=1; }; done
  if [ "$OS" = Linux ]; then
    command -v gcc >/dev/null 2>&1 && echo "  ok      gcc" || { echo "  MISSING gcc — run scripts/bootstrap-linux.sh"; miss=1; }
    if cfg="$(qt6_config)"; then echo "  ok      Qt6 CMake config ($cfg)"
    else echo "  MISSING Qt6 CMake config — run scripts/bootstrap-linux.sh (Studio needs system Qt >= 6.2)"; miss=1; fi
  fi
  [ "$OS" = Darwin ] && { command -v clang >/dev/null 2>&1 && echo "  ok      clang" || { echo "  MISSING clang — run scripts/bootstrap-macos.sh"; miss=1; }; }
  exit $miss
fi

DRY=0
if [ "${1:-}" = "--dry-run" ]; then DRY=1; shift; fi

CONFIGURE=(cmake -S "$ROOT" -B "$BUILD" -G Ninja
           -DCMAKE_BUILD_TYPE=RelWithDebInfo
           ${STUDIO_ARGS[@]+"${STUDIO_ARGS[@]}"} "$@")
# The CMake target is RobloxStudio (RobloxStudio/CMakeLists.txt,
# add_executable(RobloxStudio ...)); no candidate guessing. On macOS
# there is no CMake Studio target yet, so the default target (shared
# core) is built and the log says so — never reported as Studio.
if [ "$OS" = Linux ]; then BUILD_CMD=(cmake --build "$BUILD" --target RobloxStudio --parallel)
else BUILD_CMD=(cmake --build "$BUILD" --parallel); fi

if [ "$DRY" = 1 ]; then
  printf 'configure:'; printf ' %q' "${CONFIGURE[@]}"; printf '\n'
  printf 'build:'; printf ' %q' "${BUILD_CMD[@]}"; printf '\n'
  exit 0
fi

mkdir -p "$ROOT/build"
echo "build dir: $BUILD  log: $LOG"
{
  echo "== configure =="
  printf '+'; printf ' %q' "${CONFIGURE[@]}"; printf '\n'
  "${CONFIGURE[@]}" || exit $?
  if [ "$OS" = Linux ]; then
    echo "== build Studio (target RobloxStudio) =="
    # Fail loudly instead of silently building something else: with
    # RBX_BUILD_STUDIO=ON the target must exist after configure.
    if ! cmake --build "$BUILD" --target help 2>/dev/null | grep -qw RobloxStudio; then
      echo "configure succeeded but no RobloxStudio target exists." >&2
      echo "RBX_BUILD_STUDIO/QT_MAJOR/RIBBON wiring regressed; see $LOG." >&2
      exit 1
    fi
  else
    echo "== build shared core (no CMake Studio target on macOS yet; Studio is RobloxStudio.xcodeproj) =="
  fi
  "${BUILD_CMD[@]}" || exit $?
  echo "BUILD OK ($BUILD_NAME)"
} 2>&1 | tee "$LOG"
rc=${PIPESTATUS[0]}
if [ "$rc" -ne 0 ]; then
  echo "BUILD FAILED (rc=$rc). First error:" >&2
  grep -m1 -E "error:|CMake Error|FAILED:" "$LOG" >&2 || tail -5 "$LOG" >&2
  echo "full log: $LOG" >&2
  exit "$rc"
fi
echo "done. log: $LOG"
