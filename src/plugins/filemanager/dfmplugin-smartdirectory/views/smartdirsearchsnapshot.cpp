// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirsearchsnapshot.h"

#include <dfm-base/mimetype/mimetypedisplaymanager.h>
#include <dfm-base/utils/protocolutils.h>

#include <QDir>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr int kSnapshotVersion = 1;

QString calendarFromPreset(const QString &preset, SmartDirCalendar *out)
{
    static const QHash<QString, SmartDirCalendar> map {
        { QStringLiteral("today"), SmartDirCalendar::Today },
        { QStringLiteral("yesterday"), SmartDirCalendar::Yesterday },
        { QStringLiteral("thisWeek"), SmartDirCalendar::ThisWeek },
        { QStringLiteral("lastWeek"), SmartDirCalendar::LastWeek },
        { QStringLiteral("thisMonth"), SmartDirCalendar::ThisMonth },
        { QStringLiteral("lastMonth"), SmartDirCalendar::LastMonth },
        { QStringLiteral("thisYear"), SmartDirCalendar::ThisYear },
        { QStringLiteral("lastYear"), SmartDirCalendar::LastYear }
    };
    const auto it = map.constFind(preset);
    if (it == map.constEnd())
        return QString();
    *out = it.value();
    return preset;
}

bool timeFieldFromSnapshot(const QString &field, SmartDirTimeField *out)
{
    static const QHash<QString, SmartDirTimeField> map {
        { QStringLiteral("modified"), SmartDirTimeField::Modified },
        { QStringLiteral("created"), SmartDirTimeField::Created },
        { QStringLiteral("accessed"), SmartDirTimeField::Accessed }
    };
    const auto it = map.constFind(field);
    if (it == map.constEnd())
        return false;
    *out = it.value();
    return true;
}

bool hasTimeField(const QList<SmartDirEditorCondition> &conditions, SmartDirTimeField field)
{
    for (const SmartDirEditorCondition &condition : conditions) {
        if (condition.dimension == SmartDirEditorDimension::Time
            && condition.time.field == field) {
            return true;
        }
    }
    return false;
}

bool hasDimension(const QList<SmartDirEditorCondition> &conditions, SmartDirEditorDimension dimension)
{
    return std::any_of(conditions.cbegin(), conditions.cend(),
                       [dimension](const SmartDirEditorCondition &condition) {
                           return condition.dimension == dimension;
                       });
}

QList<SmartDirEditorCondition> timeConditionsFromSnapshot(const QVariantMap &snapshot,
                                                          const SmartDirEditorState &base)
{
    QList<SmartDirEditorCondition> result;
    const QVariantList times = snapshot.value(QStringLiteral("times")).toList();
    for (const QVariant &item : times) {
        const QVariantMap entry = item.toMap();
        const QString fieldText = entry.value(QStringLiteral("field")).toString();
        SmartDirTimeField field;
        if (!timeFieldFromSnapshot(fieldText, &field)) {
            fmWarning() << "SmartDir snapshot: unknown time field:" << fieldText;
            continue;
        }
        if (hasTimeField(base.conditions, field)) {
            // Natural-language condition wins on the same field.
            continue;
        }
        const QString presetText = entry.value(QStringLiteral("preset")).toString();
        SmartDirCalendar calendar;
        if (calendarFromPreset(presetText, &calendar).isEmpty()) {
            fmWarning() << "SmartDir snapshot: unknown time preset:" << presetText;
            continue;
        }
        SmartDirTimeCondition time;
        time.field = field;
        time.semantic = SmartDirTimeSemantic::Calendar;
        time.calendar = calendar;
        time.includeLower = true;
        time.includeUpper = true;
        result.append(SmartDirEditorCondition::makeTime(time));
    }
    return result;
}

bool readInt64Value(const QVariant &value, qint64 *out)
{
    bool ok = false;
    const qint64 parsed = value.toLongLong(&ok);
    if (!ok)
        return false;
    *out = parsed;
    return true;
}

SmartDirEditorCondition sizeConditionFromSnapshot(const QVariantMap &snapshot)
{
    SmartDirEditorCondition condition;
    const QVariant sizeValue = snapshot.value(QStringLiteral("size"));
    if (!sizeValue.isValid())
        return condition;

    const QVariantMap sizeMap = sizeValue.toMap();
    const QVariant minValue = sizeMap.value(QStringLiteral("minBytes"));
    const QVariant maxValue = sizeMap.value(QStringLiteral("maxBytes"));
    std::optional<qint64> min;
    std::optional<qint64> max;
    qint64 parsed = 0;
    if (minValue.isValid()) {
        if (!readInt64Value(minValue, &parsed)) {
            fmWarning() << "SmartDir snapshot: invalid size min:" << minValue;
            return condition;
        }
        min = parsed;
    }
    if (maxValue.isValid()) {
        if (!readInt64Value(maxValue, &parsed)) {
            fmWarning() << "SmartDir snapshot: invalid size max:" << maxValue;
            return condition;
        }
        max = parsed;
    }
    if (!min.has_value() && !max.has_value())
        return condition;

    if (min.has_value() && max.has_value()) {
        condition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
        condition.sizeMin = min;
        condition.sizeMax = max;
    } else if (min.has_value()) {
        condition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::GreaterThan);
        condition.sizeMin = min;
    } else {
        condition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::LessThan);
        condition.sizeMax = max;
    }
    condition.sizeMinInclusive =
            sizeMap.value(QStringLiteral("minInclusive"), true).toBool();
    condition.sizeMaxInclusive =
            sizeMap.value(QStringLiteral("maxInclusive"), true).toBool();
    condition.sizeZeroMinAllowed = min.has_value() && min.value() == 0;
    return condition;
}

SmartDirEditorCondition locationFromSnapshot(const QUrl &targetUrl, bool recursive)
{
    if (!targetUrl.isValid() || !targetUrl.isLocalFile())
        return SmartDirEditorCondition::makeLocation();
    const QString path = QDir::cleanPath(targetUrl.toLocalFile());
    if (path.isEmpty() || !QDir::isAbsolutePath(path))
        return SmartDirEditorCondition::makeLocation();
    return SmartDirEditorCondition::makeLocation(
            { SmartDirRoot { QUrl::fromLocalFile(path), recursive } });
}

QStringList snapshotTargets(const QVariantMap &snapshot)
{
    QStringList targets;
    for (const QVariant &item : snapshot.value(QStringLiteral("targets")).toList()) {
        const QString target = item.toString();
        if (target == QLatin1String("fileName")
            || target == QLatin1String("content")
            || target == QLatin1String("ocr")) {
            if (!targets.contains(target))
                targets.append(target);
        } else if (!target.isEmpty()) {
            fmWarning() << "SmartDir snapshot: unknown target:" << target;
        }
    }
    return targets;
}

QStringList splitKeywords(const QString &keyword)
{
    QStringList tokens;
    static const QRegularExpression whitespace(QStringLiteral("\\s+"));
    for (const QString &part : keyword.split(whitespace, Qt::SkipEmptyParts)) {
        if (!tokens.contains(part))
            tokens.append(part);
    }
    return tokens;
}

}   // namespace

SmartDirEditorState SmartDirSearchSnapshotImporter::import(const QVariantMap &snapshot)
{
    SmartDirEditorState state;

    bool versionOk = false;
    const int version = snapshot.value(QStringLiteral("version")).toInt(&versionOk);
    if (!versionOk || version != kSnapshotVersion) {
        fmWarning() << "SmartDir snapshot: unsupported version:"
                    << snapshot.value(QStringLiteral("version"));
        return state;
    }

    const QUrl targetUrl = snapshot.value(QStringLiteral("targetUrl")).toUrl();
    const QString keyword = snapshot.value(QStringLiteral("keyword")).toString();
    const bool semantic = snapshot.value(QStringLiteral("semantic"), false).toBool();
    const bool recursive = snapshot.value(QStringLiteral("recursive"), true).toBool();
    const QStringList targets = snapshotTargets(snapshot);

    static const QSet<QString> knownKeys {
        QStringLiteral("version"), QStringLiteral("targetUrl"), QStringLiteral("keyword"),
        QStringLiteral("syntax"), QStringLiteral("semantic"), QStringLiteral("targets"),
        QStringLiteral("recursive"), QStringLiteral("mimeCategory"), QStringLiteral("size"),
        QStringLiteral("times"), QStringLiteral("includeHidden")
    };
    for (auto it = snapshot.constBegin(); it != snapshot.constEnd(); ++it) {
        if (!knownKeys.contains(it.key()))
            fmWarning() << "SmartDir snapshot: unknown field ignored:" << it.key();
    }
    if (!targetUrl.isValid() || !targetUrl.isLocalFile())
        fmWarning() << "SmartDir snapshot: missing or non-local search root:" << targetUrl;

    if (!targetUrl.isValid() || !targetUrl.isLocalFile()
        || !QDir::isAbsolutePath(QDir::cleanPath(targetUrl.toLocalFile()))
        || QDir::cleanPath(targetUrl.toLocalFile()).isEmpty()) {
        // Never let a missing/invalid root fall back to home; an empty draft
        // keeps the existing dialog from saving a widened rule.
        return state;
    }
    if (DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMountOrContains(targetUrl)) {
        fmWarning() << "SmartDir snapshot: network search root rejected:" << targetUrl;
        return state;
    }

    QString mimeCategory = snapshot.value(QStringLiteral("mimeCategory")).toString();
    if (!mimeCategory.isEmpty()
        && !DFMBASE_NAMESPACE::MimeTypeDisplayManager::isSelectableCategoryId(mimeCategory)) {
        fmWarning() << "SmartDir snapshot: unknown mime category:" << mimeCategory;
        mimeCategory.clear();
    }
    if (!mimeCategory.isEmpty())
        state.mimeCategories.append(mimeCategory);

    state.description = keyword;
    state.includeHidden = snapshot.value(QStringLiteral("includeHidden"), false).toBool();

    QStringList parsedTargets;
    if (semantic) {
        const SmartDirMappedIntent parsed = SmartDirEditorModel::mapDescription(keyword);
        state.conditions = parsed.conditions;
        parsedTargets = parsed.targets;
        state.entryKind = parsed.entryKind;
        state.hiddenOnly = parsed.hiddenOnly;
        state.includeHidden = state.includeHidden || parsed.includeHidden;
        state.excludeNamePatterns = parsed.excludeNamePatterns;

        if (!hasDimension(state.conditions, SmartDirEditorDimension::Location)) {
            const SmartDirEditorCondition location = locationFromSnapshot(targetUrl, recursive);
            if (!location.roots.isEmpty())
                state.conditions.append(location);
        }
    } else {
        const QString syntax = snapshot.value(QStringLiteral("syntax")).toString();
        if (!keyword.trimmed().isEmpty()) {
            const QStringList keywords = syntax == QLatin1String("boolean")
                    ? splitKeywords(keyword)
                    : QStringList { keyword.trimmed() };
            if (!keywords.isEmpty())
                state.conditions.append(SmartDirEditorCondition::makeKeyword(keywords));
        }
        const SmartDirEditorCondition location = locationFromSnapshot(targetUrl, recursive);
        if (!location.roots.isEmpty())
            state.conditions.append(location);
    }

    const QList<SmartDirEditorCondition> timeConditions =
            timeConditionsFromSnapshot(snapshot, state);
    state.conditions.append(timeConditions);

    if (!hasDimension(state.conditions, SmartDirEditorDimension::Size)
        && snapshot.contains(QStringLiteral("size"))) {
        const SmartDirEditorCondition sizeCondition = sizeConditionFromSnapshot(snapshot);
        if (sizeCondition.sizeMin.has_value() || sizeCondition.sizeMax.has_value())
            state.conditions.append(sizeCondition);
    }

    if (!targets.isEmpty()) {
        state.targets = targets;
        state.targetsExplicit = true;
    } else if (!parsedTargets.isEmpty()) {
        state.targets = parsedTargets;
    } else {
        state.targets = SmartDirEditorModel::defaultTargets();
    }

    state.name = SmartDirEditorModel::autoName(state.description, state.conditions);
    return state;
}