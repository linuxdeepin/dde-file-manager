// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirsearchbackend.h"

#include <dfm-search/filenamesearchapi.h>
#include <dfm-search/searchfactory.h>
#include <dfm-search/searcherror.h>
#include <dfm-search/textsearchapi.h>

#include <QFileInfo>
#include <QMutexLocker>
#include <QScopedPointer>

DPSMARTDIR_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

SearchType searchType(SmartDirTarget target)
{
    switch (target) {
    case SmartDirTarget::FileName:
        return SearchType::FileName;
    case SmartDirTarget::Content:
        return SearchType::Content;
    case SmartDirTarget::Ocr:
        return SearchType::Ocr;
    }
    return SearchType::FileName;
}

SmartDirSearchHit makeHit(const SearchResult &result, SmartDirTarget target)
{
    SmartDirSearchHit hit;
    hit.path = result.path();

    const QFileInfo info(hit.path);
    hit.isDir = info.isDir();
    hit.isHidden = info.isHidden();
    hit.readable = info.isReadable();
    hit.writeable = info.isWritable();
    hit.executable = info.isExecutable();
    hit.size = info.size();
    hit.modifyTime = info.lastModified().toSecsSinceEpoch();
    if (info.birthTime().isValid())
        hit.birthTime = info.birthTime().toSecsSinceEpoch();

    if (target == SmartDirTarget::FileName) {
        FileNameResultAPI api(const_cast<SearchResult &>(result));
        if (api.fileSizeBytes() > 0 || info.size() == 0)
            hit.size = api.fileSizeBytes();
        if (api.modifyTimestamp() > 0)
            hit.modifyTime = api.modifyTimestamp();
        if (api.birthTimestamp() > 0)
            hit.birthTime = api.birthTimestamp();
        if (api.isHidden())
            hit.isHidden = true;
    } else {
        TextSearchResultAPI api(const_cast<SearchResult &>(result));
        if (api.fileSizeBytes() > 0 || info.size() == 0)
            hit.size = api.fileSizeBytes();
        if (api.modifyTimestamp() > 0)
            hit.modifyTime = api.modifyTimestamp();
        if (api.birthTimestamp() > 0)
            hit.birthTime = api.birthTimestamp();
        if (api.isHidden())
            hit.isHidden = true;
    }

    return hit;
}

}   // namespace

SmartDirSearchResult DfmSearchBackend::search(const SmartDirSearchRequest &request)
{
    SmartDirSearchResult outcome;

    QScopedPointer<SearchEngine> engine(
            SearchFactory::createEngine(searchType(request.target), nullptr));
    if (!engine) {
        outcome.error = true;
        outcome.errorString = QStringLiteral("cannot create search engine");
        return outcome;
    }

    engine->setSearchOptions(request.options);

    {
        QMutexLocker locker(&mutex);
        activeEngine = engine.data();
    }

    const SearchResultExpected expected = engine->searchSync(request.query);

    {
        QMutexLocker locker(&mutex);
        activeEngine = nullptr;
    }

    if (!expected.hasValue()) {
        const SearchError &error = expected.error();
        outcome.error = true;
        outcome.timeout = error.code().value() == static_cast<int>(SearchErrorCode::SearchTimeout);
        outcome.errorString = error.message();
        return outcome;
    }

    const SearchResultList &results = expected.value();
    outcome.hits.reserve(results.size());
    for (const SearchResult &result : results)
        outcome.hits.append(makeHit(result, request.target));

    const int maxResults = request.options.maxResults();
    outcome.truncated = maxResults > 0 && outcome.hits.size() >= maxResults;
    return outcome;
}

void DfmSearchBackend::cancel()
{
    QMutexLocker locker(&mutex);
    if (!activeEngine)
        return;

    QMetaObject::invokeMethod(activeEngine.data(), &SearchEngine::cancel,
                              Qt::QueuedConnection);
}
