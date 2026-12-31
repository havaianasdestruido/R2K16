# Linux: system Boost (distro package). Other platforms keep the contrib tree.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # Components are the ones boostlibs compiles from the vendored tree on
  # other platforms, minus the two that no longer exist as libraries in a
  # modern system Boost: signals (Boost.Signals v1, removed in Boost 1.69;
  # the engine uses rbx::signal, see docs/linux-boost-signals.md) and
  # system (header-only since Boost 1.69, stub library removed in Boost
  # 1.89, so COMPONENTS system fails configure there; filesystem/thread
  # pull the headers in transitively). Without COMPONENTS,
  # find_package(Boost) finds headers only and there is nothing to link
  # (Phase 10).
  # CMake >= 3.30 removed the FindBoost module (CMP0167); without this,
  # a project whose cmake_minimum_required predates 3.30 gets a dev
  # warning on every configure and relies on the unset-policy fallback
  # to reach BoostConfig.cmake. Opt into config mode explicitly where
  # the policy exists; older CMake keeps FindBoost, which still works
  # with the component list above.
  if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
  endif()
  find_package(Boost REQUIRED COMPONENTS
    chrono iostreams filesystem thread)
  if(NOT Boost_INCLUDE_DIRS AND
     (TARGET Boost::headers OR TARGET Boost::boost))
    # BoostConfig.cmake (config mode) may not set Boost_INCLUDE_DIRS.
    # The header target is Boost::headers in current Boost, with
    # Boost::boost kept as a compatibility alias; accept either.
    if(TARGET Boost::headers)
      set(_rbx_boost_header_target Boost::headers)
    else()
      set(_rbx_boost_header_target Boost::boost)
    endif()
    get_target_property(_rbx_boost_include_dirs
      ${_rbx_boost_header_target} INTERFACE_INCLUDE_DIRECTORIES)
    if(_rbx_boost_include_dirs)
      set(Boost_INCLUDE_DIRS ${_rbx_boost_include_dirs})
    endif()
  endif()
  include_directories(${Boost_INCLUDE_DIRS})
  # Kept for compatibility with anything reading boost_ROOT. On Linux this
  # is the system include directory, NOT a vendored source tree, so
  # ${boost_ROOT}/libs/... paths do not exist (boostlibs is skipped on
  # Linux in the root CMakeLists.txt).
  set(boost_ROOT "${Boost_INCLUDE_DIRS}")
  # Link list for the root CMakeLists.txt to add to the roblox target.
  # Boost::<component> imported targets exist since CMake 3.5, which is
  # this project's minimum; fall back to Boost_LIBRARIES if any target is
  # missing (all-or-nothing, so a component is never silently dropped).
  set(RBX_BOOST_LINK_LIBRARIES "")
  set(_rbx_boost_targets_found TRUE)
  foreach(_rbx_boost_component
      chrono iostreams filesystem thread)
    if(TARGET Boost::${_rbx_boost_component})
      list(APPEND RBX_BOOST_LINK_LIBRARIES
        Boost::${_rbx_boost_component})
    else()
      set(_rbx_boost_targets_found FALSE)
    endif()
  endforeach()
  if(NOT _rbx_boost_targets_found)
    set(RBX_BOOST_LINK_LIBRARIES ${Boost_LIBRARIES})
  endif()
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/boost_1_55_0" boost_ROOT)
  include_directories("${boost_ROOT}/include")
endif()
