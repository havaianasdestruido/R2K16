#!/usr/bin/env bash
# R2K16 build — Studio + shared core only (Studio is the heart; game
# clients are deprioritized, see PHASES.md). Linux/macOS.
# Configure + build with a per-platform preset, full log to a file,
# fail loudly with the first cause. Extra args pass to cmake configure.
#   scripts/build-studio.sh [--check] [extra cmake args...]
# --check only verifies the toolchain, builds nothing.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OS="$(uname -s)"
case "$OS" in
  Linux)  PRESET=linux-gcc;  BUILD="$ROOT/build/linux-gcc" ;;
  Darwin) PRESET=macos;      BUILD="$ROOT/build/macos" ;;
  *) echo "build-studio: unsupported OS $OS (Windows: scripts\\build-studio.ps1)" >&2; exit 1 ;;
esac
LOG="$ROOT/build/build-studio-$PRESET.log"
mkdir -p "$ROOT/build"

if [ "${1:-}" = "--check" ]; then
  miss=0
  for t in cmake ninja git; do command -v "$t" >/dev/null 2>&1 && echo "  ok      $t" || { echo "  MISSING $t"; miss=1; }; done
  [ "$OS" = Linux ] && { command -v gcc >/dev/null 2>&1 && echo "  ok      gcc" || { echo "  MISSING gcc — run scripts/bootstrap-linux.sh"; miss=1; }; }
  [ "$OS" = Darwin ] && { command -v clang >/dev/null 2>&1 && echo "  ok      clang" || { echo "  MISSING clang — run scripts/bootstrap-macos.sh"; miss=1; }; }
  exit $miss
fi

# Studio target name is not final while the CMake bring-up runs; try the
# known candidates and say clearly if none exists yet.
TARGETS="RobloxStudio Studio roblox-studio"
echo "preset: $PRESET  build dir: $BUILD  log: $LOG"
{
  echo "== configure ($PRESET) =="
  cmake -S "$ROOT" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo "$@" || exit $?
  echo "== build Studio/core =="
  for t in $TARGETS; do
    if cmake --build "$BUILD" --target help 2>/dev/null | grep -qw "$t"; then
      echo "target: $t"
      cmake --build "$BUILD" --target "$t" --parallel || exit $?
      echo "BUILD OK ($t)"
      exit 0
    fi
  done
  echo "no Studio target found yet (tried: $TARGETS)." >&2
  echo "The CMake Studio target is still being brought up; building the" >&2
  echo "default target instead so configure/compile errors surface:" >&2
  cmake --build "$BUILD" --parallel
} 2>&1 | tee "$LOG"
rc=${PIPESTATUS[0]}
if [ "$rc" -ne 0 ]; then
  echo "BUILD FAILED (rc=$rc). First error:" >&2
  grep -m1 -E "error:|CMake Error|FAILED:" "$LOG" >&2 || tail -5 "$LOG" >&2
  echo "full log: $LOG" >&2
  exit "$rc"
fi
echo "done. log: $LOG"
