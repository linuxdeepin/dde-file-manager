// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRWATCHER_H
#define SMARTDIRWATCHER_H

#include "dfmplugin_smartdirectory_global.h"

#include <dfm-base/interfaces/abstractfilewatcher.h>

#include <QUrl>

namespace dfmplugin_smartdirectory {

class SmartDirWatcher : public DFMBASE_NAMESPACE::AbstractFileWatcher
{
    Q_OBJECT

public:
    explicit SmartDirWatcher() = delete;
    explicit SmartDirWatcher(const QUrl &url, QObject *parent = nullptr);
    ~SmartDirWatcher() override;

    // The smart directory root is virtual and never watches the filesystem
    // itself. After a rule-side change (such as excluding one file), push the
    // removal to the watchers currently mounted for that root so workspace
    // removes just that row instead of reloading the whole result set.
    // Returns how many watcher instances received the event.
    static int notifyFileDeleted(const QUrl &rootUrl, const QUrl &fileUrl);

    virtual void setEnabledSubfileWatcher(const QUrl &subfileUrl, bool enabled = true) override;
};

}

#endif   // SMARTDIRWATCHER_H
