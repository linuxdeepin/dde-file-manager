// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirpreviewregistry.h"

#include <QMutexLocker>

DPSMARTDIR_USE_NAMESPACE

SmartDirPreviewRegistry *SmartDirPreviewRegistry::instance()
{
    static SmartDirPreviewRegistry ins;
    return &ins;
}

void SmartDirPreviewRegistry::set(const QUrl &url, const SmartDirDefinition &definition,
                                  const QStringList &exclusions)
{
    if (!url.isValid())
        return;

    QMutexLocker locker(&mutex);
    entries.insert(url.toString(), Entry { definition, exclusions });
}

void SmartDirPreviewRegistry::remove(const QUrl &url)
{
    QMutexLocker locker(&mutex);
    entries.remove(url.toString());
}

bool SmartDirPreviewRegistry::contains(const QUrl &url) const
{
    QMutexLocker locker(&mutex);
    return entries.contains(url.toString());
}

bool SmartDirPreviewRegistry::definition(const QUrl &url, SmartDirDefinition *out) const
{
    QMutexLocker locker(&mutex);
    const auto it = entries.constFind(url.toString());
    if (it == entries.constEnd())
        return false;

    if (out)
        *out = it.value().definition;
    return true;
}

QStringList SmartDirPreviewRegistry::exclusions(const QUrl &url) const
{
    QMutexLocker locker(&mutex);
    const auto it = entries.constFind(url.toString());
    if (it == entries.constEnd())
        return QStringList();
    return it.value().exclusions;
}

QString SmartDirPreviewRegistry::name(const QUrl &url) const
{
    QMutexLocker locker(&mutex);
    const auto it = entries.constFind(url.toString());
    if (it == entries.constEnd())
        return QString();
    return it.value().definition.name;
}

