# Linux include case: the `Util/` callers

Phase 7 (case-sensitive filesystem sweep). The directories on disk are
`App/include/util` and `Base/include/util` -- lowercase -- but a large
set of callers still spells the include `"Util/..."`. That resolves on
Windows and macOS and fails on a case-sensitive Linux filesystem with
`fatal error: Util/Http.h: No such file or directory`, pointing at the
include rather than at the case. Wave 18 F1 fixed this inside
ProgramMemoryChecker and registered the callers as a repo-wide front;
this is that front's first pass, plus the checker hardening it needs.

## The checker

`scripts/check-include-case.py` (Phase 7) already indexes the tree and
reports/fixes includes whose case does not match the file on disk,
including filename case inside the directory (`Util/StandardOut.h` ->
`util/standardout.h`, `Util/http.h` -> `util/Http.h`). Two gaps are
closed here:

- `--fix` stripped a leading `../` or `./`, rewriting a relative
  include into a search-path include (`"../Util/Http.h"` became
  `"util/Http.h"`). Corrections now keep the resolution prefix:
  `"../util/Http.h"`.
- The index is keyed by lower-cased basename instead of scanning every
  path for every distinct include, so a repo-wide run stays cheap
  enough for CI.

`scripts/test_check_include_case.py` covers both, plus ambiguity
(two on-disk spellings differing only by case are reported, never
auto-fixed), backslash separators, angle brackets, comments, unknown
(system/Boost/generated) includes, and the vendored-tree rule:
vendored sources are not scanned as includers but are indexed as
targets. Note the consequence for Lua below.

## Fixed in this pass

47 include lines in 21 files, spelling only, no behaviour change on
any platform (the corrected spelling is the on-disk one everywhere):

- App (12 files): `App/util/ContentProvider.cpp`,
  `App/v8datamodel/Game.cpp`, `App/util/ProtectedString.cpp`,
  `App/util/WinHeap.cpp`, `App/util/WinInet.cpp`,
  `App/util/MD5Hasher.cpp`, `App/util/MachineIdUploader.cpp` and its
  Android/Darwin variants, `App/util/Base64BinaryInputStream.cpp`,
  `App/util/Base64BinaryOutputStream.cpp`, `App/v8datamodel/Stats.cpp`
  (Stats also had `util/http.h` / `util/profiling.h` /
  `util/statistics.h` filename case).
- Network (5): `Client.cpp`, `ClientReplicator.cpp`,
  `Replicator.HashItem.cpp`, `Replicator.HashItem.h`, `Server.cpp` --
  the ProgramMemoryChecker callers wave 18 F1 registered.
  `#include "Util.h"` in the same files is the raknet header, not the
  util directory, and is untouched.
- Base (1): `Base/util/RegistryUtil.cpp` (`Util/RegistryUtil.h` ->
  `util/RegistryUtil.h`, resolving into `Base/include/util`).
- RCCService (1): `RCCService/RCCService.cpp`.
- Lua (2): `App/Lua-5.1.4/src/lauxlib.c`, `lbaselib.c`. These are
  Roblox-modified vendored sources including
  `Util/ProtectedString.h` / `Util/MD5Hasher.h`; the checker excludes
  `App/Lua-5.1.4` from scanning, so it would never have flagged or
  guarded them. Fixed by hand here; the exclude stays, since upstream
  Lua includes are upstream's problem.

Validation: the checker run over exactly these 21 files (with the
real header names indexed) reports 47 problems before and 0 after;
the diff touches include lines only. A synthetic case-sensitive
compile shows `"Util/Http.h"` failing and `"util/Http.h"` building.
No full-repo build has run (linux.yml CI not in place): build
pendente, Phase 7 gate (zero case-mismatched includes in first-party
code) stays open until the residual below is closed and CI runs the
checker.

## Residual: known `Util/` callers not in this pass

These files were identified with the old spelling but are not changed
here; each must be re-verified at the push base before its snapshot
is taken, then fixed with the same mechanical correction (or
`scripts/check-include-case.py --fix` on a full checkout, split by
module, one commit per module):

- RobloxStudio (28 files, mostly `Util/RobloxGoogleAnalytics.h`,
  `Util/HttpAsync.h`, `Util/ContentId.h`, `Util/ProtectedString.h`):
  AuthenticationHelper.cpp, CSGOperations.cpp, CommonInsertWidget.cpp,
  KeepSavedChangesDialog.cpp, LuaSourceBuffer.cpp/.h,
  PlayersDataManager.h, RbxWorkspace.cpp, Roblox.cpp,
  RobloxChatWidget.h, RobloxCookieJar.cpp, RobloxDocManager.cpp,
  RobloxGameExplorer.cpp/.h, RobloxIDEDoc.cpp, RobloxMainWindow.cpp,
  RobloxPluginHost.cpp, RobloxScriptDoc.cpp, RobloxStudioVerbs.cpp,
  RobloxTeamCreateWidget.h, RobloxUser.cpp, RobloxView.cpp,
  RobloxWebPage.cpp, StudioAnalytics.cpp, StudioIntellesense.cpp/.h,
  UserInputUtil.h, ogrewidget.cpp. Studio is the offline priority, so
  this group is first in the follow-up.
- Sound (11 files, mostly `Util/SoundBackend.h`):
  `App/include/util/Sound.h`, `SoundChannel.h`, `SoundEffect.h`,
  `SoundService.h`, `App/util/Sound.cpp`, `SoundBackendFmod.cpp`,
  `SoundBackendNone.cpp`, `SoundChannel.cpp`, `SoundEffect.cpp`,
  `SoundService.cpp`, `App/util/Linux/OpenALBackend.cpp`.

Beyond these, a full-checkout checker run is the only repo-wide
proof: modules never sampled here (Rendering, ClientShared,
WindowsClient, Mac, Android, iOS, tests) may hold more `Util/` -- or
other-directory -- case errors. The follow-up is mechanical:
run the checker on a full checkout, `--fix`, split the result by
module, and wire the checker into linux.yml when that workflow lands
so the class cannot regress.
