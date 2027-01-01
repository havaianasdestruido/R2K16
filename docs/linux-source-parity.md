# Source-list parity (Phase 6)

`scripts/check-source-parity.py` measures drift between the three
parallel build definitions in this tree — CMake (`CMakeLists.txt`,
the Linux/Android/UNIX lists), MSBuild (`.vcxproj`, Windows/Xbox) and
Xcode (`project.pbxproj`, macOS/iOS) — so reconciling them stops being
guesswork. Studio and the shared core are the heart of the Linux port
(`PHASES.md` priorities): the CMake lists are what Linux compiles, and
until they are reconciled with the lists Windows/macOS actually build,
files silently never reach the Linux build. `docs/linux-audit.md`
already proved drift is real (4.3: `ClientShared/SDLGameController.cpp`
in no CMake list; 6.5: GfxCore CMake naming GL context files that do
not exist); this script makes the whole tree measurable, per module.

The script only reads. It never edits a list: which side is right for
a given file is a per-file judgement (platform-only file, generated
file, stale entry, missing entry), made by whoever owns that module.

## Use

```sh
# Report every module (dir with CMakeLists.txt + .vcxproj/.xcodeproj):
python3 scripts/check-source-parity.py

# One module, full drift lists:
python3 scripts/check-source-parity.py --module App --max-list 1000

# Ratchet, the Phase 6 gate ("drift shrinking, never growing"):
python3 scripts/check-source-parity.py --write-baseline parity-baseline.json
python3 scripts/check-source-parity.py --baseline parity-baseline.json

# Fail on any drift at all (only sensible once a module is clean):
python3 scripts/check-source-parity.py --module Base --strict

# Tests (synthetic trees, no checkout of the engine needed):
python3 scripts/test_check_source_parity.py
```

Exit codes: `0` report/baseline OK, `1` drift grew past the baseline
(or any drift under `--strict`), `2` usage error or a project file
that does not parse — an unparseable list is reported loudly, never
treated as empty.

## What counts as drift

Per module, four buckets over repo-relative POSIX paths:

| Bucket | Meaning |
| --- | --- |
| `only-in-cmake` | Listed in CMake, in neither project file |
| `only-in-vcxproj` | Listed in `.vcxproj`, in neither other list |
| `only-in-xcodeproj` | Listed in `project.pbxproj`, in neither other list |
| `missing-on-disk` | Listed somewhere, absent from the tree |

Platform-only files legitimately land in the `only-in-*` buckets
today (`Win/`, `Darwin/`, `Linux/`, `Android/` entries cannot be in
every list). The buckets are a review queue with a count, not an
accusation: the ratchet only requires the counts to never grow, and
reconciliation work (Phase 30 for `App`, Phase 71 for Studio) shrinks
them file by file, classifying each entry as platform-only (stays),
generated (stays, documented), stale (delete from the list) or
missing (add to the other lists).

Case-only differences are drift, deliberately: `App/Gui/GUI.cpp` in
the `.vcxproj` and `App/gui/GUI.cpp` in CMake/Xcode are different
paths on a case-sensitive filesystem, so they appear as an
`only-in-vcxproj` entry with no matching CMake entry. Fixing the
spelling is Phase 7 territory (`scripts/check-include-case.py` covers
`#include` paths; list paths are this script's job to surface).

## What the parser does and does not claim

- CMake: source-extension tokens inside `list(APPEND ...)`,
  `set(...)`, `add_library(...)`, `add_executable(...)`,
  `target_sources(...)`. `${CMAKE_CURRENT_SOURCE_DIR}/` and
  `${CMAKE_CURRENT_LIST_DIR}/` prefixes resolve; any other `${...}`
  token (e.g. `${libwww_ROOT}/HTList.c`) is counted `unresolved`,
  never guessed. `file(GLOB ...)` and `include_project_files(...)`
  are counted `globbed`: real files, not enumerable from list text
  (audit 2.13 — "listed in CMake" via glob is not "compiled").
- `.vcxproj`: `ClCompile`/`ClInclude` `Include` attributes,
  backslashes normalised, `$(...)` macros counted unresolved. An
  item excluded from one configuration still counts as listed; this
  compares lists, not per-configuration inputs.
- `project.pbxproj`: `PBXFileReference` source entries resolved
  through the `PBXGroup` hierarchy (a group's `path` prefixes its
  children, its `name` does not). `BUILT_PRODUCTS_DIR`/SDK references
  are skipped; unknown `sourceTree` values (e.g. `CONTRIB_PATH`) are
  counted unresolved.
- Vendored trees are skipped as modules by default, the same list as
  `check-include-case.py` (`Library`, `QTitanRibbon`, `boostlibs`,
  `App.BulletPhysics`, `Network/raknet`, `App/Lua-5.1.4`, `fmod`,
  `ClientShared/rapidjson`); `--no-default-excludes` overrides.
- It does not evaluate CMake conditions: a file appended under
  `if(WIN32)` and one under `elseif(RBX_LINUX)` both count as
  CMake-listed. That is the right model for list parity (the union of
  what CMake can compile) and the wrong model for "what will the
  Linux build compile" — the build itself answers that.

## First measurement (sampled, not a baseline)

Run against the list files of three modules fetched from
`linux-main` @ `7d3c01ff` (App, Base, RobloxStudio — the modules
Studio/core reconciliation depends on first). This was a partial
tree containing only the list files, so `missing-on-disk` is
meaningless there and omitted; a real baseline must be written from a
full checkout or CI, where that bucket is the stale-entry detector.

| Module | cmake | vcxproj | xcodeproj | only-cmake | only-vcxproj | only-xcodeproj |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| App | 1176 | 1177 | 1174 | 22 | 134 | 20 |
| Base | 84 | 88 | 85 | 12 | 6 | 4 |
| RobloxStudio | 174 | 225 | 221 | 0 | 92 | 16 |

Reading the sample:

- **App `only-in-vcxproj` is mostly case.** 114 of the 134 entries
  are capitalised directory spellings (`App/Gui/`, `App/Tool/`,
  `App/Util/`, `App/V8DataModel/`, …) where CMake/Xcode list the
  lowercase on-disk dirs. The `.vcxproj` works on Windows because
  NTFS forgives it; the list itself is wrong for any case-sensitive
  consumer. Normalising those spellings in `App.vcxproj` (a
  Windows-neutral edit) would collapse most of this bucket.
- **App `only-in-cmake` (22)** is the expected platform/generated
  shape: Android/Linux `util/` variants, `util/SoundBackendNone.cpp`,
  the `luaStubs*.h` headers, `ClientShared/DataModelSerialize.cpp`.
  Each still wants a one-line classification when Phase 30 reconciles.
- **Base is close.** `only-in-cmake` (12) is the Android/Linux
  platform files added by the port; `only-in-vcxproj` (6) is
  Durango/Win entries plus `XStudioBuild.h`/`Profiler.h`/`Thread.hpp`
  to classify; `only-in-xcodeproj` (4) includes
  `ClientShared/format_string.h`, which CMake does not list.
- **RobloxStudio `only-in-vcxproj` (92) is mostly generated:**
  72 entries are `moc_*.cpp` Qt meta-object outputs the Windows
  project lists explicitly; the CMake target generates its own, so
  these stay, documented as generated. `only-in-xcodeproj` (16) is
  the Mac crash-reporter/log-provider set. `only-in-cmake` is 0:
  the guarded Linux Studio target lists nothing the other builds
  do not know about, which is the shape every module should reach.
- Unresolved counts are honest gaps, not drift: App CMake 4
  (`${libwww_ROOT}` sources), App Xcode 9 (`CONTRIB_PATH` source
  tree), App/Base CMake `globbed=1` each (`include_project_files`).

## Gate status

Phase 6's gate is "script in CI, drift list shrinking, never
growing". The script and its tests land here; the CI half needs the
Linux workflow (Phase 5, `.github/workflows/linux.yml`, still waiting
to be pasted by hand — the GitHub app lacks `workflows` permission),
and the first real baseline needs a full checkout to write
`missing-on-disk` honestly. Until then the ratchet is runnable
locally by anyone reconciling a module: write a baseline before the
reconciliation commits, and `--baseline` proves each commit only
shrank the drift.
