// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRQUERYPLANNER_H
#define SMARTDIRQUERYPLANNER_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirindexstatus.h"
#include "query/smartdirquerytypes.h"
#include "storage/smartdirdefinition.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirValidRoots
{
    QStringList validRoots;
    QStringList invalidRoots;
    // rootPath -> whether recursive
    QHash<QString, bool> recursive;
};

struct SmartDirTargetPlan
{
    // Targets the query controller attempts (before per-target index
    // availability filtering). With no keywords / hidden-only / directories-
    // only this collapses to FileName.
    QList<SmartDirTarget> effectiveTargets;
    // Indexes whose state drives P0-P6 notifications. FileName is always
    // present; Content/OCR are included only when they survive keyword/type
    // planning and at least one valid root is covered by the corresponding
    // index directory.
    QList<SmartDirTarget> dependencyTargets;
    QStringList unknownTargets;
    bool contentSkippedForShortKeywords { false };
    bool hasValidContentKeyword { false };
    bool entryKindForcedFileName { false };
};

class SmartDirQueryPlanner
{
public:
    static SmartDirValidRoots resolveValidRoots(const SmartDirDefinition &definition);
    static SmartDirTargetPlan planTargets(const SmartDirDefinition &definition,
                                          const SmartDirValidRoots &roots,
                                          const SmartDirIndexSnapshot &index);
    static bool containsTarget(const QList<SmartDirTarget> &targets, SmartDirTarget target);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRQUERYPLANNER_H
