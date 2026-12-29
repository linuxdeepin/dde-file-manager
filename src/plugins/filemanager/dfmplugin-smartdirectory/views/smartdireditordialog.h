// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREDITORDIALOG_H
#define SMARTDIREDITORDIALOG_H

#include "dfmplugin_smartdirectory_global.h"
#include "common/smartdirfieldalert.h"
#include "query/smartdirquerytypes.h"
#include "views/smartdireditormodel.h"

#include <QHash>
#include <QList>
#include <QPointer>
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
                                  QWidget *parent = nullptr,
                                  const SmartDirEditorState *initialState = nullptr);
    ~SmartDirEditorDialog() override;

    SmartDirEditorState currentState() const;
    bool isFinished() const { return finished; }
    bool isPreviewActive() const { return previewActive; }
    bool isInPlacePreview() const { return inPlacePreview; }
    QUrl previewUrl() const { return currentPreviewUrl; }

    // Parse helper used by the save flow and tests.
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
    // introduce=true: may raise a new alert and show its bubble;
    // introduce=false: only clears/updates an existing alert, never adds one.
    void updateNameUi(bool introduce = false);
    void updateDescriptionUi(bool introduce = false);
    void recheckFieldAlert(const QString &key, QWidget *target, const QString &message);

    void onDescriptionEdited();
    void onNameEdited();
    void restoreAutoName();

    void addConditionRow(const SmartDirEditorCondition &condition);
    void removeConditionRow(SmartDirConditionRow *row);
    void clearConditionRows();
    void addNextCondition();
    bool nextAvailableDimension(SmartDirEditorDimension *dimension,
                                SmartDirTimeField *timeField) const;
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
    void onSaveClicked();
    void updateSaveErrorUi();
    void clearFieldAlerts();
    void applyFieldAlert(const QString &key, QWidget *target,
                         const QString &message, bool showBubble);
    QString fieldAlertKeyForRow(SmartDirConditionRow *row, const QString &localKey) const;
    void clearRowFieldAlerts(SmartDirConditionRow *row);
    void handleRowFieldIssue(SmartDirConditionRow *row, const QString &localKey,
                             QWidget *target, const QString &message, bool showBubble);
    QString rowToken(SmartDirConditionRow *row) const;
    void markDirty();
    void attemptClose();
    void finishCancelled(bool restoreEntry);
    void finishSaved(const QString &savedRuleId);
    void scheduleClose(const QUrl &navigateTarget);
    void finishScheduledClose();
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
    QUrl pendingNavigateTarget;
    bool layoutRefreshScheduled { false };
    bool updatingUi { false };
    bool shownOnce { false };
    bool nameManuallyEdited { false };
    bool nameFollowsDescription { true };
    QString lastPreviewSignature;
    QString saveError;
    QString globalError;
    SmartDirQueryState lastPreviewState;
    QHash<QString, QPointer<QWidget>> fieldAlertTargets;
    QHash<QString, QString> fieldAlerts;
    QString activeBubbleKey;
    QHash<SmartDirConditionRow *, QString> rowTokens;
    int rowTokenSeq { 0 };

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
    QLabel *restoreNameLabel { nullptr };
    DTK_WIDGET_NAMESPACE::DLineEdit *nameEdit { nullptr };
    QLabel *validationLabel { nullptr };
    QPushButton *cancelButton { nullptr };
    QPushButton *saveButton { nullptr };

    QList<SmartDirConditionRow *> conditionRows;
    QStringList targets;
    bool targetsExplicit { false };
    SmartDirEntryKind entryKind { SmartDirEntryKind::Any };
    bool hiddenOnly { false };
    bool includeHidden { false };
    QStringList mimeCategories;
    QStringList excludeNamePatterns;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIREDITORDIALOG_H
