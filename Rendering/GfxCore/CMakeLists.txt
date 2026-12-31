include(Rendering)

include_project_files(GfxCore "*")

include_directories(include)
include_directories(glew)
include_directories(GL)

if(ANDROID)
  list(APPEND SOURCES GL/ContextGLAndroid.cpp)
elseif(WIN32)
  list(APPEND SOURCES GL/ContextGLWin32.cpp)
elseif(APPLE)
  # The tree has ContextGLMac.mm (NSGL, unguarded) and ContextGLiOS.mm
  # (EAGL, guarded by RBX_PLATFORM_IOS); the old ContextGLEAGL.mm /
  # ContextGLNSGL.mm names do not exist. Exactly one file must be compiled:
  # both define ContextGL::create.
  if(IOS OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
    list(APPEND SOURCES GL/ContextGLiOS.mm)
  else()
    list(APPEND SOURCES GL/ContextGLMac.mm)
  endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # ANDROID is matched first above, so this is desktop Linux only.
  list(APPEND SOURCES GL/ContextGLLinux.cpp)
  list(APPEND HEADERS GL/ContextGLLinux.h)
endif(ANDROID)

list(APPEND HEADERS GL/ContextGL.h)
list(APPEND HEADERS GL/DeviceGL.h)
list(APPEND HEADERS GL/FramebufferGL.h)
list(APPEND HEADERS GL/GeometryGL.h)
list(APPEND HEADERS GL/HeadersGL.h)
list(APPEND HEADERS GL/ShaderGL.h)
list(APPEND HEADERS GL/TextureGL.h)
list(APPEND HEADERS glew/GL/glew.h)
list(APPEND HEADERS glew/GL/glxew.h)
list(APPEND HEADERS glew/GL/wglew.h)
list(APPEND HEADERS include/GfxCore/Device.h)
list(APPEND HEADERS include/GfxCore/Framebuffer.h)
list(APPEND HEADERS include/GfxCore/Geometry.h)
list(APPEND HEADERS include/GfxCore/Resource.h)
list(APPEND HEADERS include/GfxCore/Shader.h)
list(APPEND HEADERS include/GfxCore/States.h)
list(APPEND HEADERS include/GfxCore/Texture.h)
list(APPEND HEADERS include/GfxCore/pix.h)

list(APPEND SOURCES Device.cpp)
list(APPEND SOURCES DeviceCreate.cpp)
list(APPEND SOURCES Framebuffer.cpp)
# CardboardVR is mobile-only (Phase 46, docs/linux-vr-decision.md): the
# file self-guards to an empty TU off iOS/Android
# (#if defined(RBX_PLATFORM_IOS) || defined(__ANDROID__)), and
# DeviceGL::createVR() only calls DeviceVRGL::createCardboard() under
# the same guard, returning NULL on desktop Linux -- honest VR absence,
# no fake headset stub. Drop the file from the desktop Linux source
# list instead of relying on the in-file guard alone. Every other
# platform is unchanged: Android/iOS keep the real backend, and
# Windows/macOS keep compiling the same (empty) TU as before. ANDROID
# is excluded from the Linux test, as in the OpenGL block below, so an
# Android toolchain can never lose the mobile backend.
if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID))
  list(APPEND SOURCES GL/CardboardVRGL.cpp)
endif()
# GearVR is likewise mobile-only and dead on desktop Linux (Phase 46,
# docs/linux-vr-decision.md): the whole GL/GearVRGL.cpp file is inside
# #if defined(__ANDROID__), includes the Android-only VrApi headers,
# and DeviceGL::createVR() never calls a Gear factory (DeviceGL.h
# declares only createCardboard()). Unlike CardboardVRGL.cpp it is not
# listed in SOURCES on any platform today, so there is no line to
# guard the Cardboard way -- and adding one under NOT-Linux would
# change the Android/Windows/macOS source lists, which must stay
# byte-identical. State the exclusion explicitly instead: remove it
# from the desktop Linux source list if it ever gets appended above
# (a no-op today), so the Linux build can never pick up the VrApi TU
# by accident. Android is excluded from the predicate, as above, and
# keeps the file exactly as it is.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
  list(REMOVE_ITEM SOURCES GL/GearVRGL.cpp)
endif()
list(APPEND SOURCES GL/DeviceContextGL.cpp)
list(APPEND SOURCES GL/DeviceGL.cpp)
list(APPEND SOURCES GL/FramebufferGL.cpp)
list(APPEND SOURCES GL/GeometryGL.cpp)
list(APPEND SOURCES GL/ShaderGL.cpp)
list(APPEND SOURCES GL/TextureGL.cpp)
list(APPEND SOURCES Geometry.cpp)
list(APPEND SOURCES Resource.cpp)
list(APPEND SOURCES Shader.cpp)
list(APPEND SOURCES States.cpp)
list(APPEND SOURCES Texture.cpp)
list(APPEND SOURCES glew/glew.cpp)
list(APPEND SOURCES pix.cpp)

add_library(GfxCore OBJECT ${SOURCES} ${HEADERS})

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT ANDROID)
  # ContextGLLinux uses EGL (desktop OpenGL) and the GL entry points come
  # from the vendored GLEW, which dlopens/loads libGL symbols at runtime on
  # some builds and links them on others; link both explicitly. No X11 or
  # Wayland client library is linked here: ContextGLLinux makes no Xlib or
  # libwayland calls (the shell owns the Display/wl_display and the
  # wl_egl_window, see GL/ContextGLLinux.h), so those dependencies belong
  # to the Phase 50 shell target, not GfxCore.
  # Prefer the imported targets from FindOpenGL; fall back to plain
  # library names on a system without the EGL development files. The
  # root CMakeLists now finds OpenGL (no components) in the root
  # scope, so OpenGL::GL is already visible here; this find only has
  # to add the EGL component for OpenGL::EGL. Do not ask for a GL
  # component: FindOpenGL has no such component (EGL/GLX/OpenGL are
  # the components), and requesting it made OpenGL_FOUND false and
  # kept the imported targets from being created, so this block
  # always fell back to plain EGL/GL names. Duplicate GL on the final
  # link line (root RBX_OPENGL_LINK_LIBRARIES plus this PUBLIC link)
  # is deduplicated by CMake.
  find_package(OpenGL QUIET COMPONENTS EGL)
  if(TARGET OpenGL::EGL AND TARGET OpenGL::GL)
    target_link_libraries(GfxCore PUBLIC OpenGL::EGL OpenGL::GL)
  else()
    target_link_libraries(GfxCore PUBLIC EGL GL)
  endif()
endif()
