#include "ContextGL.h"
#include "ContextGLLinux.h"

#include "HeadersGL.h"

#include "rbx/Debug.h"

#include <EGL/egl.h>
#include <pthread.h>
#include <stdint.h>

LOGGROUP(Graphics)

FASTFLAG(DebugGraphicsGL)
FASTFLAG(GraphicsGL3)

namespace RBX
{
namespace Graphics
{

namespace
{

bool tryChooseConfig(EGLDisplay display, EGLConfig* config, int depthSize, int stencilSize)
{
    const EGLint attribs[] =
    {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        // Desktop OpenGL, not GLES: HeadersGL.h only defines GLES for
        // iOS/Android, so on Linux DeviceGL is compiled against GLEW and
        // desktop GL entry points (same branch as Win32).
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
        EGL_RED_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_DEPTH_SIZE, depthSize,
        EGL_STENCIL_SIZE, stencilSize,
        EGL_NONE
    };

    EGLint numConfigs = 0;
    if (!eglChooseConfig(display, attribs, config, 1, &numConfigs))
        return false;

    return numConfigs > 0;
}

EGLContext tryCreateContext(EGLDisplay display, EGLConfig config, bool coreProfile, bool debugContext)
{
    // EGL_CONTEXT_OPENGL_PROFILE_MASK / _CORE_PROFILE_BIT and
    // EGL_CONTEXT_OPENGL_DEBUG_BIT_KHR come from EGL_KHR_create_context;
    // Mesa and the NVIDIA driver both expose them. If a driver rejects the
    // attribute list, eglCreateContext fails and the caller retries with a
    // plainer list instead of pretending the request succeeded.
#ifndef EGL_CONTEXT_OPENGL_PROFILE_MASK
#define EGL_CONTEXT_OPENGL_PROFILE_MASK 0x30FD
#endif
#ifndef EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT
#define EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT 0x00000001
#endif
#ifndef EGL_CONTEXT_OPENGL_DEBUG_BIT_KHR
#define EGL_CONTEXT_OPENGL_DEBUG_BIT_KHR 0x00000001
#endif
#ifndef EGL_CONTEXT_MAJOR_VERSION
#define EGL_CONTEXT_MAJOR_VERSION 0x3098
#endif
#ifndef EGL_CONTEXT_MINOR_VERSION
#define EGL_CONTEXT_MINOR_VERSION 0x30FB
#endif
#ifndef EGL_CONTEXT_FLAGS_KHR
#define EGL_CONTEXT_FLAGS_KHR 0x30FC
#endif

    EGLint attribs[16];
    int ai = 0;

    if (coreProfile)
    {
        // Match the macOS GL3 path (NSOpenGLProfileVersion3_2Core) closely
        // enough for the glsl3 shader pack; 3.3 is the version Mesa/NVIDIA
        // expose universally for core contexts.
        attribs[ai++] = EGL_CONTEXT_MAJOR_VERSION;
        attribs[ai++] = 3;
        attribs[ai++] = EGL_CONTEXT_MINOR_VERSION;
        attribs[ai++] = 3;
        attribs[ai++] = EGL_CONTEXT_OPENGL_PROFILE_MASK;
        attribs[ai++] = EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT;
    }

    if (debugContext)
    {
        attribs[ai++] = EGL_CONTEXT_FLAGS_KHR;
        attribs[ai++] = EGL_CONTEXT_OPENGL_DEBUG_BIT_KHR;
    }

    attribs[ai++] = EGL_NONE;

    return eglCreateContext(display, config, EGL_NO_CONTEXT, attribs);
}

} // namespace

class ContextGLLinux: public ContextGL
{
public:
    ContextGLLinux(void* windowHandle)
        : nativeWindow()
        , display(EGL_NO_DISPLAY)
        , surface(EGL_NO_SURFACE)
        , context(EGL_NO_CONTEXT)
        , ownerThread(pthread_self())
    {
        if (!windowHandle)
            throw RBX::runtime_error("Error creating context: Linux ContextGL::create requires a LinuxNativeWindow* (X11 Display/Window or Wayland wl_display/wl_egl_window), got NULL");

        nativeWindow = *static_cast<const LinuxNativeWindow*>(windowHandle);

        if (nativeWindow.platform != LinuxNativeWindow::Platform_X11 &&
            nativeWindow.platform != LinuxNativeWindow::Platform_Wayland)
            throw RBX::runtime_error("Error creating context: unknown Linux window platform %d (expected X11 or Wayland)", (int)nativeWindow.platform);

        if (!nativeWindow.display || !nativeWindow.window)
            throw RBX::runtime_error("Error creating context: LinuxNativeWindow display/window must not be NULL (platform %d)", (int)nativeWindow.platform);

        // eglGetDisplay takes the native display (Xlib Display* or
        // wl_display*) on Mesa and NVIDIA EGL alike; the platform is
        // inferred from the pointer by the EGL implementation.
        display = eglGetDisplay((EGLNativeDisplayType)nativeWindow.display);
        if (display == EGL_NO_DISPLAY)
            throw RBX::runtime_error("Error creating context: eglGetDisplay %x (no GLX fallback in Phase 40)", eglGetError());

        if (!eglInitialize(display, 0, 0))
        {
            EGLint error = eglGetError();
            display = EGL_NO_DISPLAY;
            throw RBX::runtime_error("Error creating context: eglInitialize %x (no GLX fallback in Phase 40)", error);
        }

        // From here on, failures must release the EGL display reference
        // taken by eglInitialize; the destructor does not run for a
        // constructor that throws.
        try
        {
            createSurfaceAndContext();
        }
        catch (...)
        {
            destroyEglObjects();
            throw;
        }

        if (!eglMakeCurrent(display, surface, surface, context))
        {
            EGLint error = eglGetError();
            destroyEglObjects();
            throw RBX::runtime_error("Error creating context: eglMakeCurrent %x", error);
        }

        // Desktop GL through the vendored GLEW, exactly like Win32/macOS.
        // Whether the vendored GLEW loads core-profile entry points on
        // Mesa/NVIDIA is Phase 41's gate, not assumed here.
        glewInitRBX();

        // Vsync off by default, matching Win32 (wglSwapIntervalEXT(0)),
        // macOS (NSOpenGLCPSwapInterval 0) and Android (eglSwapInterval 0).
        // Frame pacing/vsync control is Phase 44/47. A failure here only
        // means the interval was clamped by the driver/compositor, so log
        // it instead of failing context creation.
        if (!eglSwapInterval(display, 0))
            FASTLOG1(FLog::Graphics, "eglSwapInterval(0) failed: %x (vsync may stay on)", eglGetError());

        EGLint width = 0;
        EGLint height = 0;
        eglQuerySurface(display, surface, EGL_WIDTH, &width);
        eglQuerySurface(display, surface, EGL_HEIGHT, &height);
        FASTLOG5(FLog::Graphics, "Initialized EGL desktop-GL context %p (surface %p, platform %d) with renderbuffer %dx%d",
            context, surface, (int)nativeWindow.platform, width, height);
    }

    ~ContextGLLinux()
    {
        // EGL contexts are bound per-thread. If the context is current on
        // this thread, unbind before destroying (Win32/macOS do the same);
        // if it is current on another thread, eglDestroyContext defers the
        // real destruction until it is unbound there, which we log because
        // DeviceGL is expected to destroy the context on its render thread.
        if (eglGetCurrentContext() == context)
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        else if (!pthread_equal(pthread_self(), ownerThread))
            FASTLOG(FLog::Graphics, "ContextGLLinux destroyed on a different thread than it was created on");

        destroyEglObjects();
    }

    virtual void setCurrent()
    {
        if (eglGetCurrentContext() != context)
        {
            // Fails (honestly, via the assert/log) if the context is still
            // current on another thread; EGL forbids one context being
            // current in two threads at once.
            EGLBoolean result = eglMakeCurrent(display, surface, surface, context);
            if (!result)
                FASTLOG1(FLog::Graphics, "eglMakeCurrent failed in setCurrent: %x", eglGetError());
            RBXASSERT(result);
        }
    }

    virtual void swapBuffers()
    {
        RBXASSERT(eglGetCurrentContext() == context);

        if (!eglSwapBuffers(display, surface))
        {
            // Surface/context loss (compositor restart, GPU reset) is not
            // recovered here; recreation policy belongs to the shell
            // (Phase 44/50). Log the real error instead of hiding it.
            FASTLOG1(FLog::Graphics, "eglSwapBuffers failed: %x", eglGetError());
            RBXASSERT(false);
        }
    }

    virtual unsigned int getMainFramebufferId()
    {
        // Default framebuffer, same as Win32/macOS/Android.
        return 0;
    }

    virtual bool isMainFramebufferRetina()
    {
        // No Retina-style backing-scale concept is reported yet; fractional
        // DPI scaling on X11/Wayland is Phase 44. Returning false matches
        // Win32/macOS today and means "surface pixels == reported size".
        return false;
    }

    virtual std::pair<unsigned int, unsigned int> updateMainFramebuffer(unsigned int width, unsigned int height)
    {
        // Report the actual EGL surface size (X11 resizes show up here
        // directly). On Wayland the shell owns wl_egl_window_resize, so
        // this reflects whatever size the shell last configured. If the
        // surface has no size yet (0x0 before the first Wayland configure),
        // that 0 is reported as-is rather than inventing dimensions.
        EGLint surfaceWidth = 0;
        EGLint surfaceHeight = 0;

        if (!eglQuerySurface(display, surface, EGL_WIDTH, &surfaceWidth) ||
            !eglQuerySurface(display, surface, EGL_HEIGHT, &surfaceHeight))
        {
            FASTLOG1(FLog::Graphics, "eglQuerySurface failed in updateMainFramebuffer: %x", eglGetError());
            return std::make_pair(width, height);
        }

        return std::make_pair((unsigned int)surfaceWidth, (unsigned int)surfaceHeight);
    }

private:
    void createSurfaceAndContext()
    {
        if (!eglBindAPI(EGL_OPENGL_API))
            throw RBX::runtime_error("Error creating context: eglBindAPI(EGL_OPENGL_API) %x - desktop OpenGL over EGL is required (no GLX fallback in Phase 40)", eglGetError());

        EGLConfig config = 0;

        // 24-bit depth + 8-bit stencil first (Win32 pixel format), then the
        // same degradation ladder Android uses.
        if (!tryChooseConfig(display, &config, 24, 8) &&
            !tryChooseConfig(display, &config, 24, 0) &&
            !tryChooseConfig(display, &config, 16, 0))
            throw RBX::runtime_error("Error creating context: could not find suitable EGL config (%x)", eglGetError());

        // X11: window is the XID. Wayland: window is the wl_egl_window*.
        // Both are passed through EGLNativeWindowType unchanged.
        EGLNativeWindowType nativeWindowHandle =
            (EGLNativeWindowType)(uintptr_t)nativeWindow.window;

        surface = eglCreateWindowSurface(display, config, nativeWindowHandle, 0);
        if (surface == EGL_NO_SURFACE)
            throw RBX::runtime_error("Error creating context: eglCreateWindowSurface %x", eglGetError());

        const bool wantCore = FFlag::GraphicsGL3;
        const bool wantDebug = FFlag::DebugGraphicsGL;

        context = tryCreateContext(display, config, wantCore, wantDebug);

        if (context == EGL_NO_CONTEXT && wantDebug)
        {
            // Debug contexts are best-effort on Win32 too (only when
            // WGLEW_ARB_create_context exists); retry without the flag and
            // say so in the log.
            FASTLOG1(FLog::Graphics, "EGL debug context creation failed (%x), retrying without debug flag", eglGetError());
            context = tryCreateContext(display, config, wantCore, false);
        }

        if (context == EGL_NO_CONTEXT && wantCore)
        {
            // Same fallback shape as macOS: core profile first, legacy
            // context if the driver refuses. Logged, not silent: caps and
            // the shader pack selection depend on what we actually got.
            FASTLOG1(FLog::Graphics, "EGL 3.3 core context creation failed (%x), falling back to legacy context", eglGetError());
            context = tryCreateContext(display, config, false, false);
        }

        if (context == EGL_NO_CONTEXT)
            throw RBX::runtime_error("Error creating context: eglCreateContext %x", eglGetError());
    }

    void destroyEglObjects()
    {
        if (display == EGL_NO_DISPLAY)
            return;

        if (context != EGL_NO_CONTEXT)
        {
            eglDestroyContext(display, context);
            context = EGL_NO_CONTEXT;
        }

        if (surface != EGL_NO_SURFACE)
        {
            eglDestroySurface(display, surface);
            surface = EGL_NO_SURFACE;
        }

        // Pairs with the eglInitialize in the constructor. EGL refcounts
        // initialize/terminate per display, so this does not tear down a
        // display the shell also initialized.
        eglTerminate(display);
        display = EGL_NO_DISPLAY;
    }

    LinuxNativeWindow nativeWindow;
    EGLDisplay display;
    EGLSurface surface;
    EGLContext context;
    pthread_t ownerThread;
};

ContextGL* ContextGL::create(void* windowHandle)
{
    return new ContextGLLinux(windowHandle);
}

}
}
