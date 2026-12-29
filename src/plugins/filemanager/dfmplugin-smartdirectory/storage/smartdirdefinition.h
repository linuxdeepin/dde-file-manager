// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRDEFINITION_H
#define SMARTDIRDEFINITION_H

#include "dfmplugin_smartdirectory_global.h"

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <optional>

DPSMARTDIR_BEGIN_NAMESPACE

// Internal error codes. User-visible copy is intentionally not stored here:
// UI layers map these codes to approved product copy (guide section 5.2).
enum class SmartDirError {
    NoError = 0,
    IoError,
    InvalidJson,
    UnsupportedVersion,
    LegacyFormat,
    KindMismatch,
    IdMismatch,
    DuplicateId,
    UnknownField,
    InvalidField,
    LimitReached,
    NotFound,
    Conflict,
    PresetReadOnly,
    BackupFailed
};

enum class SmartDirKind {
    User,
    Preset
};

enum class SmartDirTimeField {
    Created,
    Modified,
    Accessed,
    BirthOrModify
};

enum class SmartDirTimeSemantic {
    Calendar,
    Relative,
    Fixed
};

enum class SmartDirCalendar {
    Today,
    Yesterday,
    DayBeforeYesterday,
    ThisWeek,
    LastWeek,
    ThisMonth,
    LastMonth,
    ThisYear,
    LastYear
};

enum class SmartDirEntryKind {
    Any,
    FilesOnly,
    DirectoriesOnly
};

enum class SmartDirRootSpec {
    None,
    Home,
    ImageLocations,
    ChatReceive
};

inline constexpr int kSmartDirSchemaVersion { 1 };
inline constexpr int kMaxSmartDirRoots { 32 };
inline constexpr int kMaxSmartDirKeywords { 64 };
inline constexpr int kMaxSmartDirExtensions { 128 };
inline constexpr int kMaxSmartDirNameLength { 64 };
inline constexpr int kMaxRelativeDays { 3650 };
inline constexpr int kDefaultPresetOrder { 1000 };

struct SmartDirRoot
{
    QUrl url;
    bool recursive { true };
};

struct SmartDirSize
{
    std::optional<qint64> min;
    std::optional<qint64> max;
    bool minInclusive { true };
    bool maxInclusive { true };

    bool isUnbounded() const
    {
        return !min.has_value() && !max.has_value();
    }
};

struct SmartDirTimeCondition
{
    SmartDirTimeField field { SmartDirTimeField::Modified };
    SmartDirTimeSemantic semantic { SmartDirTimeSemantic::Calendar };
    SmartDirCalendar calendar { SmartDirCalendar::Today };
    int durationValue { 0 };
    QDateTime start;
    QDateTime end;
    bool includeLower { true };
    bool includeUpper { true };
};

struct SmartDirDefinition
{
    int schemaVersion { kSmartDirSchemaVersion };
    SmartDirKind kind { SmartDirKind::User };
    QString id;
    QString name;
    QString description;
    bool nameFollowsDescription { true };
    int revision { 1 };
    QDateTime createdAt;
    QDateTime updatedAt;

    QList<SmartDirRoot> roots;
    SmartDirRootSpec rootSpec { SmartDirRootSpec::None };
    QStringList targets;
    QStringList keywords;
    QStringList fileTypes;
    QStringList extensions;
    // Search-advanced-filter MIME categories (translation-independent ids).
    // Implicit rule data: never shown in the editor or rule bar.
    QStringList mimeCategories;
    SmartDirEntryKind entryKind { SmartDirEntryKind::Any };
    bool hiddenOnly { false };
    bool includeHidden { false };
    QStringList excludeNamePatterns;
    SmartDirSize size;
    QList<SmartDirTimeCondition> timeConditions;
    QStringList excludePaths;
    int order { kDefaultPresetOrder };

    // Runtime-only origin, never serialized.
    QString sourceFile;

    SmartDirError validate(bool forPreset, int maxDescriptionLength,
                           QString *detail = nullptr) const;
    void normalize();
    SmartDirEntryKind effectiveEntryKind() const;

    QJsonObject toJson() const;
    static SmartDirError fromJson(const QJsonObject &object, SmartDirKind expectedKind,
                                  SmartDirDefinition *definition,
                                  QString *detail = nullptr);

    static QString errorString(SmartDirError error);
    static QStringList knownFileTypes();
    static bool isKnownFileType(const QString &type);
    static bool isSafeId(const QString &id, SmartDirKind kind);
    static bool isLocalAbsoluteUrl(const QUrl &url);
};

struct SmartDirLoadIssue
{
    QString sourceFile;
    SmartDirError error { SmartDirError::NoError };
    QString detail;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRDEFINITION_H
