/**
 * NativeToolBar.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 *
 * Native Qt toolbar replacement for the QTitanRibbon main window
 * (Phase 70 step 6, docs/linux-qt6-plan.md; decision 2027-01-01:
 * ribbon is dual -- the native toolbar is the default, QTitanRibbon
 * stays an opt-in build flag, RBX_STUDIO_RIBBON=qtitan|native).
 * Design and integration notes: docs/linux-native-toolbar.md.
 *
 * This file is compiled only on the native/Qt 6 path: the Studio
 * CMake target adds NativeToolBar.cpp only when
 * RBX_STUDIO_RIBBON=native (the default) and RBX_STUDIO_QT_MAJOR=6.
 * The guards below make any other inclusion a loud compile error
 * instead of a silently empty toolbar. Windows/macOS keep building
 * RobloxRibbonMainWindow from their IDE projects, untouched; this
 * header is not referenced by them.
 *
 * The toolbar is built from the same layout file the ribbon parses,
 * RobloxStudioRibbon.xml (MainWindow > QuickAccessBar / SystemButton
 * / RibbonBar > TabPage > Group > ...), and reuses the same QAction
 * objects: actions that already exist on the main window (the
 * RBXMainWindow.ui action set) are looked up by objectName through
 * the host hook and added as-is, so their shortcuts, checked/enabled
 * state and existing connections keep working. Actions named in the
 * XML that do not exist yet are created, named, and added to the
 * main window, exactly as RobloxRibbonMainWindow::getAction does.
 *
 * Mapping to native widgets (one QToolBar per ribbon TabPage, shown
 * one at a time behind a page-selector toolbar; groups become a
 * separator plus a group label inside the page toolbar):
 *   SystemButton/SystemPopup -> menu in the main window menu bar,
 *     plus a Recent Files submenu and an Exit action (as the ribbon
 *     system popup had).
 *   QuickAccessBar           -> its own always-visible QToolBar.
 *   MenuButton / SubMenu     -> QMenu on a toolbar button / submenu.
 *   MenuPopupButton          -> split QToolButton whose click runs
 *     the bound (last chosen) menu action, as ToolButtonProxyMenu.
 *   SplitButton              -> checkable-free QAction with a menu,
 *     MenuButtonPopup, triggering the named-action hook.
 *   ActionGroup/ButtonGroup  -> QActionGroup/QButtonGroup with the
 *     ribbon handlers' name/value-store and named-action semantics.
 *   addcheckbox/addcombobox/addradiobutton -> the real widgets in
 *     the toolbar, wired to the same store keys the ribbon used.
 *   ColorPicker              -> button that asks the host hook to
 *     pick a color (ColorPickerFrame stays host-side); without the
 *     hook the button is disabled and named in warnings(), never a
 *     fake picker.
 *   RibbonGallery            -> menu of its gallery items (icon,
 *     caption, user_value); type="color" galleries need the host
 *     color table and are reported unsupported without it.
 * Ribbon-only decoration (theme options, minimize button, context
 * tab colors, ribbon font) has no native equivalent and is recorded
 * in warnings() by name instead of being silently dropped.
 *
 * Everything Studio-specific reaches this class through
 * NativeToolBarHost hooks, so the file depends only on Qt 6
 * Core/Gui/Widgets/Xml and never includes RobloxMainWindow.h (which
 * still inherits the ribbon window; untangling that base class is
 * the integration step, not this file).
 */

#pragma once

#include <QtGlobal>

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#error "NativeToolBar is the Qt 6 native-ribbon path only (Phase 70 step 6). Build the Studio target with RBX_STUDIO_QT_MAJOR=6, or exclude NativeToolBar.cpp from the Qt 4 target."
#endif
#ifdef RBX_STUDIO_RIBBON_QTITAN
#error "NativeToolBar must not be compiled into the RBX_STUDIO_RIBBON=qtitan build; the CMake target adds it only for RBX_STUDIO_RIBBON=native."
#endif

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>

#include <functional>

class QAction;
class QMainWindow;
class QMenu;
class QToolBar;

// Host hooks: every Studio service the ribbon window reached for
// directly, as a callback the integrating main window supplies.
// All hooks are optional; a missing hook degrades to the behaviour
// documented per field (a named warning and the element skipped or
// disabled), never to invented Studio behaviour.
struct NativeToolBarHost
{
    // Existing action by objectName (RobloxRibbonMainWindow::
    // findChildAction). When unset, the host window's children are
    // searched, which finds the RBXMainWindow.ui actions.
    std::function<QAction*(const QString& objectName)> findAction;

    // Named-action dispatch: RobloxMainWindow::commonSlot for
    // iscommonslot actions and IRobloxDoc::handleAction(name,
    // checked) for group/menu/checkbox/combobox/gallery names.
    // Without it those elements still build and toggle, but nothing
    // executes -- recorded once in warnings().
    std::function<void(const QString& objectName, bool checked)> handleNamedAction;

    // NameValueStoreManager::setValue/clear. populateNameValueStore
    // semantics (clear, then objectName plus every dynamic property)
    // are reproduced here on top of these two hooks.
    std::function<void(const QString& storeId, const QString& key, const QVariant& value)> setNameValue;
    std::function<void(const QString& storeId)> clearNameValue;

    // FFlag lookup for fflag="..." elements. Without it, gated
    // elements are skipped and named in warnings(): showing a
    // flag-gated tool by default would be the wrong failure mode.
    std::function<bool(const QString& flagName)> fflagEnabled;

    // UpdateUIManager::onMenuShow equivalent, called on every
    // menu's aboutToShow so the host can refresh enabled/checked
    // state (and fill dynamic menus such as switchWindowsMenu).
    // Note: a slot that identifies the menu through sender()
    // (onMenuShow does) cannot be driven through this hook --
    // the lambda connection makes the toolbar the sender -- so
    // the integrating window connects such a slot directly to
    // each built menu's aboutToShow after the build, which is
    // the connection the ribbon made. This hook is for hosts
    // that take the menu as an argument.
    std::function<void(QMenu* menu)> menuAboutToShow;

    // Fill a MenuButton menu with dynamic children before its XML
    // children are parsed (StudioDeviceEmulator::addEmulationChildren
    // for emulateDeviceAction). Called for every MenuButton; the
    // host decides by objectName.
    std::function<void(QMenu* menu, const QString& objectName)> populateMenu;

    // PluginAction factory for type="plugin" actions. Without it a
    // plain QAction is created and the substitution is warned about
    // once: plugin actions carry activation behaviour this file
    // must not invent.
    std::function<QAction*(const QString& text, QObject* parent)> createPluginAction;

    // RobloxSettings value access for MenuPopupButton setting="true"
    // persistence (key is "<name>_RibbonSetting", as the ribbon).
    std::function<QString(const QString& key, const QString& defaultValue)> loadSetting;
    std::function<void(const QString& key, const QString& value)> saveSetting;

    // Recent Files submenu activation (openRecentFile slot).
    std::function<void(const QString& fileName)> openRecentFile;

    // ColorPickerFrame equivalent: run the picker for the named
    // button, seeded with *selectedIndex, and on accept store the
    // chosen color value/index back and return true. Without it
    // ColorPicker buttons are disabled and named in warnings().
    std::function<bool(const QString& objectName, int* selectedColor, int* selectedIndex)> pickColor;

    // RobloxQuickAccessConfig visibility override for QuickAccessBar
    // entries; receives the XML visible attribute. Without it the
    // XML attribute decides (visible only when visible="true", the
    // ribbon's default when no saved config exists).
    std::function<bool(const QString& objectName, bool xmlVisible)> quickAccessVisible;

    // customizeQuickAccessAction activation (the ribbon opened
    // QuickAccessConfigDialog). The action is appended to the
    // quick-access toolbar either way; without this hook it is
    // disabled and named in warnings() instead of sitting there
    // clickable and dead, because the dialog's apply/save path
    // still has to be retargeted at the native quick-access
    // toolbar before opening it would mean anything.
    std::function<void()> customizeQuickAccess;

    // FFlag::StudioSeparateActionByActivationMethod. When true the
    // host wires iscommonslot/split actions itself, so this class
    // does not connect them to handleNamedAction (the ribbon made
    // the same distinction) and radio buttons are not toggled back
    // from their action's triggered signal.
    bool separateActionByActivationMethod = false;
};

class NativeToolBar : public QObject
{
public:
    // The host window owns the toolbars and menus this creates;
    // this object owns only its bookkeeping and connections, and
    // must outlive the build (parent it to the main window).
    NativeToolBar(QMainWindow* hostWindow, NativeToolBarHost host,
                  QObject* parent = nullptr);
    ~NativeToolBar() override;

    // Parse RobloxStudioRibbon.xml content and build the toolbars
    // into the host window. Returns false with *error set when the
    // XML cannot be read or does not start with <MainWindow> (the
    // ribbon threw in both cases). Building twice is an error.
    bool buildFromXmlFile(const QString& path, QString* error = nullptr);
    bool buildFromXmlData(const QByteArray& xml, QString* error = nullptr);
    bool isBuilt() const { return m_built; }

    // Selector toolbar (page names, plus onlineHelpAction when the
    // host has one), quick-access toolbar, and one toolbar per
    // TabPage in XML order. Null/empty before a successful build.
    QToolBar* selectorToolBar() const { return m_selectorToolBar; }
    QToolBar* quickAccessToolBar() const { return m_quickAccessToolBar; }
    QList<QToolBar*> pageToolBars() const { return m_pageToolBars; }
    QMenu* systemMenu() const { return m_systemMenu; }

    // Show one TabPage toolbar and hide the others (the selector
    // actions follow). Unknown names are ignored.
    void setCurrentPage(const QString& pageName);
    QString currentPage() const { return m_currentPage; }

    // Context tabs (visible="false" TabPages such as scriptMenu)
    // start with their selector action hidden; the host shows the
    // page while its context is active, as the ribbon did.
    void setPageVisible(const QString& pageName, bool visible);

    // Recent Files submenu contents (most recent first, capped at
    // the ribbon's MAX_RECENT_FILES). No-op without a SystemButton.
    void setRecentFiles(const QStringList& files);

    // Parity with RobloxRibbonMainWindow::updateInternalWidgetsState:
    // push enabled/checked state into the checkbox/radio widgets
    // that mirror an action. Safe to call from any thread (queued
    // to the widget's thread, as the ribbon did).
    void updateInternalWidgetsState(QAction* action, bool enabled, bool checked);

    // Actions this build created from the XML because the host had
    // no action of that name (plugin and proxy actions included).
    QList<QAction*> createdActions() const { return m_createdActions; }

    // Everything skipped, disabled or substituted, by element and
    // object name: unsupported ribbon decoration, flag-gated
    // elements without an fflag hook, missing icons, unwired color
    // pickers. Empty means the XML mapped cleanly.
    QStringList warnings() const { return m_warnings; }

protected:
    // Watches the host window for ActionAdded so isProxy actions
    // bind to their real source action when a plugin registers it
    // after the build (RobloxRibbonMainWindow::actionEvent parity).
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Impl;
    Impl* m_impl;
    QMainWindow* m_hostWindow;
    NativeToolBarHost m_host;
    QToolBar* m_selectorToolBar = nullptr;
    QToolBar* m_quickAccessToolBar = nullptr;
    QList<QToolBar*> m_pageToolBars;
    QMenu* m_systemMenu = nullptr;
    QList<QAction*> m_createdActions;
    QStringList m_warnings;
    QString m_currentPage;
    bool m_built = false;

    friend struct NativeToolBarBuilder;
};
