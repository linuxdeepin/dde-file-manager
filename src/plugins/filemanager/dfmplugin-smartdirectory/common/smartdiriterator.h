// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRITERATOR_H
#define SMARTDIRITERATOR_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <dfm-base/interfaces/abstractdiriterator.h>

#include <QScopedPointer>

DFMBASE_USE_NAMESPACE
namespace dfmplugin_smartdirectory {

class SmartDirQueryController;

class SmartDirIterator : public AbstractDirIterator
{
    Q_OBJECT

public:
    explicit SmartDirIterator(const QUrl &url,
                              const QStringList &nameFilters = QStringList(),
                              QDir::Filters filters = QDir::NoFilter,
                              QDirIterator::IteratorFlags flags = QDirIterator::NoIteratorFlags);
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
    QUrl iteratorUrl;
    SmartDirDefinition currentDefinition;
    QStringList currentExclusions;
    bool definitionValid { false };
    QScopedPointer<SmartDirQueryController> queryController;
};

}

#endif   // SMARTDIRITERATOR_H
