// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirwatcher.h"

#include <dfm-base/interfaces/private/abstractfilewatcher_p.h>

DFMBASE_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

namespace {

// P0 placeholder watcher: it only exists so the virtual root has a lifecycle
// owner. It must NOT report success like a real monitor would, so start/stop
// mirror the recent plugin's empty watcher.
class SmartDirWatcherPrivate : public AbstractFileWatcherPrivate
{
public:
    explicit SmartDirWatcherPrivate(const QUrl &fileUrl, SmartDirWatcher *qq)
        : AbstractFileWatcherPrivate(fileUrl, qq)
    {
    }

    bool start() override
    {
        started = true;
        return true;
    }

    bool stop() override
    {
        started = false;
        return true;
    }
};

}   // namespace

SmartDirWatcher::SmartDirWatcher(const QUrl &url, QObject *parent)
    : AbstractFileWatcher(new SmartDirWatcherPrivate(url, this), parent)
{
}

SmartDirWatcher::~SmartDirWatcher()
{
}

void SmartDirWatcher::setEnabledSubfileWatcher(const QUrl &subfileUrl, bool enabled)
{
    // P0: no real-time monitoring for smart directories (guide section 4.2)
    Q_UNUSED(subfileUrl)
    Q_UNUSED(enabled)
}

}   // namespace dfmplugin_smartdirectory
