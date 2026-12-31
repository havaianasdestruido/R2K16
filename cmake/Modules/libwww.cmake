# libwww: App/CMakeLists.txt compiles four libwww C sources
# (HTList.c, HTMemory.c, HTParse.c, HTString.c) from ${libwww_ROOT}
# unconditionally, so libwww cannot simply be dropped on Linux without
# also editing App's source list and proving no first-party code uses
# those symbols -- neither is established yet (Phase 18/30 audit).
# What can go is the contrib dependency: the repo already vendors
# w3c-libwww under Library/w3c-libwww (README: v5.4.2; the contrib
# path below says 5.4.0 -- discrepancy noted in
# docs/linux-dependencies.md), and the four sources plus their headers
# exist in Library/w3c-libwww/Library/src. On Linux, point libwww_ROOT
# at that vendored copy so configure needs no CONTRIB_PATH and App
# compiles exactly the same four files. Other platforms are unchanged.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  get_filename_component(libwww_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/../../Library/w3c-libwww/Library/src"
    ABSOLUTE)
  include_directories("${libwww_ROOT}")
  message(STATUS "libwww: using vendored copy at ${libwww_ROOT} on Linux")
else()
  set(libwww_ROOT "${CONTRIB_PATH}/w3c-libwww-5.4.0/Library/src")
  include_directories("${libwww_ROOT}")
endif()
