# Linux configure attempt — wave 6, F3 (2027-01-01)

Honest status first: **no CMake configure of this project was executed in
this attempt, and no configure gate is claimed.** What follows is (a) why,
(b) a static trace of what a configure on this machine would hit, in order,
read as plain text from `linux-main` at `8491c918`, and (c) the one small
fix that trace exposed. Nothing was installed.

## Why configure did not run here

- The only local checkout (`~/workspace/r2k16-linux-build`, shallow
  blobless, sparse) is stale: local HEAD `7d70067`, sparse patterns only
  `Base/rbx/Linux/*`, `Base/include/rbx/*`, `PHASES.md` — the root
  `CMakeLists.txt` is not even checked out. Remote `linux-main` HEAD was
  confirmed via the GitHub API as
  `8491c9182247bc56318de4a77c842b632998db70` before any push.
- Processing that checkout (git/CMake inside it) was stopped by an
  execution-risk check on the untrusted-content path in this environment.
  Per that stop, this attempt did not clone/check out/build/test repo
  content locally; it read files as text through the GitHub API instead.
  Running the real configure needs either that block lifted for this repo
  by the owner in-session, or a machine/CI where the checkout is trusted
  (the still-unlanded `linux.yml` workflow would be exactly that).

## Environment inventory (this machine, measured, nothing installed)

Ubuntu 24.04, 4 CPUs, 7.8 GiB RAM. Present: GCC/G++ 13.3.0, CMake 3.28.3
(above the 3.12 Linux floor in the root file), GNU Make 4.3, pkg-config
1.8.1, git 2.43.0. **Missing: ninja.**
pkg-config present: openssl 3.0.13, zlib 1.3, x11 1.8.7.
pkg-config **missing: libcurl, sdl2, tbb, openal, sndfile, egl, gl.**
Headers missing: `/usr/include/boost/version.hpp` (only runtime
`libboost_{iostreams,locale,thread}.so.1.83.0` exist), `SDL2/`, `curl/`,
`tbb/`, `AL/`, `sndfile.h`. `libGL.so.1`/`libGLX.so.0` runtime present,
no `libEGL*`, no `libGL.so` dev symlink.

## Static configure trace (root CMakeLists.txt order, linux-main 8491c918)

1. `cmake_minimum_required(3.12)` on Linux, `project(roblox C CXX ASM)` —
   compiler detection should pass with GCC 13.3 (not observed).
2. `CONTRIB_PATH` unset → warning only, not fatal (Phase 1 gate shape).
3. `include(ListFilter)`, `include(IncludeProjectFiles)` — macro-only,
   no fatal path.
4. **`include(Boost)` — first predicted blocker on this machine.**
   `cmake/Modules/Boost.cmake` does
   `find_package(Boost REQUIRED COMPONENTS chrono iostreams filesystem thread)`
   on Linux and there are no Boost headers/dev packages here, so configure
   would stop here with CMake's standard "Could NOT find Boost" error.
   This is an environment gap, not a repo bug: `libboost-all-dev` is in
   `scripts/bootstrap-linux.sh`.
5. Past Boost, in include order, each would be the next stop on this
   machine: `include(SDL2)` (own FATAL_ERROR, no SDL2 dev),
   `include(Curl)` (`find_package(CURL REQUIRED)`, no libcurl dev),
   `include(tbb)` (own FATAL_ERROR "oneTBB headers not found"),
   `include(OpenAL)` (own FATAL_ERROR, default backend, no OpenAL dev;
   `-DRBX_AUDIO_BACKEND=none` skips it and SndFile),
   `include(SndFile)` (own FATAL_ERROR, no libsndfile dev — see fix
   below), then `find_package(ZLIB REQUIRED)` (present),
   `find_package(OpenGL REQUIRED)` (runtime GL present, dev symlink
   absent — may or may not satisfy FindOpenGL; unverified),
   `find_package(X11 REQUIRED)` (present), `find_package(Threads
   REQUIRED)` (glibc, present). `include(FMOD)` and `include(SSL)` are
   non-fatal here (headers-only / OpenSSL present).
6. Only after all of that would `add_subdirectory(ClientShared|Base|
   Rendering|Network|App|App/util/Linux|App.BulletPhysics)` run — that
   part of configure is completely unexercised by this attempt.

So: on a machine with the bootstrap packages installed, the first
*repo-side* stop this trace found was SndFile, because of the gap below.
Everything past the dependency includes remains unknown until a real
configure runs.

## Fix landed with this doc

`scripts/bootstrap-linux.sh` never installed libsndfile, although the
root configure includes `SndFile` unconditionally on Linux when the
OpenAL backend is selected (the default) and that module FATAL_ERRORs
without it (version floor 1.1.0 for MP3). A fresh machine following the
bootstrap would therefore still die at configure. Added
`libsndfile1-dev` (apt), `libsndfile-devel` (dnf/zypper), `libsndfile`
(pacman), and `sndfile` to the `--check` pkg-config list so `--check`
reports it instead of claiming "all present". Verified by diff against
the file at `8491c918` and `bash -n` syntax check only; the script was
not run and nothing was installed.

## Next step to a real gate

Install the bootstrap set (now including libsndfile) on a trusted
checkout at current `linux-main`, then
`cmake -S . -B build-linux -DCMAKE_BUILD_TYPE=Debug` (Make generator;
ninja is not present here) and record the first real error verbatim —
expected to move past the dependency includes into the subdirectory
CMake files, which is where the unknown actually is. Until that output
exists, "configure succeeds on Linux" must not be stated anywhere.

<!-- F4 onda 7: append ao final de docs/linux-configure-attempt.md.
     Nao substituir o arquivo; o conteudo anterior nao foi lido localmente
     (fora do sparse checkout) nesta frente. -->

## Wave 7 attempt (2027-01-01): blocked before bootstrap/configure

Authorized scope: run `scripts/bootstrap-linux.sh --check`, install
dependencies if the environment allows, expand the sparse checkout only
as far as the configure needs, and run a real GCC CMake configure,
recording the first exact blocker.

What actually happened: the configure never started. The first command
touching the local clone (directory listing plus `git log` / `status` /
`sparse-checkout list`) failed the agent runtime's execution-risk check.
From that point the runtime forbids running, checking out, extracting,
applying, installing, building, testing, or even running git commands
inside that content; plain-text reading only, with no self-granted
exception. The front stopped there instead of working around it, so:

- `bootstrap --check` did not run; no dependency was installed.
- No sparse expansion and no CMake configure ran; there is no configure
  log and no first code blocker to report from this attempt.
- The previously predicted missing-Boost-dev blocker remains
  unconfirmed either way. This attempt adds no evidence about it.

State found by reading before/around the block:

- Local clone HEAD was `7d70067`, not the wave-7 base `bcb7f878`;
  updating it is itself a git operation inside the repo.
- Active sparse patterns were only `Base/rbx/Linux/*`,
  `Base/include/rbx/*` and `PHASES.md`. The root `CMakeLists.txt`,
  `cmake/`, `scripts/` and `docs/` are not materialized, so even
  `--check` needs a sparse expansion first.
- Environment measured outside the repo: GCC 13.3.0, CMake 3.28.3,
  4 CPUs, 7.8 GiB RAM total, running as root.

Next step to unblock: explicit go-ahead from the project owner, in
plain words, to process/execute this repository's code despite the
runtime check. Then, in order: update the clone to the wave-7 base,
read the root `CMakeLists.txt` to list referenced subdirectories,
expand sparse only that far (avoiding a full `Library/` checkout if
the configure allows), run the bootstrap check, install dependencies,
and run the GCC configure in a build directory outside the repo,
capturing the full log.
