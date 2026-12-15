// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirhelper.h"
#include "common/smartdiriterator.h"
#include "query/smartdirquerycontroller.h"
#include "storage/smartdirstorage.h"

#include <dfm-base/base/urlroute.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/file/local/syncfileinfo.h>

#include <QDir>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
using namespace smartdir_test;

namespace {

// SyncFileInfo resolves attributes through UrlRoute::urlToPath; without the
// registration every attribute query degrades to the "." placeholder.
struct FileSchemeRegistrar
{
    FileSchemeRegistrar()
    {
        UrlRoute::regScheme(Global::Scheme::kFile, QStringLiteral("/"), QIcon(), false, QStringLiteral("file"));
    }
};

class FakeBackend : public SmartDirSearchBackend
{
public:
    SmartDirSearchResult search(const SmartDirSearchRequest &request) override
    {
        requests.append(request);
        if (handler)
            return handler(request);
        return {};
    }

    void cancel() override
    {
        ++cancelCount;
    }

    std::function<SmartDirSearchResult(const SmartDirSearchRequest &)> handler;
    QList<SmartDirSearchRequest> requests;
    int cancelCount { 0 };
};

SmartDirSearchHit makeHit(const QString &path)
{
    SmartDirSearchHit hit;
    hit.path = path;
    hit.size = 1;
    hit.readable = true;
    return hit;
}

SmartDirQueryContext walkQueryContext(const QString &root)
{
    SmartDirQueryContext context;
    context.config.queryTimeoutSeconds = 5;
    context.homePath = root;
    context.useDefaultBlacklist = false;
    context.index.fileNameIndexReady = true;
    context.index.contentIndexAvailable = true;
    context.index.ocrIndexAvailable = true;
    context.index.isInFileNameIndex = [](const QString &) { return true; };
    context.index.isHiddenPathOrInHiddenDir = [](const QString &) { return false; };
    context.index.isInContentIndex = [](const QString &) { return true; };
    context.index.isInOcrTextIndex = [](const QString &) { return true; };
    return context;
}

}   // namespace

TEST(SmartDirIteratorTest, UnknownRuleReturnsEmptyWithoutQuerying)
{
    const QUrl url(QStringLiteral("smartdirectory:///sd-missing"));
    SmartDirIterator iterator(url, {}, QDir::NoFilter, QDirIterator::NoIteratorFlags);

    EXPECT_EQ(iterator.url(), url);
    EXPECT_FALSE(iterator.oneByOne());
    EXPECT_FALSE(iterator.isWaitingForUpdates());
    EXPECT_TRUE(iterator.sortFileInfoList().isEmpty());

    // the one-by-one walk used by IteratorSearcher stays empty as well
    EXPECT_FALSE(iterator.hasNext());
    EXPECT_EQ(iterator.next(), QUrl());
    EXPECT_TRUE(iterator.fileName().isEmpty());
    EXPECT_TRUE(iterator.fileUrl().isEmpty());
    EXPECT_EQ(iterator.fileInfo(), nullptr);
    iterator.close();
}

TEST(SmartDirIteratorTest, HomeResultRootReturnsEmpty)
{
    SmartDirIterator iterator(QUrl(QStringLiteral("smartdirectory:///")),
                              {}, QDir::NoFilter, QDirIterator::NoIteratorFlags);
    EXPECT_TRUE(iterator.sortFileInfoList().isEmpty());
    EXPECT_FALSE(iterator.hasNext());
}

TEST(SmartDirIteratorTest, WalkEnumeratesHitsForKnownRule)
{
    static FileSchemeRegistrar registrar;
    Q_UNUSED(registrar)

    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    SmartDirDefinition definition = makeDefinition(QStringLiteral("sd-walk"),
                                                   env.paths.homePath);
    QString detail;
    ASSERT_EQ(storage.saveDefinition(definition, 0, &detail), SmartDirError::NoError)
            << detail.toStdString();

    const QString fileA = env.paths.homePath + QStringLiteral("/doc-a.pdf");
    const QString fileB = env.paths.homePath + QStringLiteral("/doc-b.txt");
    ASSERT_TRUE(writeRaw(fileA, "x"));
    ASSERT_TRUE(writeRaw(fileB, "x"));

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        SmartDirSearchResult result;
        result.hits.append(makeHit(fileA));
        result.hits.append(makeHit(fileB));
        return result;
    };

    const SmartDirQueryContext context = walkQueryContext(env.paths.homePath);
    SmartDirIterator iterator(SmartDirHelper::resultUrl(QStringLiteral("sd-walk")),
                              {}, QDir::NoFilter, QDirIterator::NoIteratorFlags,
                              &backend, &context, &storage);

    // repeated hasNext() calls must not consume entries; IteratorSearcher
    // probes hasNext() before every next()
    ASSERT_TRUE(iterator.hasNext());
    ASSERT_TRUE(iterator.hasNext());

    EXPECT_EQ(iterator.next(), QUrl::fromLocalFile(fileA));
    EXPECT_EQ(iterator.fileName(), QStringLiteral("doc-a.pdf"));
    EXPECT_EQ(iterator.fileUrl(), QUrl::fromLocalFile(fileA));

    // hits are files only, so the searcher must not recurse into them
    const FileInfoPointer info = iterator.fileInfo();
    ASSERT_NE(info, nullptr);
    EXPECT_TRUE(info->exists());
    EXPECT_EQ(info->displayOf(DisPlayInfoType::kFileDisplayName), QStringLiteral("doc-a.pdf"));
    EXPECT_FALSE(info->isAttributes(OptInfoType::kIsDir));

    ASSERT_TRUE(iterator.hasNext());
    EXPECT_EQ(iterator.next(), QUrl::fromLocalFile(fileB));

    EXPECT_FALSE(iterator.hasNext());
    EXPECT_EQ(iterator.next(), QUrl());
    EXPECT_EQ(backend.requests.size(), 1);
}

TEST(SmartDirIteratorTest, BulkListingStillReturnsHits)
{
    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    SmartDirDefinition definition = makeDefinition(QStringLiteral("sd-bulk"),
                                                   env.paths.homePath);
    QString detail;
    ASSERT_EQ(storage.saveDefinition(definition, 0, &detail), SmartDirError::NoError)
            << detail.toStdString();

    const QString file = env.paths.homePath + QStringLiteral("/report.odt");
    ASSERT_TRUE(writeRaw(file, "x"));

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        SmartDirSearchResult result;
        result.hits.append(makeHit(file));
        return result;
    };

    const SmartDirQueryContext context = walkQueryContext(env.paths.homePath);
    SmartDirIterator iterator(SmartDirHelper::resultUrl(QStringLiteral("sd-bulk")),
                              {}, QDir::NoFilter, QDirIterator::NoIteratorFlags,
                              &backend, &context, &storage);

    // the workspace view keeps loading this iterator in bulk mode through
    // sortFileInfoList()
    const QList<QSharedPointer<SortFileInfo>> list = iterator.sortFileInfoList();
    ASSERT_EQ(list.size(), 1);
    EXPECT_EQ(list.first()->fileUrl(), QUrl::fromLocalFile(file));
    EXPECT_FALSE(list.first()->isDir());
    EXPECT_EQ(backend.requests.size(), 1);
}
