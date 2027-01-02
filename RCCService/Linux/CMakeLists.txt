# Phase 67 Linux RCCService shutdown component (signal policy).
#
# What this target is today: RccShutdownLinux.{h,cpp} only -- the
# RCC adoption of the Phase 26 signal policy (SIGPIPE ignored,
# SIGINT/SIGTERM graceful via signalfd, second signal forces a
# hung drain; see RccShutdownLinux.h for the daemon contract and
# docs/linux-signals.md). What it is not: a daemon. There is no
# Linux RCC executable, job loop, soap service or systemd unit
# yet, and this file does not pretend otherwise; the Phase 67
# gate (RCC renders a thumbnail job headless) stays open.
#
# Guards mirror LinuxClient/CMakeLists.txt:
#   - Non-Linux: returns immediately. RCCService/RCCService.cpp
#     stays the Windows-service file it is, byte-identical, and
#     no other platform sees this directory.
#   - Linux with RBX_BUILD_LINUX_RCC_SHUTDOWN=OFF (the default):
#     returns after declaring the option, so existing Linux
#     configures are unchanged until someone opts in. RCC is
#     deprioritised behind Studio, so it must not tax every
#     configure.
#   - Linux with the option ON: builds the RccShutdownLinux
#     OBJECT library the Phase 67 daemon will link. It is an
#     OBJECT library, not an executable, precisely because no
#     daemon main() exists to link yet; a wait-for-SIGTERM
#     program calling itself RCC would be a fake.
#
# Wiring: nothing add_subdirectory()s this directory yet. Root
# wiring belongs with the Phase 67 daemon target (root
# CMakeLists.txt, after the roblox target, desktop Linux only).
# Standalone configure (cmake -S RCCService/Linux
# -DRBX_BUILD_LINUX_RCC_SHUTDOWN=ON) works for guard/syntax
# checking and compiles the component; the SignalPolicyLinux
# symbols it calls ride the roblox shared library in the real
# build (Base objects, default visibility), so no link input is
# declared here and none is faked with a local copy of the policy.

if(CMAKE_SYSTEM_NAME AND NOT RBX_LINUX AND
   NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  return()
endif()

if(NOT CMAKE_PROJECT_NAME)
  cmake_minimum_required(VERSION 3.12)
  project(RccShutdownLinux C CXX)
  set(CMAKE_CXX_STANDARD 11)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    return()
  endif()
endif()

option(RBX_BUILD_LINUX_RCC_SHUTDOWN
  "Build the Linux RCCService signal-shutdown component (Phase 67: SIGPIPE/SIGTERM policy for the future daemon, no daemon or job loop yet; see docs/linux-signals.md)"
  OFF)

if(NOT RBX_BUILD_LINUX_RCC_SHUTDOWN)
  return()
endif()

add_library(RccShutdownLinux OBJECT
  RccShutdownLinux.cpp
  RccShutdownLinux.h)

set_target_properties(RccShutdownLinux PROPERTIES
  CXX_STANDARD 11
  CXX_STANDARD_REQUIRED ON
  POSITION_INDEPENDENT_CODE ON)

# RccShutdownLinux.cpp includes rbx/Linux/SignalPolicyLinux.h
# from Base/include; the header is self-contained, so this
# include path is the whole addition.
target_include_directories(RccShutdownLinux PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../Base/include)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(RccShutdownLinux PRIVATE -Wall -Wextra)
endif()

message(STATUS
  "RCCService/Linux: signal-shutdown component only "
  "(no Linux RCC daemon yet, Phase 67 gate open)")
