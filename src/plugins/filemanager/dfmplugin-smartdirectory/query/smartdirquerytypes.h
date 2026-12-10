// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRQUERYTYPES_H
#define SMARTDIRQUERYTYPES_H

#include "dfmplugin_smartdirectory_global.h"

#include <dfm-search/dsearch_global.h>
#include <dfm-search/searchoptions.h>
#include <dfm-search/searchquery.h>

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

enum class SmartDirQueryStatus {
    Querying,
    Ok,
    Empty,
    Degraded,
    Failed
};

enum class SmartDirTarget {
    FileName,
    Content,
    Ocr
};

struct SmartDirSearchHit
{
    QString path;
    qint64 size { 0 };
    qint64 modifyTime { 0 };
    qint64 birthTime { 0 };
    bool isDir { false };
    bool isHidden { false };
    bool readable { false };
    bool writeable { false };
    bool executable { false };
};

struct SmartDirSearchRequest
{
    SmartDirTarget target { SmartDirTarget::FileName };
    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
};

struct SmartDirSearchResult
{
    QList<SmartDirSearchHit> hits;
    bool error { false };
    bool timeout { false };
    bool truncated { false };
    QString errorString;
};

struct SmartDirQueryState
{
    QUrl url;
    QString ruleId;
    quint64 generation { 0 };
    SmartDirQueryStatus status { SmartDirQueryStatus::Querying };
    int resultCount { 0 };
    QStringList degradedTargets;
    QStringList degradedRoots;
    bool truncated { false };
    QString errorString;
};

struct SmartDirQueryOutcome
{
    SmartDirQueryState state;
    QList<SmartDirSearchHit> hits;
    bool cancelled { false };
};

DPSMARTDIR_END_NAMESPACE

Q_DECLARE_METATYPE(dfmplugin_smartdirectory::SmartDirQueryState)

#endif   // SMARTDIRQUERYTYPES_H
