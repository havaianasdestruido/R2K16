# Roblox Studio Qt 6 inventory (Phase 70 gate, wave 8)

> **Status: inventory only. No Qt bump is executed or implied.**
> The wave 7 decision stands (`docs/linux-studio.md`): when Phase 70
> executes, Studio moves to Qt 6 system packages on Linux, skipping
> Qt 5. This document is the widget/module inventory that decision
> required before any port code, plus what a system Qt 6 covers and
> does not cover. The migration sequence is in
> `docs/linux-qt6-plan.md`. Until that plan runs, the guarded CMake
> target keeps requiring a system Qt 4 and the vendored Qt 4.8.5
> keeps serving the Windows/macOS IDE projects.

## How this was measured

Base: `linux-main` @ `451d3c47`. Counts are real, from reading the
source text, not estimates:

- Directory listing and file contents via the GitHub API
  (`get_file_contents`, ref `refs/heads/linux-main`):
  `RobloxStudio/` top level (239 entries: 232 files, 7 directories)
  plus `filewatcher/`, `mac/` and `Tests/`.
- 224 source files selected (`.h`/`.cpp`/`.ui`/`.qrc`/`.mm`),
  221 fetched and counted, 3 failed to fetch and are excluded from
  every count below. `search_code` returns no results for this repo
  (not indexed), so it was not used.
- Counts are textual occurrences (regex over the fetched text),
  so comments and strings can inflate a number slightly; file
  counts next to them bound that. Generated files
  (`moc_*.cpp`, `qrc_RobloxStudio.cpp`, `ui_*.h`) are not in the
  fetched set and not counted.
- System Qt checked on this machine: Qt 6.4.2
  (`qt6-base-dev`, CMake packages under
  `/usr/lib/x86_64-linux-gnu/cmake/`), `moc`/`uic`/`rcc` present.
  Package availability beyond that is the local apt candidate
  table, named as such.

Scope note: this inventories `RobloxStudio/` only. Qt is linked by
the Studio executable, not by the root `roblox` target, so the
shared core is out of scope for the port.

## Modules linked today vs Qt 6 homes

The IDE projects and the guarded CMake target link five Qt 4
modules. Their Qt 6 equivalents:

| Qt 4 module (today) | Qt 6 home | System package here |
| --- | --- | --- |
| QtCore | Qt6::Core | installed (6.4.2) |
| QtGui (widgets included) | split: Qt6::Gui + **Qt6::Widgets** | both installed |
| QtNetwork | Qt6::Network | installed |
| QtXml (`QDom*`) | Qt6::Xml | installed |
| QtWebKit (`QWebView`/`QWebPage`/…) | **removed upstream since Qt 5.6**; successor is Qt WebEngine (Qt6::WebEngineWidgets), a separate module | **not installed**; apt candidate `qt6-webengine-dev` 6.4.2 exists |

Modules the code touches that were inside QtGui in Qt 4 and are
separate Qt 6 modules, all present in `qt6-base-dev` here:
Qt6::PrintSupport (`QPrintDialog`, `QPrintPreviewDialog`,
`QPageSetupDialog` — 1 occurrence each), Qt6::Concurrent
(`QtConcurrentRun` include, `QFuture` 3, `QFutureWatcher`).
Qt6::OpenGL / Qt6::OpenGLWidgets are installed but unused by
Studio sources (zero `QGL*`/`QOpenGL*` occurrences — rendering goes
through the engine, not a Qt GL widget).

Not used at all (zero occurrences in the fetched set), so no
package is needed for them: QtSql, QtSvg, QtScript, QML/Declarative,
Phonon/multimedia, ActiveQt (`QAx*`), Qt3Support, QDBus, QtTest.
That is good news: the port needs Core, Gui, Widgets, Network, Xml,
PrintSupport, Concurrent — all in the base system Qt 6 — plus a
decision on WebEngine (below).

## Class inventory (top of 259 distinct `Q*` tokens)

Occurrences / files, textual count over the 221 fetched files.
The long tail is ordinary Widgets/Core usage that exists in Qt 6
under the same names; the classes that need work are listed in the
next sections.

| Class | Occurrences | Files | Qt 6 |
| --- | ---: | ---: | --- |
| QString | 2147 | 153 | Core, same |
| QWidget | 461 | 100 | Widgets |
| QAction | 429 | 41 | Gui (moved from Widgets in Qt 6) |
| QObject | 258 | 82 | Core, same |
| QPoint / QEvent / QList | 200 / 199 / 196 | 42 / 56 / 49 | Core/Gui, same |
| QMessageBox | 192 | 27 | Widgets |
| QTreeWidgetItem / QListWidgetItem | 160 / 154 | 23 / 23 | Widgets |
| QIcon / QDir / QKeySequence | 140 / 137 / 133 | 43 / 21 / 17 | Gui/Core |
| QTextCursor / QMetaObject / QModelIndex | 128 / 122 / 122 | 8 / 25 / 22 | Gui/Core |
| QApplication | 121 | 34 | Widgets |
| QLineEdit / QMenu / QPushButton / QColor / QLabel | 115 / 108 / 107 / 106 / 105 | 30 / 25 / 27 / 26 / 28 | Widgets/Gui |
| QStringList / QSizePolicy / QMouseEvent / QVariant | 104 / 103 / 93 / 93 | 41 / 18 / 31 / 28 | Core/Widgets/Gui |
| QDialog / QKeyEvent / QSettings / QFont | 80 / 80 / 77 / 73 | 40 / 32 / 24 / 22 | Widgets/Gui/Core |
| QToolButton / QRegExp / QPainter | 72 / 72 / 70 | 16 / 15 / 25 | Widgets; **QRegExp removed** (below); Gui |
| QFile / QTreeWidget / QFrame / QTimer | 69 / 68 / 68 / 67 | 15 / 21 / 20 / 35 | Core/Widgets |
| QStyleOptionViewItem | 66 | 17 | Widgets (V4 variant removed, below) |
| QRect / QChar / QTextDocument / QMap / QUrl | 63 / 62 / 61 / 58 / 57 | 23 / 11 / 11 / 24 / 18 | Core/Gui |
| QDockWidget / QWebSettings / QComboBox | 57 / 54 / 53 | 16 / 5 / 17 | Widgets; **WebKit**; Widgets |

183 distinct Qt `#include`s. The most included: `QObject` (27),
`QSettings` (19), `QApplication`/`QDialog`/`QString`/`QLineEdit`
(18 each), `QDir`/`QPushButton`/`QLabel` (16), `QPainter` (15).
Module umbrella includes still present: `<QtCore>`, `<QtGui>`,
`<QtXml>`, `<QtNetwork>`, `<QtWebKit>` (2 files), `<QtDebug>` —
these have no direct Qt 6 equivalent for Gui/WebKit and become
per-class or module includes.

## Signals, slots and the meta-object system

This is the part that looks scary and mostly is not:

- `Q_OBJECT`: 136 occurrences in 71 files. Unchanged in Qt 6;
  AUTOMOC replaces the `qt4_wrap_cpp` / MSBuild custom rules.
- `Q_SLOTS` 136 (66 files), `Q_SIGNALS` 36 (27), `Q_EMIT` 93 (26),
  `Q_INVOKABLE` 30 (12), `Q_PROPERTY` 3 (1 file). All still valid
  Qt 6, and already keyword-free, which matches the existing
  `QT_NO_KEYWORDS` define. No `signals:`/`slots:` keyword sections
  and no `foreach` were found.
- `connect(`: 484 calls in 66 files, of which **440 use the old
  string-based `SIGNAL()`/`SLOT()` form** (`SIGNAL(` 447 in 65
  files, `SLOT(` 470 in 64). String-based connect still compiles
  and works in Qt 6 — it is not removed — so this is not a blocker.
  It is, however, unchecked at compile time; converting 440 call
  sites to pointer-to-member connect is a large mechanical change
  that should be its own later cleanup, not a Phase 70 prerequisite.
- `QMetaObject::invokeMethod`: 121 calls in 25 files. The
  string-name overloads still exist in Qt 6; same remark as above.
- `QSignalMapper`: 5 occurrences. Still in Qt6::Core.
- `QTimer::singleShot`: 28 in 14 files; the receiver/context
  overloads are the Qt 6 idiom, the old form still works.
- `deleteLater`: 48 in 19 files. Unchanged.

## QtWebKit: the one real removal

111 `QWeb*` occurrences in 13 files:

| Class | Occurrences | Files |
| --- | ---: | ---: |
| QWebSettings | 54 | 5 |
| QWebPage | 29 | 7 |
| QWebFrame | 10 | 7 |
| QWebView | 9 | 6 |
| QWebElement | 6 | 4 |
| QWebHitTestResult | 2 | 1 |
| QWebElementCollection | 1 | 1 |

Files: `RobloxBrowser.{h,cpp}` (183-line .cpp; `RobloxBrowser`
derives from `QWebView`), `RobloxWebPage.{h,cpp}` (derives from
`QWebPage`, overrides `acceptNavigationRequest(QWebFrame*, …)`,
`chooseFile(QWebFrame*, …)`, `triggerAction(QWebPage::WebAction)`,
`userAgentForUrl`), `RobloxWebDoc.{h,cpp}` (351-line .cpp, the
browser document type with address bar), `WebDialog.{h,cpp}`
(embedded web dialogs: upload, import asset), plus references in
`RbxWorkspace.cpp`, `RobloxContextualHelp.cpp`,
`RobloxMainWindow.{h,cpp}`, `RobloxToolBox.cpp`,
`RobloxTutorials.cpp`, `UpdateUIManager.cpp`.

What Qt 6 offers instead, and what it does not:

- **Qt WebEngine** (`QWebEngineView`/`QWebEnginePage`, package
  `qt6-webengine-dev`, candidate 6.4.2 here, not installed) is the
  designated successor and covers view/page/navigation/user-agent/
  settings at a coarse level. It does **not** cover the synchronous
  DOM API this code uses: `QWebFrame`, `QWebElement`,
  `QWebElementCollection`, `QWebHitTestResult` and
  `addToJavaScriptWindowObject`-style bridging have no equivalent;
  JavaScript runs asynchronously (`runJavaScript` with callback)
  and native bridging goes through Qt WebChannel. Every
  `QWebFrame`/`QWebElement` call site (17 occurrences) is a
  redesign, not a rename. WebEngine also drags a full Chromium
  into the install, which sits badly with the offline-first
  priority for pages that mostly fail offline anyway.
- **Reduced/no web view on Linux**: stub or remove the browser doc
  and web dialogs behind the Linux guard, opening URLs in the
  system browser (`QDesktopServices::openUrl`, already used 31
  times in 11 files). Upload/import-asset flows that depend on the
  embedded page would need a native fallback or stay unavailable
  on Linux until scoped.
- The inventory cannot decide this; it sizes it: 13 files, 111
  occurrences, 4 files that are web-view implementations
  (`RobloxBrowser`, `RobloxWebPage`, `RobloxWebDoc`, `WebDialog`)
  and 9 that only reference them. The plan document carries the
  options; the choice is a Phase 70 execution decision, with the
  wave 7 revisit trigger if it makes the port disproportionate.

## Removed or renamed APIs (non-WebKit)

Each row: occurrences / files in the fetched set, and the Qt 6
replacement. None of these is large; together they are the
compile-error list of the first Qt 6 build.

| Qt 4 API | Count | Qt 6 |
| --- | ---: | --- |
| `Q_WS_MAC` / `Q_WS_WIN32` / `Q_WS_WIN` | 34 / 15 / 7 (56 total, 28 files) | removed; use `Q_OS_MACOS` / `Q_OS_WIN` / `Q_OS_LINUX` (already present: `Q_OS_WIN32` 6, `Q_OS_MAC` 2, `Q_OS_LINUX` 2, `Q_OS_MACX` 1 — the old spellings also need normalising) |
| `QRegExp` (+ `indexIn`/`cap`/`exactMatch` 14) | 72 / 15 files | removed from Core; `QRegularExpression` (syntax differences per call site) or Qt5Compat's `QRegExp` (separate package, apt candidate `libqt6core5compat6-dev`, not installed) as a temporary bridge |
| `QString::toAscii()` | 28 / 9 files | removed; `toLatin1()` |
| `QDesktopWidget` (+ `QApplication::desktop()` 9, `availableGeometry`/`screenGeometry` 7) | 8 / 8 files | removed; `QScreen` via `QGuiApplication::screens()` / `primaryScreen()` |
| `QStyleOptionViewItemV4` | 14 | removed; `QStyleOptionViewItem` with `initFrom` |
| `QHeaderView::setResizeMode` | 13 / 10 files | renamed `setSectionResizeMode` (since Qt 5) |
| `QWheelEvent::delta()` | 3 / 2 files | removed; `angleDelta().y()` |
| `QString::null` | 3 | removed; `QString()` |
| `qSort`/`qStableSort` | 5 | removed; `std::sort`/`std::stable_sort` |
| `QMouseEvent::globalPos()`/`pos()` | 96 combined / 21 files | deprecated in Qt 6 in favour of `globalPosition()`/`position()` (QPointF); still compiles in 6.4, churn only if warnings-as-errors |
| `QVariant::Type` uses | 7 | `QVariant::type()` deprecated for `typeId()`/`metaType()`; still compiles |
| `QToolbar` / `QPushbutton` / `QTextstream` includes | 1 each | wrong-case includes that only work on case-insensitive filesystems; must be fixed for Linux regardless of Qt version |
| `winId()` / `paintEngine()` | 7 / 1 | still present; `winId` forces native window creation — audit, not a rename |

Not found (zero occurrences), so no work: `QTextCodec`,
`QRegExpValidator`, `QMatrix`, `QGLWidget`, `QSound`, `QScript*`,
`QSvg*`, `QSql*`, `QDeclarative*`, `QAx*`, `foreach`,
`QString::fromAscii`. `QDesktopServices` (31 / 11 files) moved to
Qt6::Gui and keeps `openUrl`. `QDomDocument`/`QDomElement`
(10 / 80) stay in Qt6::Xml. `QNetworkAccessManager` (9),
`QNetworkReply` (32 / 10 files), `QSslError` (11 / 4),
`QNetworkCookie(Jar)` (10/4), `QTcpSocket` (11 / 2),
`QUdpSocket` (5), `QLocalSocket` (3), `QSharedMemory` (3 / 2),
`QFileSystemWatcher` (1) all stay in Core/Network with the same
names; SSL error handling signatures changed since Qt 4
(`sslErrors` list form) and will surface at compile time in
`RobloxWebDoc`'s `sslErrorHandler`.

## Forms (.ui) and resources (.qrc)

7 `.ui` files (the 7 `Uic` forms of the `.vcxproj`):
`AddEmulationDevDialog.ui`, `AutoSave.ui`,
`ManageEmulationDevDialog.ui`, `PairRbxDevDialog.ui`,
`RBXMainWindow.ui`, `Roblox Studio 2013 dialog.ui`,
`TeamCreate.ui`. Widget classes used across them (textual count):
QWidget 32, QLabel 21, QPushButton 16, QMenu 14, QDockWidget 14,
QToolBar 7, QFrame 6, QDialog 5, QStackedWidget 5, QLineEdit 2,
QGroupBox 2, QSpinBox 2, QCheckBox 1, QListWidget 1,
QMainWindow 1, QStatusBar 1, QMenuBar 1, QDialogButtonBox 1.
No custom-widget declarations were found in the forms. All of
these classes exist in Qt6::Widgets and Qt 6 `uic` (present here)
reads Qt 4-era `.ui` XML; the risk is not the format but
`RBXMainWindow.ui`, which the ribbon main window builds on
(below). AUTOUIC replaces `qt4_wrap_ui`.

`RobloxStudio.qrc`: 1 resource file (369 embedded files per the
wave 6 audit). AUTORCC replaces `qt4_wrap_resources`; `QResource`
is used in `RobloxMainWindow.cpp`. Fonts (12 TTF + 12 OTF in the
tree) load via `QFontDatabase` (3 occurrences), unchanged in Qt 6.

## QTitanRibbon

Direct Qtitan includes are few — `QtitanRibbon.h`,
`QtnRibbonStyle.h`, `QtnRibbonQuickAccessBar.h`,
`QtnRibbonGallery.h` in `RobloxRibbonMainWindow.h`,
`QtnRibbonGallery.h` in `GalleryItemColor.h`,
`QtnStyleHelpers.h` in `GalleryItemColor.cpp` — but the ribbon
surface is not: 724 `*Ribbon*` token occurrences in 32 files
(own classes included, e.g. `RobloxRibbonMainWindow`), and
`RBXMainWindow.ui` plus the quick-access config
(`RobloxQuickAccessConfig`) are built around it. There is no
Linux/Qt 6 build of QTitanRibbon in the repo (wave 6/7 already
recorded `RBX_STUDIO_QTITANRIBBON_LIBRARY` as an explicit cache
path that warns when unset). Qt 6 system packages do not cover
this at all: the options remain replace with plain QtWidgets
toolbars/menus on Linux, or no ribbon on Linux. This is the
second-largest unknown after WebKit, and it is a UI-behaviour
decision, not a compile fix.

## What system Qt 6 covers / does not cover, summary

Covered by the installed Qt 6.4.2 base packages: everything in
Core/Gui/Widgets/Network/Xml/PrintSupport/Concurrent above —
i.e. the overwhelming majority of the 259 `Q*` tokens, all 7
forms, the `.qrc`, moc/uic/rcc via AUTOMOC/AUTOUIC/AUTORCC.

Not covered, needs a decision or a bridge package:

1. QtWebKit (111 occurrences, 13 files) — WebEngine is a
   different, async API and a separate heavy package
   (`qt6-webengine-dev`, candidate only here); DOM/JS-bridge call
   sites have no equivalent.
2. QTitanRibbon (32 files reference ribbon types) — no system
   package exists; replace or drop on Linux.
3. `QRegExp` (72 / 15 files) — rewrite to `QRegularExpression`
   or bridge with Qt5Compat (`libqt6core5compat6-dev`, candidate
   only here) and remove the bridge later.
4. Small removed-API list above (`Q_WS_*`, `toAscii`,
   `QDesktopWidget`, `QStyleOptionViewItemV4`, `setResizeMode`,
   `delta()`, `QString::null`, `qSort`, wrong-case includes) —
   mechanical, bounded, listed with counts.

Explicitly not a blocker: the 440 string-based `connect()` calls
and 121 `invokeMethod` calls compile in Qt 6 as-is.

## Limits of this inventory

- 3 of 224 selected source files failed to fetch and are excluded;
  counts are therefore a floor, not exact totals.
- Textual counting: comments/strings may inflate; macros that
  generate Qt usage are invisible. The first real Qt 6 compile is
  the ground truth this inventory approximates.
- Only `RobloxStudio/` was inventoried. Shared code Studio links
  (App, ClientShared, …) is Qt-free by design of the current
  targets; if a future target pulls Qt into shared code, that
  needs its own inventory.
- Package facts are this machine's Qt 6.4.2 install and apt
  candidate table, not a claim about every distro. The plan
  should name minimum Qt 6 version and packages per distro family
  when Phase 70 executes.
