#!/usr/bin/env bash
# R2K16 bootstrap — macOS (performance primary; Xcode is the native path).
# Installs Xcode Command Line Tools + Homebrew dependencies equivalent
# to the Linux system set. Idempotent. --check only reports.
# NOTE: the canonical macOS build today is the Xcode project; the CMake
# path is being brought up on linux-main. This script prepares both.
set -u
CHECK=0; [ "${1:-}" = "--check" ] && CHECK=1
say() { printf '%s\n' "$*"; }
die() { printf 'bootstrap-macos: %s\n' "$*" >&2; exit 1; }
[ "$(uname -s)" = "Darwin" ] || die "this script is for macOS; on Linux use scripts/bootstrap-linux.sh"

PKGS="cmake ninja pkg-config boost openssl@3 curl sdl2 zlib tbb openal-soft libpng freetype fontconfig"

check_all() {
  miss=0
  if xcode-select -p >/dev/null 2>&1; then say "  ok      Xcode CLT $(xcode-select -p)"
  else say "  MISSING Xcode Command Line Tools"; miss=1; fi
  for t in clang clang++ cmake ninja pkg-config git brew; do
    if command -v "$t" >/dev/null 2>&1; then say "  ok      $t"
    else say "  MISSING $t"; miss=1; fi
  done
  if command -v brew >/dev/null 2>&1; then
    for p in $PKGS; do
      brew list --versions "$p" >/dev/null 2>&1 && say "  ok      brew $p" || { say "  MISSING brew $p"; miss=1; }
    done
  fi
  return $miss
}
if [ "$CHECK" = 1 ]; then
  say "check only, nothing will be installed:"
  check_all && say "all present." || say "some missing — run without --check to install."
  exit 0
fi

if ! xcode-select -p >/dev/null 2>&1; then
  say "+ xcode-select --install  (a GUI dialog will open; finish it, then re-run this script)"
  xcode-select --install || true
  die "Xcode CLT install started; re-run after it finishes."
fi
command -v brew >/dev/null 2>&1 || die "Homebrew not found. Install it from https://brew.sh then re-run (this script does not pipe remote installers into a shell)."
say "+ brew install $PKGS"
# shellcheck disable=SC2086
brew install $PKGS || die "brew install failed; debug the command above."
say "installed. verifying:"
check_all || die "install finished but check still reports missing items."
say "done. Next: scripts/build-studio.sh"
