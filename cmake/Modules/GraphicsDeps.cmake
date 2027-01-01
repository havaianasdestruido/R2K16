# System libpng / FreeType / Fontconfig discovery (Phase 13).
#
# Phase 13 (PHASES.md) wires zlib, libpng, FreeType and Fontconfig from
# the distro on Linux and excludes the vendored copies. zlib already
# landed in the root CMakeLists.txt (find_package(ZLIB) + ZLIB::ZLIB);
# the other three were installed by scripts/bootstrap-linux.sh but
# never searched for, so a configure could pass with them missing or
# mismatched and only fail later, obscurely, in the first consumer:
# GUI text measurement (Phase 36, FreeType + Fontconfig font lookup
# instead of hardcoded font paths) and the texture path (Phase 45,
# libpng). This module closes that gap the same way SDL2.cmake /
# OpenAL.cmake / SndFile.cmake do for their dependencies: find the
# system package at configure time, fail there with the package names
# when it is absent, and expose RBX_<DEP>_LINK_LIBRARIES for the root
# roblox target. No vendored copy is consulted on Linux: the only
# FreeType in the tree lives inside the vendored Qt
# (Library/Qt/src/3rdparty/freetype) and there is no first-party
# libpng/Fontconfig at all (docs/linux-dependencies.md), so the system
# packages are the only source, not a preference.
#
# Outputs, mirroring the SDL2/OpenAL/SndFile convention:
#   RBX_PNG_LINK_LIBRARIES        / RBX_PNG_INCLUDE_DIRS
#   RBX_FREETYPE_LINK_LIBRARIES   / RBX_FREETYPE_INCLUDE_DIRS
#   RBX_FONTCONFIG_LINK_LIBRARIES / RBX_FONTCONFIG_INCLUDE_DIRS
#   RBX_PNG_VERSION / RBX_FREETYPE_VERSION / RBX_FONTCONFIG_VERSION
#                                 version as found, "" if undetermined
# Include dirs are also added with include_directories(), like the
# other system dependencies, because first-party code compiles through
# the legacy global include path (Phase 9 removes that mechanism).
#
# Required, not optional: bootstrap-linux.sh already installs all
# three on every supported distro, and every other Phase 10-16 system
# dependency fails configure when missing. An optional probe that
# silently continued would recreate the exact gap this closes.
# Non-Linux platforms: no-op, nothing searched, outputs empty;
# Windows/macOS/Android keep their vendored/contrib paths untouched.

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(RBX_PNG_LINK_LIBRARIES "")
  set(RBX_PNG_INCLUDE_DIRS "")
  set(RBX_PNG_VERSION "")
  set(RBX_FREETYPE_LINK_LIBRARIES "")
  set(RBX_FREETYPE_INCLUDE_DIRS "")
  set(RBX_FREETYPE_VERSION "")
  set(RBX_FONTCONFIG_LINK_LIBRARIES "")
  set(RBX_FONTCONFIG_INCLUDE_DIRS "")
  set(RBX_FONTCONFIG_VERSION "")
  return()
endif()

# Recover include dirs from an imported target's interface when the
# find module set no *_INCLUDE_DIRS variable (imported-target-only
# packages). Generator expressions are skipped: include_directories()
# cannot evaluate them. Same recovery SDL2.cmake/SndFile.cmake do.
function(_rbx_graphics_target_includes target out_var)
  set(_dirs "")
  if(TARGET ${target})
    get_target_property(_interface_includes
      ${target} INTERFACE_INCLUDE_DIRECTORIES)
    if(_interface_includes)
      foreach(_dir ${_interface_includes})
        if(NOT _dir MATCHES "\\$<")
          list(APPEND _dirs "${_dir}")
        endif()
      endforeach()
    endif()
  endif()
  set(${out_var} ${_dirs} PARENT_SCOPE)
endfunction()

# --- libpng from the system -------------------------------------------
# QUIET, not REQUIRED, same reasoning as SDL2.cmake: CMake's FindPNG,
# a libpng config package, or a bare pkg-config install (libpng.pc)
# must each be enough on their own; fail only when none yields libpng.
find_package(PNG QUIET)

set(_rbx_png_include_dirs ${PNG_INCLUDE_DIRS} ${PNG_INCLUDE_DIR})
set(_rbx_png_version "${PNG_VERSION}")
if(NOT _rbx_png_version)
  set(_rbx_png_version "${PNG_VERSION_STRING}")
endif()
if(NOT _rbx_png_include_dirs)
  _rbx_graphics_target_includes(PNG::PNG _rbx_png_include_dirs)
endif()

if(NOT TARGET PNG::PNG AND NOT PNG_LIBRARIES)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(RBX_PNG_PC QUIET libpng)
    if(RBX_PNG_PC_FOUND)
      list(APPEND _rbx_png_include_dirs ${RBX_PNG_PC_INCLUDE_DIRS})
      if(NOT _rbx_png_version)
        set(_rbx_png_version "${RBX_PNG_PC_VERSION}")
      endif()
    endif()
  endif()
endif()

if(NOT TARGET PNG::PNG AND NOT PNG_LIBRARIES AND NOT RBX_PNG_PC_FOUND)
  message(FATAL_ERROR
    "libpng not found: no PNG CMake package and no libpng pkg-config "
    "module. It is a Phase 13 system dependency (texture path, "
    "Phase 45); install the system development package (libpng-dev / "
    "libpng / libpng-devel, see docs/linux-graphics-deps.md), e.g. "
    "via scripts/bootstrap-linux.sh.")
endif()

if(_rbx_png_include_dirs)
  list(REMOVE_DUPLICATES _rbx_png_include_dirs)
  include_directories(${_rbx_png_include_dirs})
endif()
set(RBX_PNG_INCLUDE_DIRS ${_rbx_png_include_dirs})
set(RBX_PNG_VERSION "${_rbx_png_version}")
if(TARGET PNG::PNG)
  set(RBX_PNG_LINK_LIBRARIES PNG::PNG)
elseif(PNG_LIBRARIES)
  set(RBX_PNG_LINK_LIBRARIES ${PNG_LIBRARIES})
else()
  if(RBX_PNG_PC_LIBRARY_DIRS)
    link_directories(${RBX_PNG_PC_LIBRARY_DIRS})
  endif()
  set(RBX_PNG_LINK_LIBRARIES ${RBX_PNG_PC_LIBRARIES})
endif()

# --- FreeType from the system -----------------------------------------
# FindFreetype (Freetype::Freetype since CMake 3.10, under the 3.12
# Linux floor), with the freetype2.pc pkg-config fallback.
find_package(Freetype QUIET)

set(_rbx_freetype_include_dirs
  ${FREETYPE_INCLUDE_DIRS} ${FREETYPE_INCLUDE_DIR_ft2build}
  ${FREETYPE_INCLUDE_DIR_freetype2})
set(_rbx_freetype_version "${FREETYPE_VERSION_STRING}")
if(NOT _rbx_freetype_include_dirs)
  _rbx_graphics_target_includes(Freetype::Freetype
    _rbx_freetype_include_dirs)
endif()

if(NOT TARGET Freetype::Freetype AND NOT FREETYPE_LIBRARIES)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(RBX_FREETYPE_PC QUIET freetype2)
    if(RBX_FREETYPE_PC_FOUND)
      list(APPEND _rbx_freetype_include_dirs
        ${RBX_FREETYPE_PC_INCLUDE_DIRS})
      if(NOT _rbx_freetype_version)
        set(_rbx_freetype_version "${RBX_FREETYPE_PC_VERSION}")
      endif()
    endif()
  endif()
endif()

if(NOT TARGET Freetype::Freetype AND NOT FREETYPE_LIBRARIES
   AND NOT RBX_FREETYPE_PC_FOUND)
  message(FATAL_ERROR
    "FreeType not found: no Freetype CMake package and no freetype2 "
    "pkg-config module. It is a Phase 13 system dependency (GUI text "
    "measurement, Phase 36); install the system development package "
    "(libfreetype-dev / freetype2 / freetype-devel, see "
    "docs/linux-graphics-deps.md), e.g. via "
    "scripts/bootstrap-linux.sh. The FreeType inside the vendored Qt "
    "tree is not used on Linux.")
endif()

if(_rbx_freetype_include_dirs)
  list(REMOVE_DUPLICATES _rbx_freetype_include_dirs)
  include_directories(${_rbx_freetype_include_dirs})
endif()
set(RBX_FREETYPE_INCLUDE_DIRS ${_rbx_freetype_include_dirs})
set(RBX_FREETYPE_VERSION "${_rbx_freetype_version}")
if(TARGET Freetype::Freetype)
  set(RBX_FREETYPE_LINK_LIBRARIES Freetype::Freetype)
elseif(FREETYPE_LIBRARIES)
  set(RBX_FREETYPE_LINK_LIBRARIES ${FREETYPE_LIBRARIES})
else()
  if(RBX_FREETYPE_PC_LIBRARY_DIRS)
    link_directories(${RBX_FREETYPE_PC_LIBRARY_DIRS})
  endif()
  set(RBX_FREETYPE_LINK_LIBRARIES ${RBX_FREETYPE_PC_LIBRARIES})
endif()

# --- Fontconfig from the system ---------------------------------------
# FindFontconfig (Fontconfig::Fontconfig) only exists since CMake
# 3.14, above the 3.12 Linux floor in the root CMakeLists.txt, so the
# fontconfig.pc pkg-config path is a first-class fallback here, not
# just a rescue for broken installs: on CMake 3.12/3.13 it is the
# only discovery that can succeed.
find_package(Fontconfig QUIET)

set(_rbx_fontconfig_include_dirs
  ${FONTCONFIG_INCLUDE_DIRS} ${Fontconfig_INCLUDE_DIRS})
set(_rbx_fontconfig_version "${FONTCONFIG_VERSION}")
if(NOT _rbx_fontconfig_version)
  set(_rbx_fontconfig_version "${Fontconfig_VERSION}")
endif()
if(NOT _rbx_fontconfig_include_dirs)
  _rbx_graphics_target_includes(Fontconfig::Fontconfig
    _rbx_fontconfig_include_dirs)
endif()

if(NOT TARGET Fontconfig::Fontconfig AND NOT FONTCONFIG_LIBRARIES
   AND NOT Fontconfig_LIBRARIES)
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(RBX_FONTCONFIG_PC QUIET fontconfig)
    if(RBX_FONTCONFIG_PC_FOUND)
      list(APPEND _rbx_fontconfig_include_dirs
        ${RBX_FONTCONFIG_PC_INCLUDE_DIRS})
      if(NOT _rbx_fontconfig_version)
        set(_rbx_fontconfig_version "${RBX_FONTCONFIG_PC_VERSION}")
      endif()
    endif()
  endif()
endif()

if(NOT TARGET Fontconfig::Fontconfig AND NOT FONTCONFIG_LIBRARIES
   AND NOT Fontconfig_LIBRARIES AND NOT RBX_FONTCONFIG_PC_FOUND)
  message(FATAL_ERROR
    "Fontconfig not found: no Fontconfig CMake package and no "
    "fontconfig pkg-config module. It is a Phase 13 system "
    "dependency (Linux font lookup for GUI text, Phase 36); install "
    "the system development package (libfontconfig1-dev / fontconfig "
    "/ fontconfig-devel, see docs/linux-graphics-deps.md), e.g. via "
    "scripts/bootstrap-linux.sh.")
endif()

if(_rbx_fontconfig_include_dirs)
  list(REMOVE_DUPLICATES _rbx_fontconfig_include_dirs)
  include_directories(${_rbx_fontconfig_include_dirs})
endif()
set(RBX_FONTCONFIG_INCLUDE_DIRS ${_rbx_fontconfig_include_dirs})
set(RBX_FONTCONFIG_VERSION "${_rbx_fontconfig_version}")
if(TARGET Fontconfig::Fontconfig)
  set(RBX_FONTCONFIG_LINK_LIBRARIES Fontconfig::Fontconfig)
elseif(FONTCONFIG_LIBRARIES)
  set(RBX_FONTCONFIG_LINK_LIBRARIES ${FONTCONFIG_LIBRARIES})
elseif(Fontconfig_LIBRARIES)
  set(RBX_FONTCONFIG_LINK_LIBRARIES ${Fontconfig_LIBRARIES})
else()
  if(RBX_FONTCONFIG_PC_LIBRARY_DIRS)
    link_directories(${RBX_FONTCONFIG_PC_LIBRARY_DIRS})
  endif()
  set(RBX_FONTCONFIG_LINK_LIBRARIES ${RBX_FONTCONFIG_PC_LIBRARIES})
endif()

# Phase 13 gate, configure-report half: every dependency this module
# owns is named with its source (system) and version as found, next to
# the equivalent lines the other modules already print (Boost,
# OpenSSL, curl, SDL2, zlib, TBB, OpenAL, libsndfile, GL, X11).
# docs/linux-graphics-deps.md is the committed table of the whole set.
message(STATUS
  "Graphics dependencies (Phase 13, system): "
  "libpng ${_rbx_png_version} (link: ${RBX_PNG_LINK_LIBRARIES}), "
  "FreeType ${_rbx_freetype_version} "
  "(link: ${RBX_FREETYPE_LINK_LIBRARIES}), "
  "Fontconfig ${_rbx_fontconfig_version} "
  "(link: ${RBX_FONTCONFIG_LINK_LIBRARIES})")
