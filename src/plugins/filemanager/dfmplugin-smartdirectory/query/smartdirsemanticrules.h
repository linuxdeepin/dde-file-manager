// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRSEMANTICRULES_H
#define SMARTDIRSEMANTICRULES_H

#include "dfmplugin_smartdirectory_global.h"

#include <QString>
#include <QStringList>

DPSMARTDIR_BEGIN_NAMESPACE

// Data-only helpers for metadata that dfm-search's public ParsedIntent does
// not expose yet. Reads the same semantic rule JSON files as libdfm6-search,
// so rule additions/overrides do not require a compiled copy in this plugin.
class SmartDirSemanticRules
{
public:
    // Returns exclude_patterns attached to the matched rule IDs, in the same
    // deduplicated order SemanticSearcher applies them.
    static QStringList excludeNamePatternsForRuleIds(const QStringList &ruleIds,
                                                     const QString &rulesDir = QString());
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRSEMANTICRULES_H
