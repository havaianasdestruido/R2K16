# Linux: system OpenSSL. The contrib path below is an Android build and must
# never be used on Linux desktop (see PHASES.md Phase 11).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(OpenSSL REQUIRED)
  include_directories(${OPENSSL_INCLUDE_DIR})
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/android/arm/openssl/openssl-1.0.2c" SSL_ROOT)
  include_directories("${SSL_ROOT}/include")
  link_directories("${SSL_ROOT}/lib")
endif()
