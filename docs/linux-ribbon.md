# Linux Studio ribbon: two switchable backends

Decision recorded 2027-01-01 (Pato), Phase 70 step 6 in
`docs/linux-qt6-plan.md`. This document is the decision record; the
build flag lands in `RobloxStudio/CMakeLists.txt` and the native
toolbar itself is separate work. Nothing here changes Windows or
macOS: `RobloxStudio.vcxproj` and `RobloxStudio.xcodeproj` keep
building the QTitanRibbon main window exactly as before, and the
Linux CMake file returns immediately off Linux.

## The decision

Linux Studio gets **two switchable ribbon backends**, chosen at
configure time:

| `RBX_STUDIO_RIBBON` | Backend | Default |
| --- | --- | --- |
| `native` | Plain Qt toolbars/menus (`QToolBar`/`QMenu` over the existing `QAction`s), no QTitanRibbon dependency | **yes** |
| `qtitan` | The existing QTitanRibbon main window (`RobloxRibbonMainWindow`, `GalleryItemColor`), linked against a QTitanRibbon archive the builder supplies | opt-in |

The default is `native` because Linux priority is stability first
and QTitanRibbon has no Linux/Qt 6 build in this repo: the repo
carries its headers (`QTitanRibbon/include`) and the Windows/macOS
binaries the IDE projects link (`qtnribbon3.lib`,
`libqtnribbon.dylib`), but no Linux archive. Making the default
depend on a library nobody can fetch from the repo would make the
default Linux Studio configure unbuildable. Whoever has (or builds)
a QTitanRibbon for their Qt can still get the ribbon UI by opting
in explicitly; nobody is forced onto it, and nobody loses it.

## Gains and losses, briefly

`native` (default):

- Gains: zero extra dependency beyond system Qt; offline-first
  like the rest of the Linux Studio; one less binary whose Qt
  version must match the system Qt; the actions are already the
  shared currency (429 `QAction` occurrences in the inventory), so
  toolbars/menus reuse them instead of duplicating commands.
- Losses: no ribbon look-and-feel parity with Windows/macOS
  (galleries, quick-access bar, ribbon themes/minimise); the
  toolbar layout is new work that has to be maintained beside the
  ribbon layout; colour-gallery style pickers need a native
  replacement or a declared absence.

`qtitan` (opt-in):

- Gains: the existing ribbon main window, galleries and
  quick-access bar as on Windows/macOS; layout defined by the
  same ribbon XML the IDE builds use; no second toolbar layout to
  maintain for whoever runs this backend.
- Losses: the builder must supply a QTitanRibbon archive built
  for Linux against the same Qt major (and compatible enough
  minor) as the Studio target -- the repo does not provide one,
  and configure fails with a clear error instead of pretending
  the ribbon linked; an extra external binary in the link, with
  its own licensing/build provenance outside this repo; the
  Qtitan-facing sources still carry the Qt 4-era spellings the
  Qt 6 port is removing elsewhere.

## How to switch

From the repo root, Linux only, Studio opt-in as before
(`docs/linux-studio.md`):

```sh
# Default: native Qt toolbars, no QTitanRibbon anywhere in the link.
cmake -S . -B build -DRBX_BUILD_STUDIO=ON -DRBX_STUDIO_QT_MAJOR=6
# (RBX_STUDIO_RIBBON=native is the default; spelling it out is fine.)

# Opt-in: QTitanRibbon main window. The archive path is required;
# configure stops with an error naming this variable if it is
# unset or points at a file that does not exist.
cmake -S . -B build-qtitan -DRBX_BUILD_STUDIO=ON -DRBX_STUDIO_QT_MAJOR=6 \
  -DRBX_STUDIO_RIBBON=qtitan \
  -DRBX_STUDIO_QTITANRIBBON_LIBRARY=/path/to/libqtnribbon.a
```

Use a separate build directory per backend (as above): the flag
changes the source set, include directories and link line, and a
fresh directory keeps the two configurations from contaminating
each other's caches. Any other value of `RBX_STUDIO_RIBBON` is a
configure-time error naming the two accepted values; there is no
silent fallback. With `RBX_BUILD_STUDIO=OFF` (the default) the
flag is validated but nothing is built, exactly as before.

What the flag does in `RobloxStudio/CMakeLists.txt`:

- `native`: `RobloxRibbonMainWindow.cpp` and `GalleryItemColor.cpp`
  (and the `RobloxRibbonMainWindow.h` moc entry) are excluded from
  the target, `QTitanRibbon/include` is not on the include path,
  no QTitanRibbon archive is linked (a set
  `RBX_STUDIO_QTITANRIBBON_LIBRARY` is warned about and ignored),
  and the target compiles with `RBX_STUDIO_RIBBON_NATIVE` defined.
- `qtitan`: those sources stay, `QTitanRibbon/include` is added,
  the archive from `RBX_STUDIO_QTITANRIBBON_LIBRARY` is linked,
  and the target compiles with `RBX_STUDIO_RIBBON_QTITAN` defined.
- `RobloxStudio/StudioRibbon.h` is the one place code asks which
  backend it was built with (`StudioRibbon::backend()`), instead
  of open-coding the defines; it includes no Qtitan header either
  way.

## What this does not do yet

This is the switch, not the toolbar. The native toolbar
implementation, and fencing the ribbon-type references in the
other Studio files (the inventory counted 32 files referencing
ribbon types; e.g. `RobloxRibbonMainWindow.h` includes
`<QtitanRibbon.h>` unconditionally and
`RobloxQuickAccessConfig.h` forward-declares
`Qtitan::RibbonQuickAccessBar`), are the follow-up work that makes
the `native` target compile and link. Until that lands, a
successful `native` configure is not a building Studio -- the
same honesty rule as the Qt 6 step 1 warning. The web-view call
sites are likewise untouched here (system-browser decision,
`docs/linux-webview.md`).

Build status: no full Studio build has run with either backend;
verification so far is configure-level only (see the commit that
adds the flag). The Phase 70 step 6 gate -- Studio main window
opens on Linux, actions reachable, and for `native` no Qtitan
symbol in the link -- stays open until the toolbar work lands and
a real build runs.
