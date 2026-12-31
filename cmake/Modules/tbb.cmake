if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # System oneTBB (libtbb-dev / tbb-devel). Headers live in the system
  # include path; nothing to add here. See PHASES.md Phase 14.
  find_path(RBX_TBB_INCLUDE_DIR tbb/tbb.h)
  if(RBX_TBB_INCLUDE_DIR)
    include_directories("${RBX_TBB_INCLUDE_DIR}")
  else()
    message(WARNING "oneTBB headers not found; install libtbb-dev (Phase 14)")
  endif()
elseif(UNIX)  # historical behaviour for Android/macOS contrib builds
  include_directories("${CONTRIB_PATH}/TBB/tbb_mac_30_056/include")
elseif(WIN32)
  include_directories("${CONTRIB_PATH}/TBB/tbb_win_30_056/include")
else()
  message(FATAL_ERROR "No tbb directory set on this platform.")
endif()
