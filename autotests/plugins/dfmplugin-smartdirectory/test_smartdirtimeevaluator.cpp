// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdirtimeevaluator.h"

#include <QDateTime>
#include <QLocale>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

QDateTime localDateTime(int y, int mo, int d, int h = 0, int mi = 0)
{
    return QDateTime(QDate(y, mo, d), QTime(h, mi, 0));
}

SmartDirTimeCondition calendarCondition(SmartDirCalendar calendar)
{
    SmartDirTimeCondition condition;
    condition.semantic = SmartDirTimeSemantic::Calendar;
    condition.calendar = calendar;
    return condition;
}

SmartDirTimeCondition relativeDaysCondition(int value)
{
    SmartDirTimeCondition condition;
    condition.semantic = SmartDirTimeSemantic::Relative;
    condition.durationValue = value;
    return condition;
}

}   // namespace

TEST(SmartDirTimeEvaluatorTest, CalendarRanges)
{
    const QDateTime now = localDateTime(2026, 12, 10, 15, 30);   // Thursday

    const auto today = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::Today), now);
    ASSERT_TRUE(today.has_value());
    EXPECT_EQ(today->start, localDateTime(2026, 12, 10));
    EXPECT_EQ(today->end, localDateTime(2026, 12, 11));
    EXPECT_TRUE(today->includeLower);
    EXPECT_TRUE(today->includeUpper);

    const auto yesterday = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::Yesterday), now);
    ASSERT_TRUE(yesterday.has_value());
    EXPECT_EQ(yesterday->start, localDateTime(2026, 12, 9));
    EXPECT_EQ(yesterday->end, localDateTime(2026, 12, 10));
    EXPECT_TRUE(yesterday->includeUpper);

    // Advanced-filter presets use the system's first day of week and end at
    // the next midnight instead of a whole calendar period.
    int dayDistance = QDate(2026, 12, 10).dayOfWeek() - QLocale::system().firstDayOfWeek();
    if (dayDistance < 0)
        dayDistance += 7;
    const QDate weekStart = QDate(2026, 12, 10).addDays(-dayDistance);
    const auto thisWeek = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::ThisWeek), now);
    ASSERT_TRUE(thisWeek.has_value());
    EXPECT_EQ(thisWeek->start, weekStart.startOfDay());
    EXPECT_EQ(thisWeek->end, localDateTime(2026, 12, 11));
    EXPECT_TRUE(thisWeek->includeUpper);

    const auto thisMonth = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::ThisMonth), now);
    ASSERT_TRUE(thisMonth.has_value());
    EXPECT_EQ(thisMonth->start, localDateTime(2026, 12, 1));
    EXPECT_EQ(thisMonth->end, localDateTime(2026, 12, 11));
    EXPECT_TRUE(thisMonth->includeUpper);

    const auto thisYear = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::ThisYear), now);
    ASSERT_TRUE(thisYear.has_value());
    EXPECT_EQ(thisYear->start, localDateTime(2026, 1, 1));
    EXPECT_EQ(thisYear->end, localDateTime(2026, 12, 11));
    EXPECT_TRUE(thisYear->includeUpper);

    const auto lastWeek = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::LastWeek), now);
    ASSERT_TRUE(lastWeek.has_value());
    EXPECT_EQ(lastWeek->end, weekStart.startOfDay());
    EXPECT_TRUE(lastWeek->includeUpper);

    const auto lastMonth = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::LastMonth), now);
    ASSERT_TRUE(lastMonth.has_value());
    EXPECT_EQ(lastMonth->start, localDateTime(2026, 11, 1));
    EXPECT_EQ(lastMonth->end, localDateTime(2026, 12, 1));
    EXPECT_TRUE(lastMonth->includeUpper);

    const auto lastYear = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::LastYear), now);
    ASSERT_TRUE(lastYear.has_value());
    EXPECT_EQ(lastYear->start, localDateTime(2025, 1, 1));
    EXPECT_EQ(lastYear->end, localDateTime(2026, 1, 1));
    EXPECT_TRUE(lastYear->includeUpper);

    // Not part of the advanced filter; existing semantic-aligned bounds stay.
    const auto dayBefore = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::DayBeforeYesterday), now);
    ASSERT_TRUE(dayBefore.has_value());
    EXPECT_EQ(dayBefore->start, localDateTime(2026, 12, 8));
    EXPECT_EQ(dayBefore->end, QDateTime(QDate(2026, 12, 8), QTime(23, 59, 59)));
    EXPECT_FALSE(dayBefore->includeUpper);
}

TEST(SmartDirTimeEvaluatorTest, RelativeRanges)
{
    const QDateTime now = localDateTime(2026, 12, 10, 15, 30);

    const auto days = SmartDirTimeEvaluator::resolve(
            relativeDaysCondition(3), now);
    ASSERT_TRUE(days.has_value());
    EXPECT_EQ(days->start, QDateTime(QDate(2026, 12, 7), QTime(15, 30)));
    EXPECT_EQ(days->end, now);
    EXPECT_TRUE(days->includeLower);
    EXPECT_FALSE(days->includeUpper);

    const auto monthDays = SmartDirTimeEvaluator::resolve(
            relativeDaysCondition(30), now);
    ASSERT_TRUE(monthDays.has_value());
    EXPECT_EQ(monthDays->start, localDateTime(2026, 11, 10, 15, 30));
    EXPECT_EQ(monthDays->end, now);

    const auto zeroDays = SmartDirTimeEvaluator::resolve(
            relativeDaysCondition(0), now);
    EXPECT_FALSE(zeroDays.has_value());
}

TEST(SmartDirTimeEvaluatorTest, FixedRangeKeepsBoundaries)
{
    SmartDirTimeCondition condition;
    condition.semantic = SmartDirTimeSemantic::Fixed;
    condition.start = localDateTime(2026, 11, 1);
    condition.end = localDateTime(2026, 12, 1);
    condition.includeLower = false;
    condition.includeUpper = true;

    const auto range = SmartDirTimeEvaluator::resolve(
            condition, localDateTime(2026, 12, 10));
    ASSERT_TRUE(range.has_value());
    EXPECT_EQ(range->start, condition.start);
    EXPECT_EQ(range->end, condition.end);
    EXPECT_FALSE(range->includeLower);
    EXPECT_TRUE(range->includeUpper);
}

TEST(SmartDirTimeEvaluatorTest, InvalidFixedRangeRejected)
{
    SmartDirTimeCondition condition;
    condition.semantic = SmartDirTimeSemantic::Fixed;
    condition.start = localDateTime(2026, 12, 2);
    condition.end = localDateTime(2026, 12, 1);

    QString error;
    EXPECT_FALSE(SmartDirTimeEvaluator::resolve(condition,
                                               localDateTime(2026, 12, 10), &error)
                         .has_value());
    EXPECT_FALSE(error.isEmpty());
}

TEST(SmartDirTimeEvaluatorTest, OneSidedFixedRangeKeepsOpenBoundary)
{
    SmartDirTimeCondition startOnly;
    startOnly.semantic = SmartDirTimeSemantic::Fixed;
    startOnly.start = localDateTime(2026, 11, 1);
    startOnly.includeLower = true;
    startOnly.includeUpper = true;
    const auto startRange = SmartDirTimeEvaluator::resolve(
            startOnly, localDateTime(2026, 12, 10));
    ASSERT_TRUE(startRange.has_value());
    EXPECT_EQ(startRange->start, startOnly.start);
    EXPECT_FALSE(startRange->end.isValid());

    SmartDirTimeCondition endOnly;
    endOnly.semantic = SmartDirTimeSemantic::Fixed;
    endOnly.end = localDateTime(2026, 12, 1);
    endOnly.includeLower = true;
    endOnly.includeUpper = true;
    const auto endRange = SmartDirTimeEvaluator::resolve(
            endOnly, localDateTime(2026, 12, 10));
    ASSERT_TRUE(endRange.has_value());
    EXPECT_FALSE(endRange->start.isValid());
    EXPECT_EQ(endRange->end, endOnly.end);

    SmartDirTimeCondition bothEmpty;
    bothEmpty.semantic = SmartDirTimeSemantic::Fixed;
    EXPECT_FALSE(SmartDirTimeEvaluator::resolve(
                         bothEmpty, localDateTime(2026, 12, 10))
                         .has_value());
}

TEST(SmartDirTimeEvaluatorTest, MapsAllTimeFieldsToSearchFields)
{
    EXPECT_EQ(SmartDirTimeEvaluator::searchField(SmartDirTimeField::Created),
              DFMSEARCH::TimeField::BirthTime);
    EXPECT_EQ(SmartDirTimeEvaluator::searchField(SmartDirTimeField::Modified),
              DFMSEARCH::TimeField::ModifyTime);
    EXPECT_EQ(SmartDirTimeEvaluator::searchField(SmartDirTimeField::Accessed),
              DFMSEARCH::TimeField::AccessTime);
    EXPECT_EQ(SmartDirTimeEvaluator::searchField(SmartDirTimeField::BirthOrModify),
              DFMSEARCH::TimeField::BirthOrModify);
}
