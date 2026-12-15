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

void SmartDirPreviewRegistry::set(const QUrl &url, const SmartDirDefinition &definition)
{
    if (!url.isValid())
        return;

    QMutexLocker locker(&mutex);
    definitions.insert(url.toString(), definition);
}

void SmartDirPreviewRegistry::remove(const QUrl &url)
{
    QMutexLocker locker(&mutex);
    definitions.remove(url.toString());
}

bool SmartDirPreviewRegistry::contains(const QUrl &url) const
{
    QMutexLocker locker(&mutex);
    return definitions.contains(url.toString());
}

bool SmartDirPreviewRegistry::definition(const QUrl &url, SmartDirDefinition *out) const
{
    QMutexLocker locker(&mutex);
    const auto it = definitions.constFind(url.toString());
    if (it == definitions.constEnd())
        return false;

    if (out)
        *out = it.value();
    return true;
}

QString SmartDirPreviewRegistry::name(const QUrl &url) const
{
    QMutexLocker locker(&mutex);
    const auto it = definitions.constFind(url.toString());
    if (it == definitions.constEnd())
        return QString();
    return it.value().name;
}

void SmartDirPreviewRegistry::clear()
{
    QMutexLocker locker(&mutex);
    definitions.clear();
}
