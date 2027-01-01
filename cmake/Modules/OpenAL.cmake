# Audio backend selection + system OpenAL Soft discovery (Phase 15/16).
#
# Decision (docs/linux-dependencies.md): OpenAL Soft from the distro is
# the default Linux audio backend; FMOD is only an optional,
# user-supplied proprietary alternative (no Linux binary ships in this
# repo and the code pins FMOD 0x00010702); SDL_mixer was rejected for
# positional audio / DSP reasons. This module only finds and exposes
# the library; the backend itself lives in App/util/Linux/, and since
# wave 7 it decodes assets through system libsndfile (SndFile.cmake,
# App/util/Linux/AudioDecode.{h,cpp}, docs/linux-audio.md) -- OpenAL
# alone plays PCM and decodes nothing.
#
# Naming note: this file is OpenAL.cmake, included with
# include(OpenAL) like the other cmake/Modules/<dep>.cmake wrappers.
# find_package(OpenAL) below still resolves to CMake's builtin
# FindOpenAL.cmake (or an OpenAL config package), because find_package
# searches CMAKE_MODULE_PATH for Find<name>.cmake, not <name>.cmake.
#
# Outputs, mirroring the SDL2.cmake convention:
#   RBX_AUDIO_BACKEND          cache string: openal (Linux default),
#                              fmod (non-Linux default / user-supplied
#                              SDK on Linux), none (Linux, no audio)
#   RBX_OPENAL_LINK_LIBRARIES  link list for the root roblox target
#                              (empty unless backend is openal)
#   RBX_OPENAL_INCLUDE_DIRS    include dirs (also added globally)
#   RBX_AUDIO_OPENAL           ON when the OpenAL backend is selected
#
# Non-Linux platforms: no-op apart from recording the historical FMOD
# default. Nothing is searched, no include/link state changes, so the
# Windows/Android/macOS builds configure exactly as before.

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  if(NOT DEFINED RBX_AUDIO_BACKEND)
    set(RBX_AUDIO_BACKEND "fmod" CACHE STRING
      "Audio backend: openal, fmod or none")
  endif()
  set(RBX_OPENAL_LINK_LIBRARIES "")
  set(RBX_OPENAL_INCLUDE_DIRS "")
  set(RBX_AUDIO_OPENAL OFF)
  return()
endif()

# Linux default is OpenAL Soft. A user may explicitly pick the
# proprietary FMOD backend with their own SDK, or none for a silent
# build; both are deliberate choices, never a silent fallback when
# OpenAL is merely missing (that is a configure error below, so a
# missing distro package is not mistaken for "audio works").
set(RBX_AUDIO_BACKEND "openal" CACHE STRING
  "Audio backend: openal (default on Linux), fmod (user-supplied SDK), none")
set_property(CACHE RBX_AUDIO_BACKEND PROPERTY STRINGS openal fmod none)
string(TOLOWER "${RBX_AUDIO_BACKEND}" _rbx_audio_backend)

set(RBX_OPENAL_LINK_LIBRARIES "")
set(RBX_OPENAL_INCLUDE_DIRS "")
set(RBX_AUDIO_OPENAL OFF)

if(_rbx_audio_backend STREQUAL "none")
  message(STATUS
    "Audio backend: none (RBX_AUDIO_BACKEND=none); "
    "SoundService will have no Linux backend")
  return()
endif()

if(_rbx_audio_backend STREQUAL "fmod")
  # Optional proprietary path, per docs/linux-dependencies.md: the SDK
  # is account-gated and cannot be a CI/package dependency, and this
  # repo ships no Linux FMOD binary. Selecting it without pointing at
  # a user-supplied SDK is a hard error rather than a silent no-audio
  # build. Even with an SDK path, the 1.07.02 pin in
  # App/util/SoundBackendFmod.cpp (moved out of the public
  # SoundService.h in Phase 16) means a current FMOD 2.x SDK does
  # not compile against this code yet; that port is not done, so say
  # so instead of pretending the backend is wired.
  if(NOT RBX_FMOD_SDK_PATH)
    message(FATAL_ERROR
      "RBX_AUDIO_BACKEND=fmod on Linux requires -DRBX_FMOD_SDK_PATH=<dir> "
      "pointing at a user-supplied FMOD Linux SDK; no Linux FMOD binary "
      "ships in this repo (see docs/linux-dependencies.md). "
      "The default Linux backend is OpenAL Soft: "
      "-DRBX_AUDIO_BACKEND=openal with libopenal-dev / openal / "
      "openal-soft-devel installed.")
  endif()
  message(FATAL_ERROR
    "RBX_AUDIO_BACKEND=fmod with RBX_FMOD_SDK_PATH=${RBX_FMOD_SDK_PATH} "
    "is not wired yet: the code pins FMOD 0x00010702 "
    "(App/util/SoundBackendFmod.cpp; FMOD left the public "
    "SoundService.h header in wave 5) and no FMOD 2.x port exists. "
    "Use -DRBX_AUDIO_BACKEND=openal (default) or =none.")
endif()

if(NOT _rbx_audio_backend STREQUAL "openal")
  message(FATAL_ERROR
    "Unknown RBX_AUDIO_BACKEND='${RBX_AUDIO_BACKEND}': "
    "expected openal, fmod or none.")
endif()

# --- OpenAL Soft from the system -------------------------------------
# QUIET, not REQUIRED, same reasoning as SDL2.cmake: a config package,
# CMake's builtin FindOpenAL, or a bare pkg-config install (openal.pc)
# must each be enough on their own; fail only when none yields OpenAL.
find_package(OpenAL QUIET)

set(_rbx_openal_include_dirs ${OPENAL_INCLUDE_DIR} ${OPENAL_INCLUDE_DIRS})

if(NOT _rbx_openal_include_dirs AND TARGET OpenAL::OpenAL)
  # Imported-target-only package: recover the include path from the
  # target interface for the legacy include_directories() below.
  get_target_property(_rbx_openal_interface_includes
    OpenAL::OpenAL INTERFACE_INCLUDE_DIRECTORIES)
  if(_rbx_openal_interface_includes)
    foreach(_rbx_openal_dir ${_rbx_openal_interface_includes})
      # Skip generator expressions; include_directories() cannot
      # evaluate them.
      if(NOT _rbx_openal_dir MATCHES "\\$<")
        list(APPEND _rbx_openal_include_dirs "${_rbx_openal_dir}")
      endif()
    endforeach()
  endif()
endif()

if(NOT _rbx_openal_include_dirs AND NOT TARGET OpenAL::OpenAL
   AND NOT OPENAL_LIBRARY)
  # Last resort: pkg-config (openal.pc, shipped by OpenAL Soft).
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(RBX_OPENAL_PC QUIET openal)
    if(RBX_OPENAL_PC_FOUND)
      list(APPEND _rbx_openal_include_dirs ${RBX_OPENAL_PC_INCLUDE_DIRS})
    endif()
  endif()
endif()

if(NOT TARGET OpenAL::OpenAL AND NOT OPENAL_LIBRARY
   AND NOT RBX_OPENAL_PC_FOUND)
  message(FATAL_ERROR
    "OpenAL Soft not found: no OpenAL CMake package and no openal "
    "pkg-config module. It is the default Linux audio backend "
    "(docs/linux-dependencies.md); install the system development "
    "package (libopenal-dev / openal / openal-soft-devel), or "
    "configure with -DRBX_AUDIO_BACKEND=none for a silent build.")
endif()

if(_rbx_openal_include_dirs)
  list(REMOVE_DUPLICATES _rbx_openal_include_dirs)
  include_directories(${_rbx_openal_include_dirs})
endif()
set(RBX_OPENAL_INCLUDE_DIRS ${_rbx_openal_include_dirs})

if(TARGET OpenAL::OpenAL)
  set(RBX_OPENAL_LINK_LIBRARIES OpenAL::OpenAL)
elseif(OPENAL_LIBRARY)
  set(RBX_OPENAL_LINK_LIBRARIES ${OPENAL_LIBRARY})
elseif(RBX_OPENAL_PC_FOUND)
  # pkg-config fallback: bare library names need their search dirs.
  if(RBX_OPENAL_PC_LIBRARY_DIRS)
    link_directories(${RBX_OPENAL_PC_LIBRARY_DIRS})
  endif()
  set(RBX_OPENAL_LINK_LIBRARIES ${RBX_OPENAL_PC_LIBRARIES})
endif()

set(RBX_AUDIO_OPENAL ON)
add_definitions(-DRBX_AUDIO_OPENAL)
message(STATUS
  "Audio backend: OpenAL Soft (system), link: ${RBX_OPENAL_LINK_LIBRARIES}")
