// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRINDEXADVISORY_H
#define SMARTDIRINDEXADVISORY_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirindexmonitor.h"
#include "query/smartdirqueryplanner.h"
#include "storage/smartdirdefinition.h"

#include <QCoreApplication>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

DPSMARTDIR_BEGIN_NAMESPACE

namespace SmartDirHintActionId {
inline constexpr char kEnableFileIndex[] { "enable_file_index" };
inline constexpr char kEnableMissingIndexes[] { "enable_missing_indexes" };
inline constexpr char kForceUpdate[] { "force_update" };
inline constexpr char kBypassPause[] { "bypass_pause" };
inline constexpr char kOpenSettings[] { "open_settings" };
inline constexpr char kRefreshNow[] { "refresh_now" };
}

enum class SmartDirHintLevel {
    None,
    P0,
    P1,
    P2,
    P3,
    P4,
    P5,
    P6
};

struct SmartDirHintAction
{
    QString id;
    QString label;
};

struct SmartDirHint
{
    QString key;
    SmartDirHintLevel level { SmartDirHintLevel::None };
    QString icon;   // warning / waiting / ok; empty when spinner or no icon
    QString text;
    bool spinner { false };
    QList<SmartDirHintAction> actions;
};

struct SmartDirIndexIssue
{
    QString key;
    SmartDirHintLevel level { SmartDirHintLevel::None };
    QString text;
};

struct SmartDirAdvisoryResult
{
    QList<SmartDirIndexIssue> issues;
    std::optional<SmartDirHint> hint;

    bool hasIssues() const { return !issues.isEmpty(); }
};

struct SmartDirIndexEvaluation
{
    SmartDirValidRoots roots;
    SmartDirTargetPlan plan;
    SmartDirIndexRuntimeSnapshot runtime;
    SmartDirAdvisoryResult advisory;
};

// Pure P0-P6 advisory evaluation over the query planner's dependency plan and
// the index monitor runtime snapshot. Shared by the formal result page
// notification, the rule bar warning icon and the workspace empty state.
class SmartDirIndexAdvisory
{
    Q_DECLARE_TR_FUNCTIONS(SmartDirIndexAdvisory)

public:
    static SmartDirAdvisoryResult evaluate(const SmartDirTargetPlan &plan,
                                           const SmartDirIndexRuntimeSnapshot &runtime,
                                           bool p6Pending = false,
                                           bool fileNameIndexReady = true);

    static SmartDirIndexEvaluation evaluateForDefinition(const SmartDirDefinition &definition,
                                                         bool p6Pending = false);

    static bool isFailure(const SmartDirIndexRuntime &runtime);
    static bool isWaiting(const SmartDirIndexRuntime &runtime);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRINDEXADVISORY_H
