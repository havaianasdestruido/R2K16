# Linux OpenAL Soft backend core (Phase 15/16), as a narrow OBJECT
# library in its own directory -- the ClientShared pattern. The sound
# interface it will eventually serve lives in App/include/util/
# (SoundService.h, SoundChannel.h, SoundEffect.h, Sound.h) and its
# implementations in App/util/*.cpp, but those still name FMOD types
# in their headers, so this backend is a standalone, FMOD-free nucleus
# (device/context, PCM buffer, 3D source) and is not called by
# SoundService yet. See OpenALBackend.h for the exact scope and the
# loudly-failing not-implemented parts (decoding, EFX reverb/
# distortion).
#
# Only built on Linux with the OpenAL backend selected
# (cmake/Modules/OpenAL.cmake sets RBX_AUDIO_OPENAL; the root
# CMakeLists.txt includes that module before add_subdirectory of this
# directory). Other platforms and RBX_AUDIO_BACKEND=none/fmod create
# no target here and are untouched.
#
# The objects reach the final roblox library through the root
# CMakeLists.txt (RBX_OBJECT_LIBRARIES + RBX_OPENAL_LINK_LIBRARIES),
# the same wiring ClientShared uses; until that root change lands this
# target still compiles as part of the default build, so the source is
# at least compile-checked on Linux.
if(RBX_LINUX AND RBX_AUDIO_OPENAL)
  add_library(SoundOpenAL OBJECT OpenALBackend.cpp OpenALBackend.h)
  # Objects land in the shared roblox library; without PIC the link
  # only works by relocation luck on x86_64 and fails on arm64.
  set_target_properties(SoundOpenAL PROPERTIES
    POSITION_INDEPENDENT_CODE ON)
endif()
