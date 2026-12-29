// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIROPTIONSBUILDER_H
#define SMARTDIROPTIONSBUILDER_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirquerytypes.h"
#include "storage/smartdirdefinition.h"

#include <dfm-search/searchoptions.h>
#include <dfm-search/searchquery.h>

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirOptionsRequest
{
    SmartDirTarget target { SmartDirTarget::FileName };
    QStringList keywords;
    QStringList roots;
    QStringList excludedPaths;
    QStringList extensions;
    SmartDirEntryKind entryKind { SmartDirEntryKind::Any };
    bool hiddenOnly { false };
    bool includeHidden { false };
    bool recursive { true };
    SmartDirSize size;
    QList<SmartDirTimeCondition> timeConditions;
    QDateTime now;
    DFMSEARCH::SearchMethod method { DFMSEARCH::SearchMethod::Realtime };
};

class SmartDirOptionsBuilder
{
public:
    static DFMSEARCH::SearchQuery buildQuery(const QStringList &keywords, bool hasExtensions,
                                             SmartDirTarget target = SmartDirTarget::FileName);

    static bool build(const SmartDirOptionsRequest &request,
                      DFMSEARCH::SearchQuery *query,
                      DFMSEARCH::SearchOptions *options,
                      QString *error = nullptr);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIROPTIONSBUILDER_H
