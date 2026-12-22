// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRCONDITIONROW_H
#define SMARTDIRCONDITIONROW_H

#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdireditorcondition.h"

#include <QPointer>
#include <QSet>
#include <QWidget>

#include <functional>

#include <dtkwidget_global.h>

class QComboBox;
class QDateEdit;
class QHBoxLayout;
class QMenu;
class QLabel;
class QLineEdit;
class QResizeEvent;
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
    void commitPendingInputs();

    SmartDirEditorDimension dimension() const { return data.dimension; }
    QSize sizeHint() const override;

protected:
    void resizeEvent(QResizeEvent *event) override;

Q_SIGNALS:
    void conditionChanged();
    void structureChanged();   // dimension or time field switched
    void deleteRequested();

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

    void commitExtensionInput();
    void updateExtensionChips();
    void updateFileTypeTrigger();
    void openTypePopup(ComboTrigger *trigger);
    bool isFileTypeSelected(const QString &type) const;
    void setWholeFileType(const QString &type, bool selected);
    void togglePartialExtension(const QString &type, const QString &extension);

    void populateTimeValueCombo();
    void onTimeValueActivated(int index);
    void updateTimeSubRows();
    void updateTimeWidgetsFromData();
    void updateFixedDateTime();
    void updateRelativeFromUi();

    void updateLocationTrigger();
    void openLocationPopup(ComboTrigger *trigger);
    void toggleLocationRoot(const QUrl &url);
    bool locationContains(const QUrl &url) const;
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

    SmartDirEditorCondition data;
    QSet<SmartDirEditorDimension> usedDimensionsByOthers;
    QSet<int> usedTimeFieldsByOthers;
    std::function<SmartDirTimeField()> unusedTimeFieldProvider { nullptr };
    bool locationRecursive { true };
    bool timeRelativeCustom { false };
    bool updatingUi { false };

    QVBoxLayout *rootLayout { nullptr };
    QWidget *bodyWidget { nullptr };
    QVBoxLayout *bodyLayout { nullptr };
    QPointer<QWidget> activePopup;

    QWidget *extensionRow { nullptr };
    QWidget *sizeRow { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *dimensionCombo { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *keywordInput { nullptr };
    ChipBar *keywordChips { nullptr };
    ComboTrigger *fileTypeTrigger { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *extensionInput { nullptr };
    ChipBar *extensionChips { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *timeFieldCombo { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *timeValueCombo { nullptr };
    QWidget *timeFixedRow { nullptr };
    QWidget *timeRelativeRow { nullptr };
    QDateEdit *startDateEdit { nullptr };
    QDateEdit *endDateEdit { nullptr };
    QSpinBox *relativeValueSpin { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *relativeUnitCombo { nullptr };
    ComboTrigger *locationTrigger { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *locationScopeCombo { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *sizeOperatorCombo { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *sizeMinEdit { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *sizeMaxEdit { nullptr };
    QLabel *sizeDashLabel { nullptr };
    DTK_WIDGET_NAMESPACE::DComboBox *sizeUnitCombo { nullptr };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRCONDITIONROW_H
