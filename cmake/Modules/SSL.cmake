# Linux: system OpenSSL. The contrib path below is an Android build and must
# never be used on Linux desktop (see PHASES.md Phase 11).
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # COMPONENTS is load-bearing: without it FindOpenSSL only requires
  # the crypto library, so a system with libcrypto but no libssl would
  # pass REQUIRED here and only fail at link time, with
  # RBX_OPENSSL_LINK_LIBRARIES silently missing ssl. Components exist
  # since CMake 3.12, which is the Linux floor in the root CMakeLists.
  find_package(OpenSSL REQUIRED COMPONENTS SSL Crypto)
  include_directories(${OPENSSL_INCLUDE_DIR})
  # Link list for the root CMakeLists.txt to add to the roblox target.
  # Both libraries, matching the Android link line (libssl + libcrypto).
  # Guarded with TARGET so older CMake without the imported targets falls
  # back to the legacy variable list.
  if(TARGET OpenSSL::SSL AND TARGET OpenSSL::Crypto)
    set(RBX_OPENSSL_LINK_LIBRARIES OpenSSL::SSL OpenSSL::Crypto)
  else()
    set(RBX_OPENSSL_LINK_LIBRARIES ${OPENSSL_LIBRARIES})
  endif()
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/android/arm/openssl/openssl-1.0.2c" SSL_ROOT)
  include_directories("${SSL_ROOT}/include")
  link_directories("${SSL_ROOT}/lib")
endif()
