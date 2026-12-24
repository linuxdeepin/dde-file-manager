// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Tests for commit e7c0c03ca: isAutoRepeat() guard on Delete,
// Ctrl+D, and Shift+Delete in ShortcutHelper.
//
// Branch list for ShortcutHelper (relevant cases):
// B1: normalKeyPressEventHandle / Key_Delete + !isAutoRepeat -> moveToTrash()  | case: DeleteKey_NoAutoRepeat_CallsMoveToTrash
// B2: normalKeyPressEventHandle / Key_Delete + isAutoRepeat  -> skip            | case: DeleteKey_AutoRepeat_DoesNotCallMoveToTrash
// B3: processKeyPressEvent / Ctrl+Key_D + !isAutoRepeat -> moveToTrash()       | case: CtrlKeyD_NoAutoRepeat_CallsMoveToTrash
// B4: processKeyPressEvent / Ctrl+Key_D + isAutoRepeat  -> skip                | case: CtrlKeyD_AutoRepeat_DoesNotCallMoveToTrash
// B5: processKeyPressEvent / Shift+Key_Delete + !isAutoRepeat -> deleteFiles() | case: ShiftKeyDelete_NoAutoRepeat_CallsDeleteFiles
// B6: processKeyPressEvent / Shift+Key_Delete + isAutoRepeat  -> skip          | case: ShiftKeyDelete_AutoRepeat_DoesNotCallDeleteFiles

#include <gtest/gtest.h>
#include "stubext.h"

#include "utils/shortcuthelper.h"
#include "views/fileview.h"

#include <QKeyEvent>
#include <QUrl>

using namespace dfmplugin_workspace;
using namespace dfmbase;

class ShortcutHelperAutoRepeat : public ::testing::Test
{
protected:
    void SetUp() override
    {
        fileView = new FileView(QUrl());
        shortcutHelper = new ShortcutHelper(fileView);

        // Stub moveToTrash and deleteFiles to track calls
        stub.set_lamda(ADDR(ShortcutHelper, moveToTrash),
                       [this](ShortcutHelper *) {
                           __DBG_STUB_INVOKE__
                           moveToTrashCount++;
                       });

        stub.set_lamda(ADDR(ShortcutHelper, deleteFiles),
                       [this](ShortcutHelper *) {
                           __DBG_STUB_INVOKE__
                           deleteFilesCount++;
                       });
    }

    void TearDown() override
    {
        delete shortcutHelper;
        delete fileView;
        stub.clear();
    }

    FileView *fileView = nullptr;
    ShortcutHelper *shortcutHelper = nullptr;
    stub_ext::StubExt stub;
    int moveToTrashCount = 0;
    int deleteFilesCount = 0;
};

// Delete key non-autoRepeat → moveToTrash called once
TEST_F(ShortcutHelperAutoRepeat, DeleteKey_NoAutoRepeat_CallsMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);

    // Act
    shortcutHelper->processKeyPressEvent(&event);

    // Assert
    EXPECT_EQ(moveToTrashCount, 1);
}

// Delete key autoRepeat → moveToTrash NOT called
TEST_F(ShortcutHelperAutoRepeat, DeleteKey_AutoRepeat_DoesNotCallMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, QString(), true);

    // Act
    shortcutHelper->processKeyPressEvent(&event);

    // Assert
    EXPECT_EQ(moveToTrashCount, 0);
}

// Ctrl+D non-autoRepeat → moveToTrash called once
TEST_F(ShortcutHelperAutoRepeat, CtrlKeyD_NoAutoRepeat_CallsMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_D, Qt::ControlModifier);

    // Act
    shortcutHelper->processKeyPressEvent(&event);

    // Assert
    EXPECT_EQ(moveToTrashCount, 1);
}

// Ctrl+D autoRepeat → moveToTrash NOT called
TEST_F(ShortcutHelperAutoRepeat, CtrlKeyD_AutoRepeat_DoesNotCallMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_D, Qt::ControlModifier, QString(), true);

    // Act
    shortcutHelper->processKeyPressEvent(&event);

    // Assert
    EXPECT_EQ(moveToTrashCount, 0);
}

// Shift+Delete non-autoRepeat → deleteFiles called once
TEST_F(ShortcutHelperAutoRepeat, ShiftKeyDelete_NoAutoRepeat_CallsDeleteFiles)
{
    // Arrange
    deleteFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::ShiftModifier);

    // Act
    shortcutHelper->processKeyPressEvent(&event);

    // Assert
    EXPECT_EQ(deleteFilesCount, 1);
}

// Shift+Delete autoRepeat → deleteFiles NOT called
TEST_F(ShortcutHelperAutoRepeat, ShiftKeyDelete_AutoRepeat_DoesNotCallDeleteFiles)
{
    // Arrange
    deleteFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::ShiftModifier, QString(), true);

    // Act
    shortcutHelper->processKeyPressEvent(&event);

    // Assert
    EXPECT_EQ(deleteFilesCount, 0);
}
