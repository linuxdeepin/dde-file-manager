// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREDITORDIALOG_H
#define SMARTDIREDITORDIALOG_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirquerytypes.h"
#include "views/smartdireditormodel.h"

#include <QList>
#include <QRect>
#include <QPointer>
#include <QUrl>

#include <DDialog>
#include <dtkwidget_global.h>

class QCloseEvent;
class QFrame;
class QLabel;
class QPushButton;
class QScrollArea;
class QShowEvent;
class QTimer;
class QVBoxLayout;

DWIDGET_BEGIN_NAMESPACE
class DComboBox;
class DDialogCloseButton;
class DLineEdit;
DWIDGET_END_NAMESPACE

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirConditionRow;

class SmartDirEditorDialog : public DTK_WIDGET_NAMESPACE::DDialog
{
    Q_OBJECT

public:
    enum class Mode {
        Create,
        Edit
    };

    explicit SmartDirEditorDialog(quint64 winId,
                                  Mode mode,
                                  const QString &ruleId,
                                  QWidget *parent = nullptr);
    ~SmartDirEditorDialog() override;

    SmartDirEditorState currentState() const;
    bool isFinished() const { return finished; }
    bool isPreviewActive() const { return previewActive; }
    bool isInPlacePreview() const { return inPlacePreview; }
    QUrl previewUrl() const { return currentPreviewUrl; }

    // Commit/parse helpers used by the save flow and tests.
    void commitPendingInputs();
    void parseDescriptionNow();
    void handleExternalNavigation(const QUrl &url);

Q_SIGNALS:
    void closed();

protected:
    void reject() override;
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void buildUi();
    void hideSystemTitlebar();
    QRect centerTargetRect() const;
    QPoint centeredTopLeft() const;
    void centerDialogOnShow();
    void populateState(const SmartDirEditorState &state);
    void updateAutoName();
    void updateNameUi();
    void updateNoticesLabel();

    void onDescriptionEdited();
    void onNameEdited();
    void restoreAutoName();

    void addConditionRow(const SmartDirEditorCondition &condition);
    void removeConditionRow(SmartDirConditionRow *row);
    void clearConditionRows();
    void openAddConditionMenu();
    void addCondition(SmartDirEditorDimension dimension);
    bool nextUnusedTimeField(SmartDirTimeField *field) const;
    void refreshRowOptions();
    void updateAddConditionButton();
    void updateConditionsLayout();
    void scheduleConditionsLayoutRefresh();
    void updateDialogSize();
    void onRowConditionChanged(SmartDirConditionRow *row);
    void onRowStructureChanged(SmartDirConditionRow *row);
    QList<SmartDirEditorCondition> rowConditions() const;

    void applyParsedDescription();
    void schedulePreviewUpdate(int delayMs = -1);
    void applyPreviewNow();
    void stopPreviewAndRestore();
    void updatePreviewStatusLabel();
    void onPreviewState(const SmartDirQueryState &state);
    void navigateWindow(const QUrl &url);
    QUrl windowCurrentUrl() const;

    void updateValidation();
    void markDirty();
    void attemptClose();
    void finishCancelled(bool restoreEntry);
    void finishSaved(const QString &savedRuleId);
    void scheduleClose(const QUrl &navigateTarget);
    void cleanupPreview();
    void showDiscardConfirmation();

    Mode editorMode { Mode::Create };
    quint64 windowId { 0 };
    QString editingRuleId;
    SmartDirDefinition originalDefinition;
    int expectedRevision { 0 };
    QUrl entry;
    QUrl currentPreviewUrl;
    QString previewId;
    QString originalQuerySignature;
    bool entryIsEditingResult { false };
    bool previewActive { false };
    bool inPlacePreview { false };
    bool waitingForPreviewState { false };
    bool dirty { false };
    bool finished { false };
    bool allowClose { false };
    bool closeScheduled { false };
    bool layoutRefreshScheduled { false };
    bool updatingUi { false };
    bool shownOnce { false };
    bool nameManuallyEdited { false };
    bool nameFollowsDescription { true };
    QString lastPreviewSignature;
    QString saveError;
    SmartDirQueryState lastPreviewState;

    QTimer *parseTimer { nullptr };
    QTimer *previewTimer { nullptr };

    QWidget *contentWidget { nullptr };
    QWidget *headerWidget { nullptr };
    QLabel *appIconLabel { nullptr };
    QLabel *titleLabel { nullptr };
    DTK_WIDGET_NAMESPACE::DDialogCloseButton *dialogCloseButton { nullptr };
    QWidget *bodyWidget { nullptr };
    QVBoxLayout *bodyLayout { nullptr };
    QWidget *descriptionSection { nullptr };
    QWidget *classificationRow { nullptr };
    QWidget *nameSection { nullptr };
    QWidget *noticesContainer { nullptr };
    QWidget *validationContainer { nullptr };
    QWidget *buttonsRow { nullptr };
    QWidget *spacerAfterDescription { nullptr };
    QWidget *spacerAfterClassification { nullptr };
    QWidget *spacerAfterConditions { nullptr };
    QWidget *spacerBeforeName { nullptr };
    QWidget *spacerBeforeButtons { nullptr };
    int dialogWidth { 440 };

    DTK_WIDGET_NAMESPACE::DLineEdit *descriptionEdit { nullptr };
    QLabel *conditionsTitleLabel { nullptr };
    QLabel *previewStatusLabel { nullptr };
    QScrollArea *conditionsScroll { nullptr };
    QWidget *conditionsContainer { nullptr };
    QVBoxLayout *conditionsLayout { nullptr };
    QPushButton *addConditionButton { nullptr };
    QLabel *noticesLabel { nullptr };
    QPushButton *restoreNameButton { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *nameEdit { nullptr };
    QLabel *nameErrorLabel { nullptr };
    QLabel *validationLabel { nullptr };
    QPushButton *cancelButton { nullptr };
    QPushButton *saveButton { nullptr };

    QList<SmartDirConditionRow *> conditionRows;
    QStringList targets;
    SmartDirEntryKind entryKind { SmartDirEntryKind::FilesOnly };
    bool hiddenOnly { false };
    bool includeHidden { false };
    QStringList excludeNamePatterns;
    QStringList notices;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIREDITORDIALOG_H
