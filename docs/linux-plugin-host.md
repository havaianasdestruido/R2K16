# Linux plugin host (RobloxPluginHost) per ribbon backend

Phase 70, wave 12 F1. Ribbon decision: `docs/linux-ribbon.md`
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

## Declared unavailable in the native backend

Named in `RobloxPluginHost::init()` (one `MESSAGE_INFO` line)
instead of faked:

- Adoption of the ribbon Terrain/Transform groups and their
  existing actions. A plugin asking for a "Terrain" or
  "Transform" toolbar gets its own real `QToolBar` and fresh
  buttons; there is no text de-duplication against the
  `NativeToolBar` page actions, and plugin buttons do not land
  inside the Terrain/Model pages.
- With adoption goes the Convert To Smooth cloud-edit guard in
  `handlePluginAction()`, which keys off the adopted action id
  (`m_ConvertToSmoothID` stays 0 native; action ids start at 1).
- Ribbon group width recalculation after button creation
  (QTitan-only layout concern; `QToolBar` lays itself out).

`m_TerrainToolbarID` / `m_TransformToolbarID` are now initialized
to 0 in the constructor (they were uninitialized; the qtitan
`init()` assigns real ids, the native backend never adopts).

## Qtitan / IDE backends

Unchanged behaviour: every fenced block is the original code,
including the runtime ribbon-vs-classic choice, Terrain group
deletion handling, and quick-access insertion. The only
behaviour change outside the native backend is the `isVisible`
property now also being maintained on the classic QToolBar path
(see above) and the two toolbar ids starting at 0 instead of
uninitialized.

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
