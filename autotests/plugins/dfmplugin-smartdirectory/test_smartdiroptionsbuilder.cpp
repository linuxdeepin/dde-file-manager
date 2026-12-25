// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdiroptionsbuilder.h"
#include "query/smartdirtimeevaluator.h"

#include <dfm-search/contentsearchapi.h>
#include <dfm-search/filenamesearchapi.h>
#include <dfm-search/ocrtextsearchapi.h>
#include <dfm-search/textsearchapi.h>

#include <QDateTime>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

SmartDirOptionsRequest baseRequest()
{
    SmartDirOptionsRequest request;
    request.target = SmartDirTarget::FileName;
    request.roots = { QStringLiteral("/tmp") };
    request.now = QDateTime(QDate(2026, 12, 10), QTime(12, 0));
    request.method = DFMSEARCH::SearchMethod::Realtime;
    return request;
}

}   // namespace

TEST(SmartDirOptionsBuilderTest, QueryShapes)
{
    EXPECT_EQ(SmartDirOptionsBuilder::buildQuery({}, false).type(),
              DFMSEARCH::SearchQuery::Type::Wildcard);
    EXPECT_EQ(SmartDirOptionsBuilder::buildQuery({}, false).keyword(), QStringLiteral("*"));

    const auto filtered = SmartDirOptionsBuilder::buildQuery({}, true);
    EXPECT_EQ(filtered.type(), DFMSEARCH::SearchQuery::Type::Simple);
    EXPECT_TRUE(filtered.keyword().isEmpty());

    const auto single = SmartDirOptionsBuilder::buildQuery({ QStringLiteral("invoice") }, true);
    EXPECT_EQ(single.type(), DFMSEARCH::SearchQuery::Type::Simple);
    EXPECT_EQ(single.keyword(), QStringLiteral("invoice"));

    const auto multi = SmartDirOptionsBuilder::buildQuery(
            { QStringLiteral("invoice"), QStringLiteral("receipt") }, true);
    EXPECT_EQ(multi.type(), DFMSEARCH::SearchQuery::Type::Boolean);
    // Multiple keywords follow the structured query semantics (AND), matching
    // the normal search so a transplanted search keeps its result set.
    EXPECT_EQ(multi.booleanOperator(), DFMSEARCH::SearchQuery::BooleanOperator::AND);
    EXPECT_EQ(multi.subQueries().size(), 2);
}

TEST(SmartDirOptionsBuilderTest, BuildsOptions)
{
    SmartDirOptionsRequest request = baseRequest();
    request.keywords = { QStringLiteral("invoice") };
    request.extensions = { QStringLiteral("pdf"), QStringLiteral("ofd") };
    request.size.min = 10;
    request.size.max = 100;
    request.size.minInclusive = false;
    request.size.maxInclusive = true;

    SmartDirTimeCondition condition;
    condition.field = SmartDirTimeField::Modified;
    condition.semantic = SmartDirTimeSemantic::Relative;
    condition.durationValue = 1;
    condition.durationUnit = SmartDirTimeUnit::Day;
    request.timeConditions = { condition };

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    QString error;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options, &error))
            << error.toStdString();

    EXPECT_EQ(options.searchPaths(), QStringList { QStringLiteral("/tmp") });
    EXPECT_EQ(options.method(), DFMSEARCH::SearchMethod::Realtime);
    EXPECT_TRUE(options.hasTimeRangeFilter());
    EXPECT_EQ(options.timeRangeFilter().timeField(), DFMSEARCH::TimeField::ModifyTime);
    EXPECT_TRUE(options.hasSizeRangeFilter());
    EXPECT_EQ(options.sizeRangeFilter().minSize(), 10);
    EXPECT_EQ(options.sizeRangeFilter().maxSize(), 100);
    EXPECT_FALSE(options.sizeRangeFilter().includeLower());
    EXPECT_TRUE(options.sizeRangeFilter().includeUpper());

    DFMSEARCH::FileNameOptionsAPI api(options);
    EXPECT_EQ(api.fileExtensions(), QStringList({ QStringLiteral("pdf"), QStringLiteral("ofd") }));
    EXPECT_FALSE(options.detailedResultsEnabled());
}

TEST(SmartDirOptionsBuilderTest, AppliesSearchScope)
{
    SmartDirOptionsRequest request = baseRequest();
    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    QString error;

    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options, &error))
            << error.toStdString();
    EXPECT_EQ(options.searchScope(), DFMSEARCH::SearchScope::Recursive);

    request.recursive = false;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options, &error))
            << error.toStdString();
    EXPECT_EQ(options.searchScope(), DFMSEARCH::SearchScope::CurrentFolder);
}

TEST(SmartDirOptionsBuilderTest, BuildsMultipleTimeFiltersAsAnd)
{
    SmartDirOptionsRequest request = baseRequest();

    SmartDirTimeCondition modified;
    modified.field = SmartDirTimeField::Modified;
    modified.semantic = SmartDirTimeSemantic::Relative;
    modified.durationValue = 1;
    modified.durationUnit = SmartDirTimeUnit::Day;

    SmartDirTimeCondition created;
    created.field = SmartDirTimeField::Created;
    created.semantic = SmartDirTimeSemantic::Calendar;
    created.calendar = SmartDirCalendar::Today;

    SmartDirTimeCondition accessed;
    accessed.field = SmartDirTimeField::Accessed;
    accessed.semantic = SmartDirTimeSemantic::Relative;
    accessed.durationValue = 7;
    accessed.durationUnit = SmartDirTimeUnit::Day;

    request.timeConditions = { modified, created, accessed };

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    QString error;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options, &error))
            << error.toStdString();

    const QList<DFMSEARCH::TimeRangeFilter> filters = options.timeRangeFilters();
    ASSERT_EQ(filters.size(), 3);
    EXPECT_EQ(filters.at(0).timeField(), DFMSEARCH::TimeField::ModifyTime);
    EXPECT_EQ(filters.at(1).timeField(), DFMSEARCH::TimeField::BirthTime);
    EXPECT_EQ(filters.at(2).timeField(), DFMSEARCH::TimeField::AccessTime);
    EXPECT_EQ(options.timeRangeFilter().timeField(), DFMSEARCH::TimeField::ModifyTime);
    EXPECT_TRUE(options.hasTimeRangeFilters());
}

TEST(SmartDirOptionsBuilderTest, InvalidTimeConditionFails)
{
    SmartDirOptionsRequest request = baseRequest();

    SmartDirTimeCondition valid;
    valid.field = SmartDirTimeField::Modified;
    valid.semantic = SmartDirTimeSemantic::Relative;
    valid.durationValue = 1;
    valid.durationUnit = SmartDirTimeUnit::Day;

    SmartDirTimeCondition invalid;
    invalid.field = SmartDirTimeField::Created;
    invalid.semantic = SmartDirTimeSemantic::Relative;
    invalid.durationValue = 0;
    invalid.durationUnit = SmartDirTimeUnit::Day;

    request.timeConditions = { valid, invalid };

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    QString error;
    EXPECT_FALSE(SmartDirOptionsBuilder::build(request, &query, &options, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(SmartDirOptionsBuilderTest, ContentRequiresIndexed)
{
    SmartDirOptionsRequest request = baseRequest();
    request.target = SmartDirTarget::Content;
    request.method = DFMSEARCH::SearchMethod::Realtime;
    request.keywords = { QStringLiteral("invoice") };

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    QString error;
    EXPECT_FALSE(SmartDirOptionsBuilder::build(request, &query, &options, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(SmartDirOptionsBuilderTest, TextTargetSetsTextExtensions)
{
    SmartDirOptionsRequest request = baseRequest();
    request.target = SmartDirTarget::Ocr;
    request.method = DFMSEARCH::SearchMethod::Indexed;
    request.keywords = { QStringLiteral("invoice") };
    request.extensions = { QStringLiteral("png") };

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options));

    DFMSEARCH::TextSearchOptionsAPI api(options);
    EXPECT_EQ(api.fileExtensions(), QStringList { QStringLiteral("png") });
}

TEST(SmartDirOptionsBuilderTest, EmptyKeywordWithoutExtensionsUsesWildcard)
{
    SmartDirOptionsRequest request = baseRequest();

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options));
    EXPECT_EQ(query.type(), DFMSEARCH::SearchQuery::Type::Wildcard);
    EXPECT_EQ(query.keyword(), QStringLiteral("*"));
}

TEST(SmartDirOptionsBuilderTest, EmptyKeywordWithExtensionsUsesEmptySimpleQuery)
{
    SmartDirOptionsRequest request = baseRequest();
    request.extensions = { QStringLiteral("pdf") };

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options));
    EXPECT_EQ(query.type(), DFMSEARCH::SearchQuery::Type::Simple);
    EXPECT_TRUE(query.keyword().isEmpty());
}

TEST(SmartDirOptionsBuilderTest, PropagatesEntryKindAndHiddenPolicy)
{
    SmartDirOptionsRequest request = baseRequest();
    request.entryKind = SmartDirEntryKind::DirectoriesOnly;
    request.hiddenOnly = true;
    request.includeHidden = false;

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options));

    EXPECT_TRUE(options.hiddenOnly());
    EXPECT_TRUE(options.includeHidden());
    DFMSEARCH::FileNameOptionsAPI api(options);
    EXPECT_EQ(api.entryKind(), DFMSEARCH::SearchEntryKind::DirectoriesOnly);
}

TEST(SmartDirOptionsBuilderTest, ContentAndOcrEnableMixedAndSearch)
{
    for (SmartDirTarget target : { SmartDirTarget::Content, SmartDirTarget::Ocr }) {
        SmartDirOptionsRequest request = baseRequest();
        request.target = target;
        request.method = DFMSEARCH::SearchMethod::Indexed;
        request.keywords = { QStringLiteral("invoice") };
        request.extensions = { QStringLiteral("pdf") };

        DFMSEARCH::SearchQuery query;
        DFMSEARCH::SearchOptions options;
        QString error;
        ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options, &error))
                << error.toStdString();

        if (target == SmartDirTarget::Content) {
            DFMSEARCH::ContentOptionsAPI api(options);
            EXPECT_TRUE(api.isFilenameContentMixedAndSearchEnabled());
            EXPECT_EQ(api.fileExtensions(), QStringList { QStringLiteral("pdf") });
        } else {
            DFMSEARCH::OcrTextOptionsAPI api(options);
            EXPECT_TRUE(api.isFilenameOcrContentMixedAndSearchEnabled());
            EXPECT_EQ(api.fileExtensions(), QStringList { QStringLiteral("pdf") });
        }
    }
}

TEST(SmartDirOptionsBuilderTest, RelativeMonthMatchesSemanticRollingWindow)
{
    SmartDirOptionsRequest request = baseRequest();
    SmartDirTimeCondition condition;
    condition.field = SmartDirTimeField::BirthOrModify;
    condition.semantic = SmartDirTimeSemantic::Relative;
    condition.durationValue = 1;
    condition.durationUnit = SmartDirTimeUnit::Month;
    request.timeConditions = { condition };

    DFMSEARCH::SearchQuery query;
    DFMSEARCH::SearchOptions options;
    QString error;
    ASSERT_TRUE(SmartDirOptionsBuilder::build(request, &query, &options, &error))
            << error.toStdString();

    const QList<DFMSEARCH::TimeRangeFilter> filters = options.timeRangeFilters();
    ASSERT_EQ(filters.size(), 1);
    const DFMSEARCH::TimeRangeFilter &filter = filters.first();
    EXPECT_EQ(filter.timeField(), DFMSEARCH::TimeField::BirthOrModify);
    EXPECT_EQ(filter.startTime(), QDateTime(QDate(2026, 11, 10), QTime(0, 0, 0)));
    EXPECT_EQ(filter.endTime(), request.now);
    EXPECT_TRUE(filter.includeLower());
    EXPECT_FALSE(filter.includeUpper());
}
