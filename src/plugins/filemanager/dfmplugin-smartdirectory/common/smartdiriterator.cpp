// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdiriterator.h"
#include "smartdirhelper.h"
#include "query/smartdirquerycontroller.h"
#include "query/smartdirquerycoordinator.h"
#include "storage/smartdirstorage.h"

#include <QFileInfo>

DFMBASE_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

SmartDirIterator::SmartDirIterator(const QUrl &url,
                                   const QStringList &nameFilters,
                                   QDir::Filters filters,
                                   QDirIterator::IteratorFlags flags)
    : AbstractDirIterator(url, nameFilters, filters, flags)
    , iteratorUrl(url)
    , queryController(new SmartDirQueryController)
{
    Q_UNUSED(nameFilters)
    Q_UNUSED(filters)
    Q_UNUSED(flags)

    const QString ruleId = SmartDirHelper::ruleId(url);
    if (!ruleId.isEmpty()) {
        const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
        if (definition) {
            currentDefinition = *definition;
            currentExclusions = SmartDirStorage::instance()->exclusions(ruleId);
            definitionValid = true;
        }
    }

    connect(queryController.data(), &SmartDirQueryController::stateChanged,
            SmartDirQueryCoordinator::instance(), &SmartDirQueryCoordinator::publish,
            Qt::QueuedConnection);
}

SmartDirIterator::~SmartDirIterator()
{
}

QUrl SmartDirIterator::next()
{
    // bulk mode does not walk the iterator
    return QUrl();
}

bool SmartDirIterator::hasNext() const
{
    return false;
}

QString SmartDirIterator::fileName() const
{
    return QString();
}

QUrl SmartDirIterator::fileUrl() const
{
    return QUrl();
}

const FileInfoPointer SmartDirIterator::fileInfo() const
{
    return nullptr;
}

QUrl SmartDirIterator::url() const
{
    return iteratorUrl;
}

void SmartDirIterator::close()
{
    if (queryController)
        queryController->cancel();
}

QList<QSharedPointer<SortFileInfo>> SmartDirIterator::sortFileInfoList()
{
    if (!definitionValid || !queryController)
        return {};

    const SmartDirQueryOutcome outcome = queryController->query(
            currentDefinition, currentExclusions, iteratorUrl);
    if (outcome.cancelled)
        return {};

    QList<QSharedPointer<SortFileInfo>> files;
    files.reserve(outcome.hits.size());
    for (const SmartDirSearchHit &hit : outcome.hits) {
        auto info = QSharedPointer<SortFileInfo>::create();
        info->setUrl(QUrl::fromLocalFile(hit.path));
        info->setSize(hit.size);
        info->setFile(!hit.isDir);
        info->setDir(hit.isDir);
        info->setSymlink(false);
        info->setHide(hit.isHidden);
        info->setReadable(hit.readable);
        info->setWriteable(hit.writeable);
        info->setExecutable(hit.executable);
        info->setLastModifiedTime(hit.modifyTime);
        info->setCreateTime(hit.birthTime);
        info->markAsCompleted();
        files.append(info);
    }
    return files;
}

bool SmartDirIterator::oneByOne()
{
    // bulk mode: workspace walks via sortFileInfoList()
    return false;
}

bool SmartDirIterator::isWaitingForUpdates() const
{
    return false;
}

}   // namespace dfmplugin_smartdirectory
