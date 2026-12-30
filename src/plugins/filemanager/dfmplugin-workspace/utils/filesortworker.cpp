// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "filesortworker.h"
#include "workspacehelper.h"
#include "groups/groupingfactory.h"

#include <dfm-base/base/application/application.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/utils/fileutils.h>
#include <dfm-base/base/device/deviceproxymanager.h>
#include <dfm-base/utils/fileinfohelper.h>
#include <dfm-base/utils/infocache.h>
#include <dfm-base/base/standardpaths.h>
#include <dfm-base/utils/universalutils.h>
#include <dfm-base/mimetype/mimetypedisplaymanager.h>
#include <dfm-base/utils/protocolutils.h>

#include <dfm-io/dfmio_utils.h>

#include <QStandardPaths>
#include <QElapsedTimer>

#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <linux/stat.h>
#include <unistd.h>

using namespace dfmplugin_workspace;
using namespace dfmbase::Global;
using namespace dfmio;

namespace {
template<class T>
void insertToList(QList<T> &list, int index, const T &t)
{
    if (index < 0 || index > list.size())
        list.append(t);
    else
        list.insert(index, t);
}
}   // namespace

FileSortWorker::FileSortWorker(const QUrl &url, const QString &key,
                               FileViewFilterCallback callfun,
                               const QStringList &nameFilters, const QDir::Filters filters, QObject *parent)
    : QObject(parent),
      current(url),
      nameFilters(nameFilters),
      filters(filters),
      filterCallback(callfun),
      currentKey(key)
{
    fmDebug() << "FileSortWorker created for URL:" << url.toString() << "key:" << key;
    rebuildNameFilterRegExps();

    auto dirPath = url.path();
    if (!dirPath.isEmpty() && dirPath != QDir::separator() && url.path().endsWith(QDir::separator()))
        dirPath.chop(1);
    current.setPath(dirPath);
    isMixDirAndFile = Application::instance()->appAttribute(Application::kFileAndDirMixedSort).toBool();

    fmDebug() << "Mixed dir and file sorting enabled:" << isMixDirAndFile;

    connect(&FileInfoHelper::instance(), &FileInfoHelper::fileRefreshFinished, this,
            &FileSortWorker::handleFileInfoUpdated, Qt::QueuedConnection);
    currentSupportTreeView = WorkspaceHelper::instance()->isViewModeSupported(current.scheme(), ViewMode::kTreeMode);

    fmDebug() << "Tree view supported:" << currentSupportTreeView;

    connect(this, &FileSortWorker::requestSortByMimeType, this, &FileSortWorker::handleSortByMimeType,
            Qt::QueuedConnection);

    // Initialize grouping engine
    groupingEngine = std::make_unique<GroupingEngine>(current, this);
    // Set cancellation callback to allow GroupingEngine to check our cancel state
    groupingEngine->setCancellationCheckCallback([this]() -> bool {
        return this->isCanceled;
    });

    fmDebug() << "FileSortWorker: Grouping engine initialized";
}

FileSortWorker::~FileSortWorker()
{
    fmDebug() << "FileSortWorker destructor called, canceling operations";

    isCanceled = true;

    // 停止定时器（Qt会自动删除有parent的QTimer）
    if (updateRefresh) {
        updateRefresh->stop();
        updateRefresh = nullptr;
    }

    // 清理数据结构
    childrenDataMap.clear();
    visibleChildren.clear();
    children.clear();
    visibleTreeChildren.clear();
    fileInfoRefresh.clear();
    waitUpdatedFiles.clear();
}

FileSortWorker::GroupingOpt FileSortWorker::setGroupArguments(const Qt::SortOrder order,
                                                              const QString &strategy,
                                                              const QVariantHash &expandStates)
{
    fmInfo() << "Setting group arguments - strategy:" << strategy << "order:" << (order == Qt::AscendingOrder ? "Ascending" : "Descending");
    QString oldStrategy = currentStrategy ? currentStrategy->getStrategyName() : "";
    groupOrder = order;
    currentStrategy = GroupingFactory::createStrategy(strategy, this);
    if (!currentStrategy) {
        return FileSortWorker::GroupingOpt::kGroupingOptNone;
    }
    isCurrentGroupingEnabled = !(currentStrategy->getStrategyName() == GroupStrategy::kNoGroup);
    groupExpansionStates.clear();
    for (const auto &key : expandStates.keys()) {
        groupExpansionStates.insert(key, expandStates.value(key).toBool());
    }

    if (!currentStrategy || !isCurrentGroupingEnabled || !groupingEngine) {
        return FileSortWorker::GroupingOpt::kGroupingOptNone;
    }

    return strategy == oldStrategy ? FileSortWorker::GroupingOpt::kGroupingOptOnlyOrderChanged : FileSortWorker::GroupingOpt::kGroupingOptOtherChanged;
}

FileSortWorker::SortOpt FileSortWorker::setSortArguments(const Qt::SortOrder order, const Global::ItemRoles sortRole, const bool isMixDirAndFile)
{
    // 强制树形模式下 isMixDirAndFile 为 false
    bool mixDirAndFile = istree ? false : isMixDirAndFile;

    FileSortWorker::SortOpt opt { FileSortWorker::SortOpt::kSortOptNone };
    if (sortOrder == order && orgSortRole == sortRole && this->isMixDirAndFile == mixDirAndFile)
        return opt;
    if (orgSortRole != sortRole || this->isMixDirAndFile != mixDirAndFile) {
        opt = FileSortWorker::SortOpt::kSortOptOtherChanged;
    } else {
        opt = FileSortWorker::SortOpt::kSortOptOnlyOrderChanged;
    }

    fmInfo() << "Setting sort arguments - order:" << (order == Qt::AscendingOrder ? "Ascending" : "Descending")
             << "role:" << static_cast<int>(sortRole) << "mix dir and file:" << mixDirAndFile;

    sortOrder = order;
    orgSortRole = sortRole;
    this->isMixDirAndFile = mixDirAndFile;
    switch (sortRole) {
    case Global::ItemRoles::kItemFileDisplayNameRole:
        this->sortRole = DEnumerator::SortRoleCompareFlag::kSortRoleCompareFileName;
        break;
    case Global::ItemRoles::kItemFileSizeRole:
        this->sortRole = DEnumerator::SortRoleCompareFlag::kSortRoleCompareFileSize;
        break;
    case Global::ItemRoles::kItemFileLastReadRole:
        this->sortRole = DEnumerator::SortRoleCompareFlag::kSortRoleCompareFileLastRead;
        break;
    case Global::ItemRoles::kItemFileLastModifiedRole:
        this->sortRole = DEnumerator::SortRoleCompareFlag::kSortRoleCompareFileLastModified;
        break;
    default:
        this->sortRole = DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault;
    }

    return opt;
}

int FileSortWorker::childrenCount()
{
    if (!isCurrentGroupingEnabled) {
        // Traditional mode: use original logic
        return childrenCountInternal();
    } else {
        // Grouping mode: return flattened item count
        return groupedModelData.getItemCount();
    }
}

int FileSortWorker::getFileItemCount()
{
    if (!isCurrentGroupingEnabled) {
        // Traditional mode: use original logic (same as childrenCount)
        return childrenCountInternal();
    }

    // Grouping mode: return only file items count (excludes group headers)
    return groupedModelData.getFileItemCount();
}

int FileSortWorker::getGroupItemCount()
{
    if (!isCurrentGroupingEnabled) {
        return 0;
    }

    return groupedModelData.getGroupItemCount();
}

QVariant FileSortWorker::groupHeaderData(const int index, const int role)
{
    // Grouping mode: use flattened data mapping
    ModelItemWrapper wrapper = groupedModelData.getItemAt(index);
    if (!wrapper.isValid()) {
        fmDebug() << "Invalid index for groupHeaderData:" << index;
        return {};
    }

    if (wrapper.isFileItem()) {
        return {};
    }

    return wrapper.getData(role);
}

FileItemDataPointer FileSortWorker::childData(const QUrl &url)
{
    QReadLocker lk(&childrenDataLocker);
    return childrenDataMap.value(url);
}

void FileSortWorker::setRootData(const FileItemDataPointer data)
{
    rootdata = data;
}

void FileSortWorker::setCurrentUrl(const QUrl &url)
{
    if (!url.isValid())
        return;
    QUrl normalized(url);
    auto path = normalized.path();
    if (!path.isEmpty() && path != QDir::separator() && path.endsWith(QDir::separator()))
        path.chop(1);
    normalized.setPath(path);
    current = normalized;
}

FileItemDataPointer FileSortWorker::rootData() const
{
    return rootdata;
}

FileItemDataPointer FileSortWorker::childData(const int index)
{
    if (!isCurrentGroupingEnabled) {
        // Traditional mode: use original logic
        QUrl url;
        {
            QReadLocker lk(&locker);
            if (index < 0 || index >= visibleChildren.count()) {
                fmDebug() << "Invalid index for childData:" << index << "visible children count:" << visibleChildren.count();
                return nullptr;
            }
            url = visibleChildren.at(index);
        }

        QReadLocker lk(&childrenDataLocker);
        return childrenDataMap.value(url);
    } else {
        // Grouping mode: use flattened data mapping
        ModelItemWrapper wrapper = groupedModelData.getItemAt(index);
        if (!wrapper.isValid()) {
            fmDebug() << "Invalid index for grouped childData:" << index;
            return nullptr;
        }

        if (wrapper.isGroupHeader() && wrapper.fileData) {
            wrapper.fileData->setParentData(rootdata.data());
        }

        return wrapper.fileData;
    }
}

void FileSortWorker::cancel()
{
    fmDebug() << "Canceling FileSortWorker operations";
    isCanceled = true;
    mimeSorting = false;
}

int FileSortWorker::getChildShowIndex(const QUrl &url)
{
    if (!isCurrentGroupingEnabled) {
        // Every shown url has an entry in childrenDataMap, and both QHash and
        // QList::indexOf() compare with QUrl::operator==, so a url without an
        // entry is not in this view. The O(1) lookup avoids a linear scan of
        // visibleChildren, e.g. for thumbnails produced for another view's files.
        if (!childData(url))
            return -1;
        return getChildShowIndexInternal(url);
    } else {
        return groupedModelData.findFileStartPos(url).value_or(-1);
    }
}

QList<QUrl> FileSortWorker::getChildrenUrls()
{
    QReadLocker lk(&locker);
    fmDebug() << "Getting children URLs, count:" << visibleChildren.size();
    return visibleChildren;
}

ItemRoles FileSortWorker::getSortRole() const
{
    return orgSortRole;
}

Qt::SortOrder FileSortWorker::getSortOrder() const
{
    return sortOrder;
}

QString FileSortWorker::getGroupStrategyName() const
{
    if (!currentStrategy) {
        return GroupStrategy::kNoGroup;
    }

    return currentStrategy->getStrategyName();
}

Qt::SortOrder FileSortWorker::getGroupOrder() const
{
    return groupOrder;
}

void FileSortWorker::setTreeView(const bool isTree)
{
    fmInfo() << "Setting tree view mode:" << isTree << "current mode:" << istree;
    istree = isTree;
    isMixDirAndFile = istree ? false : isMixDirAndFile;
    fmDebug() << "Mixed dir and file sorting now:" << isMixDirAndFile;
}

bool FileSortWorker::currentIsGroupingMode() const
{
    return isCurrentGroupingEnabled;
}

void FileSortWorker::handleIteratorLocalChildren(const QString &key,
                                                 const QList<SortInfoPointer> children,
                                                 const DEnumerator::SortRoleCompareFlag sortRole,
                                                 const Qt::SortOrder sortOrder,
                                                 const bool isMixDirAndFile,
                                                 bool isFirstBatch)
{
    fmDebug() << "Handling iterator local children - key:" << key << "children count:" << children.size() << "first batch:" << isFirstBatch;
    Q_UNUSED(sortRole)
    Q_UNUSED(sortOrder)
    Q_UNUSED(isMixDirAndFile)
    // This is where we handle the first batch flag for kPreserve mode
    handleAddChildren(key, children, {}, isFirstBatch);
}

void FileSortWorker::handleIteratorChildren(const QString &key, const QList<SortInfoPointer> children, const QList<FileInfoPointer> infos, bool isFirstBatch)
{
    // The isFirstBatch parameter is only passed through but not used for clearing
    // since this is not part of the logic path that should use it
    handleAddChildren(key, children, infos, isFirstBatch);
}

void FileSortWorker::handleIteratorChildrenUpdate(const QString &key, const QList<SortInfoPointer> children, bool isFirstBatch)
{
    if (key != currentKey || isCanceled)
        return;

    QList<SortInfoPointer> newChildren {};
    for (const auto &sortInfo : children) {
        if (!sortInfo)
            continue;

        QUrl fileUrl = sortInfo->fileUrl();

        // 现在加写锁
        QWriteLocker lk(&childrenDataLocker);
        if (childrenDataMap.contains(fileUrl)) {
            // 更新已存在的文件信息的排序信息
            auto itemData = childrenDataMap.value(fileUrl);
            if (itemData)
                itemData->setSortFileInfo(sortInfo);
        } else {
            newChildren.append(sortInfo);
        }
    }

    // Pass false for isFirstBatch since these are updates, not initial data
    handleAddChildren(key, newChildren, {}, isFirstBatch);
}

void FileSortWorker::handleTraversalFinish(const QString &key, bool noDataProduced)
{
    if (currentKey != key) {
        fmDebug() << "Ignoring traversal finish for different key - current:" << currentKey << "received:" << key;
        return;
    }

    fmInfo() << "Traversal finished - no data produced:" << noDataProduced << "visible count:" << visibleChildren.count() << "total count:" << childrenDataMap.count();

    // If no data was produced during traversal, clear the existing data
    if (noDataProduced) {
        fmDebug() << "Clearing data due to no data produced during traversal";
        visibleTreeChildren.clear();

        QWriteLocker childLock(&childrenDataLocker);
        childrenDataMap.clear();

        QWriteLocker visLock(&locker);
        visibleChildren.clear();

        children.clear();
        groupedModelData.clear();
    }

    Q_EMIT requestSetIdel(visibleChildren.count(), childrenDataMap.count());

    HandleNameFilters(nameFilters);
}

void FileSortWorker::handleSortDir(const QString &key, const QUrl &parent)
{
    if (currentKey != key)
        return;
    auto dirUrl = parent;
    auto dirPath = parent.path();
    if (!dirPath.isEmpty() && dirPath != QDir::separator() && parent.path().endsWith(QDir::separator()))
        dirPath.chop(1);
    dirUrl.setPath(dirPath);
    filterAndSortFiles(dirUrl);
}

void FileSortWorker::handleFilters(QDir::Filters filters)
{
    resetFilters(filters);
}

void FileSortWorker::HandleNameFilters(const QStringList &filters)
{
    fmInfo() << "Handling name filters - count:" << filters.size();
    nameFilters = filters;
    rebuildNameFilterRegExps();
    QHash<QUrl, FileItemDataPointer>::iterator itr = childrenDataMap.begin();
    int processedCount = 0;
    for (; itr != childrenDataMap.end(); ++itr) {
        checkNameFilters(itr.value());
        processedCount++;
    }

    fmDebug() << "Name filters applied to" << processedCount << "items";
    Q_EMIT requestUpdateView();
}

void FileSortWorker::handleFilterData(const QVariant &data)
{
    if (isCanceled) {
        fmDebug() << "Ignoring filter data change - operation canceled";
        return;
    }

    fmInfo() << "Handling filter data change - valid data:" << data.isValid();

    filterData = data;
    if (!filterCallback || !data.isValid()) {
        fmDebug() << "No filter callback or invalid data - skipping filter operation";
        return;
    }

    filterAllFilesOrdered();
}

void FileSortWorker::handleFilterCallFunc(FileViewFilterCallback callback)
{
    if (isCanceled)
        return;

    filterCallback = callback;
    if (!filterCallback || !filterData.isValid())
        return;

    filterAllFilesOrdered();
}

void FileSortWorker::onToggleHiddenFiles()
{
    auto tmpfilters = filters;
    tmpfilters = ~(tmpfilters ^ QDir::Filter(~QDir::Hidden));
    resetFilters(tmpfilters);
}

void FileSortWorker::onShowHiddenFileChanged(bool isShow)
{
    if (isCanceled)
        return;
    QDir::Filters newFilters = filters;
    if (isShow) {
        newFilters |= QDir::Hidden;
    } else {
        newFilters &= ~QDir::Hidden;
    }

    handleFilters(newFilters);
}

void FileSortWorker::handleWatcherAddChildren(const QList<SortInfoPointer> &children)
{
    fmDebug() << "Handling watcher add children - count:" << children.size();

    for (const auto &sortInfo : children) {
        if (isCanceled) {
            fmDebug() << "Operation canceled during watcher add children";
            return;
        }

        if (this->children.value(makeParentUrl(sortInfo->fileUrl())).contains(sortInfo->fileUrl())) {
            auto data = childData(sortInfo->fileUrl());
            if (data && data->fileInfo())
                data->fileInfo()->updateAttributes();
            continue;
        }

        addChild(sortInfo, SortScenarios::kSortScenariosWatcherAddFile);
    }
}

void FileSortWorker::handleWatcherRemoveChildren(const QList<SortInfoPointer> &children)
{
    if (children.isEmpty()) {
        fmDebug() << "No children to remove from watcher";
        return;
    }

    fmDebug() << "Handling watcher remove children - count:" << children.size();

    auto parentUrl = makeParentUrl(children.first()->fileUrl());

    for (const auto &sortInfo : children) {
        if (isCanceled) {
            fmDebug() << "Operation canceled during watcher remove children";
            return;
        }

        if (sortInfo.isNull())
            continue;

        if (sortInfo->isDir() && visibleTreeChildren.contains(sortInfo->fileUrl())) {
            fmDebug() << "Removing subdirectory:" << sortInfo->fileUrl().toString();
            removeSubDir(sortInfo->fileUrl());
            continue;
        }
    }

    auto subChildren = this->children.take(parentUrl);
    auto subVisibleList = visibleTreeChildren.take(parentUrl);
    for (const auto &sortInfo : children) {
        if (isCanceled)
            return;

        if (sortInfo.isNull() || !subChildren.contains(sortInfo->fileUrl()))
            continue;

        subChildren.remove(sortInfo->fileUrl());
        subVisibleList.removeOne(sortInfo->fileUrl());

        {
            QWriteLocker lk(&childrenDataLocker);
            childrenDataMap.remove(sortInfo->fileUrl());
        }

        int showIndex = -1;
        {
            QReadLocker lk(&locker);
            if (!visibleChildren.contains(sortInfo->fileUrl()))
                continue;
            showIndex = visibleChildren.indexOf(sortInfo->fileUrl());
        }

        doModelChanged(ModelChangeType::kRemoveRows, showIndex, 1);
        {
            QWriteLocker lk(&locker);
            visibleChildren.removeAt(showIndex);
        }
        doModelChanged(ModelChangeType::kRemoveFinished);
    }

    this->children.insert(parentUrl, subChildren);
    visibleTreeChildren.insert(parentUrl, subVisibleList);
}

bool FileSortWorker::handleWatcherUpdateFile(const SortInfoPointer child)
{
    if (isCanceled)
        return false;

    if (!child)
        return false;

    if (!child->fileUrl().isValid() || !this->children.value(makeParentUrl(child->fileUrl())).contains(child->fileUrl()))
        return false;

    FileInfoPointer info;

    auto item = childData(child->fileUrl());
    if (item.isNull())
        return false;
    info = item->fileInfo();

    if (!info)
        return false;

    info->updateAttributes();

    sortInfoUpdateByFileInfo(info);

    return handleUpdateFile(child->fileUrl());
}

void FileSortWorker::handleWatcherUpdateFiles(const QList<SortInfoPointer> &children)
{
    for (auto sort : children) {
        if (isCanceled)
            return;
        handleWatcherUpdateFile(sort);
    }
}

void FileSortWorker::handleWatcherUpdateHideFile(const QUrl &hidUrl)
{
    if (isCanceled)
        return;
    auto hiddenFileInfo = InfoFactory::create<FileInfo>(hidUrl);
    if (!hiddenFileInfo)
        return;
    auto hidlist = DFMUtils::hideListFromUrl(QUrl::fromLocalFile(hiddenFileInfo->pathOf(PathInfoType::kFilePath)));
    auto parentUrl = makeParentUrl(hidUrl);
    for (const auto &child : children.value(parentUrl)) {
        if (isCanceled)
            return;

        auto item = childData(child->fileUrl());

        auto fileName = child->fileUrl().fileName();
        if (fileName.startsWith(".")) {
            child->setHide(true);
        } else {
            child->setHide(hidlist.contains(fileName));
        }
        auto info = item->fileInfo();
        if (!info)
            continue;
        info->setExtendedAttributes(ExtInfoType::kFileIsHid, child->isHide());
    }

    filterAndSortFiles(parentUrl, true, false);
}

void FileSortWorker::handleWatcherRenameChildren(const QUrl &oldUrl, const QUrl &newUrl)
{
    if (isCanceled || !oldUrl.isValid() || !newUrl.isValid())
        return;

    fmDebug() << "Handling watcher rename children:" << oldUrl << "->" << newUrl;

    // 同父前提由唯一信号源 doFileMoved 配对分支保证，此处不再重复校验
    const QUrl parentUrl = makeParentUrl(oldUrl);

    // 快照旧状态（rekey 前）
    SortInfoPointer sortInfo;
    FileItemDataPointer oldItem;
    {
        QReadLocker lk(&childrenDataLocker);
        sortInfo = children.value(parentUrl).value(oldUrl);
        oldItem = childrenDataMap.value(oldUrl);
    }
    const int8_t depth = oldItem ? oldItem->data(Global::ItemRoles::kItemTreeViewDepthRole).value<int8_t>()
                                 : findDepth(parentUrl);

    // oldUrl 不在模型中 → 仅 add 兜底
    if (!oldItem || sortInfo.isNull()) {
        fallbackRenameChildren(oldUrl, newUrl);
        return;
    }

    // 树视图已展开目录 rename：子孙 URL 键与 depthMap 重建，结构性受限 → fallback；
    // children 以 oldUrl 为父键的子表存在同样说明目录处于展开态（收起时 removeSubDir
    // 已清键），一并兜住，使直通不依赖“收起必清理”的隐含约定
    if (istree
            && (visibleTreeChildren.contains(oldUrl)
                || children.contains(oldUrl)
                || oldItem->data(Global::ItemRoles::kItemTreeViewExpandedRole).toBool())) {
        fallbackRenameChildren(oldUrl, newUrl);
        return;
    }

    // 新 FileInfo 同步创建（同 addChild 线程惯例）；新文件已不存在 → 仅 remove 兜底
    auto newInfo = InfoFactory::create<FileInfo>(newUrl);
    if (!newInfo) {
        handleWatcherRemoveChildren({ sortInfo });
        return;
    }

    // 分组守卫：组键计算 + 组头增减/折叠/截断判定（rekey 前完成，fallback 需旧状态完整）
    QString oldGroupKey, newGroupKey;
    if (isCurrentGroupingEnabled
            && !groupingGuardAllows(oldUrl, newUrl, parentUrl, newInfo, sortInfo, oldGroupKey, newGroupKey)) {
        fallbackRenameChildren(oldUrl, newUrl);
        return;
    }

    FileItemDataPointer newItem = rekeyForRename(oldUrl, newUrl, parentUrl, sortInfo, newInfo, depth);

    dispatchRenameVisibility(oldUrl, newUrl, parentUrl, sortInfo, newItem, oldGroupKey, newGroupKey);
}

void FileSortWorker::dispatchRenameVisibility(const QUrl &oldUrl, const QUrl &newUrl, const QUrl &parentUrl,
                                              const SortInfoPointer &sortInfo, const FileItemDataPointer &newItem,
                                              const QString &oldGroupKey, const QString &newGroupKey)
{
    bool oldVisible = false;
    int oldIdx = -1;
    {
        QReadLocker lk(&locker);
        oldIdx = visibleChildren.indexOf(oldUrl);
        oldVisible = oldIdx >= 0;
    }

    // 以新状态判定可见性（如改名为隐藏文件且未开隐藏显示）
    const bool newVisible = checkFilters(sortInfo, true);

    if (!newVisible) {
        // rename 后不再通过过滤器 → 走现有 kRemoveRows 路径（分组模式经 doModelChanged 路由引擎）
        if (oldVisible) {
            doModelChanged(ModelChangeType::kRemoveRows, oldIdx, 1);
            {
                QWriteLocker lk(&locker);
                visibleChildren.removeAt(oldIdx);
            }
            // 显示子列表同样要摘除（rekey 后旧/新 URL 都不应留在可见列表），
            // 否则后续 resort 会把过滤出局的文件重新插回视图
            if (visibleTreeChildren.contains(parentUrl)) {
                auto subList = visibleTreeChildren.take(parentUrl);
                subList.removeOne(oldUrl);
                subList.removeOne(newUrl);
                visibleTreeChildren.insert(parentUrl, subList);
            }
            doModelChanged(ModelChangeType::kRemoveFinished);
        }
        return;
    }

    if (!oldVisible) {
        // 隐藏 → 可见：等价 add。children 已含 newUrl，先摘除以通过 addChild 去重；
        // kSortScenariosWatcherOther 不触发 selectAndEditFile
        {
            QWriteLocker lk(&childrenDataLocker);
            auto siblings = children.take(parentUrl);
            siblings.remove(newUrl);
            children.insert(parentUrl, siblings);
            childrenDataMap.remove(newUrl);
        }
        addChild(sortInfo, SortScenarios::kSortScenariosWatcherOther);
        return;
    }

    // 原位收尾（均可见）：visibleChildren 原位替换（行数不变，无 insert/remove 信号）
    {
        QWriteLocker lk(&locker);
        visibleChildren[oldIdx] = newUrl;
    }
    if (isCurrentGroupingEnabled)
        finalizeRenameInGroup(parentUrl, oldUrl, newUrl, oldGroupKey, newGroupKey, newItem);
    else
        finalizeRenameInFlat(parentUrl, oldUrl, newUrl, oldIdx);
}

bool FileSortWorker::groupingGuardAllows(const QUrl &oldUrl, const QUrl &newUrl, const QUrl &parentUrl,
                                         const FileInfoPointer &newInfo, const SortInfoPointer &sortInfo,
                                         QString &oldGroupKey, QString &newGroupKey)
{
    // 分组模式下树形子项的组隶属需按顶层祖先计算（GroupingEngine::getGroupKeyForFiles），
    // 原位路径仅覆盖当前目录直系子项
    if (!currentStrategy
            || (istree && !UniversalUtils::urlEquals(parentUrl, current))) {
        return false;
    }

    newGroupKey = currentStrategy->getGroupKey(newInfo, sortInfo);
    oldGroupKey = groupedModelData.findGroupKeyOf(oldUrl);
    const FileGroupData *oldGroup = groupedModelData.getGroup(oldGroupKey);
    if (newGroupKey.isEmpty() || oldGroupKey.isEmpty() || !oldGroup) {
        return false;
    }

    if (newGroupKey != oldGroupKey) {
        // 组头增减（旧组被搬空 / 新组需新建）或目标组折叠 → 行数变化，moveRows 不可用
        const FileGroupData *newGroup = groupedModelData.getGroup(newGroupKey);
        const bool oldGroupSurvives = oldGroup->fileCount > 1 && groupedModelData.isGroupExpanded(oldGroupKey);
        const bool newGroupReady = newGroup && groupedModelData.isGroupExpanded(newGroupKey);
        if (!oldGroupSurvives || !newGroupReady) {
            return false;
        }
    }

    // 截断组内行号窗口不稳定（kGroupTruncateLimit），保守 fallback
    if (groupedModelData.isTruncationEnabled()
            && (groupedModelData.isGroupTruncated(oldGroupKey)
                || groupedModelData.isGroupTruncated(newGroupKey))) {
        return false;
    }

    return true;
}

FileItemDataPointer FileSortWorker::rekeyForRename(const QUrl &oldUrl, const QUrl &newUrl, const QUrl &parentUrl,
                                                   const SortInfoPointer &sortInfo, const FileInfoPointer &newInfo,
                                                   int8_t depth)
{
    {
        QWriteLocker lk(&childrenDataLocker);
        // children 哈希同指针换键（旧 SortInfoPointer 复用，统计字段随后原位更新）
        auto siblings = children.take(parentUrl);
        siblings.remove(oldUrl);
        siblings.insert(newUrl, sortInfo);
        children.insert(parentUrl, siblings);
    }

    // 原位更新共享 SortInfo（排序线程内合法；此时 children 已以 newUrl 命中，内部 setUrl(newUrl)）
    sortInfoUpdateByFileInfo(newInfo);

    FileItemDataPointer newItem;
    {
        QWriteLocker lk(&childrenDataLocker);
        // childrenDataMap 整条替换：新 FileItemData(sortInfo)，info 留空走懒加载（同 addChild）。
        // 必须在 sortInfo 更新之后创建——FileItemData 构造时捕获 sortInfo->fileUrl() 作为自身 url
        childrenDataMap.remove(oldUrl);
        newItem.reset(new FileItemData(sortInfo, rootdata.data()));
        newItem->setDepth(depth);
        childrenDataMap.insert(newUrl, newItem);
    }

    // 树形 depthMap 同步 rekey（未展开目录场景）
    if (istree) {
        const int8_t d = getDepth(oldUrl);
        if (d > -2) {
            depthMap.remove(d, oldUrl);
            depthMap.insert(d, newUrl);
        }
    }

    return newItem;
}

void FileSortWorker::fallbackRenameChildren(const QUrl &oldUrl, const QUrl &newUrl)
{
    // legacy 等价路径：remove(old) + add(new)（500ms 兜底重选等现状行为保持不变）；
    // new 不可见时由 addChild 内部 checkFilters 拦截，old 不在模型时 remove 自然跳过
    SortInfoPointer oldInfo;
    {
        QReadLocker lk(&childrenDataLocker);
        oldInfo = children.value(makeParentUrl(oldUrl)).value(oldUrl);
    }
    if (oldInfo)
        handleWatcherRemoveChildren({ oldInfo });

    auto newInfo = InfoFactory::create<FileInfo>(newUrl);
    if (!newInfo)
        return;

    // 自建新 SortInfoPointer（与 RootInfoWorker::sortFileInfo 字段一致）
    auto newSort = SortInfoPointer(new SortFileInfo);
    newSort->setUrl(newInfo->urlOf(UrlInfoType::kUrl));
    newSort->setSize(newInfo->size());
    newSort->setFile(newInfo->isAttributes(OptInfoType::kIsFile));
    newSort->setDir(newInfo->isAttributes(OptInfoType::kIsDir));
    newSort->setHide(newInfo->isAttributes(OptInfoType::kIsHidden));
    newSort->setSymlink(newInfo->isAttributes(OptInfoType::kIsSymLink));
    newSort->setReadable(newInfo->isAttributes(OptInfoType::kIsReadable));
    newSort->setWriteable(newInfo->isAttributes(OptInfoType::kIsWritable));
    newSort->setExecutable(newInfo->isAttributes(OptInfoType::kIsExecutable));
    newSort->setLastReadTime(newInfo->timeOf(TimeInfoType::kLastRead).value<QDateTime>().toSecsSinceEpoch());
    newSort->setLastModifiedTime(newInfo->timeOf(TimeInfoType::kLastModified).value<QDateTime>().toSecsSinceEpoch());
    newSort->setCreateTime(newInfo->timeOf(TimeInfoType::kCreateTime).value<QDateTime>().toSecsSinceEpoch());
    newSort->setInfoCompleted(true);

    handleWatcherAddChildren({ newSort });
}

void FileSortWorker::finalizeRenameInFlat(const QUrl &parentUrl, const QUrl &oldUrl, const QUrl &newUrl, int oldIdx)
{
    // 树形子列表占位换键：所有路径都要做（computeInsertShowIndex 的 listContainsUrl 摘除逻辑
    // 依赖 subVisibleList 已含 newUrl 而非 oldUrl）
    if (visibleTreeChildren.contains(parentUrl)) {
        auto subList = visibleTreeChildren.take(parentUrl);
        const int subIdx = subList.indexOf(oldUrl);
        if (subIdx >= 0)
            subList.replace(subIdx, newUrl);
        visibleTreeChildren.insert(parentUrl, subList);
    }

    // kItemDisplayRole 是不进行排序的：位置不变，仅刷新名称/图标
    if (orgSortRole == Global::ItemRoles::kItemDisplayRole) {
        Q_EMIT dataChanged(oldIdx, oldIdx);
        return;
    }

    // 摘除自身后按 addChild 同款映射计算新位置（完全复用平铺索引数学，避免 off-by-one）
    {
        QWriteLocker lk(&locker);
        visibleChildren.takeAt(oldIdx);
    }
    const int newPos = computeInsertShowIndex(parentUrl, newUrl, true);
    {
        QWriteLocker lk(&locker);
        insertToList(visibleChildren, newPos, newUrl);
    }

    if (newPos != oldIdx)
        Q_EMIT moveRows(oldIdx, 1, newPos);
    Q_EMIT dataChanged(newPos, newPos);
}

void FileSortWorker::finalizeRenameInGroup(const QUrl &parentUrl, const QUrl &oldUrl, const QUrl &newUrl,
                                           const QString &oldKey, const QString &newKey,
                                           const FileItemDataPointer &newItem)
{
    if (!newItem)
        return;

    // 行号一律用模型行（含组头，findFileStartPos）；组数据变更前记下旧行
    const int oldRow = groupedModelData.findFileStartPos(oldUrl).value_or(-1);

    FileGroupData *oldGroup = groupedModelData.getGroup(oldKey);
    if (!oldGroup)
        return;

    const int oldFileIdx = oldGroup->findFileIndex(oldUrl).value_or(-1);
    if (oldFileIdx < 0)
        return;

    // 1. 平铺列表原位重排：复用 finalizeRenameInFlat 的树感知索引数学，同时维护
    //    visibleTreeChildren / visibleChildren，保持"组内列表 = visibleChildren 同组子序列"不变量
    if (visibleTreeChildren.contains(parentUrl)) {
        auto subList = visibleTreeChildren.take(parentUrl);
        const int subIdx = subList.indexOf(oldUrl);
        if (subIdx >= 0)
            subList.replace(subIdx, newUrl);
        visibleTreeChildren.insert(parentUrl, subList);
    }

    int oldIdx = -1;
    {
        QReadLocker lk(&locker);
        oldIdx = visibleChildren.indexOf(newUrl);
        if (oldIdx < 0)
            oldIdx = visibleChildren.indexOf(oldUrl);
    }

    int newPos = oldIdx;
    if (orgSortRole != Global::ItemRoles::kItemDisplayRole && oldIdx >= 0) {
        {
            QWriteLocker lk(&locker);
            visibleChildren.takeAt(oldIdx);
        }
        newPos = computeInsertShowIndex(parentUrl, newUrl, true);
        {
            QWriteLocker lk(&locker);
            insertToList(visibleChildren, newPos, newUrl);
        }
    }

    // 2. 组内数据重排：展开目录的子项插在目录行之后，组内列表不是单调序列，
    //    二分查找会落到子树内部；改为按 visibleChildren 的最终平铺位置数出前序同组文件数
    QHash<QUrl, int> flatIndex;
    {
        QReadLocker lk(&locker);
        flatIndex.reserve(visibleChildren.size());
        for (int i = 0; i < visibleChildren.size(); ++i)
            flatIndex.insert(visibleChildren.at(i), i);
    }

    // 同组时先摘除再重插；跨组时从旧组搬到目标组（入口守卫已保证两组组头均保留）
    oldGroup->removeFile(oldUrl);

    FileGroupData *targetGroup = (newKey == oldKey) ? oldGroup : groupedModelData.getGroup(newKey);
    if (!targetGroup) {
        groupedModelData.rebuildFlattenedItems();
        return;
    }

    int insertPos = targetGroup->files.size();
    if (orgSortRole != Global::ItemRoles::kItemDisplayRole) {
        insertPos = 0;
        for (const auto &file : std::as_const(targetGroup->files)) {
            if (!file)
                continue;
            const auto it = flatIndex.constFind(file->data(Global::ItemRoles::kItemUrlRole).toUrl());
            if (it != flatIndex.constEnd() && it.value() < newPos)
                ++insertPos;
        }
    } else if (newKey == oldKey) {
        // 不排序角色：同组保持原槽位
        insertPos = qMin(oldFileIdx, targetGroup->files.size());
    }

    targetGroup->insertFile(insertPos, newItem);

    groupedModelData.rebuildFlattenedItems();

    const int newRow = groupedModelData.findFileStartPos(newUrl).value_or(-1);
    if (newRow >= 0) {
        if (oldRow >= 0 && newRow != oldRow)
            Q_EMIT moveRows(oldRow, 1, newRow);
        const int first = oldRow >= 0 ? qMin(oldRow, newRow) : newRow;
        const int last = oldRow >= 0 ? qMax(oldRow, newRow) : newRow;
        Q_EMIT dataChanged(first, last);
    } else if (oldRow >= 0) {
        // 搬出可见窗口（截断/折叠边界），旧槽位由其它文件补位，刷新该行
        Q_EMIT dataChanged(oldRow, oldRow);
    }
}

void FileSortWorker::handleResort(const Qt::SortOrder order, const ItemRoles sortRole, const bool isMixDirAndFile)
{
    if (isCanceled) {
        fmDebug() << "Ignoring resort request - operation canceled";
        return;
    }

    fmInfo() << "Handling resort - order:" << (order == Qt::AscendingOrder ? "Ascending" : "Descending")
             << "role:" << static_cast<int>(sortRole) << "mix dir and file:" << isMixDirAndFile;

    auto opt = setSortArguments(order, sortRole, /*istree ? false :*/ isMixDirAndFile);

    switch (opt) {
    case FileSortWorker::SortOpt::kSortOptOtherChanged:
        fmDebug() << "Performing major resort - checking and updating file info";
        emit requestCursorWait();
        mimeSorting = this->sortRole == DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault;
        waitUpdatedFiles.clear();
        if (!checkAndUpdateFileInfoUpdate())
            return;
        return resortCurrent(false);
    case FileSortWorker::SortOpt::kSortOptOnlyOrderChanged:
        fmDebug() << "Performing simple reorder";
        emit requestCursorWait();
        return resortCurrent(true);
    default:
        fmDebug() << "No resort needed";
        return;
    }
}

void FileSortWorker::handleReGrouping(const Qt::SortOrder order, const QString &strategy, const QVariantHash &expansionStates)
{
    if (isCanceled) {
        fmDebug() << "Ignoring regrouping request - operation canceled";
        return;
    }

    auto opt = setGroupArguments(order, strategy, expansionStates);
    if (opt == GroupingOpt::kGroupingOptNone) {
        clearGroupedData();
        if (!currentIsGroupingMode()) {
            handleRefresh();
        }
        // 通知分组完成(实际上是取消分组)
        emit groupingFinished();
        return;
    }

    const QList<FileItemDataPointer> &allFiles = getAllFiles();
    if (allFiles.isEmpty()) {
        fmDebug() << "FileSortWorker: No files to group";
        clearGroupedData();
        emit groupingFinished();
        return;
    }

    if (opt == GroupingOpt::kGroupingOptOnlyOrderChanged) {
        // Set group order in engine (support for ascending/descending order)
        groupingEngine->setGroupOrder(groupOrder);
        groupingEngine->reorderGroups(&groupedModelData);
        emit groupDataChanged();
    } else {
        applyGrouping(allFiles);
    }

    fmInfo() << "FileSortWorker: Grouping completed - created" << groupedModelData.groups.size()
             << "groups with" << groupedModelData.getItemCount() << "total items";

    // 通知分组完成
    emit groupingFinished();
}

void FileSortWorker::handleGroupingChanged()
{
    // Early return for invalid state
    if (!isCurrentGroupingEnabled || isCanceled
        || (groupedModelData.isEmpty() && visibleChildren.isEmpty())) {
        fmDebug() << "Ignoring grouping update - no grouping data";
        return;
    }

    if (!groupedModelData.isEmpty() && visibleChildren.isEmpty()) {
        // Remove all files - clear grouping
        fmDebug() << "clearing grouping";
        clearGroupedData();
        return;
    }

    // transform insert to update if all files are visible
    if (groupingEngine->currentUpdateMode() == GroupingEngine::UpdateMode::kInsert) {
        if (!visibleChildren.isEmpty() && groupedModelData.getFileItemCount() == visibleChildren.count()) {
            groupingEngine->setUpdateMode(GroupingEngine::UpdateMode::kUpdate);
        }
    }

    // Handle different update modes
    switch (groupingEngine->currentUpdateMode()) {
    case GroupingEngine::UpdateMode::kInsert: {
        handleGroupingInsert();
        break;
    }
    case GroupingEngine::UpdateMode::kRemove: {
        handleGroupingRemove();
        break;
    }
    case GroupingEngine::UpdateMode::kUpdate: {
        handleGroupingUpdate();
        break;
    }
    case GroupingEngine::UpdateMode::kNoGrouping:
    default:
        // Do nothing for unsupported modes
        break;
    }
}

void FileSortWorker::handleGroupingInsert()
{
    auto range = groupingEngine->currentUpdateChildrenRange();
    bool isCoverage = range.first == 0 && range.second == visibleChildren.count();

    // 插入数据的范围是整个历史数据，说明发生了覆盖，直接重新分组
    if (isCoverage) {
        fmDebug() << "applying grouping";
        applyGrouping(getAllFiles());
        return;
    }

    // 截取新插入的数据
    auto anchor = groupingEngine->findPrecedingAnchor(visibleChildren, range);
    if (!anchor.has_value()) {
        fmWarning() << "Failed to find preceding anchor";
        return;
    }

    groupingEngine->setUpdateChildren(visibleChildren.mid(range.first, range.second));

    QReadLocker datalocker(&childrenDataLocker);
    QReadLocker visibleChildrenLocker(&locker);
    const auto &result = groupingEngine->insertFilesToModelData(anchor.value(),
                                                                groupedModelData, currentStrategy);
    datalocker.unlock();
    visibleChildrenLocker.unlock();
    if (!result.success) {
        fmWarning() << "Failed to insert file to grouping data";
        if (result.alwaysUpdate) {
            groupedModelData = result.newData;
            emit groupDataChanged();
        }
        return;
    }

    doModelChanged(ModelChangeType::kInsertGroupRows, result.pos, result.count);
    groupedModelData = result.newData;
    doModelChanged(ModelChangeType::kInsertGroupFinished);
}

void FileSortWorker::handleGroupingRemove()
{
    QReadLocker datalocker(&childrenDataLocker);
    const auto &result = groupingEngine->removeFilesFromModelData(groupedModelData);
    datalocker.unlock();

    if (!result.success) {
        fmWarning() << "Failed to remove file from grouping data";
        // TODO: perf
        applyGrouping(getAllFiles());
        return;
    }
    doModelChanged(ModelChangeType::kRemoveGroupRows, result.pos, result.count);
    groupedModelData = result.newData;
    doModelChanged(ModelChangeType::kRemoveGroupFinished);
}

void FileSortWorker::handleGroupingUpdate()
{
    QReadLocker datalocker(&childrenDataLocker);
    QReadLocker visibleChildrenLocker(&locker);
    auto range = groupingEngine->currentUpdateChildrenRange();
    datalocker.unlock();
    visibleChildrenLocker.unlock();

    if (range.first == 0 && range.second == visibleChildren.count()) {
        fmDebug() << "applying grouping";
        applyGrouping(getAllFiles());
        return;
    }

    auto anchor = groupingEngine->findPrecedingAnchor(visibleChildren, range);
    if (!anchor.has_value()) {
        fmWarning() << "Failed to find preceding anchor";
        return;
    }

    groupingEngine->setUpdateChildren(visibleChildren.mid(range.first, range.second));
    const auto &result = groupingEngine->updateFilesToModelData(anchor.value(),
                                                                groupedModelData, currentStrategy);

    if (!result.success) {
        fmWarning() << "Failed to update file to grouping data";
        return;
    }

    doModelChanged(ModelChangeType::kInsertGroupRows, result.pos, result.count);
    groupedModelData = result.newData;
    doModelChanged(ModelChangeType::kInsertGroupFinished);
}

void FileSortWorker::onAppAttributeChanged(Application::ApplicationAttribute aa, const QVariant &value)
{
    if (isCanceled || istree)
        return;

    if (aa == Application::kFileAndDirMixedSort) {
        handleResort(sortOrder, orgSortRole, value.toBool());
    }
}

bool FileSortWorker::handleUpdateFile(const QUrl &url)
{
    if (isCanceled)
        return false;

    if (!url.isValid())
        return false;

    SortInfoPointer sortInfo = children.value(makeParentUrl(url)).value(url);
    if (!sortInfo)
        return false;

    bool childVisible = false;
    int childIndex = -1;
    {
        QReadLocker lk(&locker);
        childIndex = visibleChildren.indexOf(url);
        childVisible = childIndex >= 0;
    }

    if (childVisible) {
        if (!checkFilters(sortInfo, true)) {
            doModelChanged(ModelChangeType::kRemoveRows, childIndex, 1);
            {
                QWriteLocker lk(&locker);
                visibleChildren.removeAt(childIndex);
            }
            doModelChanged(ModelChangeType::kRemoveFinished);
            return false;
        }
        Q_EMIT updateRow(childIndex);
        return false;
    }

    bool added = false;
    if (checkFilters(sortInfo, true)) {
        auto parentUrl = makeParentUrl(sortInfo->fileUrl());
        int showIndex = findStartPos(parentUrl);

        // 插入到每个目录下的显示目录
        auto subVisibleList = visibleTreeChildren.take(parentUrl);
        auto offset = subVisibleList.count();
        if (orgSortRole != Global::ItemRoles::kItemDisplayRole)
            offset = insertSortList(sortInfo->fileUrl(), subVisibleList);
        auto subIndex = offset;
        // 根目录下的offset计算不一样
        if (UniversalUtils::urlEquals(parentUrl, current)) {
            if (offset >= subVisibleList.count() || offset == 0) {
                offset = offset >= subVisibleList.count() ? childrenCountInternal() : 0;
            } else {
                auto tmpUrl = offset >= subVisibleList.length() ? QUrl() : subVisibleList.at(offset);
                offset = getChildShowIndexInternal(tmpUrl);
                if (offset < 0)
                    offset = childrenCountInternal();
            }
        }

        insertToList(subVisibleList, subIndex, sortInfo->fileUrl());

        visibleTreeChildren.insert(parentUrl, subVisibleList);

        // kItemDisplayRole 是不进行排序的
        showIndex += offset;

        // 不为子目录中第一项的情况下，需要判断前面的项是否有展开
        if (subIndex != 0) {
            QUrl preItemUrl = subVisibleList.at(subIndex - 1);
            // 前一项展开的情况下，实际插入的位置应该在所有展开子项之后
            showIndex = findRealShowIndex(preItemUrl);
        }

        if (isCanceled)
            return false;

        doModelChanged(ModelChangeType::kInsertRows, showIndex, 1);
        {
            QWriteLocker lk(&locker);
            insertToList(visibleChildren, showIndex, sortInfo->fileUrl());
        }
        doModelChanged(ModelChangeType::kInsertFinished);
        added = true;

        // async create file will add to view while file info updated.
        Q_EMIT selectAndEditFile(sortInfo->fileUrl());
    }

    return added;
}

void FileSortWorker::handleUpdateFiles(const QList<QUrl> &urls)
{
    for (auto const &url : urls) {
        if (isCanceled)
            return;
        handleUpdateFile(url);
    }
}

void FileSortWorker::handleRefresh()
{
    fmInfo() << "Handling refresh operation";

    int childrenCount = this->childrenCountInternal();
    if (childrenCount > 0)
        doModelChanged(ModelChangeType::kRemoveRows, 0, childrenCount);

    {
        QWriteLocker lk(&locker);
        visibleChildren.clear();
    }
    children.clear();
    visibleTreeChildren.clear();
    depthMap.clear();
    if (isCurrentGroupingEnabled) {
        clearGroupedData();
    }

    {
        QReadLocker lk(&childrenDataLocker);
        emit dfmbase::InfoCacheController::instance().removeCacheFileInfo(childrenDataMap.keys());
    }

    {
        QWriteLocker lk(&childrenDataLocker);
        childrenDataMap.clear();
    }

    if (childrenCount > 0)
        doModelChanged(ModelChangeType::kRemoveFinished);

    Q_EMIT requestFetchMore();
}

void FileSortWorker::handleClearThumbnail()
{
    {
        QReadLocker lk(&childrenDataLocker);
        for (const auto &item : childrenDataMap.values()) {
            if (Q_LIKELY(item))
                item->clearThumbnail();
        }
    }

    InfoCacheController::instance().clearCachedExtendedAttribute(ExtInfoType::kFileThumbnail);

    Q_EMIT requestUpdateView();
}

void FileSortWorker::handleFileInfoUpdated(const QUrl &url, const QString &infoPtr, const bool isLinkOrg)
{
    Q_UNUSED(isLinkOrg);
    if (!children.value(makeParentUrl(url)).contains(url))
        return;

    auto itemdata = childData(url);
    if (!itemdata)
        return;

    auto fileInfo = itemdata->fileInfo();
    if (!fileInfo || QString::number(quintptr(fileInfo.data()), 16) != infoPtr)
        return;

    itemdata->transFileInfo();

    fileInfo = itemdata->fileInfo();
    fileInfo->customData(Global::ItemRoles::kItemFileRefreshIcon);
    checkAndSortBytMimeType(fileInfo->fileUrl());
    sortInfoUpdateByFileInfo(fileInfo);

    if (fileInfoRefresh.contains(url))
        return;

    fileInfoRefresh.append(url);

    if (updateRefresh && updateRefresh->isActive())
        return;

    if (!updateRefresh) {
        updateRefresh = new QTimer(this);   // 设置parent，确保在对象销毁时自动清理
        connect(updateRefresh, &QTimer::timeout, this, &FileSortWorker::handleUpdateRefreshFiles, Qt::QueuedConnection);
    }
    updateRefresh->setSingleShot(true);
    updateRefresh->setInterval(200);
    updateRefresh->start();
}

void FileSortWorker::handleUpdateRefreshFiles()
{
    if (fileInfoRefresh.isEmpty())
        return;
    handleUpdateFiles(fileInfoRefresh);
    fileInfoRefresh.clear();
}

void FileSortWorker::handleSortByMimeType()
{
    if (isCanceled)
        return;
    resortCurrent(false);
}

void FileSortWorker::handleAboutToInsertFilesToGroup(int pos, int count)
{
    if (!isCurrentGroupingEnabled || isCanceled) {
        return;
    }

    groupingEngine->setUpdateMode(GroupingEngine::UpdateMode::kInsert);
    // 对于数据插入，此时还没有更新完成，无法获取children,
    // 只能先记录范围，后续在handleGroupingUpdate完成更新
    groupingEngine->setUpdateChildrenRange(pos, count);
}

void FileSortWorker::handleAboutToRemoveFilesFromGroup(int pos, int count)
{
    if (!isCurrentGroupingEnabled || isCanceled) {
        return;
    }

    groupingEngine->setUpdateMode(GroupingEngine::UpdateMode::kRemove);
    groupingEngine->setUpdateChildren(visibleChildren.mid(pos, count));
    // 对于移除，设置范围没意义，所以这里只是重置
    groupingEngine->setUpdateChildrenRange(0, 0);
}

void FileSortWorker::handleToggleGroupExpansion(const QString &key, const QString &groupKey)
{
    if (groupKey.isEmpty() || !isCurrentGroupingEnabled || isCanceled || key != currentKey) {
        return;
    }
    auto group = groupedModelData.getGroup(groupKey);
    if (!group) {
        fmWarning() << "FileSortWorker: Group" << groupKey << "not found";
        return;
    }
    int count = group->fileCount;
    int pos = groupedModelData.findGroupHeaderStartPos(groupKey).value_or(-1);

    if (pos < 0) {
        fmWarning() << "FileSortWorker: Group" << groupKey << "not found";
        return;
    }

    bool currentState = groupExpansionStates.value(groupKey, true);
    bool newState = !currentState;
    groupExpansionStates[groupKey] = newState;

    if (currentState) {
        // current is expanded
        doModelChanged(ModelChangeType::kRemoveGroupRows, pos + 1, count);
    } else {
        doModelChanged(ModelChangeType::kInsertGroupRows, pos + 1, count);
    }

    groupedModelData.setGroupExpanded(groupKey, newState);

    if (currentState) {
        // current is expanded
        doModelChanged(ModelChangeType::kRemoveGroupFinished);
    } else {
        doModelChanged(ModelChangeType::kInsertGroupFinished);
    }

    Q_EMIT groupExpansionChanged(currentStrategy->getStrategyName(), groupKey, newState);

    fmDebug() << "FileSortWorker: Group" << groupKey << (currentState ? "collapsed" : "expanded");
}

void FileSortWorker::handleToggleGroupTruncation(const QString &key, const QString &groupKey)
{
    if (groupKey.isEmpty() || !isCurrentGroupingEnabled || isCanceled || key != currentKey) {
        return;
    }

    auto group = groupedModelData.getGroup(groupKey);
    if (!group || !groupedModelData.isTruncationEnabled() || !group->isExpanded
        || group->fileCount <= kGroupTruncateLimit) {
        return;
    }

    const int pos = groupedModelData.findGroupHeaderStartPos(groupKey).value_or(-1);
    if (pos < 0) {
        fmWarning() << "FileSortWorker: Group" << groupKey << "not found";
        return;
    }

    const int oldVisibleCount = groupedModelData.getVisibleFileCount(groupKey);
    const bool newState = !groupedModelData.isGroupTruncated(groupKey);
    const int newVisibleCount = newState ? qMin(group->fileCount, kGroupTruncateLimit) : group->fileCount;

    if (newVisibleCount > oldVisibleCount) {
        doModelChanged(ModelChangeType::kInsertGroupRows, pos + 1 + oldVisibleCount, newVisibleCount - oldVisibleCount);
    } else if (newVisibleCount < oldVisibleCount) {
        doModelChanged(ModelChangeType::kRemoveGroupRows, pos + 1 + newVisibleCount, oldVisibleCount - newVisibleCount);
    }

    groupedModelData.setGroupTruncated(groupKey, newState, false);
    groupedModelData.rebuildFlattenedItems();

    if (newVisibleCount > oldVisibleCount) {
        doModelChanged(ModelChangeType::kInsertGroupFinished);
    } else if (newVisibleCount < oldVisibleCount) {
        doModelChanged(ModelChangeType::kRemoveGroupFinished);
    }

    Q_EMIT dataChanged(pos, pos);
    Q_EMIT requestUpdateView();
}

void FileSortWorker::handleCloseExpand(const QString &key, const QUrl &parent)
{
    if (isCanceled || key != currentKey || UniversalUtils::urlEquals(parent, current))
        return;
    if (!children.contains(parent))
        return;
    removeSubDir(parent);
}

void FileSortWorker::handleSwitchTreeView(const bool isTree)
{
    if (isTree == istree) {
        fmDebug() << "Tree view mode unchanged - current:" << istree;
        return;
    }

    fmInfo() << "Switching view mode from" << (istree ? "tree" : "list") << "to" << (isTree ? "tree" : "list");

    istree = isTree;
    if (istree) {
        fmDebug() << "Switching to tree view mode";
        switchTreeView();
    } else {
        fmDebug() << "Switching to list view";
        switchListView();
    }
}

bool FileSortWorker::handleAddChildren(const QString &key,
                                       const QList<SortInfoPointer> &children,
                                       const QList<FileInfoPointer> &childInfos,
                                       const bool isFirstBatch)
{
    if (currentKey != key || isCanceled)
        return false;
    if (children.isEmpty())
        return true;

    // Clear old data when receiving first batch of items in kPreserve mode
    if (isFirstBatch && !istree) {
        visibleTreeChildren.clear();
        // Clear the existing children data when we're about to insert the first batch
        QWriteLocker lk(&childrenDataLocker);
        childrenDataMap.clear();

        QWriteLocker vlk(&locker);
        visibleChildren.clear();

        this->children.clear();
        depthMap.clear();
    }

    // 获取相对于已有的新增加的文件
    QList<QUrl> newChildren;

    auto parentUrl = makeParentUrl(children.first()->fileUrl());
    // 获取当前的插入的位置
    auto childUrls = visibleTreeChildren.take(parentUrl);
    auto startPos = findStartPos(parentUrl);
    auto posOffset = childUrls.length();
    QHash<QUrl, SortInfoPointer> tmpChildren = this->children.take(parentUrl);
    // 辅助或者fileinfo
    int index = 0;
    int infosSize = childInfos.count();
    // 获取深度
    auto depth = findDepth(parentUrl);
    for (const auto &sortInfo : children) {
        if (tmpChildren.contains(sortInfo->fileUrl()))
            continue;
        tmpChildren.insert(sortInfo->fileUrl(), sortInfo);
        if (checkFilters(sortInfo))
            newChildren.append(sortInfo->fileUrl());
        if (isCanceled)
            return false;
        FileInfoPointer info { nullptr };
        if (infosSize > 0 && index < infosSize)
            info = childInfos.at(index);
        createAndInsertItemData(depth, sortInfo, info);
        index++;
    }

    this->children.insert(parentUrl, tmpChildren);
    childUrls.append(newChildren);
    visibleTreeChildren.insert(parentUrl, childUrls);
    depthMap.remove(depth - 1, parentUrl);
    depthMap.insert(depth - 1, parentUrl);
    if (newChildren.isEmpty())
        return true;

    insertVisibleChildren(startPos + posOffset, newChildren);

    return true;
}

void FileSortWorker::resetFilters(const QDir::Filters filters)
{
    if (isCanceled)
        return;
    if (this->filters == filters)
        return;

    this->filters = filters;
    filterAllFilesOrdered();
}

void FileSortWorker::checkNameFilters(const FileItemDataPointer itemData)
{
    if (!itemData || itemData->data(Global::ItemRoles::kItemFileIsDirRole).toBool() || nameFilters.isEmpty())
        return;

    itemData->setAvailableState(matchesNameFilters(itemData->data(kItemNameRole).toString()));
}

void FileSortWorker::rebuildNameFilterRegExps()
{
    nameFilterRegExps.clear();
    nameFilterRegExps.reserve(nameFilters.size());
    for (const QString &filter : std::as_const(nameFilters)) {
        QRegularExpression re(QRegularExpression::wildcardToRegularExpression(filter),
                              QRegularExpression::CaseInsensitiveOption);
        re.optimize();
        nameFilterRegExps.append(re);
    }
}

bool FileSortWorker::matchesNameFilters(const QString &fileName) const
{
    for (const QRegularExpression &re : nameFilterRegExps) {
        if (re.match(fileName).hasMatch())
            return true;
    }
    return false;
}

void FileSortWorker::filterAllFilesOrdered()
{
    emit requestCursorWait();
    FinallyUtil release([this] {
        emit requestCloseCursor();
    });

    visibleTreeChildren.clear();
    filterAndSortFiles(current, true, false);
}

void FileSortWorker::filterAndSortFiles(const QUrl &dir, const bool fileter, const bool reverse)
{
    if (isCanceled)
        return;
    // 先排深度是0的url
    QList<QUrl> visibleList;
    auto startPos = findStartPos(dir);
    int endPos = -1;
    if (startPos < 0 && !fileter && !reverse && !UniversalUtils::urlEquals(dir, current)) {
        // A stale sort request from a previous root (e.g. an old URL in
        // preserve-load mode) must not splice into the current list.
        return;
    }
    // 找到父目录了
    if (!(fileter || UniversalUtils::urlEquals(dir, current) || reverse)) {
        endPos = findEndPos(dir);
    }
    // 执行过滤
    QList<QUrl> removeDirs;
    if (fileter)
        removeDirs = filterFilesByParent(dir, true);

    // 执行排序
    if (istree)
        visibleList = sortAllTreeFilesByParent(dir, reverse);
    else {
        visibleList = sortTreeFiles(visibleTreeChildren.contains(current) ? visibleTreeChildren[current] : visibleChildren, reverse);
    }

    // 执行界面刷新  设置过滤，当前的目录是当前树的根目录，反序。所有的显示url都要改变
    if (fileter || UniversalUtils::urlEquals(dir, current) || reverse) {
        insertVisibleChildren(startPos, visibleList, InsertOpt::kInsertOptForce);
    } else {
        insertVisibleChildren(startPos, visibleList, InsertOpt::kInsertOptReplace, endPos);
    }

    // 移除所有的children，和itemdata
    if (!removeDirs.isEmpty()) {
        auto removeItemList = removeChildrenByParents(removeDirs);
        if (!removeItemList.isEmpty())
            removeFileItems(removeItemList);
    }
}

void FileSortWorker::resortCurrent(const bool reverse)
{
    if (isCanceled)
        return;

    QList<QUrl> visibleList;

    // 执行排序
    if (istree)
        visibleList = sortAllTreeFilesByParent(current, reverse);
    else {
        visibleList = sortTreeFiles(visibleTreeChildren.contains(current) ? visibleTreeChildren[current] : visibleChildren, reverse);
    }

    resortVisibleChildren(visibleList);
    if (isCurrentGroupingEnabled) {
        applyGrouping(getAllFiles());
    }
    emit requestCloseCursor();
}

QList<QUrl> FileSortWorker::filterFilesByParent(const QUrl &dir, const bool byInfo)
{
    // 先排深度是0的url
    int8_t depth = getDepth(dir);
    depth = depth < 0 ? -1 : depth;

    QList<QUrl> allSubUnShowDir;
    QList<QUrl> depthParentUrls { dir };
    // 执行
    while (!depthParentUrls.isEmpty()) {
        if (isCanceled)
            return {};
        for (const auto &parent : depthParentUrls) {
            if (isCanceled)
                return {};
            if (!UniversalUtils::urlEquals(parent, current) && !UniversalUtils::isParentUrl(parent, dir))
                continue;
            auto sortInfo = children.value(makeParentUrl(parent)).value(parent);
            if (sortInfo && sortInfo->needsCompletion())
                doCompleteFileInfo(sortInfo);
            if (!UniversalUtils::urlEquals(parent, current) && !checkFilters(sortInfo, byInfo)) {
                allSubUnShowDir.append(removeVisibleTreeChildren(parent));
                continue;
            }

            filterTreeDirFiles(parent, byInfo);
        }

        depthParentUrls = depthMap.values(++depth);
    }

    return allSubUnShowDir;
}

void FileSortWorker::filterTreeDirFiles(const QUrl &parent, const bool byInfo)
{
    if (isCanceled)
        return;

    QList<QUrl> filterUrls {};
    for (const auto &sortInfo : children.value(parent)) {
        if (isCanceled)
            return;

        if (sortInfo && sortInfo->needsCompletion())
            doCompleteFileInfo(sortInfo);

        if (checkFilters(sortInfo, byInfo))
            filterUrls.append(sortInfo->fileUrl());
    }

    visibleTreeChildren.remove(parent);
    if (filterUrls.isEmpty()) {
        if (UniversalUtils::urlEquals(parent, current)) {
            doModelChanged(ModelChangeType::kRemoveRows, 0, visibleChildren.count());
            {
                QWriteLocker lk(&locker);
                visibleChildren.clear();
            }
            doModelChanged(ModelChangeType::kRemoveFinished);
        }
        return;
    }

    visibleTreeChildren.insert(parent, filterUrls);
}

bool FileSortWorker::addChild(const SortInfoPointer &sortInfo,
                              const SortScenarios sort)
{
    if (isCanceled || sortInfo.isNull())
        return false;

    auto parentUrl = makeParentUrl(sortInfo->fileUrl());
    auto depth = findDepth(parentUrl);
    if (depth < 0)
        return false;

    if (children.value(parentUrl).contains(sortInfo->fileUrl()))
        return false;

    auto childList = children.take(parentUrl);
    childList.insert(sortInfo->fileUrl(), sortInfo);
    children.insert(parentUrl, childList);
    {
        // 不在此处创建 FileInfo 和触发 updateAttributes()
        // FileInfo 的创建和缩略图生成延迟到视图 paint 时按需触发（FileItemData 懒加载路径）
        createAndInsertItemData(depth, sortInfo, nullptr);
    }

    depthMap.remove(depth - 1, parentUrl);
    depthMap.insert(depth - 1, parentUrl);

    if (!checkFilters(sortInfo, true))
        return false;

    if (isCanceled)
        return false;

    // 平铺索引映射（findStartPos + insertSortList + 根目录 offset 修正 + findRealShowIndex）
    const int showIndex = computeInsertShowIndex(parentUrl, sortInfo->fileUrl(), false);

    if (isCanceled)
        return false;

    doModelChanged(ModelChangeType::kInsertRows, showIndex, 1);
    {
        QWriteLocker lk(&locker);
        insertToList(visibleChildren, showIndex, sortInfo->fileUrl());
    }
    doModelChanged(ModelChangeType::kInsertFinished);

    if (sort == SortScenarios::kSortScenariosWatcherAddFile)
        Q_EMIT selectAndEditFile(sortInfo->fileUrl());

    return true;
}

int FileSortWorker::computeInsertShowIndex(const QUrl &parentUrl, const QUrl &url, bool listContainsUrl)
{
    // 复用 addChild 的平铺索引映射数学：listContainsUrl 为 true 时先从显示子列表摘除自身，
    // 使二分定位（insertSortList）与 offset 修正均运行在"不含自身"的列表空间，rename 原位重排可安全复用
    int showIndex = findStartPos(parentUrl);

    // 插入到每个目录下的显示目录
    auto subVisibleList = visibleTreeChildren.take(parentUrl);
    if (listContainsUrl)
        subVisibleList.removeOne(url);
    auto offset = subVisibleList.length();
    if (orgSortRole != Global::ItemRoles::kItemDisplayRole)
        offset = insertSortList(url, subVisibleList);
    auto subIndex = offset;
    // 根目录下的offset计算不一样
    if (UniversalUtils::urlEquals(parentUrl, current)) {
        if (offset >= subVisibleList.length() || offset == 0) {
            offset = offset >= subVisibleList.length() ? childrenCountInternal() : 0;
        } else {
            auto tmpUrl = offset >= subVisibleList.length() ? QUrl() : subVisibleList.at(offset);
            offset = getChildShowIndexInternal(tmpUrl);
            if (offset < 0)
                offset = childrenCountInternal();
        }
    }

    insertToList(subVisibleList, subIndex, url);
    visibleTreeChildren.insert(parentUrl, subVisibleList);

    // kItemDisplayRole 是不进行排序的
    showIndex += offset;

    // 不为子目录中第一项的情况下，需要判断前面的项是否有展开
    if (subIndex != 0) {
        QUrl preItemUrl = subVisibleList.at(subIndex - 1);
        // 前一项展开的情况下，实际插入的位置应该在所有展开子项之后
        showIndex = findRealShowIndex(preItemUrl);
    }

    return showIndex;
}

bool FileSortWorker::sortInfoUpdateByFileInfo(const FileInfoPointer fileInfo)
{
    if (!fileInfo)
        return false;

    auto url = fileInfo->fileUrl();
    auto parentUrl = makeParentUrl(url);
    if (!children.value(parentUrl).contains(url))
        return false;

    SortInfoPointer sortInfo = children.value(parentUrl).value(url);
    if (!sortInfo)
        return false;

    sortInfo->setUrl(fileInfo->urlOf(UrlInfoType::kUrl));
    sortInfo->setSize(fileInfo->size());
    sortInfo->setFile(fileInfo->isAttributes(OptInfoType::kIsFile));
    sortInfo->setDir(fileInfo->isAttributes(OptInfoType::kIsDir));
    sortInfo->setHide(fileInfo->isAttributes(OptInfoType::kIsHidden));
    sortInfo->setSymlink(fileInfo->isAttributes(OptInfoType::kIsSymLink));
    sortInfo->setReadable(fileInfo->isAttributes(OptInfoType::kIsReadable));
    sortInfo->setWriteable(fileInfo->isAttributes(OptInfoType::kIsWritable));
    sortInfo->setExecutable(fileInfo->isAttributes(OptInfoType::kIsExecutable));
    sortInfo->setLastReadTime(fileInfo->timeOf(TimeInfoType::kLastRead).value<QDateTime>().toSecsSinceEpoch());
    sortInfo->setLastModifiedTime(fileInfo->timeOf(TimeInfoType::kLastModified).value<QDateTime>().toSecsSinceEpoch());
    sortInfo->setCreateTime(fileInfo->timeOf(TimeInfoType::kCreateTime).value<QDateTime>().toSecsSinceEpoch());
    fileInfo->fileMimeType();

    return true;
}

void FileSortWorker::switchTreeView()
{
    // 当前只有一层，只需要展开获取每个目录的展开属性,只有父母这一层
    if (isMixDirAndFile) {
        fmDebug() << "Disabling mixed dir and file sorting for tree view";
        handleResort(sortOrder, orgSortRole, false);
    }
    emit requestUpdateView();
}

void FileSortWorker::switchListView()
{
    // 移除depthMap和visibleTreeChildren
    auto allShowList = visibleTreeChildren.value(current);
    // 保持选中
    Q_EMIT aboutToSwitchToListView(allShowList);

    visibleTreeChildren.clear();
    depthMap.clear();
    depthMap.insert(-1, current);
    auto oldMix = isMixDirAndFile;
    isMixDirAndFile = Application::instance()->appAttribute(Application::kFileAndDirMixedSort).toBool();
    // 排序
    if (isMixDirAndFile != oldMix) {
        allShowList = sortTreeFiles(allShowList);
    } else {
        visibleTreeChildren.insert(current, allShowList);
    }

    // 更新显示项
    insertVisibleChildren(0, allShowList, InsertOpt::kInsertOptForce);
    // 移除children
    auto allShowChildren = children.value(current);
    QList<QUrl> removeChildren;
    for (const auto &url : children.keys()) {
        if (UniversalUtils::urlEquals(url, current))
            continue;
        removeChildren.append(children.value(url).keys());
    }
    children.clear();
    children.insert(current, allShowChildren);
    // 移除fileitem
    QWriteLocker lk(&childrenDataLocker);
    for (const auto &url : removeChildren)
        childrenDataMap.remove(url);

    for (auto itemData : childrenDataMap)
        itemData->setExpanded(false);
}

QList<QUrl> FileSortWorker::sortAllTreeFilesByParent(const QUrl &dir, const bool reverse)
{
    QList<QUrl> visibleList;
    int8_t depth = getDepth(dir);
    if (depth <= -2)
        return {};
    QList<QUrl> depthParentUrls { dir };
    bool bSort = orgSortRole != Global::ItemRoles::kItemDisplayRole;
    // 执行排序
    while (!depthParentUrls.isEmpty()) {
        if (isCanceled)
            return {};
        for (const auto &parent : depthParentUrls) {
            if (isCanceled)
                return {};
            if (!UniversalUtils::urlEquals(dir, parent) && !UniversalUtils::isParentUrl(parent, dir))
                continue;

            QList<QUrl> sortList {};
            if (visibleTreeChildren.isEmpty() && UniversalUtils::urlEquals(parent, current)) {
                sortList = sortTreeFiles(visibleChildren, reverse);
            } else {
                sortList = bSort ? sortTreeFiles(visibleTreeChildren.take(parent), reverse) : visibleTreeChildren.value(parent);
            }

            if (sortList.isEmpty())
                continue;
            auto startPos = findStartPos(visibleList, parent);
            QList<QUrl> tmp;
            tmp.append(visibleList.mid(0, startPos));
            tmp.append(sortList);
            tmp.append(visibleList.mid(startPos));
            visibleList = tmp;
        }
        // 获取下一级的depthParentUrls
        depthParentUrls = depthMap.values(++depth);
    }

    return visibleList;
}

QList<QUrl> FileSortWorker::sortTreeFiles(const QList<QUrl> &children, const bool reverse)
{
    if (isCanceled || children.isEmpty())
        return {};

    QElapsedTimer timer;
    timer.start();

    auto parentUrl = makeParentUrl(children.first());

    // 不排序的情况：kItemDisplayRole 角色不进行排序
    if (orgSortRole == Global::ItemRoles::kItemDisplayRole) {
        visibleTreeChildren.insert(parentUrl, children);
        return {};
    }

    if (children.count() <= 1) {
        visibleTreeChildren.insert(parentUrl, children);
        return children;
    }

    // 更新排序器上下文
    updateSorterContext();

    QList<QUrl> sortList;

    // reverse 为 true 时，传入的 children 已经是之前排序好的数据
    // 直接 reverse 即可，无需重新排序
    if (reverse) {
        sortList = m_sorter.reverse(children);
    } else {
        // 使用 sortKey + 快排
        sortList = m_sorter.sort(children);
    }

    if (sortList.isEmpty())
        return {};

    visibleTreeChildren.insert(parentUrl, sortList);

    fmDebug() << "sortTreeFiles completed in" << timer.elapsed() << "ms, sorted"
              << sortList.count() << "items for" << parentUrl.toString();

    return sortList;
}

QList<QUrl> FileSortWorker::removeChildrenByParents(const QList<QUrl> &dirs)
{
    QList<QUrl> urls;
    for (const auto &dir : dirs) {
        for (const auto &sortInfo : children.value(dir))
            urls << sortInfo->fileUrl();
        children.remove(dir);
        auto item = childData(dir);
        if (item)
            item->setExpanded(false);
    }
    return urls;
}

QList<QUrl> FileSortWorker::removeVisibleTreeChildren(const QUrl &parent)
{
    auto depth = depthMap.key(parent);
    QList<QUrl> depthParentUrls = depthMap.values(depth);
    QList<QUrl> removeUrls {};
    while (!depthParentUrls.isEmpty()) {
        if (isCanceled)
            return {};
        for (const auto &child : depthParentUrls) {
            if (UniversalUtils::urlEquals(child, parent) || UniversalUtils::isParentUrl(child, parent)) {
                if (!removeUrls.contains(child))
                    removeUrls.append(child);
                visibleTreeChildren.remove(child);
                depthMap.remove(depth, child);
            }
        }

        // 获取下一级的depthParentUrls
        depthParentUrls = depthMap.values(++depth);
    }
    return removeUrls;
}

void FileSortWorker::removeSubDir(const QUrl &dir)
{
    auto startPos = findStartPos(dir);
    auto endPos = findEndPos(dir);

    // 移除可显示的所有的url
    auto removeDir = removeVisibleTreeChildren(dir);
    // 移除界面所有显示的url
    removeVisibleChildren(startPos, endPos == -1 ? childrenCountInternal() - startPos : endPos - startPos);
    // 移除itemdata
    if (removeDir.isEmpty())
        return;
    auto removeList = removeChildrenByParents(removeDir);
    if (removeList.isEmpty())
        return;
    removeFileItems(removeList);
}

void FileSortWorker::removeFileItems(const QList<QUrl> &urls)
{
    QWriteLocker lk(&childrenDataLocker);
    for (const auto &url : urls)
        childrenDataMap.remove(url);
}

int8_t FileSortWorker::findDepth(const QUrl &parent)
{
    if (UniversalUtils::urlEquals(parent, current))
        return 0;
    auto parentItem = childData(parent);
    if (parentItem.isNull())
        return -1;
    return parentItem->data(Global::ItemRoles::kItemTreeViewDepthRole).value<int8_t>() + 1;
}

int FileSortWorker::findEndPos(const QUrl &dir)
{
    if (UniversalUtils::urlEquals(dir, current))
        return childrenCountInternal();

    const auto &parentUrl = makeParentUrl(dir);
    auto index = visibleTreeChildren.value(parentUrl).indexOf(dir);
    if (index < 0)
        return -1;

    if (index == visibleTreeChildren.value(parentUrl).length() - 1)
        return findEndPos(makeParentUrl(dir));

    return getChildShowIndexInternal(visibleTreeChildren.value(parentUrl).at(index + 1));
}

int FileSortWorker::findStartPos(const QUrl &parent)
{
    if (UniversalUtils::urlEquals(parent, current))
        return 0;
    auto pos = getChildShowIndexInternal(parent);
    // 在父目录的后面一个位置插入
    return pos < 0 ? pos : pos + 1;
}

int FileSortWorker::findStartPos(const QList<QUrl> &list, const QUrl &parent)
{
    if (UniversalUtils::urlEquals(parent, current))
        return 0;
    auto pos = list.indexOf(parent);
    // 在父目录的后面一个位置插入
    return pos < 0 ? pos : pos + 1;
}

void FileSortWorker::resortVisibleChildren(const QList<QUrl> &fileUrls)
{
    if (isCanceled)
        return;

    int count = setVisibleChildren(0, fileUrls, InsertOpt::kInsertOptForce, -1);
    if (count > 0)
        Q_EMIT dataChanged(0, count - 1);
}

void FileSortWorker::insertVisibleChildren(const int startPos, const QList<QUrl> &filterUrls,
                                           const InsertOpt opt, const int endPos)
{
    if (isCanceled)
        return;

    doModelChanged(ModelChangeType::kInsertRows, startPos, filterUrls.length());
    setVisibleChildren(startPos, filterUrls, opt, endPos);
    doModelChanged(ModelChangeType::kInsertFinished);
}

void FileSortWorker::removeVisibleChildren(const int startPos, const int size)
{
    if (isCanceled || size <= 0)
        return;
    doModelChanged(ModelChangeType::kRemoveRows, startPos, size);
    {
        auto tmp = getChildrenUrls();
        QList<QUrl> visibleList;
        visibleList.append(tmp.mid(0, startPos));
        visibleList.append(tmp.mid(startPos + size));
        if (isCanceled)
            return;

        QWriteLocker lk(&locker);
        visibleChildren = visibleList;
    }

    doModelChanged(ModelChangeType::kRemoveFinished, 0, 0);
}

void FileSortWorker::createAndInsertItemData(const int8_t depth, const SortInfoPointer child, const FileInfoPointer info)
{
    // 设置
    FileItemDataPointer item { nullptr };
    if (info.isNull()) {
        item.reset(new FileItemData(child, rootdata.data()));
    } else {
        item.reset(new FileItemData(child->fileUrl(), info, rootdata.data()));
        item->setSortFileInfo(child);
    }

    item->setDepth(depth);

    QWriteLocker lk(&childrenDataLocker);
    childrenDataMap.insert(child->fileUrl(), item);
}

int FileSortWorker::insertSortList(const QUrl &needNode, const QList<QUrl> &list)
{
    if (list.isEmpty())
        return 0;

    if (isCanceled)
        return 0;

    // 更新排序器上下文
    updateSorterContext();

    // 使用 FileViewSorter 的二分查找定位
    return m_sorter.findInsertPosition(needNode, list);
}

bool FileSortWorker::checkFilters(const SortInfoPointer &sortInfo, const bool byInfo)
{
    if (sortInfo.isNull())
        return true;

    auto item = childData(sortInfo->fileUrl());
    if (item && !nameFilters.isEmpty() && !sortInfo->isDir())
        item->setAvailableState(matchesNameFilters(item->data(kItemNameRole).toString()));

    if (filters == QDir::NoFilter)
        return true;

    const bool isDir = sortInfo->isDir();

    // dir filter
    const bool readable = sortInfo->isReadable();
    const bool writable = sortInfo->isWriteable();
    const bool executable = sortInfo->isExecutable();

    auto checkRWE = [&]() -> bool {
        if ((filters & QDir::Readable) == QDir::Readable) {
            if (!readable)
                return false;
        }
        if ((filters & QDir::Writable) == QDir::Writable) {
            if (!writable)
                return false;
        }
        if ((filters & QDir::Executable) == QDir::Executable) {
            if (!executable)
                return false;
        }
        return true;
    };

    if ((filters & QDir::AllEntries) == QDir::AllEntries
        || ((filters & QDir::Dirs) && (filters & QDir::Files))) {
        // 判断读写执行
        if (!checkRWE())
            return false;
    } else if ((filters & QDir::Dirs) == QDir::Dirs) {
        if (!isDir) {
            return false;
        } else {
            // 判断读写执行
            if (!checkRWE())
                return false;
        }
    } else if ((filters & QDir::Files) == QDir::Files) {
        const bool isFile = sortInfo->isFile();
        if (!isFile) {
            return false;
        } else {
            // 判断读写执行
            if (!checkRWE())
                return false;
        }
    }

    if ((filters & QDir::NoSymLinks) == QDir::NoSymLinks) {
        const bool isSymlinks = sortInfo->isSymLink();
        if (isSymlinks)
            return false;
    }

    const bool showHidden = (filters & QDir::Hidden) == QDir::Hidden;
    if (!showHidden) {   // hide files
        bool isHidden = sortInfo->isHide();
        // /mount-point/root, /mount-point/lost+found of LOCAL disk should be treat as hidden file.
        if (isHidden || isDefaultHiddenFile(sortInfo->fileUrl()))
            return false;
    }

    if (filterCallback)
        return filterCallback(sortInfo.data(), filterData);

    return true;
}

bool FileSortWorker::isDefaultHiddenFile(const QUrl &fileUrl)
{
    return FileUtils::isDefaultHiddenFile(fileUrl);
}

QUrl FileSortWorker::makeParentUrl(const QUrl &url)
{
    if (!currentSupportTreeView || !istree)
        return current;

    auto parent = url.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
    if (UniversalUtils::urlEquals(current, parent) || UniversalUtils::isParentUrl(parent, current)
        || !childData(parent).isNull())
        return parent;

    return current;
}

int8_t FileSortWorker::getDepth(const QUrl &url)
{
    for (const auto &key : depthMap.keys()) {
        for (const auto &value : depthMap.values(key)) {
            if (UniversalUtils::urlEquals(url, value))
                return key;
        }
    }
    return -2;
}

int FileSortWorker::findRealShowIndex(const QUrl &preItemUrl)
{
    const FileItemDataPointer &preItemPtr = childrenDataMap.value(preItemUrl, nullptr);
    if (!preItemPtr || !preItemPtr->data(Global::ItemRoles::kItemTreeViewExpandedRole).toBool())
        return indexOfVisibleChild(preItemUrl) + 1;

    QList<QUrl> preSubItemList = visibleTreeChildren.value(preItemUrl, {});
    if (preSubItemList.isEmpty())
        return indexOfVisibleChild(preItemUrl) + 1;

    const QUrl &subPreItemUrl = preSubItemList.last();
    return findRealShowIndex(subPreItemUrl);
}

int FileSortWorker::indexOfVisibleChild(const QUrl &itemUrl)
{
    QReadLocker lk(&locker);
    return visibleChildren.indexOf(itemUrl);
}

int FileSortWorker::setVisibleChildren(const int startPos, const QList<QUrl> &filterUrls, const FileSortWorker::InsertOpt opt, const int endPos)
{
    QList<QUrl> visibleList;
    if (opt == InsertOpt::kInsertOptForce) {
        visibleList = filterUrls;
    } else {
        auto tmp = getChildrenUrls();
        visibleList.append(tmp.mid(0, startPos));
        visibleList.append(filterUrls);
        if (opt == InsertOpt::kInsertOptReplace) {
            visibleList.append(tmp.mid(endPos != -1 ? endPos : startPos + filterUrls.length()));
        } else if (opt == InsertOpt::kInsertOptAppend) {
            visibleList.append(tmp.mid(startPos));
        }
    }

    if (isCanceled)
        return -1;

    QWriteLocker lk(&locker);
    visibleChildren = visibleList;

    return visibleList.length();
}

bool FileSortWorker::checkAndUpdateFileInfoUpdate()
{
    if (sortRole != DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault || !mimeSorting)
        return true;

    QList<FileItemDataPointer> items;
    {
        QReadLocker lk(&childrenDataLocker);
        items = childrenDataMap.values();
    }

    for (auto item : items) {
        if (!mimeSorting) {
            waitUpdatedFiles.clear();
            if (isCanceled)
                emit requestCloseCursor();
            return !isCanceled;
        }
        auto info = item->fileInfo();
        if (info.isNull() || !info->extendAttributes(ExtInfoType::kFileNeedTransInfo).toBool())
            continue;
        if (!info->extendAttributes(ExtInfoType::kFileLocalDevice).toBool())
            waitUpdatedFiles.insert(info->fileUrl());
        item->data(Global::ItemRoles::kItemUpdateAndTransFileInfoRole);
    }

    if (!waitUpdatedFiles.isEmpty())
        return false;

    return true;
}

void FileSortWorker::checkAndSortBytMimeType(const QUrl &url)
{
    Q_ASSERT(QThread::currentThread() != qApp->thread());
    if (!mimeSorting || isCanceled)
        return;
    if (waitUpdatedFiles.contains(url))
        waitUpdatedFiles.remove(url);

    if (waitUpdatedFiles.count() <= 0) {
        mimeSorting = false;
        emit requestSortByMimeType();
    }
}

void FileSortWorker::doCompleteFileInfo(SortInfoPointer sortInfo)
{
    if (!sortInfo || sortInfo->isInfoCompleted())
        return;

    QUrl url = sortInfo->fileUrl();

    if (!url.isLocalFile())
        return;

    struct statx statBuffer;
    const QString filePath = url.path();

    if (::statx(AT_FDCWD, filePath.toUtf8().constData(), AT_NO_AUTOMOUNT,
                STATX_BASIC_STATS | STATX_BTIME, &statBuffer) != 0)
        return;

    // 一次性设置所有从 statx 获取的信息

    // 基础信息
    sortInfo->setSize(statBuffer.stx_size);
    sortInfo->setFile(S_ISREG(statBuffer.stx_mode));
    sortInfo->setDir(S_ISDIR(statBuffer.stx_mode));
    sortInfo->setSymlink(S_ISLNK(statBuffer.stx_mode));

    // 隐藏文件检查
    QString fileName = url.fileName();
    sortInfo->setHide(fileName.startsWith('.'));

    // 权限信息
    sortInfo->setReadable(statBuffer.stx_mode & S_IRUSR);
    sortInfo->setWriteable(statBuffer.stx_mode & S_IWUSR);
    sortInfo->setExecutable(statBuffer.stx_mode & S_IXUSR);

    // 时间信息
    // 创建时间使用 birth time（statx STATX_BTIME），与 FileInfo / localdiriterator 语义一致；
    // 文件系统不支持 btime 时为 0（与 localdiriterator 一致），不回退 st_ctime
    sortInfo->setLastReadTime(statBuffer.stx_atime.tv_sec);
    sortInfo->setLastModifiedTime(statBuffer.stx_mtime.tv_sec);
    sortInfo->setCreateTime((statBuffer.stx_mask & STATX_BTIME)
                                    ? qint64(statBuffer.stx_btime.tv_sec)
                                    : 0);

    // 标记所有信息已完成
    sortInfo->setInfoCompleted(true);
}

QList<FileItemDataPointer> FileSortWorker::getAllFiles() const
{
    QList<FileItemDataPointer> allFiles;

    QReadLocker lk(&childrenDataLocker);
    QReadLocker vlk(&locker);

    // 在 TeeView 下使用 visibleChildren 将导致子目录的文件也被分组
    const QList<QUrl> &children =
            visibleTreeChildren.contains(current)
            ? visibleTreeChildren[current]
            : visibleChildren;

    for (const QUrl &url : children) {
        if (childrenDataMap.contains(url)) {
            const FileItemDataPointer &fileData = childrenDataMap.value(url);
            if (fileData) {
                allFiles.append(fileData);
            }
        }
    }

    fmDebug() << "FileSortWorker: Retrieved" << allFiles.size() << "files for grouping";
    return allFiles;
}

void FileSortWorker::applyGrouping(const QList<FileItemDataPointer> &files)
{
    Q_ASSERT(currentStrategy);
    Q_ASSERT(groupingEngine);

    if (files.isEmpty() || isCanceled)
        return;

    emit requestCursorWait();
    FinallyUtil release([this] {
        emit requestCloseCursor();
    });

    // Perform grouping using GroupingEngine
    groupingEngine->setGroupOrder(groupOrder);
    groupingEngine->setVisibleTreeChildren(&visibleTreeChildren);
    groupingEngine->setChildrenDataMap(&childrenDataMap);
    groupingEngine->setVisibleChildren(&visibleChildren);

    const auto &result = groupingEngine->groupFiles(files, currentStrategy);
    if (!result.success) {
        fmCritical() << "FileSortWorker: Grouping failed:" << result.errorMessage;
        return;
    }

    // Generate model data with current expansion states
    const auto &data = groupingEngine->generateModelData(result, groupExpansionStates, groupedModelData.truncationStates, currentStrategy);
    doModelChanged(ModelChangeType::kInsertGroupRows, 0, data.getItemCount());
    groupedModelData = data;
    doModelChanged(ModelChangeType::kInsertGroupFinished);
}

void FileSortWorker::clearGroupedData()
{
    doModelChanged(ModelChangeType::kRemoveGroupRows, 0, groupedModelData.getItemCount());
    groupedModelData.clear();
    doModelChanged(ModelChangeType::kRemoveGroupFinished);
}

int FileSortWorker::childrenCountInternal()
{
    QReadLocker lk(&locker);
    return visibleChildren.count();
}

int FileSortWorker::getChildShowIndexInternal(const QUrl &url)
{
    QReadLocker lk(&locker);
    return visibleChildren.indexOf(url);
}

void FileSortWorker::doModelChanged(const ModelChangeType type, int index, int count)
{
    if (currentIsGroupingMode()) {
        switch (type) {
        // 收到普通插入/删除事件，但需要按分组逻辑处理
        case ModelChangeType::kInsertRows:
            handleAboutToInsertFilesToGroup(index, count);
            break;
        case ModelChangeType::kRemoveRows:
            handleAboutToRemoveFilesFromGroup(index, count);
            break;
        // 插入/删除完成事件，在分组模式下触发通用的变更处理
        case ModelChangeType::kInsertFinished:
        case ModelChangeType::kRemoveFinished:
            handleGroupingChanged();
            break;
        // 直接转发专门用于分组视图的事件
        case ModelChangeType::kInsertGroupRows:
            Q_EMIT insertGroupRows(index, count);
            break;
        case ModelChangeType::kInsertGroupFinished:
            Q_EMIT insertGroupFinish();
            break;
        case ModelChangeType::kRemoveGroupRows:
            Q_EMIT removeGroupRows(index, count);
            break;
        case ModelChangeType::kRemoveGroupFinished:
            Q_EMIT removeGroupFinish();
            break;

        default:
            break;
        }
    } else {
        // 在非分组模式下，我们只关心“普通”事件，忽略所有“Group”事件
        switch (type) {
        case ModelChangeType::kInsertRows:
            Q_EMIT insertRows(index, count);
            break;
        case ModelChangeType::kInsertFinished:
            Q_EMIT insertFinish();
            break;
        case ModelChangeType::kRemoveRows:
            Q_EMIT removeRows(index, count);
            break;
        case ModelChangeType::kRemoveFinished:
            Q_EMIT removeFinish();
            break;
        default:
            break;
        }
    }
}

void FileSortWorker::updateSorterContext()
{
    FileViewSorter::SortContext ctx;
    ctx.rootUrl = current;
    ctx.isMixDirAndFile = isMixDirAndFile;
    ctx.order = sortOrder;
    ctx.role = FileViewSorter::toItemRole(orgSortRole);
    ctx.getDataCallback = [this](const QUrl &url) -> FileItemDataPointer {
        return this->childData(url);
    };

    // 判断是否在主目录下（XDG 目录转译需要）
    const QString &currentPath = QDir::cleanPath(current.toLocalFile());
    ctx.isUnderHomeDir = (dfmbase::FileUtils::bindPathTransform(currentPath, false)
                          == QStandardPaths::writableLocation(QStandardPaths::HomeLocation));

    // 判断是否在 desktop 文件目录（用户桌面 + XDG applications 目录）
    const QString &desktopPath = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    const QStringList &appsPaths = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    ctx.checkDesktopFile = (currentPath == desktopPath || appsPaths.contains(currentPath));

    m_sorter.setContext(ctx);
}
