# Linux: system SDL2 via pkg-config/CMake config. Other platforms: contrib.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(SDL2 REQUIRED)
  include_directories(${SDL2_INCLUDE_DIRS})
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/SDL2" sdl2_ROOT)
  include_directories("${sdl2_ROOT}/include")
endif()
