// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdiriterator.h"
#include "smartdirhelper.h"
#include "query/smartdirpreviewregistry.h"
#include "query/smartdirquerycontroller.h"
#include "query/smartdirquerycoordinator.h"
#include "storage/smartdirstorage.h"

#include <dfm-base/file/local/syncfileinfo.h>

#include <QFileInfo>

DFMBASE_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

SmartDirIterator::SmartDirIterator(const QUrl &url,
                                   const QStringList &nameFilters,
                                   QDir::Filters filters,
                                   QDirIterator::IteratorFlags flags,
                                   SmartDirSearchBackend *backend,
                                   const SmartDirQueryContext *queryContext,
                                   SmartDirStorage *storage)
    : AbstractDirIterator(url, nameFilters, filters, flags)
    , iteratorUrl(url)
    , queryController(new SmartDirQueryController(
              backend, queryContext ? *queryContext : SmartDirQueryContext::current()))
{
    Q_UNUSED(nameFilters)
    Q_UNUSED(filters)
    Q_UNUSED(flags)

    if (SmartDirHelper::isPreviewUrl(url)) {
        SmartDirDefinition preview;
        if (SmartDirPreviewRegistry::instance()->definition(url, &preview)) {
            currentDefinition = preview;
            currentExclusions = SmartDirPreviewRegistry::instance()->exclusions(url);
            definitionValid = true;
        }
    } else {
        const QString ruleId = SmartDirHelper::ruleId(url);
        if (!ruleId.isEmpty()) {
            SmartDirStorage *sourceStorage = storage ? storage : SmartDirStorage::instance();
            const SmartDirDefinition *definition = sourceStorage->definition(ruleId);
            if (definition) {
                currentDefinition = *definition;
                currentExclusions = sourceStorage->exclusions(ruleId);
                definitionValid = true;
            }
        }
    }

    connect(queryController.data(), &SmartDirQueryController::stateChanged,
            SmartDirQueryCoordinator::instance(), &SmartDirQueryCoordinator::publish,
            Qt::QueuedConnection);
}

SmartDirIterator::~SmartDirIterator()
{
}

void SmartDirIterator::ensureWalkHits() const
{
    if (walkQueryDone)
        return;
    walkQueryDone = true;

    if (!definitionValid || !queryController)
        return;

    const SmartDirQueryOutcome outcome = queryController->query(
            currentDefinition, currentExclusions, iteratorUrl);
    if (!outcome.cancelled)
        walkHits = outcome.hits;
}

QUrl SmartDirIterator::next()
{
    ensureWalkHits();
    if (walkCursor >= walkHits.size())
        return QUrl();

    return QUrl::fromLocalFile(walkHits.at(walkCursor++).path);
}

bool SmartDirIterator::hasNext() const
{
    ensureWalkHits();
    return walkCursor < walkHits.size();
}

QString SmartDirIterator::fileName() const
{
    if (walkCursor == 0)
        return QString();
    return QFileInfo(walkHits.value(walkCursor - 1).path).fileName();
}

QUrl SmartDirIterator::fileUrl() const
{
    if (walkCursor == 0)
        return QUrl();
    return QUrl::fromLocalFile(walkHits.value(walkCursor - 1).path);
}

const FileInfoPointer SmartDirIterator::fileInfo() const
{
    if (walkCursor == 0)
        return nullptr;
    const int index = walkCursor - 1;
    if (index >= walkHits.size())
        return nullptr;
    return FileInfoPointer(new SyncFileInfo(QUrl::fromLocalFile(walkHits.at(index).path)));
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
