# The repo ships FMOD binaries only for Android and Xbox. On Linux there is
# nothing to link yet: the audio backend decision is PHASES.md Phase 15/16,
# so only the headers are exposed and no Android path leaks into the build.
include_directories("${CMAKE_SOURCE_DIR}/fmod/include")
if(ANDROID)
  link_directories("${CMAKE_SOURCE_DIR}/fmod/Android/${ANDROID_ABI}")
endif()
