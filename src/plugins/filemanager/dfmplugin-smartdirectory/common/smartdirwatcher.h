// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRWATCHER_H
#define SMARTDIRWATCHER_H

#include "dfmplugin_smartdirectory_global.h"

#include <dfm-base/interfaces/abstractfilewatcher.h>

namespace dfmplugin_smartdirectory {

class SmartDirWatcher : public DFMBASE_NAMESPACE::AbstractFileWatcher
{
    Q_OBJECT

public:
    explicit SmartDirWatcher() = delete;
    explicit SmartDirWatcher(const QUrl &url, QObject *parent = nullptr);
    ~SmartDirWatcher() override;

    virtual void setEnabledSubfileWatcher(const QUrl &subfileUrl, bool enabled = true) override;
};

}

#endif   // SMARTDIRWATCHER_H
