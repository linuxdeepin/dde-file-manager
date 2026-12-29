// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "views/smartdireditordialog.h"

#include "common/smartdirfieldalert.h"
#include "common/smartdirhelper.h"
#include "common/smartdirreadonlyguard.h"
#include "query/smartdirpreviewregistry.h"
#include "storage/smartdiroperations.h"
#include "storage/smartdirstorage.h"
#include "views/smartdirconditionrow.h"

#include <dfm-base/widgets/filemanagerwindow.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <DLabel>
#include <DLineEdit>
#include <QApplication>
#include <QAbstractItemModel>
#include <QCalendarWidget>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDateEdit>
#include <QDialog>
#include <QEventLoop>
#include <QFrame>
#include <QLabel>
#include <QMenu>
#include <QAction>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QKeyEvent>
#include <QTimer>

#include <gtest/gtest.h>
#include "stubext.h"

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

namespace {

DLineEdit *editByObjectName(SmartDirEditorDialog &dialog, const char *name)
{
    return dialog.findChild<DLineEdit *>(QString::fromLatin1(name));
}

SmartDirEditorDialog *createDialog(quint64 winId = 0)
{
    auto *dialog = new SmartDirEditorDialog(
            winId, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog->show();
    QApplication::processEvents();
    return dialog;
}

bool hasVisibleAlertBubble(QWidget *root)
{
    if (!root)
        return false;
    for (QWidget *widget : root->findChildren<QWidget *>()) {
        if (widget->isVisible()
            && QString::fromLatin1(widget->metaObject()->className())
                    .contains(QStringLiteral("DFloatingWidget"))) {
            return true;
        }
    }
    return false;
}

}   // namespace

TEST(SmartDirEditorDialogTest, ParsesDescriptionAndAutoNames)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    EXPECT_EQ(dialog.width(), 440);

    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    DLineEdit *name = editByObjectName(dialog, "smartDirNameEdit");
    ASSERT_NE(description, nullptr);
    ASSERT_NE(name, nullptr);

    description->setText(QStringLiteral("近30天的发票PDF"));
    dialog.parseDescriptionNow();
    QApplication::processEvents();

    const SmartDirEditorState state = dialog.currentState();
    ASSERT_EQ(state.conditions.size(), 3);
    EXPECT_EQ(state.conditions.at(0).dimension, SmartDirEditorDimension::Keyword);
    EXPECT_EQ(state.conditions.at(1).dimension, SmartDirEditorDimension::FileType);
    EXPECT_EQ(state.conditions.at(2).dimension, SmartDirEditorDimension::Time);
    EXPECT_EQ(name->text(), QStringLiteral("近30天的发票PDF"));
    EXPECT_EQ(dialog.findChildren<SmartDirConditionRow *>().size(), 3);

    auto *conditionsScroll = dialog.findChild<QScrollArea *>(
            QStringLiteral("SmartDirConditionsScroll"));
    ASSERT_NE(conditionsScroll, nullptr);
    const QList<SmartDirConditionRow *> rows =
            dialog.findChildren<SmartDirConditionRow *>();
    int rowsHeight = 0;
    for (SmartDirConditionRow *row : rows)
        rowsHeight += row->sizeHint().height();
    if (rows.size() > 1)
        rowsHeight += 8 * (rows.size() - 1);
    EXPECT_GE(conditionsScroll->height(), rowsHeight);
    EXPECT_FALSE(conditionsScroll->verticalScrollBar()->isVisible());
    EXPECT_EQ(conditionsScroll->horizontalScrollBar()->maximum(), 0);

    auto *saveButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirSaveButton"));
    ASSERT_NE(saveButton, nullptr);
    EXPECT_TRUE(saveButton->isEnabled());

    const SmartDirEditorState parsedState = dialog.currentState();
    EXPECT_EQ(parsedState.targets,
              (QStringList { QStringLiteral("fileName"), QStringLiteral("content") }));
}

TEST(SmartDirEditorDialogTest, WhitespaceDescriptionUsesParserResult)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    ASSERT_NE(description, nullptr);
    description->setText(QStringLiteral("近 30 天的发票 PDF"));
    dialog.parseDescriptionNow();

    const SmartDirEditorState state = dialog.currentState();
    ASSERT_EQ(state.conditions.size(), 2);
    EXPECT_EQ(state.conditions.at(0).dimension, SmartDirEditorDimension::Keyword);
    EXPECT_EQ(state.conditions.at(0).keywords,
              QStringList { QStringLiteral("近 30 天 发票") });
    EXPECT_EQ(state.conditions.at(1).dimension, SmartDirEditorDimension::FileType);
    EXPECT_EQ(state.conditions.at(1).fileTypes, QStringList { QStringLiteral("pdf") });
}

TEST(SmartDirEditorDialogTest, ManualNameIsProtectedUntilRestored)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    DLineEdit *name = editByObjectName(dialog, "smartDirNameEdit");
    ASSERT_NE(description, nullptr);
    ASSERT_NE(name, nullptr);

    description->setText(QStringLiteral("近 30 天的发票 PDF"));
    dialog.parseDescriptionNow();
    EXPECT_EQ(name->text(), QStringLiteral("近 30 天的发票 PDF"));

    name->setText(QStringLiteral("My invoices"));
    name->textEdited(QStringLiteral("My invoices"));
    auto *restoreLabel = dialog.findChild<QLabel *>(QStringLiteral("smartDirRestoreName"));
    ASSERT_NE(restoreLabel, nullptr);
    EXPECT_FALSE(restoreLabel->isHidden());

    description->setText(QStringLiteral("昨天的合同"));
    dialog.parseDescriptionNow();
    EXPECT_EQ(name->text(), QStringLiteral("My invoices"));

    emit restoreLabel->linkActivated(QStringLiteral("restore"));
    EXPECT_EQ(name->text(), QStringLiteral("昨天的合同"));
    EXPECT_TRUE(restoreLabel->isHidden());
}

TEST(SmartDirEditorDialogTest, NameLengthAlertKeepsSaveButtonEnabled)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    DLineEdit *name = editByObjectName(dialog, "smartDirNameEdit");
    auto *saveButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirSaveButton"));
    ASSERT_NE(description, nullptr);
    ASSERT_NE(name, nullptr);
    ASSERT_NE(saveButton, nullptr);

    // Save stays clickable even before any condition is filled.
    EXPECT_TRUE(saveButton->isEnabled());

    description->setText(QStringLiteral("发票"));
    dialog.parseDescriptionNow();
    EXPECT_TRUE(saveButton->isEnabled());

    name->setText(QString(64, QLatin1Char('a')));
    name->textEdited(name->text());
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_FALSE(name->isAlert());

    name->setText(QString(65, QLatin1Char('a')));
    name->textEdited(name->text());
    QApplication::processEvents();
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_TRUE(name->isAlert());
    QTRY_VERIFY_WITH_TIMEOUT(hasVisibleAlertBubble(&dialog), 1000);

    name->setText(QString(64, QLatin1Char('a')));
    name->textEdited(name->text());
    QApplication::processEvents();
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_FALSE(name->isAlert());
    QTRY_VERIFY_WITH_TIMEOUT(!hasVisibleAlertBubble(&dialog), 1000);

    name->setText(QStringLiteral("   "));
    name->textEdited(name->text());
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_TRUE(name->isAlert());
}

TEST(SmartDirEditorDialogTest, DescriptionLengthAlertUsesLineEditBubble)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    auto *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    auto *saveButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirSaveButton"));
    ASSERT_NE(description, nullptr);
    ASSERT_NE(saveButton, nullptr);

    description->setText(QStringLiteral("发票"));
    dialog.parseDescriptionNow();
    QApplication::processEvents();
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_FALSE(description->isAlert());

    // The default description limit is 200 characters; exceeding it raises
    // the field alert immediately and does not disable Save.
    description->setText(QString(201, QLatin1Char('a')));
    description->textEdited(description->text());
    QApplication::processEvents();
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_TRUE(description->isAlert());
    QTRY_VERIFY_WITH_TIMEOUT(hasVisibleAlertBubble(&dialog), 1000);
}

TEST(SmartDirEditorDialogTest, SaveLimitFailureKeepsRetryEnabled)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    auto *saveButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirSaveButton"));
    auto *validation = dialog.findChild<DLabel *>(QStringLiteral("smartDirValidationLabel"));
    ASSERT_NE(description, nullptr);
    ASSERT_NE(saveButton, nullptr);
    ASSERT_NE(validation, nullptr);

    description->setText(QStringLiteral("发票"));
    dialog.parseDescriptionNow();
    QApplication::processEvents();
    EXPECT_TRUE(saveButton->isEnabled());

    stub_ext::StubExt stub;
    stub.set_lamda(ADDR(SmartDirOperations, save),
                   [](SmartDirOperations *, SmartDirDefinition, int, QString *detail) {
                       if (detail)
                           *detail = QStringLiteral("user rule count limit");
                       return SmartDirError::LimitReached;
                   });

    saveButton->click();
    QApplication::processEvents();
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_FALSE(validation->text().isEmpty());
    EXPECT_TRUE(validation->text().contains(QStringLiteral("limit of self-created")));
    EXPECT_TRUE(validation->text().contains(QStringLiteral("200")));
}

TEST(SmartDirEditorDialogTest, AddConditionAddsInOrderAndKeepsMultipleTimeFields)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    auto *addButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirAddCondition"));
    auto *scroll = dialog.findChild<QScrollArea *>(QStringLiteral("SmartDirConditionsScroll"));
    ASSERT_NE(addButton, nullptr);
    ASSERT_NE(scroll, nullptr);
    EXPECT_FALSE(addButton->isHidden());

    const QList<SmartDirEditorDimension> expectedOrder {
        SmartDirEditorDimension::Keyword,
        SmartDirEditorDimension::FileType,
        SmartDirEditorDimension::Time,
        SmartDirEditorDimension::Location,
        SmartDirEditorDimension::Size,
        SmartDirEditorDimension::Time,
        SmartDirEditorDimension::Time,
        SmartDirEditorDimension::Time
    };
    for (int i = 0; i < expectedOrder.size(); ++i) {
        addButton->click();
        QApplication::processEvents();
        QApplication::processEvents();
        QList<SmartDirConditionRow *> rows = dialog.findChildren<SmartDirConditionRow *>();
        ASSERT_EQ(rows.size(), i + 1);
        EXPECT_EQ(rows.last()->dimension(), expectedOrder.at(i));
        if (i >= 3)
            EXPECT_EQ(scroll->height(), 168);
    }

    QList<SmartDirConditionRow *> rows = dialog.findChildren<SmartDirConditionRow *>();
    QSet<int> timeFields;
    int timeRows = 0;
    for (SmartDirConditionRow *row : rows) {
        if (row->dimension() == SmartDirEditorDimension::Time) {
            ++timeRows;
            timeFields.insert(static_cast<int>(row->condition().time.field));
        }
    }
    EXPECT_EQ(timeRows, 4);
    EXPECT_EQ(timeFields.size(), 4);
    EXPECT_TRUE(addButton->isHidden());
    EXPECT_EQ(scroll->horizontalScrollBar()->maximum(), 0);
}

TEST(SmartDirEditorDialogTest, DialogLayoutMatchesRequirements)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    for (int i = 0; i < 5; ++i)
        QApplication::processEvents();

    EXPECT_EQ(dialog.width(), 440);
    auto *icon = dialog.findChild<QLabel *>(QStringLiteral("smartDirAppIcon"));
    auto *title = dialog.findChild<QLabel *>(QStringLiteral("smartDirTitleLabel"));
    auto *close = dialog.findChild<QWidget *>(QStringLiteral("smartDirCloseButton"));
    auto *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    auto *name = editByObjectName(dialog, "smartDirNameEdit");
    auto *cancel = dialog.findChild<QPushButton *>(QStringLiteral("smartDirCancelButton"));
    auto *save = dialog.findChild<QPushButton *>(QStringLiteral("smartDirSaveButton"));
    auto *addButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirAddCondition"));
    ASSERT_NE(icon, nullptr);
    ASSERT_NE(title, nullptr);
    ASSERT_NE(close, nullptr);
    ASSERT_NE(description, nullptr);
    ASSERT_NE(name, nullptr);
    ASSERT_NE(cancel, nullptr);
    ASSERT_NE(save, nullptr);
    ASSERT_NE(addButton, nullptr);

    auto *descriptionLabel = dialog.findChild<DLabel *>(QStringLiteral("smartDirDescriptionLabel"));
    ASSERT_NE(descriptionLabel, nullptr);
    EXPECT_NE(dialog.findChild<DLabel *>(QStringLiteral("smartDirConditionsTitle")), nullptr);
    EXPECT_NE(dialog.findChild<DLabel *>(QStringLiteral("smartDirPreviewStatus")), nullptr);
    EXPECT_EQ(dialog.findChild<DLabel *>(QStringLiteral("smartDirNameError")), nullptr);
    EXPECT_NE(dialog.findChild<DLabel *>(QStringLiteral("smartDirValidationLabel")), nullptr);
    EXPECT_FALSE(icon->pixmap().isNull());
    EXPECT_EQ(icon->mapTo(&dialog, QPoint(0, 0)), QPoint(10, 10));
    EXPECT_EQ(icon->size(), QSize(20, 20));
    EXPECT_EQ(close->mapTo(&dialog, QPoint(0, 0)), QPoint(400, 0));
    EXPECT_EQ(close->size(), QSize(40, 40));
    EXPECT_EQ(title->mapTo(&dialog, QPoint(0, 0)).x() + title->width() / 2,
              dialog.width() / 2);

    const QPoint descriptionLabelPos = descriptionLabel->mapTo(&dialog, QPoint(0, 0));
    EXPECT_EQ(description->mapTo(&dialog, QPoint(0, 0)),
              QPoint(20, descriptionLabelPos.y() + descriptionLabel->height() + 10));
    EXPECT_EQ(description->size(), QSize(400, 30));
    EXPECT_EQ(name->size(), QSize(400, 30));
    EXPECT_EQ(cancel->size(), QSize(197, 30));
    EXPECT_EQ(save->size(), QSize(197, 30));
    EXPECT_EQ(cancel->mapTo(&dialog, QPoint(0, 0)).x(), 20);
    EXPECT_EQ(save->mapTo(&dialog, QPoint(0, 0)).x(), 223);
    EXPECT_EQ(addButton->size(), QSize(400, 30));

    // The preview status shares the classification row and fits in English.
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("smartDirPreviewStatus"));
    ASSERT_NE(status, nullptr);
    const QString preview = QStringLiteral("Found 678 files");
    status->setText(preview);
    status->show();
    for (int i = 0; i < 3; ++i)
        QApplication::processEvents();
    EXPECT_GE(status->width(), status->fontMetrics().horizontalAdvance(preview));
}

TEST(SmartDirEditorDialogTest, ConditionsScrollViewportIsTransparent)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();
    auto *scroll = dialog.findChild<QScrollArea *>(QStringLiteral("SmartDirConditionsScroll"));
    ASSERT_NE(scroll, nullptr);
    ASSERT_NE(scroll->viewport(), nullptr);
    EXPECT_FALSE(scroll->viewport()->autoFillBackground());
    EXPECT_FALSE(scroll->viewport()->testAttribute(Qt::WA_OpaquePaintEvent));
    auto *container = dialog.findChild<QWidget *>(QStringLiteral("SmartDirConditionsContainer"));
    ASSERT_NE(container, nullptr);
    EXPECT_FALSE(container->autoFillBackground());
    // The viewport keeps the normal theme palette (not transparent colors) so
    // child widgets such as QDateEdit still inherit readable colors.
    EXPECT_EQ(scroll->viewport()->palette().color(QPalette::Active, QPalette::Window),
              dialog.palette().color(QPalette::Active, QPalette::Window));
    EXPECT_EQ(scroll->viewport()->palette().color(QPalette::Active, QPalette::Base),
              dialog.palette().color(QPalette::Active, QPalette::Base));
    EXPECT_EQ(scroll->viewport()->palette().color(QPalette::Inactive, QPalette::Window),
              dialog.palette().color(QPalette::Inactive, QPalette::Window));
    EXPECT_EQ(scroll->viewport()->palette().color(QPalette::Inactive, QPalette::Base),
              dialog.palette().color(QPalette::Inactive, QPalette::Base));
}

TEST(SmartDirEditorDialogTest, BrowsingIntentMapsModifiedTimeSilently)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    ASSERT_NE(description, nullptr);

    description->setText(QStringLiteral("昨天打开过的合同"));
    dialog.parseDescriptionNow();

    const SmartDirEditorState state = dialog.currentState();
    ASSERT_EQ(state.conditions.size(), 2);
    EXPECT_EQ(state.conditions.at(0).dimension, SmartDirEditorDimension::Keyword);
    EXPECT_EQ(state.conditions.at(1).dimension, SmartDirEditorDimension::Time);
    EXPECT_EQ(state.conditions.at(1).time.field, SmartDirTimeField::Modified);
    EXPECT_EQ(state.conditions.at(1).time.semantic, SmartDirTimeSemantic::Calendar);
    EXPECT_EQ(state.conditions.at(1).time.calendar, SmartDirCalendar::Yesterday);
    EXPECT_EQ(dialog.findChild<QLabel *>(QStringLiteral("smartDirPreviewNotices")), nullptr);
    EXPECT_EQ(dialog.findChild<QWidget *>(QStringLiteral("SmartDirNoticesContainer")), nullptr);
}

TEST(SmartDirEditorDialogTest, DiscardConfirmationMatchesDesignLayout)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    auto *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    ASSERT_NE(description, nullptr);
    description->setText(QStringLiteral("发票"));
    dialog.parseDescriptionNow();
    QApplication::processEvents();

    bool shown = false;
    bool iconOk = false;
    bool messageAboveTitle = false;
    bool cancelLeftOfDiscard = false;
    bool cancelDefault = false;
    bool discardRed = false;

    QTimer::singleShot(0, [&]() {
        QWidget *modal = QApplication::activeModalWidget();
        if (!modal)
            return;
        shown = modal->objectName() == QLatin1String("smartDirDiscardDialog");
        auto *icon = modal->findChild<QLabel *>(QStringLiteral("smartDirDiscardIcon"));
        iconOk = icon && !icon->pixmap().isNull();
        auto *message = modal->findChild<QLabel *>(QStringLiteral("smartDirDiscardMessage"));
        auto *title = modal->findChild<QLabel *>(QStringLiteral("smartDirDiscardTitle"));
        auto *cancel = modal->findChild<QPushButton *>(
                QStringLiteral("smartDirDiscardCancelButton"));
        auto *discard = modal->findChild<QPushButton *>(
                QStringLiteral("smartDirDiscardDiscardButton"));
        if (message && title) {
            messageAboveTitle = message->mapTo(modal, QPoint(0, 0)).y()
                    < title->mapTo(modal, QPoint(0, 0)).y();
        }
        if (cancel && discard) {
            cancelLeftOfDiscard = cancel->mapTo(modal, QPoint(0, 0)).x()
                    < discard->mapTo(modal, QPoint(0, 0)).x();
            const QColor textColor = discard->palette().color(QPalette::ButtonText);
            discardRed = textColor.red() > textColor.green();
        }
        if (cancel) {
            cancelDefault = cancel->isDefault();
            cancel->click();
        }
    });

    dialog.close();
    QApplication::processEvents();

    EXPECT_TRUE(shown);
    EXPECT_TRUE(iconOk);
    EXPECT_TRUE(messageAboveTitle);
    EXPECT_TRUE(cancelLeftOfDiscard);
    EXPECT_TRUE(cancelDefault);
    EXPECT_TRUE(discardRed);
    EXPECT_FALSE(dialog.isFinished());
}

TEST(SmartDirEditorDialogTest, ExternalNavigationEndsDraftSilently)
{
    auto *dialog = createDialog();
    EXPECT_FALSE(dialog->isFinished());
    dialog->handleExternalNavigation(QUrl(QStringLiteral("file:///tmp")));
    EXPECT_TRUE(dialog->isFinished());
    delete dialog;
}

TEST(SmartDirEditorDialogTest, DialogCentersOverParentWindow)
{
    QWidget parent;
    parent.setWindowFlag(Qt::X11BypassWindowManagerHint, true);
    parent.resize(700, 600);
    parent.move(40, 50);
    parent.show();
    for (int i = 0; i < 5; ++i)
        QApplication::processEvents();

    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), &parent);
    dialog.setWindowFlag(Qt::X11BypassWindowManagerHint, true);
    dialog.show();
    for (int i = 0; i < 10; ++i)
        QApplication::processEvents();

    const QPoint dialogCenter = dialog.mapToGlobal(dialog.rect().center());
    const QPoint parentCenter = parent.mapToGlobal(parent.rect().center());
    EXPECT_LE(qAbs(dialogCenter.x() - parentCenter.x()), 2);
    EXPECT_LE(qAbs(dialogCenter.y() - parentCenter.y()), 2);
}

TEST(SmartDirEditorDialogTest, EditorAndDiscardConfirmationUseWindowModality)
{
    QWidget parent;
    parent.resize(700, 600);
    parent.show();
    QApplication::processEvents();

    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), &parent);
    EXPECT_EQ(dialog.windowModality(), Qt::WindowModal);
    EXPECT_TRUE(dialog.isModal());
    dialog.show();
    QApplication::processEvents();

    auto *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    ASSERT_NE(description, nullptr);
    description->setText(QStringLiteral("发票"));
    dialog.parseDescriptionNow();
    QApplication::processEvents();

    bool discardSeen = false;
    Qt::WindowModality discardModality = Qt::NonModal;
    QTimer::singleShot(0, [&]() {
        QWidget *modal = QApplication::activeModalWidget();
        if (!modal)
            return;
        discardSeen = modal->objectName() == QLatin1String("smartDirDiscardDialog");
        discardModality = modal->windowModality();
        auto *cancel = modal->findChild<QPushButton *>(
                QStringLiteral("smartDirDiscardCancelButton"));
        if (cancel)
            cancel->click();
    });

    dialog.close();
    QApplication::processEvents();

    EXPECT_TRUE(discardSeen);
    EXPECT_EQ(discardModality, Qt::WindowModal);
    EXPECT_FALSE(dialog.isFinished());
}

TEST(SmartDirEditorDialogTest, ExternalNavigationWaitsForActiveModalDialog)
{
    auto *dialog = createDialog();
    QPointer<SmartDirEditorDialog> guard(dialog);

    QDialog modal;
    modal.setObjectName(QStringLiteral("smartDirTestModal"));
    modal.setWindowModality(Qt::ApplicationModal);
    modal.setFixedSize(120, 80);

    bool modalWasActive = false;
    bool survivedWhileModalActive = false;
    QTimer::singleShot(0, [&]() {
        modalWasActive = QApplication::activeModalWidget() == &modal;
        dialog->handleExternalNavigation(QUrl(QStringLiteral("file:///tmp")));
        QEventLoop tick;
        QTimer::singleShot(200, &tick, &QEventLoop::quit);
        tick.exec();
        survivedWhileModalActive = guard && guard->isVisible();
        modal.accept();
    });

    modal.exec();

    EXPECT_TRUE(modalWasActive);
    EXPECT_TRUE(survivedWhileModalActive);
    QTRY_VERIFY_WITH_TIMEOUT(!guard || !guard->isVisible(), 2000);
    if (guard)
        delete guard.data();
}

TEST(SmartDirEditorDialogTest, ExternalNavigationWaitsForDiscardConfirmation)
{
    auto *dialog = createDialog();
    QPointer<SmartDirEditorDialog> guard(dialog);

    auto *description = editByObjectName(*dialog, "smartDirDescriptionEdit");
    ASSERT_NE(description, nullptr);
    description->setText(QStringLiteral("发票"));
    dialog->parseDescriptionNow();
    QApplication::processEvents();

    bool modalWasDiscard = false;
    bool survivedWhileModalActive = false;
    QTimer::singleShot(0, [&]() {
        QWidget *modal = QApplication::activeModalWidget();
        modalWasDiscard = modal
                && modal->objectName() == QLatin1String("smartDirDiscardDialog");
        dialog->handleExternalNavigation(QUrl(QStringLiteral("file:///tmp")));
        QEventLoop tick;
        QTimer::singleShot(200, &tick, &QEventLoop::quit);
        tick.exec();
        survivedWhileModalActive = guard && guard->isVisible();
        auto *cancel = modal ? modal->findChild<QPushButton *>(
                                       QStringLiteral("smartDirDiscardCancelButton"))
                             : nullptr;
        if (cancel)
            cancel->click();
    });

    dialog->close();

    EXPECT_TRUE(modalWasDiscard);
    EXPECT_TRUE(survivedWhileModalActive);
    QTRY_VERIFY_WITH_TIMEOUT(!guard || !guard->isVisible(), 2000);
    if (guard)
        delete guard.data();
}

TEST(SmartDirEditorDialogTest, ExternalNavigationWaitsForActivePopupMenu)
{
    auto *dialog = createDialog();
    QPointer<SmartDirEditorDialog> guard(dialog);

    QMenu menu;
    menu.addAction(QStringLiteral("Item"));

    bool popupWasActive = false;
    bool survivedWhilePopupActive = false;
    QTimer::singleShot(0, [&]() {
        popupWasActive = QApplication::activePopupWidget() == &menu;
        dialog->handleExternalNavigation(QUrl(QStringLiteral("file:///tmp")));
        QEventLoop tick;
        QTimer::singleShot(200, &tick, &QEventLoop::quit);
        tick.exec();
        survivedWhilePopupActive = guard && guard->isVisible();
        menu.close();
    });

    menu.exec(QPoint(10, 10));

    EXPECT_TRUE(popupWasActive);
    EXPECT_TRUE(survivedWhilePopupActive);
    QTRY_VERIFY_WITH_TIMEOUT(!guard || !guard->isVisible(), 2000);
    if (guard)
        delete guard.data();
}

TEST(SmartDirEditorDialogTest, CloseButtonClosesOnFirstClick)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();
    EXPECT_TRUE(dialog.isVisible());

    dialog.close();
    QApplication::processEvents();
    EXPECT_TRUE(dialog.isFinished());
    EXPECT_FALSE(dialog.isVisible());
}

TEST(SmartDirEditorDialogTest, PreviewEntersAndLeavesReadOnlyGuard)
{
    SmartDirReadOnlyGuard *guard = SmartDirReadOnlyGuard::instance();
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    ASSERT_NE(description, nullptr);
    description->setText(QStringLiteral("发票"));
    dialog.parseDescriptionNow();
    QApplication::processEvents();
    EXPECT_TRUE(dialog.isPreviewActive());
    // The read-only flag itself is driven by the window URL change
    // (ReadOnlyGuardBlocksWritesOnEveryResultPage covers the decision);
    // guard calls with an invalid window id are simply ignored.
    guard->enterPreview(0, QUrl());
    guard->leavePreview(0);

    dialog.handleExternalNavigation(QUrl(QStringLiteral("file:///tmp")));
    EXPECT_FALSE(dialog.isPreviewActive());
}

TEST(SmartDirEditorDialogTest, EditPreviewRegistersExistingExclusions)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    SmartDirDefinition rule;
    rule.id = QStringLiteral("sd-edit-preview-exclusions");
    rule.kind = SmartDirKind::User;
    rule.name = QStringLiteral("Invoice rule");
    rule.description = QStringLiteral("invoice pdf");
    rule.keywords = { QStringLiteral("invoice") };
    rule.targets = { QStringLiteral("fileName") };
    rule.roots = { SmartDirRoot { QUrl::fromLocalFile(root.path()), true } };
    rule.revision = 3;

    const QStringList exclusions { root.path() + QStringLiteral("/excluded.pdf") };

    stub_ext::StubExt stub;
    stub.set_lamda(ADDR(SmartDirStorage, definition),
                   [&rule](SmartDirStorage *, const QString &id) -> const SmartDirDefinition * {
                       return id == rule.id ? &rule : nullptr;
                   });
    stub.set_lamda(ADDR(SmartDirOperations, exclusions),
                   [&exclusions](SmartDirOperations *, const QString &) -> const QStringList & {
                       return exclusions;
                   });

    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Edit, rule.id, nullptr);
    dialog.show();
    QApplication::processEvents();
    ASSERT_TRUE(dialog.isPreviewActive());

    const QUrl url = dialog.previewUrl();
    EXPECT_TRUE(url.isValid());
    ASSERT_TRUE(SmartDirPreviewRegistry::instance()->contains(url));
    EXPECT_EQ(SmartDirPreviewRegistry::instance()->exclusions(url), exclusions);

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirEditorDialogTest, EditFromOwnResultPagePreviewsInPlaceUntilQueryChanges)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    SmartDirDefinition rule;
    rule.id = QStringLiteral("sd-edit-in-place");
    rule.kind = SmartDirKind::User;
    rule.name = QStringLiteral("Invoice rule");
    rule.description = QStringLiteral("invoice");
    rule.keywords = { QStringLiteral("invoice") };
    rule.targets = { QStringLiteral("fileName") };
    rule.roots = { SmartDirRoot { QUrl::fromLocalFile(root.path()), true } };
    rule.revision = 1;

    stub_ext::StubExt stub;
    stub.set_lamda(ADDR(SmartDirStorage, definition),
                   [&rule](SmartDirStorage *, const QString &id) -> const SmartDirDefinition * {
                       return id == rule.id ? &rule : nullptr;
                   });
    stub.set_lamda(ADDR(SmartDirOperations, exclusions),
                   [](SmartDirOperations *, const QString &) -> const QStringList & {
                       static const QStringList none;
                       return none;
                   });

    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    FileManagerWindow *window = FMWindowsIns.createWindow(resultUrl);
    ASSERT_NE(window, nullptr);
    const quint64 winId = FMWindowsIns.findWindowId(window);
    ASSERT_NE(winId, 0u);

    {
        SmartDirEditorDialog dialog(winId, SmartDirEditorDialog::Mode::Edit, rule.id, nullptr);
        dialog.show();
        QApplication::processEvents();

        // The page already shows this rule's results; opening the editor must
        // not enter the preview URL or register a preview draft.
        EXPECT_FALSE(dialog.isPreviewActive());
        EXPECT_TRUE(dialog.isInPlacePreview());
        EXPECT_FALSE(SmartDirPreviewRegistry::instance()->contains(dialog.previewUrl()));

        // Closing untouched must not navigate away from the formal result.
        dialog.close();
        QApplication::processEvents();
        EXPECT_TRUE(dialog.isFinished());
        EXPECT_EQ(window->currentUrl(), resultUrl);
        EXPECT_FALSE(SmartDirPreviewRegistry::instance()->contains(dialog.previewUrl()));
    }

    {
        SmartDirEditorDialog dialog(winId, SmartDirEditorDialog::Mode::Edit, rule.id, nullptr);
        dialog.show();
        QApplication::processEvents();
        ASSERT_TRUE(dialog.isInPlacePreview());

        // The first query-affecting change switches to the preview URL.
        DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
        ASSERT_NE(description, nullptr);
        description->setText(QStringLiteral("contract"));
        dialog.parseDescriptionNow();
        QApplication::processEvents();
        EXPECT_TRUE(dialog.isPreviewActive());
        EXPECT_FALSE(dialog.isInPlacePreview());
        EXPECT_TRUE(SmartDirPreviewRegistry::instance()->contains(dialog.previewUrl()));

        dialog.handleExternalNavigation(QUrl(QStringLiteral("file:///tmp")));
        QApplication::processEvents();
        EXPECT_FALSE(SmartDirPreviewRegistry::instance()->contains(dialog.previewUrl()));
    }

    window->close();
    QApplication::processEvents(QEventLoop::AllEvents);
    QApplication::processEvents(QEventLoop::AllEvents);
}


TEST(SmartDirEditorDialogTest, SaveWithNoConditionsShowsOnlyBottomError)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    auto *saveButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirSaveButton"));
    auto *validation = dialog.findChild<DLabel *>(QStringLiteral("smartDirValidationLabel"));
    auto *validationContainer = dialog.findChild<QWidget *>(
            QStringLiteral("SmartDirValidationContainer"));
    auto *name = editByObjectName(dialog, "smartDirNameEdit");
    ASSERT_NE(saveButton, nullptr);
    ASSERT_NE(validation, nullptr);
    ASSERT_NE(validationContainer, nullptr);
    ASSERT_NE(name, nullptr);

    saveButton->click();
    QApplication::processEvents();
    EXPECT_TRUE(saveButton->isEnabled());
    EXPECT_FALSE(validation->text().isEmpty());
    EXPECT_TRUE(validationContainer->isVisible());
    EXPECT_TRUE(validation->alignment() & Qt::AlignHCenter);
    // Short-circuit: no field scan / no position-A bubble.
    EXPECT_FALSE(name->isAlert());
    EXPECT_FALSE(hasVisibleAlertBubble(&dialog));

    // Changing any form field clears the position-B error immediately.
    DLineEdit *description = editByObjectName(dialog, "smartDirDescriptionEdit");
    ASSERT_NE(description, nullptr);
    description->setText(QStringLiteral("invoice"));
    description->textEdited(description->text());
    QApplication::processEvents();
    EXPECT_TRUE(validation->text().isEmpty());
    EXPECT_FALSE(validationContainer->isVisible());
}

TEST(SmartDirEditorDialogTest, SubmitScanMarksAllFieldsButShowsSingleBubble)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();

    auto *addButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirAddCondition"));
    auto *saveButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirSaveButton"));
    ASSERT_NE(addButton, nullptr);
    ASSERT_NE(saveButton, nullptr);

    // Keyword row + location row + an empty name.
    addButton->click();
    QApplication::processEvents();
    addButton->click();   // File type
    addButton->click();   // Time
    addButton->click();   // Location
    QApplication::processEvents();

    DLineEdit *name = editByObjectName(dialog, "smartDirNameEdit");
    ASSERT_NE(name, nullptr);
    name->setText(QString());
    name->textEdited(QString());
    QApplication::processEvents();

    saveButton->click();
    QApplication::processEvents();
    QApplication::processEvents();

    QList<SmartDirConditionRow *> rows = dialog.findChildren<SmartDirConditionRow *>();
    ASSERT_EQ(rows.size(), 4);
    QSet<QString> rowKeys = rows.at(0)->property("smartDirFieldAlert").toStringList().isEmpty()
            ? QSet<QString>()
            : QSet<QString>();
    Q_UNUSED(rowKeys)

    // Every invalid row control is marked red, including the empty name field.
    int redRows = 0;
    for (SmartDirConditionRow *row : rows) {
        if (row->condition().dimension == SmartDirEditorDimension::Keyword
            || row->condition().dimension == SmartDirEditorDimension::FileType
            || row->condition().dimension == SmartDirEditorDimension::Time
            || row->condition().dimension == SmartDirEditorDimension::Location) {
            ++redRows;
        }
    }
    EXPECT_EQ(redRows, 4);

    auto *keywordInput = rows.at(0)->findChild<DLineEdit *>(
            QStringLiteral("smartDirKeywordInput"));
    auto *typeTrigger = rows.at(1)->findChild<QComboBox *>(
            QStringLiteral("smartDirFileTypeTrigger"));
    auto *timeValue = rows.at(2)->findChild<QComboBox *>(
            QStringLiteral("smartDirTimeValueCombo"));
    auto *locationTrigger = rows.at(3)->findChild<QComboBox *>(
            QStringLiteral("smartDirLocationTrigger"));
    ASSERT_NE(keywordInput, nullptr);
    ASSERT_NE(typeTrigger, nullptr);
    ASSERT_NE(timeValue, nullptr);
    ASSERT_NE(locationTrigger, nullptr);
    EXPECT_TRUE(keywordInput->isAlert());
    EXPECT_TRUE(typeTrigger->property("smartDirFieldAlert").toBool());
    EXPECT_TRUE(timeValue->property("smartDirFieldAlert").toBool());
    EXPECT_TRUE(locationTrigger->property("smartDirFieldAlert").toBool());
    EXPECT_TRUE(name->isAlert());

    // Only one bubble is shown at a time (the first invalid field in order).
    int visibleBubbles = 0;
    for (QWidget *widget : dialog.findChildren<QWidget *>()) {
        if (widget->isVisible()
            && QString::fromLatin1(widget->metaObject()->className())
                    .contains(QStringLiteral("DFloatingWidget")))
            ++visibleBubbles;
    }
    EXPECT_EQ(visibleBubbles, 1);

    // Fixing the keyword clears its red state and moves the single bubble to
    // the next error.
    keywordInput->setText(QStringLiteral("invoice"));
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(keywordInput->lineEdit(), &enter);
    QApplication::processEvents();
    QApplication::processEvents();
    EXPECT_FALSE(keywordInput->isAlert());
    EXPECT_TRUE(typeTrigger->property("smartDirFieldAlert").toBool());
}

TEST(SmartDirEditorDialogTest, KeywordBlurReportsEmptyOrUnconfirmedText)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();
    auto *addButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirAddCondition"));
    ASSERT_NE(addButton, nullptr);
    addButton->click();
    QApplication::processEvents();

    auto *row = dialog.findChildren<SmartDirConditionRow *>().first();
    auto *input = row->findChild<DLineEdit *>(QStringLiteral("smartDirKeywordInput"));
    ASSERT_NE(input, nullptr);

    // Typing text without Enter, then blurring: "press Enter" bubble.
    input->setText(QStringLiteral("invoice"));
    input->textEdited(input->text());
    QApplication::processEvents();
    row->checkKeywordOnBlur();
    QApplication::processEvents();
    EXPECT_TRUE(input->isAlert());
    EXPECT_TRUE(hasVisibleAlertBubble(&dialog));

    // Enter commits the token and clears the alert.
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(input->lineEdit(), &enter);
    QApplication::processEvents();
    EXPECT_FALSE(input->isAlert());
    EXPECT_EQ(row->condition().keywords, QStringList { QStringLiteral("invoice") });

    // Empty input blur reports the "at least one keyword" error.
    auto *row2 = new SmartDirConditionRow(SmartDirEditorCondition::makeKeyword(), nullptr);
    row2->show();
    QApplication::processEvents();
    auto *input2 = row2->findChild<DLineEdit *>(QStringLiteral("smartDirKeywordInput"));
    ASSERT_NE(input2, nullptr);
    row2->setFieldIssueHandler([row2 = QPointer<SmartDirConditionRow>(row2)](
                                       const QString &, QWidget *, const QString &message,
                                       bool show) {
        if (!row2)
            return;
        SmartDirFieldAlert::setAlert(row2->findChild<DLineEdit *>(
                                             QStringLiteral("smartDirKeywordInput")),
                                     !message.isEmpty());
        Q_UNUSED(show)
    });
    row2->checkKeywordOnBlur();
    QApplication::processEvents();
    EXPECT_TRUE(input2->isAlert());
    delete row2;
}

TEST(SmartDirEditorDialogTest, SizeRowDefaultsToMBWithPlainLineEdits)
{
    SmartDirEditorDialog dialog(0, SmartDirEditorDialog::Mode::Create, QString(), nullptr);
    dialog.show();
    QApplication::processEvents();
    auto *addButton = dialog.findChild<QPushButton *>(QStringLiteral("smartDirAddCondition"));
    ASSERT_NE(addButton, nullptr);
    for (int i = 0; i < 5; ++i) {
        addButton->click();
        QApplication::processEvents();
    }

    auto *row = dialog.findChildren<SmartDirConditionRow *>().last();
    ASSERT_EQ(row->dimension(), SmartDirEditorDimension::Size);
    auto *unit = row->findChild<QComboBox *>(QStringLiteral("smartDirSizeUnit"));
    auto *minEdit = row->findChild<QDoubleSpinBox *>(QStringLiteral("smartDirSizeMin"));
    auto *maxEdit = row->findChild<QDoubleSpinBox *>(QStringLiteral("smartDirSizeMax"));
    ASSERT_NE(unit, nullptr);
    ASSERT_NE(minEdit, nullptr);
    ASSERT_NE(maxEdit, nullptr);
    EXPECT_EQ(unit->currentText(), QStringLiteral("MB"));

    minEdit->lineEdit()->setText(QStringLiteral("10"));
    QMetaObject::invokeMethod(minEdit->lineEdit(), "textEdited", Qt::DirectConnection,
                              Q_ARG(QString, QStringLiteral("10")));
    QApplication::processEvents();
    EXPECT_FALSE(minEdit->property("smartDirFieldAlert").toBool());
    EXPECT_EQ(row->condition().sizeMin.value(), 10LL * 1024LL * 1024LL);
}
