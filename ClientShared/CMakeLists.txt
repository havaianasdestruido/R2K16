list(APPEND HEADERS rapidjson/prettywriter.h)
list(APPEND HEADERS rapidjson/stringbuffer.h)
list(APPEND HEADERS rapidjson/reader.h)
list(APPEND HEADERS rapidjson/rapidjson.h)
list(APPEND HEADERS rapidjson/writer.h)
list(APPEND HEADERS rapidjson/document.h)
list(APPEND HEADERS rapidjson/internal/stack.h)
list(APPEND HEADERS rapidjson/internal/pow10.h)
list(APPEND HEADERS rapidjson/internal/strfunc.h)
list(APPEND HEADERS rapidjson/filestream.h)
list(APPEND HEADERS format_string.h)
list(APPEND HEADERS SimpleJSON.h)
list(APPEND HEADERS CountersClient.h)
list(APPEND HEADERS CookiesEngine.h)
list(APPEND HEADERS StringConv.h)
list(APPEND HEADERS RobloxServicesTools.h)
list(APPEND HEADERS InfluxDbHelper.h)
list(APPEND HEADERS SDLGameController.h)

list(APPEND SOURCES format_string.cpp)
list(APPEND SOURCES Win/CookiesEngine.cpp)
list(APPEND SOURCES RobloxServicesTools.cpp)
list(APPEND SOURCES CountersClient.cpp)
list(APPEND SOURCES Mobile/CookiesEngine.cpp)
list(APPEND SOURCES Linux/CookiesEngine.cpp)
list(APPEND SOURCES DataModelSerialize.cpp)
list(APPEND SOURCES StringConv.cpp)
list(APPEND SOURCES DataModelEmptySerialize.cpp)
list(APPEND SOURCES SimpleJSON.cpp)
list(APPEND SOURCES Mac/CookiesEngine.cpp)
list(APPEND SOURCES InfluxDbHelper.cpp)
list(APPEND SOURCES SDLGameController.cpp)

# Will not be built, but it will list all project files in the IDE.
add_custom_target(ClientShared_unbuilt SOURCES ${SOURCES} ${HEADERS})

# Linux: SDLGameController.cpp (the SDL2 gamepad/haptics glue, Phase 52)
# was in no CMake target at all, so nothing compiled it on any platform.
# ClientShared as a whole cannot become an OBJECT library: the list above
# mixes the Win/Mac/Mobile CookiesEngine.cpp implementations, and other
# sources already reach the build through other modules
# (DataModelSerialize.cpp/RobloxServicesTools.cpp via App,
# Mobile/CookiesEngine.cpp via Base), so compiling the whole list would
# duplicate symbols. Linux therefore gets a narrow OBJECT library with
# only the gamepad source and the Linux CookiesEngine (Phase 55 file
# step: XDG owner-only storage replacing the Mobile stub, whose every
# operation silently returned empty/-1). Other platforms are untouched.
#
# WARNING, duplicate symbols: Base/CMakeLists.txt still compiles
# ../ClientShared/Mobile/CookiesEngine.cpp, so the ClientShared OBJECT
# library must NOT be linked into the final `roblox` library until Base
# switches that line to ../ClientShared/Linux/CookiesEngine.cpp on
# RBX_LINUX in the same change. Until then this target is compile-check
# only for both sources. CookiesEngine's convert_s2w/convert_w2s come
# from ClientShared/format_string.cpp, already compiled via Base.
#
# The objects are not linked into the final `roblox` library yet: that
# wiring lives in the root CMakeLists.txt (RBX_OBJECT_LIBRARIES) together
# with linking the system SDL2, and is a separate change there:
#   if(RBX_LINUX)
#     list(APPEND RBX_OBJECT_LIBRARIES $<TARGET_OBJECTS:ClientShared>)
#   endif()
# Until then this target still compiles as part of the default build, so
# the sources are at least compile-checked on Linux.
if(RBX_LINUX)
  # App/include + Base/include: SDLGameController.cpp includes stdafx.h,
  # util/KeyCode.h and v8datamodel/*.h. Same pattern Network uses.
  include(App)
  # System SDL2 (cmake/Modules/SDL2.cmake). The root file already
  # includes it before add_subdirectory(ClientShared); repeating it here
  # keeps this directory's requirement explicit.
  include(SDL2)

  add_library(ClientShared OBJECT SDLGameController.cpp SDLGameController.h Linux/CookiesEngine.cpp CookiesEngine.h)
endif()
