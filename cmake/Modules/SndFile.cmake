# System libsndfile discovery for audio decoding (Phases 15/16).
#
# Decision (docs/linux-audio-decode.md): OpenAL Soft plays PCM and does
# not decode files, so the Linux backend needs one decoder dependency.
# The format inventory decided it: content/sounds/ ships 97 MP3 files
# and content/music/ 2 WAV files, and App/util/Sound.cpp loads user
# audio by ContentId with no extension whitelist (ogg/mp3 named in its
# own comment), from a filename for large files and from memory for
# everything else. System libsndfile covers that set in one distro
# package; vendored single-file decoders, SDL_mixer-as-decoder, FFmpeg
# and mpg123+vorbisfile were rejected in that document.
#
# Version floor: MP3 support only exists in libsndfile >= 1.1.0, and
# MP3 is 97 of the 99 shipped sounds, so an older libsndfile is a
# configure error here, not a build that fails on every stock sound at
# runtime. Even >= 1.1.0 can be built without MP3 (build-time mpg123
# option); that case is probed at runtime by
# AudioDecode::libsndfileSupportsMp3() and reported per file.
#
# Live caller (wave 7): OpenALBackend::Buffer::decodeFile()/
# decodeMemory() call AudioDecode on every asset load, so this
# dependency is on the audible path, not a nucleus waiting for
# wiring; createStreamFromFile decodes whole-file under the
# 256 MiB PCM cap (no streaming pump yet). See docs/linux-audio.md.
#
# Naming note, same as OpenAL.cmake: this file is SndFile.cmake,
# included with include(SndFile) like the other cmake/Modules/<dep>.cmake
# wrappers. find_package(SndFile) below resolves to libsndfile's own
# SndFileConfig.cmake (shipped since 1.1), because find_package searches
# CMAKE_MODULE_PATH for Find<name>.cmake, not <name>.cmake.
#
# Outputs, mirroring the OpenAL.cmake/SDL2.cmake convention:
#   RBX_SNDFILE_LINK_LIBRARIES  link list for the root roblox target
#                               (empty unless decoding is enabled)
#   RBX_SNDFILE_INCLUDE_DIRS    include dirs (also added globally)
#   RBX_SNDFILE_VERSION         version as found, "" if undetermined
#   RBX_AUDIO_DECODE_SNDFILE    ON when the decoder is enabled, plus
#                               -DRBX_AUDIO_DECODE_SNDFILE
#
# Include order: include(OpenAL) first, then include(SndFile). When the
# OpenAL backend is not selected (RBX_AUDIO_BACKEND=none/fmod) there is
# nothing to decode for, so this module searches for nothing and leaves
# the outputs empty -- a silent (or FMOD-decoding) build must not gain
# a decoder dependency it never calls. Non-Linux platforms: no-op,
# nothing searched, FMOD keeps decoding exactly as before.

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(RBX_SNDFILE_LINK_LIBRARIES "")
  set(RBX_SNDFILE_INCLUDE_DIRS "")
  set(RBX_SNDFILE_VERSION "")
  set(RBX_AUDIO_DECODE_SNDFILE OFF)
  return()
endif()

set(RBX_SNDFILE_LINK_LIBRARIES "")
set(RBX_SNDFILE_INCLUDE_DIRS "")
set(RBX_SNDFILE_VERSION "")
set(RBX_AUDIO_DECODE_SNDFILE OFF)

if(DEFINED RBX_AUDIO_OPENAL AND NOT RBX_AUDIO_OPENAL)
  message(STATUS
    "Audio decoding: disabled (OpenAL backend not selected); "
    "libsndfile not searched")
  return()
endif()

# --- libsndfile from the system --------------------------------------
# QUIET, not REQUIRED, same reasoning as OpenAL.cmake/SDL2.cmake: the
# libsndfile CMake config package, a bare pkg-config install
# (sndfile.pc), or a plain header+library install must each be enough
# on their own; fail only when none yields libsndfile.
find_package(SndFile QUIET)

set(_rbx_sndfile_include_dirs ${SndFile_INCLUDE_DIRS} ${SNDFILE_INCLUDE_DIRS})
set(_rbx_sndfile_version "${SndFile_VERSION}")
if(NOT _rbx_sndfile_version)
  set(_rbx_sndfile_version "${SNDFILE_VERSION}")
endif()

if(NOT _rbx_sndfile_include_dirs AND TARGET SndFile::sndfile)
  # Imported-target-only package: recover the include path from the
  # target interface for the legacy include_directories() below.
  get_target_property(_rbx_sndfile_interface_includes
    SndFile::sndfile INTERFACE_INCLUDE_DIRECTORIES)
  if(_rbx_sndfile_interface_includes)
    foreach(_rbx_sndfile_dir ${_rbx_sndfile_interface_includes})
      # Skip generator expressions; include_directories() cannot
      # evaluate them.
      if(NOT _rbx_sndfile_dir MATCHES "\\$<")
        list(APPEND _rbx_sndfile_include_dirs "${_rbx_sndfile_dir}")
      endif()
    endforeach()
  endif()
endif()

if(NOT TARGET SndFile::sndfile AND NOT SNDFILE_LIBRARY)
  # pkg-config fallback (sndfile.pc, shipped by libsndfile). This also
  # yields a version for the floor check below on installs whose CMake
  # config package is absent.
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(RBX_SNDFILE_PC QUIET sndfile)
    if(RBX_SNDFILE_PC_FOUND)
      list(APPEND _rbx_sndfile_include_dirs ${RBX_SNDFILE_PC_INCLUDE_DIRS})
      if(NOT _rbx_sndfile_version)
        set(_rbx_sndfile_version "${RBX_SNDFILE_PC_VERSION}")
      endif()
    endif()
  endif()
endif()

if(NOT TARGET SndFile::sndfile AND NOT SNDFILE_LIBRARY
   AND NOT RBX_SNDFILE_PC_FOUND)
  # Last resort: plain header + library search (no config package, no
  # pkg-config). No version is available this way; the floor check
  # below warns instead of guessing.
  find_path(RBX_SNDFILE_INCLUDE_DIR sndfile.h)
  find_library(RBX_SNDFILE_LIBRARY NAMES sndfile)
  if(RBX_SNDFILE_INCLUDE_DIR AND RBX_SNDFILE_LIBRARY)
    list(APPEND _rbx_sndfile_include_dirs ${RBX_SNDFILE_INCLUDE_DIR})
  endif()
endif()

if(NOT TARGET SndFile::sndfile AND NOT SNDFILE_LIBRARY
   AND NOT RBX_SNDFILE_PC_FOUND AND NOT RBX_SNDFILE_LIBRARY)
  message(FATAL_ERROR
    "libsndfile not found: no SndFile CMake package, no sndfile "
    "pkg-config module and no sndfile.h/libsndfile in the search path. "
    "It is the Linux audio decoder for the OpenAL backend "
    "(docs/linux-audio-decode.md); install the system development "
    "package, version 1.1.0 or newer (libsndfile1-dev / libsndfile / "
    "libsndfile-devel), or configure with -DRBX_AUDIO_BACKEND=none "
    "for a silent build.")
endif()

# MP3 floor (see header comment). Only enforce what we can see: a
# version we could not determine warns, and the runtime probe in
# AudioDecode reports the truth per file instead of configure guessing.
if(_rbx_sndfile_version)
  if(_rbx_sndfile_version VERSION_LESS "1.1.0")
    message(FATAL_ERROR
      "libsndfile ${_rbx_sndfile_version} is too old: MP3 decoding "
      "requires libsndfile >= 1.1.0, and 97 of the 99 shipped sounds "
      "in content/ are MP3 (docs/linux-audio-decode.md). Install a "
      "newer system libsndfile (libsndfile1-dev / libsndfile / "
      "libsndfile-devel), or configure with -DRBX_AUDIO_BACKEND=none "
      "for a silent build.")
  endif()
else()
  message(WARNING
    "libsndfile version could not be determined at configure time; "
    "MP3 decoding requires >= 1.1.0 built with MP3 support "
    "(docs/linux-audio-decode.md). AudioDecode::libsndfileSupportsMp3() "
    "probes the linked library at runtime and MP3 files will fail with "
    "a clear error if this build cannot decode them.")
endif()

if(_rbx_sndfile_include_dirs)
  list(REMOVE_DUPLICATES _rbx_sndfile_include_dirs)
  include_directories(${_rbx_sndfile_include_dirs})
endif()
set(RBX_SNDFILE_INCLUDE_DIRS ${_rbx_sndfile_include_dirs})
set(RBX_SNDFILE_VERSION "${_rbx_sndfile_version}")

if(TARGET SndFile::sndfile)
  set(RBX_SNDFILE_LINK_LIBRARIES SndFile::sndfile)
elseif(SNDFILE_LIBRARY)
  set(RBX_SNDFILE_LINK_LIBRARIES ${SNDFILE_LIBRARY})
elseif(RBX_SNDFILE_PC_FOUND)
  # pkg-config fallback: bare library names need their search dirs.
  if(RBX_SNDFILE_PC_LIBRARY_DIRS)
    link_directories(${RBX_SNDFILE_PC_LIBRARY_DIRS})
  endif()
  set(RBX_SNDFILE_LINK_LIBRARIES ${RBX_SNDFILE_PC_LIBRARIES})
else()
  set(RBX_SNDFILE_LINK_LIBRARIES ${RBX_SNDFILE_LIBRARY})
endif()

set(RBX_AUDIO_DECODE_SNDFILE ON)
add_definitions(-DRBX_AUDIO_DECODE_SNDFILE)
message(STATUS
  "Audio decoding: libsndfile (system) ${_rbx_sndfile_version}, "
  "link: ${RBX_SNDFILE_LINK_LIBRARIES}")
