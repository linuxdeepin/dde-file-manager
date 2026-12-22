// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRTIMEEVALUATOR_H
#define SMARTDIRTIMEEVALUATOR_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <dfm-search/dsearch_global.h>

#include <QDateTime>
#include <QString>

#include <optional>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirResolvedTimeRange
{
    QDateTime start;
    QDateTime end;
    bool includeLower { true };
    bool includeUpper { true };
};

class SmartDirTimeEvaluator
{
public:
    // Resolves a rule condition against one fixed "now" so every pass in a
    // single query uses the same time base. Ranges mirror dfm-search's
    // SemanticQueryBuilder/TimeExtractor so stored natural-language rules keep
    // the same result set as dfm-searcher.
    static std::optional<SmartDirResolvedTimeRange> resolve(
            const SmartDirTimeCondition &condition,
            const QDateTime &now,
            QString *error = nullptr);

    static DFMSEARCH::TimeField searchField(SmartDirTimeField field);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRTIMEEVALUATOR_H
