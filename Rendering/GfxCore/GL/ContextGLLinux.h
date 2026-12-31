#pragma once

namespace RBX
{
namespace Graphics
{

// Native window description handed to ContextGL::create on Linux.
//
// ContextGL::create takes a single void* (see ContextGL.h). Win32 casts it
// to HWND and Android to ANativeWindow*, but Linux has two window systems
// and EGL needs both the native display and the native window, so on Linux
// the void* must point to a LinuxNativeWindow. The struct is copied by
// ContextGLLinux during creation; the caller keeps ownership of the native
// display/window and must keep them alive for the lifetime of the context
// (the same lifetime rule the HWND/ANativeWindow callers already follow).
//
//   platform == Platform_X11:
//       display is an Xlib Display*, window is an X11 Window (XID) cast to
//       void* through uintptr_t.
//   platform == Platform_Wayland:
//       display is a wl_display*, window is a wl_egl_window* created by the
//       shell (Phase 50). Resizing the wl_egl_window on configure events is
//       the shell's job; ContextGLLinux only reports the EGL surface size.
//
// Passing NULL, or a platform value other than the two above, is an error:
// ContextGL::create throws instead of guessing a window system. There is no
// GLX fallback in Phase 40; if EGL cannot create a desktop-OpenGL context,
// creation fails with a clear error naming that fact.
struct LinuxNativeWindow
{
    enum Platform
    {
        Platform_X11,
        Platform_Wayland
    };

    Platform platform;
    void* display;
    void* window;

    LinuxNativeWindow()
        : platform(Platform_X11)
        , display(0)
        , window(0)
    {
    }

    LinuxNativeWindow(Platform platform_, void* display_, void* window_)
        : platform(platform_)
        , display(display_)
        , window(window_)
    {
    }
};

}
}
