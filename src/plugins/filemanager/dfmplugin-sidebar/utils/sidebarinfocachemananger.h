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

    class GroupCache
    {
    public:
        void append(const ItemInfo &info);
        void insert(Index index, const ItemInfo &info);
        void removeAt(Index index);
        bool updateAt(Index index, const ItemInfo &info);
        int removeMatchingKeys(const QHash<QString, int> &removeCounts);

        int findIndexByUrl(const QUrl &url) const;
        int findIndexByInfo(const ItemInfo &info) const;
        const CacheInfoList &items() const { return m_items; }
        bool isEmpty() const { return m_items.isEmpty(); }

    private:
        void appendIndex(const ItemInfo &info, Index index);
        void removeIndex(const QString &key, Index index);
        void rebuildIndex();

        CacheInfoList m_items;
        QHash<QString, QList<Index>> m_urlIndex;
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

private:
    GroupCacheMap cacheInfoMap;
    QStringList lastSettingKeys;
    QStringList lastSettingBindingKeys;
};

DPSIDEBAR_END_NAMESPACE

#endif   // SIDEBARINFOCACHEMANANGER_H
