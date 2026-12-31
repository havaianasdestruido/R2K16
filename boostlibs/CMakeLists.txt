# On Linux, Boost comes from the system (distro package) via
# cmake/Modules/Boost.cmake, which sets boost_ROOT to the system
# include directory. The vendored-source list below therefore cannot
# work on Linux: ${boost_ROOT}/libs/.../*.cpp (including the
# Windows-only windows_file_codecvt.cpp) do not exist in a distro
# -dev package, and globbing ${boost_ROOT}/include/*.h would pull
# distro headers into this target. So on Linux boostlibs compiles
# no Boost sources at all; the compiled components (chrono,
# iostreams, filesystem, thread, system) must be linked from the
# system Boost instead -- that link side belongs to the root
# CMakeLists (Phase 9/10), not to this directory.
#
# The empty OBJECT target below exists only because the root
# CMakeLists still references $<TARGET_OBJECTS:boost>
# unconditionally; removing that reference (and linking the system
# Boost component libraries) lets this whole directory be skipped
# on Linux. The generated translation unit is empty on purpose: it
# provides no Boost functionality and fakes none.
# Other platforms are unchanged.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  include(Boost)
  message(STATUS "boostlibs: system Boost on Linux, no vendored sources compiled")
  file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/boostlibs_linux_empty.cpp"
    "// Intentionally empty: system Boost is used on Linux; see boostlibs/CMakeLists.txt.\n")
  add_library(boost OBJECT
    "${CMAKE_CURRENT_BINARY_DIR}/boostlibs_linux_empty.cpp")
else()
  include(Boost)

  message(STATUS "boost_ROOT=${boost_ROOT}")

  file(GLOB_RECURSE HEADERS "${boost_ROOT}/include/*.h")

  list(APPEND SOURCES "${boost_ROOT}/libs/chrono/src/chrono.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/chrono/src/process_cpu_clocks.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/chrono/src/thread_clock.cpp")

  list(APPEND SOURCES "${boost_ROOT}/libs/iostreams/src/file_descriptor.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/iostreams/src/gzip.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/iostreams/src/mapped_file.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/iostreams/src/zlib.cpp")

  list(APPEND SOURCES "${boost_ROOT}/libs/signals/src/connection.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/signals/src/named_slot_map.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/signals/src/signal_base.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/signals/src/slot.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/signals/src/trackable.cpp")

  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/codecvt_error_category.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/operations.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/path.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/path_traits.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/portability.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/unique_path.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/utf8_codecvt_facet.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/filesystem/src/windows_file_codecvt.cpp")

  list(APPEND SOURCES "${boost_ROOT}/libs/thread/src/future.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/thread/src/pthread/once.cpp")
  list(APPEND SOURCES "${boost_ROOT}/libs/thread/src/pthread/thread.cpp")

  list(APPEND SOURCES "${boost_ROOT}/libs/system/src/error_code.cpp")

  add_library(boost OBJECT ${SOURCES} ${HEADERS})
endif()
