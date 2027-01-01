/**
 * RobloxBrowser.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Phase 70 step 5 (docs/linux-qt6-plan.md): RobloxBrowser (a QWebView) is QtWebKit,
// which has no Qt 6 home. Decision (Pato, 2027-01-01,
// docs/linux-webview.md): Linux Studio has no embedded web view;
// URLs open in the system browser through LinuxOpenUrl
// (xdg-open), and flows that read a result back out of the page
// DOM stay unavailable on Linux until scoped a native fallback.
// Anything that only needed a page shown to a human opens it in
// the system browser instead; popups, link delegation and the
// JS window-object bridge are gone with the embedded view.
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
#include <QWebView>

class RobloxBrowser : public QWebView 
{
	Q_OBJECT

public: 

	RobloxBrowser(QWidget* parent=0);
    virtual ~RobloxBrowser();

public Q_SLOTS:

	bool close();
    void resetLoadingTimer();
    
protected:
    
    virtual void paintEvent(QPaintEvent*);
 	virtual void dropEvent(QDropEvent* evt);

private Q_SLOTS:

    void loadStarted();
    void loadFinished(bool);
    
private:
    
    void drawLoadingWatermark();
    
	RobloxBrowser*  m_pPopup;
	QDialog*        m_pPopupDlg;
    QTimer*         m_loadingTimer;
    float           m_refreshIncr;
};

#endif // !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
