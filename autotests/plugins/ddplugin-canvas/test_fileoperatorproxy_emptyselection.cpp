// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Tests for commit e7c0c03ca: empty-selection guard in
// FileOperatorProxy::moveToTrash() / deleteFiles().
// Before the fix, both methods unconditionally published
// kMoveToTrash / kDeleteFiles events even when the selection
// was empty, flooding the event bus.

#include <gtest/gtest.h>
#include "stubext.h"
#include "canvas_test_common.h"

#include "plugins/desktop/ddplugin-canvas/view/operator/fileoperatorproxy.h"
#include "plugins/desktop/ddplugin-canvas/view/operator/fileoperatorproxy_p.h"
#include "plugins/desktop/ddplugin-canvas/canvasmanager.h"
#include "plugins/desktop/ddplugin-canvas/view/canvasview.h"
#include "plugins/desktop/ddplugin-canvas/model/canvasproxymodel.h"
#include "plugins/desktop/ddplugin-canvas/model/fileinfomodel.h"
#include "plugins/desktop/ddplugin-canvas/model/canvasselectionmodel.h"

#include <dfm-base/base/application/application.h>
#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/interfaces/abstractjobhandler.h>
#include <dfm-framework/dpf.h>

#include <QUrl>
#include <QThread>
#include <QTimer>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE
using namespace ddplugin_canvas;

class FileOperatorProxyEmptySel : public testing::Test
{
protected:
    void SetUp() override
    {
        // Swallow all signal events and count them so we can verify
        // whether dpfSignalDispatcher->publish was called.
        filterObj = new QObject();
        publishCount = 0;
        dpfSignalDispatcher->installGlobalEventFilter(
            filterObj, [this](dpf::EventType, const QVariantList &) -> bool {
                ++publishCount;
                return true;
            });

        // Keep CanvasManager construction lightweight.
        using QThreadStartFunc = void (QThread::*)(QThread::Priority);
        stub.set_lamda(static_cast<QThreadStartFunc>(&QThread::start), [](QThread *, QThread::Priority) {});
        using QTimerStartVoidFunc = void (QTimer::*)();
        using QTimerStartIntFunc = void (QTimer::*)(int);
        stub.set_lamda(static_cast<QTimerStartVoidFunc>(&QTimer::start), [](QTimer *) {});
        stub.set_lamda(static_cast<QTimerStartIntFunc>(&QTimer::start), [](QTimer *, int) {});

        stub.set_lamda(ADDR(Application, instance), []() -> Application * {
            return canvas_test::sharedApp();
        });
        stub.set_lamda(ADDR(Application, appAttribute),
                       [](Application::ApplicationAttribute) -> QVariant { return QVariant(); });

        manager = new CanvasManager();
        srcModel = new FileInfoModel();
        proxyModel = new CanvasProxyModel();
        proxyModel->setSourceModel(srcModel);
        selectionModel = new CanvasSelectionModel(proxyModel, nullptr);
        view = new CanvasView();

        stub.set_lamda(&CanvasManager::instance, [this]() -> CanvasManager * { return manager; });

        using ViewsFunc = QList<QSharedPointer<CanvasView>> (CanvasManager::*)() const;
        stub.set_lamda(static_cast<ViewsFunc>(&CanvasManager::views),
                       [this](CanvasManager *) -> QList<QSharedPointer<CanvasView>> {
                           QList<QSharedPointer<CanvasView>> list;
                           list.append(QSharedPointer<CanvasView>(view, [](CanvasView *) {}));
                           return list;
                       });

        using SelModelFunc = CanvasSelectionModel * (CanvasManager::*)() const;
        stub.set_lamda(static_cast<SelModelFunc>(&CanvasManager::selectionModel),
                       [this](CanvasManager *) -> CanvasSelectionModel * { return selectionModel; });

        using ModelFunc = CanvasProxyModel * (CanvasManager::*)() const;
        stub.set_lamda(static_cast<ModelFunc>(&CanvasManager::model),
                       [this](CanvasManager *) -> CanvasProxyModel * { return proxyModel; });

        stub.set_lamda(ADDR(CanvasView, screenNum), [](CanvasView *) -> int { return 1; });
        stub.set_lamda(ADDR(CanvasView, winId), [](CanvasView *) -> WId { return 12345; });

        using ViewModelFunc = CanvasProxyModel * (CanvasView::*)() const;
        stub.set_lamda(static_cast<ViewModelFunc>(&CanvasView::model),
                       [this](CanvasView *) -> CanvasProxyModel * { return proxyModel; });

        using ViewSelFunc = CanvasSelectionModel * (CanvasView::*)() const;
        stub.set_lamda(static_cast<ViewSelFunc>(&CanvasView::selectionModel),
                       [this](CanvasView *) -> CanvasSelectionModel * { return selectionModel; });

        using SelectedUrlsFunc = QList<QUrl> (CanvasSelectionModel::*)() const;
        stub.set_lamda(static_cast<SelectedUrlsFunc>(&CanvasSelectionModel::selectedUrls),
                       [this](CanvasSelectionModel *) -> QList<QUrl> { return selectedUrls; });
    }

    void TearDown() override
    {
        FileOperatorProxy::instance()->clearTouchFileData();
        FileOperatorProxy::instance()->clearRenameFileData();
        FileOperatorProxy::instance()->clearPasteFileData();

        dpfSignalDispatcher->removeGlobalEventFilter(filterObj);
        delete filterObj;

        delete manager;
        delete selectionModel;
        delete proxyModel;
        delete srcModel;
        delete view;
        stub.clear();
    }

    QObject *filterObj = nullptr;
    int publishCount = 0;
    CanvasManager *manager = nullptr;
    CanvasProxyModel *proxyModel = nullptr;
    FileInfoModel *srcModel = nullptr;
    CanvasSelectionModel *selectionModel = nullptr;
    CanvasView *view = nullptr;
    QList<QUrl> selectedUrls;
    stub_ext::StubExt stub;
};

// Empty selection → moveToTrash must NOT publish any event
TEST_F(FileOperatorProxyEmptySel, MoveToTrash_EmptySelection_DoesNotPublish)
{
    // Arrange
    selectedUrls.clear();
    publishCount = 0;

    // Act
    FileOperatorProxy::instance()->moveToTrash(view);

    // Assert
    EXPECT_EQ(publishCount, 0);
}

// Non-empty selection → moveToTrash MUST publish exactly one event
TEST_F(FileOperatorProxyEmptySel, MoveToTrash_NonEmptySelection_PublishesEvent)
{
    // Arrange
    selectedUrls = { QUrl("file:///tmp/ut-empty-sel-a.txt"),
                     QUrl("file:///tmp/ut-empty-sel-b.txt") };
    publishCount = 0;

    // Act
    FileOperatorProxy::instance()->moveToTrash(view);

    // Assert
    EXPECT_EQ(publishCount, 1);
}

// Empty selection → deleteFiles must NOT publish any event
TEST_F(FileOperatorProxyEmptySel, DeleteFiles_EmptySelection_DoesNotPublish)
{
    // Arrange
    selectedUrls.clear();
    publishCount = 0;

    // Act
    FileOperatorProxy::instance()->deleteFiles(view);

    // Assert
    EXPECT_EQ(publishCount, 0);
}

// Non-empty selection → deleteFiles MUST publish exactly one event
TEST_F(FileOperatorProxyEmptySel, DeleteFiles_NonEmptySelection_PublishesEvent)
{
    // Arrange
    selectedUrls = { QUrl("file:///tmp/ut-empty-sel-c.txt"),
                     QUrl("file:///tmp/ut-empty-sel-d.txt") };
    publishCount = 0;

    // Act
    FileOperatorProxy::instance()->deleteFiles(view);

    // Assert
    EXPECT_EQ(publishCount, 1);
}
