# Linux: system Boost (distro package). Other platforms keep the contrib tree.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Boost REQUIRED)
  include_directories(${Boost_INCLUDE_DIRS})
  set(boost_ROOT "${Boost_INCLUDE_DIRS}")
else()
  file(TO_CMAKE_PATH "${CONTRIB_PATH}/boost_1_55_0" boost_ROOT)
  include_directories("${boost_ROOT}/include")
endif()
