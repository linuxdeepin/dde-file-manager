// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sidebarinfocachemananger.h"
#include "sidebarurlindex.h"

#include <dfm-base/utils/universalutils.h>

#include <algorithm>

DPSIDEBAR_USE_NAMESPACE

/************************************************
 * SideBarInfoCacheMananger::GroupCache
 ***********************************************/

void SideBarInfoCacheMananger::GroupCache::append(const ItemInfo &info)
{
    const Index index = m_items.size();
    m_items.append(info);
    appendIndex(info, index);
}

void SideBarInfoCacheMananger::GroupCache::insert(Index index, const ItemInfo &info)
{
    if (index < 0 || index >= m_items.size()) {
        append(info);
        return;
    }

    m_items.insert(index, info);
    rebuildIndex();
}

void SideBarInfoCacheMananger::GroupCache::removeAt(Index index)
{
    if (index < 0 || index >= m_items.size())
        return;

    m_items.removeAt(index);
    rebuildIndex();
}

bool SideBarInfoCacheMananger::GroupCache::updateAt(Index index, const ItemInfo &info)
{
    if (index < 0 || index >= m_items.size())
        return false;

    const QString oldKey = urlIndexKey(m_items.at(index).url);
    const QString newKey = urlIndexKey(info.url);
    m_items[index] = info;
    if (oldKey != newKey) {
        removeIndex(oldKey, index);
        appendIndex(info, index);
    }
    return true;
}

int SideBarInfoCacheMananger::GroupCache::removeMatchingKeys(const QHash<QString, int> &removeCounts)
{
    if (removeCounts.isEmpty() || m_items.isEmpty())
        return 0;

    QHash<QString, int> remainingCounts = removeCounts;
    CacheInfoList remaining;
    remaining.reserve(m_items.size());
    int removed = 0;
    for (const ItemInfo &item : m_items) {
        const QString key = urlIndexKey(item.url);
        auto countIt = remainingCounts.find(key);
        if (!key.isEmpty() && countIt != remainingCounts.end() && countIt.value() > 0) {
            countIt.value() -= 1;
            ++removed;
            continue;
        }
        remaining.append(item);
    }

    if (removed > 0) {
        m_items = remaining;
        rebuildIndex();
    }
    return removed;
}

int SideBarInfoCacheMananger::GroupCache::findIndexByUrl(const QUrl &url) const
{
    if (!url.isValid())
        return -1;

    const QString key = urlIndexKey(url);
    if (!key.isEmpty()) {
        const auto it = m_urlIndex.constFind(key);
        if (it == m_urlIndex.constEnd())
            return -1;

        for (Index index : it.value()) {
            if (index >= 0 && index < m_items.size()
                && DFMBASE_NAMESPACE::UniversalUtils::urlEquals(url, m_items.at(index).url))
                return index;
        }
        return -1;
    }

    // 未建立索引的边界 URL 走线性兜底，保持原有 urlEquals 语义。
    for (int i = 0; i < m_items.size(); ++i) {
        if (DFMBASE_NAMESPACE::UniversalUtils::urlEquals(url, m_items.at(i).url))
            return i;
    }
    return -1;
}

int SideBarInfoCacheMananger::GroupCache::findIndexByInfo(const ItemInfo &info) const
{
    const QString key = urlIndexKey(info.url);
    if (!key.isEmpty()) {
        const auto it = m_urlIndex.constFind(key);
        if (it == m_urlIndex.constEnd())
            return -1;

        for (Index index : it.value()) {
            if (index >= 0 && index < m_items.size()
                && m_items.at(index) == info)
                return index;
        }
        return -1;
    }

    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i) == info)
            return i;
    }
    return -1;
}

void SideBarInfoCacheMananger::GroupCache::appendIndex(const ItemInfo &info, Index index)
{
    const QString key = urlIndexKey(info.url);
    if (key.isEmpty())
        return;

    QList<Index> &bucket = m_urlIndex[key];
    auto pos = std::lower_bound(bucket.begin(), bucket.end(), index);
    bucket.insert(pos, index);
}

void SideBarInfoCacheMananger::GroupCache::removeIndex(const QString &key, Index index)
{
    if (key.isEmpty())
        return;

    auto it = m_urlIndex.find(key);
    if (it == m_urlIndex.end())
        return;

    it.value().removeOne(index);
    if (it.value().isEmpty())
        m_urlIndex.erase(it);
}

void SideBarInfoCacheMananger::GroupCache::rebuildIndex()
{
    m_urlIndex.clear();
    for (int i = 0; i < m_items.size(); ++i) {
        const QString key = urlIndexKey(m_items.at(i).url);
        if (!key.isEmpty())
            m_urlIndex[key].append(i);
    }
}

/************************************************
 * SideBarInfoCacheMananger
 ***********************************************/

SideBarInfoCacheMananger::SideBarInfoCacheMananger()
{
}

QStringList SideBarInfoCacheMananger::getLastSettingBindingKeys() const
{
    return lastSettingBindingKeys;
}

void SideBarInfoCacheMananger::appendLastSettingBindingKey(const QString &value)
{
    if (!lastSettingBindingKeys.contains(value))
        lastSettingBindingKeys.append(value);
}

void SideBarInfoCacheMananger::clearLastSettingBindingKey()
{
    lastSettingBindingKeys.clear();
}

QStringList SideBarInfoCacheMananger::getLastSettingKeys() const
{
    return lastSettingKeys;
}

void SideBarInfoCacheMananger::appendLastSettingKey(const QString &value)
{
    if (!lastSettingKeys.contains(value))
        lastSettingKeys.append(value);
}

void SideBarInfoCacheMananger::clearLastSettingKey()
{
    lastSettingKeys.clear();
}

SideBarInfoCacheMananger *SideBarInfoCacheMananger::instance()
{
    static SideBarInfoCacheMananger instance;
    return &instance;
}

SideBarInfoCacheMananger::GroupList SideBarInfoCacheMananger::groups() const
{
    return cacheInfoMap.keys();
}

SideBarInfoCacheMananger::CacheInfoList SideBarInfoCacheMananger::indexCacheList(const Group &name) const
{
    const auto it = cacheInfoMap.constFind(name);
    return it == cacheInfoMap.constEnd() ? CacheInfoList {} : it.value().items();
}

bool SideBarInfoCacheMananger::addItemInfoCache(const ItemInfo &info)
{
    const auto it = cacheInfoMap.constFind(info.group);
    if (it != cacheInfoMap.constEnd() && it.value().findIndexByInfo(info) >= 0)
        return false;

    cacheInfoMap[info.group].append(info);
    return true;
}

bool SideBarInfoCacheMananger::insertItemInfoCache(SideBarInfoCacheMananger::Index i, const ItemInfo &info)
{
    const auto it = cacheInfoMap.constFind(info.group);
    if (it != cacheInfoMap.constEnd() && it.value().findIndexByInfo(info) >= 0)
        return false;

    cacheInfoMap[info.group].insert(i, info);
    return true;
}

bool SideBarInfoCacheMananger::removeItemInfoCache(const SideBarInfoCacheMananger::Group &name, const QUrl &url)
{
    GroupCache &cache = cacheInfoMap[name];
    const int index = cache.findIndexByUrl(url);
    if (index < 0)
        return false;

    cache.removeAt(index);
    return true;
}

bool SideBarInfoCacheMananger::removeItemInfoCache(const QUrl &url)
{
    bool ret { false };
    GroupList &&allGroup = cacheInfoMap.keys();
    for (const Group &name : allGroup) {
        if (removeItemInfoCache(name, url))
            ret = true;
    }

    return ret;
}

bool SideBarInfoCacheMananger::removeItemInfoCaches(const QList<QUrl> &urls)
{
    if (urls.isEmpty())
        return false;

    bool ret { false };
    QHash<QString, int> removeCounts;
    QList<QUrl> fallbackUrls;
    for (const QUrl &url : urls) {
        if (!url.isValid())
            continue;
        const QString key = urlIndexKey(url);
        if (key.isEmpty())
            fallbackUrls.append(url);
        else
            removeCounts[key] += 1;
    }

    if (!removeCounts.isEmpty()) {
        const GroupList allGroup = cacheInfoMap.keys();
        for (const Group &name : allGroup) {
            auto it = cacheInfoMap.find(name);
            if (it == cacheInfoMap.end() || it.value().isEmpty())
                continue;

            if (it.value().removeMatchingKeys(removeCounts) > 0)
                ret = true;
        }
    }

    for (const QUrl &url : fallbackUrls) {
        if (removeItemInfoCache(url))
            ret = true;
    }
    return ret;
}

bool SideBarInfoCacheMananger::updateItemInfoCache(const SideBarInfoCacheMananger::Group &name, const QUrl &url, const ItemInfo &info)
{
    GroupCache &cache = cacheInfoMap[name];
    const int index = cache.findIndexByUrl(url);
    if (index < 0)
        return false;

    return cache.updateAt(index, info);
}

bool SideBarInfoCacheMananger::updateItemInfoCache(const QUrl &url, const ItemInfo &info)
{
    bool ret { false };
    GroupList &&allGroup = cacheInfoMap.keys();
    for (const Group &name : allGroup) {
        if (updateItemInfoCache(name, url, info))
            ret = true;
    }

    return ret;
}

ItemInfo SideBarInfoCacheMananger::itemInfo(const QUrl &url)
{
    GroupList &&allGroup = cacheInfoMap.keys();
    for (const Group &name : allGroup) {
        const auto it = cacheInfoMap.constFind(name);
        if (it == cacheInfoMap.constEnd())
            continue;
        const int index = it.value().findIndexByUrl(url);
        if (index >= 0)
            return it.value().items().at(index);
    }
    return ItemInfo {};
}

ItemInfo SideBarInfoCacheMananger::itemInfo(const Group &name, const QUrl &url)
{
    const auto it = cacheInfoMap.constFind(name);
    if (it == cacheInfoMap.constEnd())
        return ItemInfo {};
    const int index = it.value().findIndexByUrl(url);
    return index >= 0 ? it.value().items().at(index) : ItemInfo {};
}

bool SideBarInfoCacheMananger::contains(const ItemInfo &info) const
{
    const auto it = cacheInfoMap.constFind(info.group);
    return it != cacheInfoMap.constEnd() && it.value().findIndexByInfo(info) >= 0;
}

bool SideBarInfoCacheMananger::contains(const SideBarInfoCacheMananger::Group &name, const QUrl &url) const
{
    const auto it = cacheInfoMap.constFind(name);
    return it != cacheInfoMap.constEnd() && it.value().findIndexByUrl(url) >= 0;
}

bool SideBarInfoCacheMananger::contains(const QUrl &url) const
{
    if (!url.isValid())
        return false;
    GroupList &&allGroup = cacheInfoMap.keys();
    for (const Group &name : allGroup) {
        const auto it = cacheInfoMap.constFind(name);
        if (it != cacheInfoMap.constEnd() && it.value().findIndexByUrl(url) >= 0)
            return true;
    }
    return false;
}
