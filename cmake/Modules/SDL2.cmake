# Linux: system SDL2 via pkg-config/CMake config. Other platforms: contrib.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(SDL2 REQUIRED)
  if(SDL2_INCLUDE_DIRS)
    include_directories(${SDL2_INCLUDE_DIRS})
  elseif(SDL2_INCLUDE_DIR)
    include_directories(${SDL2_INCLUDE_DIR})
  endif()
  # Link list for the root CMakeLists.txt to add to the roblox target.
  # SDL2::SDL2 only, not SDL2::SDL2main: roblox is a shared library and
  # SDL2main replaces main() for executables on some platforms.
  if(TARGET SDL2::SDL2)
    set(RBX_SDL2_LINK_LIBRARIES SDL2::SDL2)
  else()
    # Older SDL2 config packages only set variables, sometimes as one
    # space-separated string; split it into a proper list.
    string(REPLACE " " ";" RBX_SDL2_LINK_LIBRARIES "${SDL2_LIBRARIES}")
  endif()
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/SDL2" sdl2_ROOT)
  include_directories("${sdl2_ROOT}/include")
endif()
