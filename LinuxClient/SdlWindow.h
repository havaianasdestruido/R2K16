#pragma once

// Minimal SDL2 window for the Phase 50 LinuxClient shell.
//
// What this is: a real SDL2 window that opens, pumps events and
// closes cleanly, so the windowing layer the future client will
// sit on can be exercised on its own. What it is not: a client.
// There is no DataModel, no place loading, no engine rendering
// (the window surface is cleared to one solid colour so a mapped
// window is distinguishable from a broken one -- that fill is not
// a renderer and nothing here claims otherwise), no input beyond
// close/Escape/Q, no audio, no networking, no authentication.
// The Phase 50 gate (empty baseplate opens and renders) is not
// met by this code.
//
// The window is opt-in twice over: it is only compiled in when
// RBX_LINUX_CLIENT_SDL_WINDOW=ON (LinuxClient/CMakeLists.txt,
// which then requires SDL2 and defines
// RBX_LINUX_CLIENT_HAVE_SDL2), and it only opens when the user
// passes --window (ShellOptions.h). Without the compile-time
// opt-in this header still declares the same entry points and
// SdlWindow.cpp provides a stub that reports "not compiled in"
// instead of pretending, so main.cpp needs no #ifdefs and a
// default RBX_BUILD_LINUX_CLIENT=ON build gains no SDL2
// dependency.
//
// Signals (Phase 26 adoption, SignalShutdown.h): main() installs
// the policy before the window opens, so SIGPIPE is ignored and
// SIGINT/SIGTERM arrive on a signalfd instead of killing the
// shell mid-teardown. The pump below checks that fd on every
// iteration -- its existing 250 ms blocking-wait slices bound
// the shutdown latency, with no spin and no extra thread -- and
// on a signal destroys the window, quits SDL and reports
// kWindowTerminatedBySignal; main() then uninstalls the crash
// reporter and the policy and exits 128 + signo. The first
// signal releases both, so a second one kills a teardown that
// hangs. SDL's own SIGINT/SIGTERM handlers are disabled while
// the policy is installed so they cannot fight the signalfd;
// when policy installation failed they stay as the graceful
// fallback they already were (SDL converts them to SDL_QUIT).

#include <string>

namespace RBX
{
namespace LinuxClient
{

enum WindowStatus
{
    /// Window opened, events pumped, closed cleanly (window
    /// close, Escape/Q, or the diagnostic timeout elapsed).
    kWindowClosedCleanly,
    /// Built without RBX_LINUX_CLIENT_SDL_WINDOW; no window was
    /// attempted. Distinct from a failure so the shell can keep
    /// its not-implemented exit code for this case.
    kWindowNotCompiledIn,
    /// SDL2 is compiled in but initialisation or window creation
    /// failed (for example no display); message carries
    /// SDL_GetError().
    kWindowFailed,
    /// A SIGINT/SIGTERM arrived (before or while the window was
    /// open) and the shell shut down gracefully through the
    /// Phase 26 policy instead of being killed by it.
    /// terminationSignal carries which one; main() exits
    /// 128 + terminationSignal after teardown.
    kWindowTerminatedBySignal
};

struct WindowResult
{
    WindowResult()
        : status(kWindowFailed), eventsSeen(0), terminationSignal(0)
    {
    }

    WindowStatus status;
    /// Human-readable outcome for stderr; never empty.
    std::string message;
    /// SDL events pumped before closing; 0 when no window ran.
    unsigned eventsSeen;
    /// SIGINT/SIGTERM when status is kWindowTerminatedBySignal,
    /// else 0.
    int terminationSignal;
};

/// True when this binary was built with the SDL2 window compiled
/// in. The capability declaration in ShellOptions.cpp keys off
/// the same define, so --capabilities and this answer agree.
bool sdlWindowCompiledIn();

/// Open the diagnostic window and pump events until the user
/// closes it (window close button, Escape or Q) or, when
/// timeoutMs > 0, until that many milliseconds elapse -- the
/// timeout exists so CI/smoke runs can prove open/pump/close
/// without a human. timeoutMs == 0 waits for the user. The
/// window is destroyed and SDL shut down on every path,
/// including a SIGINT/SIGTERM shutdown (above).
WindowResult runDiagnosticWindow(int timeoutMs);

} // namespace LinuxClient
} // namespace RBX
