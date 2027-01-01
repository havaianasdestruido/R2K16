/**
 * RobloxWebDoc.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Phase 70 step 5 (docs/linux-qt6-plan.md): RobloxWebDoc (the in-Studio browser document) is QtWebKit,
// which has no Qt 6 home. Decision (Pato, 2027-01-01,
// docs/linux-webview.md): Linux Studio has no embedded web view;
// URLs open in the system browser through LinuxOpenUrl
// (xdg-open), and flows that read a result back out of the page
// DOM stay unavailable on Linux until scoped a native fallback.
// There is no in-Studio browser document on Linux: the Start
// Page already opens an empty place offline, and URLs that
// would open a web doc open in the system browser instead.
// The class is fenced whole (Q_OBJECT included) so AUTOMOC
// generates no meta-object referencing undefined slots.
// So on Linux this header declares nothing -- deliberately no
// stub class pretending the embedded view exists. Referencing
// code must fence its Linux path the same way and route links
// through LinuxOpenUrl. Windows/macOS keep QtWebKit from the
// vendored Qt 4.8.5, unchanged. The guard names both macros so
// moc sees the same fence as the compiler: RBX_LINUX comes from
// the root CMake build, Q_OS_LINUX from QtGlobal below and from
// the AUTOMOC compile definitions (RobloxStudio/CMakeLists.txt).
#include <QtGlobal>

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)

// Qt Headers
#include <QObject>

#include <boost/shared_ptr.hpp>

// Roblox Studio Headers
#include "RobloxBasicDoc.h"

class QComboBox;
class QNetworkReply;
class QUrl;
class QToolBar;
class QSslError;

class RobloxBrowser;
class RbxWorkspace;

class RobloxWebDoc: public QObject, public RobloxBasicDoc
{
	Q_OBJECT
public:

	RobloxWebDoc(const QString& displayName, const QString& keyName);
	~RobloxWebDoc();
	
	bool open(RobloxMainWindow *pMainWindow, const QString &fileName);
	
	IRobloxDoc::RBXCloseRequest requestClose() { return IRobloxDoc::NO_SAVE_NEEDED; }

	IRobloxDoc::RBXDocType docType() { return IRobloxDoc::BROWSER; }

	QString fileName() const        { return ""; }
	QString displayName() const     { return m_displayName; }
	QString keyName() const         { return m_keyName; }
			
	bool save(){ return false; }
	bool saveAs(const QString &){ return false; }

	QString saveFileFilters() { return ""; }
	
	QWidget* getViewer();
	
	bool isModified(){ return false; }
	
	void activate();
	void deActivate() { m_bActive = false; }
		
	bool actionState(const QString &actionID, bool &enableState, bool &checkedState);

	bool handlePluginAction(void *, void *) { return false; }

	void handleScriptCommand(const QString &) { return; }	

	bool supportsZeroPlaneGrid()        { return false; }

	boost::shared_ptr<RbxWorkspace> getWorkspace() { return m_pWorkspace; }

public Q_SLOTS:
	void refreshPage();
	
private Q_SLOTS:
	void updateAddressBar(const QUrl&);
	void sslErrorHandler(QNetworkReply* qnr, const QList<QSslError> & errlist);
	void initJavascript();
	void handleHomeClicked();
	void navigateUrl(const QString& url);
	void onAuthenticationChanged(bool);
	void updateTitle(QString title);

private:
	virtual bool doClose();
	void setupWebView(QWidget*);
	QToolBar* setupAddressToolBar(QWidget*);
	

	RobloxBrowser                       *m_pWebView;
	QWidget                             *m_pWrapperWidget;
	boost::shared_ptr<RbxWorkspace>      m_pWorkspace;
	QComboBox                           *m_pAddrInputComboBox;
	QString                              m_displayName; //to be used if file name is empty
	QString                              m_currentUrl;
	QString                              m_homeUrl;
	QString                              m_keyName;
};

#endif // !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
