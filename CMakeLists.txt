cmake_minimum_required(VERSION 3.5.0)

cmake_policy(SET CMP0194 OLD)

project(roblox C CXX ASM)

# Linux desktop is a first-class target on the linux-main branch
# (see PHASES.md). RBX_LINUX guards every Linux-specific patch so the
# Windows/Android/macOS builds stay byte-identical.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(RBX_LINUX ON)
  add_definitions(-DRBX_LINUX)
endif()

if(NOT UNIX)
  message(WARNING "Unsupported platform.")
endif(NOT UNIX)

list(APPEND CMAKE_PREFIX_PATH "${CONTRIB_PATH}")
list(APPEND CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake/Modules")

# Set the CONTRIB_PATH from ENV.
if(NOT CONTRIB_PATH)
  file(TO_CMAKE_PATH "$ENV{CONTRIB_PATH}" CONTRIB_PATH)
endif(NOT CONTRIB_PATH)
if(NOT CONTRIB_PATH)
  message(WARNING "CONTRIB_PATH is not set")
endif(NOT CONTRIB_PATH)
file(TO_CMAKE_PATH "${CONTRIB_PATH}" CONTRIB_PATH)
message(STATUS "CONTRIB_PATH=${CONTRIB_PATH}")

string(TOLOWER "${CMAKE_BUILD_TYPE}" RBX_BUILD_TYPE)

if(ANDROID)
  message(STATUS "ANDROID_TOOLCHAIN_NAME=${ANDROID_TOOLCHAIN_NAME}")
  message(STATUS "ANDROID_STL=${ANDROID_STL}")
  message(STATUS "ANDROID_ABI=${ANDROID_ABI}")
  message(STATUS "ANDROID_NATIVE_API_LEVEL=${ANDROID_NATIVE_API_LEVEL}")
  message(STATUS "ANDROID_SYSROOT=${ANDROID_SYSROOT}")
  message(STATUS "ANDROID_EXCEPTIONS=${ANDROID_EXCEPTIONS}")
  message(STATUS "ANDROID_RTTI=${ANDROID_RTTI}")
  message(STATUS "ANDROID_NDK_HOST_X64=${ANDROID_NDK_HOST_X64}")
endif(ANDROID)
message(STATUS "CMAKE_SYSROOT=${CMAKE_SYSROOT}")
message(STATUS "CMAKE_PREFIX_PATH=${CMAKE_PREFIX_PATH}")
if(NOT RBX_STL_INCLUDE_DIRS)
  message(WARNING "RBX_STL_INCLUDE_DIRS must be set to stdlib directories.")
else()
  message(STATUS "RBX_STL_INCLUDE_DIRS=")
  set(_RBX_STL_INCLUDE_PATTERNS "")
  foreach(dir ${RBX_STL_INCLUDE_DIRS})
    message(STATUS "    ${dir}")
    list(APPEND _RBX_STL_INCLUDE_PATTERNS "${dir}/*")
  endforeach()
endif(NOT RBX_STL_INCLUDE_DIRS)

# Include any modules we'll need.
include(ListFilter)
include(IncludeProjectFiles)
include(Boost)
include(FMOD)
include(SSL)
include(SDL2)
if(RBX_LINUX)
  # Included in the root scope, not only from the subdirectories that
  # use them, so their imported targets / link lists are visible to the
  # roblox link line below (imported targets are directory-scoped).
  # Android keeps including Curl in its own block further down.
  include(Curl)
  include(tbb)
  # zlib has no cmake/Modules wrapper; find it here so its headers are
  # on the global include path before subdirectories are added, like
  # the other system dependencies. Guarded with TARGET so older CMake
  # without ZLIB::ZLIB falls back to the legacy variable list.
  find_package(ZLIB REQUIRED)
  include_directories(${ZLIB_INCLUDE_DIRS})
  if(TARGET ZLIB::ZLIB)
    set(RBX_ZLIB_LINK_LIBRARIES ZLIB::ZLIB)
  else()
    set(RBX_ZLIB_LINK_LIBRARIES ${ZLIB_LIBRARIES})
  endif()
endif()

if(NOT RBX_SETTINGS_INITIALIZED)
  if(UNIX)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fvisibility=hidden" CACHE STRING "" FORCE)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fvisibility=hidden" CACHE STRING "" FORCE)

    set(CMAKE_ECLIPSE_MAKE_ARGUMENTS "-j -l4")
  endif(UNIX)

  if(ANDROID)
    # Use the stdlib with exception handling and rtti if we're building
    # for Android.  This is set in the configure_android script.

    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -mfloat-abi=softfp -MMD -MP" CACHE STRING "" FORCE)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -mfloat-abi=softfp -MMD -MP" CACHE STRING "" FORCE)

    # Because we want to use breakpad, let's even put debug symbols into our release builds.
    # These will be stripped out by the NDK when we package up an APK.
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -g" CACHE STRING "" FORCE)
    set(CMAKE_CXX_FLAGS "${CMAKE_C_FLAGS} -g" CACHE STRING "" FORCE)
  endif(ANDROID)
  
  # By default, try to get all warnings.  In the future, treat them as errors.
  # Ignore some warnings that currently are in a lot of our code base.
  # set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Werror" CACHE STRING "" FORCE)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall" CACHE STRING "" FORCE)
  set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wno-unknown-pragmas -Wno-unused-variable -Wno-unused-local-typedefs -Wno-main" CACHE STRING "" FORCE)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-reorder -Wno-unused-local-typedefs" CACHE STRING "" FORCE)

  # Enable C++11 with GNU extensions
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -std=gnu++11" CACHE STRING "" FORCE)

  set(RBX_SETTINGS_INITIALIZED TRUE CACHE INTERNAL "" FORCE)
endif(NOT RBX_SETTINGS_INITIALIZED)

if(${CMAKE_SYSTEM_NAME} MATCHES "Darwin")
  set(APPLE ON)
  if (${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm")
    set(APPLE_IOS ON)
  endif()
endif()

include_project_files(SystemHeaders "${CMAKE_SYSROOT}/usr/include/*.h;${RBX_STL_INCLUDE_DIRS}")

# Add some subdirectories that should have CMakeLists.txt in them.
if(WIN32)
  #add_subdirectory(DeviceCaps)
endif(WIN32)

# Linux links the system Boost libraries (cmake/Modules/Boost.cmake);
# boostlibs compiles vendored Boost sources, which do not exist in a
# distro Boost install, so it is skipped there. Other platforms keep it.
if(NOT RBX_LINUX)
  add_subdirectory(boostlibs)
endif()
add_subdirectory(ClientShared)
add_subdirectory(Base)
#add_subdirectory(Log)
add_subdirectory(Rendering)
add_subdirectory(Network)
add_subdirectory(App)
if(ANDROID)
  add_subdirectory(Android)
endif()
add_subdirectory(App.BulletPhysics)

# Configure platform's external dependencies.
if(UNIX)
  if(ANDROID)
    include(Curl)
    include_project_files(curl "${CURL_ROOT}/include/*.h")
    # find_package(CURL)
    set(DEPENDENCIES "${DEPENDENCIES} \"${CURL_ROOT}/lib/libcurl.a\"")
    set(DEPENDENCIES "${DEPENDENCIES} \"${SSL_ROOT}/lib/libssl.a\"")
    set(DEPENDENCIES "${DEPENDENCIES} \"${SSL_ROOT}/lib/libcrypto.a\"")

    include(Breakpad)
    set(DEPENDENCIES "${DEPENDENCIES} \"${BREAKPAD_LIB_ROOT}/libbreakpad_client.a\"")

    set(DEPENDENCIES "${DEPENDENCIES} -landroid")
    set(DEPENDENCIES "${DEPENDENCIES} -lGLESv2")
    set(DEPENDENCIES "${DEPENDENCIES} -lEGL")
    set(DEPENDENCIES "${DEPENDENCIES} -llog")
  elseif(RBX_LINUX)
    # Desktop GL + X11 for now; the EGL/Wayland context is Phase 40/96.
    set(DEPENDENCIES "${DEPENDENCIES} -lGL -lX11 -ldl -lpthread -lrt")
    # System libraries are linked as imported targets (or legacy library
    # lists on old CMake), so they cannot go in the DEPENDENCIES string
    # above. Each cmake/Modules/<dep>.cmake exposes
    # RBX_<DEP>_LINK_LIBRARIES and the root aggregates them here for the
    # roblox target. The modules are included in the root scope above
    # because imported targets are directory-scoped: a target found only
    # inside a subdirectory would not be visible to this link line.
    set(RBX_LINUX_LINK_LIBRARIES
      ${RBX_BOOST_LINK_LIBRARIES}
      ${RBX_OPENSSL_LINK_LIBRARIES}
      ${RBX_CURL_LINK_LIBRARIES}
      ${RBX_SDL2_LINK_LIBRARIES}
      ${RBX_ZLIB_LINK_LIBRARIES}
      ${RBX_TBB_LINK_LIBRARIES})
  else()
    set(DEPENDENCIES "${DEPENDENCIES} -lGLESv2")
  endif(ANDROID)

  # No Linux FMOD binary exists in this repo (Phase 15/16 decides the audio
  # backend), so never ask the Linux linker for -lfmod.
  if(NOT RBX_LINUX)
    if(RBX_BUILD_TYPE MATCHES "release")
      set(DEPENDENCIES "${DEPENDENCIES} -lfmod")
    else()
      set(DEPENDENCIES "${DEPENDENCIES} -lfmodL")
    endif()
  endif()
  
  # Linux links zlib via ZLIB::ZLIB above; other UNIX platforms keep -lz.
  if(NOT RBX_LINUX)
    set(DEPENDENCIES "${DEPENDENCIES} -lz")
  endif()
endif(UNIX)

set(RBX_OBJECT_LIBRARIES
  $<TARGET_OBJECTS:Base>
  # Log.cpp is part of the Base object library (add_subdirectory(Log) is
  # disabled); referring to a non-existent "Log" OBJECT target makes modern
  # CMake fail at generate time with a TARGET_OBJECTS error.
  $<TARGET_OBJECTS:App>
  $<TARGET_OBJECTS:Network>
  $<TARGET_OBJECTS:G3D>
  $<TARGET_OBJECTS:AppDraw>
  $<TARGET_OBJECTS:RbxG3D>
  $<TARGET_OBJECTS:GfxBase>
  $<TARGET_OBJECTS:GfxCore>
  $<TARGET_OBJECTS:GfxRender>
  $<TARGET_OBJECTS:App.BulletPhysics>)
if(NOT RBX_LINUX)
  # Vendored Boost object library; Linux links system Boost instead.
  list(INSERT RBX_OBJECT_LIBRARIES 0 $<TARGET_OBJECTS:boost>)
endif()
if(ANDROID)
  list(APPEND RBX_OBJECT_LIBRARIES $<TARGET_OBJECTS:Android>)
endif()
if(RBX_LINUX)
  # ClientShared is an OBJECT library only on Linux (ClientShared/
  # CMakeLists.txt): just SDLGameController.cpp, the SDL2 gamepad glue.
  # Its include dirs come from include(App) + include(SDL2) in that
  # directory (and the root include(SDL2) above), and the system SDL2
  # itself is already on the roblox link line via
  # RBX_SDL2_LINK_LIBRARIES in RBX_LINUX_LINK_LIBRARIES, so appending
  # the objects is the only wiring missing here. Other platforms have
  # no ClientShared target at all (only ClientShared_unbuilt), hence
  # the guard.
  list(APPEND RBX_OBJECT_LIBRARIES $<TARGET_OBJECTS:ClientShared>)
endif()
add_library(roblox SHARED ${RBX_OBJECT_LIBRARIES})
set_target_properties(roblox PROPERTIES LINKER_LANGUAGE CXX)

# Setup linker flag.
if(UNIX)
  set(RBX_LINKER_DEPENDENCY_FLAGS "-Wl,--no-whole-archive,--no-gc-sections")
endif(UNIX)

string(STRIP "${DEPENDENCIES}" deps_strip_str)
target_link_libraries(roblox
  ${RBX_LINKER_DEPENDENCY_FLAGS} ${deps_strip_str}
  ${RBX_LINUX_LINK_LIBRARIES})

