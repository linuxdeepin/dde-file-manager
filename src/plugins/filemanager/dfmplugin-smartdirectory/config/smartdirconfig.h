// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRCONFIG_H
#define SMARTDIRCONFIG_H

#include "dfmplugin_smartdirectory_global.h"

#include <QObject>

DPSMARTDIR_BEGIN_NAMESPACE

inline constexpr char kSmartDirDConfName[] { "org.deepin.dde.file-manager.smartdirectory" };

namespace SmartDirConfigKeys {
inline constexpr char kMaxUserDefinitions[] { "smartdirectory.max.user.definitions" };
inline constexpr char kMaxExclusionsPerDefinition[] { "smartdirectory.max.exclusions.per.definition" };
inline constexpr char kMaxTotalRuleBytes[] { "smartdirectory.max.total.rule.bytes" };
inline constexpr char kMaxDescriptionLength[] { "smartdirectory.max.description.length" };
inline constexpr char kQueryTimeoutSeconds[] { "smartdirectory.query.timeout.seconds" };
inline constexpr char kPreviewDebounceMs[] { "smartdirectory.preview.debounce.ms" };
}   // namespace SmartDirConfigKeys

struct SmartDirConfigValues
{
    int maxUserDefinitions { 200 };
    int maxExclusionsPerDefinition { 10000 };
    qint64 maxTotalRuleBytes { 5 * 1024 * 1024 };
    int maxDescriptionLength { 4096 };
    int queryTimeoutSeconds { 30 };
    int previewDebounceMs { 300 };
};

// DConfig-backed limits. DConfig is a local tuning surface, not a security
// boundary: every value is clamped again before use (guide section 2.6).
class SmartDirConfig : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(SmartDirConfig)

public:
    static SmartDirConfig *instance();

    void initialize();
    SmartDirConfigValues values() const;

    int maxUserDefinitions() const;
    int maxExclusionsPerDefinition() const;
    qint64 maxTotalRuleBytes() const;
    int maxDescriptionLength() const;
    int queryTimeoutSeconds() const;
    int previewDebounceMs() const;

    static int clampUserDefinitions(int value);
    static int clampExclusionsPerDefinition(int value);
    static qint64 clampTotalRuleBytes(qint64 value);
    static int clampDescriptionLength(int value);
    static int clampQueryTimeoutSeconds(int value);
    static int clampPreviewDebounceMs(int value);

private:
    explicit SmartDirConfig(QObject *parent = nullptr);

    void load() const;

    mutable SmartDirConfigValues cachedValues;
    mutable bool cacheValid { false };
    bool initialized { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRCONFIG_H
