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
#include <QString>
#include <QStringList>

#include <optional>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirOptionsRequest
{
    SmartDirTarget target { SmartDirTarget::FileName };
    QStringList keywords;
    QStringList roots;
    QStringList excludedPaths;
    QStringList extensions;
    SmartDirSize size;
    std::optional<SmartDirTimeCondition> timeCondition;
    QDateTime now;
    DFMSEARCH::SearchMethod method { DFMSEARCH::SearchMethod::Realtime };
    int timeoutSeconds { 30 };
    int maxResults { -1 };
};

class SmartDirOptionsBuilder
{
public:
    static DFMSEARCH::SearchQuery buildQuery(const QStringList &keywords, bool hasFilters);

    static bool build(const SmartDirOptionsRequest &request,
                      DFMSEARCH::SearchQuery *query,
                      DFMSEARCH::SearchOptions *options,
                      QString *error = nullptr);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIROPTIONSBUILDER_H
