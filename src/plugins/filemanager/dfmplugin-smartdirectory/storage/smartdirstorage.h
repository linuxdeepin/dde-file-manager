// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRSTORAGE_H
#define SMARTDIRSTORAGE_H

#include "dfmplugin_smartdirectory_global.h"
#include "config/smartdirconfig.h"
#include "preset/smartdirpresetprovider.h"
#include "storage/smartdirdefinition.h"

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirStoragePaths
{
    QString dataRoot;
    QString configRoot;
    QStringList presetOverrideDirs;
    QStringList presetDataDirs;
    QStringList locationConfigPaths;
    QString homePath;
    QStringList imageBaseDirs;

    static SmartDirStoragePaths defaults();
};

struct SmartDirDisplayState
{
    QStringList pinnedIds;
    QStringList hiddenPresetIds;
};

// Per-rule definitions, display state and exclusions. All methods are expected
// to run on the main thread; query workers must take copies instead of holding
// references across calls.
class SmartDirStorage
{
public:
    static SmartDirStorage *instance();

    explicit SmartDirStorage(const SmartDirStoragePaths &paths,
                             const std::optional<SmartDirConfigValues> &injectedConfig = std::nullopt);

    bool reload();

    const QList<SmartDirDefinition> &userDefinitions();
    const QList<SmartDirDefinition> &presetDefinitions();
    QList<SmartDirDefinition> allDefinitions();
    const SmartDirDefinition *definition(const QString &id);
    QString definitionName(const QString &id);
    QString definitionDescription(const QString &id);
    bool containsDefinition(const QString &id);
    int userRuleFileCount();

    const QList<SmartDirLoadIssue> &loadIssues();
    const QHash<QString, SmartDirPresetAvailability> &presetAvailability();

    SmartDirError saveDefinition(SmartDirDefinition definition, int expectedRevision,
                                 QString *detail = nullptr);
    SmartDirError deleteDefinition(const QString &id, QString *detail = nullptr);
    // Deletes a rule file that failed to load (the home page's "cannot load"
    // card). The path must point directly inside the rules directory.
    SmartDirError deleteRuleFile(const QString &filePath, QString *detail = nullptr);

    const SmartDirDisplayState &displayState();
    SmartDirError setPinned(const QString &id, bool pinned, QString *detail = nullptr);
    SmartDirError setPresetHidden(const QString &id, bool hidden, QString *detail = nullptr);
    SmartDirError restoreAllPresets(QString *detail = nullptr);

    const QStringList &exclusions(const QString &id);
    SmartDirError addExclusion(const QString &id, const QString &path, QString *detail = nullptr);
    SmartDirError removeExclusion(const QString &id, const QString &path, QString *detail = nullptr);

    QString rulesPath() const;
    QString rulesDirPath() const;
    QString exclusionsDirPath() const;
    QString displayStateFilePath() const;

private:
    void ensureLoaded();
    void loadUserDefinitions();
    void loadPresets();
    void loadDisplayState();
    void ensureExclusionsLoaded(const QString &id);

    SmartDirConfigValues configValues() const;
    int countUserRuleFiles() const;
    qint64 totalUserRuleBytes() const;
    QString ruleFilePath(const QString &id) const;
    QString exclusionFilePath(const QString &id) const;

    bool ensureDir(const QString &path) const;
    bool saveJsonFile(const QString &path, const QJsonObject &object,
                      SmartDirError *error, QString *detail) const;
    bool backupCorruptFile(const QString &path) const;
    SmartDirError persistDisplayState(const SmartDirDisplayState &state,
                                      QString *detail) const;
    SmartDirError persistExclusions(const QString &id, const QStringList &paths,
                                    QString *detail) const;
    void updateUserCache(const SmartDirDefinition &definition);
    void removeUserCache(const QString &id);

    static QStringList cleanedPinnedIds(const QStringList &ids,
                                        const QList<SmartDirDefinition> &users);
    static QStringList cleanedHiddenPresetIds(const QStringList &ids,
                                              const QList<SmartDirDefinition> &presets);

    SmartDirStoragePaths storagePaths;
    std::optional<SmartDirConfigValues> injectedConfig;

    QList<SmartDirDefinition> users;
    QList<SmartDirDefinition> presets;
    QList<SmartDirLoadIssue> issues;
    QHash<QString, SmartDirPresetAvailability> availability;

    SmartDirDisplayState display;
    bool displayStateBackupFailed { false };

    QHash<QString, QStringList> exclusionCache;
    QSet<QString> loadedExclusions;
    QHash<QString, bool> exclusionBackupFailed;

    bool loaded { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRSTORAGE_H
