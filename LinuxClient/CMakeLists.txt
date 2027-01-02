# Phase 50 LinuxClient shell target for desktop Linux.
#
# What the target is today: the honest outer layer only --
# argument parsing, the first-run crash-reporting consent prompt
# (Phase 58), the Phase 26 signal policy (SignalShutdown.h:
# SIGPIPE ignored, SIGINT/SIGTERM graceful via signalfd), local
# crash-reporter installation, then a loud
# not-implemented exit -- plus, behind a second opt-in, a minimal
# SDL2 diagnostic window (docs/linux-client.md). No DataModel,
# place loading or engine rendering yet; the Phase 50 gate (empty
# baseplate opens and renders) is not met and this file does not
# pretend otherwise.
#
# The window opt-in: RBX_LINUX_CLIENT_SDL_WINDOW is OFF by
# default, so a plain RBX_BUILD_LINUX_CLIENT=ON build gains no
# SDL2 dependency and --window exits 3 saying the window is not
# compiled in (SdlWindow.cpp stub). ON requires SDL2 development
# files -- find_package(SDL2 REQUIRED), a loud configure error
# when they are missing rather than a silently windowless build
# -- defines RBX_LINUX_CLIENT_HAVE_SDL2 for this target only
# (ShellOptions.cpp's capability text and SdlWindow.cpp key off
# it) and links SDL2 to this target only. Nothing else in the
# tree sees the define or the dependency.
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
#     CrashConsentPrompt.cpp + SignalShutdown.cpp + SdlWindow.cpp
#     (stub unless RBX_LINUX_CLIENT_SDL_WINDOW=ON, above), linking
#     the roblox shared library for the exported Phase 58 helper
#     (ClientShared/Linux/ClientCrashReporterLinux.h) and the
#     Phase 26 signal policy (Base/include/rbx/Linux/
#     SignalPolicyLinux.h), both default-visibility for exactly
#     this link. Their Base dependencies already ride that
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

# Declared only after the client opt-in above, so a default
# configure (client OFF) does not even gain this cache entry.
option(RBX_LINUX_CLIENT_SDL_WINDOW
  "Compile the minimal SDL2 diagnostic window into RobloxPlayer (Phase 50: --window opens/pumps/closes, still no DataModel, place loading or rendering; requires SDL2 development files; see docs/linux-client.md)"
  OFF)

add_executable(LinuxClient
  main.cpp
  ShellOptions.cpp
  ShellOptions.h
  CrashConsentPrompt.cpp
  CrashConsentPrompt.h
  SignalShutdown.cpp
  SignalShutdown.h
  SdlWindow.cpp
  SdlWindow.h)

# Binary name matches the RobloxPlayer app identity the crash
# helper already uses for its XDG directories.
set_target_properties(LinuxClient PROPERTIES
  OUTPUT_NAME RobloxPlayer
  CXX_STANDARD 11
  CXX_STANDARD_REQUIRED ON)

# ClientCrashReporterLinux.h lives with the helper in ClientShared;
# SignalPolicyLinux.h (included by SignalShutdown.cpp) lives in
# Base/include. Both headers are self-contained, so these two
# include paths are the whole addition; no Base sources compile
# into this target, the policy symbols ride the roblox library.
target_include_directories(LinuxClient PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../ClientShared/Linux
  ${CMAKE_CURRENT_SOURCE_DIR}/../Base/include)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(LinuxClient PRIVATE -Wall -Wextra)
endif()

if(RBX_LINUX_CLIENT_SDL_WINDOW)
  find_package(SDL2 REQUIRED)
  target_compile_definitions(LinuxClient PRIVATE
    RBX_LINUX_CLIENT_HAVE_SDL2=1)
  if(TARGET SDL2::SDL2)
    target_link_libraries(LinuxClient PRIVATE SDL2::SDL2)
  else()
    # Older FindSDL2 module shape (no imported target).
    target_include_directories(LinuxClient PRIVATE
      ${SDL2_INCLUDE_DIRS})
    target_link_libraries(LinuxClient PRIVATE ${SDL2_LIBRARIES})
  endif()
  message(STATUS
    "LinuxClient: SDL2 diagnostic window compiled in "
    "(--window; no DataModel/rendering yet)")
endif()

if(TARGET roblox)
  target_link_libraries(LinuxClient PRIVATE roblox)
else()
  message(WARNING
    "LinuxClient: no roblox target in this configure, so the "
    "RobloxPlayer executable cannot link the Phase 58 crash "
    "helper and the Phase 26 signal policy. Configure "
    "from the repository root with -DRBX_BUILD_LINUX_CLIENT=ON "
    "for a linkable shell; this standalone configure only checks "
    "the guards and sources.")
endif()
