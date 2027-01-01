# Linux plugin host (RobloxPluginHost) per ribbon backend

Phase 70, wave 12 F1; Terrain/Transform adoption wave 13 F3. Ribbon decision: `docs/linux-ribbon.md`
(`RBX_STUDIO_RIBBON=native` default, `qtitan` opt-in). This note
records how `RobloxStudio/RobloxPluginHost.{h,cpp}` behaves in
each backend after fencing its QTitanRibbon references behind
`#if !defined(RBX_STUDIO_RIBBON_NATIVE)`, the same guard the
quick-access config and the main window already use.

## Why compile-time fencing, not `isRibbonStyle()`

`RobloxMainWindow::isRibbonStyle()` keeps its layout meaning on
the native backend: true means the ribbon layout rendered by
`NativeToolBar`, not QTitanRibbon (see the comment in
`RobloxMainWindow.h`). The plugin host used it to choose between
Qtitan ribbon groups and plain `QToolBar`s, so in a native build
it took the Qtitan branch at runtime and referenced
`ribbonBar()` / `Qtitan::RibbonGroup`, which do not exist there.
The backend choice is therefore compile-time in this file; the
runtime `isRibbonStyle()` choice is preserved verbatim in the
qtitan Linux build and in the Windows/macOS IDE builds, which
never define `RBX_STUDIO_RIBBON_NATIVE`.

## Native backend: plugins work, on QToolBars

Plugin loading, settings, metadata, CSG, script-doc and wiki
paths are backend-neutral and unchanged. Toolbar hosting takes
the `QToolBar` path the classic (non-ribbon) UI style always
used, which is real hosting, not a stub:

- `createToolbar` / `onCreateToolbar`: a real `QToolBar` added
  to the main window, hidden until the plugin shows it.
- `createButton` / `onCreateButton`: a real `PluginAction`
  parented to that toolbar, checkable, connected to
  `handlePluginAction`, also added to the main window for
  shortcut customization. Icons scale to the classic 16px.
- `hideToolbars` / `disableToolbars` / `deleteToolbars` operate
  on the `QToolBar`; deletion removes its actions from the map
  and `deleteLater`s the toolbar.
- Quick-access: `mapProxyAction` / `addToQuickAccessBar` still
  run, because `RobloxQuickAccessConfig` stores the collection
  natively (only the Qtitan bar widget is absent); `init()` marks
  the plugin host initialized as the ribbon path does. Wiring
  that collection into `NativeToolBar`'s quick-access toolbar is
  main-window integration work, not plugin-host work.
- `actionState()` visibility: the QToolBar branch now sets the
  `isVisible` action property on creation and on show/hide, as
  the ribbon branch always did; before this the classic path
  never set it, so `actionState()` could not report a QToolBar
  plugin action as valid.

## Native Terrain/Transform adoption (wave 13)

No longer declared unavailable. `init()` adopts both groups
from the `NativeToolBar` page toolbars (`initNativeAdoption()`):
page toolbars are named by TabPage, groups inside a page are a
label plus separator, so the page toolbar is the hosting widget
and its `PluginAction`s are the group.

- Terrain: every `PluginAction` on the Terrain page (the XML's
  only group there; label/separator and any future non-plugin
  action are excluded) is registered exactly as the ribbon
  adoption registered the group actions -- action id,
  `m_TextActionMap` by text, checkable, `data()` = id,
  `triggered()` -> `handlePluginAction()`, `isVisible`
  property true. `Convert To Smooth` sets `m_ConvertToSmoothID`,
  so the cloud-edit guard in `handlePluginAction()` works
  native again.
- Transform: only the `Transform` `PluginAction` on the Model
  page, ribbon parity (not the whole Tools group).
- `createToolbar("Terrain"/"Transform")` returns the adopted id
  and `createButton` de-duplicates adopted texts, both backends;
  a genuinely new button lands at the end of the hosting page
  toolbar (Terrain page / Model page), the real equivalent of
  landing in the ribbon group -- native groups have no widget
  to append into.
- Show/hide and enable/disable on an adopted id act on the
  group's `PluginAction`s (adopted plus plugin-added on that
  page), never on the page toolbar: `NativeToolBar` owns which
  page is current, and disabling Transform must not disable the
  Model tools around it. `getToolbarName()` names the group
  (Transform, not Model), so the Smooth Terrain/Terrain
  exclusion in `onShowToolbars()` works native.
- `deleteToolbars()` on an adopted id strips plugin-added
  buttons from the page and re-shows the group; adopted
  actions, registration and the page toolbar stay, so the next
  `createToolbar("Terrain")` returns the same id with
  de-duplication intact. (The ribbon handler also unmapped
  actions parented to the group; native adopted actions are
  parented to the main window and keeping them registered is
  what de-duplication promises.)
- Failure is a named `MESSAGE_ERROR`, never a fake group:
  `PluginHostNativeAdoptionUnavailable` (no built
  `NativeToolBar` at init), `PluginHostNativeTerrainAdoptionUnavailable`,
  `PluginHostNativeTransformAdoptionUnavailable`. The id stays
  0 and `createToolbar()` falls back to a real `QToolBar` of
  the plugin's own. Terrain and Transform adopt independently;
  a second `init()` retries only the unadopted one. Classic
  layout (`isRibbonStyle()` false) adopts nothing, as before.

Still genuinely unavailable native, by construction: a Plugins
page group for new plugin toolbars (the native layout has no
Plugins page; they get real `QToolBar`s), Smooth Terrain as a
group on the Terrain page (its own `QToolBar`; the exclusion
logic above still applies), and ribbon group width
recalculation (QTitan-only; `QToolBar` lays itself out).

## Qtitan / IDE backends

Runtime ribbon-vs-classic choice, Terrain group deletion and
quick-access insertion keep their meaning. Wave 13 hardened the
`m_RibbonGroupMap` edges without changing valid-path behaviour:
lookups use `value()` (the old `operator[]` inserted a null
entry for a QToolBar-only id in ribbon style, then dereferenced
it in show/enable/createButton and polluted `contains()` for
delete), show/enable/createButton fall through to the QToolBar
branch for non-group ids, a missing Plugins/Terrain page in
`onCreateToolbar` is `PluginHostRibbonPageMissing` instead of a
null dereference, `init()` checks `ribbonBar()`, adopts Terrain
and Transform independently (Transform was nested inside the
Terrain search and skipped forever when it missed) and names
adoption failure (`PluginHostTerrainAdoptionUnavailable`,
`PluginHostTransformAdoptionUnavailable`,
`PluginHostRibbonAdoptionUnavailable`), and `createToolbar`
never hands a plugin id 0 after a failed adoption -- it falls
through to a real toolbar, both backends. Earlier wave-12
changes stand: `isVisible` maintained on the classic QToolBar
path, toolbar ids initialized to 0.

## Validation (build pending)

No full Studio build ran (no clone/build of the repo in this
wave; CI `linux.yml` is still the real proof). What was checked:

- Preprocessor simulation (`gcc -E`, includes stripped) of both
  files in linux+native, linux+qtitan and windows-ide configs:
  native output has zero Qtitan/RibbonGroup/RibbonPage/ribbonBar
  references, qtitan and IDE outputs keep them, brace balance 0
  in all three, guard `#if`/`#endif` counts match.
- A Qt 6.4.2 offscreen sandbox harness exercising the exact Qt
  calls of the native branch (`QMainWindow::addToolBar`,
  `PluginAction` parented to the toolbar, `isVisible` property,
  show/enable, `deleteLater` removal): PASS. It is a harness of
  the operations, not a compile of the repo translation unit.
- Wave 13: the same preprocessor simulation on the edited
  header/cpp (native zero Qtitan references, qtitan/IDE zero
  native-adoption references, braces balanced), plus a Qt 6.4.2
  offscreen harness compiling the real `NativeToolBar` and
  running the adoption operations against XML-built Terrain/
  Model pages (PluginAction-only adoption, Convert To Smooth
  id, text de-duplication map, Transform scoping, page-end
  plugin button, strip-on-delete keeping registration):
  11 checks PASS. `RobloxPluginHost.cpp` itself still has not
  compiled; that needs the Studio target.
