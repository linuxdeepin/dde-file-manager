// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "common/smartdirtextutils.h"
#include "views/smartdirconditionrow.h"
#include "views/smartdireditormodel.h"

#include "stubext.h"

#include <DLineEdit>
#include <DStyle>
#include <QFontMetrics>
#include <QToolTip>
#include <QApplication>
#include <QComboBox>
#include <QCalendarWidget>
#include <QDateEdit>
#include <QDir>
#include <QFileDialog>
#include <QFrame>
#include <QKeyEvent>
#include <QHelpEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QAction>
#include <QMenu>
#include <QPointer>
#include <QPushButton>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

TEST(SmartDirConditionRowTest, KeywordInputCommitsOnEnterAndBackspaceRemovesLast)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeKeyword());
    auto *input = row.findChild<DLineEdit *>(QStringLiteral("smartDirKeywordInput"));
    ASSERT_NE(input, nullptr);
    QLineEdit *inner = input->lineEdit();
    ASSERT_NE(inner, nullptr);

    inner->setText(QStringLiteral("invoice report"));
    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(inner, &enter);
    EXPECT_EQ(row.condition().keywords,
              (QStringList { QStringLiteral("invoice"), QStringLiteral("report") }));
    EXPECT_TRUE(inner->text().isEmpty());

    QKeyEvent backspace(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
    QApplication::sendEvent(inner, &backspace);
    EXPECT_EQ(row.condition().keywords, QStringList { QStringLiteral("invoice") });
}

TEST(SmartDirConditionRowTest, FileTypeTriggerSummarizesSelectedCount)
{
    SmartDirConditionRow row(
            SmartDirEditorCondition::makeFileType({ QStringLiteral("pdf") },
                                                  { QStringLiteral("ofd") }));
    auto *trigger = row.findChild<QComboBox *>(QStringLiteral("smartDirFileTypeTrigger"));
    ASSERT_NE(trigger, nullptr);
    EXPECT_TRUE(trigger->currentText().contains(QStringLiteral("2")))
            << trigger->currentText().toStdString();
}

TEST(SmartDirConditionRowTest, TimeAndLocationTriggersShowCurrentValue)
{
    SmartDirTimeCondition time;
    time.field = SmartDirTimeField::Modified;
    time.semantic = SmartDirTimeSemantic::Calendar;
    time.calendar = SmartDirCalendar::Today;
    SmartDirConditionRow timeRow(SmartDirEditorCondition::makeTime(time));
    auto *timeField = timeRow.findChild<QComboBox *>(QStringLiteral("smartDirTimeFieldCombo"));
    auto *timeValue = timeRow.findChild<QComboBox *>(QStringLiteral("smartDirTimeValueCombo"));
    ASSERT_NE(timeField, nullptr);
    ASSERT_NE(timeValue, nullptr);
    EXPECT_EQ(timeField->count(), 4);
    EXPECT_GE(timeField->findText(QStringLiteral("Accessed")), 0);
    EXPECT_GE(timeField->findText(QStringLiteral("Created or modified")), 0);
    EXPECT_EQ(timeValue->currentText(), QStringLiteral("Today"));

    SmartDirConditionRow locationRow(SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(QDir::homePath()), true } }));
    auto *locationTrigger = locationRow.findChild<QComboBox *>(
            QStringLiteral("smartDirLocationTrigger"));
    ASSERT_NE(locationTrigger, nullptr);
    EXPECT_EQ(locationTrigger->currentText(), QStringLiteral("Home"));
    auto *locationScope = locationRow.findChild<QComboBox *>(
            QStringLiteral("smartDirLocationScopeCombo"));
    ASSERT_NE(locationScope, nullptr);
    EXPECT_EQ(locationScope->currentText(), QStringLiteral("Include subdirectories"));
}

TEST(SmartDirConditionRowTest, LocationScopeUpdatesExistingAndNewRoots)
{
    const QString root = QDir::homePath();
    SmartDirConditionRow row(SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(root), true } }));
    auto *scope = row.findChild<QComboBox *>(
            QStringLiteral("smartDirLocationScopeCombo"));
    ASSERT_NE(scope, nullptr);
    ASSERT_EQ(scope->count(), 2);
    EXPECT_EQ(scope->currentText(), QStringLiteral("Include subdirectories"));

    const int currentOnly = scope->findText(QStringLiteral("Current folder only"));
    ASSERT_GE(currentOnly, 0);
    scope->setCurrentIndex(currentOnly);
    QMetaObject::invokeMethod(scope, "activated", Qt::DirectConnection,
                              Q_ARG(int, currentOnly));
    ASSERT_EQ(row.condition().roots.size(), 1);
    EXPECT_FALSE(row.condition().roots.first().recursive);

    row.toggleLocationRoot(QUrl::fromLocalFile(QDir::tempPath()));
    ASSERT_EQ(row.condition().roots.size(), 2);
    EXPECT_FALSE(row.condition().roots.last().recursive);

    const int includeSubdirs = scope->findText(QStringLiteral("Include subdirectories"));
    ASSERT_GE(includeSubdirs, 0);
    scope->setCurrentIndex(includeSubdirs);
    QMetaObject::invokeMethod(scope, "activated", Qt::DirectConnection,
                              Q_ARG(int, includeSubdirs));
    for (const SmartDirRoot &rootEntry : row.condition().roots)
        EXPECT_TRUE(rootEntry.recursive);
}

TEST(SmartDirConditionRowTest, SecondaryRowsRenderBelowTheMainRow)
{
    SmartDirConditionRow keywordRow(SmartDirEditorCondition::makeKeyword(
            { QStringLiteral("invoice") }));
    auto *keywordInput = keywordRow.findChild<DLineEdit *>(
            QStringLiteral("smartDirKeywordInput"));
    auto *keywordChips = keywordRow.findChild<QWidget *>(
            QStringLiteral("smartDirKeywordChips"));
    ASSERT_NE(keywordInput, nullptr);
    ASSERT_NE(keywordChips, nullptr);
    keywordRow.resize(480, keywordRow.sizeHint().height());
    keywordRow.show();
    QApplication::processEvents();
    EXPECT_GT(keywordChips->mapTo(&keywordRow, QPoint(0, 0)).y(),
              keywordInput->mapTo(&keywordRow, QPoint(0, 0)).y());

    SmartDirConditionRow fileTypeRow(
            SmartDirEditorCondition::makeFileType({ QStringLiteral("pdf") },
                                                  { QStringLiteral("ofd") }));
    auto *typeTrigger = fileTypeRow.findChild<QComboBox *>(
            QStringLiteral("smartDirFileTypeTrigger"));
    auto *extensionEdit = fileTypeRow.findChild<DLineEdit *>(
            QStringLiteral("smartDirExtensionInput"));
    ASSERT_NE(typeTrigger, nullptr);
    ASSERT_NE(extensionEdit, nullptr);
    fileTypeRow.resize(480, fileTypeRow.sizeHint().height());
    fileTypeRow.show();
    QApplication::processEvents();
    EXPECT_GT(extensionEdit->mapTo(&fileTypeRow, QPoint(0, 0)).y(),
              typeTrigger->mapTo(&fileTypeRow, QPoint(0, 0)).y());

    auto fixed = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
    fixed.sizeMin = 1024;
    fixed.sizeMax = 2048;
    SmartDirConditionRow sizeRow(fixed);
    auto *operatorCombo = sizeRow.findChild<QComboBox *>(
            QStringLiteral("smartDirSizeOperatorCombo"));
    auto *minEdit = sizeRow.findChild<DLineEdit *>(QStringLiteral("smartDirSizeMin"));
    ASSERT_NE(operatorCombo, nullptr);
    ASSERT_NE(minEdit, nullptr);
    sizeRow.resize(480, sizeRow.sizeHint().height());
    sizeRow.show();
    QApplication::processEvents();
    EXPECT_GT(minEdit->mapTo(&sizeRow, QPoint(0, 0)).y(),
              operatorCombo->mapTo(&sizeRow, QPoint(0, 0)).y());
}

TEST(SmartDirConditionRowTest, FileTypePopupUsesNativeMenu)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeFileType());
    row.resize(560, row.sizeHint().height());
    row.show();
    QApplication::processEvents();

    auto *trigger = row.findChild<QComboBox *>(QStringLiteral("smartDirFileTypeTrigger"));
    ASSERT_NE(trigger, nullptr);
    const QPoint local(10, 10);
    QMouseEvent release(QEvent::MouseButtonRelease, local, trigger->mapToGlobal(local),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(trigger, &release);
    QApplication::processEvents();

    auto *menu = row.findChild<QMenu *>(QStringLiteral("smartDirFileTypeMenu"));
    ASSERT_NE(menu, nullptr);
    EXPECT_TRUE(menu->isVisible());
    EXPECT_TRUE(row.findChild<QWidget *>(QStringLiteral("SmartDirEditorPopup")) == nullptr);
    QAction *documents = nullptr;
    for (QAction *action : menu->actions()) {
        if (!action->isSeparator() && action->text() == QStringLiteral("Documents"))
            documents = action;
    }
    ASSERT_NE(documents, nullptr);
    EXPECT_NE(documents->menu(), nullptr);
    QStringList headerTexts;
    for (QLabel *label : menu->findChildren<QLabel *>())
        headerTexts.append(label->text());
    EXPECT_TRUE(headerTexts.contains(QStringLiteral("File types")));
    EXPECT_TRUE(headerTexts.contains(QStringLiteral("Office documents")));
    EXPECT_TRUE(headerTexts.contains(QStringLiteral("Custom extensions")));
    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, SizeEditsConvertToBytes)
{
    auto condition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
    condition.sizeMin = 1024;
    condition.sizeMax = 2048;
    SmartDirConditionRow row(condition);

    auto *minEdit = row.findChild<DLineEdit *>(QStringLiteral("smartDirSizeMin"));
    auto *maxEdit = row.findChild<DLineEdit *>(QStringLiteral("smartDirSizeMax"));
    ASSERT_NE(minEdit, nullptr);
    ASSERT_NE(maxEdit, nullptr);
    EXPECT_FALSE(minEdit->isHidden());
    EXPECT_FALSE(maxEdit->isHidden());

    minEdit->setText(QStringLiteral("10"));
    minEdit->textEdited(QStringLiteral("10"));
    maxEdit->setText(QStringLiteral("20"));
    maxEdit->textEdited(QStringLiteral("20"));

    const SmartDirEditorCondition updated = row.condition();
    ASSERT_TRUE(updated.sizeMin.has_value());
    ASSERT_TRUE(updated.sizeMax.has_value());
    EXPECT_EQ(updated.sizeMin.value(), 10LL * 1024LL);
    EXPECT_EQ(updated.sizeMax.value(), 20LL * 1024LL);
    EXPECT_TRUE(updated.sizeMinInclusive);
    EXPECT_TRUE(updated.sizeMaxInclusive);
}

TEST(SmartDirConditionRowTest, SizeSingleOperatorsUseInclusiveBounds)
{
    auto greater = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::GreaterThan);
    SmartDirConditionRow greaterRow(greater);
    auto *greaterEdit = greaterRow.findChild<DLineEdit *>(QStringLiteral("smartDirSizeMin"));
    ASSERT_NE(greaterEdit, nullptr);
    greaterEdit->setText(QStringLiteral("10"));
    greaterEdit->textEdited(QStringLiteral("10"));
    const SmartDirEditorCondition greaterUpdated = greaterRow.condition();
    ASSERT_TRUE(greaterUpdated.sizeMin.has_value());
    EXPECT_EQ(greaterUpdated.sizeMin.value(), 10LL * 1024LL);
    EXPECT_TRUE(greaterUpdated.sizeMinInclusive);
    EXPECT_TRUE(greaterUpdated.sizeMaxInclusive);

    auto less = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::LessThan);
    SmartDirConditionRow lessRow(less);
    auto *lessEdit = lessRow.findChild<DLineEdit *>(QStringLiteral("smartDirSizeMin"));
    ASSERT_NE(lessEdit, nullptr);
    lessEdit->setText(QStringLiteral("20"));
    lessEdit->textEdited(QStringLiteral("20"));
    const SmartDirEditorCondition lessUpdated = lessRow.condition();
    ASSERT_TRUE(lessUpdated.sizeMax.has_value());
    EXPECT_EQ(lessUpdated.sizeMax.value(), 20LL * 1024LL);
    EXPECT_TRUE(lessUpdated.sizeMinInclusive);
    EXPECT_TRUE(lessUpdated.sizeMaxInclusive);
}

TEST(SmartDirConditionRowTest, LayoutUsesDesignWidthsAndStaysWithinContentWidth)
{
    constexpr int kContentWidth = 400;
    const auto prepareRow = [](SmartDirConditionRow &row, int width) {
        row.resize(width, row.sizeHint().height());
        row.show();
        for (int i = 0; i < 5; ++i) {
            QCoreApplication::sendPostedEvents();
            QApplication::processEvents();
        }
    };

    SmartDirConditionRow timeRow(
            SmartDirEditorCondition::makeEmptyTime(SmartDirTimeField::Modified));
    prepareRow(timeRow, kContentWidth);
    auto *timeDimension = timeRow.findChild<QComboBox *>(
            QStringLiteral("smartDirDimensionCombo"));
    auto *timeField = timeRow.findChild<QComboBox *>(
            QStringLiteral("smartDirTimeFieldCombo"));
    auto *timeValue = timeRow.findChild<QComboBox *>(
            QStringLiteral("smartDirTimeValueCombo"));
    auto *timeDelete = timeRow.findChild<QWidget *>(
            QStringLiteral("smartDirDeleteCondition"));
    ASSERT_NE(timeDimension, nullptr);
    ASSERT_NE(timeField, nullptr);
    ASSERT_NE(timeValue, nullptr);
    ASSERT_NE(timeDelete, nullptr);
    EXPECT_EQ(timeDimension->width(), 100);
    EXPECT_EQ(timeField->width(), 100);
    EXPECT_EQ(timeValue->width(), 134);
    EXPECT_EQ(timeDelete->geometry().right(), kContentWidth - 1);

    // The time row remains adaptive on a narrow dialog instead of overflowing.
    prepareRow(timeRow, 320);
    EXPECT_EQ(timeDelete->geometry().right(), 320 - 1);

    SmartDirConditionRow locationRow(SmartDirEditorCondition::makeLocation());
    prepareRow(locationRow, kContentWidth);
    auto *locationDimension = locationRow.findChild<QComboBox *>(
            QStringLiteral("smartDirDimensionCombo"));
    auto *locationTrigger = locationRow.findChild<QComboBox *>(
            QStringLiteral("smartDirLocationTrigger"));
    auto *locationScope = locationRow.findChild<QComboBox *>(
            QStringLiteral("smartDirLocationScopeCombo"));
    ASSERT_NE(locationDimension, nullptr);
    ASSERT_NE(locationTrigger, nullptr);
    ASSERT_NE(locationScope, nullptr);
    EXPECT_EQ(locationDimension->width(), 100);
    EXPECT_EQ(locationScope->width(), 74);
    EXPECT_EQ(locationTrigger->width(), 160);

    auto sizeCondition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
    SmartDirConditionRow sizeRow(sizeCondition);
    prepareRow(sizeRow, kContentWidth);
    auto *operatorCombo = sizeRow.findChild<QComboBox *>(
            QStringLiteral("smartDirSizeOperatorCombo"));
    auto *minEdit = sizeRow.findChild<DLineEdit *>(QStringLiteral("smartDirSizeMin"));
    auto *maxEdit = sizeRow.findChild<DLineEdit *>(QStringLiteral("smartDirSizeMax"));
    auto *unitCombo = sizeRow.findChild<QComboBox *>(
            QStringLiteral("smartDirSizeUnit"));
    auto *sizeRowWidget = sizeRow.findChild<QWidget *>(QStringLiteral("smartDirSizeRow"));
    ASSERT_NE(operatorCombo, nullptr);
    ASSERT_NE(minEdit, nullptr);
    ASSERT_NE(maxEdit, nullptr);
    ASSERT_NE(unitCombo, nullptr);
    ASSERT_NE(sizeRowWidget, nullptr);
    EXPECT_EQ(operatorCombo->width(), 240);
    EXPECT_EQ(sizeRowWidget->width(), 364);
    EXPECT_EQ(minEdit->width(), 130);
    EXPECT_EQ(maxEdit->width(), 130);
    EXPECT_EQ(unitCombo->width(), 74);
    EXPECT_EQ(unitCombo->geometry().right(), sizeRowWidget->width() - 1);

    const auto switchOperator = [&](SmartDirSizeOperator op) {
        const int index = operatorCombo->findData(static_cast<int>(op));
        ASSERT_GE(index, 0);
        operatorCombo->setCurrentIndex(index);
        QMetaObject::invokeMethod(operatorCombo, "activated", Qt::DirectConnection,
                                  Q_ARG(int, index));
        QApplication::processEvents();
    };

    switchOperator(SmartDirSizeOperator::GreaterThan);
    EXPECT_FALSE(maxEdit->isVisible());
    EXPECT_EQ(minEdit->width(), 284);
    EXPECT_EQ(unitCombo->geometry().right(), sizeRowWidget->width() - 1);

    switchOperator(SmartDirSizeOperator::LessThan);
    EXPECT_FALSE(maxEdit->isVisible());
    EXPECT_EQ(minEdit->width(), 284);

    switchOperator(SmartDirSizeOperator::Between);
    EXPECT_TRUE(maxEdit->isVisible());
    EXPECT_EQ(minEdit->width(), 130);
    EXPECT_EQ(maxEdit->width(), 130);
}


namespace {

QString actionText(const QString &raw)
{
    QString text = raw.trimmed();
    if (text.startsWith(QLatin1Char('&')))
        text.remove(0, 1);
    text.replace(QStringLiteral("&&"), QStringLiteral("&"));
    return text;
}

QAction *findMenuAction(QMenu *menu, const QString &text)
{
    if (!menu)
        return nullptr;
    for (QAction *action : menu->actions()) {
        if (action->isSeparator())
            continue;
        if (actionText(action->text()) == text)
            return action;
        if (action->menu()) {
            if (QAction *nested = findMenuAction(action->menu(), text))
                return nested;
        }
    }
    return nullptr;
}

QMenu *openFileTypeMenu(SmartDirConditionRow &row)
{
    row.resize(560, row.sizeHint().height());
    row.show();
    QApplication::processEvents();
    auto *trigger = row.findChild<QComboBox *>(QStringLiteral("smartDirFileTypeTrigger"));
    if (!trigger)
        return nullptr;
    const QPoint local(10, 10);
    QMouseEvent release(QEvent::MouseButtonRelease, local, trigger->mapToGlobal(local),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(trigger, &release);
    QApplication::processEvents();
    return row.findChild<QMenu *>(QStringLiteral("smartDirFileTypeMenu"));
}

QMenu *openTimeValueMenu(SmartDirConditionRow &row)
{
    row.resize(560, row.sizeHint().height());
    row.show();
    QApplication::processEvents();
    auto *combo = row.findChild<QComboBox *>(QStringLiteral("smartDirTimeValueCombo"));
    if (!combo)
        return nullptr;
    const QPoint local(10, 10);
    QMouseEvent release(QEvent::MouseButtonRelease, local, combo->mapToGlobal(local),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(combo, &release);
    QApplication::processEvents();
    return row.findChild<QMenu *>(QStringLiteral("smartDirTimeValueComboMenu"));
}

}   // namespace

TEST(SmartDirConditionRowTest, CustomExtensionsHiddenByDefaultAndToggledFromMenu)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeFileType());
    QMenu *menu = openFileTypeMenu(row);
    ASSERT_NE(menu, nullptr);

    auto *extensionRow = row.findChild<QWidget *>(QStringLiteral("smartDirExtensionRow"));
    auto *extensionInput = row.findChild<DLineEdit *>(QStringLiteral("smartDirExtensionInput"));
    ASSERT_NE(extensionRow, nullptr);
    ASSERT_NE(extensionInput, nullptr);
    EXPECT_FALSE(extensionRow->isVisible());
    EXPECT_FALSE(extensionInput->isVisible());
    EXPECT_FALSE(row.condition().customExtensionsEnabled);

    QAction *custom = findMenuAction(menu, QStringLiteral("Custom extensions"));
    ASSERT_NE(custom, nullptr);
    EXPECT_TRUE(custom->isCheckable());
    EXPECT_FALSE(custom->isChecked());

    custom->trigger();
    QApplication::processEvents();
    EXPECT_TRUE(row.condition().customExtensionsEnabled);
    EXPECT_TRUE(extensionRow->isVisible());
    EXPECT_TRUE(extensionInput->isVisible());
    EXPECT_TRUE(custom->isChecked());

    custom->trigger();
    QApplication::processEvents();
    EXPECT_FALSE(row.condition().customExtensionsEnabled);
    EXPECT_FALSE(extensionRow->isVisible());
    EXPECT_FALSE(custom->isChecked());
    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, FileTypeSubmenuSupportsSelectAllPartialAndOther)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeFileType());
    QMenu *menu = openFileTypeMenu(row);
    ASSERT_NE(menu, nullptr);

    QAction *documents = findMenuAction(menu, QStringLiteral("Documents"));
    ASSERT_NE(documents, nullptr);
    ASSERT_NE(documents->menu(), nullptr);
    documents->trigger();
    QApplication::processEvents();
    EXPECT_TRUE(row.condition().fileTypes.contains(QStringLiteral("document")));

    QMenu *submenu = documents->menu();
    QAction *selectAll = findMenuAction(submenu, QStringLiteral("Select all"));
    QAction *doc = findMenuAction(submenu, QStringLiteral("DOC"));
    QAction *docx = findMenuAction(submenu, QStringLiteral("DOCX"));
    QAction *other = findMenuAction(submenu, QStringLiteral("Other"));
    ASSERT_NE(selectAll, nullptr);
    ASSERT_NE(doc, nullptr);
    ASSERT_NE(docx, nullptr);
    ASSERT_NE(other, nullptr);
    ASSERT_NE(other->menu(), nullptr);
    EXPECT_TRUE(selectAll->isChecked());
    EXPECT_FALSE(doc->isChecked());

    // Selecting an individual suffix switches from "select all" to partial.
    doc->trigger();
    QApplication::processEvents();
    EXPECT_FALSE(row.condition().fileTypes.contains(QStringLiteral("document")));
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("document")),
              QStringList { QStringLiteral("doc") });
    EXPECT_FALSE(selectAll->isChecked());
    EXPECT_TRUE(doc->isChecked());

    docx->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("document")),
              (QStringList { QStringLiteral("doc"), QStringLiteral("docx") }));

    // "Select all" and partial selections are mutually exclusive.
    selectAll->trigger();
    QApplication::processEvents();
    EXPECT_TRUE(row.condition().fileTypes.contains(QStringLiteral("document")));
    EXPECT_FALSE(row.condition().typeExtensionSelections.contains(QStringLiteral("document")));
    EXPECT_TRUE(selectAll->isChecked());

    // Extensions beyond the first six live in the third-level "Other" menu.
    QAction *wps = findMenuAction(other->menu(), QStringLiteral("WPS"));
    ASSERT_NE(wps, nullptr);
    wps->trigger();
    QApplication::processEvents();
    EXPECT_FALSE(row.condition().fileTypes.contains(QStringLiteral("document")));
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("document")),
              QStringList { QStringLiteral("wps") });
    EXPECT_TRUE(wps->isChecked());

    doc->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("document")),
              (QStringList { QStringLiteral("doc"), QStringLiteral("wps") }));
    EXPECT_TRUE(doc->isChecked());
    EXPECT_TRUE(wps->isChecked());
    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, PrefixRelatedExtensionsToggleIndependently)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeFileType());
    QMenu *menu = openFileTypeMenu(row);
    ASSERT_NE(menu, nullptr);

    // Extensions beyond the first six live in the "Other" submenu.
    QAction *presentations = findMenuAction(menu, QStringLiteral("Presentations"));
    ASSERT_NE(presentations, nullptr);
    ASSERT_NE(presentations->menu(), nullptr);
    QAction *other = findMenuAction(presentations->menu(), QStringLiteral("Other"));
    ASSERT_NE(other, nullptr);
    ASSERT_NE(other->menu(), nullptr);
    QAction *ppt = findMenuAction(other->menu(), QStringLiteral("PPT"));
    QAction *pptx = findMenuAction(other->menu(), QStringLiteral("PPTX"));
    QAction *pptm = findMenuAction(other->menu(), QStringLiteral("PPTM"));
    ASSERT_NE(ppt, nullptr);
    ASSERT_NE(pptx, nullptr);
    ASSERT_NE(pptm, nullptr);

    pptx->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("presentation")),
              QStringList { QStringLiteral("pptx") });
    EXPECT_TRUE(pptx->isChecked());

    // "PPT" is a substring of "PPTX"; it must toggle only itself.
    ppt->trigger();
    QApplication::processEvents();
    EXPECT_FALSE(row.condition().fileTypes.contains(QStringLiteral("presentation")));
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("presentation")),
              (QStringList { QStringLiteral("ppt"), QStringLiteral("pptx") }));
    EXPECT_TRUE(ppt->isChecked());
    EXPECT_TRUE(pptx->isChecked());

    pptm->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("presentation")),
              (QStringList { QStringLiteral("ppt"), QStringLiteral("pptm"), QStringLiteral("pptx") }));
    EXPECT_TRUE(ppt->isChecked());
    EXPECT_TRUE(pptm->isChecked());
    EXPECT_TRUE(pptx->isChecked());

    ppt->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("presentation")),
              (QStringList { QStringLiteral("pptm"), QStringLiteral("pptx") }));
    EXPECT_FALSE(ppt->isChecked());
    EXPECT_TRUE(pptm->isChecked());
    EXPECT_TRUE(pptx->isChecked());

    // Prefix collisions also affect extensions in the first-level submenu.
    QAction *documents = findMenuAction(menu, QStringLiteral("Documents"));
    ASSERT_NE(documents, nullptr);
    ASSERT_NE(documents->menu(), nullptr);
    QAction *doc = findMenuAction(documents->menu(), QStringLiteral("DOC"));
    QAction *docx = findMenuAction(documents->menu(), QStringLiteral("DOCX"));
    ASSERT_NE(doc, nullptr);
    ASSERT_NE(docx, nullptr);

    docx->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("document")),
              QStringList { QStringLiteral("docx") });

    doc->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().typeExtensionSelections.value(QStringLiteral("document")),
              (QStringList { QStringLiteral("doc"), QStringLiteral("docx") }));
    EXPECT_TRUE(doc->isChecked());
    EXPECT_TRUE(docx->isChecked());

    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, EmptyTimeComboUsesDisplayOnlyItemWithoutMenuOption)
{
    SmartDirConditionRow row(
            SmartDirEditorCondition::makeEmptyTime(SmartDirTimeField::Modified));
    auto *timeValue = row.findChild<QComboBox *>(QStringLiteral("smartDirTimeValueCombo"));
    ASSERT_NE(timeValue, nullptr);
    EXPECT_EQ(timeValue->currentIndex(), 0);
    EXPECT_EQ(timeValue->currentText(), QStringLiteral("Select time range"));
    EXPECT_TRUE(timeValue->placeholderText().isEmpty());
    EXPECT_FALSE(row.condition().timeSelected);

    QMenu *menu = openTimeValueMenu(row);
    ASSERT_NE(menu, nullptr);
    EXPECT_EQ(findMenuAction(menu, QStringLiteral("Select time range")), nullptr);
    for (QAction *action : menu->actions()) {
        if (action->isCheckable()) {
            EXPECT_FALSE(action->isChecked());
        }
    }

    QAction *today = findMenuAction(menu, QStringLiteral("Today"));
    ASSERT_NE(today, nullptr);
    today->trigger();
    QApplication::processEvents();
    EXPECT_TRUE(row.condition().timeSelected);
    EXPECT_EQ(row.condition().time.semantic, SmartDirTimeSemantic::Calendar);
    EXPECT_EQ(row.condition().time.calendar, SmartDirCalendar::Today);
    EXPECT_GE(timeValue->currentIndex(), 0);
    EXPECT_EQ(timeValue->currentText(), QStringLiteral("Today"));

    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, ElidedComboTextShowsFullTooltipOnHover)
{
    stub_ext::StubExt stub;
    QString tooltipText;
    stub.set_lamda(static_cast<void (*)(const QPoint &, const QString &, QWidget *, const QRect &, int)>(&QToolTip::showText),
                   [&tooltipText](const QPoint &, const QString &text, QWidget *, const QRect &, int) {
                       __DBG_STUB_INVOKE__
                       tooltipText = text;
                   });

    SmartDirConditionRow row(
            SmartDirEditorCondition::makeEmptyTime(SmartDirTimeField::Modified));
    row.resize(320, row.sizeHint().height());
    row.show();
    QApplication::processEvents();
    auto *timeValue = row.findChild<QComboBox *>(QStringLiteral("smartDirTimeValueCombo"));
    ASSERT_NE(timeValue, nullptr);

    QHelpEvent toolTipEvent(QEvent::ToolTip, QPoint(10, 10),
                            timeValue->mapToGlobal(QPoint(10, 10)));
    QApplication::sendEvent(timeValue, &toolTipEvent);
    EXPECT_EQ(tooltipText, QStringLiteral("Select time range"));

    tooltipText.clear();
    row.resize(900, row.sizeHint().height());
    QApplication::processEvents();
    QHelpEvent wideToolTipEvent(QEvent::ToolTip, QPoint(10, 10),
                                timeValue->mapToGlobal(QPoint(10, 10)));
    QApplication::sendEvent(timeValue, &wideToolTipEvent);
    EXPECT_TRUE(tooltipText.isEmpty());
}

TEST(SmartDirConditionRowTest, SingleExtensionTypeHasNoSubmenu)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeFileType());
    QMenu *menu = openFileTypeMenu(row);
    ASSERT_NE(menu, nullptr);

    QAction *pdf = findMenuAction(menu, QStringLiteral("PDF document"));
    ASSERT_NE(pdf, nullptr);
    EXPECT_TRUE(pdf->isCheckable());
    EXPECT_EQ(pdf->menu(), nullptr);
    pdf->trigger();
    QApplication::processEvents();
    EXPECT_TRUE(row.condition().fileTypes.contains(QStringLiteral("pdf")));
    EXPECT_TRUE(pdf->isChecked());
    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, LocationPopupMatchesDesignGroups)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeLocation());
    row.resize(560, row.sizeHint().height());
    row.show();
    QApplication::processEvents();
    auto *trigger = row.findChild<QComboBox *>(QStringLiteral("smartDirLocationTrigger"));
    ASSERT_NE(trigger, nullptr);
    const QPoint local(10, 10);
    QMouseEvent release(QEvent::MouseButtonRelease, local, trigger->mapToGlobal(local),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(trigger, &release);
    QApplication::processEvents();

    auto *menu = row.findChild<QMenu *>(QStringLiteral("smartDirLocationMenu"));
    ASSERT_NE(menu, nullptr);
    QStringList headerTexts;
    for (QLabel *label : menu->findChildren<QLabel *>())
        headerTexts.append(label->text());
    EXPECT_TRUE(headerTexts.contains(QStringLiteral("System directories")));
    EXPECT_FALSE(headerTexts.contains(QStringLiteral("Chat receive directories")));
    EXPECT_TRUE(headerTexts.contains(QStringLiteral("Local custom directories")));

    QAction *home = findMenuAction(menu, SmartDirEditorModel::pathLabel(
                                               QUrl::fromLocalFile(QDir::homePath())));
    ASSERT_NE(home, nullptr);
    EXPECT_TRUE(home->isCheckable());
    EXPECT_NE(findMenuAction(menu, QStringLiteral("Desktop")), nullptr);
    EXPECT_NE(findMenuAction(menu, QStringLiteral("Downloads")), nullptr);
    EXPECT_NE(findMenuAction(menu, QStringLiteral("Documents")), nullptr);
    EXPECT_NE(findMenuAction(menu, QStringLiteral("Pictures")), nullptr);
    EXPECT_EQ(findMenuAction(menu, QStringLiteral("WeChat received")), nullptr);
    EXPECT_EQ(findMenuAction(menu, QStringLiteral("WeCom received")), nullptr);
    QAction *browse = findMenuAction(menu, QStringLiteral("Select directory"));
    ASSERT_NE(browse, nullptr);
    EXPECT_FALSE(browse->isCheckable());
    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, BrowseDirectoryDoesNotParentDialogAndGuardsLifetime)
{
    auto *row = new SmartDirConditionRow(SmartDirEditorCondition::makeLocation());
    row->resize(560, row->sizeHint().height());
    row->show();
    QApplication::processEvents();
    auto *trigger = row->findChild<QComboBox *>(QStringLiteral("smartDirLocationTrigger"));
    ASSERT_NE(trigger, nullptr);
    const QPoint local(10, 10);
    QMouseEvent release(QEvent::MouseButtonRelease, local, trigger->mapToGlobal(local),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(trigger, &release);
    QApplication::processEvents();

    auto *menu = row->findChild<QMenu *>(QStringLiteral("smartDirLocationMenu"));
    ASSERT_NE(menu, nullptr);
    QAction *browse = findMenuAction(menu, QStringLiteral("Select directory"));
    ASSERT_NE(browse, nullptr);

    // Keep the action emitting triggered() alive while the row is destroyed
    // inside the stub; deleting a QAction from within its own signal emission
    // is undefined. The popup is cleaned up below once trigger() has returned.
    QPointer<QMenu> menuGuard(menu);
    menu->setParent(nullptr);

    stub_ext::StubExt stub;
    bool called = false;
    QPointer<QWidget> capturedParent;
    QPointer<SmartDirConditionRow> rowGuard(row);
    stub.set_lamda(
            static_cast<QString (*)(QWidget *, const QString &, const QString &,
                                    QFileDialog::Options)>(&QFileDialog::getExistingDirectory),
            [&](QWidget *parent, const QString &, const QString &,
                QFileDialog::Options) -> QString {
                called = true;
                capturedParent = parent;
                // Simulate the editor being closed while the blocking picker
                // runs its nested event loop.
                delete rowGuard.data();
                return QDir::tempPath();
            });

    browse->trigger();
    QApplication::processEvents();
    if (menuGuard)
        delete menuGuard.data();

    EXPECT_TRUE(called);
    EXPECT_EQ(capturedParent.data(), nullptr);
    EXPECT_TRUE(rowGuard.isNull());
}

TEST(SmartDirConditionRowTest, BoundedToolTipWrapsAndCapsLongText)
{
    const QString longText = QStringLiteral("unbroken-folder-name").repeated(60);
    const QString bounded = SmartDirTextUtils::boundedToolTip(longText);
    EXPECT_NE(bounded, longText);

    const int maxTooltipWidth = DStyle::pixelMetric(
            nullptr, DStyle::PixelMetric::PM_ToolTipLabelWidth);
    const QStringList lines = bounded.split(QLatin1Char('\n'));
    EXPECT_GT(lines.size(), 1);
    const QFontMetrics metrics(QToolTip::font());
    for (const QString &line : lines)
        EXPECT_LE(metrics.horizontalAdvance(line), maxTooltipWidth);

    const QString shortText = QStringLiteral("Short tooltip");
    EXPECT_EQ(SmartDirTextUtils::boundedToolTip(shortText), shortText);
}

TEST(SmartDirConditionRowTest, LongLocationMenuTextAndTooltipStayBounded)
{
    const QString longName = QStringLiteral("long-folder-name-without-spaces-").repeated(12);
    const QString longPath = QDir::tempPath() + QLatin1Char('/') + longName;
    SmartDirConditionRow row(SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(longPath), true } }));
    row.resize(560, row.sizeHint().height());
    row.show();
    QApplication::processEvents();

    auto *trigger = row.findChild<QComboBox *>(QStringLiteral("smartDirLocationTrigger"));
    ASSERT_NE(trigger, nullptr);
    const QPoint local(10, 10);
    QMouseEvent release(QEvent::MouseButtonRelease, local, trigger->mapToGlobal(local),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(trigger, &release);
    QApplication::processEvents();

    auto *menu = row.findChild<QMenu *>(QStringLiteral("smartDirLocationMenu"));
    ASSERT_NE(menu, nullptr);
    const QString expectedMenuText = SmartDirTextUtils::elidedMenuText(longName);
    QAction *action = nullptr;
    for (QAction *candidate : menu->actions()) {
        if (candidate->text() == expectedMenuText) {
            action = candidate;
            break;
        }
    }
    ASSERT_NE(action, nullptr);
    EXPECT_NE(action->text(), longName);
    EXPECT_TRUE(action->text().endsWith(QChar(0x2026)));
    EXPECT_LE(QFontMetrics(QApplication::font()).horizontalAdvance(action->text()),
              SmartDirTextUtils::kMenuTextMaxWidth);

    const int maxTooltipWidth = DStyle::pixelMetric(
            nullptr, DStyle::PixelMetric::PM_ToolTipLabelWidth);
    const QStringList tooltipLines = action->toolTip().split(QLatin1Char('\n'));
    EXPECT_TRUE(tooltipLines.size() > 1);
    const QFontMetrics tooltipMetrics(QToolTip::font());
    for (const QString &line : tooltipLines)
        EXPECT_LE(tooltipMetrics.horizontalAdvance(line), maxTooltipWidth);

    menu->close();
    QApplication::processEvents();
}

TEST(SmartDirConditionRowTest, DimensionComboUsesNativeMenu)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeFileType());
    row.resize(560, row.sizeHint().height());
    row.show();
    QApplication::processEvents();
    auto *combo = row.findChild<QComboBox *>(QStringLiteral("smartDirDimensionCombo"));
    ASSERT_NE(combo, nullptr);
    const QPoint local(10, 10);
    QMouseEvent release(QEvent::MouseButtonRelease, local, combo->mapToGlobal(local),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(combo, &release);
    QApplication::processEvents();
    QApplication::processEvents();

    auto *menu = row.findChild<QMenu *>(QStringLiteral("smartDirDimensionComboMenu"));
    ASSERT_NE(menu, nullptr);
    EXPECT_TRUE(menu->isVisible());
    QAction *timeAction = findMenuAction(menu, QStringLiteral("Time"));
    ASSERT_NE(timeAction, nullptr);
    timeAction->trigger();
    QApplication::processEvents();
    EXPECT_EQ(row.condition().dimension, SmartDirEditorDimension::Time);
    auto *rebuiltCombo = row.findChild<QComboBox *>(QStringLiteral("smartDirDimensionCombo"));
    ASSERT_NE(rebuiltCombo, nullptr);
    EXPECT_EQ(rebuiltCombo->currentText(), QStringLiteral("Time"));
}

TEST(SmartDirConditionRowTest, CalendarPopupKeepsLightPalette)
{
    SmartDirTimeCondition time;
    time.field = SmartDirTimeField::Modified;
    time.semantic = SmartDirTimeSemantic::Fixed;
    time.start = QDateTime(QDate(2026, 12, 15), QTime(0, 0));
    time.end = QDateTime(QDate(2026, 12, 15), QTime(23, 59));
    SmartDirConditionRow row(SmartDirEditorCondition::makeTime(time));
    row.resize(560, row.sizeHint().height());
    row.show();
    QApplication::processEvents();

    auto *edit = row.findChild<QDateEdit *>(QStringLiteral("smartDirStartDateEdit"));
    ASSERT_NE(edit, nullptr);
    auto *calendar = edit->calendarWidget();
    ASSERT_NE(calendar, nullptr);
    QWidget *popup = calendar->parentWidget();
    ASSERT_NE(popup, nullptr);

    EXPECT_EQ(calendar->palette().color(QPalette::Active, QPalette::Window),
              edit->palette().color(QPalette::Active, QPalette::Window));
    EXPECT_EQ(calendar->palette().color(QPalette::Active, QPalette::Base),
              edit->palette().color(QPalette::Active, QPalette::Base));
    EXPECT_EQ(popup->palette().color(QPalette::Active, QPalette::Window),
              edit->palette().color(QPalette::Active, QPalette::Window));
    EXPECT_NE(calendar->palette().color(QPalette::Active, QPalette::Window), QColor(Qt::black));

    QPalette dark;
    dark.setColor(QPalette::Window, Qt::black);
    dark.setColor(QPalette::Base, Qt::black);
    dark.setColor(QPalette::Text, Qt::white);
    popup->setPalette(dark);
    calendar->setPalette(dark);
    popup->show();
    QApplication::processEvents();
    EXPECT_EQ(calendar->palette().color(QPalette::Active, QPalette::Window),
              edit->palette().color(QPalette::Active, QPalette::Window));
    EXPECT_EQ(popup->palette().color(QPalette::Active, QPalette::Window),
              edit->palette().color(QPalette::Active, QPalette::Window));
    popup->hide();
}

TEST(SmartDirConditionRowTest, NetworkLocationSelectionIsIgnored)
{
    SmartDirConditionRow row(SmartDirEditorCondition::makeLocation());

    row.toggleLocationRoot(QUrl::fromLocalFile(
            QStringLiteral("/run/user/1000/gvfs/smb-share:server=server,share=share")));
    EXPECT_TRUE(row.condition().roots.isEmpty());

    row.toggleLocationRoot(QUrl::fromLocalFile(QStringLiteral("/media/user/smbmounts/share")));
    EXPECT_TRUE(row.condition().roots.isEmpty());

    const QString localPath = QDir::tempPath() + QStringLiteral("/smartdir-local");
    row.toggleLocationRoot(QUrl::fromLocalFile(localPath));
    ASSERT_EQ(row.condition().roots.size(), 1);
    EXPECT_EQ(QDir::cleanPath(row.condition().roots.first().url.toLocalFile()),
              QDir::cleanPath(localPath));
}
