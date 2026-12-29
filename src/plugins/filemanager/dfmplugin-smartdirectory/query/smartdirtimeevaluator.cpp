// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirtimeevaluator.h"

#include <QDate>
#include <QLocale>
#include <QTime>

DPSMARTDIR_USE_NAMESPACE

namespace {

QDateTime localMidnight(const QDate &date)
{
    return date.startOfDay();
}

QDate firstOfMonth(const QDate &date)
{
    return QDate(date.year(), date.month(), 1);
}

int dayDistanceFromWeekStart(const QDate &date)
{
    int distance = date.dayOfWeek() - QLocale::system().firstDayOfWeek();
    if (distance < 0)
        distance += 7;
    return distance;
}

std::optional<SmartDirResolvedTimeRange> calendarRange(SmartDirCalendar calendar,
                                                       const QDateTime &now)
{
    const QDate today = now.date();
    const QDate tomorrow = today.addDays(1);
    SmartDirResolvedTimeRange range;
    range.includeLower = true;
    // The normal search filter treats both ends as inclusive; advance-filter
    // presets must reproduce its July-December current-period boundaries too.
    range.includeUpper = true;

    switch (calendar) {
    case SmartDirCalendar::Today:
        range.start = localMidnight(today);
        range.end = localMidnight(tomorrow);
        break;
    case SmartDirCalendar::Yesterday:
        range.start = localMidnight(today.addDays(-1));
        range.end = localMidnight(today);
        break;
    case SmartDirCalendar::DayBeforeYesterday: {
        // Matches SemanticQueryBuilder's custom preset bounds; not exposed by
        // the advanced filter and kept as-is.
        const QDate dayBefore = today.addDays(-2);
        range.start = localMidnight(dayBefore);
        range.end = QDateTime(dayBefore, QTime(23, 59, 59));
        range.includeUpper = false;
        break;
    }
    case SmartDirCalendar::ThisWeek: {
        const QDate weekStart = today.addDays(-dayDistanceFromWeekStart(today));
        range.start = localMidnight(weekStart);
        range.end = localMidnight(tomorrow);
        break;
    }
    case SmartDirCalendar::LastWeek: {
        const QDate weekStart = today.addDays(-dayDistanceFromWeekStart(today));
        range.start = localMidnight(weekStart.addDays(-7));
        range.end = localMidnight(weekStart);
        break;
    }
    case SmartDirCalendar::ThisMonth: {
        const QDate first = firstOfMonth(today);
        range.start = localMidnight(first);
        range.end = localMidnight(tomorrow);
        break;
    }
    case SmartDirCalendar::LastMonth: {
        const QDate first = firstOfMonth(today).addMonths(-1);
        range.start = localMidnight(first);
        range.end = localMidnight(first.addMonths(1));
        break;
    }
    case SmartDirCalendar::ThisYear: {
        const QDate first(today.year(), 1, 1);
        range.start = localMidnight(first);
        range.end = localMidnight(tomorrow);
        break;
    }
    case SmartDirCalendar::LastYear: {
        const QDate first(today.year() - 1, 1, 1);
        range.start = localMidnight(first);
        range.end = localMidnight(first.addYears(1));
        break;
    }
    }

    return range;
}

std::optional<SmartDirResolvedTimeRange> relativeRange(const SmartDirTimeCondition &condition,
                                                       const QDateTime &now)
{
    if (condition.durationValue <= 0)
        return std::nullopt;

    SmartDirResolvedTimeRange range;
    range.end = now;
    range.includeLower = true;
    range.includeUpper = false;

    // Mirrors dfm-search TimeExtractor::parseDynamicRelativeTime for days so
    // a stored natural-language condition resolves to the same window as
    // dfm-searcher: N days before now, to now.
    range.start = now.addSecs(-static_cast<qint64>(condition.durationValue) * 86400);
    return range;
}

}   // namespace

std::optional<SmartDirResolvedTimeRange> SmartDirTimeEvaluator::resolve(
        const SmartDirTimeCondition &condition,
        const QDateTime &now,
        QString *error)
{
    if (!now.isValid()) {
        if (error)
            *error = QStringLiteral("invalid time base");
        return std::nullopt;
    }

    switch (condition.semantic) {
    case SmartDirTimeSemantic::Calendar:
        return calendarRange(condition.calendar, now);
    case SmartDirTimeSemantic::Relative: {
        const auto range = relativeRange(condition, now);
        if (!range && error)
            *error = QStringLiteral("invalid relative time range");
        return range;
    }
    case SmartDirTimeSemantic::Fixed: {
        const bool hasStart = condition.start.isValid();
        const bool hasEnd = condition.end.isValid();
        if ((!hasStart && !hasEnd)
            || (hasStart && hasEnd && condition.start > condition.end)) {
            if (error)
                *error = QStringLiteral("invalid fixed time range");
            return std::nullopt;
        }

        SmartDirResolvedTimeRange range;
        range.start = condition.start;
        range.end = condition.end;
        range.includeLower = condition.includeLower;
        range.includeUpper = condition.includeUpper;
        return range;
    }
    }

    if (error)
        *error = QStringLiteral("unknown time semantic");
    return std::nullopt;
}

DFMSEARCH::TimeField SmartDirTimeEvaluator::searchField(SmartDirTimeField field)
{
    switch (field) {
    case SmartDirTimeField::Created:
        return DFMSEARCH::TimeField::BirthTime;
    case SmartDirTimeField::Modified:
        return DFMSEARCH::TimeField::ModifyTime;
    case SmartDirTimeField::Accessed:
        return DFMSEARCH::TimeField::AccessTime;
    case SmartDirTimeField::BirthOrModify:
        return DFMSEARCH::TimeField::BirthOrModify;
    }
    return DFMSEARCH::TimeField::ModifyTime;
}
