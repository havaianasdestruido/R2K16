# Linux CMake presets + toolchain (Phase 3)

`CMakePresets.json` and `cmake/Toolchains/linux.cmake` land the Phase 3
items from `PHASES.md` (`linux-debug`, `linux-release`, `linux-asan`
plus the toolchain file), so every Linux configure stops being a
hand-typed command line that drifts between machines. Studio is the
heart and the shared core drives the order (`PHASES.md` priorities);
these presets build that core the same way everywhere first.

## Use

```sh
scripts/bootstrap-linux.sh --check   # toolchain + system deps present?
cmake --preset linux-debug           # configure into build/linux-debug
cmake --build --preset linux-debug   # build
```

| Preset | Build type | Notes |
| --- | --- | --- |
| `linux-debug` | `Debug` | Stability-first development build. Phase 3 gate: this configures. |
| `linux-release` | `RelWithDebInfo` | Optimised, symbols kept (same choice as `scripts/build-studio.sh`) so tester crashes stay diagnosable. |
| `linux-asan` | `Debug` + `-fsanitize=address,undefined` | Flags wired for the Phase 76 sanitizer work. No claim the legacy codebase is sanitizer-clean yet. |

All three inherit a hidden `linux-base`: Unix Makefiles (the generator
`docs/linux-build.md` already documents — no new dependency; Ninja
remains available through `scripts/build-studio.sh`), the native GCC
toolchain below, `RBX_AUDIO_BACKEND=openal`, compile commands exported,
and a host condition so the presets only appear on Linux.

## Toolchain: GCC first, native, no sysroot

`cmake/Toolchains/linux.cmake` names the system and defaults the
compilers to `gcc`/`g++` (GCC first until the phases are done, Clang in
its own later plan — `PHASES.md`). `CC`/`CXX` in the environment still
win for a deliberate experiment. It is a native toolchain: no sysroot,
no `CMAKE_FIND_ROOT_PATH` modes, because dependencies come from the
distro and `find_package`/pkg-config must search the host exactly as a
plain configure does. On a non-Linux host it fails loudly instead of
configuring a fake "Linux" build; Windows/macOS paths are untouched.

## What is deliberately NOT here

- **No Studio preset yet.** `RBX_BUILD_STUDIO` stays `OFF` in every
  preset: the guarded Studio target still wants Qt 4, which current
  distros dropped, and the Phase 70 decision (Qt 6 system packages,
  `docs/linux-studio.md`) is not code yet. A `linux-studio` preset
  that cannot configure would be a fake stub, which the rules of the
  road forbid. It lands with the Qt 6 wiring, inheriting `linux-base`.
- **No minimum-CMake bump for plain configure.** Presets need CMake
  >= 3.21 (schema version 3), recorded in the file; the root
  `cmake_minimum_required` (3.12 on Linux) and the plain
  `cmake -S . -B build-linux` flow in `docs/linux-build.md` are
  unchanged for anyone on an older CMake.
- **`scripts/build-studio.sh` does not use `--preset` yet.** It still
  configures with its own Ninja command line (its `linux-gcc` name is
  a label, not a preset). Switching it over is a follow-up for whoever
  owns that script, so the two flows can be compared first.

## Verification status

Honest status: the presets and toolchain were verified against a
throwaway mini CMake project (same preset/toolchain files, trivial
`main`), where all three presets configured, built and ran with
GNU compilers, the expected build types, `RBX_BUILD_STUDIO=OFF`, and
the ASan flags present in the `linux-asan` cache. A full configure of
this repository with `cmake --preset linux-debug` has **not** been run
yet — that is the Phase 3 gate, and it needs the CI workflow
(`.github/workflows/linux.yml`, Phase 5) or a local checkout with the
bootstrap deps installed. Until then, treat a preset configure
failure in the real tree as Phase 3/4 information to record, not as a
reason to delete the presets.
