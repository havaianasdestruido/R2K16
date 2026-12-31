# R2K16 on Linux — rendering and OS integration inventory

Status: **inventory only**. Nothing in this document is implemented for
Linux yet, and no Linux build, render, or test result is claimed here.
It maps what exists in the tree (branch `linux-main`, read via the GitHub
API on 2026-12-31) against Blocks E and F of `PHASES.md` (Phases 40–59),
module by module, so each phase starts from a known file list instead of
rediscovering it. Phase numbers below are the phase that is expected to
resolve each gap; the exit gates quoted are from `PHASES.md`, not results.

## Summary

| Area | Exists today | Missing for Linux | Phase |
| --- | --- | --- | --- |
| GL context | Android (EGL), Win32 (WGL), iOS (EAGL), macOS (NSGL) | `ContextGLLinux` (EGL preferred, GLX fallback) | 40 |
| GfxCore GL backend | `DeviceGL`/`FramebufferGL`/`GeometryGL`/`TextureGL`/`ShaderGL`, vendored GLEW | Desktop-GL (non-GLES) compile, core-profile loading | 41 |
| D3D9 / D3D11 | Full backends, Windows/Durango only | Nothing — excluded from the Linux build graph | 49 (grep gate) |
| Shaders | Precompiled packs (`glsl`, `glsl3`, `glsles`, `glsles3`), `ShaderCompiler` source + prebuilt binaries | Real Linux path in `buildshaders.sh` (today a no-op), Mesa compile proof, XDG shader cache | 42 |
| Scene rendering | `GfxRender`, `RbxG3D`, `AppDraw`, `GfxBase`, `g3d` | Build + screenshot diff vs Windows on Linux GL | 43 |
| Window system | Win32 shell (`WindowsClient/`) only | Resize/fullscreen/vsync/DPI/multi-monitor on X11 + Wayland | 44 (shell: 50) |
| Textures/meshes | `TextureManager`, `MeshContentProvider` paths in engine | Linux filesystem paths, format coverage proof | 45 |
| VR | `LibOVR`, `OpenVR`, `VrApi`, Cardboard/Gear VR GL, Oculus/OpenVR D3D11 | Optional-at-build-time, honest absence at runtime | 46 |
| Frame pacing | `WindowsClient/RenderJob.cpp`, `GfxBase/FrameRateManager.cpp` | Linux `RenderJob` equivalent, present timing | 47 |
| GPU vendors | — | Mesa (Intel/AMD), NVIDIA proprietary, llvmpipe matrix | 48 |
| Client shell | `WindowsClient/` (Win32) | SDL2 `LinuxClient`: window, main loop, DataModel boot, CLI place loading | 50 |
| Keyboard/mouse | `WindowsClient/UserInput.cpp` (Win32) | SDL mapping, capture/lock, scroll, clipboard | 51 |
| Gamepad | `ClientShared/SDLGameController.{h,cpp}` (SDL2-based) | Linux compile (Phase 12), hotplug, mapping DB | 52 |
| Text input / IME | Win32 text handling | SDL text input, dead keys, compose/IME, pt-BR test | 53 |
| Audio | FMOD interface; no Linux FMOD binary in repo | Backend choice + implementation (15–16), PipeWire/PulseAudio wiring | 54 |
| Cookies/session | Win/Mac/Mobile `CookiesEngine` trio | Linux `CookiesEngine`: libsecret/keyring, encrypted-file fallback | 55 |
| Deep links | Windows protocol handling | `.desktop` URI handler (`roblox-player:` style), `xdg-open` test | 56 |
| Updater | `WindowsClient/ReleasePatcher.cpp` (Windows) | No patcher port; distro/AppImage/Flatpak channels, version check only | 57 |
| Crash reporting | Windows-shaped reporting | Phase 17 backend wired with consent prompt, local-only default | 58 |

## Block E — Rendering (40–49)

### GfxCore backends (`Rendering/GfxCore/`)

`Rendering/CMakeLists.txt` adds `g3d`, `AppDraw`, `RbxG3D`, `GfxBase`,
`GfxCore`, `GfxRender`. VR trees (`LibOVR`, `OpenVR`, `VrApi`) and
`ShaderCompiler` are **not** CMake subdirectories today.

`Rendering/GfxCore/CMakeLists.txt` builds an OBJECT library from the
portable core (`Device.cpp`, `DeviceCreate.cpp`, `Framebuffer.cpp`,
`Geometry.cpp`, `Resource.cpp`, `Shader.cpp`, `States.cpp`,
`Texture.cpp`, `pix.cpp`), the GL backend (`GL/DeviceGL.cpp`,
`GL/DeviceContextGL.cpp`, `GL/FramebufferGL.cpp`, `GL/GeometryGL.cpp`,
`GL/ShaderGL.cpp`, `GL/TextureGL.cpp`, `GL/CardboardVRGL.cpp`), and
vendored `glew/glew.cpp`. Exactly one platform context file is appended
per platform:

- `ANDROID` → `GL/ContextGLAndroid.cpp` (EGL + `android/native_window.h`,
  GLES extension loading via `eglGetProcAddress`)
- `WIN32` → `GL/ContextGLWin32.cpp` (WGL: `ChoosePixelFormat`/
  `SetPixelFormat`, `wglCreateContext`, optional debug context via
  `wglCreateContextAttribsARB`, `wglSwapIntervalEXT(0)`)
- `APPLE` → `GL/ContextGLEAGL.mm` + `GL/ContextGLNSGL.mm`

Two inventory findings matter for Phase 40/41:

1. **There is no Linux branch.** On Linux the CMake file appends no
   context source at all, so `ContextGL::create` would be undefined at
   link time. Phase 40 adds `GL/ContextGLLinux.cpp` (EGL preferred, GLX
   fallback) plus the `elseif` that selects it, guarded so other
   platforms are untouched.
2. **The APPLE filenames in CMake do not match the tree.** The directory
   actually contains `GL/ContextGLMac.mm` (NSGL) and
   `GL/ContextGLiOS.mm` (EAGL); `ContextGLEAGL.mm`/`ContextGLNSGL.mm`
   do not exist under those names. Whoever touches this CMake file in
   Phase 40 should reconcile the names rather than copy the pattern
   blindly (and verify against the `.xcodeproj`, which may be the list
   that actually builds on Apple platforms).

The context contract itself is small and portable —
`Rendering/GfxCore/GL/ContextGL.h`:

```cpp
static ContextGL* create(void* windowHandle);
virtual void setCurrent() = 0;
virtual void swapBuffers() = 0;
virtual unsigned int getMainFramebufferId() = 0;
virtual bool isMainFramebufferRetina() = 0;
virtual std::pair<unsigned int, unsigned int>
    updateMainFramebuffer(unsigned int width, unsigned int height) = 0;
```

Open design point for Phase 40: `create(void* windowHandle)` assumes a
single native handle. The Win32 implementation casts it to `HWND`; the
Android one works from an `ANativeWindow`. An SDL2 shell (Phase 50) can
either hand over the native X11/Wayland handle or — simpler and more
portable — let SDL create the GL context and make `ContextGLLinux` a
thin wrapper over SDL's context/swap. That decision belongs to Phase 40
and constrains Phase 50; it is not made here. Note the ordering in
`PHASES.md`: Phase 40's gate is context creation + clear-colour under
Xvfb and Wayland/EGL, before the SDL2 shell exists (Phase 50), so the
first version must be testable without the full client.

`Device::create` (`Rendering/GfxCore/DeviceCreate.cpp`) already has the
right shape for Linux: D3D9/D3D11 are inside `#ifdef _WIN32`, and
`API_OpenGL` returns `DeviceGL` on every non-Durango platform. No change
is expected there beyond what Phase 41 needs to compile `DeviceGL`.

### D3D9 and D3D11 — present, Windows-only, stay out

- `Rendering/GfxCore/D3D9/`: `DeviceD3D9`, `DeviceContextD3D9`,
  `FramebufferD3D9`, `GeometryD3D9`, `ShaderD3D9`, `TextureD3D9`.
- `Rendering/GfxCore/D3D11/`: same set, plus `DeviceD3D11Win32.cpp`,
  `DeviceD3D11Durango.cpp` (Xbox), `OculusVRD3D11.cpp`,
  `OpenVRD3D11.cpp`, `HeadersD3D11.h`.

Neither directory appears in `GfxCore/CMakeLists.txt`; they are built
from `GfxCore.vcxproj` on Windows. For Linux they are reference material
only (e.g. feature parity checks for the GL backend). Phase 49's gate —
no D3D headers in the Linux build graph, enforced by a grep gate — is
the formal check that this stays true.

### Headers and loader (`GL/HeadersGL.h`, vendored GLEW)

`HeadersGL.h` selects GLES headers for iOS (`OpenGLES/ES2`) and Android
(`GLES2/gl2.h`), defining `GLES` and a long list of extension shims
(VAO, map-buffer, texture storage, sync objects, MSAA blit, S3TC/PVRTC/
ETC1 constants). Every other platform — which on desktop means Win32
today and Linux tomorrow — falls into the `#else` branch:
`#include <GL/glew.h>` plus `glewInitRBX()`. The vendored GLEW tree
(`Rendering/GfxCore/glew/`, including `glxew.h` and `wglew.h`) is
already in the include path and `glew.cpp` is already compiled.

Phase 41 work implied by this: confirm the vendored GLEW version loads
core-profile entry points on Mesa/NVIDIA, or replace/update it (the
phase text allows either); audit `DeviceGL`/`ShaderGL`/`TextureGL` for
GLES-only assumptions that leak into the desktop path; decide the
minimum desktop GL version the Linux build requires. None of that is
verified yet — the GL backend has presumably only ever compiled as
GLES (Android/iOS) and desktop GL via WGL (Windows).

### Shaders (`buildshaders.sh`, `shaders/`, `Rendering/ShaderCompiler/`)

Current state, exactly:

- `buildshaders.sh` **exits 0 immediately on Linux**
  (`if [ "$(uname)" == "Linux" ]; then exit 0; fi`). On macOS/Windows it
  runs `Rendering/ShaderCompiler/ShaderCompiler[.exe] /P shaders glsl
  glsl3 glsles glsles3`.
- `Rendering/ShaderCompiler/` has the compiler source (`main.cpp`,
  ~32 KB) and prebuilt binaries (`ShaderCompiler`, `ShaderCompiler.exe`,
  `ShaderCompiler_x64.exe`). Whether the extensionless binary runs on
  Linux is unverified — do not assume it.
- `shaders/` ships precompiled packs: `shaders_glsl.pack`,
  `shaders_glsl3.pack`, `shaders_glsles.pack`, `shaders_glsles3.pack`
  (plus D3D9/D3D11/Durango packs), `shaders.json`, and `shaders/source/`.

So a Linux build today would silently reuse the shipped GLSL packs.
Phase 42 must make the pipeline real: build `ShaderCompiler` from
source on Linux (HLSL→GLSL via the vendored glsl-optimizer/hlsl2glsl,
per `PHASES.md`) or formally adopt precompiled packs with a documented
regeneration path; put the shader cache in the XDG cache dir; and pass
the gate that **all shipped shaders compile on Mesa**. Until that gate
runs, Mesa compatibility of the existing packs is unknown, not assumed.

### Scene layer (Phase 43)

Above GfxCore, all present and platform-agnostic in structure:

- `Rendering/GfxRender/` — `RenderView`, `SceneManager`,
  `SceneUpdater`, `VisualEngine`, clusters (`FastCluster`,
  `MegaCluster`, `SmoothCluster`, `SuperCluster`), `LightGrid`,
  `Sky`, `Water`, `Emitter`/`ParticleEmitter`, `SSAO`,
  `ScreenSpaceEffect`, `ShaderManager`, `TextureManager`,
  `TextureCompositor`, `TypesetterBitmap`/`TypesetterDynamic`
  (with a vendored `freetype/` subdir — Phase 13 moves Linux to system
  freetype/fontconfig).
- `Rendering/RbxG3D/` — `RbxCamera`, `Frustum`, `RbxRay`.
- `Rendering/AppDraw/` — `Draw`, `DrawAdorn`, `HitTest` (2D adornment
  drawing over the 3D view).
- `Rendering/GfxBase/` — `Adorn*`, `FrameRateManager`, `RenderCaps`,
  `RenderSettings`, `RenderStats`, `ViewBase`, `FileMeshData`.
- `Rendering/g3d/` — the G3D library (`g3dcpp/`, `ijg/`, `png/`).

Phase 43 gate: reference-scene screenshot diff vs Windows within
tolerance, covering terrain, particles, sky (incl. Sun/Moon angular
size), and post-processing (BlurEffect, MSAA path). Phase 45 covers
mesh/texture format coverage and `MeshContentProvider` on Linux
filesystems (case sensitivity and path separators are the usual traps;
asset paths also intersect Phase 35's XDG content resolution).

### Window-system integration (Phase 44)

Nothing exists to port directly: window creation, resize, fullscreen,
and vsync live in the Win32 shell (`WindowsClient/View.cpp`,
`WindowsClient/Application.cpp`, 52 KB) and the WGL context
(`wglSwapIntervalEXT(0)` — vsync off by default there). Phase 44 defines
the Linux behaviour: resize, fullscreen, vsync control, DPI scaling
(X11 and Wayland fractional), multi-monitor. Its gate is a manual test
matrix recorded **in this file**; the table below is the placeholder to
fill in during Phase 44 — every cell is currently untested.

| Case | X11 | Wayland | Notes |
| --- | --- | --- | --- |
| Window resize during render | — | — | |
| Fullscreen enter/exit | — | — | |
| Vsync on/off | — | — | |
| Fractional DPI scaling | — | — | |
| Multi-monitor move | — | — | |
| llvmpipe fallback | — | — | Phase 48 |

### VR (Phase 46)

Present: `Rendering/LibOVR/` (Include/Projects/Src), `Rendering/OpenVR/`
(headers + lib), `Rendering/VrApi/` (Include/Libs/Projects — Oculus
mobile), `GL/CardboardVRGL.cpp` and `GL/GearVRGL.cpp` (the former is
compiled into GfxCore unconditionally today), and the D3D11 VR files
above. None of the VR trees are CMake subdirectories. Phase 46 makes VR
build-time optional with honest runtime absence — no link-time
dependency on Windows VR SDKs, and no fake stubs that pretend a headset
exists (per the `PHASES.md` rules of the road).

### Frame pacing (Phase 47) and vendor matrix (Phase 48)

`WindowsClient/RenderJob.cpp` is the Windows present/frame job;
`GfxBase/FrameRateManager.cpp` holds the platform-agnostic pacing logic.
Phase 47 builds the Linux `RenderJob` equivalent in the Phase 50 shell,
present timing, and the FPS-uncapping option from the README checklist;
gate is a stable frame-time graph at display refresh on the reference
machine (numbers required, per `PHASES.md`). Phase 48 is the vendor
matrix — Mesa Intel/AMD, NVIDIA proprietary, llvmpipe fallback — with a
CI llvmpipe render test and documented manual results for the others,
plus the start of a driver-quirks table (to be appended here or in a
sibling doc when real results exist).

### Rendering freeze (Phase 49)

Grep gate for D3D headers in the Linux build graph, GL error checking in
debug builds, RenderDoc capture documented, screenshot suite green.
This is a verification phase; it should not discover new backends.

## Block F — Linux client shell, input, audio (50–59)

### Shell (Phase 50)

There is no Linux shell. `WindowsClient/` is entirely Win32:
`main.cpp`, `Application.cpp/.h`, `View.cpp/.h`, `Document.cpp`,
`UserInput.cpp/.h` (29 KB), `RenderJob.cpp/.h`, `GameVerbs.cpp`,
`RbxWebView.cpp` + `WebBrowserAxDialog.cpp` (embedded web view),
`ReleasePatcher.cpp` (updater), `Crypt.cpp`, `Teleporter.cpp`,
`FunctionMarshaller.cpp`, `.rc`/`.ico`/`.vcxproj` resources.
`ClientShared/` holds the cross-platform pieces (below). Phase 50
creates an SDL2-based `LinuxClient` mirroring what
`WindowsClient/Application.cpp` does — window, main loop, DataModel
boot, place loading from CLI — with the gate that an empty baseplate
opens and renders. The embedded-web-view question (`RbxWebView`) is not
assigned to a Block F phase explicitly; flag it when scoping Phase 50
rather than silently dropping or faking it.

### Keyboard, mouse, clipboard (Phase 51)

Reference implementation is `WindowsClient/UserInput.cpp`. Linux target:
SDL key mapping with parity to the Windows shortcuts (including ones
already fixed on Windows — they must stay fixed), mouse capture/lock,
scroll, clipboard via SDL. Gate: input test checklist recorded (sibling
doc `docs/linux-client.md` is named by Phase 59; the checklist can live
there).

### Gamepad (Phase 52)

The one input piece that is already SDL2-shaped:
`ClientShared/SDLGameController.h/.cpp` (~19 KB) wraps
`SDL_GameController` + `SDL_Haptic`, maps joystick IDs to gamepad IDs,
feeds `UserInputService`/`GamepadService`/`HapticService`, and exposes
`updateControllers()`, `onControllerAxis/Button`, `addController`,
`removeController`. It is **not** in `ClientShared/CMakeLists.txt`
today (that file only builds an unbuilt IDE-listing target — see
below), so nothing compiles it in the CMake build on any platform.
Phase 12 makes system SDL2 available and gets this file compiling;
Phase 52 wires it into the Linux client with hotplug and mapping-DB
updates, gated on a real pad plus a virtual device.

### Text input and IME (Phase 53)

No Linux text path exists. Target: TextBox editing, dead keys,
compose/IME via SDL text input, cursor/selection behaviour documented
against the README's open TextBox items, pt-BR typing test as the gate.
Depends on Phase 27 (UTF-8 end to end, locale-independent parsing) —
IME bugs and encoding bugs will otherwise be indistinguishable.

### Audio (Phases 15–16, wired in 54)

The repo ships FMOD binaries only for Android and Xbox; there is no
Linux FMOD binary and `FMOD.cmake` links `fmod/Android/${ANDROID_ABI}`
(see `PHASES.md`, "Where we start"). Phase 15 picks the backend
(official FMOD Linux SDK with licence checked, OpenAL Soft, or
SDL_mixer — decision recorded in `docs/linux-audio.md`), Phase 16
implements it behind the existing sound interface including
`DistortionSoundEffect` DSP parity. Phase 54 is only the client wiring:
device selection, volume, the "oof" slider, distortion live toggle,
gated on the README sound check passing on **PipeWire and PulseAudio**.
This document does not pre-judge the Phase 15 choice; whichever backend
wins must reach both sound servers (directly or via PipeWire's Pulse
compatibility) for the Phase 54 gate to mean anything.

### Cookies and session storage (Phase 55)

`ClientShared/CookiesEngine.h` defines the interface (`SetValue`/
`GetValue`/`DeleteValue`, file path accessors, `std::wstring` paths).
Implementations exist per platform: `ClientShared/Win/CookiesEngine.cpp`,
`ClientShared/Mac/CookiesEngine.cpp`,
`ClientShared/Mobile/CookiesEngine.cpp`. There is no Linux one, and
`ClientShared/CMakeLists.txt` currently lists all three together into
`ClientShared_unbuilt`, a custom target that is explicitly not built
("Will not be built, but it will list all project files in the IDE") —
so the CMake build has no working `CookiesEngine` on any platform
today. Phase 55 adds `ClientShared/Linux/CookiesEngine.cpp` (or
equivalent): libsecret/keyring where available, encrypted-file
fallback, session persists across restarts and is never stored in
plaintext. XDG base directories for config/data/cache come from
Phase 20 (`rbx/Linux/SystemUtil.cpp`) and Phase 23 (settings on XDG
config files, no registry emulation); the shader cache (Phase 42) and
content resolution (Phase 35) use the same XDG roots. Keyring
availability varies by desktop (GNOME Keyring, KWallet, none on bare
WMs), which is exactly why the encrypted-file fallback is in the phase
text — the fallback path needs its own test, not just the keyring path.

### Deep links, updater, crash reporting (Phases 56–58)

- **56:** `roblox-player:`-style URI handling via a `.desktop` file;
  join-from-browser flow documented; gate is `xdg-open` launching the
  client with arguments intact. Windows reference behaviour lives in
  the Win32 shell/teleporter (`WindowsClient/Teleporter.cpp`).
- **57:** explicitly **no port** of `WindowsClient/ReleasePatcher.cpp`.
  Updates come from distro packages + AppImage/Flatpak channels
  (Block H); the client only does a version check, gated against a
  local fixture server.
- **58:** Phase 17 crash reporting (Breakpad minidump or
  `libunwind`+`backtrace`) wired into the client with a user consent
  prompt and local-only default; gate is a forced crash producing a
  report the user can inspect before sending.

### Client freeze (Phase 59)

Playable single-player session end to end — launch, load place, move,
chat locally, sound, exit cleanly — recorded, with the checklist in
`docs/linux-client.md`. Like Phase 49, this verifies; it should not be
where missing input/audio/session pieces are discovered.

## Cross-cutting notes

- **Ordering traps.** Phase 40 (context) precedes Phase 50 (SDL2
  shell): decide in Phase 40 whether the context is native EGL/GLX or
  SDL-owned, because retrofitting changes both. Phase 52 (gamepad)
  depends on Phase 12 (system SDL2) actually compiling
  `SDLGameController.cpp`, which no current CMake target does.
  Phase 54 depends on the Phase 15/16 audio decision, not on anything
  in Block E/F. Phase 55 depends on Phase 20/23 XDG paths.
- **Guarding.** Every Linux addition above is either a new file
  (`ContextGLLinux.cpp`, Linux `CookiesEngine`, `LinuxClient/`) or a
  guarded CMake/`#ifdef` branch; `main` (Windows/Android/macOS) must
  never break (`PHASES.md` rules). The APPLE context filename mismatch
  in `GfxCore/CMakeLists.txt` is a pre-existing inconsistency to fix
  portably when that file is touched, with the fix called out in its
  own commit.
- **Honest stubs.** Where a subsystem cannot work yet (VR without SDK,
  web view, keyring absent), the stub returns an error and names the
  phase that replaces it. No silent no-ops — `buildshaders.sh` exiting
  0 on Linux is the existing counterexample Phase 42 removes.
- **Evidence.** Screenshot diffs (43), frame-time graphs (47), vendor
  results (48), and the Phase 44 matrix above stay empty until measured
  on a named machine/distro. This inventory claims none of them.

## Sources read for this inventory

Via GitHub API (`get_file_contents`, ref `refs/heads/linux-main`),
2026-12-31: `PHASES.md` (Blocks B–F in full), `Rendering/` listing,
`Rendering/CMakeLists.txt`, `Rendering/GfxCore/CMakeLists.txt`,
`Rendering/GfxCore/` + `GL/` + `D3D9/` + `D3D11/` listings,
`Rendering/GfxCore/GL/ContextGL.h`, `GL/HeadersGL.h`,
`GL/ContextGLWin32.cpp`, `GL/ContextGLAndroid.cpp` (head),
`Rendering/GfxCore/DeviceCreate.cpp`, `Rendering/GfxRender/`,
`GfxBase/`, `AppDraw/`, `RbxG3D/`, `ShaderCompiler/`, `LibOVR/`,
`OpenVR/`, `VrApi/`, `g3d/` listings, `buildshaders.sh`, `shaders/`
listing, `ClientShared/` listing, `ClientShared/CMakeLists.txt`,
`ClientShared/CookiesEngine.h`, `ClientShared/SDLGameController.h`,
`ClientShared/Win|Mac|Mobile/` listings, `WindowsClient/` listing.
File contents beyond those listed were not read; sizes and presence are
from directory listings, behaviour claims only from files actually read
or from `PHASES.md` itself.
