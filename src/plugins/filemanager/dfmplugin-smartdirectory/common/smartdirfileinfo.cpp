// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirfileinfo.h"
#include "smartdirhelper.h"
#include "query/smartdirindexadvisory.h"
#include "query/smartdirpreviewregistry.h"
#include "query/smartdirquerycoordinator.h"
#include "storage/smartdirstorage.h"

#include <dfm-base/base/urlroute.h>

namespace dfmplugin_smartdirectory {

namespace {

struct SmartDirEmptyTip
{
    QString title;
    QString description;
};

SmartDirEmptyTip smartDirEmptyTip(const QUrl &url)
{
    const QString noResults = QObject::tr("No results");
    if (!SmartDirHelper::isResultUrl(url) || SmartDirHelper::isPreviewUrl(url))
        return { noResults, QString() };

    const SmartDirQueryState state = SmartDirQueryCoordinator::instance()->stateFor(url);
    if (state.generation == 0 || state.status == SmartDirQueryStatus::Querying)
        return { noResults, QString() };

    const QString ruleId = SmartDirHelper::ruleId(url);
    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
    std::optional<SmartDirHint> currentHint;
    if (definition) {
        const SmartDirIndexEvaluation evaluation =
                SmartDirIndexAdvisory::evaluateForDefinition(*definition, false);
        currentHint = evaluation.advisory.hint;
    }

    if (currentHint.has_value() && currentHint->level == SmartDirHintLevel::P0) {
        return {
            QObject::tr("Unable to get files for this directory"),
            QObject::tr("File index is off. Click “Enable” in the notification below or go to “Settings - Search” to enable it.")
        };
    }
    if (currentHint.has_value() && currentHint->level == SmartDirHintLevel::P2
        && currentHint->key == QLatin1String("P2_FILE_FAIL")) {
        return { QObject::tr("Search failed"),
                 QObject::tr("File index error; unable to get directory files") };
    }
    if (currentHint.has_value() && currentHint->level == SmartDirHintLevel::P3) {
        return {
            QObject::tr("No files match the current conditions"),
            QObject::tr("File index is being built. Click Refresh after it completes to view complete results.")
        };
    }

    if (state.status == SmartDirQueryStatus::Failed) {
        const QString error = state.errorString;
        // P0/P2 hard-stop failures are only meaningful while the advisory still
        // reports the corresponding index problem. After an enable/retry action
        // the old query state stays Failed until the user refreshes, so rendering
        // it as a generic failure would flash a misleading "Search failed"
        // during the transition to P3/P5. Leave the tip blank; the P0/P2/P3/P6
        // notification owns the explanation.
        if (error == QLatin1String("file-index-disabled")
            || error == QLatin1String("file-index-failed")) {
            return { QString(), QString() };
        }
        if (error == QLatin1String("no-valid-roots"))
            return { QObject::tr("Search failed"),
                     QObject::tr("Search locations are unavailable") };
        if (error == QLatin1String("no-available-target"))
            return { QObject::tr("Search failed"),
                     QObject::tr("Selected search targets are unavailable") };
        return { QObject::tr("Search failed"),
                 QObject::tr("Unable to complete the search") };
    }

    return { noResults, QString() };
}

}   // namespace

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
        return smartDirEmptyTip(url).title;
    case ViewType::kEmptyDirDescription:
        return smartDirEmptyTip(url).description;
    case ViewType::kLoading:
        return QObject::tr("Loading...");
    default:
        return QString();
    }
}

}   // namespace dfmplugin_smartdirectory
