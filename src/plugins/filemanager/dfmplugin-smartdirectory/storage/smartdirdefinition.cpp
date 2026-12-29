// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirdefinition.h"

#include <dfm-base/mimetype/mimetypedisplaymanager.h>
#include <dfm-base/utils/protocolutils.h>

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <limits>

DPSMARTDIR_USE_NAMESPACE

namespace {

const QSet<QString> &knownTopLevelKeys()
{
    static const QSet<QString> keys {
        QStringLiteral("schemaVersion"),
        QStringLiteral("kind"),
        QStringLiteral("id"),
        QStringLiteral("name"),
        QStringLiteral("description"),
        QStringLiteral("nameFollowsDescription"),
        QStringLiteral("revision"),
        QStringLiteral("createdAt"),
        QStringLiteral("updatedAt"),
        QStringLiteral("roots"),
        QStringLiteral("rootSpec"),
        QStringLiteral("targets"),
        QStringLiteral("keywords"),
        QStringLiteral("fileTypes"),
        QStringLiteral("extensions"),
        QStringLiteral("mimeCategories"),
        QStringLiteral("entryKind"),
        QStringLiteral("hiddenOnly"),
        QStringLiteral("includeHidden"),
        QStringLiteral("excludeNamePatterns"),
        QStringLiteral("size"),
        QStringLiteral("timeConditions"),
        QStringLiteral("excludePaths"),
        QStringLiteral("order")
    };
    return keys;
}

bool checkObjectKeys(const QJsonObject &object, const QSet<QString> &allowed,
                     SmartDirError *error, QString *detail)
{
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        if (!allowed.contains(it.key())) {
            *error = SmartDirError::UnknownField;
            *detail = QStringLiteral("unknown field: %1").arg(it.key());
            return false;
        }
    }
    return true;
}

bool readString(const QJsonValue &value, QString *out)
{
    if (!value.isString())
        return false;
    *out = value.toString();
    return true;
}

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

bool readBool(const QJsonValue &value, bool *out)
{
    if (!value.isBool())
        return false;
    *out = value.toBool();
    return true;
}

bool readInt(const QJsonValue &value, int *out)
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

bool readInt64(const QJsonValue &value, qint64 *out)
{
    if (!value.isDouble())
        return false;

    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number)
        return false;
    if (number < static_cast<double>(std::numeric_limits<qint64>::min())
        || number > static_cast<double>(std::numeric_limits<qint64>::max()))
        return false;

    *out = static_cast<qint64>(number);
    return true;
}

bool readDateTime(const QJsonValue &value, QDateTime *out)
{
    if (!value.isString())
        return false;

    const QString text = value.toString();
    QDateTime dateTime = QDateTime::fromString(text, Qt::ISODateWithMs);
    if (!dateTime.isValid())
        dateTime = QDateTime::fromString(text, Qt::ISODate);
    if (!dateTime.isValid())
        return false;

    // The schema requires ISO 8601 with an explicit timezone. Strings without
    // an offset are parsed as local time and are ambiguous across DST/zone
    // changes, so reject them instead of guessing.
    if (dateTime.timeSpec() == Qt::LocalTime)
        return false;

    *out = dateTime;
    return true;
}

QString dateTimeToString(const QDateTime &dateTime)
{
    return dateTime.toUTC().toString(Qt::ISODateWithMs);
}

QString kindToString(SmartDirKind kind)
{
    return kind == SmartDirKind::Preset ? QStringLiteral("preset") : QStringLiteral("user");
}

bool kindFromString(const QString &text, SmartDirKind *out)
{
    if (text == QLatin1String("user")) {
        *out = SmartDirKind::User;
        return true;
    }
    if (text == QLatin1String("preset")) {
        *out = SmartDirKind::Preset;
        return true;
    }
    return false;
}

QString timeFieldToString(SmartDirTimeField field)
{
    switch (field) {
    case SmartDirTimeField::Created:
        return QStringLiteral("created");
    case SmartDirTimeField::Modified:
        return QStringLiteral("modified");
    case SmartDirTimeField::Accessed:
        return QStringLiteral("accessed");
    case SmartDirTimeField::BirthOrModify:
        return QStringLiteral("birthOrModify");
    }
    return QStringLiteral("modified");
}

bool timeFieldFromString(const QString &text, SmartDirTimeField *out)
{
    static const QHash<QString, SmartDirTimeField> map {
        { QStringLiteral("created"), SmartDirTimeField::Created },
        { QStringLiteral("modified"), SmartDirTimeField::Modified },
        { QStringLiteral("accessed"), SmartDirTimeField::Accessed },
        { QStringLiteral("birthOrModify"), SmartDirTimeField::BirthOrModify }
    };
    const auto it = map.constFind(text);
    if (it == map.constEnd())
        return false;
    *out = it.value();
    return true;
}

QString entryKindToString(SmartDirEntryKind kind)
{
    switch (kind) {
    case SmartDirEntryKind::Any:
        return QStringLiteral("any");
    case SmartDirEntryKind::FilesOnly:
        return QStringLiteral("filesOnly");
    case SmartDirEntryKind::DirectoriesOnly:
        return QStringLiteral("directoriesOnly");
    }
    return QStringLiteral("filesOnly");
}

bool entryKindFromString(const QString &text, SmartDirEntryKind *out)
{
    static const QHash<QString, SmartDirEntryKind> map {
        { QStringLiteral("any"), SmartDirEntryKind::Any },
        { QStringLiteral("filesOnly"), SmartDirEntryKind::FilesOnly },
        { QStringLiteral("directoriesOnly"), SmartDirEntryKind::DirectoriesOnly }
    };
    const auto it = map.constFind(text);
    if (it == map.constEnd())
        return false;
    *out = it.value();
    return true;
}

QString timeSemanticToString(SmartDirTimeSemantic semantic)
{
    switch (semantic) {
    case SmartDirTimeSemantic::Calendar:
        return QStringLiteral("calendar");
    case SmartDirTimeSemantic::Relative:
        return QStringLiteral("relative");
    case SmartDirTimeSemantic::Fixed:
        return QStringLiteral("fixed");
    }
    return QString();
}

bool timeSemanticFromString(const QString &text, SmartDirTimeSemantic *out)
{
    if (text == QLatin1String("calendar")) {
        *out = SmartDirTimeSemantic::Calendar;
        return true;
    }
    if (text == QLatin1String("relative")) {
        *out = SmartDirTimeSemantic::Relative;
        return true;
    }
    if (text == QLatin1String("fixed")) {
        *out = SmartDirTimeSemantic::Fixed;
        return true;
    }
    return false;
}

QString calendarToString(SmartDirCalendar calendar)
{
    switch (calendar) {
    case SmartDirCalendar::Today:
        return QStringLiteral("today");
    case SmartDirCalendar::Yesterday:
        return QStringLiteral("yesterday");
    case SmartDirCalendar::DayBeforeYesterday:
        return QStringLiteral("dayBeforeYesterday");
    case SmartDirCalendar::ThisWeek:
        return QStringLiteral("thisWeek");
    case SmartDirCalendar::LastWeek:
        return QStringLiteral("lastWeek");
    case SmartDirCalendar::ThisMonth:
        return QStringLiteral("thisMonth");
    case SmartDirCalendar::LastMonth:
        return QStringLiteral("lastMonth");
    case SmartDirCalendar::ThisYear:
        return QStringLiteral("thisYear");
    case SmartDirCalendar::LastYear:
        return QStringLiteral("lastYear");
    }
    return QString();
}

bool calendarFromString(const QString &text, SmartDirCalendar *out)
{
    static const QHash<QString, SmartDirCalendar> map {
        { QStringLiteral("today"), SmartDirCalendar::Today },
        { QStringLiteral("yesterday"), SmartDirCalendar::Yesterday },
        { QStringLiteral("dayBeforeYesterday"), SmartDirCalendar::DayBeforeYesterday },
        { QStringLiteral("thisWeek"), SmartDirCalendar::ThisWeek },
        { QStringLiteral("lastWeek"), SmartDirCalendar::LastWeek },
        { QStringLiteral("thisMonth"), SmartDirCalendar::ThisMonth },
        { QStringLiteral("lastMonth"), SmartDirCalendar::LastMonth },
        { QStringLiteral("thisYear"), SmartDirCalendar::ThisYear },
        { QStringLiteral("lastYear"), SmartDirCalendar::LastYear }
    };
    const auto it = map.constFind(text);
    if (it == map.constEnd())
        return false;
    *out = it.value();
    return true;
}

QString rootSpecToString(SmartDirRootSpec spec)
{
    switch (spec) {
    case SmartDirRootSpec::None:
        return QString();
    case SmartDirRootSpec::Home:
        return QStringLiteral("home");
    case SmartDirRootSpec::ImageLocations:
        return QStringLiteral("imageLocations");
    case SmartDirRootSpec::ChatReceive:
        return QStringLiteral("chatReceive");
    }
    return QString();
}

bool rootSpecFromString(const QString &text, SmartDirRootSpec *out)
{
    if (text == QLatin1String("home")) {
        *out = SmartDirRootSpec::Home;
        return true;
    }
    if (text == QLatin1String("imageLocations")) {
        *out = SmartDirRootSpec::ImageLocations;
        return true;
    }
    if (text == QLatin1String("chatReceive")) {
        *out = SmartDirRootSpec::ChatReceive;
        return true;
    }
    return false;
}

int targetRank(const QString &target)
{
    if (target == QLatin1String("fileName"))
        return 0;
    if (target == QLatin1String("content"))
        return 1;
    if (target == QLatin1String("ocr"))
        return 2;
    return 3;
}

bool isKnownTarget(const QString &target)
{
    return targetRank(target) < 3;
}

int timeFieldRank(SmartDirTimeField field)
{
    switch (field) {
    case SmartDirTimeField::Modified:
        return 0;
    case SmartDirTimeField::Created:
        return 1;
    case SmartDirTimeField::Accessed:
        return 2;
    case SmartDirTimeField::BirthOrModify:
        return 3;
    }
    return 3;
}

QString normalizedLocalUrl(const QUrl &url)
{
    const QString path = QDir::cleanPath(url.toLocalFile());
    return QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded);
}

SmartDirError parseRoots(const QJsonValue &value, QList<SmartDirRoot> *roots, QString *detail)
{
    if (!value.isArray()) {
        *detail = QStringLiteral("roots must be an array");
        return SmartDirError::InvalidField;
    }

    static const QSet<QString> allowedKeys {
        QStringLiteral("url"), QStringLiteral("recursive")
    };

    QList<SmartDirRoot> parsed;
    const QJsonArray array = value.toArray();
    for (const QJsonValue &item : array) {
        if (!item.isObject()) {
            *detail = QStringLiteral("roots[] must be an object");
            return SmartDirError::InvalidField;
        }

        const QJsonObject object = item.toObject();
        SmartDirError error = SmartDirError::NoError;
        if (!checkObjectKeys(object, allowedKeys, &error, detail))
            return error;

        QString urlText;
        if (!readString(object.value(QStringLiteral("url")), &urlText)) {
            *detail = QStringLiteral("roots[].url must be a string");
            return SmartDirError::InvalidField;
        }

        SmartDirRoot root;
        root.url = QUrl(urlText);
        if (object.contains(QStringLiteral("recursive"))
            && !readBool(object.value(QStringLiteral("recursive")), &root.recursive)) {
            *detail = QStringLiteral("roots[].recursive must be a bool");
            return SmartDirError::InvalidField;
        }

        parsed.append(root);
    }

    *roots = parsed;
    return SmartDirError::NoError;
}

SmartDirError parseSize(const QJsonValue &value, SmartDirSize *size, QString *detail)
{
    if (!value.isObject()) {
        *detail = QStringLiteral("size must be an object");
        return SmartDirError::InvalidField;
    }

    static const QSet<QString> allowedKeys {
        QStringLiteral("min"), QStringLiteral("max"),
        QStringLiteral("minInclusive"), QStringLiteral("maxInclusive")
    };

    SmartDirError error = SmartDirError::NoError;
    if (!checkObjectKeys(value.toObject(), allowedKeys, &error, detail))
        return error;

    const QJsonObject object = value.toObject();
    SmartDirSize parsed;

    const QJsonValue minValue = object.value(QStringLiteral("min"));
    if (minValue.isDouble()) {
        qint64 min = 0;
        if (!readInt64(minValue, &min)) {
            *detail = QStringLiteral("size.min must be an integer");
            return SmartDirError::InvalidField;
        }
        parsed.min = min;
    } else if (!minValue.isUndefined() && !minValue.isNull()) {
        *detail = QStringLiteral("size.min must be a number or null");
        return SmartDirError::InvalidField;
    }

    const QJsonValue maxValue = object.value(QStringLiteral("max"));
    if (maxValue.isDouble()) {
        qint64 max = 0;
        if (!readInt64(maxValue, &max)) {
            *detail = QStringLiteral("size.max must be an integer");
            return SmartDirError::InvalidField;
        }
        parsed.max = max;
    } else if (!maxValue.isUndefined() && !maxValue.isNull()) {
        *detail = QStringLiteral("size.max must be a number or null");
        return SmartDirError::InvalidField;
    }

    if (object.contains(QStringLiteral("minInclusive"))
        && !readBool(object.value(QStringLiteral("minInclusive")), &parsed.minInclusive)) {
        *detail = QStringLiteral("size.minInclusive must be a bool");
        return SmartDirError::InvalidField;
    }

    if (object.contains(QStringLiteral("maxInclusive"))
        && !readBool(object.value(QStringLiteral("maxInclusive")), &parsed.maxInclusive)) {
        *detail = QStringLiteral("size.maxInclusive must be a bool");
        return SmartDirError::InvalidField;
    }

    *size = parsed;
    return SmartDirError::NoError;
}

SmartDirError parseTimeCondition(const QJsonObject &object, SmartDirTimeCondition *condition,
                                 QString *detail)
{
    static const QSet<QString> allKeys {
        QStringLiteral("field"), QStringLiteral("semantic"), QStringLiteral("preset"),
        QStringLiteral("duration"), QStringLiteral("start"), QStringLiteral("end"),
        QStringLiteral("includeLower"), QStringLiteral("includeUpper")
    };

    SmartDirError error = SmartDirError::NoError;
    if (!checkObjectKeys(object, allKeys, &error, detail))
        return error;

    SmartDirTimeCondition parsed;

    QString fieldText;
    if (!readString(object.value(QStringLiteral("field")), &fieldText)
        || !timeFieldFromString(fieldText, &parsed.field)) {
        *detail = QStringLiteral("timeConditions[].field is invalid");
        return SmartDirError::InvalidField;
    }

    QString semanticText;
    if (!readString(object.value(QStringLiteral("semantic")), &semanticText)
        || !timeSemanticFromString(semanticText, &parsed.semantic)) {
        *detail = QStringLiteral("timeConditions[].semantic is invalid");
        return SmartDirError::InvalidField;
    }

    switch (parsed.semantic) {
    case SmartDirTimeSemantic::Calendar: {
        for (const QString &key : { QStringLiteral("duration"), QStringLiteral("start"),
                                    QStringLiteral("end"), QStringLiteral("includeLower"),
                                    QStringLiteral("includeUpper") }) {
            if (object.contains(key)) {
                *detail = QStringLiteral("timeConditions[].%1 is not allowed for calendar").arg(key);
                return SmartDirError::InvalidField;
            }
        }
        QString presetText;
        if (!readString(object.value(QStringLiteral("preset")), &presetText)
            || !calendarFromString(presetText, &parsed.calendar)) {
            *detail = QStringLiteral("timeConditions[].preset is invalid");
            return SmartDirError::InvalidField;
        }
        break;
    }
    case SmartDirTimeSemantic::Relative: {
        for (const QString &key : { QStringLiteral("preset"), QStringLiteral("start"),
                                    QStringLiteral("end"), QStringLiteral("includeLower"),
                                    QStringLiteral("includeUpper") }) {
            if (object.contains(key)) {
                *detail = QStringLiteral("timeConditions[].%1 is not allowed for relative").arg(key);
                return SmartDirError::InvalidField;
            }
        }

        const QJsonValue durationValue = object.value(QStringLiteral("duration"));
        if (!durationValue.isObject()) {
            *detail = QStringLiteral("timeConditions[].duration is required");
            return SmartDirError::InvalidField;
        }

        static const QSet<QString> durationKeys { QStringLiteral("value") };
        if (!checkObjectKeys(durationValue.toObject(), durationKeys, &error, detail))
            return error;

        const QJsonObject duration = durationValue.toObject();
        if (!readInt(duration.value(QStringLiteral("value")), &parsed.durationValue)) {
            *detail = QStringLiteral("timeConditions[].duration.value must be an integer");
            return SmartDirError::InvalidField;
        }
        break;
    }
    case SmartDirTimeSemantic::Fixed: {
        for (const QString &key : { QStringLiteral("preset"), QStringLiteral("duration") }) {
            if (object.contains(key)) {
                *detail = QStringLiteral("timeConditions[].%1 is not allowed for fixed").arg(key);
                return SmartDirError::InvalidField;
            }
        }

        const bool hasStart = object.contains(QStringLiteral("start"))
                && !object.value(QStringLiteral("start")).isNull();
        const bool hasEnd = object.contains(QStringLiteral("end"))
                && !object.value(QStringLiteral("end")).isNull();
        if (!hasStart && !hasEnd) {
            *detail = QStringLiteral("timeConditions[].start or end is required");
            return SmartDirError::InvalidField;
        }
        if (hasStart && !readDateTime(object.value(QStringLiteral("start")), &parsed.start)) {
            *detail = QStringLiteral("timeConditions[].start is invalid");
            return SmartDirError::InvalidField;
        }
        if (hasEnd && !readDateTime(object.value(QStringLiteral("end")), &parsed.end)) {
            *detail = QStringLiteral("timeConditions[].end is invalid");
            return SmartDirError::InvalidField;
        }
        if (object.contains(QStringLiteral("includeLower"))
            && !readBool(object.value(QStringLiteral("includeLower")), &parsed.includeLower)) {
            *detail = QStringLiteral("timeConditions[].includeLower must be a bool");
            return SmartDirError::InvalidField;
        }
        if (object.contains(QStringLiteral("includeUpper"))
            && !readBool(object.value(QStringLiteral("includeUpper")), &parsed.includeUpper)) {
            *detail = QStringLiteral("timeConditions[].includeUpper must be a bool");
            return SmartDirError::InvalidField;
        }
        break;
    }
    }

    *condition = parsed;
    return SmartDirError::NoError;
}

}   // namespace

QStringList SmartDirDefinition::knownFileTypes()
{
    static const QStringList types {
        QStringLiteral("word"),
        QStringLiteral("pdf"),
        QStringLiteral("excel"),
        QStringLiteral("ppt"),
        QStringLiteral("document"),
        QStringLiteral("spreadsheet"),
        QStringLiteral("presentation"),
        QStringLiteral("image"),
        QStringLiteral("video"),
        QStringLiteral("audio"),
        QStringLiteral("archive"),
        QStringLiteral("application"),
        QStringLiteral("design")
    };
    return types;
}

bool SmartDirDefinition::isKnownFileType(const QString &type)
{
    return knownFileTypes().contains(type);
}

bool SmartDirDefinition::isSafeId(const QString &id, SmartDirKind kind)
{
    if (id.isEmpty() || id.size() > 128)
        return false;

    static const QRegularExpression safePattern(QStringLiteral("^[A-Za-z0-9_-]+$"));
    if (!safePattern.match(id).hasMatch())
        return false;

    if (kind == SmartDirKind::User)
        return id.startsWith(QLatin1String("sd-")) && id.size() > 3;

    return id.startsWith(QLatin1String("preset-")) && id.size() > 7;
}

bool SmartDirDefinition::isLocalAbsoluteUrl(const QUrl &url)
{
    if (url.scheme() != QLatin1String("file") || !url.isLocalFile())
        return false;
    if (url.hasQuery() || url.hasFragment())
        return false;

    const QString path = url.toLocalFile();
    return !path.isEmpty() && QDir::isAbsolutePath(path)
            && !DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMount(url);
}

QString SmartDirDefinition::errorString(SmartDirError error)
{
    switch (error) {
    case SmartDirError::NoError:
        return QStringLiteral("NoError");
    case SmartDirError::IoError:
        return QStringLiteral("IoError");
    case SmartDirError::InvalidJson:
        return QStringLiteral("InvalidJson");
    case SmartDirError::UnsupportedVersion:
        return QStringLiteral("UnsupportedVersion");
    case SmartDirError::LegacyFormat:
        return QStringLiteral("LegacyFormat");
    case SmartDirError::KindMismatch:
        return QStringLiteral("KindMismatch");
    case SmartDirError::IdMismatch:
        return QStringLiteral("IdMismatch");
    case SmartDirError::DuplicateId:
        return QStringLiteral("DuplicateId");
    case SmartDirError::UnknownField:
        return QStringLiteral("UnknownField");
    case SmartDirError::InvalidField:
        return QStringLiteral("InvalidField");
    case SmartDirError::LimitReached:
        return QStringLiteral("LimitReached");
    case SmartDirError::NotFound:
        return QStringLiteral("NotFound");
    case SmartDirError::Conflict:
        return QStringLiteral("Conflict");
    case SmartDirError::PresetReadOnly:
        return QStringLiteral("PresetReadOnly");
    case SmartDirError::BackupFailed:
        return QStringLiteral("BackupFailed");
    }
    return QStringLiteral("UnknownError");
}

void SmartDirDefinition::normalize()
{
    id = id.trimmed();
    name = name.trimmed();

    QStringList normalizedExtensions;
    for (QString extension : extensions) {
        extension = extension.trimmed();
        while (extension.startsWith(QLatin1Char('.')))
            extension.remove(0, 1);
        extension = extension.toLower();
        if (!extension.isEmpty() && !normalizedExtensions.contains(extension))
            normalizedExtensions.append(extension);
    }
    normalizedExtensions.sort();
    extensions = normalizedExtensions;

    QStringList normalizedKeywords;
    for (const QString &keyword : keywords) {
        const QString trimmed = keyword.trimmed();
        if (!trimmed.isEmpty() && !normalizedKeywords.contains(trimmed))
            normalizedKeywords.append(trimmed);
    }
    keywords = normalizedKeywords;

    QStringList normalizedTargets;
    for (const QString &target : targets) {
        if (!normalizedTargets.contains(target))
            normalizedTargets.append(target);
    }
    std::stable_sort(normalizedTargets.begin(), normalizedTargets.end(),
                     [](const QString &lhs, const QString &rhs) {
                         return targetRank(lhs) < targetRank(rhs);
                     });
    targets = normalizedTargets;

    QStringList normalizedFileTypes;
    for (const QString &type : fileTypes) {
        if (!normalizedFileTypes.contains(type))
            normalizedFileTypes.append(type);
    }
    fileTypes = normalizedFileTypes;

    QStringList normalizedMimeCategories;
    for (const QString &category : mimeCategories) {
        if (!normalizedMimeCategories.contains(category))
            normalizedMimeCategories.append(category);
    }
    mimeCategories = normalizedMimeCategories;

    QList<SmartDirRoot> normalizedRoots;
    QSet<QString> seenRoots;
    for (const SmartDirRoot &root : roots) {
        // Keep invalid roots so validate() rejects them instead of silently
        // dropping a user condition.
        if (!isLocalAbsoluteUrl(root.url)) {
            normalizedRoots.append(root);
            continue;
        }
        const QString key = normalizedLocalUrl(root.url);
        if (seenRoots.contains(key))
            continue;
        seenRoots.insert(key);

        SmartDirRoot normalized = root;
        normalized.url = QUrl::fromLocalFile(QDir::cleanPath(root.url.toLocalFile()));
        normalizedRoots.append(normalized);
    }
    roots = normalizedRoots;

    std::stable_sort(timeConditions.begin(), timeConditions.end(),
                     [](const SmartDirTimeCondition &lhs, const SmartDirTimeCondition &rhs) {
                         return timeFieldRank(lhs.field) < timeFieldRank(rhs.field);
                     });

    QStringList normalizedExcludePaths;
    for (const QString &path : excludePaths) {
        const QString trimmed = path.trimmed();
        if (!trimmed.isEmpty() && !normalizedExcludePaths.contains(trimmed))
            normalizedExcludePaths.append(trimmed);
    }
    excludePaths = normalizedExcludePaths;
}

SmartDirEntryKind SmartDirDefinition::effectiveEntryKind() const
{
    if (entryKind == SmartDirEntryKind::DirectoriesOnly)
        return SmartDirEntryKind::DirectoriesOnly;
    if (!fileTypes.isEmpty() || !extensions.isEmpty())
        return SmartDirEntryKind::FilesOnly;
    return entryKind;
}

SmartDirError SmartDirDefinition::validate(bool forPreset, int maxDescriptionLength,
                                           QString *detail) const
{
    const auto fail = [detail](SmartDirError error, const QString &text) {
        if (detail)
            *detail = text;
        return error;
    };

    if (schemaVersion != kSmartDirSchemaVersion)
        return fail(SmartDirError::UnsupportedVersion, QStringLiteral("schemaVersion"));

    const SmartDirKind expectedKind = forPreset ? SmartDirKind::Preset : SmartDirKind::User;
    if (kind != expectedKind)
        return fail(SmartDirError::KindMismatch, QStringLiteral("kind"));

    if (!isSafeId(id, kind))
        return fail(SmartDirError::InvalidField, QStringLiteral("id"));

    if (name.isEmpty())
        return fail(SmartDirError::InvalidField, QStringLiteral("name"));

    if (!forPreset && name.size() > kMaxSmartDirNameLength)
        return fail(SmartDirError::InvalidField, QStringLiteral("name"));

    if (!forPreset && maxDescriptionLength > 0 && description.size() > maxDescriptionLength)
        return fail(SmartDirError::LimitReached, QStringLiteral("description"));

    if (roots.size() > kMaxSmartDirRoots)
        return fail(SmartDirError::LimitReached, QStringLiteral("roots"));

    if (forPreset) {
        if (rootSpec == SmartDirRootSpec::None && roots.isEmpty())
            return fail(SmartDirError::InvalidField, QStringLiteral("roots"));
        if (rootSpec != SmartDirRootSpec::None && !roots.isEmpty())
            return fail(SmartDirError::InvalidField, QStringLiteral("roots/rootSpec"));
        if (revision != 1 || createdAt.isValid() || updatedAt.isValid())
            return fail(SmartDirError::InvalidField, QStringLiteral("user-only fields"));
        if (order < 0)
            return fail(SmartDirError::InvalidField, QStringLiteral("order"));
    } else {
        if (rootSpec != SmartDirRootSpec::None)
            return fail(SmartDirError::InvalidField, QStringLiteral("rootSpec"));
        if (roots.isEmpty())
            return fail(SmartDirError::InvalidField, QStringLiteral("roots"));
        if (!excludePaths.isEmpty())
            return fail(SmartDirError::InvalidField, QStringLiteral("excludePaths"));
        if (revision < 1)
            return fail(SmartDirError::InvalidField, QStringLiteral("revision"));
        if (!createdAt.isValid() || !updatedAt.isValid())
            return fail(SmartDirError::InvalidField, QStringLiteral("createdAt/updatedAt"));
    }

    for (const SmartDirRoot &root : roots) {
        if (!isLocalAbsoluteUrl(root.url))
            return fail(SmartDirError::InvalidField, QStringLiteral("roots[].url"));
    }

    if (targets.isEmpty() || targets.size() > 3)
        return fail(SmartDirError::InvalidField, QStringLiteral("targets"));
    for (const QString &target : targets) {
        if (!isKnownTarget(target))
            return fail(SmartDirError::InvalidField, QStringLiteral("targets[]"));
    }

    if (keywords.size() > kMaxSmartDirKeywords)
        return fail(SmartDirError::LimitReached, QStringLiteral("keywords"));

    if (extensions.size() > kMaxSmartDirExtensions)
        return fail(SmartDirError::LimitReached, QStringLiteral("extensions"));

    static const QRegularExpression extensionPattern(QStringLiteral("^[a-z0-9]+$"));
    for (const QString &extension : extensions) {
        if (!extensionPattern.match(extension).hasMatch())
            return fail(SmartDirError::InvalidField, QStringLiteral("extensions[]"));
    }

    for (const QString &type : fileTypes) {
        if (!isKnownFileType(type))
            return fail(SmartDirError::InvalidField, QStringLiteral("fileTypes[]"));
    }

    for (const QString &category : mimeCategories) {
        if (!DFMBASE_NAMESPACE::MimeTypeDisplayManager::isSelectableCategoryId(category))
            return fail(SmartDirError::InvalidField, QStringLiteral("mimeCategories[]"));
    }

    if (size.min.has_value() && size.min.value() < 0)
        return fail(SmartDirError::InvalidField, QStringLiteral("size.min"));
    if (size.max.has_value() && size.max.value() < 0)
        return fail(SmartDirError::InvalidField, QStringLiteral("size.max"));
    if (size.min.has_value() && size.max.has_value()
        && size.min.value() > size.max.value()) {
        return fail(SmartDirError::InvalidField, QStringLiteral("size"));
    }

    if (timeConditions.size() > 4)
        return fail(SmartDirError::InvalidField, QStringLiteral("timeConditions"));

    QSet<int> seenTimeFields;
    for (const SmartDirTimeCondition &condition : timeConditions) {
        const int fieldKey = static_cast<int>(condition.field);
        if (seenTimeFields.contains(fieldKey))
            return fail(SmartDirError::InvalidField, QStringLiteral("timeConditions[].field"));
        seenTimeFields.insert(fieldKey);

        switch (condition.semantic) {
        case SmartDirTimeSemantic::Calendar:
            break;
        case SmartDirTimeSemantic::Relative:
            if (condition.durationValue < 1 || condition.durationValue > kMaxRelativeDays)
                return fail(SmartDirError::InvalidField, QStringLiteral("timeConditions[].duration"));
            break;
        case SmartDirTimeSemantic::Fixed:
            if (!condition.start.isValid() && !condition.end.isValid()) {
                return fail(SmartDirError::InvalidField, QStringLiteral("timeConditions[].range"));
            }
            if (condition.start.isValid() && condition.end.isValid()
                && condition.start > condition.end) {
                return fail(SmartDirError::InvalidField, QStringLiteral("timeConditions[].range"));
            }
            break;
        }
    }

    if (!forPreset && !excludePaths.isEmpty())
        return fail(SmartDirError::InvalidField, QStringLiteral("excludePaths"));

    if (forPreset) {
        for (const QString &path : excludePaths) {
            if (path.size() > 4096 || path.contains(QLatin1String("/../"))
                || path.endsWith(QLatin1String("/.."))) {
                return fail(SmartDirError::InvalidField, QStringLiteral("excludePaths[]"));
            }

            const bool homePrefixed = path == QLatin1String("$HOME")
                    || path.startsWith(QLatin1String("$HOME/"));
            if (!homePrefixed && !QDir::isAbsolutePath(path))
                return fail(SmartDirError::InvalidField, QStringLiteral("excludePaths[]"));
        }
    }

    return SmartDirError::NoError;
}

SmartDirError SmartDirDefinition::fromJson(const QJsonObject &object, SmartDirKind expectedKind,
                                           SmartDirDefinition *definition, QString *detail)
{
    if (!definition)
        return SmartDirError::InvalidField;

    // Keep every nested parse helper free of null checks by always providing a
    // sink for details.
    QString ignoredDetail;
    if (!detail)
        detail = &ignoredDetail;

    const auto fail = [definition, detail](SmartDirError error, const QString &text) {
        if (definition)
            *definition = SmartDirDefinition {};
        if (detail)
            *detail = text;
        return error;
    };

    // Old pre-release format: a single "time" object. The feature has never
    // shipped, so there is no migration path (guide section 2.5, Q29).
    if (object.contains(QStringLiteral("time")))
        return fail(SmartDirError::LegacyFormat, QStringLiteral("time"));

    SmartDirError error = SmartDirError::NoError;
    if (!checkObjectKeys(object, knownTopLevelKeys(), &error, detail))
        return fail(error, detail ? *detail : QStringLiteral("unknown field"));

    SmartDirDefinition parsed;
    parsed.kind = expectedKind;

    const QJsonValue versionValue = object.value(QStringLiteral("schemaVersion"));
    int version = 0;
    if (!readInt(versionValue, &version) || version != kSmartDirSchemaVersion)
        return fail(SmartDirError::UnsupportedVersion, QStringLiteral("schemaVersion"));
    parsed.schemaVersion = version;

    QString kindText;
    if (!readString(object.value(QStringLiteral("kind")), &kindText))
        return fail(SmartDirError::KindMismatch, QStringLiteral("kind"));
    SmartDirKind parsedKind;
    if (!kindFromString(kindText, &parsedKind))
        return fail(SmartDirError::KindMismatch, QStringLiteral("kind"));
    if (parsedKind != expectedKind)
        return fail(SmartDirError::KindMismatch, QStringLiteral("kind"));
    parsed.kind = parsedKind;

    if (!readString(object.value(QStringLiteral("id")), &parsed.id))
        return fail(SmartDirError::InvalidField, QStringLiteral("id"));
    if (!readString(object.value(QStringLiteral("name")), &parsed.name))
        return fail(SmartDirError::InvalidField, QStringLiteral("name"));
    if (!readString(object.value(QStringLiteral("description")), &parsed.description))
        return fail(SmartDirError::InvalidField, QStringLiteral("description"));

    if (object.contains(QStringLiteral("roots"))) {
        error = parseRoots(object.value(QStringLiteral("roots")), &parsed.roots, detail);
        if (error != SmartDirError::NoError)
            return fail(error, detail ? *detail : QStringLiteral("roots"));
    }

    if (object.contains(QStringLiteral("rootSpec"))) {
        const QJsonValue specValue = object.value(QStringLiteral("rootSpec"));
        QString specText;
        if (specValue.isObject()) {
            static const QSet<QString> rootSpecKeys { QStringLiteral("kind") };
            error = SmartDirError::NoError;
            if (!checkObjectKeys(specValue.toObject(), rootSpecKeys, &error, detail))
                return fail(error, detail ? *detail : QStringLiteral("rootSpec"));
            if (!readString(specValue.toObject().value(QStringLiteral("kind")), &specText))
                return fail(SmartDirError::InvalidField, QStringLiteral("rootSpec.kind"));
        } else if (specValue.isString()) {
            // Accept the flat form as well; the document uses the object form.
            specText = specValue.toString();
        } else {
            return fail(SmartDirError::InvalidField, QStringLiteral("rootSpec"));
        }

        if (!rootSpecFromString(specText, &parsed.rootSpec))
            return fail(SmartDirError::InvalidField, QStringLiteral("rootSpec.kind"));
    }

    if (object.contains(QStringLiteral("targets"))) {
        if (!readStringArray(object.value(QStringLiteral("targets")), &parsed.targets))
            return fail(SmartDirError::InvalidField, QStringLiteral("targets"));
    }

    if (object.contains(QStringLiteral("keywords"))
        && !readStringArray(object.value(QStringLiteral("keywords")), &parsed.keywords)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("keywords"));
    }

    if (object.contains(QStringLiteral("fileTypes"))
        && !readStringArray(object.value(QStringLiteral("fileTypes")), &parsed.fileTypes)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("fileTypes"));
    }

    if (object.contains(QStringLiteral("extensions"))
        && !readStringArray(object.value(QStringLiteral("extensions")), &parsed.extensions)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("extensions"));
    }

    if (object.contains(QStringLiteral("mimeCategories"))
        && !readStringArray(object.value(QStringLiteral("mimeCategories")),
                            &parsed.mimeCategories)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("mimeCategories"));
    }

    if (object.contains(QStringLiteral("entryKind"))) {
        QString entryKindText;
        if (!readString(object.value(QStringLiteral("entryKind")), &entryKindText)
            || !entryKindFromString(entryKindText, &parsed.entryKind)) {
            return fail(SmartDirError::InvalidField, QStringLiteral("entryKind"));
        }
    }

    if (object.contains(QStringLiteral("hiddenOnly"))
        && !readBool(object.value(QStringLiteral("hiddenOnly")), &parsed.hiddenOnly)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("hiddenOnly"));
    }

    if (object.contains(QStringLiteral("includeHidden"))
        && !readBool(object.value(QStringLiteral("includeHidden")), &parsed.includeHidden)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("includeHidden"));
    }

    if (object.contains(QStringLiteral("excludeNamePatterns"))
        && !readStringArray(object.value(QStringLiteral("excludeNamePatterns")),
                            &parsed.excludeNamePatterns)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("excludeNamePatterns"));
    }

    if (object.contains(QStringLiteral("size"))) {
        error = parseSize(object.value(QStringLiteral("size")), &parsed.size, detail);
        if (error != SmartDirError::NoError)
            return fail(error, detail ? *detail : QStringLiteral("size"));
    }

    if (object.contains(QStringLiteral("timeConditions"))) {
        const QJsonValue conditionsValue = object.value(QStringLiteral("timeConditions"));
        if (!conditionsValue.isArray())
            return fail(SmartDirError::InvalidField, QStringLiteral("timeConditions"));

        const QJsonArray array = conditionsValue.toArray();
        for (const QJsonValue &item : array) {
            if (!item.isObject())
                return fail(SmartDirError::InvalidField, QStringLiteral("timeConditions[]"));

            SmartDirTimeCondition condition;
            error = parseTimeCondition(item.toObject(), &condition, detail);
            if (error != SmartDirError::NoError)
                return fail(error, detail ? *detail : QStringLiteral("timeConditions[]"));
            parsed.timeConditions.append(condition);
        }
    }

    if (object.contains(QStringLiteral("excludePaths"))
        && !readStringArray(object.value(QStringLiteral("excludePaths")), &parsed.excludePaths)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("excludePaths"));
    }

    if (object.contains(QStringLiteral("order"))
        && !readInt(object.value(QStringLiteral("order")), &parsed.order)) {
        return fail(SmartDirError::InvalidField, QStringLiteral("order"));
    }

    if (expectedKind == SmartDirKind::User) {
        if (!readBool(object.value(QStringLiteral("nameFollowsDescription")),
                      &parsed.nameFollowsDescription)) {
            return fail(SmartDirError::InvalidField, QStringLiteral("nameFollowsDescription"));
        }
        if (!readInt(object.value(QStringLiteral("revision")), &parsed.revision)) {
            return fail(SmartDirError::InvalidField, QStringLiteral("revision"));
        }
        if (!readDateTime(object.value(QStringLiteral("createdAt")), &parsed.createdAt)) {
            return fail(SmartDirError::InvalidField, QStringLiteral("createdAt"));
        }
        if (!readDateTime(object.value(QStringLiteral("updatedAt")), &parsed.updatedAt)) {
            return fail(SmartDirError::InvalidField, QStringLiteral("updatedAt"));
        }
    } else {
        for (const QString &key : { QStringLiteral("nameFollowsDescription"),
                                    QStringLiteral("revision"),
                                    QStringLiteral("createdAt"),
                                    QStringLiteral("updatedAt") }) {
            if (object.contains(key))
                return fail(SmartDirError::InvalidField, key);
        }
    }

    parsed.normalize();
    error = parsed.validate(expectedKind == SmartDirKind::Preset, 0, detail);
    if (error != SmartDirError::NoError)
        return fail(error, detail ? *detail : SmartDirDefinition::errorString(error));

    *definition = parsed;
    return SmartDirError::NoError;
}

QJsonObject SmartDirDefinition::toJson() const
{
    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), schemaVersion);
    object.insert(QStringLiteral("kind"), kindToString(kind));
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("description"), description);

    if (kind == SmartDirKind::User) {
        object.insert(QStringLiteral("nameFollowsDescription"), nameFollowsDescription);
        object.insert(QStringLiteral("revision"), revision);
        object.insert(QStringLiteral("createdAt"), dateTimeToString(createdAt));
        object.insert(QStringLiteral("updatedAt"), dateTimeToString(updatedAt));
    }

    if (!roots.isEmpty()) {
        QJsonArray rootArray;
        for (const SmartDirRoot &root : roots) {
            QJsonObject rootObject;
            rootObject.insert(QStringLiteral("url"), root.url.toString());
            rootObject.insert(QStringLiteral("recursive"), root.recursive);
            rootArray.append(rootObject);
        }
        object.insert(QStringLiteral("roots"), rootArray);
    }

    if (kind == SmartDirKind::Preset && rootSpec != SmartDirRootSpec::None) {
        QJsonObject rootSpecObject;
        rootSpecObject.insert(QStringLiteral("kind"), rootSpecToString(rootSpec));
        object.insert(QStringLiteral("rootSpec"), rootSpecObject);
    }

    QJsonArray targetArray;
    for (const QString &target : targets)
        targetArray.append(target);
    object.insert(QStringLiteral("targets"), targetArray);

    QJsonArray keywordArray;
    for (const QString &keyword : keywords)
        keywordArray.append(keyword);
    object.insert(QStringLiteral("keywords"), keywordArray);

    QJsonArray fileTypeArray;
    for (const QString &type : fileTypes)
        fileTypeArray.append(type);
    object.insert(QStringLiteral("fileTypes"), fileTypeArray);

    QJsonArray extensionArray;
    for (const QString &extension : extensions)
        extensionArray.append(extension);
    object.insert(QStringLiteral("extensions"), extensionArray);

    if (!mimeCategories.isEmpty()) {
        QJsonArray mimeCategoryArray;
        for (const QString &category : mimeCategories)
            mimeCategoryArray.append(category);
        object.insert(QStringLiteral("mimeCategories"), mimeCategoryArray);
    }

    if (entryKind != SmartDirEntryKind::Any)
        object.insert(QStringLiteral("entryKind"), entryKindToString(entryKind));
    if (hiddenOnly)
        object.insert(QStringLiteral("hiddenOnly"), true);
    if (includeHidden)
        object.insert(QStringLiteral("includeHidden"), true);
    if (!excludeNamePatterns.isEmpty()) {
        QJsonArray patternArray;
        for (const QString &pattern : excludeNamePatterns)
            patternArray.append(pattern);
        object.insert(QStringLiteral("excludeNamePatterns"), patternArray);
    }

    if (size.min.has_value() || size.max.has_value()) {
        QJsonObject sizeObject;
        sizeObject.insert(QStringLiteral("min"),
                          size.min.has_value() ? QJsonValue(size.min.value()) : QJsonValue());
        sizeObject.insert(QStringLiteral("max"),
                          size.max.has_value() ? QJsonValue(size.max.value()) : QJsonValue());
        sizeObject.insert(QStringLiteral("minInclusive"), size.minInclusive);
        sizeObject.insert(QStringLiteral("maxInclusive"), size.maxInclusive);
        object.insert(QStringLiteral("size"), sizeObject);
    }

    QJsonArray conditionArray;
    for (const SmartDirTimeCondition &condition : timeConditions) {
        QJsonObject conditionObject;
        conditionObject.insert(QStringLiteral("field"), timeFieldToString(condition.field));
        conditionObject.insert(QStringLiteral("semantic"),
                               timeSemanticToString(condition.semantic));

        switch (condition.semantic) {
        case SmartDirTimeSemantic::Calendar:
            conditionObject.insert(QStringLiteral("preset"), calendarToString(condition.calendar));
            break;
        case SmartDirTimeSemantic::Relative: {
            QJsonObject duration;
            duration.insert(QStringLiteral("value"), condition.durationValue);
            conditionObject.insert(QStringLiteral("duration"), duration);
            break;
        }
        case SmartDirTimeSemantic::Fixed:
            conditionObject.insert(QStringLiteral("start"),
                                   condition.start.isValid()
                                           ? QJsonValue(dateTimeToString(condition.start))
                                           : QJsonValue(QJsonValue::Null));
            conditionObject.insert(QStringLiteral("end"),
                                   condition.end.isValid()
                                           ? QJsonValue(dateTimeToString(condition.end))
                                           : QJsonValue(QJsonValue::Null));
            conditionObject.insert(QStringLiteral("includeLower"), condition.includeLower);
            conditionObject.insert(QStringLiteral("includeUpper"), condition.includeUpper);
            break;
        }

        conditionArray.append(conditionObject);
    }
    object.insert(QStringLiteral("timeConditions"), conditionArray);

    if (kind == SmartDirKind::Preset) {
        QJsonArray excludeArray;
        for (const QString &path : excludePaths)
            excludeArray.append(path);
        if (!excludeArray.isEmpty())
            object.insert(QStringLiteral("excludePaths"), excludeArray);
        object.insert(QStringLiteral("order"), order);
    }

    return object;
}
