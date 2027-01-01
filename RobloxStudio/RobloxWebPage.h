/**
 * RobloxWebPage.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Phase 70 step 5 (docs/linux-qt6-plan.md): RobloxWebPage (a QWebPage) is QtWebKit,
// which has no Qt 6 home. Decision (Pato, 2027-01-01,
// docs/linux-webview.md): Linux Studio has no embedded web view;
// URLs open in the system browser through LinuxOpenUrl
// (xdg-open), and flows that read a result back out of the page
// DOM stay unavailable on Linux until scoped a native fallback.
// Its acceptNavigationRequest/triggerAction link handling is
// exactly the open-in-system-browser flow LinuxOpenUrl owns;
// chooseFile/setUploadFile read and write the page DOM, which a
// system browser cannot hand back, so upload stays unavailable
// on Linux until scoped a native fallback.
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

#include <QWebPage>

class RobloxWebPage : public QWebPage 
{
	Q_OBJECT

public: 

	RobloxWebPage(QWidget* parent = 0);
	QString userAgentForUrl(const QUrl &url ) const;

	QString getDefaultUserAgent() const; // To get access to protected default user agent
	void setUploadFile(QString selector, QString fileName);

	virtual void triggerAction(QWebPage::WebAction action, bool checked = false);
protected:
	virtual QString chooseFile(QWebFrame *originatingFrame, const QString& oldFile);
	virtual bool acceptNavigationRequest ( QWebFrame * frame, const QNetworkRequest & request, NavigationType type );
	virtual bool event(QEvent *evt);

private Q_SLOTS:

	void handleFinished(QNetworkReply*);
private:
	QString m_overideUploadFile;
	QPoint  m_contextPos;
};

#endif // !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
