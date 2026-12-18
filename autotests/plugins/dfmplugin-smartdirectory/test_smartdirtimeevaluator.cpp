// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdirtimeevaluator.h"

#include <QDateTime>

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

SmartDirTimeCondition relativeCondition(int value, SmartDirTimeUnit unit)
{
    SmartDirTimeCondition condition;
    condition.semantic = SmartDirTimeSemantic::Relative;
    condition.durationValue = value;
    condition.durationUnit = unit;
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

    const auto yesterday = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::Yesterday), now);
    ASSERT_TRUE(yesterday.has_value());
    EXPECT_EQ(yesterday->start, localDateTime(2026, 12, 9));
    EXPECT_EQ(yesterday->end, localDateTime(2026, 12, 10));

    const auto thisWeek = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::ThisWeek), now);
    ASSERT_TRUE(thisWeek.has_value());
    EXPECT_EQ(thisWeek->start, localDateTime(2026, 12, 7));
    EXPECT_EQ(thisWeek->end, localDateTime(2026, 12, 14));

    const auto lastMonth = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::LastMonth), now);
    ASSERT_TRUE(lastMonth.has_value());
    EXPECT_EQ(lastMonth->start, localDateTime(2026, 11, 1));
    EXPECT_EQ(lastMonth->end, localDateTime(2026, 12, 1));

    const auto lastYear = SmartDirTimeEvaluator::resolve(
            calendarCondition(SmartDirCalendar::LastYear), now);
    ASSERT_TRUE(lastYear.has_value());
    EXPECT_EQ(lastYear->start, localDateTime(2025, 1, 1));
    EXPECT_EQ(lastYear->end, localDateTime(2026, 1, 1));
}

TEST(SmartDirTimeEvaluatorTest, RelativeRanges)
{
    const QDateTime now = localDateTime(2026, 12, 10, 15, 30);

    const auto days = SmartDirTimeEvaluator::resolve(
            relativeCondition(3, SmartDirTimeUnit::Day), now);
    ASSERT_TRUE(days.has_value());
    EXPECT_EQ(days->start, localDateTime(2026, 12, 7));
    EXPECT_EQ(days->end, now);

    const auto weeks = SmartDirTimeEvaluator::resolve(
            relativeCondition(1, SmartDirTimeUnit::Week), now);
    ASSERT_TRUE(weeks.has_value());
    EXPECT_EQ(weeks->start, localDateTime(2026, 11, 30));
    EXPECT_EQ(weeks->end, now);

    const auto months = SmartDirTimeEvaluator::resolve(
            relativeCondition(1, SmartDirTimeUnit::Month), now);
    ASSERT_TRUE(months.has_value());
    EXPECT_EQ(months->start, localDateTime(2026, 11, 1));
    EXPECT_EQ(months->end, now);

    const auto years = SmartDirTimeEvaluator::resolve(
            relativeCondition(1, SmartDirTimeUnit::Year), now);
    ASSERT_TRUE(years.has_value());
    EXPECT_EQ(years->start, localDateTime(2025, 1, 1));
    EXPECT_EQ(years->end, now);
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

TEST(SmartDirTimeEvaluatorTest, MapsAllTimeFieldsToSearchFields)
{
    EXPECT_EQ(SmartDirTimeEvaluator::searchField(SmartDirTimeField::Created),
              DFMSEARCH::TimeField::BirthTime);
    EXPECT_EQ(SmartDirTimeEvaluator::searchField(SmartDirTimeField::Modified),
              DFMSEARCH::TimeField::ModifyTime);
    EXPECT_EQ(SmartDirTimeEvaluator::searchField(SmartDirTimeField::Accessed),
              DFMSEARCH::TimeField::AccessTime);
}
