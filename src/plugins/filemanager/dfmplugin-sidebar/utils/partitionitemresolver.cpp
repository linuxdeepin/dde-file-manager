// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "partitionitemresolver.h"
#include "treeviews/sidebaritem.h"

#include <dfm-base/base/schemefactory.h>
#include <dfm-base/utils/fileutils.h>
#include <dfm-base/utils/protocolutils.h>
#include <dfm-base/utils/systempathutil.h>

#include <dfm-io/dfmio_utils.h>

DPSIDEBAR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE

namespace {

QString parentPathKey(const QUrl &url)
{
    const QString path = url.path();
    const int slash = path.lastIndexOf('/');
    return slash >= 0 ? path.left(slash + 1) : QString();
}

QSet<QString> loadParentHideList(const QString &parentPathKey)
{
    if (parentPathKey.isEmpty())
        return {};
    return DFMIO::DFMUtils::hideListFromUrl(
            QUrl::fromLocalFile(parentPathKey + QStringLiteral(".hidden")));
}

}   // namespace

PartitionSubItemResolver::PartitionSubItemResolver(const QString &group, bool showHidden,
                                                   const QIcon &folderIcon)
    : group(group), showHidden(showHidden), folderIcon(folderIcon)
{
}

bool PartitionSubItemResolver::isFastLocalFileUrl(const QUrl &url) const
{
    return url.isValid() && url.isLocalFile()
            && url.host().isEmpty() && url.userInfo().isEmpty()
            && !ProtocolUtils::isRemoteFile(url);
}

bool PartitionSubItemResolver::isHiddenByName(const QUrl &url, const QString &name)
{
    if (name.startsWith('.'))
        return true;

    const QString parentPath = parentPathKey(url);
    auto it = hideListCache.find(parentPath);
    if (it == hideListCache.end())
        it = hideListCache.insert(parentPath, loadParentHideList(parentPath));
    return it.value().contains(name);
}

SideBarItem *PartitionSubItemResolver::createSubItem(const QUrl &url, ItemInfo *outInfo)
{
    QSharedPointer<FileInfo> info;
    QString localName;
    bool fastLocal = false;
    bool hidden = false;

    if (isFastLocalFileUrl(url)) {
        localName = url.fileName();
        if (!localName.isEmpty()) {
            fastLocal = true;
            if (!showHidden)
                hidden = isHiddenByName(url, localName);
        }
    }

    if (!fastLocal) {
        info = InfoFactory::create<FileInfo>(url, dfmbase::Global::kCreateFileInfoSync);
        if (!info) {
            fmWarning() << "Failed to create FileInfo instance!" << url;
            return nullptr;
        }
        hidden = info->isAttributes(FileInfo::FileIsType::kIsHidden);
    }

    if (!showHidden) {
        if (hidden) {
            fmInfo() << "Hidden file created and not hidden files should not be displayed" << url;
            return nullptr;
        }

        // Hide system-default hidden directories (e.g. /<mount-point>/root, /<mount-point>/lost+found)
        // to keep the sidebar sub-tree consistent with the file view, which filters them via
        // FileSortWorker::isDefaultHiddenFile.
        if (FileUtils::isDefaultHiddenFile(url)) {
            fmInfo() << "Default hidden directory should not be displayed in sidebar" << url;
            return nullptr;
        }
    }

    QString fileName;
    if (fastLocal) {
        fileName = SystemPathUtil::instance()->systemPathDisplayNameByPath(url.path());
        if (fileName.isEmpty())
            fileName = localName;
    } else {
        // Use the file-view display name (translated via SystemPathUtil) so XDG directories
        // (Desktop/Documents/...) and /home/<user> show localized names (桌面/文档/主目录) in the
        // sidebar tree, consistent with the workspace file view.
        fileName = info->displayOf(DisPlayInfoType::kFileDisplayName);
        if (fileName.isEmpty())
            fileName = info->fileName();
    }

    SideBarItem *item = new SideBarItem(folderIcon, fileName, group, url);

    ItemInfo itemInfo = ItemInfo(url, { { PropertyKey::kItemExpandable, true },
                                        { PropertyKey::kFinalUrl, url },
                                        { PropertyKey::kGroup, group },
                                        { PropertyKey::kDisplayName, fileName } });
    if (outInfo)
        *outInfo = itemInfo;

    item->setExpandable(true);

    // Sub-items are not editable and not draggable.
    Qt::ItemFlags flags = item->flags();
    flags &= ~Qt::ItemIsEditable;
    flags &= ~Qt::ItemIsDragEnabled;
    item->setFlags(flags);

    return item;
}
