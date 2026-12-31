# Linux: system libcurl. The contrib path below is an Android build.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(CURL REQUIRED)
  if(CURL_INCLUDE_DIRS)
    include_directories(${CURL_INCLUDE_DIRS})
  elseif(CURL_INCLUDE_DIR)
    include_directories(${CURL_INCLUDE_DIR})
  endif()
  # Link list for the root CMakeLists.txt to add to the roblox target.
  # CURL::libcurl only exists since CMake 3.12 and this project's minimum
  # is 3.5, so the TARGET guard and the CURL_LIBRARIES fallback are both
  # required; do not remove them without raising the minimum.
  if(TARGET CURL::libcurl)
    set(RBX_CURL_LINK_LIBRARIES CURL::libcurl)
  else()
    set(RBX_CURL_LINK_LIBRARIES ${CURL_LIBRARIES})
  endif()
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/android/arm/curl/curl-7.43.0" CURL_ROOT)
  include_directories("${CURL_ROOT}/include")
  link_directories("${CURL_ROOT}/lib")
endif()
