// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREDITORMODEL_H
#define SMARTDIREDITORMODEL_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"
#include "views/smartdireditorcondition.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirEditorState
{
    QString description;
    QList<SmartDirEditorCondition> conditions;
    QStringList targets { QStringLiteral("fileName"), QStringLiteral("content"), QStringLiteral("ocr") };
    // Snapshot-imported targets must survive condition edits even when they
    // equal the default list; normal dialog drafts keep deriving implicit ones.
    bool targetsExplicit { false };
    SmartDirEntryKind entryKind { SmartDirEntryKind::Any };
    bool hiddenOnly { false };
    bool includeHidden { false };
    // Search-advanced-filter MIME categories. Entirely implicit in the editor
    // UI and rule bar; kept through condition edits and serialized as a rule.
    QStringList mimeCategories;
    QStringList excludeNamePatterns;
    QString name;
    bool nameManuallyEdited { false };
};

struct SmartDirEditorBuildOptions
{
    QString id;
    int revision { 1 };
    QDateTime createdAt;
    QDateTime updatedAt;
    bool nameFollowsDescription { true };
};

// Result of mapping dfm6-search's public ParsedIntent into editor condition
// groups. All natural-language understanding lives in libdfm6-search; this
// struct only carries the already-parsed fields.
struct SmartDirMappedIntent
{
    QList<SmartDirEditorCondition> conditions;
    QStringList targets { QStringLiteral("fileName"), QStringLiteral("content"), QStringLiteral("ocr") };
    SmartDirEntryKind entryKind { SmartDirEntryKind::Any };
    bool hiddenOnly { false };
    bool includeHidden { false };
    QStringList excludeNamePatterns;
};

// Pure editor logic shared by the dialog and tests: validation, name
// automation, conversion between UI condition rows and the stored definition.
class SmartDirEditorModel
{
    Q_DECLARE_TR_FUNCTIONS(dfmplugin_smartdirectory::SmartDirEditorDialog)

public:
    static QStringList defaultTargets();
    static QStringList deriveImplicitTargets(const QList<SmartDirEditorCondition> &conditions,
                                             bool hiddenOnly = false,
                                             SmartDirEntryKind entryKind = SmartDirEntryKind::Any);
    static QString generateRuleId();

    static QString dimensionLabel(SmartDirEditorDimension dimension);
    static QString typeLabel(const QString &type);
    static QList<SmartDirTimeField> timeFields();
    static QString timeFieldLabel(SmartDirTimeField field);
    static QString calendarLabel(SmartDirCalendar calendar);
    static QString pathLabel(const QUrl &url);
    static bool isAvailableRootPath(const QString &path);

    static QString autoName(const QString &description,
                            const QList<SmartDirEditorCondition> &conditions);
    static SmartDirMappedIntent mapDescription(const QString &description);
    static bool conditionComplete(const SmartDirEditorCondition &condition);
    static QString descriptionError(const QString &description, int maxDescriptionLength);
    static QString nameError(const SmartDirEditorState &state);
    static bool validateState(const SmartDirEditorState &state,
                              int maxDescriptionLength,
                              QString *error = nullptr);

    static QList<SmartDirEditorCondition> completeConditions(
            const QList<SmartDirEditorCondition> &conditions);
    static bool hasCompleteCondition(const QList<SmartDirEditorCondition> &conditions);

    static SmartDirEditorState fromDefinition(const SmartDirDefinition &definition);
    static SmartDirDefinition buildDefinition(const SmartDirEditorState &state,
                                              const SmartDirEditorBuildOptions &options,
                                              const QList<SmartDirEditorCondition> *conditionsOverride = nullptr,
                                              bool *ok = nullptr);
    static QString querySignature(const SmartDirDefinition &definition);

private:
    static QString conditionSummary(const SmartDirEditorCondition &condition);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIREDITORMODEL_H
