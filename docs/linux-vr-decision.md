# R2K16 on Linux — VR decision (Phase 46): GearVR/CardboardVR stay out

Status: **decision record only; nothing implemented, compiled or run.**
Audited 2026-12-31 against `linux-main` at `bd4479fb` via the GitHub API
(no clone/build). Read first: `docs/linux-dependencies.md` (VrApi excluded
on Linux desktop; VR is Phase 46) and `docs/linux-rendering.md` (VR:
build-time optional, honest runtime absence). `PHASES.md` Phase 46: "VR
stubs made honest. LibOVR/OpenVR/VrApi: build-time optional, runtime
absence handled; no link-time dependency on Windows VR SDKs. Gate: build
with VR off and on (where SDKs exist) both configure."

## Decision

**Desktop Linux ships with no VR backend.** GearVR and CardboardVR remain
mobile-only, LibOVR/OpenVR remain Windows-only reference trees, and the
Linux client reports VR as absent — honestly, through the existing
`Device::getVR()` returning `NULL` — rather than through a fake headset
stub. A real Linux VR backend, if ever wanted, is a future OpenXR
implementation behind the existing `DeviceVR` interface, not a port of any
of the four current backends. No code change is prepared in this front:
the guards that keep VR out of the Linux build already exist (verified
below); what Phase 46 still owes is configure-time proof and two small
hygiene items listed at the end, owned by the fronts that hold those files.

## Why each existing backend stays out

- **GearVR (`Rendering/GfxCore/GL/GearVRGL.cpp`, 230 lines)** — Samsung/
  Oculus mobile VR. The whole file is inside `#if defined(__ANDROID__)`
  (first line to final `#endif`), includes `VrApi.h`/`VrApi_Helpers.h`,
  drives `vrapi_*` against an `ovrMobile` session and a JNI `ovrJava`
  (`vrGearSetJava(JavaVM*, JNIEnv*, jobject)`). There is no desktop-Linux
  VrApi: `Rendering/VrApi/Libs/` contains only `Android/` (per the
  dependencies inventory), and GearVR hardware/SDK are discontinued.
  Nothing to port; the guard already makes it an empty TU off Android —
  and it is not even listed in `Rendering/GfxCore/CMakeLists.txt` sources.
- **CardboardVR (`Rendering/GfxCore/GL/CardboardVRGL.cpp`, 782 lines)** —
  phone-in-cardboard stereo with gyro pose. Whole file inside
  `#if defined(RBX_PLATFORM_IOS) || defined(__ANDROID__)`; pose comes from
  CoreMotion (iOS) or `android/sensor.h` (Android). Desktop Linux has no
  phone gyro, no Cardboard viewer, and no use for the distortion mesh
  without one. It *is* listed unconditionally in
  `Rendering/GfxCore/CMakeLists.txt` (`GL/CardboardVRGL.cpp`), which is
  safe on Linux only because the file self-guards to an empty TU — see
  hygiene item 1.
- **LibOVR (`Rendering/LibOVR/`: Include/Projects/Src) and OpenVR
  (`Rendering/OpenVR/`: headers + lib)** — Windows desktop VR SDKs. Neither
  tree is a CMake subdirectory today (rendering inventory), and their only
  consumers are the D3D11 files `OculusVRD3D11.cpp` / `OpenVRD3D11.cpp`,
  which are built from `GfxCore.vcxproj` on Windows and are reference-only
  for Linux. Linking either on Linux would be exactly the link-time
  dependency on Windows VR SDKs Phase 46 forbids. (OpenVR/SteamVR does have
  a Linux runtime, but wiring a 2016-era vendored header/lib set to it is
  new-backend work with its own phase, not Phase 46 hygiene — and OpenXR
  supersedes it; see below.)
- **`cmake/Modules/VrApi.cmake`** — one line,
  `link_directories("${CMAKE_SOURCE_DIR}/Rendering/VrApi/Libs/Android/${ANDROID_ABI}")`,
  unguarded. Harmless if only included on Android; a latent bug if any
  Linux configure path includes it (`${ANDROID_ABI}` empty → a bogus
  `Libs/Android/` link dir). Who includes it was not audited in this front;
  hygiene item 2.

## How absence already works (verified in source)

The honest-absence path Phase 46 asks for is the existing behaviour, not
new code:

- `Rendering/GfxCore/include/GfxCore/Device.h` defines the abstract
  `DeviceVR` (pose, eye textures) and `Device::getVR()` / `setVR(bool)`.
- `Rendering/GfxCore/GL/DeviceGL.cpp` `createVR()` (lines 300–308) only
  calls `DeviceVRGL::createCardboard()` under
  `#if defined(RBX_PLATFORM_IOS) || defined(__ANDROID__)` and returns
  `NULL` otherwise; the constructor only attempts it when `FFlag::RenderVR`
  is set, and `getVR()` returns `(vr && vrEnabled) ? vr.get() : NULL`.
  On desktop Linux: `vr` stays null, `getVR()` returns `NULL`, callers see
  "no headset". No stub pretends otherwise, no SDK is linked, and
  `DeviceCreate.cpp` needs no VR branch (GL device creation is already
  platform-clean).
- FastFlags `FFlag::CardboardVR` / `FFlag::GearVR` default false and only
  gate their mobile factories; they are not Linux switches and must not
  become ones.

So the Linux VR surface is: compile the GL device, link no VR SDK, report
no headset. That satisfies "build-time optional, runtime absence handled"
for the off case. The Phase 46 gate's "on (where SDKs exist)" half remains
Windows/Android's to prove; Linux has no "on" to configure until OpenXR.

## Future: OpenXR, if VR on Linux is ever wanted

Not scheduled, not designed here beyond the seam: implement
`DeviceVRGL::createOpenXR()` (or a sibling `DeviceVROpenXR`) against the
system OpenXR loader (`libopenxr_loader`, distro package — system-library
policy per the dependencies inventory), selected in `createVR()` under a
new build option (e.g. `RBX_LINUX_OPENXR`, default OFF) so the default
Linux build keeps zero VR linkage. It would reuse `DeviceVR::Pose` and the
eye-framebuffer flow the Cardboard/Gear backends already exercise, and
must keep the same honesty rule: loader present but no runtime/headset →
`getVR()` returns `NULL` with a log line naming the reason, never a fake
pose. That is a phase of its own (runtime matrix: Monado/SteamVR, GL
swapchain interop with the EGL context from `ContextGLLinux`), explicitly
out of Phase 46 scope.

## Hygiene items owed by owning fronts (not this front's possession)

1. `Rendering/GfxCore/CMakeLists.txt` lists `GL/CardboardVRGL.cpp`
   unconditionally. Correct today only via the in-file guard. When that
   file is next touched by its owning front, either keep the listing with
   a comment naming the guard, or move it under the Android/iOS condition
   next to the `ContextGL*` selection — one commit, called out as VR
   hygiene. (GfxCore CMake is another front's possession in this wave.)
2. Guard `cmake/Modules/VrApi.cmake`'s `link_directories` with
   `if(ANDROID)` (or audit and document that every includer already does),
   so a Linux configure can never inherit an Android link path.
3. Phase 46 gate evidence is still **pending**: a Linux configure+build
   with VR off (the only Linux mode) has not run — clone/build are barred
   in this wave — so "no link-time VR dependency on Linux" is proven here
   by source inspection only, not by a link line.

## Audit scope

Read: `PHASES.md` (Phase 46 entry), `Rendering/GfxCore/CMakeLists.txt`,
`Rendering/GfxCore/DeviceCreate.cpp`, `Rendering/GfxCore/Device.cpp`,
`Rendering/GfxCore/include/GfxCore/Device.h`,
`Rendering/GfxCore/GL/{DeviceGL.h,DeviceGL.cpp,CardboardVRGL.cpp,GearVRGL.cpp}`
(guards, factories, `createVR`/`getVR`/`setVR` in full; Cardboard/Gear
bodies grepped for includes/SDK calls, not read line by line),
`cmake/Modules/VrApi.cmake`, listings of `Rendering/`,
`Rendering/GfxCore/`, `Rendering/{VrApi,LibOVR,OpenVR}/`. Not audited:
callers of `getVR()` in `App/`/`Rendering/GfxRender` (assumed NULL-safe
because mobile builds already return NULL with the flags off — to confirm
when a build exists), and who includes `VrApi.cmake`.
