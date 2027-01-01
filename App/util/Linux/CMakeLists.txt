# Linux OpenAL Soft backend core (Phase 15/16), as a narrow OBJECT
# library in its own directory -- the ClientShared pattern. It serves
# the neutral sound interface in App/include/util/SoundBackend.h
# (SoundService and friends name no FMOD types anymore; the FMOD and
# none backends live in App/util/SoundBackend{Fmod,None}.cpp), and
# AudioDecode.{cpp,h} is the system-libsndfile decoder
# (cmake/Modules/SndFile.cmake, docs/linux-audio-decode.md), compiled
# into the same OBJECT library but not yet called by OpenALBackend:
# createSoundFromMemory/createStreamFromFile still fail loudly until
# the decode -> loadPcm call is wired. See OpenALBackend.h for the
# exact scope and the loudly-failing not-implemented parts (EFX
# reverb/distortion).
#
# Only built on Linux with the OpenAL backend selected
# (cmake/Modules/OpenAL.cmake sets RBX_AUDIO_OPENAL; the root
# CMakeLists.txt includes that module before add_subdirectory of this
# directory). Other platforms and RBX_AUDIO_BACKEND=none/fmod create
# no target here and are untouched.
#
# The objects reach the final roblox library through the root
# CMakeLists.txt (RBX_OBJECT_LIBRARIES + RBX_OPENAL_LINK_LIBRARIES +
# RBX_SNDFILE_LINK_LIBRARIES), the same wiring ClientShared uses.
if(RBX_LINUX AND RBX_AUDIO_OPENAL)
  add_library(SoundOpenAL OBJECT OpenALBackend.cpp OpenALBackend.h
    AudioDecode.cpp AudioDecode.h)
  # Objects land in the shared roblox library; without PIC the link
  # only works by relocation luck on x86_64 and fails on arm64.
  set_target_properties(SoundOpenAL PROPERTIES
    POSITION_INDEPENDENT_CODE ON)
endif()
