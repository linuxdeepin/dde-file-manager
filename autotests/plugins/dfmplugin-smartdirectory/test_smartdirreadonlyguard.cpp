// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirfileinfo.h"
#include "common/smartdirhelper.h"
#include "common/smartdirreadonlyguard.h"
#include "events/smartdireventreceiver.h"

#include <dfm-base/base/schemefactory.h>
#include <dfm-base/base/urlroute.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/file/local/asyncfileinfo.h>
#include <dfm-base/file/local/syncfileinfo.h>
#include <dfm-base/widgets/filemanagerwindow.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <QApplication>
#include <QEventLoop>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QObject>
#include <QTest>
#include <QUrl>
#include <QVariant>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE

namespace smartdir_guard_test {

// The guard talks to the workspace through slot_View_SetReadOnly and
// slot_View_GetSelectedUrls; in the test binary the workspace plugin is not
// loaded, so this fake owns both slots and records everything. It must live
// in a named namespace: moc cannot process Q_OBJECT classes in anonymous
// namespaces, so AUTOMOC would never generate the .moc file.
class FakeWorkspaceSlots final : public QObject
{
    Q_OBJECT

public:
    struct ReadOnlyCall
    {
        quint64 winId;
        bool readOnly;

        bool operator==(const ReadOnlyCall &other) const
        {
            return winId == other.winId && readOnly == other.readOnly;
        }
    };

    static FakeWorkspaceSlots *instance()
    {
        static FakeWorkspaceSlots ins;
        return &ins;
    }

    void install()
    {
        static const bool installed = [this]() {
            dpfSlotChannel->connect(QStringLiteral("dfmplugin_workspace"),
                                    QStringLiteral("slot_View_SetReadOnly"),
                                    this, &FakeWorkspaceSlots::handleSetReadOnly);
            dpfSlotChannel->connect(QStringLiteral("dfmplugin_workspace"),
                                    QStringLiteral("slot_View_GetSelectedUrls"),
                                    this, &FakeWorkspaceSlots::handleGetSelectedUrls);
            return true;
        }();
        Q_UNUSED(installed)
    }

    void reset()
    {
        setReadOnlyCalls.clear();
        selections.clear();
    }

    QList<ReadOnlyCall> setReadOnlyCalls;
    QHash<quint64, QList<QUrl>> selections;

public slots:
    void handleSetReadOnly(const quint64 winId, const bool readOnly)
    {
        setReadOnlyCalls.append({ winId, readOnly });
    }

    QList<QUrl> handleGetSelectedUrls(const quint64 winId)
    {
        return selections.value(winId);
    }
};

}   // namespace smartdir_guard_test

namespace {

using smartdir_guard_test::FakeWorkspaceSlots;

// createWindow validates the URL against UrlRoute and resolves its FileInfo
// through InfoFactory; both need the registrations the plugin performs in
// initialize(), mirrored here. The workspace slot topics must be registered
// as well: DPF refuses to connect a slot under an unregistered topic, and in
// the test binary the workspace plugin (which owns the registration) is not
// loaded.
class SmartDirGuardEnv final : public ::testing::Environment
{
public:
    void SetUp() override
    {
        static const bool registered = []() {
            // The file scheme is registered by the main app in production; a
            // window for a plain file:// directory cannot be created without
            // it and its FileInfo class. It must not be marked virtual, or
            // SyncFileInfo aborts on construction.
            UrlRoute::regScheme(Global::Scheme::kFile, "/", QIcon(), false,
                                QStringLiteral("Files"));
            InfoFactory::regClass<SyncFileInfo>(Global::Scheme::kFile);
            InfoFactory::regClass<AsyncFileInfo>(Global::Scheme::kAsyncFile);
            UrlRoute::regScheme(SmartDirHelper::homeScheme(), "/", SmartDirHelper::icon(),
                                true, QStringLiteral("Smart Directory"));
            UrlRoute::regScheme(SmartDirHelper::resultScheme(), "/", SmartDirHelper::icon(),
                                true, QStringLiteral("Smart Directory"));
            InfoFactory::regClass<SmartDirFileInfo>(SmartDirHelper::homeScheme());
            InfoFactory::regClass<SmartDirFileInfo>(SmartDirHelper::resultScheme());
            dpfEvent->registerEventType(DPF_NAMESPACE::EventStratege::kSlot,
                                        QStringLiteral("dfmplugin_workspace"),
                                        QStringLiteral("slot_View_SetReadOnly"));
            dpfEvent->registerEventType(DPF_NAMESPACE::EventStratege::kSlot,
                                        QStringLiteral("dfmplugin_workspace"),
                                        QStringLiteral("slot_View_GetSelectedUrls"));
            return true;
        }();
        Q_UNUSED(registered)
    }
};

const auto guardEnvRegistered = []() {
    ::testing::AddGlobalTestEnvironment(new SmartDirGuardEnv);
    return true;
}();

}   // namespace

class ReadOnlyGuardTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        FakeWorkspaceSlots::instance()->install();
        FakeWorkspaceSlots::instance()->reset();
    }

    void TearDown() override
    {
        // Closing a window makes the manager schedule its deletion
        // (onWindowClosed -> deleteLater), so the list must NOT delete the
        // windows again. The first flush also dispatches the guard's
        // deferred read-only re-apply pushes.
        for (FileManagerWindow *window : std::as_const(windows))
            window->close();
        flushDeferred();
        windows.clear();
        FakeWorkspaceSlots::instance()->reset();
        flushDeferred();
        // Nothing must leak into the next test.
        EXPECT_TRUE(FMWindowsIns.windowIdList().isEmpty());
    }

    FileManagerWindow *makeWindow(const QUrl &url, bool show = false)
    {
        FileManagerWindow *window = FMWindowsIns.createWindow(url);
        EXPECT_NE(window, nullptr);
        if (!window)
            return nullptr;
        if (show) {
            window->show();
            QApplication::processEvents();
        }
        windows.append(window);
        return window;
    }

    // Shows the window and waits until Qt reports it as the active window,
    // so the guard's active-window fallback is deterministic.
    FileManagerWindow *makeActiveWindow(const QUrl &url)
    {
        FileManagerWindow *window = makeWindow(url, true);
        EXPECT_NE(window, nullptr);
        if (!window)
            return nullptr;
        window->activateWindow();
        EXPECT_TRUE(QTest::qWaitForWindowActive(window));
        return window;
    }

    void flushDeferred()
    {
        // The guard re-applies the view flag through QTimer::singleShot(0);
        // two event passes make sure the deferred push has been dispatched.
        QApplication::processEvents(QEventLoop::AllEvents);
        QApplication::processEvents(QEventLoop::AllEvents);
    }

    QList<FileManagerWindow *> windows;
};

// --- SmartDirHelper::isResultUrl -------------------------------------------------

TEST_F(ReadOnlyGuardTest, IsResultUrlCoversResultSchemeOnly)
{
    EXPECT_TRUE(SmartDirHelper::isResultUrl(
            SmartDirHelper::resultUrl(QStringLiteral("sd-any"))));
    EXPECT_TRUE(SmartDirHelper::isResultUrl(
            SmartDirHelper::previewUrl(QStringLiteral("preview-any"))));
    EXPECT_TRUE(SmartDirHelper::isResultUrl(SmartDirHelper::resultRootUrl()));
    EXPECT_FALSE(SmartDirHelper::isResultUrl(SmartDirHelper::homeRootUrl()));
    EXPECT_FALSE(SmartDirHelper::isResultUrl(
            QUrl::fromLocalFile(QStringLiteral("/tmp"))));
}

// --- isSmartDirViewWindow --------------------------------------------------------

TEST_F(ReadOnlyGuardTest, IsSmartDirViewWindowFollowsWindowCurrentUrl)
{
    FileManagerWindow *window = makeWindow(
            SmartDirHelper::resultUrl(QStringLiteral("sd-view-window")));
    ASSERT_NE(window, nullptr);
    const quint64 winId = FMWindowsIns.findWindowId(window);
    ASSERT_NE(winId, 0u);
    EXPECT_TRUE(SmartDirReadOnlyGuard::instance()->isSmartDirViewWindow(winId));

    window->cd(QUrl::fromLocalFile(QStringLiteral("/tmp")));
    EXPECT_FALSE(SmartDirReadOnlyGuard::instance()->isSmartDirViewWindow(winId));

    window->cd(SmartDirHelper::homeRootUrl());
    EXPECT_FALSE(SmartDirReadOnlyGuard::instance()->isSmartDirViewWindow(winId));
}

TEST_F(ReadOnlyGuardTest, IsSmartDirViewWindowRejectsUnknownWindowIds)
{
    EXPECT_FALSE(SmartDirReadOnlyGuard::instance()->isSmartDirViewWindow(0));
    EXPECT_FALSE(SmartDirReadOnlyGuard::instance()->isSmartDirViewWindow(987654321));
}

// --- refreshReadOnlyForUrl / refreshReadOnly -------------------------------------

TEST_F(ReadOnlyGuardTest, RefreshReadOnlyForUrlAppliesAndClearsViewFlag)
{
    auto *fake = FakeWorkspaceSlots::instance();
    FileManagerWindow *window = makeWindow(SmartDirHelper::resultUrl(QStringLiteral("sd-apply")));
    ASSERT_NE(window, nullptr);
    const quint64 winId = FMWindowsIns.findWindowId(window);
    ASSERT_NE(winId, 0u);

    // Re-applying the current smart directory URL keeps the flag on, both in
    // the immediate push and in the deferred re-apply.
    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnlyForUrl(
            winId, SmartDirHelper::resultUrl(QStringLiteral("sd-apply")));
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));

    // Navigating away clears the flag again.
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));
    window->cd(fileUrl);
    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnlyForUrl(winId, fileUrl);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));

    // Invalid window ids are ignored (no immediate push, no deferred push).
    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnlyForUrl(
            0, SmartDirHelper::resultUrl(QStringLiteral("sd-apply")));
    flushDeferred();
    EXPECT_TRUE(fake->setReadOnlyCalls.isEmpty());
}

TEST_F(ReadOnlyGuardTest, RefreshReadOnlyRecomputesFromWindowUrl)
{
    auto *fake = FakeWorkspaceSlots::instance();
    FileManagerWindow *window = makeWindow(
            SmartDirHelper::resultUrl(QStringLiteral("sd-recompute")));
    ASSERT_NE(window, nullptr);
    const quint64 winId = FMWindowsIns.findWindowId(window);
    ASSERT_NE(winId, 0u);

    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnly(winId);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));

    window->cd(QUrl::fromLocalFile(QStringLiteral("/tmp")));
    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnly(winId);
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));

    // A zero window id is ignored entirely.
    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnly(0);
    flushDeferred();
    EXPECT_TRUE(fake->setReadOnlyCalls.isEmpty());

    // An unknown window id still gets a clearing push; the workspace side
    // resolves it to nothing.
    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnly(13579);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { 13579, false }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { 13579, false }));
}

// --- enterPreview / leavePreview -------------------------------------------------

TEST_F(ReadOnlyGuardTest, EnterPreviewForcesFlagAndLeaveRecomputes)
{
    auto *fake = FakeWorkspaceSlots::instance();
    FileManagerWindow *window = makeWindow(QUrl::fromLocalFile(QStringLiteral("/tmp")));
    ASSERT_NE(window, nullptr);
    const quint64 winId = FMWindowsIns.findWindowId(window);
    ASSERT_NE(winId, 0u);
    const QUrl previewUrl = SmartDirHelper::previewUrl(QStringLiteral("preview-guard-enter"));
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));

    // The window still sits on the previous page when the preview session
    // starts: the guard forces the flag on right away.
    fake->reset();
    SmartDirReadOnlyGuard::instance()->enterPreview(winId, previewUrl);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));
    // Until the navigation actually applies, the deferred re-apply converges
    // on the window's real state.
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));

    // The editor then navigates to the preview page: read-only goes on.
    window->cd(previewUrl);
    fake->reset();
    SmartDirReadOnlyGuard::instance()->refreshReadOnlyForUrl(winId, previewUrl);
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));

    // Leaving the preview recomputes from the current URL; while the window
    // still shows the preview the flag stays on.
    fake->reset();
    SmartDirReadOnlyGuard::instance()->leavePreview(winId);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));

    // Once the window navigates away the flag is cleared.
    window->cd(fileUrl);
    fake->reset();
    SmartDirReadOnlyGuard::instance()->leavePreview(winId);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));

    // Invalid window ids are ignored.
    fake->reset();
    SmartDirReadOnlyGuard::instance()->enterPreview(0, previewUrl);
    SmartDirReadOnlyGuard::instance()->leavePreview(0);
    flushDeferred();
    EXPECT_TRUE(fake->setReadOnlyCalls.isEmpty());
}

// --- block* decisions ------------------------------------------------------------

TEST_F(ReadOnlyGuardTest, BlockWritesFallBackToWindowWhenRootIsReal)
{
    FileManagerWindow *smartWindow = makeWindow(
            SmartDirHelper::resultUrl(QStringLiteral("sd-fallback")));
    ASSERT_NE(smartWindow, nullptr);
    const quint64 smartWinId = FMWindowsIns.findWindowId(smartWindow);
    ASSERT_NE(smartWinId, 0u);
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));
    const QUrl file = QUrl::fromLocalFile(QStringLiteral("/tmp/example.pdf"));
    auto *guard = SmartDirReadOnlyGuard::instance();

    // The root URL is a real file:// URL, so only the window check can block.
    EXPECT_TRUE(guard->blockCut(smartWinId, { file }, fileUrl));
    EXPECT_TRUE(guard->blockDelete(smartWinId, { file }, fileUrl));
    EXPECT_TRUE(guard->blockMoveToTrash(smartWinId, { file }, fileUrl));
    EXPECT_TRUE(guard->blockUndo(smartWinId, fileUrl));
    EXPECT_TRUE(guard->blockRedo(smartWinId, fileUrl));
    EXPECT_TRUE(guard->blockTouchFolder(smartWinId, fileUrl));
    EXPECT_TRUE(guard->blockPaste(smartWinId, { file }, fileUrl));

    // The same operations stay allowed in a plain file:// window.
    EXPECT_FALSE(guard->blockCut(0, { file }, fileUrl));
    EXPECT_FALSE(guard->blockDelete(0, { file }, fileUrl));
    EXPECT_FALSE(guard->blockMoveToTrash(0, { file }, fileUrl));
    EXPECT_FALSE(guard->blockUndo(0, fileUrl));
    EXPECT_FALSE(guard->blockRedo(0, fileUrl));
    EXPECT_FALSE(guard->blockTouchFolder(0, fileUrl));
    EXPECT_FALSE(guard->blockPaste(0, { file }, fileUrl));
}

TEST_F(ReadOnlyGuardTest, BlockWritesFollowResultRootUrl)
{
    const QUrl resultRoot = SmartDirHelper::resultUrl(QStringLiteral("sd-rootblock"));
    const QUrl previewRoot = SmartDirHelper::previewUrl(QStringLiteral("preview-rootblock"));
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));
    const QUrl file = QUrl::fromLocalFile(QStringLiteral("/tmp/example.pdf"));
    auto *guard = SmartDirReadOnlyGuard::instance();

    EXPECT_TRUE(guard->blockCut(0, { file }, resultRoot));
    EXPECT_TRUE(guard->blockDelete(0, { file }, previewRoot));
    EXPECT_TRUE(guard->blockMoveToTrash(0, { file }, resultRoot));
    EXPECT_TRUE(guard->blockUndo(0, resultRoot));
    EXPECT_TRUE(guard->blockRedo(0, resultRoot));
    EXPECT_TRUE(guard->blockTouchFolder(0, resultRoot));
    EXPECT_TRUE(guard->blockPaste(0, { file }, resultRoot));
    EXPECT_TRUE(guard->blockPaste(0, { file }, previewRoot));

    EXPECT_FALSE(guard->blockCut(0, { file }, fileUrl));
    EXPECT_FALSE(guard->blockDelete(0, { file }, fileUrl));
    EXPECT_FALSE(guard->blockMoveToTrash(0, { file }, fileUrl));
    EXPECT_FALSE(guard->blockUndo(0, fileUrl));
    EXPECT_FALSE(guard->blockRedo(0, fileUrl));
    EXPECT_FALSE(guard->blockTouchFolder(0, fileUrl));
    EXPECT_FALSE(guard->blockPaste(0, { file }, fileUrl));
}

TEST_F(ReadOnlyGuardTest, BlockDropCoversRootItemsAndDragSources)
{
    FileManagerWindow *window = makeActiveWindow(
            SmartDirHelper::resultUrl(QStringLiteral("sd-drop")));
    ASSERT_NE(window, nullptr);
    const quint64 winId = FMWindowsIns.findWindowId(window);
    ASSERT_NE(winId, 0u);
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));
    const QUrl file = QUrl::fromLocalFile(QStringLiteral("/tmp/example.pdf"));
    const QUrl resultRoot = SmartDirHelper::resultUrl(QStringLiteral("sd-drop"));
    auto *guard = SmartDirReadOnlyGuard::instance();

    // Drops into the virtual root are always blocked.
    EXPECT_TRUE(guard->blockDrop({ file }, resultRoot));

    // Drops onto real items inside a smart directory window are blocked via
    // the cursor/active window fallback.
    EXPECT_TRUE(guard->blockDrop({ file }, fileUrl));

    // Dragging files out of a smart directory window is blocked as well.
    EXPECT_TRUE(guard->isSmartDirDragSource({ file }));
    EXPECT_TRUE(guard->checkDragDropAction({ file }, fileUrl, nullptr));

    // Once the window shows a normal directory the same drops pass through.
    window->cd(fileUrl);
    QApplication::processEvents();
    EXPECT_FALSE(guard->blockDrop({ file }, fileUrl));
    EXPECT_FALSE(guard->isSmartDirDragSource({ file }));
    Qt::DropAction action = Qt::CopyAction;
    EXPECT_FALSE(guard->checkDragDropAction({ file }, fileUrl, &action));
    EXPECT_EQ(action, Qt::CopyAction);

    // Empty drag payloads never match a source window.
    EXPECT_FALSE(guard->isSmartDirDragSource({}));
}

TEST_F(ReadOnlyGuardTest, DragSourceMatchesSelectionOfSmartDirWindows)
{
    FileManagerWindow *activeWindow = makeActiveWindow(QUrl::fromLocalFile(QStringLiteral("/tmp")));
    FileManagerWindow *smartWindow = makeWindow(
            SmartDirHelper::resultUrl(QStringLiteral("sd-selection")));
    ASSERT_NE(activeWindow, nullptr);
    ASSERT_NE(smartWindow, nullptr);
    const quint64 smartWinId = FMWindowsIns.findWindowId(smartWindow);
    ASSERT_NE(smartWinId, 0u);

    auto *fake = FakeWorkspaceSlots::instance();
    const QUrl file = QUrl::fromLocalFile(QStringLiteral("/tmp/example.pdf"));
    const QUrl other = QUrl::fromLocalFile(QStringLiteral("/tmp/other.pdf"));
    auto *guard = SmartDirReadOnlyGuard::instance();

    // The active window is a plain file:// window, so the drag source must be
    // recognized through the selection of the smart directory window.
    fake->selections.insert(smartWinId, QList<QUrl> { file });
    EXPECT_TRUE(guard->isSmartDirDragSource({ file }));

    // A payload that is not selected in any smart directory window passes.
    EXPECT_FALSE(guard->isSmartDirDragSource({ other }));
    fake->selections.clear();
    EXPECT_FALSE(guard->isSmartDirDragSource({ file }));
}

// --- SmartDirEventReceiver passthroughs ------------------------------------------

TEST_F(ReadOnlyGuardTest, EventReceiverMirrorsGuardDecisions)
{
    const QUrl resultRoot = SmartDirHelper::resultUrl(QStringLiteral("sd-receiver"));
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));
    const QUrl file = QUrl::fromLocalFile(QStringLiteral("/tmp/example.pdf"));
    auto *receiver = SmartDirEventReceiver::instance();
    auto *guard = SmartDirReadOnlyGuard::instance();

    EXPECT_EQ(receiver->handleShortCutCutFiles(0, { file }, resultRoot),
              guard->blockCut(0, { file }, resultRoot));
    EXPECT_EQ(receiver->handleShortCutCutFiles(0, { file }, fileUrl),
              guard->blockCut(0, { file }, fileUrl));
    EXPECT_TRUE(receiver->handleShortCutDeleteFiles(0, { file }, resultRoot));
    EXPECT_TRUE(receiver->handleShortCutMoveToTrash(0, { file }, resultRoot));
    EXPECT_TRUE(receiver->handleShortCutPasteFiles(0, { file }, resultRoot));
    EXPECT_TRUE(receiver->handleShortCutUndoFiles(0, resultRoot));
    EXPECT_TRUE(receiver->handleShortCutRedoFiles(0, resultRoot));
    EXPECT_TRUE(receiver->handleShortCutTouchFolder(0, resultRoot));

    EXPECT_FALSE(receiver->handleShortCutDeleteFiles(0, { file }, fileUrl));
    EXPECT_FALSE(receiver->handleShortCutMoveToTrash(0, { file }, fileUrl));
    EXPECT_FALSE(receiver->handleShortCutPasteFiles(0, { file }, fileUrl));
    EXPECT_FALSE(receiver->handleShortCutUndoFiles(0, fileUrl));
    EXPECT_FALSE(receiver->handleShortCutRedoFiles(0, fileUrl));
    EXPECT_FALSE(receiver->handleShortCutTouchFolder(0, fileUrl));

    // Opening files and drag-out start are never treated as handled.
    EXPECT_FALSE(receiver->handleShortCutEnterPressed(0, { file }));
    EXPECT_FALSE(receiver->handleDragDropIsDrop(file));
    EXPECT_FALSE(receiver->handleDragDropFileCanMove(file));

    EXPECT_TRUE(receiver->handleDragDropFileDrop({ file }, resultRoot));
    EXPECT_FALSE(receiver->handleDragDropFileDrop({ file }, fileUrl));

    Qt::DropAction action = Qt::CopyAction;
    EXPECT_TRUE(receiver->handleDragDropCheckAction({ file }, resultRoot, &action));
    EXPECT_EQ(action, Qt::IgnoreAction);
    action = Qt::CopyAction;
    EXPECT_FALSE(receiver->handleDragDropCheckAction({ file }, fileUrl, &action));
    EXPECT_EQ(action, Qt::CopyAction);
}

TEST_F(ReadOnlyGuardTest, HandleWindowUrlChangedDrivesViewFlag)
{
    auto *fake = FakeWorkspaceSlots::instance();
    FileManagerWindow *window = makeWindow(QUrl::fromLocalFile(QStringLiteral("/tmp")));
    ASSERT_NE(window, nullptr);
    const quint64 winId = FMWindowsIns.findWindowId(window);
    ASSERT_NE(winId, 0u);
    auto *receiver = SmartDirEventReceiver::instance();

    // Windows without an id are ignored (checked first so no deferred push
    // from a later step can pollute the expectation).
    fake->reset();
    receiver->handleWindowUrlChanged(0, SmartDirHelper::resultUrl(QStringLiteral("sd-urlchanged")));
    flushDeferred();
    EXPECT_TRUE(fake->setReadOnlyCalls.isEmpty());

    // A smart directory URL switches the view into read-only...
    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-urlchanged"));
    window->cd(resultUrl);
    fake->reset();
    receiver->handleWindowUrlChanged(winId, resultUrl);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, true }));

    // ... and any other URL clears it again.
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));
    window->cd(fileUrl);
    fake->reset();
    receiver->handleWindowUrlChanged(winId, fileUrl);
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 1);
    EXPECT_EQ(fake->setReadOnlyCalls.first(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));
    flushDeferred();
    ASSERT_EQ(fake->setReadOnlyCalls.size(), 2);
    EXPECT_EQ(fake->setReadOnlyCalls.last(), (FakeWorkspaceSlots::ReadOnlyCall { winId, false }));
}

#include "test_smartdirreadonlyguard.moc"
