// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRINDEXACTIONS_H
#define SMARTDIRINDEXACTIONS_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirindexadvisory.h"
#include "query/smartdirqueryplanner.h"

#include <QList>
#include <QString>
#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirIndexActions
{
public:
    struct Request
    {
        QString actionId;
        QString hintKey;
        SmartDirTargetPlan plan;
        SmartDirIndexRuntimeSnapshot runtime;
        QUrl pageUrl;
        quint64 winId { 0 };
    };

    static void perform(const Request &request);

private:
    static void enableFileIndex();
    static void enableMissingIndexes(const Request &request);
    static void forceUpdate(const Request &request);
    static void bypassPause(const Request &request);
    static void openSettings(quint64 winId);
    static void refreshNow(const QUrl &url);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRINDEXACTIONS_H
