// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRSEARCHBACKEND_H
#define SMARTDIRSEARCHBACKEND_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirquerytypes.h"

#include <dfm-search/searchengine.h>

#include <QMutex>
#include <QPointer>

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirSearchBackend
{
public:
    virtual ~SmartDirSearchBackend() = default;

    virtual SmartDirSearchResult search(const SmartDirSearchRequest &request) = 0;
    virtual void cancel() = 0;
};

class DfmSearchBackend : public SmartDirSearchBackend
{
public:
    SmartDirSearchResult search(const SmartDirSearchRequest &request) override;
    void cancel() override;

private:
    QMutex mutex;
    QPointer<DFMSEARCH::SearchEngine> activeEngine;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRSEARCHBACKEND_H
