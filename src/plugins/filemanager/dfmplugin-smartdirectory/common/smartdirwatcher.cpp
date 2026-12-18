// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirwatcher.h"

#include <dfm-base/interfaces/private/abstractfilewatcher_p.h>
#include <dfm-base/utils/universalutils.h>

#include <QList>
#include <QMutex>
#include <QMutexLocker>

DFMBASE_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

namespace {

QMutex &watcherRegistryMutex()
{
    static QMutex mutex;
    return mutex;
}

QList<SmartDirWatcher *> &watcherRegistry()
{
    static QList<SmartDirWatcher *> instances;
    return instances;
}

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
    QMutexLocker locker(&watcherRegistryMutex());
    watcherRegistry().append(this);
}

SmartDirWatcher::~SmartDirWatcher()
{
    QMutexLocker locker(&watcherRegistryMutex());
    watcherRegistry().removeAll(this);
}

int SmartDirWatcher::notifyFileDeleted(const QUrl &rootUrl, const QUrl &fileUrl)
{
    QList<SmartDirWatcher *> targets;
    {
        QMutexLocker locker(&watcherRegistryMutex());
        for (SmartDirWatcher *watcher : watcherRegistry()) {
            if (watcher && UniversalUtils::urlEquals(watcher->url(), rootUrl))
                targets.append(watcher);
        }
    }

    for (SmartDirWatcher *watcher : targets)
        Q_EMIT watcher->fileDeleted(fileUrl);
    return targets.size();
}

void SmartDirWatcher::setEnabledSubfileWatcher(const QUrl &subfileUrl, bool enabled)
{
    // No real-time monitoring for smart directories (guide section 4.2)
    Q_UNUSED(subfileUrl)
    Q_UNUSED(enabled)
}

}   // namespace dfmplugin_smartdirectory
