# Native Qt toolbar (Phase 70 step 6, ribbon dual)

> **Status: toolbar implementation landed as new files
> (`RobloxStudio/NativeToolBar.h/.cpp`); CMake wiring and the main
> window base-class untangling are integration work, specified
> below, not done here.** Decision (Pato, 2027-01-01): the ribbon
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
`RobloxMainWindow.h` (which still inherits the ribbon window).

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

## CMake wiring (integration, `RobloxStudio/CMakeLists.txt`)

Not done in this front (the file is another front's). The wiring
the integration needs:

```cmake
set(RBX_STUDIO_RIBBON "native" CACHE STRING
  "Studio ribbon: native (default, Qt toolbar) or qtitan (QTitanRibbon)")
set_property(CACHE RBX_STUDIO_RIBBON PROPERTY STRINGS native qtitan)
if(NOT RBX_STUDIO_RIBBON STREQUAL "native" AND
   NOT RBX_STUDIO_RIBBON STREQUAL "qtitan")
  message(FATAL_ERROR "RBX_STUDIO_RIBBON=${RBX_STUDIO_RIBBON} is not supported: use native or qtitan")
endif()
if(RBX_STUDIO_RIBBON STREQUAL "native")
  if(NOT RBX_STUDIO_QT_MAJOR STREQUAL "6")
    message(FATAL_ERROR "RBX_STUDIO_RIBBON=native needs RBX_STUDIO_QT_MAJOR=6 (NativeToolBar is Qt 6 only); use qtitan for the Qt 4 path")
  endif()
  list(APPEND RBX_STUDIO_SOURCES NativeToolBar.cpp)
  list(REMOVE_ITEM RBX_STUDIO_SOURCES RobloxRibbonMainWindow.cpp GalleryItemColor.cpp)
  list(REMOVE_ITEM RBX_STUDIO_MOC_HEADERS RobloxRibbonMainWindow.h GalleryItemColor.h)
  # QTitanRibbon include dir and RBX_STUDIO_QTITANRIBBON_LIBRARY
  # link/warning apply only to the qtitan branch.
else()
  target_compile_definitions(RobloxStudio PRIVATE RBX_STUDIO_RIBBON_QTITAN)
endif()
```

`NativeToolBar` has no `Q_OBJECT`, so AUTOMOC needs no entry for
it. Compiling it into a qtitan or Qt 4 build is a loud `#error`,
by design.

## Main window integration (not done here)

`RobloxMainWindow` currently inherits `RobloxRibbonMainWindow`.
The native path needs it to inherit `QMainWindow` + `Ui::RBXMainWindow`
when `RBX_STUDIO_RIBBON=native`, with `setupRibbonBar()` replaced
by a `NativeToolBar` build whose hooks bind:

| Hook | Studio service |
| --- | --- |
| `findAction` | `findChild<QAction*>` (default already does this) |
| `handleNamedAction` | `commonSlot` / current doc `handleAction(name, checked)` |
| `setNameValue`/`clearNameValue` | `NameValueStoreManager::singleton()` |
| `fflagEnabled` | `RBX::GlobalAdvancedSettings::singleton()->getFFlag` |
| `menuAboutToShow` | `UpdateUIManager::Instance().onMenuShow()` |
| `populateMenu` | `StudioDeviceEmulator::Instance().addEmulationChildren` for `emulateDeviceAction`; dynamic fill for `switchWindowsMenu` |
| `createPluginAction` | `new PluginAction(text, parent)` |
| `loadSetting`/`saveSetting` | `RobloxSettings` |
| `openRecentFile` | `RobloxMainWindow::openRecentFile` |
| `pickColor` | `ColorPickerFrame` run, returning its selected color/index |
| `quickAccessVisible` | `RobloxQuickAccessConfig` |
| `separateActionByActivationMethod` | `FFlag::StudioSeparateActionByActivationMethod` |

Plus: `updateInternalWidgetsState` and `updateRecentFilesUI`
forward to the toolbar (`setRecentFiles`), the `scriptMenu`
context page is shown/hidden with `setPageVisible`,
`isRibbonStyle()` returns false, `toggleRibbonMinimize` becomes a
no-op or toolbar-visibility toggle, and the plugin-facing
`createRibbonPage`/`createRibbonGroup` API needs a native
equivalent or a declared absence. The `.ui` `commandToolBar`
coexists with the page toolbars; whether it stays is a layout
decision for integration.

## Blockers found in the shipped XML

- `RobloxStudio/RobloxStudioRibbon.xml` line 406 (`addWatchAction`)
  has a duplicated `tooltip` attribute. `QDomDocument` rejects the
  whole file (`Attribute 'tooltip' redefined`), so neither the
  ribbon nor the native toolbar can build from it as shipped --
  unless the resources-folder copy differs from the repo copy.
  One-line fix: drop the trailing `tooltip=""`. The parser reports
  the exact line/column instead of guessing.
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
pickers, `emulateDeviceAction` without `populateMenu`, the
context-tab decoration and the minimize button. The Studio target
build itself is pending the wiring above and was not run.
