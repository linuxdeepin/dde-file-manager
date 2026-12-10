// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRQUERYCOORDINATOR_H
#define SMARTDIRQUERYCOORDINATOR_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirquerytypes.h"

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

// Keeps the latest query state per rule URL. Hits stay in the iterator; the
// coordinator only carries status/degradation data for the rule bar.
class SmartDirQueryCoordinator : public QObject
{
    Q_OBJECT

public:
    static SmartDirQueryCoordinator *instance();

    void publish(const SmartDirQueryState &state);
    SmartDirQueryState stateFor(const QUrl &url) const;
    void clear();

Q_SIGNALS:
    void stateChanged(const SmartDirQueryState &state);

private:
    explicit SmartDirQueryCoordinator(QObject *parent = nullptr);
    void publishOnMainThread(const SmartDirQueryState &state);

    mutable QMutex mutex;
    QHash<QString, SmartDirQueryState> states;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRQUERYCOORDINATOR_H
