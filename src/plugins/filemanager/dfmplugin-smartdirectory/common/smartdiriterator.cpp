// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdiriterator.h"
#include "smartdirhelper.h"

DFMBASE_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

SmartDirIterator::SmartDirIterator(const QUrl &url,
                                   const QStringList &nameFilters,
                                   QDir::Filters filters,
                                   QDirIterator::IteratorFlags flags)
    : AbstractDirIterator(url, nameFilters, filters, flags)
    , iteratorUrl(url)
{
    Q_UNUSED(nameFilters)
    Q_UNUSED(filters)
    Q_UNUSED(flags)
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
}

QList<QSharedPointer<SortFileInfo>> SmartDirIterator::sortFileInfoList()
{
    // P0: the query pipeline lands in P2, so the result page is always empty.
    return {};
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
