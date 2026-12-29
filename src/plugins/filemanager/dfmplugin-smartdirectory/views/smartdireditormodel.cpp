// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdireditormodel.h"

#include "query/smartdirtypeextensions.h"

#include <dfm-base/utils/protocolutils.h>
#include <dfm-search/semantic_types.h>
#include <dfm-search/semanticsearcher.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <limits>

DPSMARTDIR_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("SmartDirEditorDialog", text);
}

QString trimmedPath(const QString &path)
{
    if (path.isEmpty())
        return path;
    return QDir::cleanPath(path);
}

QString formatByteSize(qint64 bytes)
{
    const double value = static_cast<double>(bytes);
    if (bytes >= 1024LL * 1024LL * 1024LL)
        return QStringLiteral("%1 GB").arg(value / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
    if (bytes >= 1024LL * 1024LL)
        return QStringLiteral("%1 MB").arg(value / (1024.0 * 1024.0), 0, 'f', 1);
    if (bytes >= 1024LL)
        return QStringLiteral("%1 KB").arg(value / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 B").arg(bytes);
}

QString timeValueSummary(const SmartDirEditorCondition &condition)
{
    if (!condition.timeSelected)
        return QString();

    switch (condition.time.semantic) {
    case SmartDirTimeSemantic::Calendar:
        return SmartDirEditorModel::calendarLabel(condition.time.calendar);
    case SmartDirTimeSemantic::Relative:
        return QStringLiteral("%1 %2 %3")
                .arg(tr("last"))
                .arg(condition.time.durationValue)
                .arg(tr("days"));
    case SmartDirTimeSemantic::Fixed: {
        const bool hasStart = condition.time.start.isValid();
        const bool hasEnd = condition.time.end.isValid();
        const QString startText = hasStart
                ? condition.time.start.toLocalTime().date().toString(QStringLiteral("MM/dd"))
                : QString();
        const QString endText = hasEnd
                ? condition.time.end.toLocalTime().date().toString(QStringLiteral("MM/dd"))
                : QString();
        if (hasStart && hasEnd)
            return QStringLiteral("%1 – %2").arg(startText, endText);
        if (hasStart)
            return QStringLiteral("%1 –").arg(startText);
        if (hasEnd)
            return QStringLiteral("– %1").arg(endText);
        return QString();
    }
    }
    return QString();
}

void appendUnique(QStringList *list, const QString &value)
{
    if (!value.isEmpty() && !list->contains(value))
        list->append(value);
}

QStringList normalizedExtensions(const QStringList &extensions)
{
    QStringList result;
    for (QString extension : extensions) {
        extension = extension.trimmed();
        while (extension.startsWith(QLatin1Char('.')))
            extension.remove(0, 1);
        extension = extension.toLower();
        if (!extension.isEmpty() && !result.contains(extension))
            result.append(extension);
    }
    result.sort();
    return result;
}

bool mapPreset(TimePreset preset, SmartDirCalendar *calendar)
{
    switch (preset) {
    case TimePreset::Today:
        *calendar = SmartDirCalendar::Today;
        return true;
    case TimePreset::Yesterday:
        *calendar = SmartDirCalendar::Yesterday;
        return true;
    case TimePreset::DayBeforeYesterday:
        *calendar = SmartDirCalendar::DayBeforeYesterday;
        return true;
    case TimePreset::ThisWeek:
        *calendar = SmartDirCalendar::ThisWeek;
        return true;
    case TimePreset::LastWeek:
        *calendar = SmartDirCalendar::LastWeek;
        return true;
    case TimePreset::ThisMonth:
        *calendar = SmartDirCalendar::ThisMonth;
        return true;
    case TimePreset::LastMonth:
        *calendar = SmartDirCalendar::LastMonth;
        return true;
    case TimePreset::ThisYear:
        *calendar = SmartDirCalendar::ThisYear;
        return true;
    case TimePreset::LastYear:
        *calendar = SmartDirCalendar::LastYear;
        return true;
    }
    return false;
}

// Converts a parsed relative duration to whole days. Sub-day units are
// ignored by design (the editor's smallest relative unit is a day).
bool relativeDaysFromUnit(int value, TimeUnit unit, int *days)
{
    if (value <= 0 || !days)
        return false;
    qint64 totalDays = 0;
    switch (unit) {
    case TimeUnit::Minutes:
    case TimeUnit::Hours:
        return false;
    case TimeUnit::Days:
        totalDays = value;
        break;
    case TimeUnit::Weeks:
        totalDays = static_cast<qint64>(value) * 7;
        break;
    case TimeUnit::Months:
        totalDays = static_cast<qint64>(value) * 30;
        break;
    case TimeUnit::Years:
        totalDays = static_cast<qint64>(value) * 365;
        break;
    }
    *days = static_cast<int>(qBound<qint64>(1LL, totalDays, static_cast<qint64>(kMaxRelativeDays)));
    return true;
}

SmartDirTimeField mapTimeField(TimeField field)
{
    switch (field) {
    case TimeField::BirthTime:
        return SmartDirTimeField::Created;
    case TimeField::ModifyTime:
        return SmartDirTimeField::Modified;
    case TimeField::AccessTime:
        return SmartDirTimeField::Accessed;
    case TimeField::BirthOrModify:
        return SmartDirTimeField::BirthOrModify;
    case TimeField::Both:
        // smartdir no longer models the three-field union; keep the closest
        // schema-supported value if a future semantic rule ever emits Both.
        return SmartDirTimeField::BirthOrModify;
    case TimeField::Unspecified:
        // SemanticQueryBuilder resolves Unspecified to the legacy
        // birth-or-modify union; persist that effective field so smart
        // directory queries return the same result set.
        return SmartDirTimeField::BirthOrModify;
    }
    return SmartDirTimeField::BirthOrModify;
}

bool mapRollingRelativeRange(const QDateTime &start, const QDateTime &end,
                             SmartDirTimeCondition *time)
{
    if (!start.isValid() || !end.isValid() || start >= end)
        return false;

    // Static relative phrases (e.g. 最近/刚才) arrive with concrete custom
    // bounds computed by dfm-search at parse time. Only collapse them into a
    // rolling day duration when they are anchored at the current time and
    // span a whole number of days; offset windows stay fixed.
    const qint64 driftMs = qAbs(end.msecsTo(QDateTime::currentDateTime()));
    if (driftMs > 5000)
        return false;

    const qint64 seconds = start.secsTo(end);
    if (seconds <= 0)
        return false;

    if (seconds % 86400 != 0)
        return false;
    const qint64 value = seconds / 86400;
    if (value <= 0 || value > std::numeric_limits<int>::max())
        return false;
    time->semantic = SmartDirTimeSemantic::Relative;
    time->durationValue = static_cast<int>(qMin<qint64>(value, kMaxRelativeDays));
    return true;
}

bool buildMappedTimeCondition(const TimeConstraint &constraint,
                              SmartDirEditorCondition *condition)
{
    SmartDirTimeCondition time;
    time.field = mapTimeField(constraint.timeField());

    switch (constraint.kind()) {
    case TimeConstraintKind::None:
        return false;
    case TimeConstraintKind::Preset:
        time.semantic = SmartDirTimeSemantic::Calendar;
        if (!mapPreset(constraint.preset(), &time.calendar))
            return false;
        break;
    case TimeConstraintKind::Custom:
        time.semantic = SmartDirTimeSemantic::Fixed;
        time.start = constraint.customStart();
        time.end = constraint.customEnd();
        // SemanticQueryBuilder keeps TimeRangeFilter's default half-open
        // upper bound for custom ranges.
        time.includeLower = true;
        time.includeUpper = false;
        if (!time.start.isValid() || !time.end.isValid() || time.start > time.end)
            return false;
        break;
    case TimeConstraintKind::Relative: {
        int days = 0;
        const int value = constraint.relativeValue();
        const TimeUnit unit = constraint.relativeUnit();
        if (value > 0) {
            // Minutes and hours are below the day granularity: ignore them.
            if (!relativeDaysFromUnit(value, unit, &days))
                return false;
            time.semantic = SmartDirTimeSemantic::Relative;
            time.durationValue = days;
            break;
        }
        if (mapRollingRelativeRange(constraint.customStart(),
                                    constraint.customEnd(), &time)) {
            // rolling relative duration derived from libdfm6-search bounds
            break;
        }
        // Static phrases anchored at "now" whose span is not a whole number
        // of days (e.g. 刚才 = 2 hours) are ignored as sub-day durations.
        const QDateTime start = constraint.customStart();
        const QDateTime end = constraint.customEnd();
        if (start.isValid() && end.isValid()
            && qAbs(end.msecsTo(QDateTime::currentDateTime())) <= 5000)
            return false;
        time.semantic = SmartDirTimeSemantic::Fixed;
        time.start = start;
        time.end = end;
        time.includeLower = true;
        time.includeUpper = false;
        if (!time.start.isValid() || !time.end.isValid() || time.start > time.end)
            return false;
        break;
    }
    }

    *condition = SmartDirEditorCondition::makeTime(time);
    return true;
}

}   // namespace

SmartDirEditorCondition SmartDirEditorCondition::makeKeyword(const QStringList &keywords)
{
    SmartDirEditorCondition condition;
    condition.dimension = SmartDirEditorDimension::Keyword;
    condition.keywords = keywords;
    return condition;
}

SmartDirEditorCondition SmartDirEditorCondition::makeFileType(const QStringList &fileTypes,
                                                              const QStringList &extensions)
{
    SmartDirEditorCondition condition;
    condition.dimension = SmartDirEditorDimension::FileType;
    condition.fileTypes = fileTypes;
    condition.extensions = extensions;
    condition.customExtensionsEnabled = !extensions.isEmpty();
    return condition;
}

SmartDirEditorCondition SmartDirEditorCondition::makeTime(const SmartDirTimeCondition &time)
{
    SmartDirEditorCondition condition;
    condition.dimension = SmartDirEditorDimension::Time;
    condition.timeSelected = true;
    condition.time = time;
    return condition;
}

SmartDirEditorCondition SmartDirEditorCondition::makeEmptyTime(SmartDirTimeField field)
{
    SmartDirEditorCondition condition;
    condition.dimension = SmartDirEditorDimension::Time;
    condition.timeSelected = false;
    condition.time.field = field;
    condition.time.semantic = SmartDirTimeSemantic::Calendar;
    condition.time.calendar = SmartDirCalendar::Today;
    condition.time.durationValue = 30;
    return condition;
}

SmartDirEditorCondition SmartDirEditorCondition::makeLocation(const QList<SmartDirRoot> &roots)
{
    SmartDirEditorCondition condition;
    condition.dimension = SmartDirEditorDimension::Location;
    condition.roots = roots;
    return condition;
}

SmartDirEditorCondition SmartDirEditorCondition::makeSize(SmartDirSizeOperator op)
{
    SmartDirEditorCondition condition;
    condition.dimension = SmartDirEditorDimension::Size;
    condition.sizeOperator = op;
    return condition;
}

QStringList SmartDirEditorModel::defaultTargets()
{
    return { QStringLiteral("fileName"), QStringLiteral("content"), QStringLiteral("ocr") };
}

QStringList SmartDirEditorModel::deriveImplicitTargets(const QList<SmartDirEditorCondition> &conditions,
                                                       bool hiddenOnly,
                                                       SmartDirEntryKind entryKind)
{
    const QStringList fileNameOnly { QStringLiteral("fileName") };
    if (hiddenOnly || entryKind == SmartDirEntryKind::DirectoriesOnly)
        return fileNameOnly;

    bool hasKeyword = false;
    QStringList fileTypes;
    QStringList rawExtensions;
    for (const SmartDirEditorCondition &condition : conditions) {
        if (condition.dimension == SmartDirEditorDimension::Keyword) {
            for (const QString &keyword : condition.keywords) {
                if (!keyword.trimmed().isEmpty())
                    hasKeyword = true;
            }
        } else if (condition.dimension == SmartDirEditorDimension::FileType) {
            for (const QString &type : condition.fileTypes) {
                if (!fileTypes.contains(type))
                    fileTypes.append(type);
            }
            rawExtensions.append(condition.extensions);
            for (auto it = condition.typeExtensionSelections.cbegin();
                 it != condition.typeExtensionSelections.cend(); ++it) {
                if (!condition.fileTypes.contains(it.key()))
                    rawExtensions.append(it.value());
            }
        }
    }
    if (!hasKeyword)
        return fileNameOnly;

    const QStringList extensions = SmartDirTypeExtensions::normalizeExtensions(rawExtensions);
    const QStringList imageTypes { QStringLiteral("image") };
    const QStringList documentTypes { QStringLiteral("word"), QStringLiteral("pdf"),
                                      QStringLiteral("excel"), QStringLiteral("ppt"),
                                      QStringLiteral("document"), QStringLiteral("spreadsheet"),
                                      QStringLiteral("presentation") };

    const auto extensionSetFor = [](const QStringList &types) {
        QStringList values;
        for (const QString &type : types)
            values.append(SmartDirTypeExtensions::extensionsFor(type));
        return SmartDirTypeExtensions::normalizeExtensions(values);
    };
    const auto extensionsWithin = [&extensions](const QStringList &allowed) {
        for (const QString &extension : extensions) {
            if (!allowed.contains(extension))
                return false;
        }
        return true;
    };

    if (!fileTypes.isEmpty()) {
        const bool allImage = std::all_of(fileTypes.cbegin(), fileTypes.cend(),
                                          [&imageTypes](const QString &type) {
                                              return imageTypes.contains(type);
                                          });
        if (allImage && extensionsWithin(extensionSetFor(imageTypes)))
            return { QStringLiteral("fileName"), QStringLiteral("ocr") };

        const bool allDocument = std::all_of(fileTypes.cbegin(), fileTypes.cend(),
                                             [&documentTypes](const QString &type) {
                                                 return documentTypes.contains(type);
                                             });
        if (allDocument && extensionsWithin(extensionSetFor(documentTypes)))
            return { QStringLiteral("fileName"), QStringLiteral("content") };
        return defaultTargets();
    }

    if (!extensions.isEmpty()) {
        if (extensionsWithin(extensionSetFor(imageTypes)))
            return { QStringLiteral("fileName"), QStringLiteral("ocr") };
        if (extensionsWithin(extensionSetFor(documentTypes)))
            return { QStringLiteral("fileName"), QStringLiteral("content") };
    }
    return defaultTargets();
}

QString SmartDirEditorModel::generateRuleId()
{
    return QStringLiteral("sd-")
            + QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QString SmartDirEditorModel::dimensionLabel(SmartDirEditorDimension dimension)
{
    switch (dimension) {
    case SmartDirEditorDimension::Keyword:
        return tr("Keyword");
    case SmartDirEditorDimension::FileType:
        return tr("File type");
    case SmartDirEditorDimension::Time:
        return tr("Time");
    case SmartDirEditorDimension::Location:
        return tr("Location");
    case SmartDirEditorDimension::Size:
        return tr("Size");
    }
    return QString();
}

QString SmartDirEditorModel::typeLabel(const QString &type)
{
    static const QHash<QString, QString> names {
        { QStringLiteral("word"), tr("Word document") },
        { QStringLiteral("pdf"), tr("PDF document") },
        { QStringLiteral("excel"), tr("Excel spreadsheet") },
        { QStringLiteral("ppt"), tr("PPT presentation") },
        { QStringLiteral("document"), tr("Documents") },
        { QStringLiteral("spreadsheet"), tr("Spreadsheets") },
        { QStringLiteral("presentation"), tr("Presentations") },
        { QStringLiteral("image"), tr("Images") },
        { QStringLiteral("video"), tr("Videos") },
        { QStringLiteral("audio"), tr("Audio") },
        { QStringLiteral("archive"), tr("Archives") },
        { QStringLiteral("application"), tr("Applications") },
        { QStringLiteral("design"), tr("Design files") }
    };
    return names.value(type, type);
}

QList<SmartDirTimeField> SmartDirEditorModel::timeFields()
{
    return { SmartDirTimeField::Modified, SmartDirTimeField::Created,
             SmartDirTimeField::Accessed, SmartDirTimeField::BirthOrModify };
}

QString SmartDirEditorModel::timeFieldLabel(SmartDirTimeField field)
{
    switch (field) {
    case SmartDirTimeField::Created:
        return tr("Created");
    case SmartDirTimeField::Modified:
        return tr("Modified");
    case SmartDirTimeField::Accessed:
        return tr("Accessed");
    case SmartDirTimeField::BirthOrModify:
        return tr("Created or modified");
    }
    return tr("Modified");
}

QString SmartDirEditorModel::calendarLabel(SmartDirCalendar calendar)
{
    switch (calendar) {
    case SmartDirCalendar::Today:
        return tr("Today");
    case SmartDirCalendar::Yesterday:
        return tr("Yesterday");
    case SmartDirCalendar::DayBeforeYesterday:
        return tr("Day before yesterday");
    case SmartDirCalendar::ThisWeek:
        return tr("This week");
    case SmartDirCalendar::LastWeek:
        return tr("Last week");
    case SmartDirCalendar::ThisMonth:
        return tr("This month");
    case SmartDirCalendar::LastMonth:
        return tr("Last month");
    case SmartDirCalendar::ThisYear:
        return tr("This year");
    case SmartDirCalendar::LastYear:
        return tr("Last year");
    }
    return QString();
}

bool SmartDirEditorModel::isAvailableRootPath(const QString &path)
{
    const QString cleaned = QDir::cleanPath(path);
    if (cleaned.isEmpty() || !QDir::isAbsolutePath(cleaned))
        return false;

    const QFileInfo info(cleaned);
    if (!info.exists() || !info.isDir() || !info.isReadable())
        return false;
    if (DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMountOrContains(
                QUrl::fromLocalFile(cleaned))) {
        return false;
    }

    const QString trashDir = QDir::cleanPath(
            QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
            + QStringLiteral("/Trash"));
    if (!trashDir.isEmpty()
        && (cleaned == trashDir
            || cleaned.startsWith(trashDir + QLatin1Char('/')))) {
        return false;
    }

    const QString legacyTrash = QDir::cleanPath(
            QDir::homePath() + QStringLiteral("/.Trash"));
    if (cleaned == legacyTrash
        || cleaned.startsWith(legacyTrash + QLatin1Char('/'))) {
        return false;
    }
    return true;
}

QString SmartDirEditorModel::pathLabel(const QUrl &url)
{
    if (!url.isLocalFile())
        return url.toString();

    const QString path = trimmedPath(url.toLocalFile());
    const QString home = trimmedPath(QDir::homePath());
    if (path == home)
        return tr("Home");

    const QList<QPair<QStandardPaths::StandardLocation, const char *>> standardLocations {
        { QStandardPaths::DesktopLocation, "Desktop" },
        { QStandardPaths::DownloadLocation, "Downloads" },
        { QStandardPaths::DocumentsLocation, "Documents" },
        { QStandardPaths::PicturesLocation, "Pictures" }
    };
    for (const auto &entry : standardLocations) {
        const QString candidate = trimmedPath(QStandardPaths::writableLocation(entry.first));
        if (!candidate.isEmpty() && candidate == path)
            return tr(entry.second);
    }

    const QFileInfo info(path);
    const QString name = info.fileName();
    return name.isEmpty() ? path : name;
}

QString SmartDirEditorModel::conditionSummary(const SmartDirEditorCondition &condition)
{
    switch (condition.dimension) {
    case SmartDirEditorDimension::Keyword: {
        QStringList visible = condition.keywords.mid(0, 2);
        if (condition.keywords.size() > 2)
            visible.append(QStringLiteral("+%1").arg(condition.keywords.size() - 2));
        return visible.join(QLatin1Char(' '));
    }
    case SmartDirEditorDimension::FileType: {
        QStringList items;
        for (const QString &type : condition.fileTypes)
            items.append(typeLabel(type));
        for (auto it = condition.typeExtensionSelections.cbegin();
             it != condition.typeExtensionSelections.cend(); ++it) {
            if (condition.fileTypes.contains(it.key()))
                continue;
            for (const QString &extension : it.value())
                items.append(extension.toUpper());
        }
        for (const QString &extension : condition.extensions)
            items.append(extension.toUpper());
        QStringList visible = items.mid(0, 2);
        if (items.size() > 2)
            visible.append(QStringLiteral("+%1").arg(items.size() - 2));
        return visible.join(QStringLiteral(", "));
    }
    case SmartDirEditorDimension::Time: {
        const QString value = timeValueSummary(condition);
        if (value.isEmpty())
            return QString();
        return QStringLiteral("%1 %2").arg(value, timeFieldLabel(condition.time.field));
    }
    case SmartDirEditorDimension::Location: {
        if (condition.roots.isEmpty())
            return QString();
        QStringList labels;
        for (const SmartDirRoot &root : condition.roots.mid(0, 2))
            labels.append(pathLabel(root.url));
        if (condition.roots.size() > 2)
            labels.append(QStringLiteral("+%1").arg(condition.roots.size() - 2));
        return labels.join(QStringLiteral(", "));
    }
    case SmartDirEditorDimension::Size: {
        switch (condition.sizeOperator) {
        case SmartDirSizeOperator::GreaterThan:
            return condition.sizeMin.has_value()
                    ? QStringLiteral("%1 %2")
                            .arg(condition.sizeMinInclusive ? QStringLiteral("≥")
                                                            : QStringLiteral(">"),
                                 formatByteSize(condition.sizeMin.value()))
                    : QString();
        case SmartDirSizeOperator::LessThan:
            return condition.sizeMax.has_value()
                    ? QStringLiteral("%1 %2")
                            .arg(condition.sizeMaxInclusive ? QStringLiteral("≤")
                                                            : QStringLiteral("<"),
                                 formatByteSize(condition.sizeMax.value()))
                    : QString();
        case SmartDirSizeOperator::Between:
            if (condition.sizeMin.has_value() && condition.sizeMax.has_value())
                return QStringLiteral("%1 – %2")
                        .arg(formatByteSize(condition.sizeMin.value()),
                             formatByteSize(condition.sizeMax.value()));
            return QString();
        }
        break;
    }
    }
    return QString();
}

QString SmartDirEditorModel::autoName(const QString &description,
                                      const QList<SmartDirEditorCondition> &conditions)
{
    const QString trimmed = description.trimmed();
    if (!trimmed.isEmpty())
        return trimmed.left(kMaxSmartDirNameLength);

    QStringList parts;
    for (const SmartDirEditorCondition &condition : conditions) {
        if (!conditionComplete(condition))
            continue;
        const QString summary = conditionSummary(condition);
        if (!summary.isEmpty())
            parts.append(summary);
        if (parts.size() >= 3)
            break;
    }

    if (parts.isEmpty())
        return tr("Smart Directory");
    return parts.join(QStringLiteral(" · ")).left(kMaxSmartDirNameLength);
}

bool SmartDirEditorModel::conditionComplete(const SmartDirEditorCondition &condition, QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };

    switch (condition.dimension) {
    case SmartDirEditorDimension::Keyword:
        for (const QString &keyword : condition.keywords) {
            if (!keyword.trimmed().isEmpty())
                return true;
        }
        return fail(tr("Enter at least one keyword."));
    case SmartDirEditorDimension::FileType:
        if (!condition.fileTypes.isEmpty() || !condition.extensions.isEmpty())
            return true;
        for (auto it = condition.typeExtensionSelections.cbegin();
             it != condition.typeExtensionSelections.cend(); ++it) {
            if (!condition.fileTypes.contains(it.key()) && !it.value().isEmpty())
                return true;
        }
        return fail(tr("Select at least one file type."));
    case SmartDirEditorDimension::Time:
        if (!condition.timeSelected)
            return fail(tr("Select a time range."));
        switch (condition.time.semantic) {
        case SmartDirTimeSemantic::Calendar:
            return true;
        case SmartDirTimeSemantic::Relative:
            if (condition.time.durationValue >= 1 && condition.time.durationValue <= kMaxRelativeDays)
                return true;
            return fail(tr("Enter a valid number of days between 1 and %1.").arg(kMaxRelativeDays));
        case SmartDirTimeSemantic::Fixed: {
            const bool hasStart = condition.time.start.isValid();
            const bool hasEnd = condition.time.end.isValid();
            if (!hasStart && !hasEnd)
                return fail(tr("Select at least a start or end date."));
            if (hasStart && hasEnd && condition.time.start > condition.time.end)
                return fail(tr("Start date must not be later than end date."));
            return true;
        }
        }
        return fail(tr("Select a time range."));
    case SmartDirEditorDimension::Location:
        if (condition.locationInvalid)
            return fail(condition.locationInvalidMessage.isEmpty()
                                ? tr("The selected directory does not exist or is not accessible. "
                                     "Select another local directory.")
                                : condition.locationInvalidMessage);
        if (condition.roots.isEmpty())
            return fail(tr("Select a location."));
        for (const SmartDirRoot &root : condition.roots) {
            if (!SmartDirDefinition::isLocalAbsoluteUrl(root.url)
                || !isAvailableRootPath(root.url.toLocalFile())) {
                return fail(tr("The selected directory does not exist or is not accessible. "
                               "Select another local directory."));
            }
        }
        return true;
    case SmartDirEditorDimension::Size:
        switch (condition.sizeOperator) {
        case SmartDirSizeOperator::GreaterThan:
            if (condition.sizeMin.has_value() && condition.sizeMin.value() > 0)
                return true;
            return fail(tr("Enter a value greater than 0."));
        case SmartDirSizeOperator::LessThan:
            if (condition.sizeMax.has_value() && condition.sizeMax.value() > 0)
                return true;
            return fail(tr("Enter a value greater than 0."));
        case SmartDirSizeOperator::Between: {
            const bool minValid = condition.sizeMin.has_value()
                    && (condition.sizeMin.value() > 0
                        || (condition.sizeZeroMinAllowed && condition.sizeMin.value() == 0));
            if (!condition.sizeMin.has_value() || !condition.sizeMax.has_value()
                || !minValid || condition.sizeMax.value() <= 0) {
                return fail(tr("Enter a value greater than 0."));
            }
            if (condition.sizeMax.value() <= condition.sizeMin.value())
                return fail(tr("Size upper limit must be greater than the lower limit."));
            return true;
        }
        }
        return fail(tr("Enter a value greater than 0."));
    }
    return fail(tr("Invalid condition."));
}

QString SmartDirEditorModel::descriptionError(const QString &description,
                                               int maxDescriptionLength)
{
    if (maxDescriptionLength > 0
        && description.trimmed().size() > maxDescriptionLength) {
        return tr("The description must not exceed %1 characters.").arg(maxDescriptionLength);
    }
    return QString();
}

QString SmartDirEditorModel::nameError(const SmartDirEditorState &state)
{
    if (state.name.isEmpty())
        return tr("Enter a directory name.");
    const QString trimmed = state.name.trimmed();
    if (trimmed.isEmpty())
        return tr("The name cannot contain only whitespace.");
    if (trimmed.size() > kMaxSmartDirNameLength)
        return tr("The name must not exceed 64 characters.");
    return QString();
}

SmartDirMappedIntent SmartDirEditorModel::mapDescription(const QString &description)
{
    SmartDirMappedIntent result;
    result.targets = defaultTargets();

    const QString input = description.trimmed();
    if (input.isEmpty())
        return result;

    ParsedIntent intent;
    try {
        SemanticSearcher searcher;
        intent = searcher.parseIntent(input);
    } catch (...) {
        // Unsupported/failed semantic parsing falls back silently to a plain
        // keyword search.
        result.conditions.append(SmartDirEditorCondition::makeKeyword({ input }));
        return result;
    }

    switch (intent.entryKind()) {
    case SearchEntryKind::Any:
        result.entryKind = SmartDirEntryKind::Any;
        break;
    case SearchEntryKind::FilesOnly:
        result.entryKind = SmartDirEntryKind::FilesOnly;
        break;
    case SearchEntryKind::DirectoriesOnly:
        result.entryKind = SmartDirEntryKind::DirectoriesOnly;
        break;
    }

    result.hiddenOnly = intent.hiddenOnly();
    result.includeHidden = intent.includeHidden() || intent.hiddenOnly();

    QStringList keywords;
    for (const QString &source : intent.keywords())
        appendUnique(&keywords, source.trimmed());
    if (!keywords.isEmpty())
        result.conditions.append(SmartDirEditorCondition::makeKeyword(keywords));

    QStringList extensions = normalizedExtensions(intent.fileExtensions());
    QStringList fileTypes;
    if (!extensions.isEmpty()) {
        fileTypes = SmartDirTypeExtensions::typesForExtensions(extensions);
        if (!fileTypes.isEmpty()) {
            QStringList coveredExtensions;
            for (const QString &type : fileTypes)
                coveredExtensions.append(SmartDirTypeExtensions::extensionsFor(type));
            coveredExtensions = normalizedExtensions(coveredExtensions);

            QStringList leftovers;
            for (const QString &extension : extensions) {
                if (!coveredExtensions.contains(extension))
                    leftovers.append(extension);
            }
            extensions = leftovers;
        }
    }
    if (!fileTypes.isEmpty() || !extensions.isEmpty()) {
        result.conditions.append(
                SmartDirEditorCondition::makeFileType(fileTypes, extensions));
    }

    SmartDirEditorCondition timeCondition;
    if (intent.timeConstraint().isValid()
        && buildMappedTimeCondition(intent.timeConstraint(), &timeCondition)) {
        result.conditions.append(timeCondition);
    }

    QList<SmartDirRoot> roots;
    for (const QString &path : intent.searchDirectories()) {
        if (path.isEmpty())
            continue;
        const QString cleaned = QDir::cleanPath(path);
        if (!isAvailableRootPath(cleaned))
            continue;
        const QUrl url = QUrl::fromLocalFile(cleaned);
        bool exists = false;
        for (const SmartDirRoot &root : roots) {
            if (root.url == url) {
                exists = true;
                break;
            }
        }
        if (!exists)
            roots.append(SmartDirRoot { url, true });
    }
    if (!roots.isEmpty())
        result.conditions.append(SmartDirEditorCondition::makeLocation(roots));

    if (intent.sizeConstraint().isValid()) {
        const SizeConstraint &size = intent.sizeConstraint();
        const qint64 min = size.minSize();
        const qint64 max = size.maxSize();
        SmartDirEditorCondition sizeCondition;
        bool hasSize = false;
        if (min > 0 && max > 0) {
            sizeCondition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
            sizeCondition.sizeMin = min;
            sizeCondition.sizeMax = max;
            sizeCondition.sizeMinInclusive = size.includeLower();
            sizeCondition.sizeMaxInclusive = size.includeUpper();
            hasSize = true;
        } else if (min > 0) {
            sizeCondition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::GreaterThan);
            sizeCondition.sizeMin = min;
            sizeCondition.sizeMinInclusive = size.includeLower();
            hasSize = true;
        } else if (max > 0) {
            sizeCondition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::LessThan);
            sizeCondition.sizeMax = max;
            sizeCondition.sizeMaxInclusive = size.includeUpper();
            hasSize = true;
        }
        if (hasSize)
            result.conditions.append(sizeCondition);
    }

    // Mirror SemanticQueryBuilder's target selection from public ParsedIntent.
    const SearchTarget effectiveTarget = intent.searchTarget();
    if (intent.entryKind() == SearchEntryKind::DirectoriesOnly) {
        result.targets = { QStringLiteral("fileName") };
    } else if (effectiveTarget == SearchTarget::FileNameOnly) {
        result.targets = { QStringLiteral("fileName") };
    } else if (effectiveTarget == SearchTarget::ContentOnly) {
        result.targets = { QStringLiteral("content"), QStringLiteral("ocr") };
    } else {
        result.targets = defaultTargets();
    }

    if (result.conditions.isEmpty())
        result.conditions.append(SmartDirEditorCondition::makeKeyword({ input }));

    if (result.targets == defaultTargets()) {
        result.targets = deriveImplicitTargets(result.conditions, result.hiddenOnly,
                                               result.entryKind);
    }

    return result;
}

bool SmartDirEditorModel::validateState(const SmartDirEditorState &state,
                                        int maxDescriptionLength,
                                        QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };

    const QString descriptionProblem = descriptionError(state.description, maxDescriptionLength);
    if (!descriptionProblem.isEmpty())
        return fail(descriptionProblem);

    if (state.conditions.isEmpty())
        return fail(tr("Add at least one condition before saving."));

    QSet<int> timeFields;
    bool hasLocationCondition = false;
    for (const SmartDirEditorCondition &condition : state.conditions) {
        QString detail;
        if (!conditionComplete(condition, &detail))
            return fail(detail);
        if (condition.dimension == SmartDirEditorDimension::Time) {
            const int field = static_cast<int>(condition.time.field);
            if (timeFields.contains(field))
                return fail(tr("Only one condition per time field is allowed."));
            timeFields.insert(field);
        } else if (condition.dimension == SmartDirEditorDimension::Location) {
            hasLocationCondition = true;
        }
    }

    if (!hasLocationCondition && !isAvailableRootPath(QDir::homePath()))
        return fail(tr("Select at least one location."));

    if (state.targets.isEmpty())
        return fail(tr("Select at least one search target."));
    for (const QString &target : state.targets) {
        if (target != QLatin1String("fileName")
            && target != QLatin1String("content")
            && target != QLatin1String("ocr")) {
            return fail(tr("Unknown search target."));
        }
    }

    const QString nameProblem = nameError(state);
    if (!nameProblem.isEmpty())
        return fail(nameProblem);

    return true;
}

QList<SmartDirEditorCondition> SmartDirEditorModel::completeConditions(
        const QList<SmartDirEditorCondition> &conditions)
{
    QList<SmartDirEditorCondition> result;
    for (const SmartDirEditorCondition &condition : conditions) {
        if (conditionComplete(condition))
            result.append(condition);
    }
    return result;
}

bool SmartDirEditorModel::hasCompleteCondition(const QList<SmartDirEditorCondition> &conditions)
{
    for (const SmartDirEditorCondition &condition : conditions) {
        if (conditionComplete(condition))
            return true;
    }
    return false;
}

SmartDirEditorState SmartDirEditorModel::fromDefinition(const SmartDirDefinition &definition)
{
    SmartDirEditorState state;
    state.description = definition.description;
    state.name = definition.name;
    state.nameManuallyEdited = !definition.nameFollowsDescription;
    state.targets = definition.targets;
    state.entryKind = definition.entryKind;
    state.hiddenOnly = definition.hiddenOnly;
    state.includeHidden = definition.includeHidden;
    state.mimeCategories = definition.mimeCategories;
    state.excludeNamePatterns = definition.excludeNamePatterns;

    if (!definition.keywords.isEmpty())
        state.conditions.append(SmartDirEditorCondition::makeKeyword(definition.keywords));

    if (!definition.fileTypes.isEmpty() || !definition.extensions.isEmpty())
        state.conditions.append(
                SmartDirEditorCondition::makeFileType(definition.fileTypes,
                                                      definition.extensions));

    for (const SmartDirTimeCondition &time : definition.timeConditions)
        state.conditions.append(SmartDirEditorCondition::makeTime(time));

    if (!definition.roots.isEmpty())
        state.conditions.append(SmartDirEditorCondition::makeLocation(definition.roots));

    if (!definition.size.isUnbounded()) {
        SmartDirEditorCondition sizeCondition;
        if (definition.size.min.has_value() && definition.size.max.has_value()) {
            sizeCondition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::Between);
            sizeCondition.sizeMin = definition.size.min;
            sizeCondition.sizeMax = definition.size.max;
            sizeCondition.sizeMinInclusive = definition.size.minInclusive;
            sizeCondition.sizeMaxInclusive = definition.size.maxInclusive;
            sizeCondition.sizeZeroMinAllowed = definition.size.min.value() == 0;
        } else if (definition.size.min.has_value()) {
            sizeCondition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::GreaterThan);
            sizeCondition.sizeMin = definition.size.min;
            sizeCondition.sizeMinInclusive = definition.size.minInclusive;
        } else {
            sizeCondition = SmartDirEditorCondition::makeSize(SmartDirSizeOperator::LessThan);
            sizeCondition.sizeMax = definition.size.max;
            sizeCondition.sizeMaxInclusive = definition.size.maxInclusive;
        }
        state.conditions.append(sizeCondition);
    }

    return state;
}

SmartDirDefinition SmartDirEditorModel::buildDefinition(
        const SmartDirEditorState &state,
        const SmartDirEditorBuildOptions &options,
        const QList<SmartDirEditorCondition> *conditionsOverride,
        bool *ok)
{
    if (ok)
        *ok = false;

    const QList<SmartDirEditorCondition> conditions =
            conditionsOverride ? *conditionsOverride : state.conditions;
    const bool hadLocationCondition = std::any_of(
            state.conditions.cbegin(), state.conditions.cend(),
            [](const SmartDirEditorCondition &condition) {
                return condition.dimension == SmartDirEditorDimension::Location;
            });

    SmartDirDefinition definition;
    definition.kind = SmartDirKind::User;
    definition.id = options.id;
    definition.revision = options.revision;
    definition.description = state.description.trimmed();
    definition.name = state.name.trimmed();
    definition.nameFollowsDescription = options.nameFollowsDescription;
    definition.targets = state.targets;
    definition.entryKind = state.entryKind;
    definition.hiddenOnly = state.hiddenOnly;
    definition.includeHidden = state.includeHidden;
    definition.mimeCategories = state.mimeCategories;
    definition.excludeNamePatterns = state.excludeNamePatterns;
    if (!state.targetsExplicit && definition.targets == defaultTargets()) {
        definition.targets = deriveImplicitTargets(conditions, state.hiddenOnly,
                                                   state.entryKind);
    }

    if (definition.targets.isEmpty())
        return definition;

    const QDateTime now = QDateTime::currentDateTimeUtc();
    definition.createdAt = options.createdAt.isValid() ? options.createdAt : now;
    definition.updatedAt = options.updatedAt.isValid() ? options.updatedAt : now;

    bool hasCompleteCondition = false;
    bool sawLocation = false;
    QSet<int> timeFields;

    for (const SmartDirEditorCondition &condition : conditions) {
        if (!conditionComplete(condition))
            continue;
        hasCompleteCondition = true;

        switch (condition.dimension) {
        case SmartDirEditorDimension::Keyword:
            for (const QString &keyword : condition.keywords) {
                const QString cleaned = keyword.trimmed();
                if (!cleaned.isEmpty() && !definition.keywords.contains(cleaned))
                    definition.keywords.append(cleaned);
            }
            break;
        case SmartDirEditorDimension::FileType:
            for (const QString &type : condition.fileTypes) {
                if (!definition.fileTypes.contains(type))
                    definition.fileTypes.append(type);
            }
            for (const QString &extension : condition.extensions) {
                const QString cleaned = extension.trimmed().toLower();
                if (!cleaned.isEmpty() && !definition.extensions.contains(cleaned))
                    definition.extensions.append(cleaned);
            }
            for (auto it = condition.typeExtensionSelections.cbegin();
                 it != condition.typeExtensionSelections.cend(); ++it) {
                if (condition.fileTypes.contains(it.key()))
                    continue;
                for (const QString &extension : it.value()) {
                    const QString cleaned = extension.trimmed().toLower();
                    if (!cleaned.isEmpty() && !definition.extensions.contains(cleaned))
                        definition.extensions.append(cleaned);
                }
            }
            break;
        case SmartDirEditorDimension::Time: {
            const int field = static_cast<int>(condition.time.field);
            if (timeFields.contains(field))
                break;
            timeFields.insert(field);
            definition.timeConditions.append(condition.time);
            break;
        }
        case SmartDirEditorDimension::Location:
            if (!sawLocation) {
                definition.roots = condition.roots;
                sawLocation = true;
            }
            break;
        case SmartDirEditorDimension::Size:
            switch (condition.sizeOperator) {
            case SmartDirSizeOperator::GreaterThan:
                definition.size.min = condition.sizeMin;
                definition.size.max.reset();
                definition.size.minInclusive = condition.sizeMinInclusive;
                definition.size.maxInclusive = true;
                break;
            case SmartDirSizeOperator::LessThan:
                definition.size.min.reset();
                definition.size.max = condition.sizeMax;
                definition.size.minInclusive = true;
                definition.size.maxInclusive = condition.sizeMaxInclusive;
                break;
            case SmartDirSizeOperator::Between:
                definition.size.min = condition.sizeMin;
                definition.size.max = condition.sizeMax;
                definition.size.minInclusive = condition.sizeMinInclusive;
                definition.size.maxInclusive = condition.sizeMaxInclusive;
                break;
            }
            break;
        }
    }

    if (!hasCompleteCondition)
        return definition;

    if (!sawLocation) {
        // A present-but-invalid location must block preview/save instead of
        // silently widening the search scope to home.
        if (hadLocationCondition)
            return definition;
        definition.roots = { SmartDirRoot { QUrl::fromLocalFile(QDir::homePath()), true } };
    }

    definition.normalize();
    if (ok)
        *ok = true;
    return definition;
}

QString SmartDirEditorModel::querySignature(const SmartDirDefinition &definition)
{
    QJsonObject object = definition.toJson();
    for (const QString &key : { QStringLiteral("id"), QStringLiteral("name"),
                                QStringLiteral("description"),
                                QStringLiteral("nameFollowsDescription"),
                                QStringLiteral("revision"),
                                QStringLiteral("createdAt"),
                                QStringLiteral("updatedAt"),
                                QStringLiteral("kind"),
                                QStringLiteral("schemaVersion"),
                                QStringLiteral("order") }) {
        object.remove(key);
    }
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}
