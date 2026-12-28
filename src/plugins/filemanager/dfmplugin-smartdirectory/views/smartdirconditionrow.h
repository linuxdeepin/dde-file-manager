// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRCONDITIONROW_H
#define SMARTDIRCONDITIONROW_H

#include "common/smartdirfieldalert.h"
#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdireditorcondition.h"

#include <QList>
#include <QPointer>
#include <QSet>
#include <QStringList>
#include <QWidget>

#include <functional>

#include <dtkwidget_global.h>

class QComboBox;
class QHBoxLayout;
class QLabel;
class QMenu;
class QResizeEvent;
class QDoubleSpinBox;
class QSpinBox;
class QVBoxLayout;

DWIDGET_BEGIN_NAMESPACE
class DComboBox;
class DLineEdit;
DWIDGET_END_NAMESPACE

DPSMARTDIR_BEGIN_NAMESPACE

class ChipBar;
class ComboTrigger;

// One editable condition group in the smart directory editor. A group owns
// its dimension combo and all dimension-specific rows, and can switch to a
// different dimension in place (dimensions cannot repeat across groups).
class SmartDirConditionRow : public QWidget
{
    Q_OBJECT

public:
    explicit SmartDirConditionRow(const SmartDirEditorCondition &condition,
                                  QWidget *parent = nullptr);
    ~SmartDirConditionRow() override;

    SmartDirEditorCondition condition() const { return data; }

    // Dimensions/time fields used by the other rows. The current row keeps its
    // own selection enabled, used dimensions are disabled in the combo.
    void setUsedByOthers(const QSet<SmartDirEditorDimension> &usedDimensions,
                         const QSet<int> &usedTimeFields);
    void setUnusedTimeFieldProvider(std::function<SmartDirTimeField()> provider);

    void refreshDimensionCombo();
    void refreshTimeFieldCombo();

    SmartDirEditorDimension dimension() const { return data.dimension; }
    QSize sizeHint() const override;

    // Position-A field errors. The handler receives a row-local key, the
    // widget to mark red and the message (empty clears that field). The dialog
    // namespaces keys and keeps the single active bubble.
    using FieldIssueHandler = std::function<void(const QString &key,
                                                  QWidget *target,
                                                  const QString &message,
                                                  bool showBubble)>;
    void setFieldIssueHandler(FieldIssueHandler handler);

    // Interactive checks: re-evaluate the affected fields and update their
    // alert state; newly detected errors show their bubble.
    void checkKeywordAfterTyping();
    void checkKeywordOnBlur();
    void checkExtensionAfterTyping();
    void checkExtensionOnBlur();
    void checkTypeAfterSelection();
    void checkTimeAfterSelection();
    void checkTimeAfterDatePick();
    void checkTimeAfterDaysTyping();
    void checkTimeAfterDaysBlur();
    void checkLocationAfterChange();
    void checkSizeAfterTyping(bool upperField);
    void checkSizeOnBlur(bool upperField);
    void checkSizeAfterOperatorChange();
    void checkSizeAfterUnitChange();

    // Full submit scan: update every field's alert state and return the
    // issues in visual order so the dialog can focus the first one.
    QList<SmartDirFieldIssue> applySubmitChecks();
    void clearTrackedFieldErrors();

Q_SIGNALS:
    void conditionChanged();
    void structureChanged();   // dimension or time field switched
    void deleteRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    void rebuildUi();
    void buildKeywordBody(QHBoxLayout *topLine);
    void buildFileTypeBody(QHBoxLayout *topLine);
    void buildTimeBody(QHBoxLayout *topLine);
    void buildLocationBody(QHBoxLayout *topLine);
    void buildSizeBody(QHBoxLayout *topLine);

    void onDimensionActivated(int index);
    void onTimeFieldActivated(int index);

    void commitKeywordInput();
    void removeLastKeyword();
    void updateKeywordChips();
    QString pendingKeywordText() const;

    void commitExtensionInput();
    void updateExtensionChips();
    void updateFileTypeTrigger();
    void openTypePopup(ComboTrigger *trigger);
    bool isFileTypeSelected(const QString &type) const;
    void setWholeFileType(const QString &type, bool selected);
    void togglePartialExtension(const QString &type, const QString &extension);
    bool hasAnyTypeSelection() const;
    bool extensionInputHasIllegalChars(const QString &text) const;
    QString pendingExtensionText() const;

    void populateTimeValueCombo();
    void onTimeValueActivated(int index);
    void updateTimeSubRows();
    void updateTimeWidgetsFromData();
    void updateRelativeFromUi();
    void openDatePopup(ComboTrigger *trigger, bool startBound);
    void setFixedBound(bool startBound, const QDate &date);
    void updateDateTriggers();

    void updateLocationTrigger();
    void openLocationPopup(ComboTrigger *trigger);
    void toggleLocationRoot(const QUrl &url);
    bool locationContains(const QUrl &url) const;
    bool applyLocationSelection(const QUrl &url);
    void updateLocationScopeCombo();
    void onLocationScopeChanged(int index);

    void updateSizeFromUi();
    void updateSizeWidgetsFromData();
    void updateSizeOperatorVisibility();

    void closeActivePopup();
    void showDeferredMenu(QMenu *menu, QWidget *anchor);
    void openItemMenu(QComboBox *combo);
    void adjustHeight();
    void updateSecondaryRowWidths();

    QWidget *fieldTargetFor(const QString &key) const;
    QString computeKeywordMessage() const;
    QString computeTypeMessage() const;
    QString computeExtensionMessage() const;
    QString computeLocationMessage() const;
    QString computeDaysMessage() const;
    QString computeSizeMessage(bool upperField) const;
    void updateFieldError(const QString &key, QWidget *target,
                          const QString &message, bool allowBubble);
    QString invalidLocationLabel() const;

    SmartDirEditorCondition data;
    QSet<SmartDirEditorDimension> usedDimensionsByOthers;
    QSet<int> usedTimeFieldsByOthers;
    std::function<SmartDirTimeField()> unusedTimeFieldProvider { nullptr };
    FieldIssueHandler fieldIssueHandler { nullptr };
    QHash<QString, QString> trackedErrors;
    bool locationRecursive { true };
    bool timeRelativeCustom { false };
    bool updatingUi { false };

    QVBoxLayout *rootLayout { nullptr };
    QWidget *bodyWidget { nullptr };
    QVBoxLayout *bodyLayout { nullptr };
    QPointer<QWidget> activePopup;

    QWidget *extensionRow { nullptr };
    QWidget *sizeRow { nullptr };
    QWidget *timeFixedRow { nullptr };
    QWidget *timeRelativeRow { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *dimensionCombo { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *keywordInput { nullptr };
    ChipBar *keywordChips { nullptr };
    ComboTrigger *fileTypeTrigger { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *extensionInput { nullptr };
    ChipBar *extensionChips { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *timeFieldCombo { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *timeValueCombo { nullptr };
    ComboTrigger *startDateTrigger { nullptr };
    ComboTrigger *endDateTrigger { nullptr };
    QSpinBox *relativeValueSpin { nullptr };
    ComboTrigger *locationTrigger { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *locationScopeCombo { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *sizeOperatorCombo { nullptr };
    QDoubleSpinBox *sizeMinEdit { nullptr };
    QDoubleSpinBox *sizeMaxEdit { nullptr };
    QLabel *sizeDashLabel { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *sizeUnitCombo { nullptr };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRCONDITIONROW_H
