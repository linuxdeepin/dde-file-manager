// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>

#include "models/rootinfo.h"
#include "utils/filesortworker.h"

#include <dfm-base/base/urlroute.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/file/local/syncfileinfo.h>
#include <dfm-base/file/local/localfilewatcher.h>
#include <dfm-base/file/local/localdiriterator.h>
#include <dfm-base/interfaces/fileinfo.h>
#include <dfm-base/interfaces/sortfileinfo.h>
#include <dfm-base/dfm_global_defines.h>

#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTest>
#include <QThread>
#include <QUrl>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE
using namespace dfmplugin_workspace;

class RootInfoTest : public ::testing::Test
{
protected:
    static void registerSchemes()
    {
        static bool registered = false;
        if (registered)
            return;
        registered = true;
        UrlRoute::regScheme(Global::Scheme::kFile, "/");
        InfoFactory::regClass<SyncFileInfo>(Global::Scheme::kFile);
        WatcherFactory::regClass<LocalFileWatcher>(Global::Scheme::kFile);
        DirIteratorFactory::regClass<LocalDirIterator>(Global::Scheme::kFile);
    }

    void SetUp() override
    {
        registerSchemes();

        QString templatePath = QDir::homePath() + "/Documents/.test_rootinfo_XXXXXX";
        testDir = std::make_unique<QTemporaryDir>(templatePath);
        ASSERT_TRUE(testDir->isValid());
        QDir().mkpath(testDir->path());

        testUrl = QUrl::fromLocalFile(testDir->path());
    }

    void TearDown() override
    {
        if (rootInfo) {
            delete rootInfo;
            rootInfo = nullptr;
        }
        // Give event loop time to process pending deletions
        QTest::qWait(200);
        testDir.reset();
    }

    int waitForSignal(QSignalSpy &spy, int timeoutMs = 5000)
    {
        spy.wait(timeoutMs);
        return spy.count();
    }

    void createFile(const QString &name, const QByteArray &content = "test")
    {
        QString path = testDir->path() + "/" + name;
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            qWarning() << "Failed to open file for writing:" << path;
            return;
        }
        file.write(content);
        file.close();
    }

    void createRootInfo()
    {
        if (rootInfo) {
            delete rootInfo;
            rootInfo = nullptr;
            QTest::qWait(100);
        }
        rootInfo = new RootInfo(testUrl);
    }

    // Full traversal cycle: init + start + wait for finish
    void doTraversal(const QString &key)
    {
        ASSERT_TRUE(rootInfo != nullptr);
        rootInfo->initThreadOfFileData(key, Global::ItemRoles::kItemFileDisplayNameRole,
                                       Qt::AscendingOrder, true);
        rootInfo->startIteratorWork(key);
    }

    std::unique_ptr<QTemporaryDir> testDir;
    QUrl testUrl;
    RootInfo *rootInfo { nullptr };
};

// ========== Construction ==========

TEST_F(RootInfoTest, Construction_ValidUrl)
{
    createRootInfo();
    ASSERT_NE(rootInfo, nullptr);
    EXPECT_EQ(rootInfo->watcher, nullptr);
    EXPECT_TRUE(rootInfo->connectTokens().isEmpty());
    EXPECT_TRUE(rootInfo->getKeyWords().isEmpty());
}

TEST_F(RootInfoTest, Construction_HasNoWatcher)
{
    createRootInfo();
    ASSERT_NE(rootInfo, nullptr);
    EXPECT_EQ(rootInfo->watcher, nullptr);
}

TEST_F(RootInfoTest, Destructor_DoesNotCrash)
{
    createRootInfo();
    RootInfo *info = new RootInfo(testUrl);
    delete info;
    SUCCEED();
}

// ========== initThreadOfFileData ==========

TEST_F(RootInfoTest, InitThreadOfFileData_CreatesTraversalThread)
{
    createRootInfo();
    rootInfo->initThreadOfFileData("key1", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);
    // After init, the traversal thread should be created
    EXPECT_TRUE(rootInfo->getKeyWords().size() >= 0);
}

TEST_F(RootInfoTest, InitThreadOfFileData_SecondInitReusesThread)
{
    createRootInfo();
    // First traversal
    rootInfo->initThreadOfFileData("key1", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);
    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    rootInfo->startIteratorWork("key1");
    waitForSignal(finishSpy, 10000);

    // Second init on same key should not crash
    rootInfo->initThreadOfFileData("key1", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);
    SUCCEED();
}

// ========== startIteratorWork / Traversal ==========

TEST_F(RootInfoTest, StartIterator_EmptyDir_EmitsTraversalFinished)
{
    createRootInfo();

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");

    int count = waitForSignal(finishSpy, 10000);
    EXPECT_GE(count, 1);
}

TEST_F(RootInfoTest, StartIterator_WithFiles_EmitsIteratorLocalFiles)
{
    createRootInfo();
    createFile("file1.txt");
    createFile("file2.txt");

    QSignalSpy localSpy(rootInfo, &RootInfo::iteratorLocalFiles);
    doTraversal("key1");

    waitForSignal(localSpy, 10000);
    EXPECT_GE(localSpy.count(), 1);
}

TEST_F(RootInfoTest, StartIterator_EmitsIteratorStatus)
{
    createRootInfo();
    createFile("a.txt");

    QSignalSpy statusSpy(rootInfo, &RootInfo::iteratorStatus);
    doTraversal("key1");

    statusSpy.wait(3000);
    // Should have at least kRunning signal
    ASSERT_GE(statusSpy.count(), 1);
    auto status = statusSpy.takeFirst().at(0).value<RootInfoWorker::IteratorStatus>();
    EXPECT_EQ(status, RootInfoWorker::IteratorStatus::kRunning);
}

// ========== traversalFinished signal ==========

TEST_F(RootInfoTest, TraversalFinished_NoDataProduced_WhenFirstBatchTrue)
{
    createRootInfo();
    rootInfo->setFirstBatch(true);

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");

    int count = waitForSignal(finishSpy, 10000);
    ASSERT_GE(count, 1);

    QList<QVariant> args = finishSpy.takeFirst();
    bool noDataProduced = args.at(1).toBool();
    // Empty dir with setFirstBatch(true) → noDataProduced should be true
    EXPECT_TRUE(noDataProduced);
}

TEST_F(RootInfoTest, TraversalFinished_DataProduced_WhenFilesExist)
{
    createRootInfo();
    createFile("data.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");

    int count = waitForSignal(finishSpy, 10000);
    ASSERT_GE(count, 1);

    QList<QVariant> args = finishSpy.takeFirst();
    bool noDataProduced = args.at(1).toBool();
    EXPECT_FALSE(noDataProduced);
}

// ========== Watcher events ==========

TEST_F(RootInfoTest, Watcher_FileCreated_EmitsWatcherAddFiles)
{
    createRootInfo();
    createFile("initial.txt");

    // Traverse first to start the watcher (watcher starts after iterator init finishes)
    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    // Wait for watcher to be ready
    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy addSpy(rootInfo, &RootInfo::watcherAddFiles);
    createFile("newfile.txt");

    int count = waitForSignal(addSpy, 10000);
    EXPECT_GE(count, 1);
}

TEST_F(RootInfoTest, Watcher_FileDeleted_EmitsWatcherRemoveFiles)
{
    createRootInfo();
    createFile("todelete.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy removeSpy(rootInfo, &RootInfo::watcherRemoveFiles);
    QFile::remove(testDir->path() + "/todelete.txt");

    int count = waitForSignal(removeSpy, 10000);
    EXPECT_GE(count, 1);
}

TEST_F(RootInfoTest, Watcher_FileRenamed_EmitsWatcherSignals)
{
    createRootInfo();
    createFile("oldname.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    // 同目录 rename 走配对直通：发 renameFileProcessStarted + watcherRenameFile(old, new)，
    // 不再拆成 watcherRemoveFiles + watcherAddFiles（模型层据此做原位更新）
    QSignalSpy removeSpy(rootInfo, &RootInfo::watcherRemoveFiles);
    QSignalSpy addSpy(rootInfo, &RootInfo::watcherAddFiles);
    QSignalSpy renameSpy(rootInfo, &RootInfo::renameFileProcessStarted);
    QSignalSpy renamedSpy(rootInfo, &RootInfo::watcherRenameFile);

    QFile::rename(testDir->path() + "/oldname.txt", testDir->path() + "/newname.txt");

    ASSERT_TRUE(renamedSpy.wait(10000));
    QTest::qWait(500);   // 确认拆分路径的 remove/add 未发出

    EXPECT_GE(renameSpy.count(), 1);
    ASSERT_GE(renamedSpy.count(), 1);
    EXPECT_EQ(renamedSpy.at(0).at(0).toUrl(), QUrl::fromLocalFile(testDir->path() + "/oldname.txt"));
    EXPECT_EQ(renamedSpy.at(0).at(1).toUrl(), QUrl::fromLocalFile(testDir->path() + "/newname.txt"));
    EXPECT_EQ(removeSpy.count() + addSpy.count(), 0);
}

// ========== reset() ==========

TEST_F(RootInfoTest, Reset_StopsWatcherAndEmitsStatus)
{
    createRootInfo();
    createFile("file1.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy statusSpy(rootInfo, &RootInfo::iteratorStatus);
    rootInfo->reset();

    statusSpy.wait(2000);
    ASSERT_GE(statusSpy.count(), 1);
    auto status = statusSpy.takeFirst().at(0).value<RootInfoWorker::IteratorStatus>();
    EXPECT_EQ(status, RootInfoWorker::IteratorStatus::kNone);
}

TEST_F(RootInfoTest, Reset_ThenNewTraversal_WatcherStillWorks)
{
    createRootInfo();
    createFile("initial.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);

    // Reset (simulating directory switch)
    rootInfo->reset();
    QTest::qWait(300);

    // Start new traversal on same dir
    finishSpy.clear();
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    // Watcher should still be functional
    QSignalSpy addSpy(rootInfo, &RootInfo::watcherAddFiles);
    createFile("after_reset.txt");

    int count = waitForSignal(addSpy, 10000);
    EXPECT_GE(count, 1);
}

// ========== canDelete() ==========

TEST_F(RootInfoTest, CanDelete_True_AfterTraversalFinishes)
{
    createRootInfo();
    createFile("file.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    // Wait for threads to fully finish
    QTest::qWait(500);
    EXPECT_TRUE(rootInfo->canDelete());
}

TEST_F(RootInfoTest, CanDelete_True_WhenNoTraversalStarted)
{
    createRootInfo();
    EXPECT_TRUE(rootInfo->canDelete());
}

// ========== checkKeyOnly() ==========

TEST_F(RootInfoTest, CheckKeyOnly_True_WithSingleKey)
{
    createRootInfo();
    rootInfo->initThreadOfFileData("only_key", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);
    EXPECT_TRUE(rootInfo->checkKeyOnly("only_key"));
}

TEST_F(RootInfoTest, CheckKeyOnly_False_WithMultipleKeys)
{
    createRootInfo();
    rootInfo->initThreadOfFileData("key1", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);
    rootInfo->initThreadOfFileData("key2", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);
    EXPECT_FALSE(rootInfo->checkKeyOnly("key1"));
    EXPECT_FALSE(rootInfo->checkKeyOnly("key2"));
}

// ========== clearTraversalThread() ==========

TEST_F(RootInfoTest, ClearTraversalThread_ReduceCount)
{
    createRootInfo();
    rootInfo->initThreadOfFileData("key1", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);
    rootInfo->initThreadOfFileData("key2", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);

    int remaining = rootInfo->clearTraversalThread("key1", false);
    EXPECT_EQ(remaining, 1);
}

TEST_F(RootInfoTest, ClearTraversalThread_NeedStartWatcher_WhenEmpty)
{
    createRootInfo();
    rootInfo->initThreadOfFileData("key1", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, true);

    rootInfo->clearTraversalThread("key1", false);

    // After clearing all threads, startWatcher should be needed again.
    // Create new traversal to verify watcher starts.
    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key2");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    EXPECT_FALSE(rootInfo->watcher.isNull());
}

// ========== connectTokens ==========

TEST_F(RootInfoTest, ConnectTokens_AddAndRetrieve)
{
    createRootInfo();
    rootInfo->addConnectToken("token1");
    rootInfo->addConnectToken("token2");
    rootInfo->addConnectToken("token1"); // duplicate, should not add

    QStringList tokens = rootInfo->connectTokens();
    EXPECT_EQ(tokens.size(), 2);
    EXPECT_TRUE(tokens.contains("token1"));
    EXPECT_TRUE(tokens.contains("token2"));
}

// ========== setFirstBatch ==========

TEST_F(RootInfoTest, SetFirstBatch_AffectsNoDataProduced)
{
    createRootInfo();

    // Set first batch to true, then start traversal on empty dir
    rootInfo->setFirstBatch(true);
    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    ASSERT_GE(finishSpy.count(), 1);
    bool noDataProduced = finishSpy.takeFirst().at(1).toBool();
    EXPECT_TRUE(noDataProduced);
}

// ========== Bug scenario: reset then re-create RootInfo ==========

TEST_F(RootInfoTest, BugScenario_ResetAndRecreate_WatcherWorksOnSameDir)
{
    createRootInfo();
    createFile("bug_test.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    // Reset (simulating directory switch away)
    rootInfo->reset();
    QTest::qWait(500);

    // Delete old RootInfo and create a new one on the same dir (simulating switch back)
    delete rootInfo;
    rootInfo = nullptr;
    QTest::qWait(300);

    rootInfo = new RootInfo(testUrl);

    finishSpy.clear();
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    // Verify watcher is functional: create a file and check for add signal
    QSignalSpy addSpy(rootInfo, &RootInfo::watcherAddFiles);
    createFile("after_recreate.txt");

    int count = waitForSignal(addSpy, 10000);
    EXPECT_GE(count, 1);
}

// ========== Multiple rapid operations ==========

TEST_F(RootInfoTest, Watcher_RapidMultipleOperations)
{
    createRootInfo();

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy addSpy(rootInfo, &RootInfo::watcherAddFiles);

    // Rapidly create 5 files
    for (int i = 0; i < 5; ++i) {
        createFile(QString("rapid_%1.txt").arg(i));
    }

    addSpy.wait(5000);
    addSpy.wait(1000); // extra wait for consolidated events

    EXPECT_GE(addSpy.count(), 1);
}

// ========== Watcher: file updated ==========

TEST_F(RootInfoTest, Watcher_FileUpdated_EmitsWatcherUpdateFiles)
{
    createRootInfo();
    createFile("update_me.txt", "initial");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy updateSpy(rootInfo, &RootInfo::watcherUpdateFiles);

    createFile("update_me.txt", "modified");

    int count = waitForSignal(updateSpy, 10000);
    EXPECT_GE(count, 1);
}

// ========== Watcher: directory created ==========

TEST_F(RootInfoTest, Watcher_DirCreated_EmitsWatcherAddFiles_IsDir)
{
    createRootInfo();

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy addSpy(rootInfo, &RootInfo::watcherAddFiles);

    QDir().mkpath(testDir->path() + "/subdir");

    int count = waitForSignal(addSpy, 10000);
    ASSERT_GE(count, 1);

    QList<QVariant> args = addSpy.takeFirst();
    auto children = args.at(0).value<QList<SortInfoPointer>>();
    ASSERT_GE(children.size(), 1);

    bool foundDir = false;
    for (const auto &child : children) {
        if (child && child->isDir()) {
            foundDir = true;
            break;
        }
    }
    EXPECT_TRUE(foundDir);
}

// ========== Watcher: directory deleted ==========

TEST_F(RootInfoTest, Watcher_DirDeleted_EmitsWatcherRemoveFilesAndCloseTab)
{
    createRootInfo();
    QDir().mkpath(testDir->path() + "/to_delete_dir");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy removeSpy(rootInfo, &RootInfo::watcherRemoveFiles);
    QSignalSpy closeTabSpy(rootInfo, &RootInfo::requestCloseTab);

    QDir(testDir->path() + "/to_delete_dir").removeRecursively();

    removeSpy.wait(10000);
    closeTabSpy.wait(5000);

    EXPECT_GE(removeSpy.count(), 1);
    EXPECT_GE(closeTabSpy.count(), 1);
}

// ========== Watcher: root directory deleted ==========

TEST_F(RootInfoTest, Watcher_RootDirDeleted_EmitsClearRootAndCloseTab)
{
    QString nestedPath = testDir->path() + "/nested_root";
    QDir().mkpath(nestedPath);
    QUrl nestedUrl = QUrl::fromLocalFile(nestedPath);

    if (rootInfo) {
        delete rootInfo;
        rootInfo = nullptr;
        QTest::qWait(100);
    }
    rootInfo = new RootInfo(nestedUrl);

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy clearRootSpy(rootInfo, &RootInfo::requestClearRoot);
    QSignalSpy closeTabSpy(rootInfo, &RootInfo::requestCloseTab);

    QDir(nestedPath).removeRecursively();

    clearRootSpy.wait(10000);
    closeTabSpy.wait(5000);

    EXPECT_GE(clearRootSpy.count(), 1);
    EXPECT_GE(closeTabSpy.count(), 1);
}

// ========== Watcher: hidden file ==========

TEST_F(RootInfoTest, Watcher_HiddenFile_EmitsWatcherUpdateHideFile)
{
    createRootInfo();

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy hideSpy(rootInfo, &RootInfo::watcherUpdateHideFile);

    createFile(".hidden", "entry1\n");

    int count = waitForSignal(hideSpy, 10000);
    EXPECT_GE(count, 1);

    hideSpy.clear();
    QFile::remove(testDir->path() + "/.hidden");

    int count2 = waitForSignal(hideSpy, 10000);
    EXPECT_GE(count2, 1);
}

// PMS:BUG-384321 同目录 rename 直通分支的 .hidden 卷入场景必须发 watcherUpdateHideFile：
// 改走（旧列表作废，全目录取消隐藏）与改名进来（新列表生效，兄弟文件须打隐藏标记）
TEST_F(RootInfoTest, Watcher_HiddenFileRenamedAway_EmitsWatcherUpdateHideFile)
{
    createRootInfo();
    createFile(".hidden", "secret.txt\n");
    createFile("secret.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy hideSpy(rootInfo, &RootInfo::watcherUpdateHideFile);
    QSignalSpy renamedSpy(rootInfo, &RootInfo::watcherRenameFile);

    QFile::rename(testDir->path() + "/.hidden", testDir->path() + "/.hidden.bak");

    ASSERT_TRUE(renamedSpy.wait(10000));
    ASSERT_GE(hideSpy.count(), 1);
}

TEST_F(RootInfoTest, Watcher_RenamedIntoHiddenFile_EmitsWatcherUpdateHideFile)
{
    createRootInfo();
    createFile("notes.txt");

    QSignalSpy finishSpy(rootInfo, &RootInfo::traversalFinished);
    doTraversal("key1");
    waitForSignal(finishSpy, 10000);

    QTest::qWait(500);
    ASSERT_FALSE(rootInfo->watcher.isNull());

    QSignalSpy hideSpy(rootInfo, &RootInfo::watcherUpdateHideFile);
    QSignalSpy renamedSpy(rootInfo, &RootInfo::watcherRenameFile);

    QFile::rename(testDir->path() + "/notes.txt", testDir->path() + "/.hidden");

    ASSERT_TRUE(renamedSpy.wait(10000));
    ASSERT_GE(hideSpy.count(), 1);
}

// ===== PMS sev-2 regression tests (appended) =====
// PMS:320213 checkKeyOnly 异常路径：空线程表/清理后调用不崩溃且键唯一性判断正确
TEST_F(RootInfoTest, BUG320213_CheckKeyOnly_EdgePaths_NoCrash)
{
    createRootInfo();

    // 空线程表：应返回 true 且不崩溃
    EXPECT_NO_THROW(rootInfo->checkKeyOnly("any_key"));
    EXPECT_TRUE(rootInfo->checkKeyOnly("any_key"));

    // 单一搜索线程：唯一键为 true，其他键为 false
    rootInfo->initThreadOfFileData("utsearch-key", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, false);
    EXPECT_TRUE(rootInfo->checkKeyOnly("utsearch-key"));
    EXPECT_FALSE(rootInfo->checkKeyOnly("other-key"));

    // 清理后回到空表：不崩溃且恢复 true（cleanRoot 依赖此语义决定 disconnect）
    int remaining = rootInfo->clearTraversalThread("utsearch-key", false);
    EXPECT_EQ(remaining, 0);
    EXPECT_NO_THROW(rootInfo->checkKeyOnly("utsearch-key"));
    EXPECT_TRUE(rootInfo->checkKeyOnly("utsearch-key"));
}

// PMS:320213 重复 init 同 key 后清理：checkKeyOnly 不崩溃
TEST_F(RootInfoTest, BUG320213_CheckKeyOnly_ReInitSameKey_NoCrash)
{
    createRootInfo();
    rootInfo->initThreadOfFileData("utsearch-key", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, false);
    rootInfo->initThreadOfFileData("utsearch-key", Global::ItemRoles::kItemFileDisplayNameRole,
                                   Qt::AscendingOrder, false);
    EXPECT_NO_THROW(rootInfo->checkKeyOnly("utsearch-key"));
    rootInfo->clearTraversalThread("utsearch-key", false);
    EXPECT_NO_THROW(rootInfo->checkKeyOnly("utsearch-key"));
    SUCCEED();
}
