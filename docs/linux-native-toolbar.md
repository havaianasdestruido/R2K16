# Native Qt toolbar (Phase 70 step 6, ribbon dual)

> **Status: integrated.** `NativeToolBar.h/.cpp` landed as new
> files, the CMake wiring is in `RobloxStudio/CMakeLists.txt`,
> `RobloxMainWindow` builds the native layout in its constructor
> (wave 11, hooks audited wave 12, quick-access/populateMenu
> wired wave 13), and the plugin host adopts the
> Terrain/Transform groups from the native pages (wave 13;
> init order confirmed wave 14, below). What is **not** done:
> a full Studio build/link of the native target -- configure
> success and the offscreen harness below are not a building
> Studio. Decision (Pato, 2027-01-01): the ribbon
> is dual -- a native Qt toolbar is the default
> (`RBX_STUDIO_RIBBON=native`), QTitanRibbon stays available behind
> `RBX_STUDIO_RIBBON=qtitan` for whoever builds it. This executes
> option 2(a) of `docs/linux-qt6-plan.md` step 6 without deleting
> the ribbon path. Windows/macOS IDE builds are untouched.

## What it is

`NativeToolBar` builds plain QtWidgets toolbars from the same
layout file the ribbon parses, `RobloxStudioRibbon.xml`, reusing
the same `QAction` objects. Actions that already exist on the main
window (the `RBXMainWindow.ui` set) are looked up by `objectName`
and added as-is, so shortcuts, checked/enabled state and existing
connections keep working; actions named only in the XML are
created, named and added to the main window, exactly as
`RobloxRibbonMainWindow::getAction` did. The file depends only on
Qt 6 Core/Gui/Widgets/Xml: every Studio service arrives through
the `NativeToolBarHost` hooks, so it never includes
`RobloxMainWindow.h` (which inherits `QMainWindow` directly on
the native backend and the ribbon window only on qtitan/IDE).

Layout: a page-selector toolbar (one exclusive checkable action
per `TabPage`, plus `onlineHelpAction` at the right end) and the
quick-access toolbar share the first row; below a toolbar break,
one `QToolBar` per `TabPage` occupies the second row, shown one at
a time. Groups inside a page are a separator plus a group label.
All toolbars are ordinary movable `QToolBar`s with stable
`objectName`s, so `QMainWindow::saveState/restoreState` and the
standard toolbar visibility menu work on them.

## Element mapping

| XML | Native | Notes |
| --- | --- | --- |
| `SystemButton`/`SystemPopup` | menu in the menu bar | same children, then Recent Files submenu, then Exit |
| `QuickAccessBar` | own always-visible `QToolBar` | existing actions only; XML `visible` or the `quickAccessVisible` hook decides; `customizeQuickAccessAction` appended when present |
| `TabPage` | `QToolBar` + selector action | `visible="false"` pages start hidden (`setPageVisible` for context tabs) |
| `Group` | separator + label | label removed if every child is gated away |
| `addaction` | reused/created `QAction` | `iscommonslot` wired once per action; `type="plugin"` via host factory; `isProxy` binds to the real source on `ActionAdded` |
| `addcheckbox` / `type="checkbox"` | `QCheckBox` in the toolbar | mirrors the same-named action; non-action mode writes `enabled`/`checked` store keys and dispatches the name |
| `addradiobutton` / `type="radio"` | `QRadioButton` | click triggers the action; state syncs from the action (see deviations) |
| `addcombobox` | `QComboBox` | `activated` writes `index`/`user_value` store keys, no named dispatch |
| `ActionGroup` | `QActionGroup`, reused by name | `singleselect` quirk preserved (non-exclusive + manual uncheck) |
| `ButtonGroup` | `QButtonGroup` | default-checked value stored at build |
| `MenuButton`/`SubMenu` | `QMenu` | `aboutToShow` hook (UpdateUIManager), `populateMenu` hook for dynamic children, `handleMenuTrigger` semantics preserved |
| `MenuPopupButton` | split `QToolButton` | face runs the bound action after the item-selected dispatch, menu choice rebinds, `setting="true"` persists `<name>_RibbonSetting` |
| `SplitButton` | `QAction` with menu, `MenuButtonPopup` | trigger dispatches the name unless separate-activation is on |
| `ColorPicker` | `QToolButton` + `pickColor` hook | no hook: disabled and named in `warnings()`, never a fake picker |
| `RibbonGallery` | button + menu of gallery items | caption/icon/`user_value`, first item checked; `type="color"` disabled without the host color table |
| `GroupOptionsMenu` | "Options" button + menu | `useActionName` dispatch semantics preserved |
| `addseparator` | toolbar/menu separator | `visible="false"` spacers dropped |

Handler semantics mirror `RobloxRibbonMainWindow.cpp`:
`populateNameValueStore` (clear, then `objectName` plus dynamic
properties), the group/menu/checkbox/combobox/gallery store keys,
and named dispatch (`commonSlot` / `IRobloxDoc::handleAction`)
through `handleNamedAction`. Dynamic properties (`user_value`,
`visible`, `enabled`, `requiresauthentication`) are stamped as the
ribbon stamped them, for UpdateUIManager. `fflag` elements are
skipped when the flag is off, and skipped with a named warning
when no `fflagEnabled` hook is supplied -- showing a gated tool by
default is the wrong failure mode. `iswinonly`/`ismaconly`
elements are skipped on Linux. Ribbon-only decoration (minimize
button, theme options, ribbon font, context-tab title/color) has
no native equivalent and is recorded in `warnings()` by name.

Deliberate deviations, each also noted at the code site:

- Radio buttons sync checked state from their action instead of
  being toggled on every trigger (the ribbon's toggle unchecked
  the button the user had just clicked).
- `selectChangesText="true"` is honoured (the ribbon tested the
  always-false member before reading the attribute, so it never
  took effect).
- `iscommonslot` is connected once per action, not once per XML
  occurrence; one `QAction` in three toolbars is still one action.

## CMake wiring (done, `RobloxStudio/CMakeLists.txt`)

`RBX_STUDIO_RIBBON` is a cache string, `native` by default,
`qtitan` the opt-in; any other value fails at configure with the
accepted values named. Non-Linux returns before the variable
exists, so Windows/macOS never see it. Native mode:

- appends `NativeToolBar.cpp` to the Studio sources and removes
  `RobloxRibbonMainWindow.cpp` / `GalleryItemColor.cpp` plus the
  ribbon moc entry, so no Qtitan header is needed and no Qtitan
  symbol can enter the link;
- requires `RBX_STUDIO_QT_MAJOR=6` (NativeToolBar is Qt 6 only;
  its header `#error`s on Qt 4), failing at configure with the
  way out instead of mid-compile;
- defines `RBX_STUDIO_RIBBON_NATIVE` (qtitan defines
  `RBX_STUDIO_RIBBON_QTITAN` instead; exactly one of the two),
  keeps the QTitanRibbon include path and link out entirely,
  and warns if a leftover `RBX_STUDIO_QTITANRIBBON_LIBRARY`
  from a qtitan configure of the same build directory is set.

`NativeToolBar` has no `Q_OBJECT`, so AUTOMOC needs no entry for
it. Compiling it into a qtitan or Qt 4 build is a loud `#error`,
by design.

## Main window integration (done, wave 11; hooks audited wave 12, wired wave 13)

`RobloxMainWindow` inherits `QMainWindow` + `Ui::RBXMainWindow`
under `RBX_STUDIO_RIBBON_NATIVE` (defined only by the Linux CMake
target for `RBX_STUDIO_RIBBON=native`, the default) and builds the
ribbon layout with `NativeToolBar` from the same
`RobloxStudioRibbon.xml`, at the same constructor point where
`setupRibbonBar()` ran. The qtitan Linux build and the
Windows/macOS IDE projects never define the macro and keep the
QTitanRibbon window exactly as before. Hooks bind:

| Hook | Studio service |
| --- | --- |
| `findAction` | `findChild<QAction*>` |
| `handleNamedAction` | `commonSlotHelper` (document `handleAction` plus dock/play-doc fallbacks) |
| `setNameValue`/`clearNameValue` | `NameValueStoreManager::singleton()` |
| `fflagEnabled` | `RBX::GlobalAdvancedSettings::singleton()->getFFlag` (unknown flag skips the element) |
| `menuAboutToShow` | unset on purpose: `UpdateUIManager::onMenuShow()` identifies the menu through `sender()`, so the built menus are connected to that slot directly after the build (`Qt::UniqueConnection`) -- the connection the ribbon made. The hook remains for hosts that take the menu as an argument. |
| `populateMenu` | wave 13: `StudioDeviceEmulator::addEmulationChildren(this, menu)` for `emulateDeviceAction`, at the same point the ribbon called it (before the menu's XML children); the emulator's native signature takes the window as `QMainWindow*`. Other menus keep their XML children, as on the ribbon. |
| `createPluginAction` | `new PluginAction(text, parent)` |
| `loadSetting`/`saveSetting` | `RobloxSettings` |
| `openRecentFile` | `RobloxMainWindow::openRecentFile` |
| `pickColor` | real `ColorPickerFrame`, seeded/positioned as `handleColorPickMenu` did |
| `quickAccessVisible` | saved `Roblox Quick Access Config` QSettings array read directly; after the build, `RobloxQuickAccessConfig::loadQuickAccessConfig()` applies the saved set to the bar wholesale (wave 13 -- before that nobody called it native, and the save would have overwritten a saved set naming non-XML actions), and `saveApplicationStates()` saves it back without a native fence |
| `customizeQuickAccess` | wave 13: real `QuickAccessConfigDialog`, created once, toggled show/hide/raise with the ribbon's exact semantics; its accept path applies to `quickAccessToolBar()` through `RobloxQuickAccessConfig` and `saveApplicationStates()` persists it, so the appended action is live, not disabled-and-warned |
| `separateActionByActivationMethod` | `FFlag::StudioSeparateActionByActivationMethod` |

### `isRibbonStyle()` semantics

`isRibbonStyle()` is a **layout** question, not a backend
question: true means the ribbon layout (AuthoringSettings UIStyle
== Ribbon, the default), false means the classic menu/toolbar
layout, on every platform. It does **not** return false on the
native backend (an earlier draft of this doc said it should):
every call site in `RobloxMainWindow.cpp` branches layout, not
backend, on it, and the classic layout must stay selectable. What
renders the ribbon layout is the build's choice -- QTitanRibbon
(`ribbonBar()`) on Windows/macOS and the Linux qtitan opt-in,
`NativeToolBar` (`nativeToolBar()`, NULL in the classic layout --
null-check it) on the Linux native default. Code that needs the
bar itself branches on `RBX_STUDIO_RIBBON_NATIVE`, never on
`isRibbonStyle()` alone. The consumers that once read it as
"Qtitan present" have been retargeted in waves 11-13 (plugin
host adoption, quick-access apply/save, device emulator
signature); any new consumer must branch on the backend macro.

`updateInternalWidgetsState` and `updateRecentFilesUI` forward to
the toolbar; `toggleRibbonMinimize` hides/shows the page toolbars
leaving selector plus quick-access; the native ribbon layout
persists geometry/window state under its own settings keys
(`_native`, not `_ribbon`) so neither backend restores the other's
layout. The `.ui` `commandToolBar` coexists with the page
toolbars, as it did under the ribbon.

## Plugin host init order (confirmed, wave 14)

`RobloxPluginHost::init()` adopts the Terrain/Transform groups
from the pages the layout built -- NativeToolBar page toolbars
on the native backend (`initNativeAdoption`, wave 13), ribbon
pages on qtitan/IDE -- so the pages must exist when it runs.
They do, structurally, with no code move needed:

1. `RobloxMainWindow`'s constructor builds the ribbon layout
   (`setupNativeToolBar()` native, `setupRibbonBar()` qtitan)
   when `isRibbonStyle()`, and `setupViewMenu()` in the classic
   layout. A failed native build throws out of the constructor
   instead of leaving a half-built toolbar.
2. The caller of `init()` is `RobloxIDEDoc::openStream()`
   (before `loadPlugins` in the same function). The earliest
   document open is `handleCommandLineOptions()` at the end of
   the main-window constructor -- after the layout block -- and
   every later open goes through the finished window. The
   classic layout adopts nothing in `init()`, as before.
3. `init()` runs on every document open; adoption is guarded
   per group (an adopted Terrain/Transform id is kept, a
   failed one is retried), so a repeat call neither duplicates
   registration nor loses a group that was missing once.

The invariant is recorded at the constructor layout block in
`RobloxMainWindow.cpp`: do not move document opening above it.
Adoption failure itself stays a named `MESSAGE_ERROR`
(`PluginHostNativeAdoptionUnavailable` and friends) with a
real `QToolBar` fallback, never a fake group -- see
`docs/linux-plugin-host.md`. This is a reading proof over the
named files, not a running Studio: the full native build is
still pending, so no runtime adoption has been observed.

## Blockers found in the shipped XML

- `RobloxStudio/RobloxStudioRibbon.xml` line 406 (`addWatchAction`)
  had a duplicated `tooltip` attribute that `QDomDocument`
  rejected whole-file. Fixed in wave 11 (both the repo XML and
  the Release copy); the native layout builds from the shipped
  file. The parser still reports the exact line/column on any
  future malformed layout instead of guessing.
- Two icon paths cannot resolve even with the `.qrc` loaded:
  `duplicateSelectionAction` uses `:RibbonBar/...` (missing slash)
  and `manageEmulationDeviceAction` uses `images/...` (no resource
  prefix). Missing icons are named in `warnings()`.

## Verification

Compiled and run offscreen against system Qt 6.4.2
(`QT_QPA_PLATFORM=offscreen`, `QT_NO_KEYWORDS` as the Studio
target defines), with a harness `QMainWindow` supplying fake host
actions/hooks: 68 checks, 0 failures, also clean under
AddressSanitizer and `-Wall -Wextra`. The synthetic XML exercises
every element above (page switching, quick access, system menu,
recent files, commonslot, checkbox/radio/combobox, action and
button groups, menu buttons, popup-button rebinding, split
button, color picker hook, gallery, group options, fflag and
platform skips, proxy binding after build, bad-XML errors). The
shipped XML, with only the line-406 duplicate attribute removed
locally, builds 7 pages (Home 37, Model 39, Terrain 12, Test 21,
View 42, Plugins 3, scriptMenu 36 toolbar actions) and 178
created actions against an empty host; its warnings are the
missing `.qrc` icons in the harness, the two unwired color
pickers, the context-tab decoration and the minimize button
(`populateMenu` for `emulateDeviceAction` and
`customizeQuickAccess` were wired in wave 13, after that
harness run). Wave 13 additionally ran an 18/18 Qt 6 offscreen
harness over the quick-access/populateMenu wiring and an 11/11
harness over the real NativeToolBar for Terrain/Transform
adoption. The Studio target build itself is still pending --
the wiring is in, but no full native build/link has run, and
the wave-14 init-order confirmation above is reading plus a
comment-only change, not a runtime observation.
