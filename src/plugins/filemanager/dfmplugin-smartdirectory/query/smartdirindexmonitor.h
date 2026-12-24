// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRINDEXMONITOR_H
#define SMARTDIRINDEXMONITOR_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirindexstatus.h"

#include <QMutex>
#include <QObject>
#include <QTimer>

DPSMARTDIR_BEGIN_NAMESPACE

// Tracks the three index services from DConfig and DBus. Raw state changes are
// coalesced by a trailing debounce before `changed()` is emitted so transient
// Running/Idle transitions do not flash the UI.
class SmartDirIndexMonitor : public QObject
{
    Q_OBJECT

public:
    enum class Slot {
        FileName,
        Content,
        Ocr
    };

    static SmartDirIndexMonitor *instance();

    SmartDirIndexRuntimeSnapshot snapshot() const;

    void setSnapshotForTest(const SmartDirIndexRuntimeSnapshot &snapshot);
    void setDebounceIntervalForTest(int intervalMs);
    void applyEnabledChange(Slot slot, bool enabled);
    void flush();
    void requestStatusRefresh();

Q_SIGNALS:
    void changed();

private:
    explicit SmartDirIndexMonitor(QObject *parent = nullptr);

    static SmartDirIndexRuntime &runtimeFor(SmartDirIndexRuntimeSnapshot &snapshot, Slot slot);
    static const SmartDirIndexRuntime &runtimeFor(const SmartDirIndexRuntimeSnapshot &snapshot, Slot slot);

    void initialize();
    void loadConfig();
    void onConfigChanged(const QString &config, const QString &key);
    void onStatusResult(Slot slot, const QString &state, bool success);
    void onStatusChanged(Slot slot, const QString &state);
    void onServiceAvailability(Slot slot, bool available);
    void scheduleChanged();
    void requestStatus(Slot slot);

    mutable QMutex mutex;
    SmartDirIndexRuntimeSnapshot runtimeSnapshot;
    QTimer debounceTimer;
    int debounceIntervalMs { 500 };
    bool dirty { false };
    bool initialized { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRINDEXMONITOR_H
