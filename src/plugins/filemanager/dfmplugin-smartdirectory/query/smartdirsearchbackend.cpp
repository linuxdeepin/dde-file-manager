// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirsearchbackend.h"

#include <dfm-search/searchfactory.h>
#include <dfm-search/searcherror.h>

#include <QFile>
#include <QMutexLocker>
#include <QScopedPointer>

#include <fcntl.h>
#include <linux/stat.h>
#include <sys/stat.h>
#include <unistd.h>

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

QString fileNameOfPath(const QString &path)
{
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    return slash >= 0 ? path.mid(slash + 1) : path;
}

// Mirrors FileSortWorker::doCompleteFileInfo: one statx fills size, kind,
// permissions and times instead of a per-hit QFileInfo.
void applyStatMetadata(const QString &path, SmartDirSearchHit *hit)
{
    struct statx stx;
    const QByteArray nativePath = QFile::encodeName(path);
    if (::statx(AT_FDCWD, nativePath.constData(), AT_NO_AUTOMOUNT,
                STATX_BASIC_STATS | STATX_BTIME, &stx) != 0) {
        return;
    }

    hit->isDir = S_ISDIR(stx.stx_mode);
    hit->readable = (stx.stx_mode & S_IRUSR) != 0;
    hit->writeable = (stx.stx_mode & S_IWUSR) != 0;
    hit->executable = (stx.stx_mode & S_IXUSR) != 0;
    hit->size = static_cast<qint64>(stx.stx_size);
    hit->modifyTime = stx.stx_mtime.tv_sec;
    // Filesystems without btime report 0, matching local iteration semantics.
    hit->birthTime = (stx.stx_mask & STATX_BTIME)
            ? qint64(stx.stx_btime.tv_sec)
            : 0;
}

SmartDirSearchHit makeHit(const SearchResult &result)
{
    SmartDirSearchHit hit;
    hit.path = result.path();
    // QFileInfo::isHidden on Unix only inspects the base name.
    hit.isHidden = fileNameOfPath(hit.path).startsWith(QLatin1Char('.'));
    applyStatMetadata(hit.path, &hit);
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
        outcome.errorString = error.message();
        return outcome;
    }

    const SearchResultList &results = expected.value();
    outcome.hits.reserve(results.size());
    for (const SearchResult &result : results)
        outcome.hits.append(makeHit(result));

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
