# R2K16 on Linux — PHASES 0–100

Branch: `linux-main` (from `main`). Goal: a native Linux build of the whole
engine — client, Studio and RCCService — with native rendering performance,
full OS integration, and Linux-specific patches kept clean enough to merge
back into `main` piece by piece.

Phase 0 is the plan. Phase 100 is the release gate: native performance,
complete Linux rendering/OS support, packages shipped.

## Rules of the road

- One commit per feature/fix, build after every phase. A phase that does not
  build goes back for correction in its own commit; it is never "fixed later".
- `main` (Windows/Android/macOS) must never break. Every Linux patch is
  guarded (`RBX_LINUX` / `CMAKE_SYSTEM_NAME STREQUAL "Linux"`) or is a
  portable fix that is correct on every platform.
- Prefer system libraries on Linux (distro packages) over vendored copies.
  Vendored trees (`Library/`, `boostlibs/`) are only touched when there is no
  system equivalent, and then the reason is written in the commit.
- No fake stubs that pretend to work. A stub returns an error and is tracked
  by the phase that replaces it.
- Every phase ends with its exit gate green in CI (`.github/workflows/linux.yml`)
  before the next phase starts. Gates are cumulative: later phases re-run
  earlier gates.
- Performance claims need numbers: frame time, startup time, memory, on a
  named machine/distro, before/after in the commit message.

## Priorities (confirmed by Pato, 2026-12-31)

- **Studio is the heart of the project.** The main target is Roblox Studio
  building and running **offline** on Windows, macOS and Linux, on top of
  the shared core (physics/engine code shared with the clients). Waves
  prioritize whatever unblocks Studio + core on those three desktops.
- **Clients are deprioritized for now.** A game client needs a server to
  host it, so client shells (including Xbox/Android/iOS player work beyond
  keeping them building) wait until Studio + core are solid. They are not
  abandoned: nothing may break them, they just do not drive the order.
- **Every existing platform keeps working as before**: Windows, macOS,
  Xbox, Android and iOS builds must not regress because of a Linux patch.
  Guarded or portable-correct changes only, as in the rules above.
- **Dependency bumps are small and earned.** No jumping a library major
  version (e.g. a Boost major) if it means readapting the whole codebase.
  A bump is worth it only when it is small and buys real security,
  performance or stability; a bump that breaks everything and forces a
  rewrite is not done. Prefer the distro/system version on Linux within
  that rule, and keep the vendored versions working elsewhere.

- **Per-platform priority differs.** Linux has no official support, so
  **stability comes first there, performance later**: a Linux build that
  configures, compiles and runs correctly beats a fast one that breaks.
  Windows already has official native support and macOS already builds
  through Xcode, so on those two **performance is the primary concern**
  (stability still counts, it is just not the driver). A patch that trades
  Windows/macOS performance for Linux convenience needs a strong reason
  written in the commit.

- **Compiler order: GCC first, Clang after.** The Linux port is built with
  GCC until these phases are done (distro default, most tolerant with the
  legacy C++11 codebase, stability first). Once the GCC build is complete,
  a **separate follow-up plan, `CLANG-PHASES.md` (phases 0-50)**, brings
  the whole codebase to compile cleanly with Clang, using its stricter
  diagnostics as a correction pass. That plan focuses on **Linux and
  macOS** (Clang is the Xcode compiler, so it bridges the two); Windows
  with clang-cl is included only if it is not a headache, otherwise it is
  dropped without blocking the rest.

## Where we start (audited 2026-12-31, from `main` @ `026d2bcb`)

- Root `CMakeLists.txt` is an Android/iOS build wearing a UNIX costume:
  `CONTRIB_PATH` points at Android contrib trees, `cmake/Modules/SSL.cmake`
  hardcodes `android/arm/openssl-1.0.2c`, `Curl.cmake` hardcodes
  `android/arm/curl-7.43.0`, `Boost.cmake` expects `boost_1_55_0`,
  `FMOD.cmake` links `fmod/Android/${ANDROID_ABI}` (the repo only ships FMOD
  binaries for Android and Xbox), non-Android UNIX links `-lGLESv2`, and the
  final `roblox` shared library always includes `$<TARGET_OBJECTS:Android>`.
- `Base/CMakeLists.txt` has `rbx/Unix/Crypt.cpp` and `rbx/Darwin/SystemUtil.cpp`
  but no Linux `SystemUtil`. `Base/include/RbxPlatform.h` literally says
  "obviously, it only supports windows at this time".
- `Rendering/GfxCore` has GL contexts for Android, Win32, EAGL and NSGL —
  no GLX/EGL/SDL context for Linux desktop. D3D9/D3D11 backends are Windows-only.
- `ClientShared/CMakeLists.txt` compiles Win + Mac + Mobile `CookiesEngine`
  together into an unbuilt target; there is no Linux implementation.
- There is no Linux client shell: `WindowsClient/` is Win32, Studio is Qt 4.8.5
  vendored, `RCCService` is Windows-service shaped.
- No CI compiles the engine at all today (`msvc.yml` only configures CMake
  and runs static analysis). The Linux workflow starts as configure-only and
  grows a gate per phase.

---

## Block A — Foundation and build system (0–9)

- **Phase 0 — Plan and audit.** This file. Inventory every platform assumption
  (`WIN32`, `_WIN32`, `__APPLE__`, `ANDROID`, `TARGET_OS_*`, `.vcxproj`/`.xcodeproj`
  source lists vs CMake lists) and publish the inventory in `docs/linux-audit.md`.
  Gate: audit merged on `linux-main`, branch created from `main`.
- **Phase 1 — `RBX_LINUX` platform detection.** Root CMake detects Linux,
  defines `RBX_LINUX`, stops warning "Unsupported platform" on Linux, and
  keeps Android/Apple/Windows paths byte-identical. Gate: configure succeeds
  on Ubuntu with no `CONTRIB_PATH` set.
- **Phase 2 — De-Android the root CMake.** `add_subdirectory(Android)` and
  `$<TARGET_OBJECTS:Android>` only under `ANDROID`; `-lGLESv2` only where it
  belongs; Linux links `GL`, `X11`, `dl`, `pthread`, `rt` explicitly.
  Gate: generated build files contain no Android paths on Linux.
- **Phase 3 — CMake presets and toolchain file.** `CMakePresets.json`
  (`linux-debug`, `linux-release`, `linux-asan`) plus
  `cmake/Toolchains/linux.cmake`; minimum CMake raised only as far as needed,
  with the reason recorded. Gate: `cmake --preset linux-debug` configures.
- **Phase 4 — Compiler baseline.** GCC and Clang both configure; C++ standard
  pinned per-target (start at the current `gnu++11`, raise module by module);
  `-fvisibility=hidden` kept, warnings inventoried, none suppressed globally
  without a comment. Gate: configure + compiler-id report in CI.
- **Phase 5 — Linux CI skeleton.** `.github/workflows/linux.yml` on
  `linux-main` pushes: configure, build whatever targets exist, upload logs.
  Actions pinned by SHA, least-privilege permissions, like the other workflows.
  Gate: workflow runs green on configure.
- **Phase 6 — Source-list parity check.** Script comparing `.vcxproj`/`.xcodeproj`
  file lists against CMake lists per module; drift report committed.
  Gate: script in CI, drift list shrinking, never growing.
- **Phase 7 — Case-sensitive filesystem sweep.** Fix every `#include` whose case
  only worked on Windows/macOS; add a CI check that fails on case mismatch.
  Gate: zero case-mismatched includes in first-party code.
- **Phase 8 — Path and line-ending hygiene.** Backslash paths, CRLF-only files,
  `MAX_PATH` assumptions and drive-letter logic inventoried and fixed where
  portable. Gate: grep gate in CI for `\\` in include paths.
- **Phase 9 — Build graph split.** Object libraries per module with explicit
  `target_link_libraries` instead of the global `DEPENDENCIES` string and
  global `include_directories`. Gate: `cmake --graphviz` output committed,
  no global include dirs left in first-party CMake.

## Block B — Dependencies (10–19)

- **Phase 10 — Boost from the system.** `Boost.cmake` uses `find_package(Boost)`
  on Linux (vendored `Library/boost` stays for Windows); `boostlibs` builds
  only the components with no system equivalent, or is skipped on Linux.
  Gate: Base configures against system Boost.
- **Phase 11 — OpenSSL + curl from the system.** `SSL.cmake`/`Curl.cmake` use
  `find_package(OpenSSL/CURL)` on Linux; TLS 1.2+ verification behaviour from
  the 2026 hardening pass preserved and tested. Gate: HTTPS smoke test.
- **Phase 12 — SDL2 from the system.** `SDL2.cmake` uses the distro SDL2
  (vendored `Library/SDL2` untouched); game-controller code in
  `ClientShared/SDLGameController.cpp` compiles against it.
  Gate: SDL2 init/quit smoke binary runs headless with the dummy driver.
- **Phase 13 — zlib, libpng, freetype, fontconfig.** System packages wired via
  pkg-config/CMake; vendored copies excluded on Linux. Gate: configure report
  lists every dependency and its source (system vs vendored).
- **Phase 14 — TBB/oneTBB.** `tbb.cmake` stops pointing UNIX at `tbb_mac_30_056`;
  Linux uses system oneTBB or a documented fallback scheduler.
  Gate: Network configures without `CONTRIB_PATH`.
- **Phase 15 — FMOD decision.** Repo ships no Linux FMOD binary. Evaluate, in
  order: official FMOD Linux SDK (licence checked), OpenAL Soft backend,
  SDL_mixer backend. Pick one, record the decision in `docs/linux-audio.md`.
  Gate: decision merged; no `-lfmod` on Linux until the backend exists.
- **Phase 16 — Audio backend implementation.** The Phase 15 choice behind the
  existing sound interface, including `DistortionSoundEffect` DSP parity.
  Gate: looping sound + distortion toggle test, same check as the README.
- **Phase 17 — Breakpad → native crash reporting.** Linux minidump via Breakpad
  client or `libunwind`+`backtrace` fallback; symbol upload documented.
  Gate: deliberate crash produces a readable stack trace.
- **Phase 18 — Lua, RakNet, Bullet, CSG.** Confirm each vendored component
  builds with GCC/Clang on x86_64 (Lua 5.1.4, RakNet in `Network/raknet`,
  `App.BulletPhysics`, `CSG/sgCore`); patch portably. Gate: four object
  libraries build.
- **Phase 19 — Dependency lockfile for CI.** Exact apt package list for the CI
  image in `docs/linux-build.md`, plus Arch/Fedora equivalents.
  Gate: fresh container builds from the documented commands only.

## Block C — OS platform layer (20–29)

- **Phase 20 — `rbx/Linux/SystemUtil.cpp`.** The missing Linux counterpart of
  Darwin/Win/Android: paths (XDG dirs), user/host info, process info.
  Gate: Base object library builds and links on Linux.
- **Phase 21 — Threading and atomics.** `rbx/atomic.h`, `CEvent`, TaskScheduler
  thread code audited for MSVC-isms (`__declspec`, `Sleep`, `CRITICAL_SECTION`
  leaks); futex/pthread semantics verified. Gate: TaskScheduler unit tests pass.
- **Phase 22 — Time, timers, CPU count.** `rbxTime`, `cpucount.cpp`,
  `HardwareInfo.cpp` on Linux (`clock_gettime`, `sched_getaffinity`, `/proc`).
  Gate: values sane under `taskset` and in a container.
- **Phase 23 — Filesystem and registry replacement.** `RegistryUtil` and every
  settings read/write mapped to XDG config files; no registry emulation layer.
  Gate: settings round-trip test.
- **Phase 24 — Crypto and machine identity.** `rbx/Unix/Crypt.cpp` completed for
  Linux (OpenSSL EVP, no MD5/DES legacy), machine-id handling documented.
  Gate: crypto unit tests pass, fail-closed on legacy data.
- **Phase 25 — Dynamic loading and plugins.** `dlopen` paths for Studio plugins
  and built-in plugins; `.so` naming, RPATH policy (`$ORIGIN`), no absolute
  build-tree paths in binaries. Gate: `readelf -d` clean on built artifacts.
- **Phase 26 — Signals, exit, and daemon basics.** SIGPIPE ignored where RakNet
  expects it, SIGTERM graceful shutdown, core-dump policy. Gate: kill/restart
  test for a headless binary.
- **Phase 27 — Locale, encoding, Unicode.** UTF-8 end to end on Linux
  (filenames, chat, TextBox input), locale-independent number parsing.
  Gate: pt-BR text round-trips through save/load and chat.
- **Phase 28 — Logging and counters.** Log sinks to file + journald-friendly
  stdout; Influx/counters clients over HTTPS as hardened. Gate: log rotation
  and redaction tests (no credentials in logs, per the audit).
- **Phase 29 — Platform layer freeze.** `RbxPlatform.h` rewritten for real
  multi-platform use; every `#ifdef WIN32` in Base reviewed and classified
  (portable fix / Linux branch / Windows-only by design).
  Gate: Base + ClientShared build warning-clean at the agreed level.

## Block D — Engine core (30–39)

- **Phase 30 — App object library compiles.** `App/CMakeLists.txt` (59 KB of
  lists) reconciled with the `.vcxproj`; first-party compile errors fixed
  portably, one commit per error class. Gate: `App` target builds.
- **Phase 31 — Reflection and DataModel.** Reflection metadata, property
  descriptors and `Instance` APIs (incl. `GetPropertyChangedSignal`) verified
  on Linux; `ClientBase/ReflectionMetadata.xml` loaded from installed paths.
  Gate: DataModel create/save/load test.
- **Phase 32 — Lua scripting.** Lua 5.1.4 + RBX Lua bindings build and run;
  script sandbox, `Wait`/`Connect` semantics identical to Windows.
  Gate: script test suite green.
- **Phase 33 — Physics and voxel.** `v8world`, `v8kernel`, `voxel`, `voxel2`,
  Bullet integration; deterministic-enough simulation across platforms
  documented where float behaviour differs. Gate: physics perf test runs.
- **Phase 34 — CSG.** `CSGKernel`/`sgCore` build; union/negate/separate smoke
  test with golden output. Gate: CSG test green.
- **Phase 35 — Serialization and content.** `v8xml`, place/model load-save,
  `content/` asset resolution via XDG data dirs + relative paths.
  Gate: a 2016 place file loads and re-saves byte-stable where expected.
- **Phase 36 — GUI core (headless).** `GuiObject`, `GuiText`, LayerCollector
  logic builds without a window; text measurement via freetype/fontconfig.
  Gate: GUI layout unit tests pass headless.
- **Phase 37 — Humanoid, animation, tools.** `humanoid/`, Animator, tool/
  mouse-command code paths compile; input abstracted behind the Phase 50 shell.
  Gate: animation playback test with a fixed rig.
- **Phase 38 — Security checks ported.** `App/security` and golden-hash
  machinery: Linux equivalents or documented no-ops, never silent bypasses.
  Gate: security review note merged with the code.
- **Phase 39 — Engine core freeze.** Whole `roblox` shared library links on
  Linux; symbol visibility audited; ABI surface documented.
  Gate: `libroblox.so` links, `nm -D` surface reviewed.

## Block E — Rendering (40–49)

- **Phase 40 — GL context for Linux.** New `ContextGLLinux` (EGL preferred,
  GLX fallback) beside Android/Win32/EAGL/NSGL in `Rendering/GfxCore/GL`.
  Gate: context creation + clear-colour test under Xvfb and Wayland/EGL.
- **Phase 41 — GfxCore GL backend builds.** `DeviceGL`, `FramebufferGL`,
  `GeometryGL`, `TextureGL`, `ShaderGL` compile against desktop GL (not GLES);
  GLEW replaced or updated for core-profile loading.
  Gate: GfxCore object library builds.
- **Phase 42 — Shader pipeline.** `buildshaders.sh` path made real on Linux:
  HLSL→GLSL via the vendored glsl-optimizer/hlsl2glsl or precompiled packs;
  shader cache in XDG cache dir. Gate: all shipped shaders compile on Mesa.
- **Phase 43 — GfxRender + RbxG3D + AppDraw.** Scene rendering, terrain,
  particles, sky (incl. Sun/Moon angular size), post-processing (BlurEffect,
  MSAA path) on Linux GL. Gate: reference scene screenshot diff vs Windows
  within tolerance.
- **Phase 44 — Window-system integration.** Resize, fullscreen, vsync control,
  DPI scaling (X11 and Wayland fractional), multi-monitor.
  Gate: manual test matrix recorded in `docs/linux-rendering.md`.
- **Phase 45 — Texture and mesh formats.** Mesh format versions in the wild,
  texture upload paths, `MeshContentProvider` on Linux filesystems.
  Gate: asset-heavy place loads without missing-texture placeholders.
- **Phase 46 — VR stubs made honest.** LibOVR/OpenVR/VrApi: build-time optional,
  runtime absence handled; no link-time dependency on Windows VR SDKs.
  Gate: build with VR off and on (where SDKs exist) both configure.
- **Phase 47 — Frame pacing.** Present timing, `RenderJob` equivalent for the
  Linux shell, FPS uncapping option from the README checklist.
  Gate: frame-time graph stable at display refresh on the reference machine.
- **Phase 48 — GPU vendor matrix.** Mesa (Intel/AMD), NVIDIA proprietary,
  llvmpipe fallback; driver quirks table started. Gate: CI llvmpipe render
  test + documented manual results for the other two.
- **Phase 49 — Rendering freeze.** No D3D headers in the Linux build graph;
  GL error checking in debug builds; renderdoc capture documented.
  Gate: grep gate + screenshot suite green.

## Block F — Linux client shell, input, audio (50–59)

- **Phase 50 — `LinuxClient` shell.** New SDL2-based shell mirroring what
  `WindowsClient/Application.cpp` does: window, main loop, DataModel boot,
  place loading from CLI. Gate: empty baseplate opens and renders.
- **Phase 51 — Keyboard and mouse.** Key mapping parity with Windows
  (shortcuts already fixed there stay fixed), mouse capture/lock, scroll,
  clipboard via SDL. Gate: input test checklist recorded.
- **Phase 52 — Gamepads.** `SDLGameController` on Linux incl. hotplug and
  mapping DB updates. Gate: controller test with a real pad + virtual device.
- **Phase 53 — Text input and IME.** TextBox editing, dead keys, compose/IME
  via SDL text input; cursor/selection behaviour documented against the
  README's open TextBox items. Gate: pt-BR typing test.
- **Phase 54 — Audio output.** Phase 16 backend wired into the client:
  device selection, volume, the "oof" slider, distortion effect live toggle.
  Gate: README sound check passes on PipeWire and PulseAudio.
- **Phase 55 — Cookies and session storage.** Linux `CookiesEngine`
  (libsecret/keyring where available, encrypted file fallback), replacing the
  Win/Mac/Mobile trio in the Linux build. Gate: login session persists across
  restarts, never in plaintext.
- **Phase 56 — Deep links and protocol handler.** `roblox-player:` style URI
  handling via `.desktop` file; join-from-browser flow documented.
  Gate: `xdg-open` test launches the client with arguments intact.
- **Phase 57 — Updater and installer hooks.** No Windows patcher port:
  distro packages + AppImage/Flatpak update channels (Block H), in-client
  version check only. Gate: version check against a local fixture server.
- **Phase 58 — Crash reporting in the client.** Phase 17 reporting wired with
  user consent prompt and local-only default. Gate: forced crash produces a
  report the user can inspect before sending.
- **Phase 59 — Client freeze.** Playable single-player session end to end:
  launch, load place, move, chat locally, sound, exit cleanly.
  Gate: recorded session + checklist in `docs/linux-client.md`.

## Block G — Network and services (60–69)

- **Phase 60 — RakNet on Linux.** Sockets, threading, `ConcurrentRakPeer`;
  IPv4/IPv6 behaviour matched to Windows. Gate: loopback client/server test.
- **Phase 61 — Replication.** `ClientReplicator`/`ServerReplicator`, streaming
  (incl. the O(n) streaming GC from the performance pass) between Linux client
  and Linux server. Gate: two-process replication test in CI.
- **Phase 62 — Cross-platform play.** Linux client ↔ Windows server and vice
  versa; protocol versioning unchanged. Gate: recorded cross-play session.
- **Phase 63 — HTTP services.** `HttpService` Get/Post (and the open headers
  item), `HttpRbxApiService`, TLS verification, proxy env vars honoured.
  Gate: HTTPS fixture tests, bad-cert rejection test.
- **Phase 64 — Chat and filtering.** `GameChat`, `ChatFilter`/`WebChatFilter`
  over HTTPS; no plaintext fallbacks. Gate: chat round-trip test.
- **Phase 65 — DataStore and asset services.** `DataStoreService`,
  `AssetService`, `MarketplaceService` client paths against fixtures.
  Gate: fixture-backed integration tests.
- **Phase 66 — Teleport and presence.** `TeleportService`, friend/presence
  client code paths; failure modes when services are unreachable.
  Gate: offline behaviour documented and tested.
- **Phase 67 — RCCService headless.** Server rendering/compute service as a
  Linux daemon: systemd unit, config file, no Windows-service assumptions.
  Gate: RCC renders a thumbnail job headless (EGL surfaceless).
- **Phase 68 — Arbiter and job plumbing.** `RCCServiceArbiter` equivalents,
  thumbnail/place-processing jobs, queue behaviour. Gate: job end-to-end test.
- **Phase 69 — Network freeze.** Bandwidth/latency sanity vs Windows on the
  same LAN; packet capture diff reviewed. Gate: numbers in commit message.

## Block H — Studio, tests, CI, packaging (70–89)

- **Phase 70 — Studio Qt decision.** Vendored Qt 4.8.5 is unmaintainable on
  modern distros: choose Qt 5/6 system packages and scope the port
  (`RobloxStudio/`, `QTitanRibbon` replacement or removal).
  Gate: decision doc with widget inventory.
- **Phase 71 — Studio builds.** Main window, Explorer, Properties, toolbox
  skeleton on Linux Qt. Gate: Studio opens an empty place.
- **Phase 72 — Studio editing.** Insert Object (incl. BlurEffect/Sky),
  selection, draggers, CSG operations, undo/redo. Gate: edit/save/reload test.
- **Phase 73 — Studio play solo and debugger.** Play-solo in-process,
  `DebuggerClient`, output window, command bar. Gate: breakpoint smoke test.
- **Phase 74 — Studio plugins and settings.** Plugin loading from XDG dirs,
  settings persistence, dark-theme groundwork from the README checklist.
  Gate: sample plugin loads.
- **Phase 75 — Unit tests on Linux.** `Base.UnitTest`, `App.UnitTest`,
  `RobloxTest` build and run (they are unchecked even on Windows);
  `tests/` standalone tests wired into CTest. Gate: `ctest` green in CI.
- **Phase 76 — Sanitizers.** ASan/UBSan preset runs the test suite; TSan run
  for threading code; findings fixed or filed with reproducers.
  Gate: sanitizer job in CI, zero unfiled findings.
- **Phase 77 — Fuzzing.** libFuzzer/AFL targets for place-file, mesh and
  network packet parsers; corpus committed. Gate: 1-hour fuzz run clean.
- **Phase 78 — CI build matrix.** Ubuntu LTS + current, GCC + Clang,
  Debug + Release, x86_64; arm64 configure at minimum.
  Gate: matrix green on `linux-main`.
- **Phase 79 — Reproducible builds.** `SOURCE_DATE_EPOCH`, no absolute paths in
  artifacts, build-id recorded. Gate: two clean builds hash-compare equal
  where the toolchain allows.
- **Phase 80 — Install layout.** `cmake --install` into a sane prefix:
  binaries, `content/`, shaders, `.desktop`, icons, man pages.
  Gate: staged install runs from a clean directory.
- **Phase 81 — AppImage.** Single-file client + Studio AppImages built in CI.
  Gate: AppImage runs on a distro without the build deps.
- **Phase 82 — Flatpak.** Manifest with portals for files/gamepads, Flathub
  submission checklist. Gate: flatpak-builder run + sandbox escape review.
- **Phase 83 — Distro packages.** `.deb` and `.rpm` (and AUR PKGBUILD) from the
  same install layout; dependencies declared, not bundled, where possible.
  Gate: package installs and launches in a clean container/VM.
- **Phase 84 — Documentation.** `docs/linux-build.md` complete: deps per distro,
  build, run, package, troubleshoot; website docs updated.
  Gate: a fresh reader builds from the doc alone (tested).
- **Phase 85 — Accessibility.** Screen-reader basics in Studio (Qt a11y),
  keyboard-only client navigation, high-contrast option.
  Gate: checklist recorded with a real screen reader.
- **Phase 86 — Internationalization.** UI strings externalised where Studio
  hardcodes English; pt-BR translation started. Gate: locale switch test.
- **Phase 87 — Security review of the Linux surface.** Setuid: none. Sandbox:
  seccomp/landlock evaluation for RCCService; secret storage review;
  the audit's residual items re-checked on Linux. Gate: review doc merged.
- **Phase 88 — Licence and provenance pass.** Every bundled component's licence
  listed for the Linux packages; FMOD/audio decision licence included.
  Gate: `THIRD_PARTY_NOTICES` shipped in packages.
- **Phase 89 — Beta release.** Tagged `linux-beta` build: client, Studio, RCC,
  packages, release notes with known-issues list. Gate: external tester
  installs from the notes alone.

## Block I — Native performance (90–99)

- **Phase 90 — Profiling baseline.** perf + Tracy/microprofile on the reference
  scenes; hot-spot list published. Gate: baseline numbers committed.
- **Phase 91 — CPU: simulation and replication.** TaskScheduler tuning for
  Linux scheduler behaviour, thread affinity, streaming budgets re-measured
  (the O(n²) fixes verified at scale). Gate: frame time at parity or better
  vs Windows on the same hardware.
- **Phase 92 — CPU: rendering submission.** Draw-call batching, state-change
  audit in DeviceGL, shader program cache hit rate. Gate: submission time
  measured and reduced, screenshot suite unchanged.
- **Phase 93 — GPU: shader and pipeline tuning.** Mesa/NVIDIA shader compile
  times, pipeline cache persistence, MSAA/BlurEffect cost on Linux drivers.
  Gate: cold-start shader time budgeted and met.
- **Phase 94 — Memory.** Allocator choice (system vs mimalloc/jemalloc A/B),
  texture/mesh cache sizing, memory pooling item from the README checklist
  evaluated with data. Gate: peak RSS vs Windows reported.
- **Phase 95 — Startup and loading.** Cold/warm startup, place load time,
  parallel asset loading, shader cache warm-up. Gate: startup budget met on
  the reference machine.
- **Phase 96 — Wayland-native path.** EGL/Wayland without XWayland: fractional
  scaling, presentation timing, input latency measured vs X11.
  Gate: latency numbers for both, Wayland not slower.
- **Phase 97 — Power and thermals.** Idle CPU near zero, vsync-correct pacing
  on laptop iGPU, battery drain sanity. Gate: `powertop`-style report recorded.
- **Phase 98 — arm64 native.** Full build + run on arm64 Linux (not just
  configure): NEON paths where x86 intrinsics existed, float behaviour diffs
  documented. Gate: reference scene runs on arm64 hardware/VM.
- **Phase 99 — Performance regression gate.** Benchmark scenes in CI with
  budgets; a regression beyond budget fails the job. Gate: deliberate
  slowdown commit is caught by CI (then reverted).

## Phase 100 — Native Linux release

Client, Studio and RCCService build natively on Linux from a clean checkout
with documented commands; rendering is desktop-GL/EGL native (X11 and
Wayland), performance is at parity or better than the Windows build on the
same hardware with published numbers, OS integration is complete (XDG dirs,
keyring session storage, protocol handler, gamepads, PipeWire/PulseAudio,
crash reporting with consent), and packages (AppImage, Flatpak, deb, rpm)
install and run on current distros. Linux-specific patches are upstreamed to
`main` or listed with the reason they stay on `linux-main`, the README Linux
support box is checked, and `linux-main` becomes a release branch instead of
a porting branch.

Gate: release checklist signed off item by item in the release commit —
build, tests, sanitizers, benchmarks, packages, docs, known issues.
