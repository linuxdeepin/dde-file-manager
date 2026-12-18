// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirtimeevaluator.h"

#include <QDate>
#include <QTime>

DPSMARTDIR_USE_NAMESPACE

namespace {

QDateTime localMidnight(const QDate &date)
{
    return QDateTime(date, QTime(0, 0, 0));
}

QDate firstOfMonth(const QDate &date)
{
    return QDate(date.year(), date.month(), 1);
}

QDate mondayOfWeek(const QDate &date)
{
    return date.addDays(-(date.dayOfWeek() - 1));
}

std::optional<SmartDirResolvedTimeRange> calendarRange(SmartDirCalendar calendar,
                                                       const QDateTime &now)
{
    const QDate today = now.date();
    SmartDirResolvedTimeRange range;

    switch (calendar) {
    case SmartDirCalendar::Today:
        range.start = localMidnight(today);
        range.end = localMidnight(today.addDays(1));
        break;
    case SmartDirCalendar::Yesterday:
        range.start = localMidnight(today.addDays(-1));
        range.end = localMidnight(today);
        break;
    case SmartDirCalendar::DayBeforeYesterday:
        range.start = localMidnight(today.addDays(-2));
        range.end = localMidnight(today.addDays(-1));
        break;
    case SmartDirCalendar::ThisWeek: {
        const QDate monday = mondayOfWeek(today);
        range.start = localMidnight(monday);
        range.end = localMidnight(monday.addDays(7));
        break;
    }
    case SmartDirCalendar::LastWeek: {
        const QDate monday = mondayOfWeek(today).addDays(-7);
        range.start = localMidnight(monday);
        range.end = localMidnight(monday.addDays(7));
        break;
    }
    case SmartDirCalendar::ThisMonth: {
        const QDate first = firstOfMonth(today);
        range.start = localMidnight(first);
        range.end = localMidnight(first.addMonths(1));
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
        range.end = localMidnight(first.addYears(1));
        break;
    }
    case SmartDirCalendar::LastYear: {
        const QDate first(today.year() - 1, 1, 1);
        range.start = localMidnight(first);
        range.end = localMidnight(first.addYears(1));
        break;
    }
    }

    range.includeLower = true;
    range.includeUpper = true;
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
    range.includeUpper = true;

    const QDate today = now.date();
    switch (condition.durationUnit) {
    case SmartDirTimeUnit::Day:
        range.start = localMidnight(today.addDays(-condition.durationValue));
        break;
    case SmartDirTimeUnit::Week:
        range.start = localMidnight(mondayOfWeek(today).addDays(-condition.durationValue * 7));
        break;
    case SmartDirTimeUnit::Month:
        range.start = localMidnight(firstOfMonth(today).addMonths(-condition.durationValue));
        break;
    case SmartDirTimeUnit::Year:
        range.start = localMidnight(QDate(today.year() - condition.durationValue, 1, 1));
        break;
    }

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
        if (!condition.start.isValid() || !condition.end.isValid()
            || condition.start > condition.end) {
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
    }
    return DFMSEARCH::TimeField::ModifyTime;
}
