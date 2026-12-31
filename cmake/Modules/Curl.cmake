# Linux: system libcurl. The contrib path below is an Android build.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(CURL REQUIRED)
  include_directories(${CURL_INCLUDE_DIRS})
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/android/arm/curl/curl-7.43.0" CURL_ROOT)
  include_directories("${CURL_ROOT}/include")
  link_directories("${CURL_ROOT}/lib")
endif()
