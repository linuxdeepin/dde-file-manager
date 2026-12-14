// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRITERATOR_H
#define SMARTDIRITERATOR_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirquerytypes.h"
#include "storage/smartdirdefinition.h"

#include <dfm-base/interfaces/abstractdiriterator.h>

#include <QScopedPointer>

DFMBASE_USE_NAMESPACE
namespace dfmplugin_smartdirectory {

class SmartDirQueryController;
class SmartDirSearchBackend;
class SmartDirStorage;
struct SmartDirQueryContext;

class SmartDirIterator : public AbstractDirIterator
{
    Q_OBJECT

public:
    // backend/queryContext/storage are injection seams for unit tests;
    // production construction keeps the singletons via the nullptr defaults.
    explicit SmartDirIterator(const QUrl &url,
                              const QStringList &nameFilters = QStringList(),
                              QDir::Filters filters = QDir::NoFilter,
                              QDirIterator::IteratorFlags flags = QDirIterator::NoIteratorFlags,
                              SmartDirSearchBackend *backend = nullptr,
                              const SmartDirQueryContext *queryContext = nullptr,
                              SmartDirStorage *storage = nullptr);
    ~SmartDirIterator() override;

    virtual QUrl next() override;
    virtual bool hasNext() const override;
    virtual QString fileName() const override;
    virtual QUrl fileUrl() const override;
    virtual const FileInfoPointer fileInfo() const override;
    virtual QUrl url() const override;
    virtual void close() override;
    virtual QList<QSharedPointer<SortFileInfo>> sortFileInfoList() override;
    virtual bool oneByOne() override;
    virtual bool isWaitingForUpdates() const override;

private:
    // The walk path is consumed only by IteratorSearcher (in-result search);
    // the workspace view keeps loading this iterator in bulk mode through
    // sortFileInfoList(). The query runs lazily on the first hasNext() call,
    // so the blocking rule query stays on the search worker thread.
    void ensureWalkHits() const;

    QUrl iteratorUrl;
    SmartDirDefinition currentDefinition;
    QStringList currentExclusions;
    bool definitionValid { false };
    QScopedPointer<SmartDirQueryController> queryController;

    // hasNext() is const in the AbstractDirIterator interface
    mutable QList<SmartDirSearchHit> walkHits;
    mutable int walkCursor { 0 };
    mutable bool walkQueryDone { false };
};

}

#endif   // SMARTDIRITERATOR_H
