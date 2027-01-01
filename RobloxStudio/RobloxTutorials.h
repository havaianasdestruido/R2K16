/**
 * RobloxTutorials.h
 * Copyright (c) 2014 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Linux has no embedded web view (docs/linux-webview.md): the
// tutorial frames do not exist there, and the pane instead
// offers the tutorials page in the system browser.
#include <QtGlobal>

#include <QObject>
#include <QWidget>
#include <QPushButton>

class QUrl;
class QToolBar;
class QLabel;

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
class RobloxBrowser;
#endif

class RobloxTutorials: public QWidget
{
	Q_OBJECT

public:
	RobloxTutorials();

private Q_SLOTS:
#if defined(RBX_LINUX) || defined(Q_OS_LINUX)
	void openTutorialsInSystemBrowser();
#endif
	void linkClicked(const QUrl& url);
	void urlChanged(const QUrl& url);
	void disableLinks(const QUrl& url);
	void updateButtons();
	void handleHomeClicked();

	void resizeWidget();

private:
	void setupWebView(QWidget*);

#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	RobloxBrowser                       *m_pWebView;
	RobloxBrowser						*m_pWebContentsView;
#else
	QLabel                              *m_pLinuxLabel;
	QPushButton                         *m_pOpenTutorialsButton;
#endif
	QWidget                             *m_pWrapperWidget;
	QPushButton							*m_pBackButton;
	QPushButton							*m_pForwardButton;
	QPushButton							*m_pStopButton;
	QPushButton							*m_pReloadButton;
	QPushButton							*m_pHomeButton;

	bool								m_firstPaint;
	bool								m_firstClick;
};

