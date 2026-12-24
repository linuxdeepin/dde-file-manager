// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirindexmonitor.h"

#include <dfm-base/base/configs/dconfig/dconfigmanager.h>
#include <dfm-base/utils/indexclients/filenameindexclient.h>
#include <dfm-base/utils/indexclients/indexclientconstants.h>
#include <dfm-base/utils/indexclients/ocrindexclient.h>
#include <dfm-base/utils/indexclients/textindexclient.h>

#include <QMutexLocker>

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE

namespace {

constexpr char kStateFailed[] { "Failed" };

SmartDirIndexMonitor::Slot slotForKey(const QString &key)
{
    if (key == QLatin1String(IndexClientConfig::kEnableFileIndexSearch))
        return SmartDirIndexMonitor::Slot::FileName;
    if (key == QLatin1String(IndexClientConfig::kEnableFullTextSearch))
        return SmartDirIndexMonitor::Slot::Content;
    if (key == QLatin1String(IndexClientConfig::kEnableOcrTextSearch))
        return SmartDirIndexMonitor::Slot::Ocr;
    return SmartDirIndexMonitor::Slot::FileName;
}

bool keyMatches(const QString &key)
{
    return key == QLatin1String(IndexClientConfig::kEnableFileIndexSearch)
            || key == QLatin1String(IndexClientConfig::kEnableFullTextSearch)
            || key == QLatin1String(IndexClientConfig::kEnableOcrTextSearch);
}

}   // namespace

SmartDirIndexMonitor *SmartDirIndexMonitor::instance()
{
    static SmartDirIndexMonitor monitor;
    return &monitor;
}

SmartDirIndexMonitor::SmartDirIndexMonitor(QObject *parent)
    : QObject(parent)
{
    debounceTimer.setSingleShot(true);
    debounceTimer.setInterval(debounceIntervalMs);
    connect(&debounceTimer, &QTimer::timeout, this, [this]() {
        if (!dirty)
            return;
        dirty = false;
        emit changed();
    });
    initialize();
}

SmartDirIndexRuntime &SmartDirIndexMonitor::runtimeFor(SmartDirIndexRuntimeSnapshot &snapshot,
                                                       Slot slot)
{
    switch (slot) {
    case Slot::FileName:
        return snapshot.fileName;
    case Slot::Content:
        return snapshot.content;
    case Slot::Ocr:
        return snapshot.ocr;
    }
    return snapshot.fileName;
}

const SmartDirIndexRuntime &SmartDirIndexMonitor::runtimeFor(const SmartDirIndexRuntimeSnapshot &snapshot,
                                                              Slot slot)
{
    switch (slot) {
    case Slot::FileName:
        return snapshot.fileName;
    case Slot::Content:
        return snapshot.content;
    case Slot::Ocr:
        return snapshot.ocr;
    }
    return snapshot.fileName;
}

void SmartDirIndexMonitor::initialize()
{
    if (initialized)
        return;
    initialized = true;

    QString error;
    if (!DConfigManager::instance()->addConfig(IndexClientConfig::kSearchCfgPath, &error))
        fmDebug() << "DConfig already registered or unavailable:" << error;

    loadConfig();

    connect(DConfigManager::instance(), &DConfigManager::valueChanged,
            this, &SmartDirIndexMonitor::onConfigChanged);

    auto *fileClient = FileNameIndexClient::instance();
    connect(fileClient, &AbstractIndexClient::indexStatusResult, this,
            [this](const QString &state, const QString &, bool success) {
                onStatusResult(Slot::FileName, state, success);
            });
    connect(fileClient, &AbstractIndexClient::indexStatusChanged, this,
            [this](const QString &state, const QString &) {
                onStatusChanged(Slot::FileName, state);
            });
    connect(fileClient, &AbstractIndexClient::serviceAvailabilityChanged, this,
            [this](bool available) {
                onServiceAvailability(Slot::FileName, available);
            });

    auto *textClient = TextIndexClient::instance();
    connect(textClient, &AbstractIndexClient::indexStatusResult, this,
            [this](const QString &state, const QString &, bool success) {
                onStatusResult(Slot::Content, state, success);
            });
    connect(textClient, &AbstractIndexClient::indexStatusChanged, this,
            [this](const QString &state, const QString &) {
                onStatusChanged(Slot::Content, state);
            });
    connect(textClient, &AbstractIndexClient::serviceAvailabilityChanged, this,
            [this](bool available) {
                onServiceAvailability(Slot::Content, available);
            });

    auto *ocrClient = OcrIndexClient::instance();
    connect(ocrClient, &AbstractIndexClient::indexStatusResult, this,
            [this](const QString &state, const QString &, bool success) {
                onStatusResult(Slot::Ocr, state, success);
            });
    connect(ocrClient, &AbstractIndexClient::indexStatusChanged, this,
            [this](const QString &state, const QString &) {
                onStatusChanged(Slot::Ocr, state);
            });
    connect(ocrClient, &AbstractIndexClient::serviceAvailabilityChanged, this,
            [this](bool available) {
                onServiceAvailability(Slot::Ocr, available);
            });
}

void SmartDirIndexMonitor::loadConfig()
{
    QMutexLocker locker(&mutex);
    runtimeSnapshot = SmartDirIndexRuntimeSnapshot();
    runtimeSnapshot.fileName.enabled = DConfigManager::instance()
            ->value(IndexClientConfig::kSearchCfgPath,
                    IndexClientConfig::kEnableFileIndexSearch, true)
            .toBool();
    runtimeSnapshot.content.enabled = DConfigManager::instance()
            ->value(IndexClientConfig::kSearchCfgPath,
                    IndexClientConfig::kEnableFullTextSearch, true)
            .toBool();
    runtimeSnapshot.ocr.enabled = DConfigManager::instance()
            ->value(IndexClientConfig::kSearchCfgPath,
                    IndexClientConfig::kEnableOcrTextSearch, false)
            .toBool();
}

SmartDirIndexRuntimeSnapshot SmartDirIndexMonitor::snapshot() const
{
    QMutexLocker locker(&mutex);
    return runtimeSnapshot;
}

void SmartDirIndexMonitor::setSnapshotForTest(const SmartDirIndexRuntimeSnapshot &snapshot)
{
    {
        QMutexLocker locker(&mutex);
        runtimeSnapshot = snapshot;
    }
    scheduleChanged();
}

void SmartDirIndexMonitor::setDebounceIntervalForTest(int intervalMs)
{
    debounceIntervalMs = intervalMs;
    debounceTimer.setInterval(intervalMs);
}

void SmartDirIndexMonitor::applyEnabledChange(Slot slot, bool enabled)
{
    bool changed = false;
    {
        QMutexLocker locker(&mutex);
        SmartDirIndexRuntime &runtime = runtimeFor(runtimeSnapshot, slot);
        if (runtime.enabled != enabled) {
            runtime.enabled = enabled;
            runtime.known = false;
            runtime.serviceUnavailable = false;
            runtime.state.clear();
            changed = true;
        }
    }
    if (!changed)
        return;
    scheduleChanged();
    if (enabled) {
        QTimer::singleShot(0, this, [this, slot]() {
            requestStatus(slot);
        });
    }
}

void SmartDirIndexMonitor::flush()
{
    if (debounceTimer.isActive())
        debounceTimer.stop();
    if (!dirty)
        return;
    dirty = false;
    emit changed();
}

void SmartDirIndexMonitor::requestStatusRefresh()
{
    const SmartDirIndexRuntimeSnapshot current = snapshot();
    if (current.fileName.enabled)
        requestStatus(Slot::FileName);
    if (current.content.enabled)
        requestStatus(Slot::Content);
    if (current.ocr.enabled)
        requestStatus(Slot::Ocr);
}

void SmartDirIndexMonitor::requestStatus(Slot slot)
{
    switch (slot) {
    case Slot::FileName:
        FileNameIndexClient::instance()->getIndexStatus();
        break;
    case Slot::Content:
        TextIndexClient::instance()->getIndexStatus();
        break;
    case Slot::Ocr:
        OcrIndexClient::instance()->getIndexStatus();
        break;
    }
}

void SmartDirIndexMonitor::onConfigChanged(const QString &config, const QString &key)
{
    if (config != QLatin1String(IndexClientConfig::kSearchCfgPath) || !keyMatches(key))
        return;

    const Slot slot = slotForKey(key);
    const bool enabled = DConfigManager::instance()
            ->value(config, key, true)
            .toBool();
    bool changed = false;
    bool shouldQuery = false;
    {
        QMutexLocker locker(&mutex);
        SmartDirIndexRuntime &runtime = runtimeFor(runtimeSnapshot, slot);
        if (runtime.enabled != enabled) {
            runtime.enabled = enabled;
            runtime.known = false;
            runtime.serviceUnavailable = false;
            runtime.state.clear();
            changed = true;
            shouldQuery = enabled;
        }
    }
    if (!changed)
        return;
    scheduleChanged();
    if (shouldQuery)
        requestStatus(slot);
}

void SmartDirIndexMonitor::onStatusResult(Slot slot, const QString &state, bool success)
{
    bool changed = false;
    {
        QMutexLocker locker(&mutex);
        SmartDirIndexRuntime &runtime = runtimeFor(runtimeSnapshot, slot);
        if (!runtime.enabled)
            return;
        const QString newState = success ? state : QString::fromLatin1(kStateFailed);
        const bool newServiceUnavailable = !success;
        if (runtime.known != true || runtime.state != newState
            || runtime.serviceUnavailable != newServiceUnavailable) {
            runtime.known = true;
            runtime.state = newState;
            runtime.serviceUnavailable = newServiceUnavailable;
            changed = true;
        }
    }
    if (changed)
        scheduleChanged();
}

void SmartDirIndexMonitor::onStatusChanged(Slot slot, const QString &state)
{
    bool changed = false;
    {
        QMutexLocker locker(&mutex);
        SmartDirIndexRuntime &runtime = runtimeFor(runtimeSnapshot, slot);
        if (!runtime.enabled)
            return;
        if (!runtime.known || runtime.state != state || runtime.serviceUnavailable) {
            runtime.known = true;
            runtime.state = state;
            runtime.serviceUnavailable = false;
            changed = true;
        }
    }
    if (changed)
        scheduleChanged();
}

void SmartDirIndexMonitor::onServiceAvailability(Slot slot, bool available)
{
    bool changed = false;
    bool shouldQuery = false;
    {
        QMutexLocker locker(&mutex);
        SmartDirIndexRuntime &runtime = runtimeFor(runtimeSnapshot, slot);
        if (!runtime.enabled)
            return;
        if (!available) {
            if (!runtime.serviceUnavailable || runtime.state != QLatin1String(kStateFailed)) {
                runtime.known = true;
                runtime.state = QString::fromLatin1(kStateFailed);
                runtime.serviceUnavailable = true;
                changed = true;
            }
        } else {
            runtime.known = false;
            runtime.state.clear();
            runtime.serviceUnavailable = false;
            changed = true;
            shouldQuery = true;
        }
    }
    if (changed)
        scheduleChanged();
    if (shouldQuery)
        requestStatus(slot);
}

void SmartDirIndexMonitor::scheduleChanged()
{
    dirty = true;
    if (debounceIntervalMs <= 0) {
        dirty = false;
        emit changed();
        return;
    }
    debounceTimer.start(debounceIntervalMs);
}
