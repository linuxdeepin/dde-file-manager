// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <gtest/gtest.h>
#include <QTemporaryDir>
#include <QFile>
#include <QSignalSpy>
#include <QUrl>
#include <QCoreApplication>
#include <QEventLoop>
#include <QGuiApplication>

#include "stubext.h"

#include "fileoperationsevent/trashfileeventreceiver.h"
#include "fileoperations/filecopymovejob.h"
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/file/local/syncfileinfo.h>
#include <dfm-base/file/local/asyncfileinfo.h>
#include <dfm-base/base/urlroute.h>
#include <dfm-base/utils/dialogmanager.h>
#include <dfm-base/utils/systempathutil.h>
#include <dfm-base/utils/fileutils.h>
#include <dfm-base/utils/windowutils.h>
#include <dfm-base/base/application/application.h>
#include <dfm-io/denumerator.h>
#include <dfm-framework/event/event.h>

DFMBASE_USE_NAMESPACE
DPFILEOPERATIONS_USE_NAMESPACE

class TestTrashFileEventReceiver : public testing::Test
{
protected:
    void SetUp() override
    {
        stub.clear();

        // Register file info factories
        UrlRoute::regScheme(Global::Scheme::kFile, "/");
        InfoFactory::regClass<SyncFileInfo>(Global::Scheme::kFile);

        // Create temporary directory
        tempDir = std::make_unique<QTemporaryDir>();
        ASSERT_TRUE(tempDir->isValid());

        receiver = TrashFileEventReceiver::instance();
    }

    void TearDown() override
    {
        stub.clear();
        tempDir.reset();
    }

    /*!\
     * \brief Create a temporary test file
     */
    QUrl createTestFile(const QString &fileName)
    {
        QString filePath = tempDir->path() + "/" + fileName;
        QFile file(filePath);
        file.open(QIODevice::WriteOnly);
        file.write("test content");
        file.close();

        return QUrl::fromLocalFile(filePath);
    }

    stub_ext::StubExt stub;
    std::unique_ptr<QTemporaryDir> tempDir;
    TrashFileEventReceiver *receiver { nullptr };
};

// ========== TrashFileEventReceiver::instance() Tests ==========

TEST_F(TestTrashFileEventReceiver, Instance_ReturnsSingleton)
{
    TrashFileEventReceiver *instance1 = TrashFileEventReceiver::instance();
    TrashFileEventReceiver *instance2 = TrashFileEventReceiver::instance();

    EXPECT_EQ(instance1, instance2);
    EXPECT_NE(instance1, nullptr);
}

// ========== TrashFileEventReceiver::doMoveToTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, DoMoveToTrash_EmptySourceList)
{
    QList<QUrl> emptySources;

    auto handle = receiver->doMoveToTrash(0, emptySources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    EXPECT_EQ(handle, nullptr);
}

TEST_F(TestTrashFileEventReceiver, DoMoveToTrash_HandledByOtherPlugin)
{
    int execRet = QDialog::Rejected;
    stub.set_lamda(VADDR(QDialog, exec), [&] { __DBG_STUB_INVOKE__ return execRet; });

    // 注册 hook 事件类型并 follow 一个"已处理"监听器：用例本意即验证
    // hook 命中时 doMoveToTrash 直接返回 nullptr。per-plugin 测试二进制未加载
    // 声明该 hook 的插件库，容器/无插件环境下 dpfHookSequence->run 恒返回 false
    // 而落入真实 move-to-trash 返回非空 handle（#1175 实测假失败）。
    dpf::Event::instance()->registerEventType(dpf::EventStratege::kHook,
                                              "dfmplugin_fileoperations",
                                              "hook_Operation_MoveToTrash");
    struct Listener : public QObject {
        bool handle(const quint64, const QList<QUrl> &,
                    const DFMBASE_NAMESPACE::AbstractJobHandler::JobFlags) { return true; }
    } listener;
    ASSERT_TRUE(dpfHookSequence->follow("dfmplugin_fileoperations", "hook_Operation_MoveToTrash",
                                        &listener, &Listener::handle));

    QUrl testFile = createTestFile("test.txt");
    QList<QUrl> sources = { testFile };

    auto handle = receiver->doMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    EXPECT_EQ(handle, nullptr);

    // 必须 unfollow：listener 是栈上对象，用例结束后 hook 序列里残留悬空指针，
    // 且返回 true 的监听器会把本二进制后续所有 doMoveToTrash 用例（新增的
    // Wayland/X11 ×4，#1610 实测全部失败）在 hook 处拦截提前返回 nullptr。
    dpfHookSequence->unfollow("dfmplugin_fileoperations", "hook_Operation_MoveToTrash",
                              &listener, &Listener::handle);
}

TEST_F(TestTrashFileEventReceiver, DoMoveToTrash_SystemPathBlocked)
{
    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&DialogManager::showDeleteSystemPathWarnDialog, [](DialogManager *, quint64) {
        __DBG_STUB_INVOKE__
    });

    QUrl testFile = createTestFile("system.txt");
    QList<QUrl> sources = { testFile };

    auto handle = receiver->doMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    EXPECT_EQ(handle, nullptr);
}

TEST_F(TestTrashFileEventReceiver, DoMoveToTrash_UserCancelsDialog)
{
    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    // Other suites may have initialized the DSettings backend, syncing the
    // template default (false) into the process-wide generic setting, which
    // would skip the confirm dialog entirely. Force it on.
    stub.set_lamda(&Application::genericAttribute, [](Application::GenericAttribute ga) -> QVariant {
        __DBG_STUB_INVOKE__
        return ga == Application::kShowDeleteConfirmDialog ? QVariant(true) : QVariant();
    });

    stub.set_lamda(&DialogManager::showNormalDeleteConfirmDialog, []() -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Rejected;
    });

    QUrl testFile = createTestFile("cancel.txt");
    QList<QUrl> sources = { testFile };

    auto handle = receiver->doMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    EXPECT_EQ(handle, nullptr);
}

// ========== TrashFileEventReceiver::doRestoreFromTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, DoRestoreFromTrash_EmptySourceList)
{
    QList<QUrl> emptySources;
    QUrl target = QUrl::fromLocalFile(tempDir->path());

    auto handle = receiver->doRestoreFromTrash(0, emptySources, target, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    EXPECT_EQ(handle, nullptr);
}

// ========== TrashFileEventReceiver::doCopyFromTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, DoCopyFromTrash_EmptySourceList)
{
    QList<QUrl> emptySources;
    QUrl target = QUrl::fromLocalFile(tempDir->path());

    auto handle = receiver->doCopyFromTrash(0, emptySources, target, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    EXPECT_EQ(handle, nullptr);
}

TEST_F(TestTrashFileEventReceiver, DoCopyFromTrash_ValidSources)
{
    stub.set_lamda(&FileCopyMoveJob::copyFromTrash, [](FileCopyMoveJob *, const QList<QUrl> &, const QUrl &, AbstractJobHandler::JobFlags) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl source = QUrl::fromLocalFile("/tmp/.Trash/test.txt");
    QUrl target = QUrl::fromLocalFile(tempDir->path());
    QList<QUrl> sources = { source };

    auto handle = receiver->doCopyFromTrash(0, sources, target, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    EXPECT_NE(handle, nullptr);
}

// ========== TrashFileEventReceiver::doCleanTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, DoCleanTrash_UserCancelsDialog)
{
    stub.set_lamda(&DialogManager::showDeleteFilesDialog, []() -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Rejected;
    });

    QUrl trashFile = QUrl::fromLocalFile("/tmp/.Trash/test.txt");
    QList<QUrl> sources = { trashFile };

    auto handle = receiver->doCleanTrash(0, sources, AbstractJobHandler::DeleteDialogNoticeType::kEmptyTrash, nullptr, true);

    EXPECT_EQ(handle, nullptr);
}

TEST_F(TestTrashFileEventReceiver, DoCleanTrash_EmptySourcesStartsAsync)
{
    // Empty sources should trigger async counting
    QList<QUrl> emptySources;

    stub.set_lamda(&DialogManager::showClearTrashDialog, [](DialogManager *, quint64) -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    auto handle = receiver->doCleanTrash(0, emptySources, AbstractJobHandler::DeleteDialogNoticeType::kEmptyTrash, nullptr, false);

    // Should return nullptr and start async operation
    EXPECT_EQ(handle, nullptr);
}

TEST_F(TestTrashFileEventReceiver, DoCleanTrash_ValidSources)
{
    stub.set_lamda(&DialogManager::showClearTrashDialog, [](DialogManager *, quint64) -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    stub.set_lamda(&FileCopyMoveJob::cleanTrash, [](FileCopyMoveJob *, const QList<QUrl> &) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl trashFile = QUrl::fromLocalFile("/tmp/.Trash/test.txt");
    QList<QUrl> sources = { trashFile };

    auto handle = receiver->doCleanTrash(0, sources, AbstractJobHandler::DeleteDialogNoticeType::kEmptyTrash, nullptr, false);

    EXPECT_NE(handle, nullptr);
}

// ========== TrashFileEventReceiver::handleOperationMoveToTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, HandleOperationMoveToTrash_BasicCall)
{
    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&DialogManager::showNormalDeleteConfirmDialog, []() -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    stub.set_lamda(&FileCopyMoveJob::moveToTrash, [](FileCopyMoveJob *, const QList<QUrl> &, AbstractJobHandler::JobFlags, bool) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl testFile = createTestFile("move.txt");
    QList<QUrl> sources = { testFile };

    // Should not crash
    receiver->handleOperationMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    SUCCEED();
}

TEST_F(TestTrashFileEventReceiver, HandleOperationMoveToTrash_WithCallback)
{
    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&DialogManager::showNormalDeleteConfirmDialog, []() -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    stub.set_lamda(&FileCopyMoveJob::moveToTrash, [](FileCopyMoveJob *, const QList<QUrl> &, AbstractJobHandler::JobFlags, bool) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    bool callbackCalled = false;
    auto callback = [&callbackCalled](const AbstractJobHandler::CallbackArgus &args) {
        callbackCalled = true;
    };

    QUrl testFile = createTestFile("callback.txt");
    QList<QUrl> sources = { testFile };

    receiver->handleOperationMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr, QVariant(), callback);

    EXPECT_TRUE(callbackCalled);
}

// ========== TrashFileEventReceiver::handleOperationRestoreFromTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, HandleOperationRestoreFromTrash_BasicCall)
{
    QUrl source = QUrl::fromLocalFile("/tmp/.Trash/restore.txt");
    QUrl target = QUrl::fromLocalFile(tempDir->path());
    QList<QUrl> sources = { source };

    receiver->handleOperationRestoreFromTrash(0, sources, target, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    SUCCEED();
}

TEST_F(TestTrashFileEventReceiver, HandleOperationRestoreFromTrash_WithCallback)
{
    bool callbackCalled = false;
    auto callback = [&callbackCalled](const AbstractJobHandler::CallbackArgus &args) {
        callbackCalled = true;
    };

    QUrl source = QUrl::fromLocalFile("/tmp/.Trash/restore.txt");
    QUrl target = QUrl::fromLocalFile(tempDir->path());
    QList<QUrl> sources = { source };

    receiver->handleOperationRestoreFromTrash(0, sources, target, AbstractJobHandler::JobFlag::kNoHint, nullptr, QVariant(), callback);

    EXPECT_TRUE(callbackCalled);
}

// ========== TrashFileEventReceiver::handleOperationCleanTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, HandleOperationCleanTrash_WithSources)
{
    stub.set_lamda(&DialogManager::showDeleteFilesDialog, []() -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    stub.set_lamda(&FileCopyMoveJob::cleanTrash, [](FileCopyMoveJob *, const QList<QUrl> &) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl trashFile = QUrl::fromLocalFile("/tmp/.Trash/clean.txt");
    QList<QUrl> sources = { trashFile };

    receiver->handleOperationCleanTrash(0, sources, AbstractJobHandler::DeleteDialogNoticeType::kEmptyTrash, nullptr);

    SUCCEED();
}

TEST_F(TestTrashFileEventReceiver, HandleOperationCleanTrash_WithCallback)
{
    int execRet = QDialog::Rejected;
    stub.set_lamda(VADDR(QDialog, exec), [&] { __DBG_STUB_INVOKE__ return execRet; });

    stub.set_lamda(&DialogManager::showClearTrashDialog, [](DialogManager *, quint64) -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    stub.set_lamda(&FileCopyMoveJob::cleanTrash, [](FileCopyMoveJob *, const QList<QUrl> &) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    bool callbackCalled = false;
    auto callback = [&callbackCalled](const AbstractJobHandler::CallbackArgus &args) {
        callbackCalled = true;
    };

    QUrl trashFile = QUrl::fromLocalFile("/tmp/.Trash/callback.txt");
    QList<QUrl> sources = { trashFile };

    receiver->handleOperationCleanTrash(0, sources, nullptr, QVariant(), callback);

    EXPECT_TRUE(callbackCalled);
}

// ========== TrashFileEventReceiver::handleOperationCopyFromTrash() Tests ==========

TEST_F(TestTrashFileEventReceiver, HandleOperationCopyFromTrash_BasicCall)
{
    stub.set_lamda(&FileCopyMoveJob::copyFromTrash, [](FileCopyMoveJob *, const QList<QUrl> &, const QUrl &, AbstractJobHandler::JobFlags) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl source = QUrl::fromLocalFile("/tmp/.Trash/copy.txt");
    QUrl target = QUrl::fromLocalFile(tempDir->path());
    QList<QUrl> sources = { source };

    receiver->handleOperationCopyFromTrash(0, sources, target, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    SUCCEED();
}

TEST_F(TestTrashFileEventReceiver, HandleOperationCopyFromTrash_WithCallback)
{
    stub.set_lamda(&FileCopyMoveJob::copyFromTrash, [](FileCopyMoveJob *, const QList<QUrl> &, const QUrl &, AbstractJobHandler::JobFlags) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    bool callbackCalled = false;
    auto callback = [&callbackCalled](const AbstractJobHandler::CallbackArgus &args) {
        callbackCalled = true;
    };

    QUrl source = QUrl::fromLocalFile("/tmp/.Trash/copy.txt");
    QUrl target = QUrl::fromLocalFile(tempDir->path());
    QList<QUrl> sources = { source };

    receiver->handleOperationCopyFromTrash(0, sources, target, AbstractJobHandler::JobFlag::kNoHint, nullptr, QVariant(), callback);

    EXPECT_TRUE(callbackCalled);
}

// ========== TrashFileEventReceiver::handleSaveRedoOpt() Tests ==========

TEST_F(TestTrashFileEventReceiver, HandleSaveRedoOpt_ValidToken)
{
    // This test verifies the redo operation saving mechanism
    // In real scenario, the token would be inserted by undo operations

    QString testToken = "test_token_123";

    // Should handle gracefully even if token doesn't exist
    receiver->handleSaveRedoOpt(testToken, false);

    SUCCEED();
}

// ========== Signal Tests ==========

TEST_F(TestTrashFileEventReceiver, Signal_CleanTrashUrls)
{
    QSignalSpy spy(receiver, &TrashFileEventReceiver::cleanTrashUrls);

    // Note: This signal is emitted from async operations,
    // so we just verify the signal exists and is connectable
    EXPECT_TRUE(spy.isValid());
}

// ========== Edge Cases ==========

TEST_F(TestTrashFileEventReceiver, EdgeCase_NullHandleCallback)
{
    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&DialogManager::showNormalDeleteConfirmDialog, []() -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    stub.set_lamda(&FileCopyMoveJob::moveToTrash, [](FileCopyMoveJob *, const QList<QUrl> &, AbstractJobHandler::JobFlags, bool) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl testFile = createTestFile("null_callback.txt");
    QList<QUrl> sources = { testFile };

    // Should handle null callback gracefully
    receiver->handleOperationMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    SUCCEED();
}

TEST_F(TestTrashFileEventReceiver, EdgeCase_RevocationFlag)
{
    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&FileCopyMoveJob::moveToTrash, [](FileCopyMoveJob *, const QList<QUrl> &, AbstractJobHandler::JobFlags, bool) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl testFile = createTestFile("revocation.txt");
    QList<QUrl> sources = { testFile };

    // With revocation flag, should skip confirmation dialog
    receiver->handleOperationMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kRevocation, nullptr);

    SUCCEED();
}

// ========== Wayland 拖拽场景下的弹窗延后 Tests ==========
//
// 拖拽文件到回收站时，删除确认框是在 QDropEvent 的处理栈里同步弹出的。
// Wayland 下 QtWayland 只有在 drop 事件处理返回之后才调用 finishDrag() 隐藏
// 拖拽图标窗口（合成器里的 dnd_icon surface），同步弹窗会把该时序卡住，
// 导致鼠标释放后拖拽图标残留在屏幕上。因此 Wayland 下需要把弹窗推迟一轮
// 事件循环。以下用例固定 WindowUtils::isWayLand() 的返回值，分别覆盖
// "推迟"与"不推迟"两条分支。

namespace {
/*!
 * \brief 驱动一轮事件循环，让 QTimer::singleShot(0, ...) 的延后动作执行
 */
void drainDeferredMoves()
{
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
}
}   // namespace

TEST_F(TestTrashFileEventReceiver, MoveToTrash_WaylandDefersDeleteDialogUntilDropFinished)
{
    stub.set_lamda(&WindowUtils::isWayLand, []() -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    // U 盘等外部设备上的文件无法放入回收站，会直接弹出彻底删除确认框
    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    int dialogCount = 0;
    stub.set_lamda(&DialogManager::showDeleteFilesDialog, [&dialogCount](DialogManager *, const QList<QUrl> &, bool) -> int {
        __DBG_STUB_INVOKE__
        ++dialogCount;
        return QDialog::Rejected;
    });

    bool jobStarted = false;
    stub.set_lamda(&FileCopyMoveJob::deletes, [&jobStarted](FileCopyMoveJob *, const QList<QUrl> &, AbstractJobHandler::JobFlags, bool) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        jobStarted = true;
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl testFile = createTestFile("wayland_defer.txt");
    QList<QUrl> sources = { testFile };

    receiver->handleOperationMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    // drop 事件处理期间既不能弹模态框，也不能启动删除任务
    EXPECT_EQ(dialogCount, 0);
    EXPECT_FALSE(jobStarted);

    stub.reset(&WindowUtils::isWayLand);
    drainDeferredMoves();

    // drop 序列结束后确认框才出现；用户取消，任务不应启动
    EXPECT_EQ(dialogCount, 1);
    EXPECT_FALSE(jobStarted);
}

TEST_F(TestTrashFileEventReceiver, MoveToTrash_WaylandInvokesCallbackAfterDeferredDialogAccepted)
{
    stub.set_lamda(&WindowUtils::isWayLand, []() -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&DialogManager::showDeleteFilesDialog, [](DialogManager *, const QList<QUrl> &, bool) -> int {
        __DBG_STUB_INVOKE__
        return QDialog::Accepted;
    });

    bool jobStarted = false;
    stub.set_lamda(&FileCopyMoveJob::deletes, [&jobStarted](FileCopyMoveJob *, const QList<QUrl> &, AbstractJobHandler::JobFlags, bool) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        jobStarted = true;
        return JobHandlePointer(new AbstractJobHandler());
    });

    bool callbackCalled = false;
    quint64 callbackWindowId = 0;
    auto callback = [&callbackCalled, &callbackWindowId](const AbstractJobHandler::CallbackArgus &args) {
        callbackCalled = true;
        callbackWindowId = args->value(AbstractJobHandler::CallbackKey::kWindowId).toULongLong();
    };

    QUrl testFile = createTestFile("wayland_callback.txt");
    QList<QUrl> sources = { testFile };

    receiver->handleOperationMoveToTrash(7, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr, QVariant(), callback);

    EXPECT_FALSE(callbackCalled);
    EXPECT_FALSE(jobStarted);

    stub.reset(&WindowUtils::isWayLand);
    drainDeferredMoves();

    // 延后执行后回调仍然带真实的 windowId 与 job handle
    EXPECT_TRUE(callbackCalled);
    EXPECT_EQ(callbackWindowId, 7u);
    EXPECT_TRUE(jobStarted);
}

TEST_F(TestTrashFileEventReceiver, MoveToTrash_WaylandRunsSynchronouslyWhenNoDialogNeeded)
{
    stub.set_lamda(&WindowUtils::isWayLand, []() -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    bool jobStarted = false;
    stub.set_lamda(&FileCopyMoveJob::moveToTrash, [&jobStarted](FileCopyMoveJob *, const QList<QUrl> &, AbstractJobHandler::JobFlags, bool) -> JobHandlePointer {
        __DBG_STUB_INVOKE__
        jobStarted = true;
        return JobHandlePointer(new AbstractJobHandler());
    });

    QUrl testFile = createTestFile("wayland_no_dialog.txt");
    QList<QUrl> sources = { testFile };

    // kRevocation 不会弹确认框，没有模态框就无需推迟
    receiver->handleOperationMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kRevocation, nullptr);

    EXPECT_TRUE(jobStarted);

    stub.reset(&WindowUtils::isWayLand);
}

TEST_F(TestTrashFileEventReceiver, MoveToTrash_X11ShowsDeleteDialogSynchronously)
{
    stub.set_lamda(&WindowUtils::isWayLand, []() -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&SystemPathUtil::checkContainsSystemPath, [](SystemPathUtil *, const QList<QUrl> &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    stub.set_lamda(&FileUtils::fileCanTrash, [](const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return false;
    });

    int dialogCount = 0;
    stub.set_lamda(&DialogManager::showDeleteFilesDialog, [&dialogCount](DialogManager *, const QList<QUrl> &, bool) -> int {
        __DBG_STUB_INVOKE__
        ++dialogCount;
        return QDialog::Rejected;
    });

    QUrl testFile = createTestFile("x11_sync.txt");
    QList<QUrl> sources = { testFile };

    receiver->handleOperationMoveToTrash(0, sources, AbstractJobHandler::JobFlag::kNoHint, nullptr);

    // X11（含 XWayland）下拖拽图标由 xcb 插件自管，保持原有的同步弹窗行为
    EXPECT_EQ(dialogCount, 1);

    stub.reset(&WindowUtils::isWayLand);
}
