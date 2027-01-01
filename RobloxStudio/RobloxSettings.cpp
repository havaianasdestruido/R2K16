/**
 * RobloxSettings.cpp
 * Copyright (c) 2013 ROBLOX Corp. All Rights Reserved.
 */

#include "stdafx.h"
#include "RobloxSettings.h"

// Qt Headers
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStringList>
#include <QApplication>
#include <QDesktopServices>

// Roblox Headers
#include "v8datamodel/ContentProvider.h"
#include "v8datamodel/DebugSettings.h"
#include "script/script.h"
#include "util/Statistics.h"

// Roblox Studio Headers
#include "RbxWorkspace.h"

#ifdef _WIN32
    #include "RobloxStudioVersion.h"
#endif

#if defined(RBX_LINUX) && !defined(__ANDROID__)
    // Phase 23: Studio settings/paths on XDG, no registry emulation.
    #include "rbx/Linux/XdgPathsLinux.h"

    namespace
    {
    // $XDG_CONFIG_HOME/RobloxStudio/RobloxSettings.ini, creating the
    // config directory chain. Empty when the XDG config directory
    // cannot be resolved or created: the QSettings built from it then
    // reports an access error instead of silently writing somewhere
    // nobody chose (the old default QSettings() depended on global
    // organization/application names that nothing in the Studio entry
    // points sets).
    QString studioSettingsFilePath()
    {
        std::string configDir;
        if (!RBX::SystemUtil::Linux::ensureAppConfigDir("RobloxStudio", configDir))
            return QString();
        return QString::fromStdString(configDir + "/RobloxSettings.ini");
    }

    // AppSettings.xml locations on Linux, in order: beside the
    // executable (portable/dev layout, as on Windows), the installed
    // share directory (<prefix>/share/RobloxStudio for a binary in
    // <prefix>/bin), and the per-user XDG data directory. Empty
    // entries (unresolvable XDG) are skipped by the caller.
    QStringList appSettingsFilePaths(const QString& executableFolder)
    {
        QStringList paths;
        paths << executableFolder + "/AppSettings.xml";
        paths << executableFolder + "/../share/RobloxStudio/AppSettings.xml";
        const std::string dataDir =
            RBX::SystemUtil::Linux::appDataDir("RobloxStudio");
        if (!dataDir.empty())
            paths << QString::fromStdString(dataDir + "/AppSettings.xml");
        return paths;
    }
    } // namespace
#endif

AppSettings& AppSettings::instance()
{			
	static AppSettings singleton;
	return singleton;
}

AppSettings::AppSettings()
: m_bIsScriptAssetUploadEnabled(false)
, m_bIsAnimationAssetUploadEnabled(false)
, m_bIsImageModelAssetUploadEnabled(false)
{
	QString executableFolder = QApplication::applicationDirPath();
#if defined(RBX_LINUX) && !defined(__ANDROID__)
	// Installed Linux layout: AppSettings.xml may live in the share
	// or XDG data directory instead of beside the executable. The
	// content folder inside it is then relative to the directory the
	// file was actually found in, not to the executable.
	QString appSettingsFolder = executableFolder;
	QFile file;
	{
		const QStringList candidates = appSettingsFilePaths(executableFolder);
		for (int i = 0; i < candidates.size(); ++i)
		{
			file.setFileName(candidates.at(i));
			if (file.exists())
			{
				appSettingsFolder = QFileInfo(candidates.at(i)).absolutePath();
				break;
			}
		}
		if (!file.exists())
		{
			// Honest failure: without AppSettings.xml there is no
			// content folder and no base URL, and recoverAssets()
			// would silently install empty ones. Name the paths
			// tried instead of opening a Studio that cannot find
			// its content.
			qWarning("RobloxStudio: AppSettings.xml not found; tried: %s",
				qPrintable(candidates.join(", ")));
			file.setFileName(candidates.first());
		}
	}
#else
	const QString& appSettingsFolder = executableFolder;
	QFile file(executableFolder + "/AppSettings.xml");
#endif
	if (file.open(QIODevice::ReadOnly))
	{
		QDomDocument doc("appSettings");
		if (doc.setContent(&file)) 
		{
			QDomElement docElem = doc.documentElement();
			if(docElem.tagName() == "Settings")
			{
				QDomElement content = docElem.firstChildElement("ContentFolder");
				QString dummy = content.text();
#if defined(RBX_LINUX) && !defined(__ANDROID__)
				// The shipped AppSettings.xml writes ContentFolder with
				// Windows separators ("..\..\..\content"), which
				// never resolve on Linux.
				dummy.replace('\\', '/');
#endif
				m_contentFolder = appSettingsFolder + "/" + dummy;

				dummy.replace("content", "BuiltInPlugins");
				m_builtInPluginsFolder = appSettingsFolder + "/" + dummy;

				content = docElem.firstChildElement("BaseUrl");				
				m_baseURL = content.text();

				content = docElem.firstChildElement("IsScriptAssetUploadEnabled");				
				m_bIsScriptAssetUploadEnabled = content.text() == "1";
				
				content = docElem.firstChildElement("IsAnimationAssetUploadEnabled");				
				m_bIsAnimationAssetUploadEnabled = content.text() == "1";

				content = docElem.firstChildElement("IsImageModelAssetUploadEnabled");				
				m_bIsImageModelAssetUploadEnabled = content.text() == "1";

				content = docElem.firstChildElement("CrashMenu");				
				m_bShowStudioCrashMenu = content.text() == "1";
#ifdef STUDIO_ADMIN_BUILD
				content = docElem.firstChildElement("AdminKey");				
				m_adminKey = content.text();
#endif
			}
		}
		file.close();
	}

#ifdef _WIN32
	m_tempLocation = QDir::homePath() + "/AppData/Local/Roblox";
#elif defined(RBX_LINUX) && !defined(__ANDROID__)
	// Same per-user application-data semantics as the Windows
	// AppData/Local path above, on XDG: $XDG_DATA_HOME/Roblox. Empty
	// when no XDG data directory can be resolved; nothing is created
	// at a fabricated location then.
	m_tempLocation = QString::fromStdString(RBX::SystemUtil::Linux::appDataDir("Roblox"));
#else
	m_tempLocation = QDesktopServices::storageLocation(QDesktopServices::DocumentsLocation) + "/Roblox";
#endif
	if(!m_tempLocation.isEmpty() && !QFile::exists(m_tempLocation))
		QDir().mkpath(m_tempLocation);
}

RobloxSettings::RobloxSettings()
#if defined(RBX_LINUX) && !defined(__ANDROID__)
:QSettings(studioSettingsFilePath(), QSettings::IniFormat)
#else
:QSettings()
#endif
{
}

void RobloxSettings::saveAssets()
{
	RobloxSettings settings;
	settings.setValue("BaseUrl", QString(::GetBaseURL().c_str()));
	settings.setValue("ContentFolder", QString(RBX::ContentProvider::assetFolder().c_str()));
}

void RobloxSettings::recoverAssets()
{
	QString baseUrl = AppSettings::instance().baseURL();
	::SetBaseURL(baseUrl.toStdString());

	QString assetFolder = AppSettings::instance().contentFolder();
	QByteArray assetFolderUtf8 = assetFolder.toUtf8();

	RBX::ContentProvider::setAssetFolder(std::string(assetFolderUtf8.data(), assetFolderUtf8.size()).c_str());
}

QString RobloxSettings::getAssetFolder()
{
	return AppSettings::instance().contentFolder();
}

QString RobloxSettings::getBuiltInPluginsFolder()
{
	return AppSettings::instance().builtInPluginsFolder();
}

QString RobloxSettings::getBaseURL()
{
	return AppSettings::instance().baseURL();
}

QString RobloxSettings::getApiBaseURL()
{
	return QString::fromStdString(RBX::ContentProvider::getUnsecureApiBaseUrl(getBaseURL().toStdString()));
}

#ifdef STUDIO_ADMIN_BUILD
QString RobloxSettings::getAdminKey()
{
	return AppSettings::instance().adminKey();
}
#endif

QString RobloxSettings::getVersionString()
{
	QString version;
#ifdef _WIN32
	version = VER_FILEVERSION_STR;
	version.replace(',','.');
#elif defined(RBX_LINUX) && !defined(__ANDROID__)
	// No plist and no version resource on Linux yet: report no version
	// instead of reading a Mac bundle path that does not exist here.
	version = QString();
#else
	QString plistPath = QApplication::applicationDirPath() + "/../info.plist";
	QSettings settings(plistPath, QSettings::NativeFormat);
	version = settings.value("CFBundleShortVersionString").toString();
#endif
	RBX::DebugSettings::robloxVersion = version.toStdString();
	return version;

}

QString RobloxSettings::getTempLocation()
{
	return AppSettings::instance().tempLocation();
}

QString RobloxSettings::getResourcesFolder()
{
	QString resourcesFolder = QApplication::applicationDirPath();
#ifdef Q_OS_MACX
	resourcesFolder += "/../Resources";
#endif
	return resourcesFolder;
}

void RobloxSettings::initWorkspaceSettings()
{
	RbxWorkspace::isScriptAssetUploadEnabled = AppSettings::instance().isScriptAssetUploadEnabled();
	RbxWorkspace::isAnimationAssetUploadEnabled = AppSettings::instance().isAnimationAssetUploadEnabled();
	RbxWorkspace::isImageModelAssetUploadEnabled = AppSettings::instance().isImageModelAssetUploadEnabled();
	
}

bool RobloxSettings::showCrashMenu()
{
	return AppSettings::instance().showCrashMenu();
}
