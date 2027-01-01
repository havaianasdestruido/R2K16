/**
 * RobloxPluginHost.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once 

// QT Headers
#include <QDir>
#include <QImage>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QList>
#include <QVariant>

// Boost Headers
#include <boost/function.hpp>

// Roblox headers
#include "v8datamodel/StudioPluginHost.h"
#include "reflection/reflection.h"

class QToolBar;
class QAction;

// Linux native ribbon (RBX_STUDIO_RIBBON=native, the default;
// docs/linux-ribbon.md, docs/linux-plugin-host.md): there is no
// QTitanRibbon in this build, so the Qtitan types below only exist
// in the qtitan backend (and in the Windows/macOS IDE builds,
// which never define RBX_STUDIO_RIBBON_NATIVE). Plugin toolbars
// are real QToolBars on the main window in the native build --
// the same path the classic (non-ribbon) UI style always used --
// so plugins load and their buttons work. The Terrain and
// Transform groups are adopted from the NativeToolBar page
// toolbars (wave 13): the adopted toolbar id maps to the page
// QToolBar hosting the group's PluginActions, so createButton
// de-duplication, the Convert To Smooth cloud-edit guard and
// show/enable/delete keep their ribbon meaning. Only the
// Plugins-page group hosting for new plugin toolbars stays a
// plain QToolBar (there is no Plugins page in the native
// layout); adoption failure is a named error in init(), never
// a fake group.

namespace RBX
{
	class DataModel;
}

#if !defined(RBX_STUDIO_RIBBON_NATIVE)
namespace Qtitan
{
    class RibbonGroup;
    class RibbonPage;
}
#endif

class RobloxPluginHost: public QObject, public RBX::IStudioPluginHost
{
    Q_OBJECT

public:

    RobloxPluginHost(QObject *pParent);
    virtual ~RobloxPluginHost();

	void init();

    /**
     * RBX::IStudioPluginHost
     */
    void setNotifier(RBX::IHostNotifier *notifier);
    void* createToolbar(const std::string& name);
    void* createButton(void *tbId, const std::string& text, const std::string& tooltip, const std::string& iconFilePath);
    void setButtonActive(void *bId, bool active);
	void setButtonIcon_deprecated(void* buttonId, const std::string& iconFilePath);
	void setButtonIcon(void* butonId, const std::string& iconImage);
	void buttonIconFailedToLoad(void* buttonId);
    void hideToolbars(const std::vector<void*> &toolbars, bool hide);
    void disableToolbars(const std::vector<void*> &toolbars, bool disable);
    void deleteToolbars(const std::vector<void*> &toolbars);
    // Finds a setting in the plugin settings file, and changes it to the
    // specified value, or adds it if no setting is found.
    void setSetting(int assetId, const std::string& key, const RBX::Reflection::Variant& value);
    // Returns a setting value from the plugin settings file, or an empty value
    // if the setitng does not exist.
	void getSetting(int assetId, const std::string& key, RBX::Reflection::Variant* result);
	bool getLoggedInUserId(int* userIdOut);
    void uiAction(std::string uiActionName);
	// Returns action state if it is valid
	bool actionState(const QString &actionID, bool &enableState, bool &checkedState);

	void exportPlace(std::string filePath, RBX::ExporterSaveType saveType);

	void promptForExistingAssetId(const std::string& assetType, boost::function<void(int)> resumeFunction, boost::function<void(std::string)> errorFunction);

    shared_ptr<RBX::Instance> csgUnion(shared_ptr<const RBX::Instances> instances, RBX::DataModel* dataModel);
    shared_ptr<const RBX::Instances> csgNegate(shared_ptr<const RBX::Instances> instances, RBX::DataModel* dataModel);
    shared_ptr<const RBX::Instances> csgSeparate(shared_ptr<const RBX::Instances> instances, RBX::DataModel* dataModel);

	// Other methods
    static void loadPlugins(RBX::DataModel *dataModel);

    static QString builtInPluginPath();
    static QString userPluginPath();
	static QString modelPluginsPath();

	static void processInstallPluginFromWebsite(int assetId, int assetVersion,
		std::string* result, std::exception* error,
		boost::function<void(bool)> resultCallback);
	static QString getPluginMetadataJson();
	static void setPluginEnabled(int assetId, bool enabled);
	static void uninstallPlugin(int assetId);

	void openScriptDoc(shared_ptr<RBX::Instance> instance, int lineNumber);
	void openWikiPage(const std::string& url);

	void handleDragEnterEvent(RBX::DataModel* dataModel, shared_ptr<const RBX::Instances> instances, RBX::Vector2 location);

private Q_SLOTS:

    void handlePluginAction();

    void onCreateToolbar(int toolbarID,QString name);
    void onCreateButton(int toolbarID,int actionID,QString text,QString tooltip,QString iconName);
	void onSetButtonActive(int buttonID, bool active);
    void onShowToolbar(int toolbarID,bool show);
    void onShowToolbars(QVariant toolbarID,bool show);
    void onEnableToolbar(int toolbarID,bool enable);
	void setButtonIconInternal_deprecated(int buttonId, QString iconName);
	void setButtonIconInternal(int buttonId, QImage icon);
    void onUIAction(QString uiActionName);

private:

    virtual bool event(QEvent * evt);

    static void loadPluginsFromPath(RBX::DataModel *dataModel, const QString &srcPath);
    void loadPluginsInternal(RBX::DataModel *dataModel, const QString &srcPath);
    static void doLoadPlugin(RBX::DataModel *dataModel, QString filename);

	static void findAndLoadModelPlugins(RBX::DataModel* dataModel, const QString& srcPath);
	static void loadInstalledModelPlugins(RBX::DataModel* dataModel);
	// Caller is responsible for ensuring that filename is a valid file path
	// to an openable file.
	static void doLoadModelPlugin(RBX::DataModel* dataModel, const QString& filename, int assetId);

	void removeActionsFromMap(QObject* parent);
#if !defined(RBX_STUDIO_RIBBON_NATIVE)
	void handleTerrainRibbonGroupDeletion();
#else
	// Native Terrain/Transform adoption (init()): find the
	// NativeToolBar page toolbars and register their
	// PluginActions. Each returns false with a named
	// MESSAGE_ERROR when its page/action is missing; the
	// toolbar id then stays 0 and createToolbar() falls back
	// to a real QToolBar of the plugin's own.
	void initNativeAdoption();
	bool adoptNativeTerrainToolbar(QToolBar* terrainPage);
	bool adoptNativeTransformToolbar(QToolBar* modelPage);
	// deleteToolbars() on an adopted id: strip plugin-added
	// buttons from the page toolbar, keep the adopted actions
	// and registration (the page toolbar is NativeToolBar's,
	// never deleted here).
	void handleNativeAdoptedToolbarDeletion(int toolbarID);
#endif

    QString getToolbarName(int id) const;

	static QDir getSpecificPluginFolder(int assetId);
	static QString getPluginMetadataFilePath();
	static bool readPluginMetadata(boost::shared_ptr<RBX::Reflection::ValueTable>& metadata);
	static void writePluginMetadata(const boost::shared_ptr<RBX::Reflection::ValueTable>& metadata);
	static void readPluginSettings(int assetId, boost::shared_ptr<RBX::Reflection::ValueTable>& settings);
	static void writePluginSettings(int assetId, const boost::shared_ptr<RBX::Reflection::ValueTable>& settings);
    RBX::IHostNotifier*     		m_pNotifier;

    QMap<int,QToolBar*>             m_ToolBarMap;
    QMap<int,QAction*>              m_ActionMap;
#if defined(RBX_STUDIO_RIBBON_NATIVE)
    // Adopted Terrain/Transform toolbar id -> NativeToolBar page
    // toolbar hosting the group (Terrain page / Model page).
    // The page toolbar is borrowed: show/enable act on the
    // group's PluginActions, delete strips plugin-added buttons;
    // the toolbar itself is never shown, hidden or deleted here,
    // NativeToolBar owns page visibility.
    QMap<int,QToolBar*>             m_NativeAdoptedToolBarMap;
#else
    QMap<int,Qtitan::RibbonGroup*>  m_RibbonGroupMap;

	Qtitan::RibbonPage*			    m_PluginsToolbar;
	Qtitan::RibbonPage*			    m_TerrainToolbar;       // Hack for terrain until these become native
#endif
    int                             m_TerrainToolbarID;
	int								m_TransformToolbarID;
	int                             m_ConvertToSmoothID;
    QMap<QString,int>               m_TextActionMap;
	
    static int              		m_NextID;
};
