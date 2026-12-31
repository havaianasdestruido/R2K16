# VrApi is the Oculus mobile (GearVR) SDK: Rendering/VrApi/Libs/ only
# ships Android binaries, and its only consumer, GL/GearVRGL.cpp, is
# Android-only and not in the GfxCore source list (Phase 46,
# docs/linux-vr-decision.md). On desktop Linux there is no VrApi and
# no VR backend is substituted here: this module is an explicit no-op
# so that an include(VrApi) can never inject a bogus Libs/Android/
# link directory into a Linux configure (ANDROID_ABI is empty off
# Android). No audited CMake file includes this module today;
# guarding inside the module covers any future includer in one place,
# the same pattern as cmake/Modules/VMProtect.cmake. Other platforms
# are unchanged.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
  message(STATUS "VrApi: Android-only mobile VR SDK, skipped on Linux (no-op)")
else()
  link_directories("${CMAKE_SOURCE_DIR}/Rendering/VrApi/Libs/Android/${ANDROID_ABI}")
endif()
