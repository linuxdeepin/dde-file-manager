// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirfileinfo.h"
#include "smartdirhelper.h"
#include "query/smartdirpreviewregistry.h"
#include "storage/smartdirstorage.h"

#include <dfm-base/base/urlroute.h>

namespace dfmplugin_smartdirectory {

SmartDirFileInfo::SmartDirFileInfo(const QUrl &url)
    : FileInfo(url)
{
}

SmartDirFileInfo::~SmartDirFileInfo()
{
}

bool SmartDirFileInfo::exists() const
{
    if (SmartDirHelper::isHomeUrl(url))
        return true;

    if (url.scheme() == SmartDirHelper::resultScheme()) {
        // The bare result root is a virtual landing page: navigating to it is
        // redirected to the home page (SmartDirEventReceiver::
        // redirectResultRootUrl), so it has to report existence. Otherwise
        // "up" from a result page is aborted by FileOperatorHelper::
        // openFilesByMode's existence check before that redirect can run, and
        // HistoryStack drops it as an invalid entry.
        if (SmartDirHelper::isResultRootUrl(url))
            return true;

        if (SmartDirHelper::isPreviewUrl(url))
            return SmartDirPreviewRegistry::instance()->contains(url);

        const QString id = SmartDirHelper::ruleId(url);
        if (id.isEmpty())
            return false;
        return SmartDirStorage::instance()->containsDefinition(id);
    }

    return FileInfo::exists();
}

bool SmartDirFileInfo::isAttributes(const FileIsType type) const
{
    switch (type) {
    case FileIsType::kIsDir:
        if (SmartDirHelper::isSmartDirUrl(url))
            return true;
        return FileInfo::isAttributes(type);
    case FileIsType::kIsWritable:
        // Smart directory pages enforce read-only through hooks and menu
        // filtering and must stay silent about it. The fileoperations plugin
        // follows the same workspace shortcut hooks and pops a "no
        // permission" dialog for non-writable roots before our hook runs, so
        // the virtual root has to report itself writable here.
        if (SmartDirHelper::isSmartDirUrl(url))
            return true;
        return FileInfo::isAttributes(type);
    case FileIsType::kIsReadable:
        if (SmartDirHelper::isSmartDirUrl(url))
            return true;
        return FileInfo::isAttributes(type);
    case FileIsType::kIsHidden:
        if (SmartDirHelper::isSmartDirUrl(url))
            return false;
        return FileInfo::isAttributes(type);
    default:
        return FileInfo::isAttributes(type);
    }
}

Qt::DropActions SmartDirFileInfo::supportedOfAttributes(const SupportType type) const
{
    if (SmartDirHelper::isSmartDirUrl(url) && type == SupportType::kDrop)
        return Qt::IgnoreAction;

    return FileInfo::supportedOfAttributes(type);
}

QString SmartDirFileInfo::nameOf(const NameInfoType type) const
{
    switch (type) {
    case NameInfoType::kFileName:
        if (SmartDirHelper::isSmartDirUrl(url)) {
            const QString &ruleName = SmartDirHelper::ruleName(url);
            if (!ruleName.isEmpty())
                return ruleName;
            return QObject::tr("Smart Directory");
        }
        [[fallthrough]];
    default:
        return FileInfo::nameOf(type);
    }
}

QString SmartDirFileInfo::displayOf(const FileInfo::DisplayInfoType type) const
{
    if (DisPlayInfoType::kFileDisplayName == type) {
        if (SmartDirHelper::isSmartDirUrl(url)) {
            const QString &ruleName = SmartDirHelper::ruleName(url);
            if (!ruleName.isEmpty())
                return ruleName;
            return QObject::tr("Smart Directory");
        }
    }

    return FileInfo::displayOf(type);
}

QUrl SmartDirFileInfo::urlOf(const FileUrlInfoType type) const
{
    if (type == FileUrlInfoType::kParentUrl) {
        // home is the parent of the result scheme: going up from the bare
        // result root must land on the home page (guide section 4.3).
        if (SmartDirHelper::isResultRootUrl(url))
            return SmartDirHelper::homeRootUrl();

        if (SmartDirHelper::isHomeUrl(url) && UrlRoute::isRootUrl(url))
            return QUrl();
    }

    return FileInfo::urlOf(type);
}

QString SmartDirFileInfo::viewOfTip(const ViewInfoType type) const
{
    switch (type) {
    case ViewType::kEmptyDir:
        return QObject::tr("No results");
    case ViewType::kLoading:
        return QObject::tr("Loading...");
    default:
        return QString();
    }
}

}   // namespace dfmplugin_smartdirectory
