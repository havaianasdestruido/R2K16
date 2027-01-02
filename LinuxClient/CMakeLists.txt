# Phase 50 LinuxClient shell target for desktop Linux.
#
# What the target is today: the honest outer layer only --
# argument parsing, the first-run crash-reporting consent prompt
# (Phase 58) and local crash-reporter installation, then a loud
# not-implemented exit (docs/linux-client.md). No SDL window, main
# loop, DataModel or place loading yet; the Phase 50 gate (empty
# baseplate opens and renders) is not met and this file does not
# pretend otherwise. SDL2 is therefore deliberately not linked yet:
# it joins with the window step that actually calls it.
#
# Guards mirror RobloxStudio/CMakeLists.txt:
#   - Non-Linux: returns immediately. Windows/macOS keep
#     WindowsClient and their IDE projects byte-identical; Android
#     never sees this directory.
#   - Linux with RBX_BUILD_LINUX_CLIENT=OFF (the default): returns
#     after declaring the option, so existing Linux configures are
#     unchanged until someone opts in. The client is deprioritised
#     behind Studio, so it must not tax every configure.
#   - Linux with RBX_BUILD_LINUX_CLIENT=ON: builds the RobloxPlayer
#     executable from main.cpp + ShellOptions.cpp +
#     CrashConsentPrompt.cpp, linking the roblox shared library for
#     the exported Phase 58 helper (ClientShared/Linux/
#     ClientCrashReporterLinux.h, default visibility for exactly
#     this link). The helper's Base dependencies already ride that
#     library; no new link input is added here.
#
# Wiring: the root CMakeLists.txt declares RBX_BUILD_LINUX_CLIENT
# (OFF by default) and, when it is ON, add_subdirectory()s this
# directory after the roblox target -- on desktop Linux only; ON
# anywhere else is a root-level configure error, so the non-Linux
# return below is only reached by a standalone configure of this
# directory. Standalone configure (cmake -S LinuxClient) works for
# guard/syntax checking, but without the root build's roblox target
# the executable cannot link the crash helper, which is warned
# about instead of faked with a local copy of the helper.

if(CMAKE_SYSTEM_NAME AND NOT RBX_LINUX AND
   NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  return()
endif()

if(NOT CMAKE_PROJECT_NAME)
  cmake_minimum_required(VERSION 3.12)
  project(LinuxClient C CXX)
  set(CMAKE_CXX_STANDARD 11)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    return()
  endif()
endif()

option(RBX_BUILD_LINUX_CLIENT
  "Build the RobloxPlayer Linux client shell (Phase 50, incomplete: argument parsing, crash-reporting consent prompt and local reporter only; see docs/linux-client.md)"
  OFF)

if(NOT RBX_BUILD_LINUX_CLIENT)
  return()
endif()

add_executable(LinuxClient
  main.cpp
  ShellOptions.cpp
  ShellOptions.h
  CrashConsentPrompt.cpp
  CrashConsentPrompt.h)

# Binary name matches the RobloxPlayer app identity the crash
# helper already uses for its XDG directories.
set_target_properties(LinuxClient PROPERTIES
  OUTPUT_NAME RobloxPlayer
  CXX_STANDARD 11
  CXX_STANDARD_REQUIRED ON)

# ClientCrashReporterLinux.h lives with the helper in ClientShared;
# it needs only <string> itself, so no Base include path is added.
target_include_directories(LinuxClient PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../ClientShared/Linux)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(LinuxClient PRIVATE -Wall -Wextra)
endif()

if(TARGET roblox)
  target_link_libraries(LinuxClient PRIVATE roblox)
else()
  message(WARNING
    "LinuxClient: no roblox target in this configure, so the "
    "RobloxPlayer executable cannot link the Phase 58 crash "
    "helper (installClientCrashReporter and friends). Configure "
    "from the repository root with -DRBX_BUILD_LINUX_CLIENT=ON "
    "for a linkable shell; this standalone configure only checks "
    "the guards and sources.")
endif()
