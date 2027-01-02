# Desktop Linux needs CMake >= 3.12: Rendering/GfxCore/CMakeLists.txt
# calls target_link_libraries(GfxCore PUBLIC OpenGL::EGL OpenGL::GL) on
# an OBJECT library, which CMake only allows since 3.12, and the root
# file links that OBJECT library into roblox below so those usage
# requirements reach the final link line. Other platforms keep the
# historical 3.5 floor so Android (old NDK-bundled CMake) and Windows
# configure exactly as before, with no policy-default changes: raising
# the floor unconditionally would flip every policy up to 3.12 to NEW
# (CMP0063 visibility, CMP0072 FindOpenGL preference, ...) on platforms
# that do not need it. CMAKE_SYSTEM_NAME is only set before project()
# when a toolchain file sets it (Android/cross builds); a native build
# has it empty here, so fall back to the host system name.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR
   (NOT CMAKE_SYSTEM_NAME AND CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux"))
  cmake_minimum_required(VERSION 3.12)
else()
  cmake_minimum_required(VERSION 3.5.0)
endif()

# CMP0194 only exists in CMake >= 3.31; setting it unguarded makes
# every older CMake fail at configure time, including the 3.12-3.30
# range the Linux floor above now promises to support.
if(POLICY CMP0194)
  cmake_policy(SET CMP0194 OLD)
endif()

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

# RandomConstant.h (RBX_BUILDSEED) is gitignored and generated per
# build; generate it into the build tree when no source-tree copy
# exists. Root scope, before every add_subdirectory(), so all targets
# resolve "security/RandomConstant.h" to the same header with the same
# seed. An existing source-tree header wins untouched (see the module).
include(RandomConstant)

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
  # Audio backend selection (Phase 15/16): OpenAL Soft from the system
  # by default on Linux, FMOD only as an optional user-supplied SDK,
  # none for a silent build. Sets RBX_AUDIO_OPENAL and
  # RBX_OPENAL_LINK_LIBRARIES; see cmake/Modules/OpenAL.cmake and
  # docs/linux-dependencies.md. Included in root scope for the same
  # imported-target visibility reason as Curl/tbb above, and before
  # add_subdirectory(App/util/Linux) below, which keys off
  # RBX_AUDIO_OPENAL. Non-Linux never includes it and keeps FMOD.
  include(OpenAL)
  # Audio decoding (Phase 15/16): system libsndfile >= 1.1.0 for the
  # OpenAL backend (97 of the 99 shipped sounds are MP3; see
  # docs/linux-audio-decode.md). Included after OpenAL because it keys
  # off RBX_AUDIO_OPENAL, and in root scope for the same
  # imported-target visibility reason as above. Sets
  # RBX_SNDFILE_LINK_LIBRARIES; non-Linux never includes it.
  include(SndFile)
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
  # libpng / FreeType / Fontconfig from the system (Phase 13; zlib
  # above is the fourth). bootstrap-linux.sh already installed all
  # three, but nothing searched for them, so configure passed with
  # them missing and the first consumer (GUI text measurement,
  # Phase 36; texture path, Phase 45) would fail obscurely. Included
  # in root scope for the same imported-target visibility reason as
  # Curl/tbb/OpenAL/SndFile above. Sets RBX_PNG_LINK_LIBRARIES,
  # RBX_FREETYPE_LINK_LIBRARIES and RBX_FONTCONFIG_LINK_LIBRARIES,
  # aggregated into RBX_LINUX_LINK_LIBRARIES below; until a consumer
  # references their symbols the linker may drop them again
  # (--as-needed), which is fine: the configure-time guarantee and
  # the link line are what Phase 13 owes. Non-Linux never includes
  # it and keeps its vendored/contrib paths (see
  # docs/linux-graphics-deps.md).
  include(GraphicsDeps)
  # Crash reporting (Phase 17): Linux uses the glibc backtrace
  # reporter in Base (CrashReporterLinux.cpp), not Breakpad -- the
  # contrib Breakpad is a 2014 Android build and no system package
  # is bootstrapped. Including the module here, in root scope like
  # the other dependencies, prints the Phase 17 configure report
  # line and sets RBX_CRASH_LINK_LIBRARIES (empty: execinfo is in
  # libc) for the aggregation below, without ever forming the
  # Android contrib paths on Linux. Android keeps including
  # Breakpad in its own block further down, unchanged.
  # See docs/linux-crash-reporting.md.
  include(Breakpad)
endif()
if(RBX_LINUX AND NOT ANDROID)
  # Desktop OpenGL for the roblox link line, as the OpenGL::GL imported
  # target instead of a raw -lGL in the DEPENDENCIES string below.
  # Found in the root scope (like Curl/tbb/OpenAL/ZLIB above) so the
  # imported target is also visible to subdirectories; GfxCore finds
  # OpenGL again with the EGL component and links OpenGL::EGL/OpenGL::GL
  # PUBLIC, which already propagates GL onto the roblox link line --
  # naming it here too keeps the direct dependency explicit (objects
  # outside GfxCore use GL entry points) and CMake deduplicates it.
  # The AND NOT ANDROID guard matches Rendering/GfxCore/CMakeLists.txt:
  # Android keeps -lGLESv2/-lEGL from its own DEPENDENCIES block and
  # must never be asked for desktop GL. No COMPONENTS: GL is not a
  # FindOpenGL component (the components are EGL/GLX/OpenGL), and
  # asking for it makes the package report not-found even on a system
  # with working GLVND libraries, while OpenGL::GL itself is defined
  # by a plain find. With the 3.12 floor CMP0072 is NEW, so on GLVND
  # systems OpenGL::GL resolves to libOpenGL+libGLX instead of the
  # legacy libGL the raw -lGL named; the gl*/glX* symbols are the
  # same. Fall back to the legacy library list if the imported target
  # is unavailable, ZLIB-style above.
  find_package(OpenGL REQUIRED)
  if(TARGET OpenGL::GL)
    set(RBX_OPENGL_LINK_LIBRARIES OpenGL::GL)
  else()
    set(RBX_OPENGL_LINK_LIBRARIES ${OPENGL_LIBRARIES})
  endif()
  # Xlib for the desktop shell/window glue (Phase 50), as the X11::X11
  # imported target instead of a raw -lX11 in the DEPENDENCIES string
  # below; root scope for the same imported-target visibility reason
  # as OpenGL above, so the shell target can link X11::X11 when it
  # lands. FindX11 only provides imported targets since CMake 3.14,
  # above the 3.12 Linux floor at the top of this file, so fall back
  # to the plain library path on older CMake -- X11_X11_LIB only, not
  # X11_LIBRARIES, to keep the link line exactly the old -lX11 and not
  # grow Xext/Xi/... entries the raw flag never pulled in.
  find_package(X11 REQUIRED)
  if(TARGET X11::X11)
    set(RBX_X11_LINK_LIBRARIES X11::X11)
  else()
    set(RBX_X11_LINK_LIBRARIES ${X11_X11_LIB})
  endif()
  # libc companions, formerly raw -lpthread/-ldl/-lrt in the
  # DEPENDENCIES string below. Threads::Threads (FindThreads) carries
  # the -pthread compile/link flags properly instead of only the
  # library; ${CMAKE_DL_LIBS} is dl where dlopen needs its own
  # library and may be empty where it lives in libc, so it must stay
  # a possibly-empty list entry rather than a hard -ldl. There is no
  # imported target for librt: discover it with find_library and link
  # the found path; not finding it is not fatal for the same merged-
  # into-libc reason (clock_gettime & friends need no extra library
  # there), while on older glibc the archive is found and linked
  # exactly as -lrt was.
  find_package(Threads REQUIRED)
  if(TARGET Threads::Threads)
    set(RBX_THREADS_LINK_LIBRARIES Threads::Threads)
  else()
    set(RBX_THREADS_LINK_LIBRARIES ${CMAKE_THREAD_LIBS_INIT})
  endif()
  set(RBX_DL_LINK_LIBRARIES ${CMAKE_DL_LIBS})
  find_library(RBX_RT_LIBRARY NAMES rt)
  if(RBX_RT_LIBRARY)
    set(RBX_RT_LINK_LIBRARIES ${RBX_RT_LIBRARY})
  else()
    set(RBX_RT_LINK_LIBRARIES "")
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

# Compiler baseline report (Phase 4, Linux only): name the compiler
# that is actually configuring, so a configure log is enough to tell
# a GCC build (the baseline until the phases close) from a Clang one
# (the separate CLANG-PHASES follow-up) without re-running anything.
# Report only -- no compiler is rejected here, no flag changes, and
# other platforms print nothing new. The C++ standard is still the
# global -std=gnu++11 cache flag set above, not a per-target pin;
# docs/linux-compiler-baseline.md inventories the flags this prints.
if(RBX_LINUX)
  message(STATUS "RBX compiler baseline (Phase 4): "
    "C=${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION} (${CMAKE_C_COMPILER})")
  message(STATUS "RBX compiler baseline (Phase 4): "
    "CXX=${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION} (${CMAKE_CXX_COMPILER})")
  message(STATUS "RBX compiler baseline (Phase 4): "
    "C++ standard flag=-std=gnu++11 (global cache flag, not per-target yet)")
  message(STATUS "RBX compiler baseline (Phase 4): "
    "CMAKE_C_FLAGS=${CMAKE_C_FLAGS}")
  message(STATUS "RBX compiler baseline (Phase 4): "
    "CMAKE_CXX_FLAGS=${CMAKE_CXX_FLAGS}")
endif()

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
if(RBX_LINUX)
  # OpenAL Soft backend core + libsndfile decoder
  # (App/util/Linux/{OpenALBackend,AudioDecode}.*). Narrow OBJECT
  # library, ClientShared-style; creates no target unless
  # RBX_AUDIO_OPENAL is on. SoundService calls it through the neutral
  # SoundBackend interface (Phase 16); AudioDecode is compiled in but
  # not yet called by the backend (decode -> loadPcm still pending).
  add_subdirectory(App/util/Linux)
endif()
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
    # Nothing is appended to DEPENDENCIES here anymore: GL, Xlib and
    # the libc companions are linked as OpenGL::GL, X11::X11,
    # Threads::Threads, ${CMAKE_DL_LIBS} and the discovered librt via
    # the RBX_*_LINK_LIBRARIES lists aggregated below (found in the
    # root scope above), not as raw -lGL/-lX11/-ldl/-lpthread/-lrt.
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
      ${RBX_PNG_LINK_LIBRARIES}
      ${RBX_FREETYPE_LINK_LIBRARIES}
      ${RBX_FONTCONFIG_LINK_LIBRARIES}
      ${RBX_TBB_LINK_LIBRARIES}
      ${RBX_OPENAL_LINK_LIBRARIES}
      ${RBX_SNDFILE_LINK_LIBRARIES}
      ${RBX_OPENGL_LINK_LIBRARIES}
      ${RBX_X11_LINK_LIBRARIES}
      ${RBX_THREADS_LINK_LIBRARIES}
      ${RBX_DL_LINK_LIBRARIES}
      ${RBX_RT_LINK_LIBRARIES}
      ${RBX_CRASH_LINK_LIBRARIES})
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
  # CMakeLists.txt): SDLGameController.cpp, the SDL2 gamepad glue, and
  # Linux/ClientCrashReporterLinux.cpp, the Phase 58 client crash
  # helper (consent + local-only Phase 17 install for the future
  # Phase 50 shell; its Base dependencies are already in this link).
  # CookiesEngine is not in it: Base compiles the Linux implementation
  # (ClientShared/Linux/CookiesEngine.cpp) on RBX_LINUX instead of the
  # Mobile stub, so exactly one CookiesEngine reaches this link and
  # adding it to ClientShared too would duplicate its symbols.
  # Its include dirs come from include(App) + include(SDL2) in that
  # directory (and the root include(SDL2) above), and the system SDL2
  # itself is already on the roblox link line via
  # RBX_SDL2_LINK_LIBRARIES in RBX_LINUX_LINK_LIBRARIES, so appending
  # the objects is the only wiring missing here. Other platforms have
  # no ClientShared target at all (only ClientShared_unbuilt), hence
  # the guard.
  list(APPEND RBX_OBJECT_LIBRARIES $<TARGET_OBJECTS:ClientShared>)
  if(RBX_AUDIO_OPENAL)
    # SoundOpenAL OBJECT library (App/util/Linux/CMakeLists.txt); the
    # system OpenAL Soft itself is on the link line via
    # RBX_OPENAL_LINK_LIBRARIES above. Guarded because the target only
    # exists when the OpenAL backend is selected.
    list(APPEND RBX_OBJECT_LIBRARIES $<TARGET_OBJECTS:SoundOpenAL>)
  endif()
endif()
add_library(roblox SHARED ${RBX_OBJECT_LIBRARIES})
set_target_properties(roblox PROPERTIES LINKER_LANGUAGE CXX)
if(RBX_LINUX)
  # Phase 25 RPATH policy: an installed libroblox.so finds its
  # sibling libraries next to itself ($ORIGIN), never through an
  # absolute build-tree path baked into the artifact. Install RPATH
  # only -- the build-tree RPATH CMake generates is untouched, so
  # running from the build directory keeps working exactly as
  # before; the install layout itself is Phase 80. The Studio
  # executable carries the same policy (RobloxStudio/CMakeLists.txt).
  set_target_properties(roblox PROPERTIES
    INSTALL_RPATH "$ORIGIN"
    INSTALL_RPATH_USE_LINK_PATH FALSE)
endif()

# Setup linker flag.
if(UNIX)
  set(RBX_LINKER_DEPENDENCY_FLAGS "-Wl,--no-whole-archive,--no-gc-sections")
endif(UNIX)

string(STRIP "${DEPENDENCIES}" deps_strip_str)
if(RBX_LINUX)
  # Keyword signature (Linux only; plain and keyword signatures cannot
  # be mixed on one target, and other platforms keep the plain call
  # below byte-identical). Linking the GfxCore OBJECT library itself,
  # not only $<TARGET_OBJECTS:GfxCore> in the source list above, is
  # what propagates its PUBLIC usage requirements (OpenGL::EGL /
  # OpenGL::GL from Rendering/GfxCore/CMakeLists.txt) onto this link
  # line; $<TARGET_OBJECTS:...> alone propagates nothing, which left
  # ContextGLLinux's EGL symbols to resolve by luck at load time.
  # CMake deduplicates the objects, so GfxCore is not linked twice.
  # This is the other half of the CMake >= 3.12 floor at the top.
  target_link_libraries(roblox PRIVATE
    ${RBX_LINKER_DEPENDENCY_FLAGS} ${deps_strip_str}
    ${RBX_LINUX_LINK_LIBRARIES}
    GfxCore)
else()
  target_link_libraries(roblox
    ${RBX_LINKER_DEPENDENCY_FLAGS} ${deps_strip_str}
    ${RBX_LINUX_LINK_LIBRARIES})
endif()

# Roblox Studio executable (Linux only, opt-in; docs/linux-studio.md).
# Declared here, in the root scope, so the guard below can see it on
# every platform: RobloxStudio/CMakeLists.txt re-declares the same
# option for its standalone configure, which is a no-op once the cache
# entry exists. OFF (the default) adds no target, define or link input
# anywhere -- the only trace is the cache entry itself -- so existing
# Windows/macOS/Android/Linux configures are unchanged. ON is a
# desktop-Linux request: it enters RobloxStudio/ after the roblox
# target above exists (the Studio target links it), and anywhere else
# it is a configure error naming the supported path instead of a
# silent no-op that looks like Studio was enabled. Windows/macOS keep
# building Studio from RobloxStudio.vcxproj/.xcodeproj; Android has no
# Studio. The Linux target requires a system Qt selected by
# RBX_STUDIO_QT_MAJOR=4|6 (default 4; Qt 6 is the Phase 70 direction
# and its web-view/ribbon sources are still being fenced) and fails
# in RobloxStudio/CMakeLists.txt when that Qt is absent -- no other
# Qt major is substituted (docs/linux-studio.md, docs/linux-qt6-plan.md).
# The ribbon variant is selected separately, with the Studio target,
# by RBX_STUDIO_RIBBON=native|qtitan (default native: plain Qt
# toolbars; qtitan only for builds that provide QTitanRibbon).
option(RBX_BUILD_STUDIO
  "Build the Roblox Studio executable (Linux, system Qt via RBX_STUDIO_QT_MAJOR=4|6, ribbon via RBX_STUDIO_RIBBON=native|qtitan; see docs/linux-studio.md)"
  OFF)
if(RBX_BUILD_STUDIO)
  if(NOT RBX_LINUX)
    message(FATAL_ERROR
      "RBX_BUILD_STUDIO=ON is only supported on desktop Linux "
      "(CMAKE_SYSTEM_NAME=Linux, RBX_LINUX). Windows and macOS build "
      "Studio from RobloxStudio/RobloxStudio.vcxproj and "
      "RobloxStudio/RobloxStudio.xcodeproj, and Android has no Studio "
      "target. Configure with -DRBX_BUILD_STUDIO=OFF on this platform "
      "(see docs/linux-studio.md).")
  endif()
  add_subdirectory(RobloxStudio)
endif()

# RobloxPlayer Linux client shell (Phase 50, Linux only, opt-in;
# docs/linux-client.md). Declared here, in the root scope, mirroring
# RBX_BUILD_STUDIO above: LinuxClient/CMakeLists.txt re-declares the
# same option for its standalone configure, which is a no-op once
# the cache entry exists. OFF (the default) adds no target, define
# or link input anywhere, so existing Windows/macOS/Android/Linux
# configures are unchanged. ON is a desktop-Linux request: it enters
# LinuxClient/ after the roblox target above exists (the shell
# links it for the exported Phase 58 crash helper), and anywhere
# else it is a configure error naming the supported path instead of
# a silent no-op that looks like the client was enabled. The shell
# is incomplete by declaration -- argument parsing, the crash
# consent prompt and local reporter installation only, no window,
# DataModel or place loading yet -- and exits 3 saying so; the
# Phase 50 gate (empty baseplate opens and renders) is not met.
option(RBX_BUILD_LINUX_CLIENT
  "Build the RobloxPlayer Linux client shell (Phase 50, incomplete; see docs/linux-client.md)"
  OFF)
if(RBX_BUILD_LINUX_CLIENT)
  if(NOT RBX_LINUX)
    message(FATAL_ERROR
      "RBX_BUILD_LINUX_CLIENT=ON is only supported on desktop Linux "
      "(CMAKE_SYSTEM_NAME=Linux, RBX_LINUX). Windows keeps building "
      "the client from WindowsClient and its IDE projects, macOS "
      "from its Xcode project, and Android has no desktop client "
      "target. Configure with -DRBX_BUILD_LINUX_CLIENT=OFF on this "
      "platform (see docs/linux-client.md).")
  endif()
  add_subdirectory(LinuxClient)
endif()
