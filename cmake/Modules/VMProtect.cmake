# VMProtect is a Windows-only packer/protector (contrib VMProtectWin tree).
# On Linux there is no VMProtect and no equivalent is substituted here:
# this module is an explicit no-op so that the unconditional
# include(VMProtect) sites (App/CMakeLists.txt, Network/CMakeLists.txt)
# configure without injecting a bogus "/VMProtectWin" include path when
# CONTRIB_PATH is unset. This does not stub or fake any protection; if
# first-party code ever calls VMProtect APIs, it will fail to compile on
# Linux and that call site needs a real platform decision (Phase 38).
# Other platforms are unchanged.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(vmprotect_ROOT "")
  message(STATUS "VMProtect: Windows-only, skipped on Linux (no-op)")
else()
  set(vmprotect_ROOT "${CONTRIB_PATH}/VMProtectWin")
  include_directories("${vmprotect_ROOT}")
endif()
