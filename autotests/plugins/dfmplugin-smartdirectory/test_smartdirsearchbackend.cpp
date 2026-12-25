// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdirsearchbackend.h"

#include <dfm-search/searchquery.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

void writeFile(const QString &path, const QByteArray &content = QByteArrayLiteral("invoice content"))
{
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(content);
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
    options.setDetailedResultsEnabled(false);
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

TEST(SmartDirSearchBackendTest, StatMetadataFillsHitFields)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString filePath = dir.path() + QStringLiteral("/invoice.pdf");
    writeFile(filePath, QByteArrayLiteral("1234567890"));
    ASSERT_TRUE(QFile::setPermissions(filePath, QFileDevice::ReadOwner | QFileDevice::WriteOwner));

    const QString executablePath = dir.path() + QStringLiteral("/invoice_run.sh");
    writeFile(executablePath, QByteArrayLiteral("#!/bin/sh\n"));
    ASSERT_TRUE(QFile::setPermissions(executablePath,
                                      QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                              | QFileDevice::ExeOwner));

    const QString readOnlyPath = dir.path() + QStringLiteral("/invoice_readonly.txt");
    writeFile(readOnlyPath, QByteArrayLiteral("read only"));
    ASSERT_TRUE(QFile::setPermissions(readOnlyPath, QFileDevice::ReadOwner));

    const QString directoryPath = dir.path() + QStringLiteral("/invoice_dir");
    ASSERT_TRUE(QDir().mkpath(directoryPath));

    const QString hiddenPath = dir.path() + QStringLiteral("/.invoice_hidden.txt");
    writeFile(hiddenPath, QByteArrayLiteral("hidden"));

    DFMSEARCH::SearchOptions options;
    options.setSearchPaths({ dir.path() });
    options.setSearchMethod(DFMSEARCH::SearchMethod::Realtime);
    options.setIncludeHidden(true);
    options.setDetailedResultsEnabled(false);
    options.setSyncSearchTimeout(5);

    SmartDirSearchRequest request;
    request.target = SmartDirTarget::FileName;
    request.query = DFMSEARCH::SearchQuery::createSimpleQuery(QStringLiteral("invoice"));
    request.options = options;

    DfmSearchBackend backend;
    const SmartDirSearchResult result = backend.search(request);

    EXPECT_FALSE(result.error);
    QHash<QString, SmartDirSearchHit> hits;
    for (const SmartDirSearchHit &hit : result.hits)
        hits.insert(hit.path, hit);

    ASSERT_TRUE(hits.contains(filePath));
    const SmartDirSearchHit fileHit = hits.value(filePath);
    EXPECT_FALSE(fileHit.isDir);
    EXPECT_FALSE(fileHit.isHidden);
    EXPECT_TRUE(fileHit.readable);
    EXPECT_TRUE(fileHit.writeable);
    EXPECT_FALSE(fileHit.executable);
    EXPECT_EQ(fileHit.size, 10);
    EXPECT_GT(fileHit.modifyTime, 0);

    ASSERT_TRUE(hits.contains(executablePath));
    const SmartDirSearchHit executableHit = hits.value(executablePath);
    EXPECT_FALSE(executableHit.isDir);
    EXPECT_TRUE(executableHit.executable);

    ASSERT_TRUE(hits.contains(readOnlyPath));
    const SmartDirSearchHit readOnlyHit = hits.value(readOnlyPath);
    EXPECT_TRUE(readOnlyHit.readable);
    EXPECT_FALSE(readOnlyHit.writeable);
    EXPECT_FALSE(readOnlyHit.executable);

    ASSERT_TRUE(hits.contains(directoryPath));
    const SmartDirSearchHit directoryHit = hits.value(directoryPath);
    EXPECT_TRUE(directoryHit.isDir);

    ASSERT_TRUE(hits.contains(hiddenPath));
    EXPECT_TRUE(hits.value(hiddenPath).isHidden);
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
