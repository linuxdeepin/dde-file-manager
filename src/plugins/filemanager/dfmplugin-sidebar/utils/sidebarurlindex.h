// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SIDEBARURLINDEX_H
#define SIDEBARURLINDEX_H

#include "dfmplugin_sidebar_global.h"

#include <QSet>
#include <QString>
#include <QUrl>

DPSIDEBAR_BEGIN_NAMESPACE

// 与 UniversalUtils::urlEquals 比较口径一致的 URL 索引键，用于 sidebar 缓存索引和批量去重。
inline QString urlIndexKey(const QUrl &url)
{
    if (!url.isValid())
        return {};
    const QString scheme = url.scheme();
    const QString host = url.host();
    const QString rawPath = url.path();
    if (scheme.isEmpty() && host.isEmpty() && rawPath.isEmpty())
        return {};

    QString key;
    key.reserve(scheme.size() + host.size() + rawPath.size() + 3);
    key.append(scheme);
    key.append(QLatin1Char('\n'));
    key.append(host);
    key.append(QLatin1Char('\n'));
    key.append(rawPath);
    if (!rawPath.endsWith('/'))
        key.append(QLatin1Char('/'));
    return key;
}

// 归一化 URL 集合：正常 URL 使用 urlIndexKey 比较，无法归一化的边界/异常 URL 退回精确 QUrl 比较。
class NormalizedUrlSet
{
public:
    void insert(const QUrl &url)
    {
        const QString key = urlIndexKey(url);
        if (key.isEmpty())
            unkeyedUrls.insert(url);
        else
            keys.insert(key);
    }

    bool contains(const QUrl &url) const
    {
        const QString key = urlIndexKey(url);
        return key.isEmpty() ? unkeyedUrls.contains(url) : keys.contains(key);
    }

private:
    QSet<QString> keys;
    QSet<QUrl> unkeyedUrls;
};

DPSIDEBAR_END_NAMESPACE

#endif   // SIDEBARURLINDEX_H
