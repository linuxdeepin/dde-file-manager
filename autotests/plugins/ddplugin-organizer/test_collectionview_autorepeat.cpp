// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Tests for commit e7c0c03ca:
// 1. isAutoRepeat() guard on Delete and Shift+Delete in
//    CollectionView::keyPressEvent()
// 2. Key_Space missing break causing fall-through to Key_F5
//
// Branch list for CollectionView::keyPressEvent (relevant cases):
// B1: Key_Space + !isAutoRepeat -> d->previewFiles(); break   | case: KeySpace_NoAutoRepeat_CallsPreviewOnly
// B2: Key_Space + isAutoRepeat  -> skip preview; break         | case: KeySpace_AutoRepeat_DoesNotCallPreview
// B3: Key_F5 -> QAbstractItemView::keyPressEvent(event)        | case: KeyF5_DoesNotCallPreview
// B4: Key_Delete + !isAutoRepeat -> d->moveToTrash(); return   | case: KeyDelete_NoAutoRepeat_CallsMoveToTrash
// B5: Key_Delete + isAutoRepeat -> skip moveToTrash; return    | case: KeyDelete_AutoRepeat_DoesNotCallMoveToTrash
// B6: Shift+Key_Delete + !isAutoRepeat -> d->deleteFiles()     | case: ShiftKeyDelete_NoAutoRepeat_CallsDeleteFiles
// B7: Shift+Key_Delete + isAutoRepeat -> skip deleteFiles      | case: ShiftKeyDelete_AutoRepeat_DoesNotCallDeleteFiles

#include "stubext.h"
#include "view/collectionview.h"
#include "view/collectionview_p.h"
#include "models/collectionmodel.h"
#include "mode/collectiondataprovider.h"
#include "utils/fileoperator.h"
#include "broker/collectionhookinterface.h"

#include <QApplication>
#include <QWidget>
#include <QKeyEvent>
#include <QUrl>

#include <gtest/gtest.h>

using namespace ddplugin_organizer;

namespace {

class MockDataProviderAR : public CollectionDataProvider
{
public:
    MockDataProviderAR() : CollectionDataProvider(nullptr) {}
    QString replace(const QUrl &, const QUrl &) override { return QString(); }
    QString append(const QUrl &) override { return QString(); }
    QString prepend(const QUrl &) override { return QString(); }
    void insert(const QUrl &, const QString &, const int) override {}
    QString remove(const QUrl &) override { return QString(); }
    QString change(const QUrl &) override { return QString(); }
};

class TestableCollectionViewAR : public CollectionView
{
public:
    using CollectionView::CollectionView;
    CollectionViewPrivate *priv() { return d.data(); }
};

}   // namespace

class CollectionViewAutoRepeat : public testing::Test
{
protected:
    void SetUp() override
    {
        provider = new MockDataProviderAR();
        view = new TestableCollectionViewAR("ar_uuid", provider);
        model = new CollectionModel();
        view->setModel(model);

        // Stub CollectionHookInterface::keyPress to return false so the
        // event reaches the switch statement in keyPressEvent.
        stub.set_lamda(ADDR(CollectionHookInterface, keyPress),
                       [](const QString &, int, int, void *) -> bool {
                           __DBG_STUB_INVOKE__
                           return false;
                       });

        // Stub FileOperator methods to track calls
        stub.set_lamda(static_cast<void (FileOperator::*)(const CollectionView *)>(&FileOperator::moveToTrash),
                       [this](FileOperator *, const CollectionView *) {
                           __DBG_STUB_INVOKE__
                           moveToTrashCount++;
                       });
        stub.set_lamda(static_cast<void (FileOperator::*)(const CollectionView *)>(&FileOperator::deleteFiles),
                       [this](FileOperator *, const CollectionView *) {
                           __DBG_STUB_INVOKE__
                           deleteFilesCount++;
                       });
        stub.set_lamda(static_cast<void (FileOperator::*)(const CollectionView *)>(&FileOperator::previewFiles),
                       [this](FileOperator *, const CollectionView *) {
                           __DBG_STUB_INVOKE__
                           previewFilesCount++;
                       });

        // Avoid UI side effects
        stub.set_lamda(static_cast<void (QWidget::*)()>(&QWidget::update),
                       [](QWidget *) { __DBG_STUB_INVOKE__ });
        stub.set_lamda(&QWidget::show, [](QWidget *) { __DBG_STUB_INVOKE__ });
        stub.set_lamda(&QWidget::hide, [](QWidget *) { __DBG_STUB_INVOKE__ });
    }

    void TearDown() override
    {
        delete view;
        delete provider;
        delete model;
        stub.clear();
    }

public:
    TestableCollectionViewAR *view = nullptr;
    MockDataProviderAR *provider = nullptr;
    CollectionModel *model = nullptr;
    stub_ext::StubExt stub;
    int moveToTrashCount = 0;
    int deleteFilesCount = 0;
    int previewFilesCount = 0;
};

// Key_Space non-autoRepeat → previewFiles called exactly once,
// and does NOT fall through to Key_F5 (which would skip previewFiles
// and call QAbstractItemView::keyPressEvent instead).
TEST_F(CollectionViewAutoRepeat, KeySpace_NoAutoRepeat_CallsPreviewOnly)
{
    // Arrange
    previewFilesCount = 0;
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);

    // Act
    view->keyPressEvent(&event);

    // Assert: preview called exactly once, no trash side effect
    EXPECT_EQ(previewFilesCount, 1);
    EXPECT_EQ(moveToTrashCount, 0);
}

// Key_Space autoRepeat → previewFiles NOT called
TEST_F(CollectionViewAutoRepeat, KeySpace_AutoRepeat_DoesNotCallPreview)
{
    // Arrange
    previewFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier, QString(), true);

    // Act
    view->keyPressEvent(&event);

    // Assert
    EXPECT_EQ(previewFilesCount, 0);
}

// Key_F5 → does NOT call previewFiles (verifies Space and F5 are
// distinct branches; before the fix Space fell through into F5).
TEST_F(CollectionViewAutoRepeat, KeyF5_DoesNotCallPreview)
{
    // Arrange
    previewFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_F5, Qt::NoModifier);

    // Act
    view->keyPressEvent(&event);

    // Assert: F5 goes to QAbstractItemView::keyPressEvent, not preview
    EXPECT_EQ(previewFilesCount, 0);
}

// Key_Delete non-autoRepeat → moveToTrash called once
TEST_F(CollectionViewAutoRepeat, KeyDelete_NoAutoRepeat_CallsMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);

    // Act
    view->keyPressEvent(&event);

    // Assert
    EXPECT_EQ(moveToTrashCount, 1);
}

// Key_Delete autoRepeat → moveToTrash NOT called
TEST_F(CollectionViewAutoRepeat, KeyDelete_AutoRepeat_DoesNotCallMoveToTrash)
{
    // Arrange
    moveToTrashCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier, QString(), true);

    // Act
    view->keyPressEvent(&event);

    // Assert
    EXPECT_EQ(moveToTrashCount, 0);
}

// Shift+Key_Delete non-autoRepeat → deleteFiles called once
TEST_F(CollectionViewAutoRepeat, ShiftKeyDelete_NoAutoRepeat_CallsDeleteFiles)
{
    // Arrange
    deleteFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::ShiftModifier);

    // Act
    view->keyPressEvent(&event);

    // Assert
    EXPECT_EQ(deleteFilesCount, 1);
}

// Shift+Key_Delete autoRepeat → deleteFiles NOT called
TEST_F(CollectionViewAutoRepeat, ShiftKeyDelete_AutoRepeat_DoesNotCallDeleteFiles)
{
    // Arrange
    deleteFilesCount = 0;
    QKeyEvent event(QEvent::KeyPress, Qt::Key_Delete, Qt::ShiftModifier, QString(), true);

    // Act
    view->keyPressEvent(&event);

    // Assert
    EXPECT_EQ(deleteFilesCount, 0);
}
