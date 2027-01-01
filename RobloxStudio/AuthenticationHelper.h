/**
 * AuthenticationHelper.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Qt Headers
#include <QObject>
#include <QFuture>
#include <QFutureWatcher>

// Roblox Headers
#include "util/HttpAux.h"
#include "RobloxNetworkAccessManager.h"

class AuthenticationHelper : public QObject
{
Q_OBJECT

public:
	static AuthenticationHelper& Instance() 
	{	
		static AuthenticationHelper instance;
		return instance;
	}
	static QString userAgentStr;
	
	// synchronus authentication
	QString authenticateWinINetFromUrlWithTicket(const QString& url, const QString& ticket);

	static bool validateMachine();

	void authenticateUserAsync(const QString& url, const QString& ticket);
	void authenticateHttpSessionAsync(bool state);
	
	void waitForHttpAuthentication();
	void waitForQtWebkitAuthentication();
	
	static QString getLoggedInUserUrl();

Q_SIGNALS:
	void authenticationDone(bool authSuccess);
    void authenticationChanged(bool isAuthenticated) const;

public Q_SLOTS:
	bool authenticateHttpLayer();
	void deAuthenticateHttpLayer();
	bool verifyUserAndAuthenticate(int timeOutTime = 10000);
    
private Q_SLOTS:
    void onSSLErrors(QNetworkReply* networkReply, const QList<QSslError> & errlist);
	void httpSessionAuthenticationDone();

private:
	AuthenticationHelper();

	// Helper functions
	QString generateAuthenticationUrl(const QString& authUrl, const QString& ticket);

	int getHttpUserId();
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	// WebKit auth: Linux has no embedded web view and no
	// WebKit user to sync (the web view is the system
	// browser, docs/linux-webview.md), so the whole WebKit
	// side is fenced out there instead of stubbed. HTTP-layer
	// authentication above stands on its own; the public
	// waitForQtWebkitAuthentication() entry point stays
	// declared and is a declared no-op on Linux.
	int getWebKitUserId();
	int authenticateWebKitFromHttp();
	int authenticateWebKitFromUrlWithTicket(const QString& url, const QString& ticket);
	int doWebKitAuthentication(const QString& url);
	void deAuthenticateWebKitLayer();
#endif

	// WinINet auth
	QString doHttpGetRequest(const QString& url, const RBX::HttpAux::AdditionalHeaders& externalHeaders = RBX::HttpAux::AdditionalHeaders());

	/*override*/bool eventFilter(QObject * watched, QEvent * evt);

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	void authenticateQtWebkitSessionAsync();
#endif

	bool authenticateHttpSession(const QString& authenticationURL);
	bool authenticateHttpSession();

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	bool authenticateQtWebkitSession(const QString& authenticationURL);
	bool authenticateQtWebkitSession();
#endif

	bool deAuthenticateHttpSession();

	QString getHttpRequest(const QString& urlString, const RBX::HttpAux::AdditionalHeaders& externalHeaders = RBX::HttpAux::AdditionalHeaders());

	QFuture<bool>             m_HttpAuthenticationFuture;
	QFutureWatcher<bool>      m_HttpAuthenticationFutureWatcher;

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	QFuture<bool>             m_QtWebkitAuthenticationFuture;
	QFutureWatcher<bool>      m_QtWebkitAuthenticationFutureWatcher;
#endif

	int                       m_CurrentHttpRequestState;
	bool                      m_bHttpSessionAuthenticationState;
	bool                      m_bIgnoreFinishedSignal;

	// Member variables
	QString savedCookieKey;

	static bool httpAuthenticationPending;
	static bool verifyUserAuthenticationPending;
    static bool previouslyAuthenticated;
};
