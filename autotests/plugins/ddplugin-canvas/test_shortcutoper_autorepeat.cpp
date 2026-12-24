// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Tests for commit e7c0c03ca: isAutoRepeat() guard on Delete,
// Shift+Delete, and Ctrl+D in ShortcutOper::keyPressed().
// Before the fix, holding the Delete key continuously triggered
// moveToTrash()/deleteFiles() because autoRepeat events were not filtered.

#include "stubext.h"
#include "view/operator/shortcutoper.h"
#include "view/operator/fileoperatorproxy.h"
#include "view/canvasview.h"
#include "model/canvasproxymodel.h"
#include "model/canvasselectionmodel.h"

#include <gtest/gtest.h>
#include <QApplication>
#include <QWidget>
#include <QKeyEvent>

using namespace ddplugin_canvas;

class ShortcutOperAutoRepeat : public testing::Test
{
protected:
    void SetUp() override
    {
        if (!QApplication::instance()) {
            int argc = 0;
            char **argv = nullptr;
            app = new QApplication(argc, argv);
        }

        parentWidget = new QWidget();
        view = new CanvasView(parentWidget);
        proxyModel = new CanvasProxyModel();
        view->setModel(proxyModel);
        selModel = new CanvasSelectionModel(proxyModel, view);
        view->setSelectionModel(selModel);
        oper = new ShortcutOper(view);

        // Disable shortcut guard so key handling proceeds normally
        stub.set_lamda(ADDR(ShortcutOper, disableShortcut),
                       [](ShortcutOper *) -> bool {
                           __DBG_STUB_INVOKE__
                           return false;
                       });

        // Stub FileOperatorProxy methods to track calls
        stub.set_lamda(ADDR(FileOperatorProxy, moveToTrash),
                       [this](FileOperatorProxy *, const CanvasView *) {
                           __DBG_STUB_INVOKE__
                           moveToTrashCount++;
                       });

        stub.set_lamda(ADDR(FileOperatorProxy, deleteFiles),
                       [this](FileOperatorProxy *, const CanvasView *) {
                           __DBG_STUB_INVOKE__
                           deleteFilesCount++;
                       });
    }

    void TearDown() override
    {
        delete oper;
        delete view;
        delete proxyModel;
        delete parentWidget;
        stub.clear();
    }

public:
    QApplication *app = nullptr;
    QWidget *parentWidget = nullptr;
    CanvasView *view = nullptr;
    CanvasProxyModel *proxyModel = nullptr;
    CanvasSelectionModel *selModel = nullptr;
    ShortcutOper *oper = nullptr;
    stub_ext::StubExt stub;
    int moveToTrashCount = 0;
    int deleteFilesCount = 0;
};

// Delete key without autoRepeat → moveToTrash called once
TEST_F(ShortcutOperAutoRepeat, KeyDelete_NoAutoRepeat_CallsMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);

    // Act
    bool result = oper->keyPressed(&event);

    // Assert
    EXPECT_TRUE(result);
    EXPECT_EQ(moveToTrashCount, 1);
}

// Delete key with autoRepeat → moveToTrash NOT called
TEST_F(ShortcutOperAutoRepeat, KeyDelete_AutoRepeat_DoesNotCallMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, QString(), true);

    // Act
    bool result = oper->keyPressed(&event);

    // Assert
    EXPECT_TRUE(result);
    EXPECT_EQ(moveToTrashCount, 0);
}

// Shift+Delete without autoRepeat → deleteFiles called once
TEST_F(ShortcutOperAutoRepeat, ShiftKeyDelete_NoAutoRepeat_CallsDeleteFiles)
{
    // Arrange
    deleteFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::ShiftModifier);

    // Act
    bool result = oper->keyPressed(&event);

    // Assert
    EXPECT_TRUE(result);
    EXPECT_EQ(deleteFilesCount, 1);
}

// Shift+Delete with autoRepeat → deleteFiles NOT called
TEST_F(ShortcutOperAutoRepeat, ShiftKeyDelete_AutoRepeat_DoesNotCallDeleteFiles)
{
    // Arrange
    deleteFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::ShiftModifier, QString(), true);

    // Act
    bool result = oper->keyPressed(&event);

    // Assert
    EXPECT_TRUE(result);
    EXPECT_EQ(deleteFilesCount, 0);
}

// Ctrl+D without autoRepeat → moveToTrash called once
TEST_F(ShortcutOperAutoRepeat, CtrlKeyD_NoAutoRepeat_CallsMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_D, Qt::ControlModifier);

    // Act
    bool result = oper->keyPressed(&event);

    // Assert
    EXPECT_TRUE(result);
    EXPECT_EQ(moveToTrashCount, 1);
}

// Ctrl+D with autoRepeat → moveToTrash NOT called
TEST_F(ShortcutOperAutoRepeat, CtrlKeyD_AutoRepeat_DoesNotCallMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_D, Qt::ControlModifier, QString(), true);

    // Act
    bool result = oper->keyPressed(&event);

    // Assert
    EXPECT_TRUE(result);
    EXPECT_EQ(moveToTrashCount, 0);
}
