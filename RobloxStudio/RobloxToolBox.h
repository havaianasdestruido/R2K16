/**
 * RobloxToolBox.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Linux has no embedded web view (docs/linux-webview.md), and
// the toolbox scraped its items out of the page DOM, which a
// system browser cannot hand back. On Linux this pane is a
// declared absence until a native/API toolbox path is scoped;
// it is not faked with a browser window Studio cannot read.
#include <QtGlobal>

#include <boost/shared_ptr.hpp>

// Roblox Headers
#include "reflection/Type.h"

// Roblox Studio Headers
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
#include "RobloxBrowser.h"
#include "RobloxWebPage.h"
#endif
#include <QString>
#include <QWidget>

class QLabel;

namespace RBX
{
	class DataModel;
}

class RbxWorkspace;


class RobloxToolBox : public QWidget
{
	Q_OBJECT
	
public:
	RobloxToolBox();
	void setDataModel(boost::shared_ptr<RBX::DataModel> pDataModel);
	QString getTitleFromUrl(const QString &urlString);
	
public Q_SLOTS:
	void onAuthenticationChanged(bool isAuthenticated);
	void loadUrl(const QString url);

private:
#if !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
	RobloxBrowser *m_pWebView;
	RobloxWebPage *m_pWebPage;
#else
	QLabel *m_pLinuxLabel;
#endif
	boost::shared_ptr<RBX::DataModel>	m_pDataModel;
	
	QString m_urlString;
	
	boost::shared_ptr<RbxWorkspace> m_pWorkspace;
	
	void setupWebView(QWidget *wrapperWidget);
	bool reloadView;
	
private Q_SLOTS:
	void initJavascript();
	
};
