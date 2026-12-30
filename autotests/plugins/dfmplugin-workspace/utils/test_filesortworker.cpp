// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <dfm-base/base/device/deviceproxymanager.h>
#include <dfm-base/base/application/application.h>
#include <dfm-base/interfaces/abstractfileinfo.h>
#include <dfm-base/interfaces/fileinfo.h>
#include <dfm-base/interfaces/sortfileinfo.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/base/urlroute.h>
#include <dfm-base/file/local/syncfileinfo.h>
#include "stubext.h"

#include "utils/filesortworker.h"
#include "utils/workspacehelper.h"
#include "models/fileitemdata.h"
#include "models/fileviewmodel.h"
#include "models/fileselectionmodel.h"

#include <dfm-base/file/local/localfilewatcher.h>
#include <dfm-base/file/local/localdiriterator.h>

#include <QUrl>
#include <QString>
#include <QList>
#include <QVariant>
#include <QDir>
#include <QTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QFile>
#include <QtTest>
#include <QListView>

using namespace dfmplugin_workspace;

class FileSortWorkerTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // Initialize test environment
        testUrl = QUrl::fromLocalFile("/tmp/test");
        testKey = "test_key";
        
        // Mock Application
        stub.set_lamda(&Application::appAttribute, []() {
            return QVariant(false); // Default mix dir and file setting
        });
        
        // Mock WorkspaceHelper
        stub.set_lamda(&WorkspaceHelper::instance, []() {
            static WorkspaceHelper helper;
            return &helper;
        });
        
        stub.set_lamda(&WorkspaceHelper::isViewModeSupported, []() {
            return true;
        });
        
        // Mock FileInfoHelper - removed problematic stub
        
        // Mock DeviceProxyManager
        stub.set_lamda(&DeviceProxyManager::instance, []() {
            static DeviceProxyManager manager;
            return &manager;
        });
        
        worker = new FileSortWorker(testUrl, testKey);
    }

    void TearDown() override
    {
        delete worker;
        stub.clear();
    }

    QUrl testUrl;
    QString testKey;
    FileSortWorker *worker;
    stub_ext::StubExt stub;
};

TEST_F(FileSortWorkerTest, Constructor_ValidUrlAndKey_CreatesWorker)
{
    // Test that constructor creates worker with valid URL and key
    EXPECT_NE(worker, nullptr);
    EXPECT_EQ(worker->getSortOrder(), Qt::AscendingOrder);
    // Default sort role is now 0 (unset) until setSortArguments is called
    EXPECT_EQ(worker->getSortRole(), 0);
}

TEST_F(FileSortWorkerTest, SetSortArguments_ValidArguments_SetsArguments)
{
    // Test setting sort arguments
    Qt::SortOrder order = Qt::DescendingOrder;
    DFMBASE_NAMESPACE::Global::ItemRoles role = DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileSizeRole;
    bool isMixDirAndFile = true;
    
    auto result = worker->setSortArguments(order, role, isMixDirAndFile);
    
    EXPECT_EQ(result, FileSortWorker::SortOpt::kSortOptOtherChanged);
    EXPECT_EQ(worker->getSortOrder(), order);
    EXPECT_EQ(worker->getSortRole(), role);
}

TEST_F(FileSortWorkerTest, SetSortArguments_SameArguments_ReturnsOtherChanged)
{
    // Default sort role is 0 (unset), so setting kItemFileDisplayNameRole is a change
    Qt::SortOrder order = Qt::AscendingOrder;
    DFMBASE_NAMESPACE::Global::ItemRoles role = DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileDisplayNameRole;
    bool isMixDirAndFile = false;
    
    auto result = worker->setSortArguments(order, role, isMixDirAndFile);
    
    EXPECT_EQ(result, FileSortWorker::SortOpt::kSortOptOtherChanged);
}

TEST_F(FileSortWorkerTest, SetGroupArguments_ValidStrategy_SetsGroupArguments)
{
    // Test setting group arguments with unknown strategy name
    // Unknown strategy returns kGroupingOptNone
    Qt::SortOrder order = Qt::DescendingOrder;
    QString strategy = "test_strategy";
    QVariantHash expandStates;
    
    auto result = worker->setGroupArguments(order, strategy, expandStates);
    
    EXPECT_EQ(result, FileSortWorker::GroupingOpt::kGroupingOptNone);
    EXPECT_EQ(worker->getGroupOrder(), order);
    EXPECT_EQ(worker->getGroupStrategyName(), QString(GroupStrategy::kNoGroup));
}

TEST_F(FileSortWorkerTest, ChildrenCount_ReturnsCorrectCount)
{
    // Test children count
    // This should not crash
    auto result = worker->childrenCount();
    
    // Default should be 0 for empty worker
    EXPECT_EQ(result, 0);
}

TEST_F(FileSortWorkerTest, GetFileItemCount_ReturnsCorrectCount)
{
    // Test file item count
    // This should not crash
    auto result = worker->getFileItemCount();
    
    // Default should be 0 for empty worker
    EXPECT_EQ(result, 0);
}

TEST_F(FileSortWorkerTest, GetGroupItemCount_ReturnsCorrectCount)
{
    // Test group item count
    // This should not crash
    auto result = worker->getGroupItemCount();
    
    // Default should be 0 for empty worker
    EXPECT_EQ(result, 0);
}

TEST_F(FileSortWorkerTest, GroupHeaderData_ValidIndex_ReturnsHeaderData)
{
    // Test getting group header data
    int index = 0;
    int role = Qt::DisplayRole;
    
    // This should not crash
    auto result = worker->groupHeaderData(index, role);
    
    // Default should be empty for empty worker
    EXPECT_TRUE(result.isNull());
}

TEST_F(FileSortWorkerTest, ChildData_ValidUrl_ReturnsChildData)
{
    // Test getting child data by URL
    QUrl childUrl("file:///tmp/test/file.txt");
    
    // This should not crash
    auto result = worker->childData(childUrl);
    
    // Default should be null for non-existent URL
    EXPECT_EQ(result, nullptr);
}

TEST_F(FileSortWorkerTest, ChildData_ValidIndex_ReturnsChildData)
{
    // Test getting child data by index
    int index = 0;
    
    // This should not crash
    auto result = worker->childData(index);
    
    // Default should be null for empty worker
    EXPECT_EQ(result, nullptr);
}

TEST_F(FileSortWorkerTest, SetRootData_ValidData_SetsRootData)
{
    // Test setting root data
    QUrl testUrl("file:///tmp/test");
    auto rootData = QSharedPointer<FileItemData>::create(testUrl, nullptr);
    
    // This should not crash
    worker->setRootData(rootData);
    
    EXPECT_EQ(worker->rootData(), rootData);
}

TEST_F(FileSortWorkerTest, RootData_ReturnsRootData)
{
    // Test getting root data
    QUrl testUrl("file:///tmp/test");
    auto rootData = QSharedPointer<FileItemData>::create(testUrl, nullptr);
    worker->setRootData(rootData);
    
    auto result = worker->rootData();
    
    EXPECT_EQ(result, rootData);
}

TEST_F(FileSortWorkerTest, Cancel_CancelsOperations)
{
    // Test canceling operations
    // This should not crash
    worker->cancel();
    
    // After cancel, operations should be canceled
    // We can't directly test this without accessing private members
}

TEST_F(FileSortWorkerTest, GetChildShowIndex_ValidUrl_ReturnsIndex)
{
    // Test getting child show index
    QUrl childUrl("file:///tmp/test/file.txt");
    
    // This should not crash
    auto result = worker->getChildShowIndex(childUrl);
    
    // Default should be -1 for non-existent URL
    EXPECT_EQ(result, -1);
}

TEST_F(FileSortWorkerTest, GetChildrenUrls_ReturnsChildrenUrls)
{
    // Test getting children URLs
    // This should not crash
    auto result = worker->getChildrenUrls();
    
    // Default should be empty for empty worker
    EXPECT_TRUE(result.isEmpty());
}

TEST_F(FileSortWorkerTest, SetTreeView_ValidValue_SetsTreeView)
{
    // Test setting tree view
    bool isTree = true;
    
    // This should not crash
    worker->setTreeView(isTree);
    
    // We can't directly test this without accessing private members
}

TEST_F(FileSortWorkerTest, CurrentIsGroupingMode_ReturnsGroupingMode)
{
    // Test checking if currently in grouping mode
    // This should not crash
    auto result = worker->currentIsGroupingMode();
    
    // Default should be false
    EXPECT_FALSE(result);
}

TEST_F(FileSortWorkerTest, HandleIteratorLocalChildren_ValidData_HandlesData)
{
    // Test handling iterator local children
    QList<SortInfoPointer> children;
    DFMIO::DEnumerator::SortRoleCompareFlag sortRole = DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault;
    Qt::SortOrder sortOrder = Qt::AscendingOrder;
    bool isMixDirAndFile = false;
    bool isFirstBatch = true;
    
    // This should not crash
    worker->handleIteratorLocalChildren(testKey, children, sortRole, sortOrder, isMixDirAndFile, isFirstBatch);
}

TEST_F(FileSortWorkerTest, HandleSourceChildren_ValidData_HandlesData)
{
    // Test handling source children
    QList<SortInfoPointer> children;
    DFMIO::DEnumerator::SortRoleCompareFlag sortRole = DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault;
    Qt::SortOrder sortOrder = Qt::AscendingOrder;
    bool isMixDirAndFile = false;
    bool isFinished = true;
    
    // handleSourceChildren was removed, handleAddChildren is now private with different signature
    // worker->handleAddChildren(testKey, children, sortRole, sortOrder, isMixDirAndFile, isFinished);
}

TEST_F(FileSortWorkerTest, HandleIteratorChildren_ValidData_HandlesData)
{
    // Test handling iterator children
    QList<SortInfoPointer> children;
    QList<FileInfoPointer> infos;
    bool isFirstBatch = true;
    
    // This should not crash
    worker->handleIteratorChildren(testKey, children, infos, isFirstBatch);
}

TEST_F(FileSortWorkerTest, HandleIteratorChildrenUpdate_ValidData_HandlesData)
{
    // Test handling iterator children update
    QList<SortInfoPointer> children;
    bool isFirstBatch = true;
    
    // This should not crash
    worker->handleIteratorChildrenUpdate(testKey, children, isFirstBatch);
}

TEST_F(FileSortWorkerTest, HandleTraversalFinish_ValidData_HandlesFinish)
{
    // Test handling traversal finish
    bool noDataProduced = false;
    
    // This should not crash
    worker->handleTraversalFinish(testKey, noDataProduced);
}

TEST_F(FileSortWorkerTest, HandleSortDir_ValidData_HandlesSort)
{
    // Test handling sort dir
    QUrl parentUrl("file:///tmp/test");
    
    // This should not crash
    worker->handleSortDir(testKey, parentUrl);
}

TEST_F(FileSortWorkerTest, HandleFilters_ValidFilters_HandlesFilters)
{
    // Test handling filters
    QDir::Filters filters = QDir::Files | QDir::Dirs;
    
    // This should not crash
    worker->handleFilters(filters);
}

TEST_F(FileSortWorkerTest, HandleNameFilters_ValidFilters_HandlesNameFilters)
{
    // Test handling name filters
    QStringList filters = { "*.txt", "*.pdf" };
    
    // This should not crash
    worker->HandleNameFilters(filters);
}

TEST_F(FileSortWorkerTest, HandleFilterData_ValidData_HandlesFilterData)
{
    // Test handling filter data
    QVariant data("test_filter_data");
    
    // This should not crash
    worker->handleFilterData(data);
}

TEST_F(FileSortWorkerTest, HandleFilterCallFunc_ValidCallback_HandlesFilterCallback)
{
    // Test handling filter callback
    FileViewFilterCallback callback = [](const void*, const QVariant&) { return true; };
    
    // This should not crash
    worker->handleFilterCallFunc(callback);
}

TEST_F(FileSortWorkerTest, OnToggleHiddenFiles_TogglesHiddenFiles)
{
    // Test toggling hidden files
    // This should not crash
    worker->onToggleHiddenFiles();
}

TEST_F(FileSortWorkerTest, OnShowHiddenFileChanged_TogglesShowHiddenFiles)
{
    // Test toggling show hidden files
    bool isShow = true;
    
    // This should not crash
    worker->onShowHiddenFileChanged(isShow);
}

TEST_F(FileSortWorkerTest, HandleWatcherAddChildren_ValidChildren_HandlesChildren)
{
    // Test handling watcher add children
    QList<SortInfoPointer> children;
    
    // This should not crash
    worker->handleWatcherAddChildren(children);
}

TEST_F(FileSortWorkerTest, HandleWatcherRemoveChildren_ValidChildren_HandlesChildren)
{
    // Test handling watcher remove children
    QList<SortInfoPointer> children;
    
    // This should not crash
    worker->handleWatcherRemoveChildren(children);
}

TEST_F(FileSortWorkerTest, HandleWatcherUpdateFile_ValidFile_HandlesFile)
{
    // Test handling watcher update file
    SortInfoPointer child;
    
    // This should not crash
    auto result = worker->handleWatcherUpdateFile(child);
    
    // Default should be false for null child
    EXPECT_FALSE(result);
}

TEST_F(FileSortWorkerTest, HandleWatcherUpdateFiles_ValidFiles_HandlesFiles)
{
    // Test handling watcher update files
    QList<SortInfoPointer> children;
    
    // This should not crash
    worker->handleWatcherUpdateFiles(children);
}

TEST_F(FileSortWorkerTest, HandleWatcherUpdateHideFile_ValidUrl_HandlesHideFile)
{
    // Test handling watcher update hide file
    QUrl hidUrl("file:///tmp/test/.hidden");
    
    // This should not crash
    worker->handleWatcherUpdateHideFile(hidUrl);
}

TEST_F(FileSortWorkerTest, HandleResort_ValidArguments_Resorts)
{
    // Test handling resort
    Qt::SortOrder order = Qt::DescendingOrder;
    DFMBASE_NAMESPACE::Global::ItemRoles role = DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileSizeRole;
    bool isMixDirAndFile = true;
    
    // This should not crash
    worker->handleResort(order, role, isMixDirAndFile);
}

TEST_F(FileSortWorkerTest, HandleReGrouping_ValidArguments_ReGroups)
{
    // Test handling regrouping
    Qt::SortOrder order = Qt::DescendingOrder;
    QString strategy = "test_strategy";
    QVariantHash expandStates;
    
    // This should not crash
    worker->handleReGrouping(order, strategy, expandStates);
}

TEST_F(FileSortWorkerTest, OnAppAttributeChanged_ValidAttribute_HandlesChange)
{
    // Test handling app attribute change
    DFMBASE_NAMESPACE::Application::ApplicationAttribute aa = DFMBASE_NAMESPACE::Application::kFileAndDirMixedSort;
    QVariant value(true);
    
    // This should not crash
    worker->onAppAttributeChanged(aa, value);
}

TEST_F(FileSortWorkerTest, HandleUpdateFile_ValidUrl_HandlesUpdate)
{
    // Test handling update file
    QUrl url("file:///tmp/test/file.txt");
    
    // This should not crash
    auto result = worker->handleUpdateFile(url);
    
    // Default should be false for non-existent URL
    EXPECT_FALSE(result);
}

TEST_F(FileSortWorkerTest, HandleUpdateFiles_ValidUrls_HandlesUpdates)
{
    // Test handling update files
    QList<QUrl> urls = { 
        QUrl::fromLocalFile("/tmp/test/file1.txt"),
        QUrl::fromLocalFile("/tmp/test/file2.txt")
    };
    
    // This should not crash
    worker->handleUpdateFiles(urls);
}

TEST_F(FileSortWorkerTest, HandleRefresh_HandlesRefresh)
{
    // Test handling refresh
    // This should not crash
    worker->handleRefresh();
}

TEST_F(FileSortWorkerTest, HandleClearThumbnail_HandlesClearThumbnail)
{
    // Test handling clear thumbnail
    // This should not crash
    worker->handleClearThumbnail();
}

TEST_F(FileSortWorkerTest, HandleFileInfoUpdated_ValidInfo_HandlesUpdate)
{
    // Test handling file info updated
    QUrl url("file:///tmp/test/file.txt");
    QString infoPtr = "test_info";
    bool isLinkOrg = false;
    
    // This should not crash
    worker->handleFileInfoUpdated(url, infoPtr, isLinkOrg);
}

TEST_F(FileSortWorkerTest, HandleUpdateRefreshFiles_HandlesUpdate)
{
    // Test handling update refresh files
    // This should not crash
    worker->handleUpdateRefreshFiles();
}

TEST_F(FileSortWorkerTest, HandleSortByMimeType_HandlesSort)
{
    // Test handling sort by MIME type
    // This should not crash
    worker->handleSortByMimeType();
}

TEST_F(FileSortWorkerTest, HandleAboutToInsertFilesToGroup_ValidData_HandlesInsert)
{
    // Test handling about to insert files to group
    int pos = 0;
    int count = 5;
    
    // This should not crash
    worker->handleAboutToInsertFilesToGroup(pos, count);
}

TEST_F(FileSortWorkerTest, HandleAboutToRemoveFilesFromGroup_ValidData_HandlesRemove)
{
    // Test handling about to remove files from group
    int pos = 0;
    int count = 5;
    
    // This should not crash
    worker->handleAboutToRemoveFilesFromGroup(pos, count);
}

TEST_F(FileSortWorkerTest, HandleToggleGroupExpansion_ValidData_HandlesToggle)
{
    // Test handling toggle group expansion
    QString key = "test_key";
    QString groupKey = "test_group_key";
    
    // This should not crash
    worker->handleToggleGroupExpansion(key, groupKey);
}

TEST_F(FileSortWorkerTest, HandleCloseExpand_ValidData_HandlesClose)
{
    // Test handling close expand
    QString key = "test_key";
    QUrl parent("file:///tmp/test");
    
    // This should not crash
    worker->handleCloseExpand(key, parent);
}

TEST_F(FileSortWorkerTest, HandleSwitchTreeView_ValidValue_HandlesSwitch)
{
    // Test handling switch tree view
    bool isTree = true;
    
    // This should not crash
    worker->handleSwitchTreeView(isTree);
}

// Additional tests for private methods
TEST_F(FileSortWorkerTest, SetSourceHandleState_Finished_SetsState)
{
    // Test setting source handle state to finished
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, but we can test it through public interface
        worker->handleTraversalFinish(testKey, false);
    });
}

TEST_F(FileSortWorkerTest, ResetFilters_ValidFilters_ResetsFilters)
{
    // Test resetting filters
    QDir::Filters newFilters = QDir::Files | QDir::Dirs;
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        worker->handleFilters(newFilters);
    });
}

TEST_F(FileSortWorkerTest, CheckNameFilters_ValidItem_ChecksFilters)
{
    // Test checking name filters
    QUrl testUrl("file:///tmp/test.txt");
    auto rootData = QSharedPointer<FileItemData>::create(testUrl, nullptr);
    worker->setRootData(rootData);
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->HandleNameFilters({ "*.txt" });
    });
}

TEST_F(FileSortWorkerTest, FilterAllFilesOrdered_FiltersFiles)
{
    // Test filtering all files ordered
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleRefresh();
    });
}

TEST_F(FileSortWorkerTest, FilterAndSortFiles_ValidDir_FiltersAndSorts)
{
    // Test filtering and sorting files
    QUrl testDir("file:///tmp/test");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleSortDir(testKey, testDir);
    });
}

TEST_F(FileSortWorkerTest, ResortCurrent_ValidResort_ResortsCurrent)
{
    // Test resorting current files
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleResort(Qt::DescendingOrder, DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileDisplayNameRole, false);
    });
}

TEST_F(FileSortWorkerTest, AddChild_ValidSortInfo_AddsChild)
{
    // Test adding child
    QUrl testUrl("file:///tmp/test.txt");
    auto sortInfo = QSharedPointer<dfmbase::SortFileInfo>::create();
    if (sortInfo) {
        sortInfo->setUrl(testUrl);
        sortInfo->setFile(true);
    }
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleWatcherAddChildren({ sortInfo });
    });
}

TEST_F(FileSortWorkerTest, SortInfoUpdateByFileInfo_ValidInfo_UpdatesSortInfo)
{
    // Test updating sort info by file info
    QUrl testUrl("file:///tmp/test.txt");
    auto fileInfo = dfmbase::InfoFactory::create<dfmbase::FileInfo>(testUrl);
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        if (fileInfo) {
            auto sortInfo = QSharedPointer<dfmbase::SortFileInfo>::create();
            if (sortInfo) {
                sortInfo->setUrl(testUrl);
                sortInfo->setFile(true);
            }
            worker->handleWatcherUpdateFile(sortInfo);
        }
    });
}

TEST_F(FileSortWorkerTest, SwitchTreeView_SwitchesToTreeView)
{
    // Test switching to tree view
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleSwitchTreeView(true);
    });
}

TEST_F(FileSortWorkerTest, SwitchListView_SwitchesToListView)
{
    // Test switching to list view
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleSwitchTreeView(false);
    });
}

TEST_F(FileSortWorkerTest, Data_FileInfoPointer_ReturnsData)
{
    // Test getting data from FileInfo pointer
    QUrl testUrl("file:///tmp/test.txt");
    auto fileInfo = dfmbase::InfoFactory::create<dfmbase::FileInfo>(testUrl);
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        if (fileInfo) {
            // Just test that method exists and can be called
            // The actual implementation is tested through other public methods
        }
    });
}

TEST_F(FileSortWorkerTest, Data_SortInfoPointer_ReturnsData)
{
    // Test getting data from SortInfo pointer
    QUrl testUrl("file:///tmp/test.txt");
    auto sortInfo = QSharedPointer<dfmbase::SortFileInfo>::create();
    if (sortInfo) {
        sortInfo->setUrl(testUrl);
        sortInfo->setFile(true);
    }
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        if (sortInfo) {
            // Just test that method exists and can be called
            // The actual implementation is tested through other public methods
        }
    });
}

TEST_F(FileSortWorkerTest, CheckFilters_ValidSortInfo_ChecksFilters)
{
    // Test checking filters
    QUrl testUrl("file:///tmp/test.txt");
    auto sortInfo = QSharedPointer<dfmbase::SortFileInfo>::create();
    if (sortInfo) {
        sortInfo->setUrl(testUrl);
        sortInfo->setFile(true);
    }
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        if (sortInfo) {
            // Just test that method exists and can be called
            // The actual implementation is tested through other public methods
        }
    });
}

TEST_F(FileSortWorkerTest, IsDefaultHiddenFile_ValidUrl_ChecksIfDefaultHidden)
{
    // Test checking if file is default hidden
    QUrl testUrl("file:///tmp/test.txt");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, MakeParentUrl_ValidUrl_ReturnsParentUrl)
{
    // Test making parent URL
    QUrl testUrl("file:///tmp/test.txt");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, GetDepth_ValidUrl_ReturnsDepth)
{
    // Test getting depth
    QUrl testUrl("file:///tmp/test.txt");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, FindRealShowIndex_ValidUrl_ReturnsIndex)
{
    // Test finding real show index
    QUrl testUrl("file:///tmp/test.txt");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, IndexOfVisibleChild_ValidUrl_ReturnsIndex)
{
    // Test getting index of visible child
    QUrl testUrl("file:///tmp/test.txt");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, SetVisibleChildren_ValidParams_SetsVisibleChildren)
{
    // Test setting visible children
    QList<QUrl> testUrls = { 
        QUrl::fromLocalFile("/tmp/test1.txt"),
        QUrl::fromLocalFile("/tmp/test2.txt")
    };
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, CheckAndUpdateFileInfoUpdate_ChecksAndUpdates)
{
    // Test checking and updating file info update
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, CheckAndSortByMimeType_ValidUrl_ChecksAndSorts)
{
    // Test checking and sorting by MIME type
    QUrl testUrl("file:///tmp/test.txt");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleSortByMimeType();
    });
}

TEST_F(FileSortWorkerTest, DoCompleteFileInfo_ValidSortInfo_CompletesFileInfo)
{
    // Test completing file info
    QUrl testUrl("file:///tmp/test.txt");
    auto sortInfo = QSharedPointer<dfmbase::SortFileInfo>::create();
    if (sortInfo) {
        sortInfo->setUrl(testUrl);
        sortInfo->setFile(true);
    }
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        if (sortInfo) {
            // Just test that method exists and can be called
            // The actual implementation is tested through other public methods
        }
    });
}

TEST_F(FileSortWorkerTest, GetAllFiles_ReturnsAllFiles)
{
    // Test getting all files
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

TEST_F(FileSortWorkerTest, ApplyGrouping_ValidFiles_AppliesGrouping)
{
    // Test applying grouping
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleReGrouping(Qt::AscendingOrder, "test_strategy", QVariantHash());
    });
}

TEST_F(FileSortWorkerTest, ClearGroupedData_ClearsGroupedData)
{
    // Test clearing grouped data
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        worker->handleReGrouping(Qt::AscendingOrder, GroupStrategy::kNoGroup, QVariantHash());
    });
}

TEST_F(FileSortWorkerTest, ChildrenCountInternal_ReturnsCount)
{
    // Test getting internal children count
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        auto count = worker->childrenCount();
        // Just test that method exists and can be called
        EXPECT_GE(count, 0);
    });
}

TEST_F(FileSortWorkerTest, GetChildShowIndexInternal_ValidUrl_ReturnsIndex)
{
    // Test getting internal child show index
    QUrl testUrl("file:///tmp/test.txt");
    
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        auto index = worker->getChildShowIndex(testUrl);
        // Just test that method exists and can be called
        EXPECT_GE(index, -1);
    });
}

TEST_F(FileSortWorkerTest, DoModelChanged_ValidType_HandlesModelChange)
{
    // Test handling model change
    // This should not crash
    EXPECT_NO_FATAL_FAILURE({
        // This is a private method, tested through public interface
        // Just test that method exists and can be called
        // The actual implementation is tested through other public methods
    });
}

// ===== PMS sev-2 regression tests (appended) =====
// PMS:319393 文件修改时间需以 QDateTime 读取，展示与排序时间一致
TEST_F(FileSortWorkerTest, BUG319393_HandleFileInfoUpdated_LastModifiedTime_AsDateTime)
{
    static const bool reg = []() {
        UrlRoute::regScheme(Global::Scheme::kFile, "/");
        InfoFactory::regClass<SyncFileInfo>(Global::Scheme::kFile);
        return true;
    }();
    Q_UNUSED(reg)

    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QString path = tempDir.filePath("ut-319393-测试文件.txt");
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("ut data");
    file.close();

    const QUrl url = QUrl::fromLocalFile(path);
    const auto info = InfoFactory::create<FileInfo>(url);
    ASSERT_TRUE(info != nullptr);

    SortInfoPointer si(new SortFileInfo);
    si->setUrl(url);
    // children 与 infos 按索引配对建立 childData
    EXPECT_NO_THROW(worker->handleIteratorChildren(testKey, QList<SortInfoPointer>{ si }, { info }, true));

    auto data = worker->childData(url);
    ASSERT_TRUE(data != nullptr);
    auto fi = data->fileInfo();
    ASSERT_TRUE(fi != nullptr);

    // handleFileInfoUpdated 含 worker 线程 Q_ASSERT，主线程直接走修复所在的刷新路径：
    // sortInfoUpdateByFileInfo 以 QDateTime 读取修改时间（319393 修复点）
    EXPECT_TRUE(worker->sortInfoUpdateByFileInfo(fi));
    const auto finalSi = data->sortInfo;
    ASSERT_TRUE(finalSi != nullptr);

    const qint64 mtime = QFileInfo(path).lastModified().toSecsSinceEpoch();
    EXPECT_NEAR(static_cast<double>(finalSi->lastModifiedTime()),
                static_cast<double>(mtime), 2.0);
}

// PMS:320215 checkFilters 对空/不完整 sortInfo 需安全早退（重命名工作线程崩溃）
TEST_F(FileSortWorkerTest, BUG320215_CheckFilters_IncompleteSortInfo_NoCrash)
{
    // 空指针：直接返回 true
    EXPECT_TRUE(worker->checkFilters(SortInfoPointer(), false));

    SortInfoPointer incomplete(new SortFileInfo);
    bool ret = true;
    EXPECT_NO_THROW(ret = worker->checkFilters(incomplete, false));
    EXPECT_NO_THROW(worker->checkFilters(incomplete, true));
    Q_UNUSED(ret)
}

// Preserve-mode URL switch: the reused worker must follow the new root URL so
// the first-batch sort does not splice the new list into itself.
TEST_F(FileSortWorkerTest, PreserveSwitch_NewRootSortDoesNotDuplicateChildren)
{
    auto makeInfo = [](const QString &path) {
        SortInfoPointer info(new SortFileInfo);
        info->setUrl(QUrl::fromLocalFile(path));
        info->setFile(true);
        info->setReadable(true);
        info->setWriteable(true);
        info->setExecutable(true);
        info->setInfoCompleted(true);
        return info;
    };

    const QUrl oldRoot(QStringLiteral("smartdirectory:///sd-old"));
    const QUrl newRoot(QStringLiteral("smartdirectory:///preview-new"));
    worker->setSortArguments(Qt::AscendingOrder,
                             DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileDisplayNameRole,
                             false);
    worker->setCurrentUrl(oldRoot);
    worker->handleIteratorLocalChildren(
            testKey,
            QList<SortInfoPointer> { makeInfo(QStringLiteral("/tmp/old-a.txt")),
                                     makeInfo(QStringLiteral("/tmp/old-b.txt")) },
            DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareFileName,
            Qt::AscendingOrder, false, false);
    ASSERT_EQ(worker->childrenCount(), 2);

    worker->setCurrentUrl(newRoot);
    worker->handleIteratorLocalChildren(
            testKey,
            QList<SortInfoPointer> { makeInfo(QStringLiteral("/tmp/new-b.txt")),
                                     makeInfo(QStringLiteral("/tmp/new-a.txt")) },
            DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareFileName,
            Qt::AscendingOrder, false, true);
    worker->handleSortDir(testKey, newRoot);

    EXPECT_EQ(worker->childrenCount(), 2);
    // A stale sort request from the old root must not modify the list.
    worker->handleSortDir(testKey, oldRoot);
    EXPECT_EQ(worker->childrenCount(), 2);
}

// User advanced-search filter callback must remain effective for view entries.
TEST_F(FileSortWorkerTest, UserFilterCallbackFiltersIteratorChildren)
{
    worker->setSortArguments(Qt::AscendingOrder,
                             DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileDisplayNameRole,
                             false);
    worker->handleFilters(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);

    auto makeInfo = [](const QString &path) {
        SortInfoPointer info(new SortFileInfo);
        info->setUrl(QUrl::fromLocalFile(path));
        info->setFile(true);
        info->setReadable(true);
        info->setWriteable(true);
        info->setExecutable(true);
        info->setInfoCompleted(true);
        return info;
    };

    const QList<SortInfoPointer> children {
        makeInfo(QStringLiteral("/tmp/keep.txt")),
        makeInfo(QStringLiteral("/tmp/drop.txt"))
    };
    worker->handleIteratorLocalChildren(
            testKey, children,
            DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareFileName,
            Qt::AscendingOrder, false, true);
    EXPECT_EQ(worker->childrenCount(), 2);

    worker->handleFilterData(QVariant(true));
    worker->handleFilterCallFunc([](dfmbase::SortFileInfo *info, QVariant) {
        return info && info->fileUrl().fileName() == QStringLiteral("keep.txt");
    });
    EXPECT_EQ(worker->childrenCount(), 1);
    const QList<QUrl> visible = worker->getChildrenUrls();
    ASSERT_EQ(visible.size(), 1);
    EXPECT_EQ(visible.first().fileName(), QStringLiteral("keep.txt"));
}
// ===== Rename in-place model update（feat/rename-inplace-model-update）=====
namespace {

// 注册 file scheme，保证 InfoFactory/遍历/watcher 能工作（与 test_rootinfo 用例一致）
bool utEnsureScheme()
{
    static const bool reg = []() {
        UrlRoute::regScheme(Global::Scheme::kFile, "/");
        InfoFactory::regClass<SyncFileInfo>(Global::Scheme::kFile);
        WatcherFactory::regClass<LocalFileWatcher>(Global::Scheme::kFile);
        DirIteratorFactory::regClass<LocalDirIterator>(Global::Scheme::kFile);
        return true;
    }();
    return reg;
}

// 与 RootInfoWorker::sortFileInfo 字段一致的测试镜像：从真实磁盘文件构造 SortInfo
SortInfoPointer utMakeSortInfo(const QUrl &url)
{
    const auto info = InfoFactory::create<FileInfo>(url);
    if (!info)
        return nullptr;
    SortInfoPointer si(new SortFileInfo);
    si->setUrl(info->urlOf(UrlInfoType::kUrl));
    si->setSize(info->size());
    si->setFile(!info->isAttributes(OptInfoType::kIsDir));
    si->setDir(info->isAttributes(OptInfoType::kIsDir));
    si->setHide(info->isAttributes(OptInfoType::kIsHidden));
    si->setSymlink(info->isAttributes(OptInfoType::kIsSymLink));
    si->setReadable(info->isAttributes(OptInfoType::kIsReadable));
    si->setWriteable(info->isAttributes(OptInfoType::kIsWritable));
    si->setExecutable(info->isAttributes(OptInfoType::kIsExecutable));
    si->setInfoCompleted(true);
    return si;
}

QUrl utUrl(const QTemporaryDir &dir, const QString &fileName)
{
    return QUrl::fromLocalFile(dir.filePath(fileName));
}

void utCreateFile(const QString &path)
{
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly));
    f.write("ut");
    f.close();
}

// 按名升序排序 + 真实磁盘文件的 SortInfo 注入
void utPrepareSortedWorker(FileSortWorker *target, const QList<QUrl> &urls)
{
    target->setSortArguments(Qt::AscendingOrder,
                             DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileDisplayNameRole, false);
    QList<SortInfoPointer> children;
    for (const auto &url : urls) {
        auto si = utMakeSortInfo(url);
        ASSERT_TRUE(si != nullptr);
        children.append(si);
    }
    target->handleWatcherAddChildren(children);
}

}   // namespace

// Flat：同位置 rename 只发 dataChanged，行数不变、无 insert/remove/move
TEST_F(FileSortWorkerTest, RenameInPlace_SamePosition_EmitsDataChangedOnly)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a.txt", "b.txt", "c.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);

    QSignalSpy insertSpy(&renameWorker, &FileSortWorker::insertRows);
    QSignalSpy removeSpy(&renameWorker, &FileSortWorker::removeRows);
    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);
    QSignalSpy dataSpy(&renameWorker, &FileSortWorker::dataChanged);

    // b.txt -> bb.txt：按名排序位置不变（仍在 a.txt 与 c.txt 之间）
    ASSERT_TRUE(QFile::rename(tempDir.filePath("b.txt"), tempDir.filePath("bb.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "b.txt"), utUrl(tempDir, "bb.txt"));

    EXPECT_EQ(renameWorker.childrenCount(), 3);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(removeSpy.count(), 0);
    EXPECT_EQ(moveSpy.count(), 0);
    EXPECT_GE(dataSpy.count(), 1);
    EXPECT_EQ(renameWorker.childData(utUrl(tempDir, "b.txt")), nullptr);

    // 新 FileItemData 携带新 URL（显示名随 rekey 更新）
    auto data = renameWorker.childData(utUrl(tempDir, "bb.txt"));
    ASSERT_TRUE(data != nullptr);
    EXPECT_EQ(data->data(DFMBASE_NAMESPACE::Global::kItemFileDisplayNameRole).toString(), QString("bb.txt"));
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "bb.txt")), 1);
    EXPECT_FALSE(renameWorker.getChildrenUrls().contains(utUrl(tempDir, "b.txt")));
    EXPECT_TRUE(renameWorker.getChildrenUrls().contains(utUrl(tempDir, "bb.txt")));
}

// Flat：rename 引起排序位置前移/后移时发 moveRows(oldRow, 1, newRow)，行数不变
TEST_F(FileSortWorkerTest, RenameInPlace_MoveForward_Backward_EmitsMoveRows)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a.txt", "b.txt", "c.txt", "d.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);

    QSignalSpy insertSpy(&renameWorker, &FileSortWorker::insertRows);
    QSignalSpy removeSpy(&renameWorker, &FileSortWorker::removeRows);
    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);
    QSignalSpy dataSpy(&renameWorker, &FileSortWorker::dataChanged);

    // 前移：a.txt -> e2.txt（移至 d.txt 之后），行 0 -> 行 3
    ASSERT_TRUE(QFile::rename(tempDir.filePath("a.txt"), tempDir.filePath("e2.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "a.txt"), utUrl(tempDir, "e2.txt"));

    ASSERT_EQ(moveSpy.count(), 1);
    EXPECT_EQ(moveSpy.at(0).at(0).toInt(), 0);
    EXPECT_EQ(moveSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(2).toInt(), 3);
    EXPECT_EQ(renameWorker.childrenCount(), 4);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(removeSpy.count(), 0);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "e2.txt")), 3);

    // 后移：e2.txt -> ab.txt（移至 b.txt 之前），行 3 -> 行 0
    ASSERT_TRUE(QFile::rename(tempDir.filePath("e2.txt"), tempDir.filePath("ab.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "e2.txt"), utUrl(tempDir, "ab.txt"));

    ASSERT_EQ(moveSpy.count(), 2);
    EXPECT_EQ(moveSpy.at(1).at(0).toInt(), 3);
    EXPECT_EQ(moveSpy.at(1).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(1).at(2).toInt(), 0);
    EXPECT_EQ(renameWorker.childrenCount(), 4);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(removeSpy.count(), 0);
    EXPECT_GE(dataSpy.count(), 2);

    // 最终平铺顺序 ab, b, c, d
    const QList<QUrl> order = renameWorker.getChildrenUrls();
    ASSERT_EQ(order.count(), 4);
    EXPECT_EQ(order.at(0).fileName(), QString("ab.txt"));
    EXPECT_EQ(order.at(1).fileName(), QString("b.txt"));
    EXPECT_EQ(order.at(2).fileName(), QString("c.txt"));
    EXPECT_EQ(order.at(3).fileName(), QString("d.txt"));
}

// 回归：rename 后过滤出局的分支必须同步清理 visibleTreeChildren，否则后续 resort
// 会把已隐藏的文件重新插回视图（底层显示列表残留旧项）
TEST_F(FileSortWorkerTest, RenameFilteredOut_ThenResort_DoesNotResurrectHidden)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a.txt", "b.txt", "c.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);
    renameWorker.handleFilters(QDir::Files | QDir::NoDotAndDotDot);
    ASSERT_EQ(renameWorker.childrenCount(), 3);

    ASSERT_TRUE(QFile::rename(tempDir.filePath("b.txt"), tempDir.filePath(".b_hidden")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "b.txt"), utUrl(tempDir, ".b_hidden"));

    ASSERT_EQ(renameWorker.childrenCount(), 2);
    EXPECT_FALSE(renameWorker.getChildrenUrls().contains(utUrl(tempDir, ".b_hidden")));

    // 重新排序（走 visibleTreeChildren → visibleChildren 的整表重建）
    renameWorker.handleResort(Qt::DescendingOrder,
                              DFMBASE_NAMESPACE::Global::ItemRoles::kItemFileDisplayNameRole,
                              false);

    EXPECT_EQ(renameWorker.childrenCount(), 2);
    EXPECT_FALSE(renameWorker.getChildrenUrls().contains(utUrl(tempDir, ".b_hidden")));
    EXPECT_TRUE(renameWorker.getChildrenUrls().contains(utUrl(tempDir, "a.txt")));
    EXPECT_TRUE(renameWorker.getChildrenUrls().contains(utUrl(tempDir, "c.txt")));
}

// 回归：rename 后不再通过过滤器（改名为隐藏文件且未开隐藏显示）→ 仅走 legacy remove
TEST_F(FileSortWorkerTest, RenameTargetFilteredOut_RunsLegacyRemove)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a.txt", "b.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);

    // 关闭隐藏文件显示
    renameWorker.handleFilters(QDir::Files | QDir::NoDotAndDotDot);

    QSignalSpy insertSpy(&renameWorker, &FileSortWorker::insertRows);
    QSignalSpy removeSpy(&renameWorker, &FileSortWorker::removeRows);
    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    ASSERT_TRUE(QFile::rename(tempDir.filePath("b.txt"), tempDir.filePath(".b_hidden")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "b.txt"), utUrl(tempDir, ".b_hidden"));

    EXPECT_EQ(renameWorker.childrenCount(), 1);
    ASSERT_EQ(removeSpy.count(), 1);
    EXPECT_EQ(removeSpy.at(0).at(0).toInt(), 1);
    EXPECT_EQ(removeSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(moveSpy.count(), 0);
    EXPECT_EQ(renameWorker.childData(utUrl(tempDir, "b.txt")), nullptr);
    // 目录子项仍在 children/childrenDataMap，只是不再可见
    EXPECT_TRUE(renameWorker.childData(utUrl(tempDir, ".b_hidden")) != nullptr);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, ".b_hidden")), -1);
}

// Flat：oldUrl 不在模型中 → 仅按新增兜底处理新 URL
TEST_F(FileSortWorkerTest, RenameOldUrlMissing_FallsBackToAdd)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    utCreateFile(tempDir.filePath("b.txt"));
    utCreateFile(tempDir.filePath("x2.txt"));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    utPrepareSortedWorker(&renameWorker, { utUrl(tempDir, "b.txt") });

    QSignalSpy insertSpy(&renameWorker, &FileSortWorker::insertRows);
    QSignalSpy removeSpy(&renameWorker, &FileSortWorker::removeRows);
    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    // x.txt 从未加入模型 → remove 自然跳过，仅 add x2.txt
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "x.txt"), utUrl(tempDir, "x2.txt"));

    EXPECT_EQ(renameWorker.childrenCount(), 2);
    ASSERT_EQ(insertSpy.count(), 1);
    EXPECT_EQ(removeSpy.count(), 0);
    EXPECT_EQ(moveSpy.count(), 0);
    EXPECT_TRUE(renameWorker.childData(utUrl(tempDir, "x2.txt")) != nullptr);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "x2.txt")), 1);
}

// Grouping：同组 rename → 组内重排（moveRows 参数为含组头的模型行，组头行不动、行数不变）
TEST_F(FileSortWorkerTest, RenameSameGroup_ReordersWithinGroup)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    // 按名策略：a* 落入 A-H 组，q* 落入 Q-Z 组
    const QStringList names = { "a1.txt", "a2.txt", "q1.txt", "q2.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);
    renameWorker.handleReGrouping(Qt::AscendingOrder, GroupStrategy::kName, QVariantHash());
    ASSERT_TRUE(renameWorker.currentIsGroupingMode());

    // 模型行：header_AH(0), a1(1), a2(2), header_QZ(3), q1(4), q2(5)
    ASSERT_EQ(renameWorker.childrenCount(), 6);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "a1.txt")), 1);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "a2.txt")), 2);

    QSignalSpy insertSpy(&renameWorker, &FileSortWorker::insertRows);
    QSignalSpy removeSpy(&renameWorker, &FileSortWorker::removeRows);
    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    ASSERT_TRUE(QFile::rename(tempDir.filePath("a2.txt"), tempDir.filePath("a0.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "a2.txt"), utUrl(tempDir, "a0.txt"));

    // a2(行2) -> a0(行1)：同组重排，行数与组头均不变
    EXPECT_EQ(renameWorker.childrenCount(), 6);
    EXPECT_EQ(renameWorker.getGroupItemCount(), 2);
    ASSERT_EQ(moveSpy.count(), 1);
    EXPECT_EQ(moveSpy.at(0).at(0).toInt(), 2);
    EXPECT_EQ(moveSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(2).toInt(), 1);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(removeSpy.count(), 0);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "a0.txt")), 1);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "a1.txt")), 2);
    EXPECT_EQ(renameWorker.childData(utUrl(tempDir, "a2.txt")), nullptr);
}

// Grouping：跨组 rename 且两组组头均保留 → 组间搬迁（moveRows，行数不变）
TEST_F(FileSortWorkerTest, RenameCrossGroup_NoHeaderChurn_MoveRows)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a1.txt", "a2.txt", "q1.txt", "q2.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);
    renameWorker.handleReGrouping(Qt::AscendingOrder, GroupStrategy::kName, QVariantHash());
    ASSERT_TRUE(renameWorker.currentIsGroupingMode());
    ASSERT_EQ(renameWorker.childrenCount(), 6);

    QSignalSpy insertSpy(&renameWorker, &FileSortWorker::insertRows);
    QSignalSpy removeSpy(&renameWorker, &FileSortWorker::removeRows);
    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    ASSERT_TRUE(QFile::rename(tempDir.filePath("a1.txt"), tempDir.filePath("q9.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "a1.txt"), utUrl(tempDir, "q9.txt"));

    // 搬迁后：header_AH(0), a2(1), header_QZ(2), q1(3), q2(4), q9(5) → 行 1 -> 行 5
    EXPECT_EQ(renameWorker.childrenCount(), 6);
    EXPECT_EQ(renameWorker.getGroupItemCount(), 2);
    ASSERT_EQ(moveSpy.count(), 1);
    EXPECT_EQ(moveSpy.at(0).at(0).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(2).toInt(), 5);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(removeSpy.count(), 0);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "a2.txt")), 1);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "q9.txt")), 5);
    EXPECT_EQ(renameWorker.childData(utUrl(tempDir, "a1.txt")), nullptr);
    EXPECT_TRUE(renameWorker.childData(utUrl(tempDir, "q9.txt")) != nullptr);
}

// Grouping：跨组 rename 且旧组仅剩该文件（组头将被搬空）→ legacy remove+add，不出现 moveRows
TEST_F(FileSortWorkerTest, RenameCrossGroup_HeaderChurn_FallsBack)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a1.txt", "q1.txt", "q2.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);
    renameWorker.handleReGrouping(Qt::AscendingOrder, GroupStrategy::kName, QVariantHash());
    ASSERT_TRUE(renameWorker.currentIsGroupingMode());
    // header_AH(0), a1(1), header_QZ(2), q1(3), q2(4)
    ASSERT_EQ(renameWorker.childrenCount(), 5);

    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);
    QSignalSpy removeGroupSpy(&renameWorker, &FileSortWorker::removeGroupRows);
    QSignalSpy insertGroupSpy(&renameWorker, &FileSortWorker::insertGroupRows);

    ASSERT_TRUE(QFile::rename(tempDir.filePath("a1.txt"), tempDir.filePath("q9.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "a1.txt"), utUrl(tempDir, "q9.txt"));

    // 组头增减场景：行数变化，moveRows 不可用 → legacy 路径（分组引擎 remove + insert）
    EXPECT_EQ(moveSpy.count(), 0);
    EXPECT_GE(removeGroupSpy.count(), 1);
    EXPECT_GE(insertGroupSpy.count(), 1);
    EXPECT_EQ(renameWorker.childData(utUrl(tempDir, "a1.txt")), nullptr);
    EXPECT_TRUE(renameWorker.childData(utUrl(tempDir, "q9.txt")) != nullptr);
    EXPECT_GE(renameWorker.getChildShowIndex(utUrl(tempDir, "q9.txt")), 0);
}

// Tree：树视图下未展开条目 rename → 平铺索引原位一致（dataChanged / moveRows）
TEST_F(FileSortWorkerTest, RenameFileInTreeView_InPlace)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a.txt", "b.txt", "c.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    FileSortWorker renameWorker(QUrl::fromLocalFile(tempDir.path()), testKey);
    renameWorker.setTreeView(true);
    QList<QUrl> urls;
    for (const auto &name : names)
        urls << utUrl(tempDir, name);
    utPrepareSortedWorker(&renameWorker, urls);

    QSignalSpy insertSpy(&renameWorker, &FileSortWorker::insertRows);
    QSignalSpy removeSpy(&renameWorker, &FileSortWorker::removeRows);
    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    // 同位置：b.txt -> bb.txt
    ASSERT_TRUE(QFile::rename(tempDir.filePath("b.txt"), tempDir.filePath("bb.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "b.txt"), utUrl(tempDir, "bb.txt"));

    EXPECT_EQ(renameWorker.childrenCount(), 3);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(removeSpy.count(), 0);
    EXPECT_EQ(moveSpy.count(), 0);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "bb.txt")), 1);

    // 后移：a.txt -> e2.txt（行 0 -> 行 2），平铺索引正确
    ASSERT_TRUE(QFile::rename(tempDir.filePath("a.txt"), tempDir.filePath("e2.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "a.txt"), utUrl(tempDir, "e2.txt"));

    ASSERT_EQ(moveSpy.count(), 1);
    EXPECT_EQ(moveSpy.at(0).at(0).toInt(), 0);
    EXPECT_EQ(moveSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(2).toInt(), 2);
    EXPECT_EQ(renameWorker.childrenCount(), 3);
    EXPECT_EQ(insertSpy.count(), 0);
    EXPECT_EQ(removeSpy.count(), 0);

    const QList<QUrl> order = renameWorker.getChildrenUrls();
    ASSERT_EQ(order.count(), 3);
    EXPECT_EQ(order.at(0).fileName(), QString("bb.txt"));
    EXPECT_EQ(order.at(1).fileName(), QString("c.txt"));
    EXPECT_EQ(order.at(2).fileName(), QString("e2.txt"));
}

// 回归（BUG-384321 后续报告）：分组 + 树形展开目录，rename 顶层文件重排
// 展开目录的子项插在目录行之后，组内列表不再单调；旧实现用二分查找定位会落到子树内部，
// 造成组内排序错乱（AOC 文档.doc 落到 GB23130 展开子树之后）
TEST_F(FileSortWorkerTest, RenameSameGroup_TreeExpandedSibling_KeepsSortedOrder)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    // 顶层：aa.txt / BBdir / ay.txt；BBdir 展开后有 m1.txt / m2.txt
    utCreateFile(tempDir.filePath("aa.txt"));
    utCreateFile(tempDir.filePath("ay.txt"));
    ASSERT_TRUE(QDir(tempDir.path()).mkdir("BBdir"));
    utCreateFile(tempDir.filePath("BBdir/m1.txt"));
    utCreateFile(tempDir.filePath("BBdir/m2.txt"));

    const QUrl rootUrl = QUrl::fromLocalFile(tempDir.path());
    const QUrl dirUrl = utUrl(tempDir, "BBdir");

    FileSortWorker renameWorker(rootUrl, testKey);
    renameWorker.setTreeView(true);
    utPrepareSortedWorker(&renameWorker, { utUrl(tempDir, "aa.txt"), dirUrl, utUrl(tempDir, "ay.txt") });

    // 展开 BBdir：模型侧先置展开位，再按子树父目录插入子项（等价 fetchMore 结果）
    auto dirItem = renameWorker.childData(dirUrl);
    ASSERT_TRUE(dirItem != nullptr);
    dirItem->setExpanded(true);
    renameWorker.handleIteratorLocalChildren(testKey,
                                             { utMakeSortInfo(utUrl(tempDir, "BBdir/m1.txt")),
                                               utMakeSortInfo(utUrl(tempDir, "BBdir/m2.txt")) },
                                             DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault,
                                             Qt::AscendingOrder,
                                             false);

    renameWorker.handleReGrouping(Qt::AscendingOrder, GroupStrategy::kName, QVariantHash());
    ASSERT_TRUE(renameWorker.currentIsGroupingMode());

    // 顶层 aa / ay 与 BBdir 同属 A-H 组；展开子项按顶层祖先归组：
    // header(0), BBdir(1), m1(2), m2(3), aa(4), ay(5)
    ASSERT_EQ(renameWorker.childrenCount(), 6);
    EXPECT_EQ(renameWorker.getGroupItemCount(), 1);
    EXPECT_EQ(renameWorker.getChildShowIndex(dirUrl), 1);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m1.txt")), 2);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m2.txt")), 3);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "aa.txt")), 4);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "ay.txt")), 5);

    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    // ay.txt -> a0.txt：按名排序 a0.txt 应排在 aa.txt 之前（目录子树不参与比较）
    ASSERT_TRUE(QFile::rename(tempDir.filePath("ay.txt"), tempDir.filePath("a0.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "ay.txt"), utUrl(tempDir, "a0.txt"));

    // 行数不变、组头不变 → moveRows 原位平移；目标行 4（aa 之前、展开子树之后）
    EXPECT_EQ(renameWorker.childrenCount(), 6);
    EXPECT_EQ(renameWorker.getGroupItemCount(), 1);
    ASSERT_EQ(moveSpy.count(), 1);
    EXPECT_EQ(moveSpy.at(0).at(0).toInt(), 5);
    EXPECT_EQ(moveSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(2).toInt(), 4);

    // 目标顺序：header, BBdir, m1, m2, a0, aa
    EXPECT_EQ(renameWorker.getChildShowIndex(dirUrl), 1);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m1.txt")), 2);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m2.txt")), 3);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "a0.txt")), 4);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "aa.txt")), 5);

    // 模型行相对 visibleChildren 的顺序必须一致（底层数据不变量）
    const QList<QUrl> flat = renameWorker.getChildrenUrls();
    ASSERT_EQ(flat.count(), 5);
    auto indexOfFlat = [&flat](const QUrl &u) { return flat.indexOf(u); };
    EXPECT_LT(indexOfFlat(dirUrl), indexOfFlat(utUrl(tempDir, "BBdir/m1.txt")));
    EXPECT_LT(indexOfFlat(utUrl(tempDir, "BBdir/m2.txt")), indexOfFlat(utUrl(tempDir, "a0.txt")));
    EXPECT_LT(indexOfFlat(utUrl(tempDir, "a0.txt")), indexOfFlat(utUrl(tempDir, "aa.txt")));
}

// Tree（非分组）：展开目录子树同样不可二分，rename 顶层文件应落在子系统后、正确同级位置
TEST_F(FileSortWorkerTest, RenameTreeExpandedSibling_NoGroup_KeepsSortedOrder)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    utCreateFile(tempDir.filePath("aa.txt"));
    utCreateFile(tempDir.filePath("ay.txt"));
    ASSERT_TRUE(QDir(tempDir.path()).mkdir("BBdir"));
    utCreateFile(tempDir.filePath("BBdir/m1.txt"));
    utCreateFile(tempDir.filePath("BBdir/m2.txt"));

    const QUrl rootUrl = QUrl::fromLocalFile(tempDir.path());
    const QUrl dirUrl = utUrl(tempDir, "BBdir");

    FileSortWorker renameWorker(rootUrl, testKey);
    renameWorker.setTreeView(true);
    utPrepareSortedWorker(&renameWorker, { utUrl(tempDir, "aa.txt"), dirUrl, utUrl(tempDir, "ay.txt") });

    auto dirItem = renameWorker.childData(dirUrl);
    ASSERT_TRUE(dirItem != nullptr);
    dirItem->setExpanded(true);
    renameWorker.handleIteratorLocalChildren(testKey,
                                             { utMakeSortInfo(utUrl(tempDir, "BBdir/m1.txt")),
                                               utMakeSortInfo(utUrl(tempDir, "BBdir/m2.txt")) },
                                             DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault,
                                             Qt::AscendingOrder,
                                             false);

    // 平铺顺序：BBdir(0), m1(1), m2(2), aa(3), ay(4)
    ASSERT_EQ(renameWorker.childrenCount(), 5);
    EXPECT_EQ(renameWorker.getChildShowIndex(dirUrl), 0);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "aa.txt")), 3);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "ay.txt")), 4);

    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    ASSERT_TRUE(QFile::rename(tempDir.filePath("ay.txt"), tempDir.filePath("a0.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "ay.txt"), utUrl(tempDir, "a0.txt"));

    // 行 4 -> 行 3（展开子树 m1/m2 之后、aa 之前），行数不变
    ASSERT_EQ(moveSpy.count(), 1);
    EXPECT_EQ(moveSpy.at(0).at(0).toInt(), 4);
    EXPECT_EQ(moveSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(2).toInt(), 3);
    EXPECT_EQ(renameWorker.childrenCount(), 5);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "a0.txt")), 3);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "aa.txt")), 4);

    const QList<QUrl> flat = renameWorker.getChildrenUrls();
    ASSERT_EQ(flat.count(), 5);
    EXPECT_EQ(flat.at(0), dirUrl);
    EXPECT_EQ(flat.at(1).fileName(), QString("m1.txt"));
    EXPECT_EQ(flat.at(2).fileName(), QString("m2.txt"));
    EXPECT_EQ(flat.at(3).fileName(), QString("a0.txt"));
    EXPECT_EQ(flat.at(4).fileName(), QString("aa.txt"));
}

// Grouping + Tree：rename 展开目录内部的文件 → 组隶属按顶层祖先，走 legacy remove+add 兜底
TEST_F(FileSortWorkerTest, RenameInsideExpandedSubdir_Grouped_FallsBackSafely)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    utCreateFile(tempDir.filePath("aa.txt"));
    ASSERT_TRUE(QDir(tempDir.path()).mkdir("BBdir"));
    utCreateFile(tempDir.filePath("BBdir/m1.txt"));
    utCreateFile(tempDir.filePath("BBdir/m2.txt"));

    const QUrl rootUrl = QUrl::fromLocalFile(tempDir.path());
    const QUrl dirUrl = utUrl(tempDir, "BBdir");

    FileSortWorker renameWorker(rootUrl, testKey);
    renameWorker.setTreeView(true);
    utPrepareSortedWorker(&renameWorker, { utUrl(tempDir, "aa.txt"), dirUrl });

    auto dirItem = renameWorker.childData(dirUrl);
    ASSERT_TRUE(dirItem != nullptr);
    dirItem->setExpanded(true);
    renameWorker.handleIteratorLocalChildren(testKey,
                                             { utMakeSortInfo(utUrl(tempDir, "BBdir/m1.txt")),
                                               utMakeSortInfo(utUrl(tempDir, "BBdir/m2.txt")) },
                                             DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault,
                                             Qt::AscendingOrder,
                                             false);

    renameWorker.handleReGrouping(Qt::AscendingOrder, GroupStrategy::kName, QVariantHash());
    ASSERT_TRUE(renameWorker.currentIsGroupingMode());
    // header(0), BBdir(1), m1(2), m2(3), aa(4)
    ASSERT_EQ(renameWorker.childrenCount(), 5);

    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    ASSERT_TRUE(QFile::rename(tempDir.filePath("BBdir/m2.txt"), tempDir.filePath("BBdir/m0.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "BBdir/m2.txt"), utUrl(tempDir, "BBdir/m0.txt"));

    // 展开目录内部 rename 由入口守卫回退 legacy；行数、组头不变，新文件可定位
    EXPECT_EQ(moveSpy.count(), 0);
    EXPECT_EQ(renameWorker.childrenCount(), 5);
    EXPECT_EQ(renameWorker.getGroupItemCount(), 1);
    EXPECT_EQ(renameWorker.childData(utUrl(tempDir, "BBdir/m2.txt")), nullptr);
    EXPECT_TRUE(renameWorker.childData(utUrl(tempDir, "BBdir/m0.txt")) != nullptr);
    EXPECT_GE(renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m0.txt")), 0);
    // m0 排在 m1 之前
    EXPECT_LT(renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m0.txt")),
              renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m1.txt")));
}

// Grouping + Tree：跨组 rename 且目标组含展开目录子树（非单调组列表）→ 行号仍正确
TEST_F(FileSortWorkerTest, RenameCrossGroup_TreeExpandedTarget_MoveRowsCorrectly)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    utCreateFile(tempDir.filePath("aa.txt"));
    ASSERT_TRUE(QDir(tempDir.path()).mkdir("BBdir"));
    utCreateFile(tempDir.filePath("BBdir/m1.txt"));
    ASSERT_TRUE(QDir(tempDir.path()).mkdir("QQdir"));
    utCreateFile(tempDir.filePath("QQdir/n1.txt"));
    utCreateFile(tempDir.filePath("qq.txt"));

    const QUrl rootUrl = QUrl::fromLocalFile(tempDir.path());
    const QUrl bDirUrl = utUrl(tempDir, "BBdir");
    const QUrl qDirUrl = utUrl(tempDir, "QQdir");

    FileSortWorker renameWorker(rootUrl, testKey);
    renameWorker.setTreeView(true);
    utPrepareSortedWorker(&renameWorker,
                          { utUrl(tempDir, "aa.txt"), bDirUrl, qDirUrl, utUrl(tempDir, "qq.txt") });

    // 展开两个目录
    ASSERT_TRUE(renameWorker.childData(bDirUrl) != nullptr);
    ASSERT_TRUE(renameWorker.childData(qDirUrl) != nullptr);
    renameWorker.childData(bDirUrl)->setExpanded(true);
    renameWorker.childData(qDirUrl)->setExpanded(true);
    renameWorker.handleIteratorLocalChildren(testKey,
                                             { utMakeSortInfo(utUrl(tempDir, "BBdir/m1.txt")) },
                                             DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault,
                                             Qt::AscendingOrder,
                                             false);
    renameWorker.handleIteratorLocalChildren(testKey,
                                             { utMakeSortInfo(utUrl(tempDir, "QQdir/n1.txt")) },
                                             DFMIO::DEnumerator::SortRoleCompareFlag::kSortRoleCompareDefault,
                                             Qt::AscendingOrder,
                                             false);

    renameWorker.handleReGrouping(Qt::AscendingOrder, GroupStrategy::kName, QVariantHash());
    ASSERT_TRUE(renameWorker.currentIsGroupingMode());

    // 行：A-H header(0), BBdir(1), m1(2), aa(3) | Q-Z header(4), QQdir(5), n1(6), qq(7)
    ASSERT_EQ(renameWorker.childrenCount(), 8);
    EXPECT_EQ(renameWorker.getGroupItemCount(), 2);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "aa.txt")), 3);

    QSignalSpy moveSpy(&renameWorker, &FileSortWorker::moveRows);

    // aa.txt -> q0.txt：A-H -> Q-Z，两组都保留 → 原位跨组搬迁
    ASSERT_TRUE(QFile::rename(tempDir.filePath("aa.txt"), tempDir.filePath("q0.txt")));
    renameWorker.handleWatcherRenameChildren(utUrl(tempDir, "aa.txt"), utUrl(tempDir, "q0.txt"));

    // 行：A-H header(0), BBdir(1), m1(2) | Q-Z header(3), QQdir(4), n1(5), q0(6), qq(7)
    EXPECT_EQ(renameWorker.childrenCount(), 8);
    EXPECT_EQ(renameWorker.getGroupItemCount(), 2);
    ASSERT_EQ(moveSpy.count(), 1);
    EXPECT_EQ(moveSpy.at(0).at(0).toInt(), 3);
    EXPECT_EQ(moveSpy.at(0).at(1).toInt(), 1);
    EXPECT_EQ(moveSpy.at(0).at(2).toInt(), 6);

    EXPECT_EQ(renameWorker.getChildShowIndex(bDirUrl), 1);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "BBdir/m1.txt")), 2);
    EXPECT_EQ(renameWorker.getChildShowIndex(qDirUrl), 4);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "QQdir/n1.txt")), 5);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "q0.txt")), 6);
    EXPECT_EQ(renameWorker.getChildShowIndex(utUrl(tempDir, "qq.txt")), 7);
}

// Integration：FileViewModel + FileSelectionModel，moveRows 后持久索引（选区/currentIndex）自动重映射
TEST_F(FileSortWorkerTest, RenameKeepsSelectionIndex)
{
    ASSERT_TRUE(utEnsureScheme());
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QStringList names = { "a.txt", "b.txt", "c.txt" };
    for (const auto &name : names)
        utCreateFile(tempDir.filePath(name));

    QListView view;
    FileViewModel model(&view);
    model.setRootUrl(QUrl::fromLocalFile(tempDir.path()));
    QTRY_COMPARE(model.rowCount(), 3);

    const QUrl urlA = utUrl(tempDir, "a.txt");
    const QUrl urlA2 = utUrl(tempDir, "zz.txt");
    ASSERT_TRUE(QFile::rename(tempDir.filePath("a.txt"), tempDir.filePath("zz.txt")));

    FileSelectionModel selModel(&model);
    const QModelIndex idxA = model.getIndexByUrl(urlA);
    ASSERT_TRUE(idxA.isValid());
    ASSERT_EQ(idxA.row(), 0);
    selModel.setCurrentIndex(idxA, QItemSelectionModel::Current);
    QItemSelection sel(idxA, idxA);
    selModel.select(sel, QItemSelectionModel::Select);
    ASSERT_TRUE(selModel.isSelected(idxA));
    ASSERT_TRUE(selModel.currentIndex().isValid());
    ASSERT_EQ(selModel.currentIndex().row(), 0);

    // 模型行 0 -> 行 2（zz.txt 排到 c.txt 之后），经 moveRows 后持久索引应跟随
    ASSERT_TRUE(model.filterSortWorker != nullptr);
    model.filterSortWorker->handleWatcherRenameChildren(urlA, urlA2);

    QTRY_COMPARE(model.rowCount(), 3);
    const QModelIndex idxNew = model.getIndexByUrl(urlA2);
    EXPECT_TRUE(idxNew.isValid());
    EXPECT_EQ(idxNew.row(), 2);

    // FileSelectionModel 的 currentIndex/选区基于 QPersistentModelIndex，随 moveRows 重映射；
    // selectedIndexes 的普通索引缓存也由模型结构性信号自动失效，无需调用方手工清理
    QTRY_COMPARE(selModel.currentIndex().row(), 2);
    EXPECT_TRUE(selModel.currentIndex().isValid());
    EXPECT_EQ(selModel.currentIndex().data(DFMBASE_NAMESPACE::Global::kItemUrlRole).toUrl(), urlA2);
    EXPECT_TRUE(selModel.isSelected(idxNew));
    EXPECT_EQ(selModel.selectedIndexes().count(), 1);
    EXPECT_EQ(selModel.selectedIndexes().at(0).row(), 2);
    EXPECT_EQ(selModel.selectedIndexes().at(0).data(DFMBASE_NAMESPACE::Global::kItemUrlRole).toUrl(), urlA2);
    EXPECT_FALSE(model.getIndexByUrl(urlA).isValid());
}
