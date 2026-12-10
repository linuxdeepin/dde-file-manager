// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirstorage.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <limits>

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr int kMaxExclusionPathLength { 4096 };

bool readStringArray(const QJsonValue &value, QStringList *out)
{
    if (!value.isArray())
        return false;

    QStringList result;
    const QJsonArray array = value.toArray();
    for (const QJsonValue &item : array) {
        if (!item.isString())
            return false;
        result.append(item.toString());
    }

    *out = result;
    return true;
}

bool readStrictInt(const QJsonValue &value, int *out)
{
    if (!value.isDouble())
        return false;

    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number)
        return false;
    if (number < std::numeric_limits<int>::min() || number > std::numeric_limits<int>::max())
        return false;

    *out = static_cast<int>(number);
    return true;
}

QString appRelativeRoot(QStandardPaths::StandardLocation location, const QString &fallback)
{
    QString base = QStandardPaths::writableLocation(location);
    if (base.isEmpty())
        base = QDir::homePath() + fallback;
    return base + QStringLiteral("/deepin/dde-file-manager/smart-directory");
}

QString timestampForBackup()
{
    return QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMddTHHmmsszzz"));
}

}   // namespace

SmartDirStoragePaths SmartDirStoragePaths::defaults()
{
    SmartDirStoragePaths paths;
    paths.dataRoot = appRelativeRoot(QStandardPaths::GenericDataLocation,
                                     QStringLiteral("/.local/share"));
    paths.configRoot = appRelativeRoot(QStandardPaths::GenericConfigLocation,
                                       QStringLiteral("/.config"));
    paths.presetOverrideDirs = SmartDirPresetProvider::defaultOverrideDirs();
    paths.presetDataDirs = SmartDirPresetProvider::defaultDataDirs();
    paths.locationConfigPaths = SmartDirPresetProvider::defaultLocationConfigPaths();
    paths.homePath = QDir::homePath();
    return paths;
}

SmartDirStorage::SmartDirStorage(const SmartDirStoragePaths &paths,
                                 const std::optional<SmartDirConfigValues> &config)
    : storagePaths(paths)
    , injectedConfig(config)
{
}

SmartDirStorage *SmartDirStorage::instance()
{
    static SmartDirStorage ins(SmartDirStoragePaths::defaults());
    return &ins;
}

QString SmartDirStorage::rulesDirPath() const
{
    return storagePaths.dataRoot + QStringLiteral("/rules");
}

QString SmartDirStorage::rulesPath() const
{
    return rulesDirPath();
}

QString SmartDirStorage::exclusionsDirPath() const
{
    return storagePaths.dataRoot + QStringLiteral("/exclusions");
}

QString SmartDirStorage::displayStateFilePath() const
{
    return storagePaths.configRoot + QStringLiteral("/display-state.json");
}

QString SmartDirStorage::ruleFilePath(const QString &id) const
{
    return rulesDirPath() + QLatin1Char('/') + id + QStringLiteral(".json");
}

QString SmartDirStorage::exclusionFilePath(const QString &id) const
{
    return exclusionsDirPath() + QLatin1Char('/') + id + QStringLiteral(".json");
}

SmartDirConfigValues SmartDirStorage::configValues() const
{
    if (injectedConfig.has_value())
        return injectedConfig.value();
    return SmartDirConfig::instance()->values();
}

bool SmartDirStorage::reload()
{
    users.clear();
    presets.clear();
    issues.clear();
    availability.clear();
    exclusionCache.clear();
    loadedExclusions.clear();
    exclusionBackupFailed.clear();
    display = SmartDirDisplayState {};
    displayStateBackupFailed = false;

    loadUserDefinitions();
    loadPresets();
    loadDisplayState();

    loaded = true;
    return true;
}

void SmartDirStorage::ensureLoaded()
{
    if (!loaded)
        reload();
}

void SmartDirStorage::loadUserDefinitions()
{
    const QDir rulesDir(rulesDirPath());
    if (!rulesDir.exists())
        return;

    const QFileInfoList files = rulesDir.entryInfoList(
            { QStringLiteral("*.json") },
            QDir::Files | QDir::Readable,
            QDir::Name);

    QSet<QString> loadedIds;
    for (const QFileInfo &fileInfo : files) {
        if (fileInfo.isSymLink())
            continue;
        if (fileInfo.fileName().startsWith(QLatin1Char('.'))
            || fileInfo.fileName().endsWith(QLatin1String(".tmp"))) {
            continue;
        }

        const QString fileId = fileInfo.completeBaseName();
        if (fileId.isEmpty()) {
            issues.append({ fileInfo.absoluteFilePath(), SmartDirError::InvalidField,
                            QStringLiteral("empty file id") });
            continue;
        }

        QFile file(fileInfo.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly)) {
            issues.append({ fileInfo.absoluteFilePath(), SmartDirError::IoError,
                            QStringLiteral("cannot read file") });
            continue;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            issues.append({ fileInfo.absoluteFilePath(), SmartDirError::InvalidJson,
                            parseError.errorString() });
            continue;
        }

        SmartDirDefinition definition;
        QString detail;
        const SmartDirError error = SmartDirDefinition::fromJson(
                document.object(), SmartDirKind::User, &definition, &detail);
        if (error != SmartDirError::NoError) {
            issues.append({ fileInfo.absoluteFilePath(), error, detail });
            continue;
        }

        if (definition.id != fileId) {
            issues.append({ fileInfo.absoluteFilePath(), SmartDirError::IdMismatch,
                            definition.id });
            continue;
        }

        if (loadedIds.contains(definition.id)) {
            issues.append({ fileInfo.absoluteFilePath(), SmartDirError::DuplicateId,
                            definition.id });
            continue;
        }

        definition.sourceFile = fileInfo.absoluteFilePath();
        users.append(definition);
        loadedIds.insert(definition.id);
    }

    std::stable_sort(users.begin(), users.end(),
                     [](const SmartDirDefinition &lhs, const SmartDirDefinition &rhs) {
                         if (lhs.createdAt != rhs.createdAt)
                             return lhs.createdAt < rhs.createdAt;
                         return lhs.id < rhs.id;
                     });
}

void SmartDirStorage::loadPresets()
{
    SmartDirPresetProvider provider(storagePaths.presetOverrideDirs,
                                    storagePaths.presetDataDirs,
                                    storagePaths.homePath,
                                    storagePaths.imageBaseDirs,
                                    storagePaths.locationConfigPaths);
    presets = provider.load(&availability);
}

void SmartDirStorage::loadDisplayState()
{
    const QString path = displayStateFilePath();
    if (!QFileInfo::exists(path))
        return;

    const auto markCorrupt = [this, &path](const QString &reason) {
        fmWarning() << "Smart directory display state is invalid:" << reason;
        if (backupCorruptFile(path)) {
            fmWarning() << "Backed up corrupt display state file";
        } else {
            displayStateBackupFailed = true;
            fmWarning() << "Failed to back up corrupt display state file; writes are disabled";
        }
    };

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        markCorrupt(QStringLiteral("cannot read file"));
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        markCorrupt(parseError.errorString());
        return;
    }

    const QJsonObject object = document.object();
    int schemaVersion = 0;
    if (!readStrictInt(object.value(QStringLiteral("schemaVersion")), &schemaVersion)
        || schemaVersion != kSmartDirSchemaVersion) {
        markCorrupt(QStringLiteral("schemaVersion"));
        return;
    }

    QStringList pinned;
    QStringList hidden;
    if (object.contains(QStringLiteral("pinnedIds"))
        && !readStringArray(object.value(QStringLiteral("pinnedIds")), &pinned)) {
        markCorrupt(QStringLiteral("pinnedIds"));
        return;
    }
    if (object.contains(QStringLiteral("hiddenPresetIds"))
        && !readStringArray(object.value(QStringLiteral("hiddenPresetIds")), &hidden)) {
        markCorrupt(QStringLiteral("hiddenPresetIds"));
        return;
    }

    display.pinnedIds = cleanedPinnedIds(pinned, users);
    display.hiddenPresetIds = cleanedHiddenPresetIds(hidden, presets);
}

void SmartDirStorage::ensureExclusionsLoaded(const QString &id)
{
    if (loadedExclusions.contains(id))
        return;

    loadedExclusions.insert(id);

    const QString path = exclusionFilePath(id);
    if (!QFileInfo::exists(path)) {
        exclusionCache.insert(id, QStringList());
        return;
    }

    const auto markCorrupt = [this, &id, &path](const QString &reason) {
        fmWarning() << "Smart directory exclusions are invalid:" << id << reason;
        exclusionCache.insert(id, QStringList());
        if (!backupCorruptFile(path)) {
            exclusionBackupFailed.insert(id, true);
            fmWarning() << "Failed to back up corrupt exclusions file; writes are disabled:"
                        << id;
        }
    };

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        markCorrupt(QStringLiteral("cannot read file"));
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        markCorrupt(parseError.errorString());
        return;
    }

    const QJsonObject object = document.object();
    int schemaVersion = 0;
    if (!readStrictInt(object.value(QStringLiteral("schemaVersion")), &schemaVersion)
        || schemaVersion != kSmartDirSchemaVersion) {
        markCorrupt(QStringLiteral("schemaVersion"));
        return;
    }

    QStringList paths;
    if (!readStringArray(object.value(QStringLiteral("paths")), &paths)) {
        markCorrupt(QStringLiteral("paths"));
        return;
    }

    QStringList cleaned;
    for (const QString &excluded : paths) {
        if (excluded.size() > kMaxExclusionPathLength
            || !QDir::isAbsolutePath(excluded)) {
            continue;
        }
        if (!cleaned.contains(excluded))
            cleaned.append(excluded);
    }

    if (cleaned.size() != paths.size())
        fmWarning() << "Dropped invalid smart directory exclusion entries:" << id;

    // Do not truncate an existing file: lowering the DConfig limit must not
    // destroy stored exclusions. New additions are rejected in addExclusion().
    if (cleaned.size() > configValues().maxExclusionsPerDefinition)
        fmWarning() << "Smart directory exclusions exceed the configured limit:" << id;

    exclusionCache.insert(id, cleaned);
}

const QList<SmartDirDefinition> &SmartDirStorage::userDefinitions()
{
    ensureLoaded();
    return users;
}

const QList<SmartDirDefinition> &SmartDirStorage::presetDefinitions()
{
    ensureLoaded();
    return presets;
}

QList<SmartDirDefinition> SmartDirStorage::allDefinitions()
{
    ensureLoaded();
    QList<SmartDirDefinition> result = presets;
    result.append(users);
    return result;
}

const SmartDirDefinition *SmartDirStorage::definition(const QString &id)
{
    ensureLoaded();
    for (const SmartDirDefinition &definition : users) {
        if (definition.id == id)
            return &definition;
    }
    for (const SmartDirDefinition &definition : presets) {
        if (definition.id == id)
            return &definition;
    }
    return nullptr;
}

QString SmartDirStorage::definitionName(const QString &id)
{
    const SmartDirDefinition *definition = this->definition(id);
    if (!definition)
        return QString();

    if (definition->kind == SmartDirKind::Preset)
        return SmartDirPresetProvider::displayName(*definition);
    return definition->name;
}

QString SmartDirStorage::definitionDescription(const QString &id)
{
    const SmartDirDefinition *definition = this->definition(id);
    if (!definition)
        return QString();

    if (definition->kind == SmartDirKind::Preset)
        return SmartDirPresetProvider::displayDescription(*definition);
    return definition->description;
}

bool SmartDirStorage::containsDefinition(const QString &id)
{
    return definition(id) != nullptr;
}

int SmartDirStorage::userRuleFileCount()
{
    ensureLoaded();
    return countUserRuleFiles();
}

const QList<SmartDirLoadIssue> &SmartDirStorage::loadIssues()
{
    ensureLoaded();
    return issues;
}

const QHash<QString, SmartDirPresetAvailability> &SmartDirStorage::presetAvailability()
{
    ensureLoaded();
    return availability;
}

SmartDirError SmartDirStorage::saveDefinition(SmartDirDefinition definition,
                                              int expectedRevision, QString *detail)
{
    ensureLoaded();

    if (definition.kind != SmartDirKind::User) {
        if (detail)
            *detail = QStringLiteral("preset is read-only");
        return SmartDirError::PresetReadOnly;
    }

    definition.normalize();

    // validate() requires valid timestamps; storage owns these fields for both
    // new and edited rules. The final values are assigned below after the
    // revision check.
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (!definition.createdAt.isValid())
        definition.createdAt = now;
    definition.updatedAt = now;
    if (definition.revision < 1)
        definition.revision = 1;

    const SmartDirConfigValues config = configValues();
    SmartDirError error = definition.validate(false, config.maxDescriptionLength, detail);
    if (error != SmartDirError::NoError)
        return error;

    if (expectedRevision < 0) {
        if (detail)
            *detail = QStringLiteral("expectedRevision");
        return SmartDirError::InvalidField;
    }

    const QString path = ruleFilePath(definition.id);
    const QFileInfo fileInfo(path);
    const bool exists = fileInfo.exists();

    const SmartDirDefinition *oldDefinition = nullptr;
    for (const SmartDirDefinition &candidate : users) {
        if (candidate.id == definition.id) {
            oldDefinition = &candidate;
            break;
        }
    }

    if (expectedRevision == 0) {
        if (exists) {
            if (detail)
                *detail = QStringLiteral("id already exists");
            return SmartDirError::Conflict;
        }
        definition.revision = 1;
        definition.createdAt = now;
    } else {
        if (!exists) {
            if (detail)
                *detail = QStringLiteral("rule not found");
            return SmartDirError::NotFound;
        }

        if (!oldDefinition) {
            // The in-memory cache may be stale or the file may have been
            // repaired externally; read it once to preserve createdAt and
            // detect a revision conflict.
            QFile oldFile(path);
            if (!oldFile.open(QIODevice::ReadOnly)) {
                if (detail)
                    *detail = QStringLiteral("cannot read existing rule");
                return SmartDirError::Conflict;
            }
            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(oldFile.readAll(), &parseError);
            SmartDirDefinition parsed;
            if (parseError.error != QJsonParseError::NoError || !document.isObject()
                || SmartDirDefinition::fromJson(document.object(), SmartDirKind::User,
                                                &parsed, detail)
                        != SmartDirError::NoError) {
                if (detail && detail->isEmpty())
                    *detail = QStringLiteral("cannot parse existing rule");
                return SmartDirError::Conflict;
            }
            definition.createdAt = parsed.createdAt;
            if (parsed.id != definition.id || parsed.revision != expectedRevision) {
                if (detail)
                    *detail = QStringLiteral("revision conflict");
                return SmartDirError::Conflict;
            }
        } else {
            if (oldDefinition->revision != expectedRevision) {
                if (detail)
                    *detail = QStringLiteral("revision conflict");
                return SmartDirError::Conflict;
            }
            definition.createdAt = oldDefinition->createdAt;
        }

        definition.revision = expectedRevision + 1;
    }
    definition.updatedAt = now;

    if (expectedRevision == 0
        && countUserRuleFiles() >= config.maxUserDefinitions) {
        if (detail)
            *detail = QStringLiteral("user rule count limit");
        return SmartDirError::LimitReached;
    }

    const QByteArray newData = QJsonDocument(definition.toJson()).toJson(QJsonDocument::Indented);
    const qint64 oldSize = exists ? fileInfo.size() : 0;
    const qint64 currentTotal = totalUserRuleBytes();
    const qint64 newTotal = currentTotal - oldSize + newData.size();
    // Allow edits that do not increase the total when the DConfig limit was
    // lowered below the existing data; otherwise reject the write.
    if (newTotal > config.maxTotalRuleBytes && newTotal > currentTotal) {
        if (detail)
            *detail = QStringLiteral("user rule total bytes limit");
        return SmartDirError::LimitReached;
    }

    error = SmartDirError::NoError;
    ensureDir(storagePaths.dataRoot);
    ensureDir(rulesDirPath());
    if (!saveJsonFile(path, definition.toJson(), &error, detail))
        return error;

    updateUserCache(definition);
    return SmartDirError::NoError;
}

SmartDirError SmartDirStorage::deleteDefinition(const QString &id, QString *detail)
{
    ensureLoaded();

    const SmartDirDefinition *definition = this->definition(id);
    if (!definition) {
        // A corrupt rule has no in-memory definition but still appears as a
        // "cannot load" card; allow deleting it by its safe file id.
        if (SmartDirDefinition::isSafeId(id, SmartDirKind::User)
            && QFileInfo::exists(ruleFilePath(id))) {
            return deleteRuleFile(ruleFilePath(id), detail);
        }
        if (detail)
            *detail = QStringLiteral("rule not found");
        return SmartDirError::NotFound;
    }
    if (definition->kind != SmartDirKind::User) {
        if (detail)
            *detail = QStringLiteral("preset is read-only");
        return SmartDirError::PresetReadOnly;
    }

    if (!QFile::remove(ruleFilePath(id))) {
        if (detail)
            *detail = QStringLiteral("cannot remove rule file");
        return SmartDirError::IoError;
    }

    const QString exclusionPath = exclusionFilePath(id);
    if (QFileInfo::exists(exclusionPath) && !QFile::remove(exclusionPath))
        fmWarning() << "Failed to remove smart directory exclusions file:" << id;

    removeUserCache(id);
    exclusionCache.remove(id);
    loadedExclusions.remove(id);
    exclusionBackupFailed.remove(id);

    SmartDirDisplayState nextDisplay = display;
    if (nextDisplay.pinnedIds.removeAll(id) > 0) {
        QString ignored;
        const SmartDirError error = persistDisplayState(nextDisplay, &ignored);
        // The rule file is already gone, so keep the in-memory view consistent
        // even if the best-effort display-state write fails; a later load will
        // clean the stale pinned id.
        display = nextDisplay;
        if (error != SmartDirError::NoError)
            fmWarning() << "Failed to remove deleted smart directory from pinned list:" << id;
    }

    return SmartDirError::NoError;
}

SmartDirError SmartDirStorage::deleteRuleFile(const QString &filePath, QString *detail)
{
    ensureLoaded();

    const QFileInfo info(filePath);
    const QDir rulesDir(rulesDirPath());
    if (!info.exists() || info.isDir() || !rulesDir.exists()) {
        if (detail)
            *detail = QStringLiteral("rule file not found");
        return SmartDirError::NotFound;
    }

    const QString rulesAbsolute = QFileInfo(rulesDir.absolutePath()).absoluteFilePath();
    const QString fileDirectory = QFileInfo(info.absolutePath()).absoluteFilePath();
    if (fileDirectory != rulesAbsolute || !info.fileName().endsWith(QLatin1String(".json"))) {
        if (detail)
            *detail = QStringLiteral("invalid rule file path");
        return SmartDirError::InvalidField;
    }

    const QString id = info.completeBaseName();
    const QString absolutePath = info.absoluteFilePath();

    if (!QFile::remove(absolutePath)) {
        if (detail)
            *detail = QStringLiteral("cannot remove rule file");
        return SmartDirError::IoError;
    }

    for (int index = issues.size() - 1; index >= 0; --index) {
        if (issues.at(index).sourceFile == absolutePath)
            issues.removeAt(index);
    }

    const bool safeId = SmartDirDefinition::isSafeId(id, SmartDirKind::User);
    if (safeId) {
        const QString exclusionPath = exclusionFilePath(id);
        if (QFileInfo::exists(exclusionPath) && !QFile::remove(exclusionPath))
            fmWarning() << "Failed to remove smart directory exclusions file:" << id;

        removeUserCache(id);
        exclusionCache.remove(id);
        loadedExclusions.remove(id);
        exclusionBackupFailed.remove(id);

        SmartDirDisplayState nextDisplay = display;
        if (nextDisplay.pinnedIds.removeAll(id) > 0) {
            QString ignored;
            const SmartDirError error = persistDisplayState(nextDisplay, &ignored);
            display = nextDisplay;
            if (error != SmartDirError::NoError)
                fmWarning() << "Failed to remove deleted smart directory from pinned list:" << id;
        }
    }

    return SmartDirError::NoError;
}

const SmartDirDisplayState &SmartDirStorage::displayState()
{
    ensureLoaded();
    return display;
}

SmartDirError SmartDirStorage::setPinned(const QString &id, bool pinned, QString *detail)
{
    ensureLoaded();

    if (displayStateBackupFailed) {
        if (detail)
            *detail = QStringLiteral("display state backup failed");
        return SmartDirError::BackupFailed;
    }

    SmartDirDisplayState next = display;
    if (pinned) {
        const SmartDirDefinition *definition = this->definition(id);
        if (!definition) {
            if (detail)
                *detail = QStringLiteral("rule not found");
            return SmartDirError::NotFound;
        }
        if (definition->kind != SmartDirKind::User) {
            if (detail)
                *detail = QStringLiteral("only user rules can be pinned");
            return SmartDirError::InvalidField;
        }
        if (next.pinnedIds.contains(id))
            return SmartDirError::NoError;
        next.pinnedIds.append(id);
    } else {
        if (next.pinnedIds.removeAll(id) == 0)
            return SmartDirError::NoError;
    }

    const SmartDirError error = persistDisplayState(next, detail);
    if (error == SmartDirError::NoError)
        display = next;
    return error;
}

SmartDirError SmartDirStorage::setPresetHidden(const QString &id, bool hidden, QString *detail)
{
    ensureLoaded();

    if (displayStateBackupFailed) {
        if (detail)
            *detail = QStringLiteral("display state backup failed");
        return SmartDirError::BackupFailed;
    }

    SmartDirDisplayState next = display;
    if (hidden) {
        const SmartDirDefinition *definition = this->definition(id);
        if (!definition) {
            if (detail)
                *detail = QStringLiteral("preset not found");
            return SmartDirError::NotFound;
        }
        if (definition->kind != SmartDirKind::Preset) {
            if (detail)
                *detail = QStringLiteral("only presets can be hidden");
            return SmartDirError::InvalidField;
        }
        if (next.hiddenPresetIds.contains(id))
            return SmartDirError::NoError;
        next.hiddenPresetIds.append(id);
    } else {
        if (next.hiddenPresetIds.removeAll(id) == 0)
            return SmartDirError::NoError;
    }

    const SmartDirError error = persistDisplayState(next, detail);
    if (error == SmartDirError::NoError)
        display = next;
    return error;
}

SmartDirError SmartDirStorage::restoreAllPresets(QString *detail)
{
    ensureLoaded();

    if (displayStateBackupFailed) {
        if (detail)
            *detail = QStringLiteral("display state backup failed");
        return SmartDirError::BackupFailed;
    }

    if (display.hiddenPresetIds.isEmpty())
        return SmartDirError::NoError;

    SmartDirDisplayState next = display;
    next.hiddenPresetIds.clear();

    const SmartDirError error = persistDisplayState(next, detail);
    if (error == SmartDirError::NoError)
        display = next;
    return error;
}

const QStringList &SmartDirStorage::exclusions(const QString &id)
{
    ensureLoaded();

    const SmartDirDefinition *definition = this->definition(id);
    if (!definition || definition->kind != SmartDirKind::User) {
        static const QStringList empty;
        return empty;
    }

    ensureExclusionsLoaded(id);
    return exclusionCache[id];
}

SmartDirError SmartDirStorage::addExclusion(const QString &id, const QString &path,
                                            QString *detail)
{
    ensureLoaded();

    const SmartDirDefinition *definition = this->definition(id);
    if (!definition) {
        if (detail)
            *detail = QStringLiteral("rule not found");
        return SmartDirError::NotFound;
    }
    if (definition->kind != SmartDirKind::User) {
        if (detail)
            *detail = QStringLiteral("preset is read-only");
        return SmartDirError::PresetReadOnly;
    }

    if (path.size() > kMaxExclusionPathLength || !QDir::isAbsolutePath(path)) {
        if (detail)
            *detail = QStringLiteral("invalid exclusion path");
        return SmartDirError::InvalidField;
    }

    ensureExclusionsLoaded(id);
    if (exclusionBackupFailed.value(id, false)) {
        if (detail)
            *detail = QStringLiteral("exclusions backup failed");
        return SmartDirError::BackupFailed;
    }

    QStringList next = exclusionCache.value(id);
    if (next.contains(path))
        return SmartDirError::NoError;

    if (next.size() >= configValues().maxExclusionsPerDefinition) {
        if (detail)
            *detail = QStringLiteral("exclusions limit");
        return SmartDirError::LimitReached;
    }

    next.append(path);
    const SmartDirError error = persistExclusions(id, next, detail);
    if (error == SmartDirError::NoError)
        exclusionCache.insert(id, next);
    return error;
}

SmartDirError SmartDirStorage::removeExclusion(const QString &id, const QString &path,
                                               QString *detail)
{
    ensureLoaded();

    const SmartDirDefinition *definition = this->definition(id);
    if (!definition) {
        if (detail)
            *detail = QStringLiteral("rule not found");
        return SmartDirError::NotFound;
    }
    if (definition->kind != SmartDirKind::User) {
        if (detail)
            *detail = QStringLiteral("preset is read-only");
        return SmartDirError::PresetReadOnly;
    }

    ensureExclusionsLoaded(id);

    if (exclusionBackupFailed.value(id, false)) {
        if (detail)
            *detail = QStringLiteral("exclusions backup failed");
        return SmartDirError::BackupFailed;
    }

    QStringList next = exclusionCache.value(id);
    if (next.removeAll(path) == 0)
        return SmartDirError::NoError;

    const SmartDirError error = persistExclusions(id, next, detail);
    if (error == SmartDirError::NoError)
        exclusionCache.insert(id, next);
    return error;
}

bool SmartDirStorage::ensureDir(const QString &path) const
{
    const QFileInfo info(path);
    if (info.exists())
        return info.isDir();

    if (!QDir().mkpath(path))
        return false;

    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                        | QFileDevice::ExeOwner);
    return true;
}

bool SmartDirStorage::saveJsonFile(const QString &path, const QJsonObject &object,
                                   SmartDirError *error, QString *detail) const
{
    if (!ensureDir(QFileInfo(path).absolutePath())) {
        *error = SmartDirError::IoError;
        if (detail)
            *detail = QStringLiteral("cannot create directory");
        return false;
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        *error = SmartDirError::IoError;
        if (detail)
            *detail = file.errorString();
        return false;
    }

    const QByteArray data = QJsonDocument(object).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size()) {
        *error = SmartDirError::IoError;
        if (detail)
            *detail = file.errorString();
        file.cancelWriting();
        return false;
    }

    if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        fmWarning() << "Failed to set smart directory file permissions:" << QFileInfo(path).fileName();

    if (!file.commit()) {
        *error = SmartDirError::IoError;
        if (detail)
            *detail = file.errorString();
        return false;
    }

    return true;
}

bool SmartDirStorage::backupCorruptFile(const QString &path) const
{
    QString backupPath = path + QStringLiteral(".corrupt-") + timestampForBackup();
    int suffix = 1;
    while (QFileInfo::exists(backupPath)) {
        backupPath = path + QStringLiteral(".corrupt-") + timestampForBackup()
                + QLatin1Char('-') + QString::number(suffix++);
    }

    if (!QFile::rename(path, backupPath)) {
        fmWarning() << "Failed to back up corrupt smart directory file:"
                    << QFileInfo(path).fileName();
        return false;
    }

    return true;
}

SmartDirError SmartDirStorage::persistDisplayState(const SmartDirDisplayState &state,
                                                   QString *detail) const
{
    if (displayStateBackupFailed) {
        if (detail)
            *detail = QStringLiteral("display state backup failed");
        return SmartDirError::BackupFailed;
    }

    QJsonArray pinned;
    for (const QString &id : state.pinnedIds)
        pinned.append(id);

    QJsonArray hidden;
    for (const QString &id : state.hiddenPresetIds)
        hidden.append(id);

    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), kSmartDirSchemaVersion);
    object.insert(QStringLiteral("pinnedIds"), pinned);
    object.insert(QStringLiteral("hiddenPresetIds"), hidden);

    ensureDir(storagePaths.configRoot);
    SmartDirError error = SmartDirError::NoError;
    if (!saveJsonFile(displayStateFilePath(), object, &error, detail))
        return error;
    return SmartDirError::NoError;
}

SmartDirError SmartDirStorage::persistExclusions(const QString &id, const QStringList &paths,
                                                 QString *detail) const
{
    if (exclusionBackupFailed.value(id, false)) {
        if (detail)
            *detail = QStringLiteral("exclusions backup failed");
        return SmartDirError::BackupFailed;
    }

    QJsonArray array;
    for (const QString &path : paths)
        array.append(path);

    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), kSmartDirSchemaVersion);
    object.insert(QStringLiteral("paths"), array);

    ensureDir(storagePaths.dataRoot);
    ensureDir(exclusionsDirPath());
    SmartDirError error = SmartDirError::NoError;
    if (!saveJsonFile(exclusionFilePath(id), object, &error, detail))
        return error;
    return SmartDirError::NoError;
}

int SmartDirStorage::countUserRuleFiles() const
{
    const QDir dir(rulesDirPath());
    if (!dir.exists())
        return 0;

    const QFileInfoList files = dir.entryInfoList(
            { QStringLiteral("*.json") }, QDir::Files, QDir::Name);
    int count = 0;
    for (const QFileInfo &fileInfo : files) {
        if (fileInfo.isSymLink())
            continue;
        if (fileInfo.fileName().startsWith(QLatin1Char('.'))
            || fileInfo.fileName().endsWith(QLatin1String(".tmp"))) {
            continue;
        }
        ++count;
    }
    return count;
}

qint64 SmartDirStorage::totalUserRuleBytes() const
{
    const QDir dir(rulesDirPath());
    if (!dir.exists())
        return 0;

    const QFileInfoList files = dir.entryInfoList(
            { QStringLiteral("*.json") }, QDir::Files, QDir::Name);
    qint64 total = 0;
    for (const QFileInfo &fileInfo : files) {
        if (fileInfo.isSymLink())
            continue;
        if (fileInfo.fileName().startsWith(QLatin1Char('.'))
            || fileInfo.fileName().endsWith(QLatin1String(".tmp"))) {
            continue;
        }
        total += fileInfo.size();
    }
    return total;
}

void SmartDirStorage::updateUserCache(const SmartDirDefinition &definition)
{
    removeUserCache(definition.id);
    users.append(definition);
    std::stable_sort(users.begin(), users.end(),
                     [](const SmartDirDefinition &lhs, const SmartDirDefinition &rhs) {
                         if (lhs.createdAt != rhs.createdAt)
                             return lhs.createdAt < rhs.createdAt;
                         return lhs.id < rhs.id;
                     });
}

void SmartDirStorage::removeUserCache(const QString &id)
{
    for (int index = 0; index < users.size(); ++index) {
        if (users.at(index).id == id) {
            users.removeAt(index);
            return;
        }
    }
}

QStringList SmartDirStorage::cleanedPinnedIds(const QStringList &ids,
                                              const QList<SmartDirDefinition> &users)
{
    QSet<QString> valid;
    for (const SmartDirDefinition &definition : users)
        valid.insert(definition.id);

    QStringList result;
    for (const QString &id : ids) {
        if (valid.contains(id) && !result.contains(id))
            result.append(id);
    }
    return result;
}

QStringList SmartDirStorage::cleanedHiddenPresetIds(const QStringList &ids,
                                                    const QList<SmartDirDefinition> &presets)
{
    QSet<QString> valid;
    for (const SmartDirDefinition &definition : presets)
        valid.insert(definition.id);

    QStringList result;
    for (const QString &id : ids) {
        if (valid.contains(id) && !result.contains(id))
            result.append(id);
    }
    return result;
}
