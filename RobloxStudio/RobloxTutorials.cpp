/**
 * RobloxTutorials.cpp
 * Copyright (c) 2014 ROBLOX Corp. All Rights Reserved.
 */

#include "stdafx.h"
#include "RobloxTutorials.h"

// Qt Headers
#include <QWidget>
#include <QGridLayout>
#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QVBoxLayout>
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
#include <QWebPage>
#include <QWebSettings>
#include <QWebFrame>
#else
#include <QLabel>
#endif
#include <QPushButton>
#include <QKeySequence>
#include <QSize>

// Roblox Headers
#include "v8datamodel/FastLogSettings.h"

// Roblox Studio Headers
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
#include "RobloxBrowser.h"
#include "RobloxWebPage.h"
#endif
#include "RobloxMainWindow.h"
#include "QtUtilities.h"
#include "UpdateUIManager.h"
#include "QDesktopServices.h"
#ifdef RBX_LINUX
#include "LinuxOpenUrl.h"
#include <QDebug>
#include <string>
#endif

#define COLLAPSED_SIZE 142
#define EXPAND_THRESHOLD 300

FASTFLAG(WebkitDeveloperToolsEnabled);
FASTFLAGVARIABLE(StudioShowTutorialsByDefault, false);
FASTFLAGVARIABLE(StudioTutorialSeeAll, false);
FASTSTRINGVARIABLE(StudioTutorialsSeeAllUrl, "http://wiki.roblox.com/index.php?title=AllTutorials");
FASTSTRINGVARIABLE(StudioTutorialsUrl, "http://wiki.roblox.com/index.php?title=StudioTutorials&studiomode=true");
FASTSTRINGVARIABLE(StudioTutorialsTOCUrl, "http://wiki.roblox.com/index.php?title=Studio_Tutorials_Landing&studiomode=true");

RobloxTutorials::RobloxTutorials()
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
: m_pWebView(NULL)
, m_pWebContentsView(NULL)
#else
: m_pLinuxLabel(NULL)
, m_pOpenTutorialsButton(NULL)
#endif
, m_pWrapperWidget(NULL)
, m_firstPaint(true)
, m_firstClick(true)
{
	if (!FFlag::StudioShowTutorialsByDefault)
		return;

	m_pWrapperWidget = new QWidget(this);

	setupWebView(m_pWrapperWidget);

	QVBoxLayout* layout = new QVBoxLayout(m_pWrapperWidget);
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	layout->addWidget(m_pWebContentsView);
	layout->addWidget(m_pWebView);
#else
	layout->addWidget(m_pLinuxLabel);
	layout->addWidget(m_pOpenTutorialsButton);
#endif
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setMargin(0);
	layout->setSpacing(0);
	setLayout(layout);
}

void RobloxTutorials::handleHomeClicked()
{
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	m_pWebView->load(QUrl(FString::StudioTutorialsUrl.c_str()));
#else
	openTutorialsInSystemBrowser();
#endif
}

#if defined(RBX_LINUX) || defined(Q_OS_LINUX)
void RobloxTutorials::openTutorialsInSystemBrowser()
{
#ifdef RBX_LINUX
	std::string openError;
	if (RBX::LinuxOpenUrl::openUrlInSystemBrowser(
			FString::StudioTutorialsUrl, &openError)
			!= RBX::LinuxOpenUrl::Opened)
		qWarning() << QString::fromStdString(openError);
#else
	qWarning() << "Tutorials: no system-browser layer in this build.";
#endif
}
#endif

void RobloxTutorials::updateButtons()
{
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	m_pStopButton->setEnabled(m_pWebView->pageAction(QWebPage::Stop)->isEnabled());
	m_pReloadButton->setEnabled(m_pWebView->pageAction(QWebPage::Reload)->isEnabled());
	m_pBackButton->setEnabled(m_pWebView->pageAction(QWebPage::Back)->isEnabled());
	m_pForwardButton->setEnabled(m_pWebView->pageAction(QWebPage::Forward)->isEnabled());
#endif
	// Linux: no embedded navigation, so no nav buttons to update.
}

void RobloxTutorials::resizeWidget()
{
	QWidget* dockWidget = dynamic_cast<QWidget*>(this->parent());
	setMaximumHeight(QWIDGETSIZE_MAX);
	dockWidget->setMinimumHeight(COLLAPSED_SIZE);
	dockWidget->setMaximumHeight(QWIDGETSIZE_MAX);
}

void RobloxTutorials::disableLinks(const QUrl& url)
{
}

void RobloxTutorials::urlChanged(const QUrl& url)
{
	QString urlString = url.toString();

	int strCmp = urlString.compare(QString(FString::StudioTutorialsTOCUrl.c_str()));
	if (strCmp == 0) {
		m_firstClick = true;
	}
}

void RobloxTutorials::linkClicked(const QUrl& url)
{
#if defined(RBX_LINUX) || defined(Q_OS_LINUX)
	// No embedded frames to navigate; tutorial links are pages
	// for a human to read, so they open in the system browser.
#ifdef RBX_LINUX
	std::string openError;
	if (RBX::LinuxOpenUrl::openUrlInSystemBrowser(
			url.toString().toStdString(), &openError)
			!= RBX::LinuxOpenUrl::Opened)
		qWarning() << QString::fromStdString(openError);
#else
	(void)url;
	qWarning() << "Tutorials: no system-browser layer in this build.";
#endif
#else
	if (m_firstClick) 
	{
		m_firstClick = false;
		m_pWebContentsView->load(QUrl(FString::StudioTutorialsUrl.c_str()));
	} 
	else 
	{
		// Check if "See All" link is clicked. If so, launch browser and don't navigate to new page in panel
		QString urlString = url.toString();
		if (FFlag::StudioTutorialSeeAll && urlString.endsWith("Link="))
		{
			QUrl allTutorials(FString::StudioTutorialsSeeAllUrl.c_str(), QUrl::TolerantMode);
#ifdef RBX_LINUX
			// Linux has no embedded web view (docs/linux-webview.md):
			// open in the system browser through the xdg-open layer,
			// which validates the scheme and names a missing xdg-open
			// instead of failing silently.
			std::string openError;
			if (RBX::LinuxOpenUrl::openUrlInSystemBrowser(
					allTutorials.toString().toStdString(),
					&openError) != RBX::LinuxOpenUrl::Opened)
				qWarning() << QString::fromStdString(openError);
#else
			QDesktopServices::openUrl(allTutorials);
#endif
			return;
		}

		if (height() < EXPAND_THRESHOLD)
		{
			QWidget* dockWidget = dynamic_cast<QWidget*>(this->parent());
			dockWidget->setFixedHeight(UpdateUIManager::Instance().getMainWindow().size().height() / 2);

			QMetaObject::invokeMethod(this, "resizeWidget", Qt::QueuedConnection);	
		}

		QUrl studioModeUrl = url;
		if (!studioModeUrl.hasQueryItem("studiomode"))
			studioModeUrl.addQueryItem("studiomode", "true");
		m_pWebView->load(studioModeUrl);
	}
#endif // Linux / embedded web view
}

void RobloxTutorials::setupWebView(QWidget *wrapperWidget)
{
#if defined(RBX_LINUX) || defined(Q_OS_LINUX)
	m_pLinuxLabel = new QLabel(
		tr("Tutorials open in your system browser on Linux."), wrapperWidget);
	m_pLinuxLabel->setWordWrap(true);
	m_pOpenTutorialsButton = new QPushButton(
		tr("Open tutorials in system browser"), wrapperWidget);
	connect(m_pOpenTutorialsButton, SIGNAL(clicked()),
		this, SLOT(openTutorialsInSystemBrowser()));
#else
	m_pWebView = new RobloxBrowser(wrapperWidget);
	m_pWebView->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
	m_pWebView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	m_pWebView->setPage(new RobloxWebPage(wrapperWidget));

	m_pWebContentsView = new RobloxBrowser(wrapperWidget);
	m_pWebContentsView->setMaximumSize(QWIDGETSIZE_MAX, COLLAPSED_SIZE);
	m_pWebContentsView->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	m_pWebContentsView->setPage(new RobloxWebPage(wrapperWidget));
	m_pWebContentsView->page()->currentFrame()->setScrollBarPolicy(Qt::Vertical, Qt::ScrollBarAlwaysOff);
	m_pWebContentsView->page()->currentFrame()->setScrollBarPolicy(Qt::Horizontal, Qt::ScrollBarAlwaysOff);

	setMaximumHeight(COLLAPSED_SIZE);

	// This is here to disable links in the main tutorial frame. Since we don't have any kind of web
	// navigation controls we don't want users able to navigate away from the page
	m_pWebView->page()->setLinkDelegationPolicy(QWebPage::DelegateAllLinks);

	// This is to listen to the url changed event for the main tutorial frame. When the url changes we want to disable
	// history so a user can't navigate back
	connect(m_pWebContentsView, SIGNAL(urlChanged(const QUrl&)), this, SLOT(urlChanged(const QUrl&)));

	m_pWebContentsView->page()->setLinkDelegationPolicy(QWebPage::DelegateAllLinks);
	connect(m_pWebContentsView->page(), SIGNAL(linkClicked(const QUrl&)), this, SLOT(linkClicked(const QUrl&)));

	m_pWebContentsView->load(QUrl(FString::StudioTutorialsTOCUrl.c_str()));

	QWebSettings *globalSetting = QWebSettings::globalSettings();
	
	globalSetting->setAttribute(QWebSettings::AutoLoadImages, true);
	
	globalSetting->setAttribute(QWebSettings::JavascriptEnabled, true);
	globalSetting->setAttribute(QWebSettings::JavascriptCanOpenWindows, true);
	
#ifdef _WIN32
	globalSetting->setAttribute(QWebSettings::PluginsEnabled, true);
#endif
}
#endif // Linux / embedded web view
