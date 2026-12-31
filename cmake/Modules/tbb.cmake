if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # System oneTBB (libtbb-dev / onetbb / tbb-devel). Phase 14: find AND
  # link it. Previously this only searched for headers and warned, so a
  # missing oneTBB surfaced as a compile/link error much later; now
  # configure fails here with the package to install.
  find_path(RBX_TBB_INCLUDE_DIR tbb/tbb.h)
  if(RBX_TBB_INCLUDE_DIR)
    include_directories("${RBX_TBB_INCLUDE_DIR}")
  else()
    message(FATAL_ERROR
      "oneTBB headers not found; install libtbb-dev (Phase 14)")
  endif()
  # oneTBB ships TBBConfig.cmake defining the TBB::tbb imported target.
  # CONFIG mode is explicit so this file (tbb.cmake) can never be mistaken
  # for a FindTBB module. A distro TBB without a config package falls back
  # to a plain library search. The result is exposed as
  # RBX_TBB_LINK_LIBRARIES for the root CMakeLists.txt to link into roblox.
  # COMPONENTS tbb only: without it TBBConfig defaults to also
  # requiring tbbmalloc and tbbmalloc_proxy, which nothing here links;
  # a distro install shipping only libtbb would then miss the imported
  # target (or fail inside the config package) for no reason.
  find_package(TBB CONFIG QUIET COMPONENTS tbb)
  if(TARGET TBB::tbb)
    set(RBX_TBB_LINK_LIBRARIES TBB::tbb)
  else()
    find_library(RBX_TBB_LIBRARY NAMES tbb)
    if(RBX_TBB_LIBRARY)
      set(RBX_TBB_LINK_LIBRARIES ${RBX_TBB_LIBRARY})
    else()
      message(FATAL_ERROR
        "oneTBB library not found; install libtbb-dev (Phase 14)")
    endif()
  endif()
elseif(UNIX)  # historical behaviour for Android/macOS contrib builds
  include_directories("${CONTRIB_PATH}/TBB/tbb_mac_30_056/include")
elseif(WIN32)
  include_directories("${CONTRIB_PATH}/TBB/tbb_win_30_056/include")
else()
  message(FATAL_ERROR "No tbb directory set on this platform.")
endif()
