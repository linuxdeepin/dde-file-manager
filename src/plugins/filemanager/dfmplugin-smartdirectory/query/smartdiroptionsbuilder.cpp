// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdiroptionsbuilder.h"

#include "query/smartdirtimeevaluator.h"

#include <dfm-search/contentsearchapi.h>
#include <dfm-search/filenamesearchapi.h>
#include <dfm-search/ocrtextsearchapi.h>
#include <dfm-search/searchfactory.h>

#include <algorithm>

DPSMARTDIR_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

SearchEntryKind searchEntryKind(SmartDirEntryKind kind)
{
    switch (kind) {
    case SmartDirEntryKind::Any:
        return SearchEntryKind::Any;
    case SmartDirEntryKind::FilesOnly:
        return SearchEntryKind::FilesOnly;
    case SmartDirEntryKind::DirectoriesOnly:
        return SearchEntryKind::DirectoriesOnly;
    }
    return SearchEntryKind::Any;
}

}   // namespace

SearchQuery SmartDirOptionsBuilder::buildQuery(const QStringList &keywords, bool hasExtensions,
                                               SmartDirTarget target)
{
    // Mirrors the normal search query syntax: whitespace splits into Boolean
    // AND terms; a single no-whitespace pattern with * or ? is Wildcard only
    // for the filename target, while content/OCR keep a Simple query.
    if (keywords.size() == 1) {
        const QString &keyword = keywords.first();
        const bool hasWhitespace = std::any_of(keyword.cbegin(), keyword.cend(),
                                               [](QChar ch) { return ch.isSpace(); });
        if (target == SmartDirTarget::FileName && !hasWhitespace
            && (keyword.contains(QLatin1Char('*')) || keyword.contains(QLatin1Char('?')))) {
            return SearchQuery(keyword, SearchQuery::Type::Wildcard);
        }
        return SearchFactory::createQuery(keyword);
    }

    if (keywords.size() > 1)
        return SearchFactory::createQuery(keywords, SearchQuery::Type::Boolean);

    if (hasExtensions)
        return SearchQuery();   // empty Simple query, extension filter is the query

    return SearchQuery(QStringLiteral("*"), SearchQuery::Type::Wildcard);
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
    built.setSearchScope(request.recursive ? SearchScope::Recursive
                                           : SearchScope::CurrentFolder);
    built.setCaseSensitive(false);
    built.setIncludeHidden(request.includeHidden || request.hiddenOnly);
    built.setHiddenOnly(request.hiddenOnly);
    // DfmSearchBackend fills result metadata from statx; detailed results
    // would add a second metadata pass over every indexed hit (seconds on
    // 450k-result presets such as document) without any consumer here.
    built.setDetailedResultsEnabled(false);

    if (request.target == SmartDirTarget::FileName) {
        FileNameOptionsAPI api(built);
        api.setEntryKind(searchEntryKind(request.entryKind));
        if (!request.extensions.isEmpty())
            api.setFileExtensions(request.extensions);
    } else if (request.target == SmartDirTarget::Content) {
        ContentOptionsAPI api(built);
        api.setFullTextRetrievalEnabled(false);
        api.setFilenameContentMixedAndSearchEnabled(true);
        if (!request.extensions.isEmpty())
            api.setFileExtensions(request.extensions);
    } else {
        OcrTextOptionsAPI api(built);
        api.setFullTextRetrievalEnabled(false);
        api.setFilenameOcrContentMixedAndSearchEnabled(true);
        if (!request.extensions.isEmpty())
            api.setFileExtensions(request.extensions);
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

    *query = buildQuery(request.keywords, !request.extensions.isEmpty(), request.target);
    *options = built;
    return true;
}
