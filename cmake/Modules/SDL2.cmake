# Linux: system SDL2 via CMake config package, with pkg-config fallback.
# Other platforms: contrib.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # QUIET, not REQUIRED: some SDL2 config packages (and distro
  # variants) define only the SDL2::SDL2 imported target and leave
  # SDL2_INCLUDE_DIRS/SDL2_LIBRARIES empty, and some installs ship
  # only the pkg-config file. Either source alone must be enough;
  # fail only when neither yields SDL2.
  find_package(SDL2 QUIET)

  set(_rbx_sdl2_include_dirs ${SDL2_INCLUDE_DIRS} ${SDL2_INCLUDE_DIR})

  if(NOT _rbx_sdl2_include_dirs AND TARGET SDL2::SDL2)
    # Imported-target-only package: the include path lives in the
    # target's interface. ClientShared compiles SDLGameController.cpp
    # (which includes "SDL.h", so the dir must be .../include/SDL2)
    # without linking SDL2::SDL2 itself, so the directory has to be
    # recovered explicitly for include_directories() below.
    get_target_property(_rbx_sdl2_interface_includes
      SDL2::SDL2 INTERFACE_INCLUDE_DIRECTORIES)
    if(_rbx_sdl2_interface_includes)
      foreach(_rbx_sdl2_dir ${_rbx_sdl2_interface_includes})
        # Skip generator expressions; include_directories() here is
        # the legacy global mechanism and cannot evaluate them.
        if(NOT _rbx_sdl2_dir MATCHES "\\$<")
          list(APPEND _rbx_sdl2_include_dirs "${_rbx_sdl2_dir}")
        endif()
      endforeach()
    endif()
  endif()

  if(NOT _rbx_sdl2_include_dirs)
    # Last resort: pkg-config (sdl2.pc). Also covers the case where
    # find_package found nothing at all.
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(RBX_SDL2_PC QUIET sdl2)
      if(RBX_SDL2_PC_FOUND)
        list(APPEND _rbx_sdl2_include_dirs ${RBX_SDL2_PC_INCLUDE_DIRS})
      endif()
    endif()
  endif()

  if(NOT _rbx_sdl2_include_dirs AND NOT TARGET SDL2::SDL2)
    message(FATAL_ERROR
      "SDL2 not found: no SDL2 CMake config package and no sdl2 "
      "pkg-config module. Install the system SDL2 development package "
      "(libsdl2-dev / sdl2 / SDL2-devel, see docs/linux-dependencies.md).")
  endif()

  if(_rbx_sdl2_include_dirs)
    list(REMOVE_DUPLICATES _rbx_sdl2_include_dirs)
    include_directories(${_rbx_sdl2_include_dirs})
  endif()

  # Link list for the root CMakeLists.txt to add to the roblox target.
  # SDL2::SDL2 only, not SDL2::SDL2main: roblox is a shared library and
  # SDL2main replaces main() for executables on some platforms.
  if(TARGET SDL2::SDL2)
    set(RBX_SDL2_LINK_LIBRARIES SDL2::SDL2)
  elseif(SDL2_LIBRARIES)
    # Older SDL2 config packages only set variables, sometimes as one
    # space-separated string; split it into a proper list.
    string(REPLACE " " ";" RBX_SDL2_LINK_LIBRARIES "${SDL2_LIBRARIES}")
  elseif(RBX_SDL2_PC_FOUND)
    # pkg-config fallback: bare library names need their search dirs
    # on the link line too.
    if(RBX_SDL2_PC_LIBRARY_DIRS)
      link_directories(${RBX_SDL2_PC_LIBRARY_DIRS})
    endif()
    set(RBX_SDL2_LINK_LIBRARIES ${RBX_SDL2_PC_LIBRARIES})
  endif()

  if(NOT RBX_SDL2_LINK_LIBRARIES)
    # Headers were found above but no linkable SDL2 was: a config
    # package that sets include dirs without the SDL2::SDL2 target or
    # SDL2_LIBRARIES (and no pkg-config fallback, which is only tried
    # when include dirs are missing). Fail at configure with the cause
    # instead of leaving roblox to fail at link with undefined SDL_*
    # symbols and no hint which package was picked up.
    message(FATAL_ERROR
      "SDL2 headers found but no SDL2 library to link: the SDL2 CMake "
      "config package provided neither the SDL2::SDL2 target nor "
      "SDL2_LIBRARIES, and no sdl2 pkg-config module was used. Install "
      "the system SDL2 development package (libsdl2-dev / sdl2 / "
      "SDL2-devel, see docs/linux-dependencies.md).")
  endif()
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/SDL2" sdl2_ROOT)
  include_directories("${sdl2_ROOT}/include")
endif()
