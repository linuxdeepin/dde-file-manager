// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdirsearchbackend.h"

#include <dfm-search/searchquery.h>

#include <QFile>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

void writeFile(const QString &path)
{
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("invoice content");
}

}   // namespace

TEST(SmartDirSearchBackendTest, RealtimeFileNameSearchReturnsHits)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    writeFile(dir.path() + QStringLiteral("/invoice.pdf"));
    writeFile(dir.path() + QStringLiteral("/other.txt"));

    DFMSEARCH::SearchOptions options;
    options.setSearchPaths({ dir.path() });
    options.setSearchMethod(DFMSEARCH::SearchMethod::Realtime);
    options.setDetailedResultsEnabled(true);
    options.setSyncSearchTimeout(5);

    SmartDirSearchRequest request;
    request.target = SmartDirTarget::FileName;
    request.query = DFMSEARCH::SearchQuery::createSimpleQuery(QStringLiteral("invoice"));
    request.options = options;

    DfmSearchBackend backend;
    const SmartDirSearchResult result = backend.search(request);

    EXPECT_FALSE(result.error);
    ASSERT_EQ(result.hits.size(), 1);
    EXPECT_EQ(result.hits.first().path, dir.path() + QStringLiteral("/invoice.pdf"));
    EXPECT_TRUE(result.hits.first().readable);
}

TEST(SmartDirSearchBackendTest, MissingPathReturnsError)
{
    SmartDirSearchRequest request;
    request.target = SmartDirTarget::FileName;
    request.query = DFMSEARCH::SearchQuery::createSimpleQuery(QStringLiteral("invoice"));

    DFMSEARCH::SearchOptions options;
    options.setSearchPaths({ QStringLiteral("/nonexistent-smartdir-root") });
    options.setSearchMethod(DFMSEARCH::SearchMethod::Realtime);
    options.setSyncSearchTimeout(5);
    request.options = options;

    DfmSearchBackend backend;
    const SmartDirSearchResult result = backend.search(request);

    EXPECT_TRUE(result.error);
    EXPECT_FALSE(result.errorString.isEmpty());
}
