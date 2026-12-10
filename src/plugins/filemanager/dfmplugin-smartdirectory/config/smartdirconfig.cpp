// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirconfig.h"

#include <dfm-base/base/configs/dconfig/dconfigmanager.h>

#include <QDebug>
#include <QVariant>

DFMBASE_USE_NAMESPACE

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr int kMinUserDefinitions { 1 };
constexpr int kMaxUserDefinitions { 100000 };
constexpr int kMinExclusions { 1 };
constexpr int kMaxExclusions { 1000000 };
constexpr qint64 kMinTotalRuleBytes { 1024 };
constexpr qint64 kMaxTotalRuleBytes { 67108864 };
constexpr int kMinDescriptionLength { 1 };
constexpr int kMaxDescriptionLength { 65536 };
constexpr int kMinQueryTimeoutSeconds { 1 };
constexpr int kMaxQueryTimeoutSeconds { 300 };
constexpr int kMinPreviewDebounceMs { 50 };
constexpr int kMaxPreviewDebounceMs { 5000 };

int readPositiveInt(const QString &key, int fallback, int minimum, int maximum)
{
    QVariant value = DConfigManager::instance()->value(kSmartDirDConfName, key, fallback);
    bool ok = false;
    const int intValue = value.toInt(&ok);
    if (!ok || intValue <= 0) {
        fmWarning() << "Invalid smart directory config value, using default:"
                    << key << value;
        return fallback;
    }
    return qBound(minimum, intValue, maximum);
}

qint64 readPositiveInt64(const QString &key, qint64 fallback, qint64 minimum, qint64 maximum)
{
    QVariant value = DConfigManager::instance()->value(kSmartDirDConfName, key, fallback);
    bool ok = false;
    const qint64 intValue = value.toLongLong(&ok);
    if (!ok || intValue <= 0) {
        fmWarning() << "Invalid smart directory config value, using default:"
                    << key << value;
        return fallback;
    }
    return qBound(minimum, intValue, maximum);
}

}   // namespace

SmartDirConfig::SmartDirConfig(QObject *parent)
    : QObject(parent)
{
}

SmartDirConfig *SmartDirConfig::instance()
{
    static SmartDirConfig ins;
    return &ins;
}

void SmartDirConfig::initialize()
{
    if (initialized)
        return;

    QString error;
    if (!DConfigManager::instance()->addConfig(kSmartDirDConfName, &error)) {
        fmWarning() << "Failed to add smart directory DConfig, using defaults:"
                    << error;
    }

    connect(DConfigManager::instance(), &DConfigManager::valueChanged,
            this, [this](const QString &config, const QString &) {
                if (config == QLatin1String(kSmartDirDConfName))
                    cacheValid = false;
            });

    initialized = true;
    cacheValid = false;
}

void SmartDirConfig::load() const
{
    cachedValues.maxUserDefinitions = readPositiveInt(
            SmartDirConfigKeys::kMaxUserDefinitions,
            SmartDirConfigValues {}.maxUserDefinitions,
            kMinUserDefinitions, kMaxUserDefinitions);
    cachedValues.maxExclusionsPerDefinition = readPositiveInt(
            SmartDirConfigKeys::kMaxExclusionsPerDefinition,
            SmartDirConfigValues {}.maxExclusionsPerDefinition,
            kMinExclusions, kMaxExclusions);
    cachedValues.maxTotalRuleBytes = readPositiveInt64(
            SmartDirConfigKeys::kMaxTotalRuleBytes,
            SmartDirConfigValues {}.maxTotalRuleBytes,
            kMinTotalRuleBytes, kMaxTotalRuleBytes);
    cachedValues.maxDescriptionLength = readPositiveInt(
            SmartDirConfigKeys::kMaxDescriptionLength,
            SmartDirConfigValues {}.maxDescriptionLength,
            kMinDescriptionLength, kMaxDescriptionLength);
    cachedValues.queryTimeoutSeconds = readPositiveInt(
            SmartDirConfigKeys::kQueryTimeoutSeconds,
            SmartDirConfigValues {}.queryTimeoutSeconds,
            kMinQueryTimeoutSeconds, kMaxQueryTimeoutSeconds);
    cachedValues.previewDebounceMs = readPositiveInt(
            SmartDirConfigKeys::kPreviewDebounceMs,
            SmartDirConfigValues {}.previewDebounceMs,
            kMinPreviewDebounceMs, kMaxPreviewDebounceMs);

    cacheValid = true;
}

SmartDirConfigValues SmartDirConfig::values() const
{
    if (!initialized)
        return SmartDirConfigValues {};

    if (!cacheValid)
        load();

    return cachedValues;
}

int SmartDirConfig::maxUserDefinitions() const
{
    return values().maxUserDefinitions;
}

int SmartDirConfig::maxExclusionsPerDefinition() const
{
    return values().maxExclusionsPerDefinition;
}

qint64 SmartDirConfig::maxTotalRuleBytes() const
{
    return values().maxTotalRuleBytes;
}

int SmartDirConfig::maxDescriptionLength() const
{
    return values().maxDescriptionLength;
}

int SmartDirConfig::queryTimeoutSeconds() const
{
    return values().queryTimeoutSeconds;
}

int SmartDirConfig::previewDebounceMs() const
{
    return values().previewDebounceMs;
}

int SmartDirConfig::clampUserDefinitions(int value)
{
    return qBound(kMinUserDefinitions, value, kMaxUserDefinitions);
}

int SmartDirConfig::clampExclusionsPerDefinition(int value)
{
    return qBound(kMinExclusions, value, kMaxExclusions);
}

qint64 SmartDirConfig::clampTotalRuleBytes(qint64 value)
{
    return qBound(kMinTotalRuleBytes, value, kMaxTotalRuleBytes);
}

int SmartDirConfig::clampDescriptionLength(int value)
{
    return qBound(kMinDescriptionLength, value, kMaxDescriptionLength);
}

int SmartDirConfig::clampQueryTimeoutSeconds(int value)
{
    return qBound(kMinQueryTimeoutSeconds, value, kMaxQueryTimeoutSeconds);
}

int SmartDirConfig::clampPreviewDebounceMs(int value)
{
    return qBound(kMinPreviewDebounceMs, value, kMaxPreviewDebounceMs);
}
