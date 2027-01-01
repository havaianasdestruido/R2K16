/**
 * RobloxContextualHelp.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Linux has no embedded web view (docs/linux-webview.md): the
// QtWebKit browser/page types only exist off Linux, fenced the
// same way RobloxBrowser.h fences itself (both macros, so moc
// sees the same fence as the compiler). On Linux this pane is a
// declared absence plus a button that opens the current help
// topic in the system browser through LinuxOpenUrl.
#include <QtGlobal>

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
#include "RobloxBrowser.h"
#include "RobloxWebPage.h"
#endif

#include <QString>
#include <QWidget>

class QLabel;
class QPushButton;
class QUrl;

class RobloxContextualHelpService : public QObject
{
    Q_OBJECT
public:
    RobloxContextualHelpService();
    
    static RobloxContextualHelpService& singleton();

public Q_SLOTS:
    void onHelpTopicChanged(const QString& helpTopic);

Q_SIGNALS:
    void helpTopicChanged(const QString&);

private:
    QString m_helpTopic;
};

class RobloxContextualHelp;

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
class RobloxHelpWebView : public RobloxBrowser
{
    Q_OBJECT
public:
    RobloxHelpWebView(RobloxContextualHelp* widget);

protected:
    void paintEvent(QPaintEvent* event);

private Q_SLOTS:
    void loadProgress(int);

private:
    RobloxContextualHelp*    m_contextualHelpWidget;
};
#endif // !defined(RBX_LINUX) && !defined(Q_OS_LINUX)

class RobloxContextualHelp : public QWidget
{
	Q_OBJECT
	
public:
    RobloxContextualHelp();

    void updateURL();

public Q_SLOTS:
    void onAuthenticationChanged(bool isAuthenticated);
    void onHelpTopicChanged(const QString& helpTopic);
    
private Q_SLOTS:
	void linkClicked(const QUrl& url);
#if defined(RBX_LINUX) || defined(Q_OS_LINUX)
	void openHelpInSystemBrowser();
#endif
    
private:
    void setupWebView();
   
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
    RobloxHelpWebView*      m_pWebView;
    RobloxWebPage*          m_pWebPage;
#else
    QLabel*                 m_pLinuxLabel;
    QPushButton*            m_pOpenHelpButton;
#endif
    QString                 m_urlString;
    bool                    m_urlDirty;
};

