# Native Linux toolchain (Phase 3; PHASES.md, docs/linux-presets.md).
#
# GCC first, stability first (Pato, 2026-12-31): the Linux port is
# built with GCC until the PHASES 0-100 plan is done; Clang gets its
# own follow-up plan (CLANG-PHASES.md) after that. This file therefore
# defaults to gcc/g++ and does not silently pick whatever compiler
# CMake would have found first. CC/CXX in the environment still win,
# so a deliberate compiler experiment does not need to edit this file.
#
# This is a NATIVE toolchain, not a cross one: it only names the
# system and the compilers. It deliberately sets no sysroot and no
# CMAKE_FIND_ROOT_PATH modes, because dependencies come from the
# distro (system Boost/OpenSSL/curl/SDL2/OpenAL/libsndfile, see
# cmake/Modules/*.cmake) and find_package/pkg-config must keep
# searching the host exactly as a plain configure does. Inventing a
# sysroot here would break that for zero benefit.
#
# Guard: refuse non-Linux hosts loudly instead of configuring a
# "Linux" build on Windows/macOS, whose builds must keep working
# exactly as before (PHASES.md rules of the road). The presets that
# reference this file are also conditioned on a Linux host, so this
# check is the second line of defence for direct
# -DCMAKE_TOOLCHAIN_FILE= use.

if(NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
  message(FATAL_ERROR
    "cmake/Toolchains/linux.cmake is for native Linux builds only; "
    "host is '${CMAKE_HOST_SYSTEM_NAME}'. Windows and macOS keep "
    "their existing build paths (see PHASES.md).")
endif()

set(CMAKE_SYSTEM_NAME "Linux")
set(CMAKE_SYSTEM_PROCESSOR "${CMAKE_HOST_SYSTEM_PROCESSOR}")

if(DEFINED ENV{CC} AND NOT "$ENV{CC}" STREQUAL "")
  set(CMAKE_C_COMPILER "$ENV{CC}")
else()
  set(CMAKE_C_COMPILER "gcc")
endif()

if(DEFINED ENV{CXX} AND NOT "$ENV{CXX}" STREQUAL "")
  set(CMAKE_CXX_COMPILER "$ENV{CXX}")
else()
  set(CMAKE_CXX_COMPILER "g++")
endif()

# The root project() enables ASM as well; keep it on the same GCC
# driver as C instead of letting CMake guess a different assembler.
set(CMAKE_ASM_COMPILER "${CMAKE_C_COMPILER}")
