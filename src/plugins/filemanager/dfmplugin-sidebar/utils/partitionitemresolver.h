// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PARTITIONITEMRESOLVER_H
#define PARTITIONITEMRESOLVER_H

#include "dfmplugin_sidebar_global.h"

#include <QHash>
#include <QIcon>
#include <QSet>
#include <QString>
#include <QUrl>

DPSIDEBAR_BEGIN_NAMESPACE

class SideBarItem;

// 负责分区树子目录的可见性判断、显示名解析和 SideBarItem 创建。
// 本地普通 file:// 目录走轻量路径，避免逐项创建 FileInfo；其他 URL 保持 InfoFactory 回退。
class PartitionSubItemResolver
{
public:
    PartitionSubItemResolver(const QString &group, bool showHidden, const QIcon &folderIcon);

    // 返回 nullptr 表示该项被隐藏/默认隐藏过滤，或 FileInfo 创建失败。
    SideBarItem *createSubItem(const QUrl &url, ItemInfo *outInfo = nullptr);

private:
    bool isHiddenByName(const QUrl &url, const QString &name);
    bool isFastLocalFileUrl(const QUrl &url) const;

private:
    QString group;
    bool showHidden;
    QIcon folderIcon;
    QHash<QString, QSet<QString>> hideListCache;
};

DPSIDEBAR_END_NAMESPACE

#endif   // PARTITIONITEMRESOLVER_H
