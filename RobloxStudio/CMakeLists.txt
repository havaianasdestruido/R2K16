# Roblox Studio executable target for desktop Linux.
#
# Audit and rationale: docs/linux-studio.md; Qt 6 migration sequence:
# docs/linux-qt6-plan.md (Phase 70). In short: Studio builds today
# only from RobloxStudio.vcxproj (Windows, vendored Qt 4.8.5 in
# Library/Qt, moc/uic/rcc as MSBuild custom rules writing into the
# source tree) and RobloxStudio.xcodeproj (macOS, Qt 4.8.5 frameworks
# from the contrib tree, moc/uic/rcc shell rules writing into
# $DERIVED_FILE_DIR). The root CMake build produces only the roblox
# shared library; this file is the missing Studio target, guarded so
# it changes nothing anywhere else:
#
#   - Non-Linux: returns immediately. Windows/macOS keep their IDE
#     projects byte-identical; Android never sees this directory.
#   - Linux with RBX_BUILD_STUDIO=OFF (the default): returns after
#     declaring the option, so existing Linux configures are
#     unchanged until someone opts in.
#   - Linux with RBX_BUILD_STUDIO=ON and RBX_STUDIO_QT_MAJOR=4 (the
#     default, unchanged from before Phase 70 step 1): requires a
#     system Qt 4 with the same modules the IDE projects link
#     (QtCore, QtGui, QtNetwork, QtXml, QtWebKit).
#   - Linux with RBX_BUILD_STUDIO=ON and RBX_STUDIO_QT_MAJOR=6
#     (Phase 70 step 1): requires system Qt 6 packages (Core, Gui,
#     Widgets, Network, Xml, PrintSupport, Concurrent -- the split
#     of the old QtGui plus the modules the inventory found in use;
#     see docs/linux-qt6-inventory.md), AUTOMOC/AUTOUIC/AUTORCC into
#     the build tree, C++17 on this target only. Configure is the
#     step 1 gate: the web-view sources (step 5) and the ribbon
#     sources (step 6) are still in the source set below and do not
#     compile against Qt 6 until those steps land, which the Qt 6
#     branch warns about at configure time instead of pretending
#     the target builds. The Qt 4 path stays selectable until the
#     Qt 6 target builds; flipping the default and deleting the
#     Qt 4 path is step 8 of the plan, in its own commit.
#
# Wiring: the root CMakeLists.txt declares RBX_BUILD_STUDIO (OFF by
# default) and, when it is ON, add_subdirectory()s this directory
# after the roblox target -- on desktop Linux only; ON anywhere else
# is a root-level configure error, so the non-Linux return below is
# only reached by a standalone configure of this directory. This file
# also configures standalone (cmake -S RobloxStudio) for syntax/guard
# checking, but a real Studio link needs the root build's OBJECT
# libraries behind the roblox target.
# CMAKE_SYSTEM_NAME is empty before project() in a standalone
# configure of this directory, so only a set, non-Linux system name
# (root build on Windows/macOS/Android) returns here.
if(CMAKE_SYSTEM_NAME AND NOT RBX_LINUX AND
   NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
  return()
endif()

# Standalone configure (no root project() yet): give the target a
# project and the same C++ level the root build uses. When included
# from the root, project() already ran and this is skipped.
if(NOT CMAKE_PROJECT_NAME)
  cmake_minimum_required(VERSION 3.12)
  project(RobloxStudio C CXX)
  set(CMAKE_CXX_STANDARD 11)
  if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    return()
  endif()
endif()

option(RBX_BUILD_STUDIO
  "Build the Roblox Studio executable (Linux, system Qt; see docs/linux-studio.md)"
  OFF)
if(NOT RBX_BUILD_STUDIO)
  return()
endif()

# Which system Qt the Linux Studio target builds against. Default 4
# keeps every existing configure byte-identical in behaviour; 6 is
# the Phase 70 port (docs/linux-qt6-plan.md), opt-in until its
# step 8 flips this default. No Qt 5: the wave 7 decision skipped it.
set(RBX_STUDIO_QT_MAJOR "4" CACHE STRING
  "System Qt major version for Linux Studio: 4 (default) or 6 (Phase 70)")
set_property(CACHE RBX_STUDIO_QT_MAJOR PROPERTY STRINGS 4 6)
if(NOT RBX_STUDIO_QT_MAJOR STREQUAL "4" AND
   NOT RBX_STUDIO_QT_MAJOR STREQUAL "6")
  message(FATAL_ERROR
    "RBX_STUDIO_QT_MAJOR=${RBX_STUDIO_QT_MAJOR} is not supported: "
    "use 4 (system Qt 4, the default) or 6 (system Qt 6, Phase 70 "
    "in docs/linux-qt6-plan.md). There is no Qt 5 path.")
endif()

if(RBX_STUDIO_QT_MAJOR STREQUAL "6")
  # Components are the inventory's list (docs/linux-qt6-inventory.md):
  # QtGui split into Gui + Widgets, PrintSupport and Concurrent for
  # the classes that lived in QtGui in Qt 4. No WebEngine: the web
  # view is step 5 of the plan and its decision (system browser on
  # Linux) adds no component here. 6.2 is the floor the port is
  # written against; the configure verified for step 1 is the
  # system Qt 6.4.2 on the development machine, declared as such.
  find_package(Qt6 6.2 COMPONENTS
    Core Gui Widgets Network Xml PrintSupport Concurrent)
  if(NOT Qt6_FOUND)
    message(FATAL_ERROR
      "RBX_BUILD_STUDIO=ON with RBX_STUDIO_QT_MAJOR=6 needs system "
      "Qt 6 development packages (Core, Gui, Widgets, Network, Xml, "
      "PrintSupport, Concurrent; on Debian/Ubuntu: qt6-base-dev). "
      "No Qt 6 was found. This is Phase 70 step 1 in "
      "docs/linux-qt6-plan.md; there is no vendored Qt and no Qt 5 "
      "fallback. Install Qt 6, or configure with "
      "-DRBX_STUDIO_QT_MAJOR=4 for the system Qt 4 path, or "
      "-DRBX_BUILD_STUDIO=OFF.")
  endif()
  message(WARNING
    "RobloxStudio: Qt 6 configure (Phase 70 step 1). The web-view "
    "sources (step 5) and ribbon sources (step 6) are still in the "
    "source set and do not compile against Qt 6 yet; a successful "
    "configure here is not a building Studio. See "
    "docs/linux-qt6-plan.md.")
  set(RBX_STUDIO_QT_LIBRARIES
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Xml
    Qt6::PrintSupport Qt6::Concurrent)
else()
  find_package(Qt4 COMPONENTS QtCore QtGui QtNetwork QtXml QtWebKit)
  if(NOT QT4_FOUND)
    message(FATAL_ERROR
      "RBX_BUILD_STUDIO=ON needs a system Qt 4 (QtCore, QtGui, "
      "QtNetwork, QtXml, QtWebKit), the modules RobloxStudio.vcxproj "
      "and RobloxStudio.xcodeproj link from the vendored Qt 4.8.5. "
      "No Qt 4 was found. The Qt 6 port is Phase 70 "
      "(docs/linux-qt6-plan.md) and is opt-in for now: configure "
      "with -DRBX_STUDIO_QT_MAJOR=6 to use system Qt 6, install "
      "Qt 4 development packages, or configure with "
      "-DRBX_BUILD_STUDIO=OFF.")
  endif()
  include(${QT_USE_FILE})
  set(RBX_STUDIO_QT_LIBRARIES ${QT_LIBRARIES})
endif()

# Source set: RobloxStudio.vcxproj's ClCompile list minus
#   - the 73 checked-in generated files (moc_*.cpp, qrc_*.cpp),
#     regenerated into the build tree below instead;
#   - the 7 Windows-only Win/ sources (DSVideoCaptureEngine,
#     DumpErrorUploader, ErrorUploader, LogManager, VersionInfo,
#     VideoControl, VistaTools) -- their Linux replacements are
#     shell-phase work, and main.cpp already guards their includes
#     with _WIN32;
#   - filewatcher/FileWatcher{Win32,OSX}.cpp (the Linux watcher,
#     filewatcher/FileWatcherLinux.cpp, stays);
#   - stdafx.cpp, the MSVC PCH translation unit (stdafx.h itself is
#     still included by the sources and guards its Windows parts).
set(RBX_STUDIO_SOURCES
  ../App/script/LuaVMDummy.cpp
  ../ClientShared/SDLGameController.cpp
  AddEmulationDeviceDialog.cpp
  AuthenticationHelper.cpp
  AuthoringSettings.cpp
  AutoSaveDialog.cpp
  CloudEditAdornable.cpp
  CommonInsertWidget.cpp
  ../ClientShared/DataModelSerialize.cpp
  CSGOperations.cpp
  DebuggerClient.cpp
  DebuggerWidgets.cpp
  DocDockManager.cpp
  DocDockWidget.cpp
  DocTabManager.cpp
  ExternalHandlers.cpp
  filewatcher/FileWatcher.cpp
  filewatcher/FileWatcherLinux.cpp
  FindDialog.cpp
  KeepSavedChangesDialog.cpp
  ManageEmulationDeviceDialog.cpp
  PlayersDataManager.cpp
  RobloxChatWidget.cpp
  RobloxFindWidget.cpp
  FunctionMarshaller.cpp
  GalleryItemColor.cpp
  InsertObjectListWidget.cpp
  InsertObjectListWidgetItem.cpp
  InsertServiceDialog.cpp
  LuaSourceBuffer.cpp
  MachineConfig.cpp
  ../ClientBase/MachineConfiguration.cpp
  main.cpp
  MobileDevelopmentDeployer.cpp
  NameValueStoreManager.cpp
  ogrewidget.cpp
  PairRbxDeviceDialog.cpp
  PropertyItems.cpp
  QtUtilities.cpp
  RbxContent.cpp
  RbxWorkspace.cpp
  ../ClientBase/ReflectionMetadata.cpp
  ../ClientBase/RenderSettingsItem.cpp
  RenderStatsItem.cpp
  Roblox.cpp
  RobloxApplicationManager.cpp
  RobloxBasicDoc.cpp
  RobloxBrowser.cpp
  RobloxContextualHelp.cpp
  RobloxCookieJar.cpp
  RobloxCustomWidgets.cpp
  RobloxDiagnosticsView.cpp
  RobloxDocManager.cpp
  RobloxGameExplorer.cpp
  RobloxIDEDoc.cpp
  RobloxInputConfigDialog.cpp
  RobloxKeyboardConfig.cpp
  RobloxMainWindow.cpp
  RobloxMouseConfig.cpp
  RobloxNetworkAccessManager.cpp
  RobloxNetworkReply.cpp
  RobloxObjectBrowserDoc.cpp
  RobloxPrizeAwarder.cpp
  RobloxPropertyWidget.cpp
  RobloxQuickAccessConfig.cpp
  RobloxReportView.cpp
  RobloxRibbonMainWindow.cpp
  RobloxSavingStateDialog.cpp
  RobloxScriptDoc.cpp
  RobloxScriptReview.cpp
  RobloxSettings.cpp
  RobloxSettingsDialog.cpp
  RobloxStudioVerbs.cpp
  RobloxTaskScheduler.cpp
  RobloxTeamCreateWidget.cpp
  RobloxTextOutputWidget.cpp
  RobloxToolBox.cpp
  RobloxTreeWidget.cpp
  RobloxTutorials.cpp
  LinuxOpenUrl.cpp
  RobloxUser.cpp
  RobloxView.cpp
  RobloxWebDoc.cpp
  RobloxWebPage.cpp
  ScriptAnalysisWidget.cpp
  ScriptComboBox.cpp
  ScriptPickerDialog.cpp
  ScriptSideWidget.cpp
  ScriptSyntaxHighlighter.cpp
  ScriptTextEditor.cpp
  SelectionHighlightAdornable.cpp
  ShortcutHelpDialog.cpp
  SplineEditor.cpp
  StudioAnalytics.cpp
  StudioDeviceEmulator.cpp
  StudioIntellesense.cpp
  StudioSerializerHelper.cpp
  StudioUtilities.cpp
  UserInput.cpp
  UserInputUtil.cpp
  WebDialog.cpp
  RobloxPluginHost.cpp
  UpdateUIManager.cpp)

# Headers the .vcxproj runs moc on (its Moc item list).
set(RBX_STUDIO_MOC_HEADERS
  AuthenticationHelper.h
  AddEmulationDeviceDialog.h
  CommonInsertWidget.h
  FindDialog.h
  AutoSaveDialog.h
  DocDockManager.h
  DocDockWidget.h
  DocTabManager.h
  DebuggerClient.h
  DebuggerWidgets.h
  RobloxFindWidget.h
  InsertObjectListWidget.h
  InsertServiceDialog.h
  MachineConfig.h
  ogrewidget.h
  PropertyItems.h
  QtUtilities.h
  RbxContent.h
  RbxWorkspace.h
  Roblox.h
  KeepSavedChangesDialog.h
  MobileDevelopmentDeployer.h
  ManageEmulationDeviceDialog.h
  PairRbxDeviceDialog.h
  RobloxApplicationManager.h
  RobloxBrowser.h
  RobloxCustomWidgets.h
  RobloxDiagnosticsView.h
  RobloxDocManager.h
  RobloxIDEDoc.h
  RobloxMainWindow.h
  RobloxObjectBrowserDoc.h
  RobloxPropertyWidget.h
  RobloxScriptDoc.h
  RobloxScriptReview.h
  RobloxSettings.h
  RobloxSettingsDialog.h
  RobloxStudioVerbs.h
  RobloxCookieJar.h
  RobloxInputConfigDialog.h
  RobloxKeyboardConfig.h
  RobloxMouseConfig.h
  RobloxContextualHelp.h
  RobloxGameExplorer.h
  RobloxChatWidget.h
  PlayersDataManager.h
  RobloxNetworkReply.h
  RobloxPrizeAwarder.h
  RobloxRibbonMainWindow.h
  RobloxQuickAccessConfig.h
  RobloxTaskScheduler.h
  RobloxTextOutputWidget.h
  RobloxToolBox.h
  RobloxTreeWidget.h
  RobloxView.h
  RobloxWebDoc.h
  ScriptSideWidget.h
  ScriptSyntaxHighlighter.h
  ScriptTextEditor.h
  RobloxUser.h
  RobloxWebPage.h
  ScriptComboBox.h
  RobloxTutorials.h
  ScriptAnalysisWidget.h
  SplineEditor.h
  ScriptPickerDialog.h
  RobloxTeamCreateWidget.h
  StudioIntellesense.h
  StudioDeviceEmulator.h
  WebDialog.h
  RobloxPluginHost.h
  UpdateUIManager.h)

# Forms the .vcxproj runs uic on (its Uic item list).
set(RBX_STUDIO_UI_FORMS
  AddEmulationDevDialog.ui
  AutoSave.ui
  ManageEmulationDevDialog.ui
  PairRbxDevDialog.ui
  RBXMainWindow.ui
  Roblox Studio 2013 dialog.ui
  TeamCreate.ui)

if(RBX_STUDIO_QT_MAJOR STREQUAL "6")
  # AUTOMOC/AUTOUIC/AUTORCC (target properties below) generate into
  # the build tree from the headers, forms and .qrc listed here;
  # nothing is written into the source tree, unlike the IDE rules.
  add_executable(RobloxStudio
    ${RBX_STUDIO_SOURCES}
    ${RBX_STUDIO_MOC_HEADERS}
    ${RBX_STUDIO_UI_FORMS}
    RobloxStudio.qrc)
  set_target_properties(RobloxStudio PROPERTIES
    AUTOMOC ON
    AUTOUIC ON
    AUTORCC ON)
  # Qt 6 headers require C++17; scoped to this target so the root
  # build and the Qt 4 path keep their existing language level.
  target_compile_features(RobloxStudio PRIVATE cxx_std_17)
else()
  qt4_wrap_cpp(RBX_STUDIO_MOC_SOURCES ${RBX_STUDIO_MOC_HEADERS})
  qt4_wrap_ui(RBX_STUDIO_UI_HEADERS ${RBX_STUDIO_UI_FORMS})
  qt4_add_resources(RBX_STUDIO_RCC_SOURCES RobloxStudio.qrc)

  add_executable(RobloxStudio
    ${RBX_STUDIO_SOURCES}
    ${RBX_STUDIO_MOC_SOURCES}
    ${RBX_STUDIO_UI_HEADERS}
    ${RBX_STUDIO_RCC_SOURCES})
endif()

# Defines from the IDE projects, minus WIN32/QT_DLL/_SECURE_SCL and
# USE_PCH_HEADERS (no MSVC PCH on Linux). QT_NO_KEYWORDS is load
# bearing: Studio sources use Q_SIGNALS/Q_SLOTS spellings.
target_compile_definitions(RobloxStudio PRIVATE
  RBX_STUDIO_BUILD
  QT_ROBLOX_STUDIO
  QT_NO_KEYWORDS
  QT_THREAD_SUPPORT
  MACONLY_ADVANCED_DOCK_WIDGETS
  BOOST_THREAD_PROVIDES_FUTURE_CONTINUATION)
if(RBX_STUDIO_QT_MAJOR STREQUAL "6")
  # AUTOMOC passes this target's compile definitions to moc, and
  # moc predefines no platform macro of its own (verified with the
  # system Qt 6.4.2 moc: only Q_MOC_RUN). Q_OS_LINUX is already
  # defined by Qt headers for the compiler; defining it here too
  # keeps moc's view of platform-guarded Q_OBJECT classes and
  # slots identical to the compiler's (Phase 70 step 3 moves the
  # guards to Q_OS_* spellings). Linux-only file, so no other
  # platform's moc ever sees this.
  target_compile_definitions(RobloxStudio PRIVATE Q_OS_LINUX)
endif()

# Include directories from RobloxStudio.vcxproj, minus the vendored
# Windows trees (Library/Qt, Library/SDL2, Library/boost, Win,
# Library/DSBaseClasses, Library/SDK): Linux takes Qt/Boost/SDL2
# from the system modules the root build already includes, and
# fmod/include stays because SoundBackendFmod.cpp is the only
# first-party file that includes FMOD headers and the root FMOD
# module exposes headers only on Linux.
target_include_directories(RobloxStudio PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
  ${CMAKE_CURRENT_BINARY_DIR}
  ${CMAKE_CURRENT_SOURCE_DIR}/../ClientBase
  ${CMAKE_CURRENT_SOURCE_DIR}/../Base/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../App/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../Network
  ${CMAKE_CURRENT_SOURCE_DIR}/../Network/raknet/Source
  ${CMAKE_CURRENT_SOURCE_DIR}/../Network/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../fmod/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../RbxTestHooks
  ${CMAKE_CURRENT_SOURCE_DIR}/../Rendering/AppDraw/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../Rendering/RbxG3D/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../Rendering/g3d/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../Rendering/g3d/png
  ${CMAKE_CURRENT_SOURCE_DIR}/../App.BulletPhysics
  ${CMAKE_CURRENT_SOURCE_DIR}/../Rendering/GfxBase/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../Rendering/GfxRender
  ${CMAKE_CURRENT_SOURCE_DIR}/../ClientShared
  ${CMAKE_CURRENT_SOURCE_DIR}/../QTitanRibbon/include
  ${CMAKE_CURRENT_SOURCE_DIR}/../CSG
  ${CMAKE_CURRENT_SOURCE_DIR}/../Rendering/GfxCore/include)

if(TARGET roblox)
  target_link_libraries(RobloxStudio PRIVATE roblox ${RBX_STUDIO_QT_LIBRARIES})
else()
  # Standalone configure: syntax/guard checking only. Say so instead
  # of failing at generate time with an undefined-target error that
  # hides the real missing piece (the root build).
  message(WARNING
    "RobloxStudio: no roblox target in this configure, so the "
    "executable will not link the engine. Configure from the repo "
    "root with -DRBX_BUILD_STUDIO=ON instead "
    "(see docs/linux-studio.md).")
  target_link_libraries(RobloxStudio PRIVATE ${RBX_STUDIO_QT_LIBRARIES})
endif()

# QTitanRibbon (qtnribbon3.lib on Windows, libqtnribbon.dylib on
# macOS) has no Linux build in the repo; replacing or removing it is
# Phase 70 step 6 (docs/linux-qt6-plan.md). Link it only when the builder
# points at a locally built archive, and warn otherwise -- the
# ribbon symbols will be unresolved, which must not look like a
# successful Studio link.
set(RBX_STUDIO_QTITANRIBBON_LIBRARY "" CACHE FILEPATH
  "Path to a locally built QTitanRibbon archive for Linux Studio")
if(RBX_STUDIO_QTITANRIBBON_LIBRARY)
  target_link_libraries(RobloxStudio PRIVATE
    ${RBX_STUDIO_QTITANRIBBON_LIBRARY})
else()
  message(WARNING
    "RobloxStudio: RBX_STUDIO_QTITANRIBBON_LIBRARY is unset and "
    "QTitanRibbon has no Linux build in the repo; ribbon symbols "
    "will not resolve. See docs/linux-studio.md (Phase 70).")
endif()
