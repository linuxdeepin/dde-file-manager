// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "views/smartdirruletagbuilder.h"

#include <QDateTime>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

TEST(SmartDirRuleTagBuilderTest, BuildsTagsInStableOrder)
{
    SmartDirDefinition definition;
    definition.name = QStringLiteral("Rule");
    definition.keywords = { QStringLiteral("invoice"), QStringLiteral("receipt"),
                            QStringLiteral("tax") };
    definition.targets = { QStringLiteral("fileName"), QStringLiteral("content") };
    definition.fileTypes = { QStringLiteral("word"), QStringLiteral("image") };
    definition.extensions = { QStringLiteral("ofd"), QStringLiteral("xlsx") };

    SmartDirTimeCondition time;
    time.field = SmartDirTimeField::Modified;
    time.semantic = SmartDirTimeSemantic::Relative;
    time.durationValue = 30;
    time.durationUnit = SmartDirTimeUnit::Day;
    definition.timeConditions = { time };

    definition.roots = {
        { QUrl::fromLocalFile(QStringLiteral("/tmp/alpha")), true },
        { QUrl::fromLocalFile(QStringLiteral("/tmp/beta")), false }
    };
    definition.size.min = 500LL * 1024 * 1024;
    definition.size.minInclusive = false;

    const QList<SmartDirRuleTag> tags = SmartDirRuleTagBuilder::build(
            definition, QDateTime(QDate(2026, 12, 10), QTime(12, 0)));

    ASSERT_EQ(tags.size(), 5);
    EXPECT_TRUE(tags.at(0).text.contains(QStringLiteral("invoice")));
    EXPECT_TRUE(tags.at(0).text.contains(QStringLiteral("+1")));
    EXPECT_TRUE(tags.at(0).tooltip.contains(QStringLiteral("tax")));
    EXPECT_TRUE(tags.at(0).tooltip.contains(QStringLiteral("Search in")));

    EXPECT_TRUE(tags.at(1).text.contains(QStringLiteral("Word")));
    EXPECT_TRUE(tags.at(1).text.contains(QStringLiteral("Images")));
    EXPECT_TRUE(tags.at(1).text.contains(QStringLiteral("OFD")));
    EXPECT_TRUE(tags.at(1).text.contains(QStringLiteral("XLSX")));

    EXPECT_TRUE(tags.at(2).text.contains(QStringLiteral("30")));
    EXPECT_TRUE(tags.at(2).text.contains(QStringLiteral("modified")));

    EXPECT_TRUE(tags.at(3).text.contains(QStringLiteral("alpha")));
    EXPECT_TRUE(tags.at(3).text.contains(QStringLiteral("beta")));
    EXPECT_TRUE(tags.at(3).tooltip.contains(QStringLiteral("Current folder only")));

    EXPECT_TRUE(tags.at(4).text.contains(QStringLiteral("500")));
    EXPECT_TRUE(tags.at(4).text.contains(QStringLiteral("MB")));
}

TEST(SmartDirRuleTagBuilderTest, EmptyOptionalDimensionsProduceNoTags)
{
    SmartDirDefinition definition;
    definition.roots = { { QUrl::fromLocalFile(QStringLiteral("/tmp")), true } };

    const QList<SmartDirRuleTag> tags = SmartDirRuleTagBuilder::build(
            definition, QDateTime(QDate(2026, 12, 10), QTime(12, 0)));

    ASSERT_EQ(tags.size(), 1);
    EXPECT_TRUE(tags.first().text.contains(QStringLiteral("tmp")));
}
