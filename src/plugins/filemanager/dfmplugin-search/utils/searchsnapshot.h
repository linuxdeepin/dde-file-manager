// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SEARCHSNAPSHOT_H
#define SEARCHSNAPSHOT_H

#include "dfmplugin_search_global.h"

#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>

DPSEARCH_BEGIN_NAMESPACE

struct SearchSnapshotContext
{
    QString syntax;
    bool semantic { false };
    QStringList targets;
    bool valid { false };
};

// Builds the versioned, translation-independent snapshot handed to the smart
// directory plugin when the user chooses "Save as Smart Directory".
class SearchSnapshotBuilder
{
public:
    static QString syntaxForKeyword(const QString &keyword);
    static bool effectiveIncludeHidden(const QUrl &targetUrl, bool globalShowHidden);
    static bool currentSearchIncludesHidden(const QUrl &targetUrl);
    static QVariantMap build(const QUrl &targetUrl,
                             const QString &keyword,
                             const QVariant &filterData,
                             const SearchSnapshotContext &context,
                             bool globalShowHidden);
    static QVariantMap buildForWindow(quint64 winId, const QUrl &searchUrl);
};

DPSEARCH_END_NAMESPACE

#endif   // SEARCHSNAPSHOT_H