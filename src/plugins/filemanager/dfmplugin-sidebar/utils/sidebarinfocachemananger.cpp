// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sidebarinfocachemananger.h"

#include <dfm-base/utils/universalutils.h>

#include <algorithm>

DPSIDEBAR_USE_NAMESPACE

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

void SideBarInfoCacheMananger::appendIndex(GroupCache &cache, const ItemInfo &info, Index index)
{
    const QString key = urlIndexKey(info.url);
    if (key.isEmpty())
        return;

    QList<Index> &bucket = cache.urlIndex[key];
    auto pos = std::lower_bound(bucket.begin(), bucket.end(), index);
    bucket.insert(pos, index);
}

void SideBarInfoCacheMananger::removeIndex(GroupCache &cache, const QString &key, Index index)
{
    if (key.isEmpty())
        return;

    auto it = cache.urlIndex.find(key);
    if (it == cache.urlIndex.end())
        return;

    it.value().removeOne(index);
    if (it.value().isEmpty())
        cache.urlIndex.erase(it);
}

void SideBarInfoCacheMananger::rebuildIndex(GroupCache &cache)
{
    cache.urlIndex.clear();
    for (int i = 0; i < cache.items.size(); ++i) {
        const QString key = urlIndexKey(cache.items.at(i).url);
        if (!key.isEmpty())
            cache.urlIndex[key].append(i);
    }
}

int SideBarInfoCacheMananger::findIndexByUrl(const GroupCache &cache, const QUrl &url)
{
    if (!url.isValid())
        return -1;

    const QString key = urlIndexKey(url);
    if (!key.isEmpty()) {
        const auto it = cache.urlIndex.constFind(key);
        if (it == cache.urlIndex.constEnd())
            return -1;

        for (Index index : it.value()) {
            if (index >= 0 && index < cache.items.size()
                && DFMBASE_NAMESPACE::UniversalUtils::urlEquals(url, cache.items.at(index).url))
                return index;
        }
        return -1;
    }

    // 未建立索引的边界 URL 走线性兜底，保持原有 urlEquals 语义。
    for (int i = 0; i < cache.items.size(); ++i) {
        if (DFMBASE_NAMESPACE::UniversalUtils::urlEquals(url, cache.items.at(i).url))
            return i;
    }
    return -1;
}

int SideBarInfoCacheMananger::findIndexByInfo(const GroupCache &cache, const ItemInfo &info)
{
    const QString key = urlIndexKey(info.url);
    if (!key.isEmpty()) {
        const auto it = cache.urlIndex.constFind(key);
        if (it == cache.urlIndex.constEnd())
            return -1;

        for (Index index : it.value()) {
            if (index >= 0 && index < cache.items.size()
                && cache.items.at(index) == info)
                return index;
        }
        return -1;
    }

    for (int i = 0; i < cache.items.size(); ++i) {
        if (cache.items.at(i) == info)
            return i;
    }
    return -1;
}

SideBarInfoCacheMananger::GroupList SideBarInfoCacheMananger::groups() const
{
    return cacheInfoMap.keys();
}

SideBarInfoCacheMananger::CacheInfoList SideBarInfoCacheMananger::indexCacheList(const Group &name) const
{
    const auto it = cacheInfoMap.constFind(name);
    return it == cacheInfoMap.constEnd() ? CacheInfoList {} : it.value().items;
}

bool SideBarInfoCacheMananger::addItemInfoCache(const ItemInfo &info)
{
    const auto it = cacheInfoMap.constFind(info.group);
    if (it != cacheInfoMap.constEnd() && findIndexByInfo(it.value(), info) >= 0)
        return false;

    GroupCache &cache = cacheInfoMap[info.group];
    const Index index = cache.items.size();
    cache.items.append(info);
    appendIndex(cache, info, index);

    return true;
}

bool SideBarInfoCacheMananger::insertItemInfoCache(SideBarInfoCacheMananger::Index i, const ItemInfo &info)
{
    const auto it = cacheInfoMap.constFind(info.group);
    if (it != cacheInfoMap.constEnd() && findIndexByInfo(it.value(), info) >= 0)
        return false;

    GroupCache &cache = cacheInfoMap[info.group];

    if (i < 0 || i >= cache.items.size()) {
        const Index index = cache.items.size();
        cache.items.append(info);
        appendIndex(cache, info, index);
    } else {
        cache.items.insert(i, info);
        rebuildIndex(cache);
    }

    return true;
}

bool SideBarInfoCacheMananger::removeItemInfoCache(const SideBarInfoCacheMananger::Group &name, const QUrl &url)
{
    GroupCache &cache = cacheInfoMap[name];
    const int index = findIndexByUrl(cache, url);
    if (index < 0)
        return false;

    cache.items.removeAt(index);
    rebuildIndex(cache);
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
            if (it == cacheInfoMap.end() || it.value().items.isEmpty())
                continue;

            GroupCache &cache = it.value();
            QHash<QString, int> remainingCounts = removeCounts;
            CacheInfoList remaining;
            remaining.reserve(cache.items.size());
            bool changed = false;
            for (const ItemInfo &item : cache.items) {
                const QString key = urlIndexKey(item.url);
                auto countIt = remainingCounts.find(key);
                if (!key.isEmpty() && countIt != remainingCounts.end() && countIt.value() > 0) {
                    countIt.value() -= 1;
                    changed = true;
                    continue;
                }
                remaining.append(item);
            }
            if (changed) {
                cache.items = remaining;
                rebuildIndex(cache);
                ret = true;
            }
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
    const int index = findIndexByUrl(cache, url);
    if (index < 0)
        return false;

    const QString oldKey = urlIndexKey(cache.items.at(index).url);
    const QString newKey = urlIndexKey(info.url);
    cache.items[index] = info;
    if (oldKey != newKey) {
        removeIndex(cache, oldKey, index);
        appendIndex(cache, info, index);
    }
    return true;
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
        const int index = findIndexByUrl(it.value(), url);
        if (index >= 0)
            return it.value().items.at(index);
    }
    return ItemInfo {};
}

ItemInfo SideBarInfoCacheMananger::itemInfo(const Group &name, const QUrl &url)
{
    const auto it = cacheInfoMap.constFind(name);
    if (it == cacheInfoMap.constEnd())
        return ItemInfo {};
    const int index = findIndexByUrl(it.value(), url);
    return index >= 0 ? it.value().items.at(index) : ItemInfo {};
}

bool SideBarInfoCacheMananger::contains(const ItemInfo &info) const
{
    const auto it = cacheInfoMap.constFind(info.group);
    return it != cacheInfoMap.constEnd() && findIndexByInfo(it.value(), info) >= 0;
}

bool SideBarInfoCacheMananger::contains(const SideBarInfoCacheMananger::Group &name, const QUrl &url) const
{
    const auto it = cacheInfoMap.constFind(name);
    return it != cacheInfoMap.constEnd() && findIndexByUrl(it.value(), url) >= 0;
}

bool SideBarInfoCacheMananger::contains(const QUrl &url) const
{
    if (!url.isValid())
        return false;
    GroupList &&allGroup = cacheInfoMap.keys();
    for (const Group &name : allGroup) {
        const auto it = cacheInfoMap.constFind(name);
        if (it != cacheInfoMap.constEnd() && findIndexByUrl(it.value(), url) >= 0)
            return true;
    }
    return false;
}
