// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef FILESORTWORKER_H
#define FILESORTWORKER_H

#include "dfmplugin_workspace_global.h"
#include "models/fileitemdata.h"
#include "groups/groupingengine.h"
#include "groups/groupedmodeldata.h"
#include "utils/fileviewsorter.h"

#include <dfm-base/interfaces/abstractgroupstrategy.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/interfaces/fileinfo.h>
#include <dfm-base/interfaces/abstractdiriterator.h>
#include <dfm-base/base/application/application.h>

#include <dfm-io/denumerator.h>

#include <QObject>
#include <QDirIterator>
#include <QReadWriteLock>
#include <QRegularExpression>
#include <QMultiMap>

using namespace dfmbase;
namespace dfmplugin_workspace {
class FileSortWorker : public QObject
{
    Q_OBJECT

    enum class SortOpt : uint8_t {
        kSortOptNone = 0,
        kSortOptOnlyOrderChanged = 1,
        kSortOptOtherChanged = 2,
    };

    enum class GroupingOpt : uint8_t {
        kGroupingOptNone = 0,
        kGroupingOptOnlyOrderChanged = 1,
        kGroupingOptOtherChanged = 2,
    };

    enum class InsertOpt : uint8_t {
        kInsertOptAppend = 0,
        kInsertOptReplace = 1,
        kInsertOptForce = 2,
    };

    enum class SortScenarios : uint8_t {
        kSortScenariosIteratorAddFile = 1,   // Iterator adding new files for sorting
        kSortScenariosIteratorExistingFile = 2,   // Iterator handling existing files in display model
        kSortScenariosNormal = 3,   // Normal display completion scenario
        kSortScenariosWatcherAddFile = 4,   // File watcher detected file addition (including rename)
        kSortScenariosWatcherOther = 5,   // Other file watcher scenarios
    };

    enum class ModelChangeType {
        // normal
        kInsertRows,
        kInsertFinished,
        kRemoveRows,
        kRemoveFinished,
        // group
        kInsertGroupRows,
        kInsertGroupFinished,
        kRemoveGroupRows,
        kRemoveGroupFinished
    };

public:
    explicit FileSortWorker(const QUrl &url,
                            const QString &key,
                            FileViewFilterCallback callfun = nullptr,
                            const QStringList &nameFilters = QStringList(),
                            const QDir::Filters filters = QDir::NoFilter,
                            QObject *parent = nullptr);
    ~FileSortWorker();
    SortOpt setSortArguments(const Qt::SortOrder order, const dfmbase::Global::ItemRoles sortRole,
                             const bool isMixDirAndFile);
    GroupingOpt setGroupArguments(const Qt::SortOrder order, const QString &strategy,
                                  const QVariantHash &expandStates);

    int childrenCount();
    int getFileItemCount();
    int getGroupItemCount();
    QVariant groupHeaderData(const int index, const int role);
    FileItemDataPointer childData(const int index);
    FileItemDataPointer childData(const QUrl &url);
    void setRootData(const FileItemDataPointer data);
    FileItemDataPointer rootData() const;
    void setCurrentUrl(const QUrl &url);
    void cancel();
    int getChildShowIndex(const QUrl &url);
    QList<QUrl> getChildrenUrls();

    DFMGLOBAL_NAMESPACE::ItemRoles getSortRole() const;
    Qt::SortOrder getSortOrder() const;
    QString getGroupStrategyName() const;
    Qt::SortOrder getGroupOrder() const;

    // 只有在没有启动sort线程时才能调用，线程启动成功了，发送信号处理
    void setTreeView(const bool isTree);
    bool currentIsGroupingMode() const;

signals:
    // NOTE: 添加以下 Group 重复信号的原因是为了防止死循环
    void insertGroupRows(int first, int count);
    void insertGroupFinish();
    void removeGroupRows(int first, int count);
    void removeGroupFinish();
    void insertRows(int first, int count);
    void insertFinish();
    void removeRows(int first, int count);
    void removeFinish();

    void requestFetchMore();
    void selectAndEditFile(const QUrl &url);
    void dataChanged(int first, int last);

    // 原位行平移（rename 不改变行数场景）：first 起的 count 行移动到 destinationChild（移动前坐标系），
    // model 侧以 beginMoveRows/endMoveRows 原子处理，持久索引（选区/currentIndex）由框架重映射
    void moveRows(int first, int count, int destinationChild);

    void requestSetIdel(int visiableCount, int totalCount);
    void updateRow(int row);

    void requestUpdateView();
    void requestCursorWait();
    void requestCloseCursor();

    // Grouping-related signals
    void groupDataChanged();
    void groupingFinished();   // 分组操作完成信号
    void groupExpansionChanged(const QString &strategy, const QString &key, bool state);

    // Note that the slot functions here are executed in asynchronous threads,
    // so the link can only be Qt:: QueuedConnection,
    // which cannot be directly called elsewhere, but can only be triggered by signals
signals:
    void requestSortByMimeType();
    void aboutToSwitchToListView(const QList<QUrl> &allShowList);

public slots:
    // Receive all local files of iteration of iterator thread, perform filtering and sorting
    void handleIteratorLocalChildren(const QString &key,
                                     const QList<SortInfoPointer> children,
                                     const DFMIO::DEnumerator::SortRoleCompareFlag sortRole,
                                     const Qt::SortOrder sortOrder,
                                     const bool isMixDirAndFile,
                                     bool isFirstBatch = false);
    void handleIteratorChildren(const QString &key, const QList<SortInfoPointer> children, const QList<FileInfoPointer> infos, bool isFirstBatch = false);
    void handleIteratorChildrenUpdate(const QString &key, const QList<SortInfoPointer> children, bool isFirstBatch = false);
    void handleTraversalFinish(const QString &key, bool noDataProduced = false);
    void handleSortDir(const QString &key, const QUrl &parent);

    void handleFilters(QDir::Filters filters);
    void HandleNameFilters(const QStringList &filters);
    void handleFilterData(const QVariant &data);
    void handleFilterCallFunc(FileViewFilterCallback callback);

    void onToggleHiddenFiles();
    void onShowHiddenFileChanged(bool isShow);

    void handleWatcherAddChildren(const QList<SortInfoPointer> &children);
    void handleWatcherRemoveChildren(const QList<SortInfoPointer> &children);
    bool handleWatcherUpdateFile(const SortInfoPointer child);
    void handleWatcherUpdateFiles(const QList<SortInfoPointer> &children);
    void handleWatcherUpdateHideFile(const QUrl &hidUrl);

    // 同目录 rename 配对事件（RootInfo::watcherRenameFile 转发，Queued）：
    // 模型原位 rekey + 按视图模式收尾（非分组平铺重排 / 分组组内重排或跨组搬迁），
    // 结构性受限场景（展开目录、组头增减、跨父目录等）内部走 legacy remove+add
    void handleWatcherRenameChildren(const QUrl &oldUrl, const QUrl &newUrl);

    void handleResort(const Qt::SortOrder order, const Global::ItemRoles sortRole, const bool isMixDirAndFile);
    void handleReGrouping(const Qt::SortOrder order, const QString &strategy, const QVariantHash &expansionStates);
    void onAppAttributeChanged(Application::ApplicationAttribute aa, const QVariant &value);

    bool handleUpdateFile(const QUrl &url);
    void handleUpdateFiles(const QList<QUrl> &urls);

    void handleRefresh();
    void handleClearThumbnail();
    void handleFileInfoUpdated(const QUrl &url, const QString &infoPtr, const bool isLinkOrg);
    void handleUpdateRefreshFiles();
    void handleSortByMimeType();

    void handleAboutToInsertFilesToGroup(int pos, int count);
    void handleAboutToRemoveFilesFromGroup(int pos, int count);

    // treeview solts
public slots:
    void handleToggleGroupExpansion(const QString &key, const QString &groupKey);
    void handleToggleGroupTruncation(const QString &key, const QString &groupKey);
    void handleCloseExpand(const QString &key, const QUrl &parent);
    // 如果不是tree视图，切换到tree视图，就去执行处理dir是否可以展开属性设置
    // 如果是tree视图，切换到普通试图，去掉所有子目录，去掉所有的是否可以展开属性
    void handleSwitchTreeView(const bool isTree);

private:
    bool handleAddChildren(const QString &key,
                           const QList<SortInfoPointer> &children,
                           const QList<FileInfoPointer> &childInfos,
                           const bool isFirstBatch = false);
    void resetFilters(const QDir::Filters filters = QDir::NoFilter);
    void checkNameFilters(const FileItemDataPointer itemData);
    void rebuildNameFilterRegExps();
    bool matchesNameFilters(const QString &fileName) const;
    void filterAllFilesOrdered();
    void filterAndSortFiles(const QUrl &dir, const bool fileter = false,
                            const bool reverse = false);
    void resortCurrent(const bool reverse);
    QList<QUrl> filterFilesByParent(const QUrl &dir, const bool byInfo = false);
    void filterTreeDirFiles(const QUrl &parent, const bool byInfo = false);

    bool addChild(const SortInfoPointer &sortInfo,
                  const SortScenarios sort);
    bool sortInfoUpdateByFileInfo(const FileInfoPointer fileInfo);

    // addChild 的平铺索引映射数学（findStartPos + insertSortList + 根目录 offset 修正 + findRealShowIndex）。
    // listContainsUrl 为 true 时表示 url 已存在于 parentUrl 的显示子列表中，先摘除再按新增定位，
    // 供 rename 原位重排复用，避免两套 off-by-one
    int computeInsertShowIndex(const QUrl &parentUrl, const QUrl &url, bool listContainsUrl);

    // rename 兜底：等价 legacy remove(old) + add(new)
    void fallbackRenameChildren(const QUrl &oldUrl, const QUrl &newUrl);
    // rename 收尾：非分组（普通/树形）平铺重排
    void finalizeRenameInFlat(const QUrl &parentUrl, const QUrl &oldUrl, const QUrl &newUrl, int oldIdx);
    // rename 收尾：分组模式组内重排 / 跨组搬迁（行号一律为含组头的模型行）
    void finalizeRenameInGroup(const QUrl &oldUrl, const QUrl &newUrl,
                               const QString &oldKey, const QString &newKey,
                               const FileItemDataPointer &newItem);
    // finalizeRenameInGroup 公共子步骤：按当前排序角色在组内二分定位插入（kItemDisplayRole 用 fallbackPos）
    void insertIntoGroupSorted(FileGroupData *group, const FileItemDataPointer &item, int fallbackPos);
    // rename 分组守卫：组键计算 + 组头增减/折叠/截断判定，通过时输出新旧组键（rekey 前调用，fallback 需旧状态完整）
    bool groupingGuardAllows(const QUrl &oldUrl, const QUrl &newUrl, const QUrl &parentUrl,
                             const FileInfoPointer &newInfo, const SortInfoPointer &sortInfo,
                             QString &oldGroupKey, QString &newGroupKey);
    // rename 原位 rekey：children/childrenDataMap 换键 + SortInfo 原位更新 + 树形 depthMap 同步，返回新 FileItemData
    FileItemDataPointer rekeyForRename(const QUrl &oldUrl, const QUrl &newUrl, const QUrl &parentUrl,
                                       const SortInfoPointer &sortInfo, const FileInfoPointer &newInfo,
                                       int8_t depth);
    // rename 可见性分派：过滤出局→remove；隐藏→可见→add；均可见→原位收尾（finalizeRenameInFlat/InGroup）
    void dispatchRenameVisibility(const QUrl &oldUrl, const QUrl &newUrl, const QUrl &parentUrl,
                                  const SortInfoPointer &sortInfo, const FileItemDataPointer &newItem,
                                  const QString &oldGroupKey, const QString &newGroupKey);

    void switchTreeView();
    void switchListView();
    QList<QUrl> sortAllTreeFilesByParent(const QUrl &dir, const bool reverse = false);
    QList<QUrl> sortTreeFiles(const QList<QUrl> &children, const bool reverse = false);
    QList<QUrl> removeChildrenByParents(const QList<QUrl> &dirs);
    QList<QUrl> removeVisibleTreeChildren(const QUrl &parent);
    void removeSubDir(const QUrl &dir);
    void removeFileItems(const QList<QUrl> &urls);
    int8_t findDepth(const QUrl &parent);
    int findEndPos(const QUrl &dir);
    int findStartPos(const QUrl &parent);
    int findStartPos(const QList<QUrl> &list, const QUrl &parent);

    void resortVisibleChildren(const QList<QUrl> &fileUrls);
    void insertVisibleChildren(const int startPos, const QList<QUrl> &filterUrls,
                               const InsertOpt opt = InsertOpt::kInsertOptAppend, const int endPos = -1);
    void removeVisibleChildren(const int startPos, const int size);
    void createAndInsertItemData(const int8_t depth, const SortInfoPointer child, const FileInfoPointer info);

    int insertSortList(const QUrl &needNode, const QList<QUrl> &list);
    bool checkFilters(const SortInfoPointer &sortInfo, const bool byInfo = false);
    bool isDefaultHiddenFile(const QUrl &fileUrl);
    QUrl makeParentUrl(const QUrl &url);
    int8_t getDepth(const QUrl &url);
    int findRealShowIndex(const QUrl &preItemUrl);
    int indexOfVisibleChild(const QUrl &itemUrl);
    int setVisibleChildren(const int startPos, const QList<QUrl> &filterUrls,
                           const InsertOpt opt = InsertOpt::kInsertOptAppend, const int endPos = -1);
    bool checkAndUpdateFileInfoUpdate();
    void checkAndSortBytMimeType(const QUrl &url);
    void doCompleteFileInfo(SortInfoPointer sortInfo);

    // 更新排序器上下文
    void updateSorterContext();

    // Grouping-related private methods
    QList<FileItemDataPointer> getAllFiles() const;
    void applyGrouping(const QList<FileItemDataPointer> &files);
    void clearGroupedData();

    // Grouping update handlers
    void handleGroupingInsert();
    void handleGroupingRemove();
    void handleGroupingUpdate();
    void handleGroupingChanged();

    int childrenCountInternal();
    int getChildShowIndexInternal(const QUrl &url);
    void doModelChanged(const ModelChangeType type, int index = 0, int count = 0);

private:
    QUrl current;
    QStringList nameFilters {};
    // Compiled once per nameFilters change; matching used to recompile a
    // regular expression for every file and every pattern.
    QList<QRegularExpression> nameFilterRegExps {};
    QDir::Filters filters { QDir::NoFilter };
    QHash<QUrl, QHash<QUrl, SortInfoPointer>> children {};
    mutable QReadWriteLock childrenDataLocker;
    QHash<QUrl, FileItemDataPointer> childrenDataMap {};
    QList<QUrl> visibleChildren {};
    mutable QReadWriteLock locker;
    FileViewFilterCallback filterCallback { nullptr };
    QVariant filterData;
    FileItemDataPointer rootdata { nullptr };
    QString currentKey;
    Global::ItemRoles orgSortRole { Global::ItemRoles::kItemDisplayRole };
    Qt::SortOrder sortOrder { Qt::AscendingOrder };
    DFMIO::DEnumerator::SortRoleCompareFlag sortRole { DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault };

    // New grouping-related members
    Qt::SortOrder groupOrder { Qt::AscendingOrder };
    std::unique_ptr<GroupingEngine> groupingEngine;
    AbstractGroupStrategy *currentStrategy { nullptr };
    GroupedModelData groupedModelData;
    std::atomic_bool isCurrentGroupingEnabled { false };
    QHash<QString, bool> groupExpansionStates;

    std::atomic_bool isCanceled { false };
    bool isMixDirAndFile { false };
    QHash<QUrl, QList<QUrl>> visibleTreeChildren {};
    QMultiMap<int8_t, QUrl> depthMap;
    std::atomic_bool istree { false };
    std::atomic_bool currentSupportTreeView { false };
    QList<QUrl> fileInfoRefresh;
    QTimer *updateRefresh { nullptr };
    std::atomic_bool mimeSorting { false };
    QSet<QUrl> waitUpdatedFiles;

    // 高性能排序器
    FileViewSorter m_sorter;
};

}

#endif   // FILESORTWORKER_H
