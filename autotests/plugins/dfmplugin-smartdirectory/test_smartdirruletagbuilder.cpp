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
    EXPECT_EQ(tags.at(0).details.size(), 4);   // three keywords + search scope
    EXPECT_TRUE(tags.at(0).details.contains(QStringLiteral("tax")));

    // Types and extensions share the two-item budget: the third and fourth
    // entries are folded into +N, but stay available in tooltip/details.
    EXPECT_TRUE(tags.at(1).text.contains(QStringLiteral("Word")));
    EXPECT_TRUE(tags.at(1).text.contains(QStringLiteral("Images")));
    EXPECT_TRUE(tags.at(1).text.contains(QStringLiteral("+2")));
    EXPECT_FALSE(tags.at(1).text.contains(QStringLiteral("OFD")));
    EXPECT_FALSE(tags.at(1).text.contains(QStringLiteral("XLSX")));
    EXPECT_TRUE(tags.at(1).tooltip.contains(QStringLiteral("OFD")));
    EXPECT_TRUE(tags.at(1).tooltip.contains(QStringLiteral("XLSX")));
    EXPECT_EQ(tags.at(1).details.size(), 4);
    EXPECT_TRUE(tags.at(1).details.contains(QStringLiteral("OFD")));
    EXPECT_TRUE(tags.at(1).details.contains(QStringLiteral("XLSX")));

    EXPECT_TRUE(tags.at(2).text.contains(QStringLiteral("30")));
    EXPECT_TRUE(tags.at(2).text.contains(QStringLiteral("modified")));
    EXPECT_EQ(tags.at(2).details.size(), 4);   // phrase + range + mode + field

    EXPECT_TRUE(tags.at(3).text.contains(QStringLiteral("alpha")));
    EXPECT_TRUE(tags.at(3).text.contains(QStringLiteral("beta")));
    EXPECT_TRUE(tags.at(3).tooltip.contains(QStringLiteral("Current folder only")));
    EXPECT_EQ(tags.at(3).details.size(), 3);   // two roots + current-folder note

    EXPECT_TRUE(tags.at(4).text.contains(QStringLiteral("500")));
    EXPECT_TRUE(tags.at(4).text.contains(QStringLiteral("MB")));
    EXPECT_EQ(tags.at(4).details.size(), 1);
}

TEST(SmartDirRuleTagBuilderTest, AccessTimeTagUsesAccessedWording)
{
    SmartDirDefinition definition;
    SmartDirTimeCondition time;
    time.field = SmartDirTimeField::Accessed;
    time.semantic = SmartDirTimeSemantic::Relative;
    time.durationValue = 30;
    time.durationUnit = SmartDirTimeUnit::Day;
    definition.timeConditions = { time };

    const QList<SmartDirRuleTag> tags = SmartDirRuleTagBuilder::build(
            definition, QDateTime(QDate(2026, 12, 10), QTime(12, 0)));

    ASSERT_EQ(tags.size(), 1);
    EXPECT_TRUE(tags.first().text.contains(QStringLiteral("30")));
    EXPECT_TRUE(tags.first().text.contains(QStringLiteral("accessed")));
    EXPECT_TRUE(tags.first().tooltip.contains(QStringLiteral("Access time")));
    EXPECT_TRUE(tags.first().details.contains(QStringLiteral("Access time")));
}

TEST(SmartDirRuleTagBuilderTest, ExpandsTypeExtensionsOnlyInDetails)
{
    SmartDirDefinition definition;
    definition.fileTypes = { QStringLiteral("word") };
    definition.extensions = { QStringLiteral("ofd") };

    const auto resolver = [](const QString &type) {
        return type == QStringLiteral("word")
                ? QStringList { QStringLiteral("doc"), QStringLiteral("docx") }
                : QStringList {};
    };
    const QList<SmartDirRuleTag> tags = SmartDirRuleTagBuilder::build(
            definition, QDateTime(QDate(2026, 12, 10), QTime(12, 0)), resolver);

    ASSERT_EQ(tags.size(), 1);
    // The 180px label keeps the configured items; the contained extensions are
    // only expanded in the tooltip/+N details.
    EXPECT_TRUE(tags.first().text.contains(QStringLiteral("Word")));
    EXPECT_TRUE(tags.first().text.contains(QStringLiteral("OFD")));
    EXPECT_FALSE(tags.first().text.contains(QStringLiteral("DOC")));
    EXPECT_TRUE(tags.first().details.contains(QStringLiteral("Word (DOC, DOCX)")));
    EXPECT_TRUE(tags.first().details.contains(QStringLiteral("OFD")));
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

TEST(SmartDirRuleTagBuilderTest, SizeLabelsUseDesignWording)
{
    const auto buildSizeTag = [](const SmartDirSize &size) {
        SmartDirDefinition definition;
        definition.size = size;
        const QList<SmartDirRuleTag> tags = SmartDirRuleTagBuilder::build(
                definition, QDateTime(QDate(2026, 12, 10), QTime(12, 0)));
        return tags.isEmpty() ? QString() : tags.first().text;
    };

    SmartDirSize range;
    range.min = 1LL * 1024 * 1024;
    range.max = 5LL * 1024 * 1024;
    EXPECT_EQ(buildSizeTag(range), QStringLiteral("Between 1-5 MB"));

    range.min = 1536LL * 1024;
    EXPECT_EQ(buildSizeTag(range), QStringLiteral("Between 1.5-5 MB"));

    range.minInclusive = false;
    range.maxInclusive = false;
    EXPECT_EQ(buildSizeTag(range),
              QStringLiteral("Greater than 1.5 MB and Less than 5 MB"));
    range.minInclusive = false;
    range.maxInclusive = true;
    EXPECT_EQ(buildSizeTag(range),
              QStringLiteral("Greater than 1.5 MB and Less than or equal to 5 MB"));

    SmartDirSize lower;
    lower.min = 500LL * 1024 * 1024;
    lower.minInclusive = false;
    EXPECT_EQ(buildSizeTag(lower), QStringLiteral("Greater than 500 MB"));
    lower.minInclusive = true;
    EXPECT_EQ(buildSizeTag(lower), QStringLiteral("Greater than or equal to 500 MB"));

    SmartDirSize upper;
    upper.max = 10LL * 1024 * 1024;
    upper.maxInclusive = false;
    EXPECT_EQ(buildSizeTag(upper), QStringLiteral("Less than 10 MB"));
    upper.maxInclusive = true;
    EXPECT_EQ(buildSizeTag(upper), QStringLiteral("Less than or equal to 10 MB"));
}
