# RandomConstant.h / RBX_BUILDSEED generation.
#
# App/include/security/RandomConstant.h is deliberately not in the
# repository: .gitignore lists it (and App/AlreadyBuiltRandomConstant.h)
# because the original build generated it per build. It defines
# RBX_BUILDSEED, the compile-time constant behind LINE_RAND1/LINE_RAND4
# (App/include/v8datamodel/HackDefines.h), RBX_JUNK
# (App/include/security/JunkCode.h) and the pointer-offset obfuscation
# in App/include/security/ApiSecurity.h. Every translation unit in one
# build must see the same value -- a setHackFlagVmp<LINE_RAND4> in one
# TU and the matching getHackFlag in another only agree if the seed
# agrees -- so the value is chosen once per build tree, never per TU
# (no __TIME__/__DATE__) and never re-rolled on reconfigure (that would
# mix seeds across incrementally rebuilt objects).
#
# Behaviour, in order:
#   1. If the source-tree header exists (an external/per-platform
#      generation step put it there, as before), it is used untouched
#      and nothing is generated. Platforms with their own generation
#      keep building exactly as they did.
#   2. Otherwise a header is generated into the build tree at
#      generated/include/security/RandomConstant.h and that directory
#      is added to the include path here, in root scope before any
#      add_subdirectory(), so App/Base/Network/ClientShared/Studio
#      targets all resolve "security/RandomConstant.h" to the same
#      file. The seed is random per build tree and then pinned in the
#      CMake cache; deleting the build tree (or the cache entry) is
#      what re-rolls it, matching the old AlreadyBuilt marker.
#   3. -DRBX_BUILDSEED=<value> pins the seed explicitly (reproducible
#      builds, bisecting a seed-dependent bug). Decimal or 0x hex.
#
# The seed is obfuscation, not a secret and not a security boundary:
# it only spreads hack-flag keys and junk-code selection per build.
# A known seed (case 3, or reading the generated header) weakens that
# spreading and nothing else; no golden hash or server check depends
# on it, and Studio (the offline priority) runs with the hack-flag
# templates as plain flag ORs off Windows anyway.
#
# Seed constraints from the consumers: (seed & 0xFF) and
# (seed & 0x3FFFF) must be non-zero or LINE_RAND1/LINE_RAND4 collapse
# to 0 at every line. Generated seeds force an odd low nibble, which
# guarantees both; an explicit override is validated against both.

set(RBX_RANDOM_CONSTANT_SOURCE_HEADER
  "${CMAKE_SOURCE_DIR}/App/include/security/RandomConstant.h")

if(EXISTS "${RBX_RANDOM_CONSTANT_SOURCE_HEADER}")
  set(RBX_RANDOM_CONSTANT_HEADER "${RBX_RANDOM_CONSTANT_SOURCE_HEADER}"
    CACHE INTERNAL "RandomConstant.h used by this build")
  message(STATUS
    "RandomConstant: using existing ${RBX_RANDOM_CONSTANT_SOURCE_HEADER}")
else()
  set(RBX_BUILDSEED "" CACHE STRING
    "Pin RBX_BUILDSEED (decimal or 0x hex); empty generates one per build tree")

  if(NOT RBX_BUILDSEED STREQUAL "")
    set(_rbx_seed "${RBX_BUILDSEED}")
  else()
    if(NOT RBX_BUILDSEED_GENERATED)
      string(RANDOM LENGTH 7 ALPHABET 0123456789abcdef _rbx_seed_hi)
      string(RANDOM LENGTH 1 ALPHABET 13579bdf _rbx_seed_lo)
      set(RBX_BUILDSEED_GENERATED "0x${_rbx_seed_hi}${_rbx_seed_lo}"
        CACHE INTERNAL "Generated RBX_BUILDSEED for this build tree")
    endif()
    set(_rbx_seed "${RBX_BUILDSEED_GENERATED}")
  endif()

  if(NOT _rbx_seed MATCHES "^(0[xX][0-9a-fA-F]+|[0-9]+)$")
    message(FATAL_ERROR
      "RBX_BUILDSEED '${_rbx_seed}' is not a decimal or 0x-hex integer")
  endif()
  math(EXPR _rbx_seed_value "${_rbx_seed}")
  math(EXPR _rbx_seed_low_byte "${_rbx_seed_value} & 255")
  math(EXPR _rbx_seed_low_18 "${_rbx_seed_value} & 262143")
  if(_rbx_seed_value LESS 1 OR _rbx_seed_value GREATER 4294967295
     OR _rbx_seed_low_byte EQUAL 0 OR _rbx_seed_low_18 EQUAL 0)
    message(FATAL_ERROR
      "RBX_BUILDSEED '${_rbx_seed}' is unusable: it must fit in 32 bits "
      "with (seed & 0xFF) and (seed & 0x3FFFF) non-zero, or "
      "LINE_RAND1/LINE_RAND4 collapse to 0")
  endif()

  set(RBX_RANDOM_CONSTANT_SEED "${_rbx_seed}")
  set(RBX_RANDOM_CONSTANT_HEADER
    "${CMAKE_BINARY_DIR}/generated/include/security/RandomConstant.h"
    CACHE INTERNAL "RandomConstant.h used by this build")
  configure_file(
    "${CMAKE_SOURCE_DIR}/cmake/Modules/RandomConstant.h.in"
    "${RBX_RANDOM_CONSTANT_HEADER}"
    @ONLY)
  include_directories("${CMAKE_BINARY_DIR}/generated/include")
  message(STATUS
    "RandomConstant: generated ${RBX_RANDOM_CONSTANT_HEADER} "
    "(RBX_BUILDSEED=${_rbx_seed})")
endif()
