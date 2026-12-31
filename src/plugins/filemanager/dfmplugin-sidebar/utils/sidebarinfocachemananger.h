// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SIDEBARINFOCACHEMANANGER_H
#define SIDEBARINFOCACHEMANANGER_H

#include "dfmplugin_sidebar_global.h"

#include <QObject>
#include <QHash>
#include <QList>

DPSIDEBAR_BEGIN_NAMESPACE

class SideBarInfoCacheMananger
{
    Q_DISABLE_COPY(SideBarInfoCacheMananger)

public:
    using Index = int;
    using Group = QString;
    using GroupList = QStringList;
    using CacheInfoList = QList<ItemInfo>;

    struct GroupCache
    {
        CacheInfoList items;
        QHash<QString, QList<Index>> urlIndex;
    };
    using GroupCacheMap = QHash<Group, GroupCache>;

public:
    static SideBarInfoCacheMananger *instance();

    bool contains(const ItemInfo &info) const;
    bool contains(const QUrl &url) const;
    bool contains(const Group &name, const QUrl &url) const;
    GroupList groups() const;
    CacheInfoList indexCacheList(const Group &name) const;
    ItemInfo itemInfo(const QUrl &url);
    ItemInfo itemInfo(const Group &name, const QUrl &url);

    bool addItemInfoCache(const ItemInfo &info);
    bool insertItemInfoCache(Index i, const ItemInfo &info);
    bool removeItemInfoCache(const Group &name, const QUrl &url);
    bool removeItemInfoCache(const QUrl &url);
    bool removeItemInfoCaches(const QList<QUrl> &urls);
    bool updateItemInfoCache(const Group &name, const QUrl &url, const ItemInfo &info);
    bool updateItemInfoCache(const QUrl &url, const ItemInfo &info);

    QStringList getLastSettingKeys() const;
    void appendLastSettingKey(const QString &value);
    void clearLastSettingKey();

    QStringList getLastSettingBindingKeys() const;
    void appendLastSettingBindingKey(const QString &value);
    void clearLastSettingBindingKey();

private:
    SideBarInfoCacheMananger();

    static void appendIndex(GroupCache &cache, const ItemInfo &info, Index index);
    static void removeIndex(GroupCache &cache, const QString &key, Index index);
    static void rebuildIndex(GroupCache &cache);
    static int findIndexByUrl(const GroupCache &cache, const QUrl &url);
    static int findIndexByInfo(const GroupCache &cache, const ItemInfo &info);

private:
    GroupCacheMap cacheInfoMap;
    QStringList lastSettingKeys;
    QStringList lastSettingBindingKeys;
};

DPSIDEBAR_END_NAMESPACE

#endif   // SIDEBARINFOCACHEMANANGER_H
