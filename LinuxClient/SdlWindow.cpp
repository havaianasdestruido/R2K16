#include "SdlWindow.h"

#include "SignalShutdown.h"

#ifndef RBX_LINUX_CLIENT_HAVE_SDL2

// Stub for builds without RBX_LINUX_CLIENT_SDL_WINDOW=ON. The
// shell stays exactly as truthful as before this step: --window
// is answered with "not compiled in" and the rebuild flag, never
// with a fake window or a silent success.

namespace RBX
{
namespace LinuxClient
{

bool sdlWindowCompiledIn()
{
    return false;
}

WindowResult runDiagnosticWindow(int /*timeoutMs*/)
{
    // A termination signal that arrived during startup outranks
    // "not compiled in": the user asked the shell to stop, and
    // reporting anything else would misstate why it exited.
    const int signo = checkTerminationSignal();
    if (signo > 0)
    {
        WindowResult result;
        result.status = kWindowTerminatedBySignal;
        result.terminationSignal = signo;
        result.message = std::string("shutting down gracefully on ") +
            terminationSignalName(signo) +
            " (no window was opened; send it again to force)";
        return result;
    }

    WindowResult result;
    result.status = kWindowNotCompiledIn;
    result.message =
        "the SDL2 window is not compiled into this build; "
        "rebuild with -DRBX_BUILD_LINUX_CLIENT=ON "
        "-DRBX_LINUX_CLIENT_SDL_WINDOW=ON (requires SDL2 "
        "development files) to enable --window";
    return result;
}

} // namespace LinuxClient
} // namespace RBX

#else // RBX_LINUX_CLIENT_HAVE_SDL2

#include <SDL.h>

#include <sstream>

namespace RBX
{
namespace LinuxClient
{
namespace
{

/// Owns SDL initialisation and the window so every return path
/// destroys the window and shuts SDL down, in that order.
struct SdlGuard
{
    SdlGuard() : window(NULL), initialised(false) {}
    ~SdlGuard()
    {
        if (window != NULL)
            SDL_DestroyWindow(window);
        if (initialised)
            SDL_Quit();
    }

    SDL_Window* window;
    bool initialised;

private:
    SdlGuard(const SdlGuard&);
    SdlGuard& operator=(const SdlGuard&);
};

WindowResult failure(const std::string& what)
{
    WindowResult result;
    result.status = kWindowFailed;
    result.message = what + ": " + SDL_GetError();
    return result;
}

/// Clear the window surface to one solid colour and present it.
/// This proves the window mapped and can be presented; it is
/// deliberately not a renderer -- no scene, no DataModel, no
/// engine draw calls exist yet. Re-run on resize/expose because
/// the surface is invalidated by both. A surface failure (some
/// drivers) is not fatal: the window and event pump are the
/// thing being proven.
void fillWindow(SDL_Window* window)
{
    SDL_Surface* surface = SDL_GetWindowSurface(window);
    if (surface == NULL)
        return;
    const Uint32 colour =
        SDL_MapRGB(surface->format, 32, 36, 44);
    SDL_FillRect(surface, NULL, colour);
    SDL_UpdateWindowSurface(window);
}

bool isCloseKey(const SDL_Event& event)
{
    if (event.type != SDL_KEYDOWN || event.key.repeat != 0)
        return false;
    return event.key.keysym.sym == SDLK_ESCAPE ||
           event.key.keysym.sym == SDLK_q;
}

} // namespace

bool sdlWindowCompiledIn()
{
    return true;
}

WindowResult runDiagnosticWindow(int timeoutMs)
{
    // A termination signal that arrived during startup
    // stops the shell before SDL starts; opening a window just
    // to close it would misstate the shutdown.
    const int earlySigno = checkTerminationSignal();
    if (earlySigno > 0)
    {
        WindowResult result;
        result.status = kWindowTerminatedBySignal;
        result.terminationSignal = earlySigno;
        result.message = std::string("shutting down gracefully on ") +
            terminationSignalName(earlySigno) +
            " (no window was opened; send it again to force)";
        return result;
    }

    SdlGuard guard;

    // While the Phase 26 policy is installed, SIGINT/SIGTERM are
    // blocked onto its signalfd and the pump below owns them;
    // SDL's own handlers for those signals must not also be
    // installed, or they would sit behind the block and then
    // fight the released second signal. When policy installation
    // failed, the hint is left alone and SDL's handler remains
    // the graceful fallback (it converts the signal to SDL_QUIT).
    if (signalShutdownInstalled())
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");

    // Video only: no audio subsystem, no joystick/gamecontroller,
    // nothing the shell cannot honour yet.
    if (SDL_Init(SDL_INIT_VIDEO) != 0)
        return failure("SDL_Init(SDL_INIT_VIDEO) failed");
    guard.initialised = true;

    // No SDL_WINDOW_OPENGL: no graphics context is created and
    // none is implied. The title says what the window is so a
    // screenshot of it cannot be mistaken for a running client.
    guard.window = SDL_CreateWindow(
        "RobloxPlayer (Phase 50 shell: diagnostic window, "
        "no engine yet)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 540,
        SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE);
    if (guard.window == NULL)
        return failure("SDL_CreateWindow failed");

    fillWindow(guard.window);

    const Uint32 startTicks = SDL_GetTicks();
    unsigned eventsSeen = 0;
    bool closedByTimeout = false;
    int terminationSignal = 0;

    for (;;)
    {
        // Phase 26 checkpoint: SIGINT/SIGTERM are blocked, so
        // they cannot interrupt SDL_WaitEventTimeout below; the
        // wait slices (250 ms, or the remaining smoke timeout)
        // bound how long a shutdown request waits, and this
        // check at the top of every iteration -- after every
        // event and every slice -- is where it is accepted.
        // Accepting releases both signals, so a second one kills
        // the teardown below if it hangs.
        terminationSignal = checkTerminationSignal();
        if (terminationSignal > 0)
            break;

        int waitMs = 250;
        if (timeoutMs > 0)
        {
            // Unsigned subtraction stays correct across the
            // Uint32 tick wrap for any timeout under ~49 days;
            // the parser caps it at one hour.
            const Uint32 elapsed = SDL_GetTicks() - startTicks;
            if (elapsed >= static_cast<Uint32>(timeoutMs))
            {
                closedByTimeout = true;
                break;
            }
            const int remaining =
                timeoutMs - static_cast<int>(elapsed);
            if (remaining < waitMs)
                waitMs = remaining;
        }

        // Blocking wait, not a spin: close/Escape are answered
        // the moment the event arrives and an idle diagnostic
        // window costs no CPU.
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, waitMs) == 0)
            continue; // Timed out slice; re-check the deadline.

        ++eventsSeen;

        if (event.type == SDL_QUIT || isCloseKey(event))
            break;
        if (event.type == SDL_WINDOWEVENT &&
            event.window.windowID ==
                SDL_GetWindowID(guard.window))
        {
            if (event.window.event == SDL_WINDOWEVENT_CLOSE)
                break;
            if (event.window.event ==
                    SDL_WINDOWEVENT_RESIZED ||
                event.window.event ==
                    SDL_WINDOWEVENT_SIZE_CHANGED ||
                event.window.event == SDL_WINDOWEVENT_EXPOSED)
                fillWindow(guard.window);
        }
    }

    std::ostringstream message;
    WindowResult result;
    if (terminationSignal > 0)
    {
        message << "diagnostic SDL2 window closed gracefully on "
                << terminationSignalName(terminationSignal)
                << " (" << eventsSeen
                << " event(s) pumped; send it again to force); "
                << "no DataModel, place loading or engine "
                   "rendering ran";
        result.status = kWindowTerminatedBySignal;
        result.terminationSignal = terminationSignal;
    }
    else
    {
        message << "diagnostic SDL2 window closed cleanly ("
                << (closedByTimeout ? "timeout elapsed"
                                    : "closed by user")
                << ", " << eventsSeen << " event(s) pumped); "
                << "no DataModel, place loading or engine "
                   "rendering ran";
        result.status = kWindowClosedCleanly;
    }
    result.message = message.str();
    result.eventsSeen = eventsSeen;
    return result;
    // guard destroys the window and quits SDL here.
}

} // namespace LinuxClient
} // namespace RBX

#endif // RBX_LINUX_CLIENT_HAVE_SDL2
