/**
 * WebDialog.h
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#pragma once

// Phase 70 step 5 (docs/linux-qt6-plan.md): WebDialog/UploadDialog/ImportAssetDialog (embedded web dialogs) is QtWebKit,
// which has no Qt 6 home. Decision (Pato, 2027-01-01,
// docs/linux-webview.md): Linux Studio has no embedded web view;
// URLs open in the system browser through LinuxOpenUrl
// (xdg-open), and flows that read a result back out of the page
// DOM stay unavailable on Linux until scoped a native fallback.
// These dialogs read a result element out of the page DOM
// (#DialogResult), which a system browser cannot hand back,
// so upload/import-asset are unavailable on Linux until
// scoped a native fallback (native file dialog + the existing
// HTTP layer). Studio must not pretend it observed an outcome
// in the user's browser. The classes are fenced whole
// (Q_OBJECT included) so AUTOMOC generates no meta-object
// referencing undefined slots.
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
#include <QDialog>
#include "RobloxSavingStateDialog.h"

#include <boost/shared_ptr.hpp>

class RobloxBrowser;
class RobloxWebPage;
class RbxWorkspace;

namespace RBX
{
	class DataModel;
}
class WebDialog : public RobloxSavingStateDialog<QDialog>
{
	Q_OBJECT

public:

    WebDialog(QWidget *parent, const QString& initialUrl, RBX::DataModel*, int widthInPixels = 800, int heightInPixels = 600);

	void load(const QString& url);

	RobloxWebPage* getWebPage() const { return m_pWebPage; }

protected:
	QString m_initialUrl;
	RobloxBrowser		*m_pWebView;
	RobloxWebPage		*m_pWebPage;
	RBX::DataModel		*m_pDataModel;

	boost::shared_ptr<RbxWorkspace> m_pWorkspace;

    virtual QSize sizeHint() const;
	virtual void resizeEvent(QResizeEvent* evt);
	
private Q_SLOTS:
	void initJavascript();

private:
	int m_iWidthInPixels;
	int m_iHeightInPixels;
};

class UploadDialog : public WebDialog
{
public:

	enum UploadRequestResult
	{
		OK, LOCAL_SAVE, CANCEL
	};

	UploadDialog(QWidget* parent, RBX::DataModel*);

private:
    virtual void reject();
	virtual void closeEvent(QCloseEvent* evt);
};

class ImportAssetDialog : public WebDialog
{
public:
	ImportAssetDialog(QWidget* parent, const QString& initialUrl, RBX::DataModel* dataModel)
	: WebDialog(parent, initialUrl, dataModel)
	, m_AssetId(-1)
	{
	}

	int getAssetId()  { return m_AssetId; }
	void setAssetId(int assetId) { m_AssetId = assetId; }

private:
	int m_AssetId;
};

#endif // !defined(RBX_LINUX) && !defined(Q_OS_LINUX)
