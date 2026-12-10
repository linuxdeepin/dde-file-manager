// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirquerycoordinator.h"

#include <QMutexLocker>
#include <QThread>

DPSMARTDIR_USE_NAMESPACE

SmartDirQueryCoordinator *SmartDirQueryCoordinator::instance()
{
    static SmartDirQueryCoordinator ins;
    return &ins;
}

SmartDirQueryCoordinator::SmartDirQueryCoordinator(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<SmartDirQueryState>("SmartDirQueryState");
}

void SmartDirQueryCoordinator::publish(const SmartDirQueryState &state)
{
    if (QThread::currentThread() != thread()) {
        QMetaObject::invokeMethod(this, [this, state]() {
            publishOnMainThread(state);
        }, Qt::QueuedConnection);
        return;
    }

    publishOnMainThread(state);
}

void SmartDirQueryCoordinator::publishOnMainThread(const SmartDirQueryState &state)
{
    const QString key = state.url.toString();
    {
        QMutexLocker locker(&mutex);
        const auto existing = states.constFind(key);
        if (existing != states.constEnd() && existing->generation > state.generation)
            return;
        states.insert(key, state);
    }

    Q_EMIT stateChanged(state);
}

SmartDirQueryState SmartDirQueryCoordinator::stateFor(const QUrl &url) const
{
    QMutexLocker locker(&mutex);
    return states.value(url.toString());
}

void SmartDirQueryCoordinator::clear()
{
    QMutexLocker locker(&mutex);
    states.clear();
}
