// SPDX-FileCopyrightText: 2021 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TRAVERSALDIRTHREAD_H
#define TRAVERSALDIRTHREAD_H

#include <dfm-base/dfm_base_global.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/interfaces/abstractdiriterator.h>

#include <QThread>
#include <QMutex>
#include <QUrl>
#include <atomic>
#include <functional>

namespace dfmbase {

// DEnumerator 过滤目录/文件、符号链接和名称所需的最小属性集。
// 不要使用 standard::*：其中包含 content-type/icon，会触发 GIO mimetype 探测并读取文件内容。
inline constexpr char kTraversalQueryAttributes[] {
    "standard::name,standard::type,standard::is-symlink,standard::symlink-target"
};

class TraversalDirThread : public QThread
{
    Q_OBJECT
public:
    using ChildrenSorter = std::function<bool(const QUrl &, const QUrl &)>;

protected:
    QUrl dirUrl;   // 遍历的目录的url
    QSharedPointer<DFMBASE_NAMESPACE::AbstractDirIterator> dirIterator;   // 当前遍历目录的diriterator
    QStringList nameFilters;
    QDir::Filters filters;
    QDirIterator::IteratorFlags flags;
    QList<QUrl> childrenList;   // 当前遍历出来的所有文件
    std::atomic_bool stopFlag { false };
    QString fileInfoQueryAttributes;
    bool enableSort = false;   // 是否启用排序

public:
    explicit TraversalDirThread(const QUrl &url, const QStringList &nameFilters = QStringList(),
                                QDir::Filters filters = QDir::NoFilter,
                                QDirIterator::IteratorFlags flags = QDirIterator::NoIteratorFlags,
                                QObject *parent = nullptr);
    virtual ~TraversalDirThread() override;
    void stop();
    void quit();
    void stopAndDeleteLater();
    void setQueryAttributes(const QString &fileAttributes);
    void setEnableSort(bool enable);
    bool isSortEnabled() const;

Q_SIGNALS:
    void updateChildren(QList<QUrl> children);
    void updateChild(const QUrl child);
    void stoped();

protected:
    virtual void run() override;
};
}

typedef QSharedPointer<DFMBASE_NAMESPACE::TraversalDirThread> TraversalThreadPointer;
#endif   // DFMTRAVERSALDIRTHREAD_H
