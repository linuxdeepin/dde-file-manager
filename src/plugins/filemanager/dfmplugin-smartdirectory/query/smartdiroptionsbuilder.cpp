// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdiroptionsbuilder.h"

#include "query/smartdirtimeevaluator.h"

#include <dfm-search/filenamesearchapi.h>
#include <dfm-search/textsearchapi.h>

DPSMARTDIR_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

bool hasFilters(const SmartDirOptionsRequest &request)
{
    return !request.extensions.isEmpty() || !request.size.isUnbounded()
            || !request.timeConditions.isEmpty();
}

}   // namespace

SearchQuery SmartDirOptionsBuilder::buildQuery(const QStringList &keywords, bool hasFilters)
{
    if (keywords.isEmpty()) {
        // FileNameEngine allows an empty simple query when filters exist; when
        // there is nothing else to filter on, wildcard * enumerates all files.
        if (hasFilters)
            return SearchQuery();
        return SearchQuery(QStringLiteral("*"), SearchQuery::Type::Wildcard);
    }

    if (keywords.size() == 1)
        return SearchQuery::createSimpleQuery(keywords.first());

    // Multiple keywords follow the structured query semantics of the normal
    // search (BooleanQueryStrategy), so every term must match; this also
    // keeps a transplanted search equivalent to its original result set
    // (AC-03-01).
    return SearchQuery::createBooleanQuery(keywords, SearchQuery::BooleanOperator::AND);
}

bool SmartDirOptionsBuilder::build(const SmartDirOptionsRequest &request,
                                   SearchQuery *query,
                                   SearchOptions *options,
                                   QString *error)
{
    if (!query || !options) {
        if (error)
            *error = QStringLiteral("null output");
        return false;
    }
    if (request.roots.isEmpty()) {
        if (error)
            *error = QStringLiteral("no valid roots");
        return false;
    }

    if (request.target != SmartDirTarget::FileName
        && request.method != SearchMethod::Indexed) {
        if (error)
            *error = QStringLiteral("content/ocr requires indexed search");
        return false;
    }

    SearchOptions built;
    built.setSearchPaths(request.roots);
    if (!request.excludedPaths.isEmpty())
        built.setSearchExcludedPaths(request.excludedPaths);

    built.setSearchMethod(request.method);
    built.setCaseSensitive(false);
    built.setIncludeHidden(false);
    built.setDetailedResultsEnabled(true);
    built.setSyncSearchTimeout(qMax(1, request.timeoutSeconds));
    if (request.maxResults > 0)
        built.setMaxResults(request.maxResults);

    if (!request.extensions.isEmpty()) {
        if (request.target == SmartDirTarget::FileName) {
            FileNameOptionsAPI api(built);
            api.setFileExtensions(request.extensions);
        } else {
            TextSearchOptionsAPI api(built);
            api.setFileExtensions(request.extensions);
        }
    }

    if (!request.size.isUnbounded()) {
        SizeRangeFilter sizeFilter;
        if (request.size.min.has_value())
            sizeFilter.setMin(request.size.min.value());
        if (request.size.max.has_value())
            sizeFilter.setMax(request.size.max.value());
        sizeFilter.setIncludeLower(request.size.minInclusive);
        sizeFilter.setIncludeUpper(request.size.maxInclusive);
        built.setSizeRangeFilter(sizeFilter);
    }

    if (!request.timeConditions.isEmpty()) {
        QList<TimeRangeFilter> timeFilters;
        timeFilters.reserve(request.timeConditions.size());
        for (const SmartDirTimeCondition &condition : request.timeConditions) {
            const auto range = SmartDirTimeEvaluator::resolve(condition, request.now, error);
            if (!range.has_value())
                return false;

            TimeRangeFilter timeFilter;
            timeFilter.setTimeField(SmartDirTimeEvaluator::searchField(condition.field));
            timeFilter.setRange(range->start, range->end);
            timeFilter.setIncludeLower(range->includeLower);
            timeFilter.setIncludeUpper(range->includeUpper);
            timeFilters.append(timeFilter);
        }
        built.setTimeRangeFilters(timeFilters);
    }

    *query = buildQuery(request.keywords, hasFilters(request));
    *options = built;
    return true;
}
