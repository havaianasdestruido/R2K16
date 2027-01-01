# Crash reporting dependency (Phase 17).
#
# Desktop Linux: no Breakpad. The contrib copy below is the 2014
# Android build under $CONTRIB_PATH; there is no Linux build of it
# in the tree, bootstrap-linux.sh installs no system Breakpad
# package, and vendoring a fresh copy would break the
# system-libraries rule for a dependency whose job the phase
# explicitly allows a fallback for. Linux therefore uses the
# glibc backtrace reporter in Base/rbx/Linux/CrashReporterLinux.cpp
# (execinfo.h is in libc: nothing to find, nothing to link), and
# this module's Linux branch exists so the root file can include
# Breakpad unconditionally in its Linux block, get the configure
# report line, and aggregate RBX_CRASH_LINK_LIBRARIES like every
# other Phase 10-16 dependency -- without the contrib paths below
# ever being formed on Linux, where CONTRIB_PATH is normally empty
# and they would point at bogus absolute paths
# (/google-breakpad/20MAY2014) on the global include path.
# See docs/linux-crash-reporting.md.
#
# Outputs (Linux): RBX_CRASH_LINK_LIBRARIES, always empty today;
# it becomes the Breakpad client library list if a system Breakpad
# package is ever adopted. Non-Linux: outputs untouched, the
# Android contrib paths below are byte-identical to before.

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(RBX_CRASH_LINK_LIBRARIES "")
  message(STATUS
    "Crash reporting (Phase 17): glibc backtrace fallback, "
    "no Breakpad linked")
  return()
endif()

file(TO_CMAKE_PATH "${CONTRIB_PATH}/google-breakpad/20MAY2014" BREAKPAD_SRC_ROOT)
include_directories("${BREAKPAD_SRC_ROOT}/src")

if(ANDROID)
  include_directories("${BREAKPAD_SRC_ROOT}/src/common/android/include")
endif(ANDROID)

file(TO_CMAKE_PATH "${CONTRIB_PATH}/android/arm/google-breakpad/20MAY2014/lib" BREAKPAD_LIB_ROOT)
