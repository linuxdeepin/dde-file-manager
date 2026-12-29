// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdirquerycontroller.h"
#include "query/smartdirtypeextensions.h"

#include <dfm-search/filenamesearchapi.h>

#include <QDir>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
using namespace smartdir_test;

namespace {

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

SmartDirSearchHit makeHit(const QString &path, qint64 size = 1)
{
    SmartDirSearchHit hit;
    hit.path = path;
    hit.size = size;
    hit.readable = true;
    return hit;
}

SmartDirSearchResult resultWith(const QStringList &paths)
{
    SmartDirSearchResult result;
    for (const QString &path : paths)
        result.hits.append(makeHit(path));
    return result;
}

SmartDirQueryContext queryContext(const QString &root)
{
    SmartDirQueryContext context;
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

SmartDirDefinition singleRootDefinition(const QString &root)
{
    SmartDirDefinition definition;
    definition.id = QStringLiteral("sd-test");
    definition.name = QStringLiteral("Test");
    definition.keywords = { QStringLiteral("invoice") };
    definition.targets = { QStringLiteral("fileName") };
    definition.roots = { { QUrl::fromLocalFile(root), true } };
    return definition;
}

SmartDirTimeCondition relativeDayCondition()
{
    SmartDirTimeCondition condition;
    condition.field = SmartDirTimeField::Modified;
    condition.semantic = SmartDirTimeSemantic::Relative;
    condition.durationValue = 1;
    return condition;
}

}   // namespace

TEST(SmartDirQueryControllerTest, MultiTargetUnionDeduplicates)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();

    SmartDirDefinition definition = singleRootDefinition(root);
    definition.targets = { QStringLiteral("fileName"), QStringLiteral("content") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        if (request.target == SmartDirTarget::FileName)
            return resultWith({ root + QStringLiteral("/a.pdf"), root + QStringLiteral("/b.pdf") });
        return resultWith({ root + QStringLiteral("/b.pdf"), root + QStringLiteral("/c.pdf") });
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Ok);
    EXPECT_EQ(outcome.hits.size(), 3);
    EXPECT_EQ(backend.requests.size(), 2);
    EXPECT_EQ(backend.requests.at(0).target, SmartDirTarget::FileName);
    EXPECT_EQ(backend.requests.at(1).target, SmartDirTarget::Content);
}

TEST(SmartDirQueryControllerTest, ThreeTimeConditionsUseSingleQuery)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();

    SmartDirDefinition definition = singleRootDefinition(root);
    SmartDirTimeCondition modified = relativeDayCondition();
    SmartDirTimeCondition created = relativeDayCondition();
    created.field = SmartDirTimeField::Created;
    SmartDirTimeCondition accessed = relativeDayCondition();
    accessed.field = SmartDirTimeField::Accessed;
    definition.timeConditions = { modified, created, accessed };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        const auto filters = request.options.timeRangeFilters();
        EXPECT_EQ(filters.size(), 3);
        if (filters.size() == 3) {
            EXPECT_EQ(filters.at(0).timeField(), DFMSEARCH::TimeField::ModifyTime);
            EXPECT_EQ(filters.at(1).timeField(), DFMSEARCH::TimeField::BirthTime);
            EXPECT_EQ(filters.at(2).timeField(), DFMSEARCH::TimeField::AccessTime);
        }
        return resultWith({ root + QStringLiteral("/a.pdf"), root + QStringLiteral("/b.pdf") });
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Ok);
    ASSERT_EQ(outcome.hits.size(), 2);
    EXPECT_EQ(backend.requests.size(), 1);
}

TEST(SmartDirQueryControllerTest, RecursiveAndDirectChildRoots)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString recursiveRoot = dir.path() + QStringLiteral("/recursive");
    const QString directRoot = dir.path() + QStringLiteral("/direct");
    ASSERT_TRUE(QDir().mkpath(recursiveRoot + QStringLiteral("/sub")));
    ASSERT_TRUE(QDir().mkpath(directRoot + QStringLiteral("/sub")));

    SmartDirDefinition definition = singleRootDefinition(recursiveRoot);
    definition.roots.append({ QUrl::fromLocalFile(directRoot), false });

    const QString keepRecursive = recursiveRoot + QStringLiteral("/sub/a.pdf");
    const QString keepDirect = directRoot + QStringLiteral("/child.pdf");
    const QString dropDeep = directRoot + QStringLiteral("/sub/deep.pdf");

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ keepRecursive, keepDirect, dropDeep });
    };

    SmartDirQueryController controller(&backend, queryContext(recursiveRoot));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.hits.size(), 2);
    QStringList paths;
    for (const auto &hit : outcome.hits)
        paths.append(hit.path);
    EXPECT_TRUE(paths.contains(keepRecursive));
    EXPECT_TRUE(paths.contains(keepDirect));
    EXPECT_FALSE(paths.contains(dropDeep));

    ASSERT_EQ(backend.requests.size(), 2);
    bool sawRecursive = false;
    bool sawCurrentFolder = false;
    for (const SmartDirSearchRequest &request : backend.requests) {
        const QStringList roots = request.options.searchPaths();
        if (request.options.searchScope() == DFMSEARCH::SearchScope::Recursive) {
            EXPECT_EQ(roots, QStringList { recursiveRoot });
            sawRecursive = true;
        } else if (request.options.searchScope()
                   == DFMSEARCH::SearchScope::CurrentFolder) {
            EXPECT_EQ(roots, QStringList { directRoot });
            sawCurrentFolder = true;
        }
    }
    EXPECT_TRUE(sawRecursive);
    EXPECT_TRUE(sawCurrentFolder);
}

TEST(SmartDirQueryControllerTest, UserExclusionsFilterExactPath)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    const QString excluded = root + QStringLiteral("/a.pdf");
    const QString kept = root + QStringLiteral("/b.pdf");

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ excluded, kept });
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, { excluded }, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    ASSERT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(outcome.hits.first().path, kept);
}

TEST(SmartDirQueryControllerTest, HiddenSettingIsLeftToEngineFiltering)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    SmartDirSearchHit visibleHit = makeHit(root + QStringLiteral("/visible.pdf"));
    SmartDirSearchHit hiddenHit = makeHit(root + QStringLiteral("/.hidden.pdf"));
    hiddenHit.isHidden = true;

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        EXPECT_FALSE(request.options.includeHidden());
        EXPECT_FALSE(request.options.hiddenOnly());
        SmartDirSearchResult result;
        result.hits.append(hiddenHit);
        result.hits.append(visibleHit);
        return result;
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.hits.size(), 2);
    EXPECT_EQ(outcome.state.resultCount, 2);
}

TEST(SmartDirQueryControllerTest, KeywordRuleKeepsDirectoryHits)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    const QString subdir = root + QStringLiteral("/2026-12");
    const QString file = root + QStringLiteral("/2026-12/a.pdf");

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        SmartDirSearchResult result;
        SmartDirSearchHit dirHit = makeHit(subdir);
        dirHit.isDir = true;
        result.hits.append(dirHit);
        result.hits.append(makeHit(file));
        return result;
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    ASSERT_EQ(outcome.hits.size(), 2);
    EXPECT_EQ(outcome.hits.at(0).path, subdir);
    EXPECT_EQ(outcome.hits.at(1).path, file);
}

TEST(SmartDirQueryControllerTest, ContentUnavailableDegrades)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();

    SmartDirDefinition definition = singleRootDefinition(root);
    definition.targets = { QStringLiteral("fileName"), QStringLiteral("content") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryContext context = queryContext(root);
    context.index.contentIndexAvailable = false;

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Degraded);
    EXPECT_TRUE(outcome.state.degradedTargets.contains(QStringLiteral("content")));
    EXPECT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(backend.requests.size(), 1);
}

TEST(SmartDirQueryControllerTest, NoValidRootsFails)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    SmartDirDefinition definition = singleRootDefinition(
            dir.path() + QStringLiteral("/missing"));

    FakeBackend backend;
    SmartDirQueryController controller(&backend, queryContext(dir.path()));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Failed);
    EXPECT_TRUE(backend.requests.isEmpty());
}

TEST(SmartDirQueryControllerTest, EmptyIsNotFailure)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [](const SmartDirSearchRequest &) { return SmartDirSearchResult(); };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Empty);
    EXPECT_EQ(outcome.state.resultCount, 0);
}

TEST(SmartDirQueryControllerTest, DuplicateTimeFieldsRejected)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.timeConditions = { relativeDayCondition(), relativeDayCondition() };

    FakeBackend backend;
    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Failed);
    EXPECT_TRUE(backend.requests.isEmpty());
}

TEST(SmartDirQueryControllerTest, NoAvailableTargetFails)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.targets = { QStringLiteral("content") };

    FakeBackend backend;
    SmartDirQueryContext context = queryContext(root);
    context.index.contentIndexAvailable = false;

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Failed);
}

TEST(SmartDirQueryControllerTest, CancelDuringSearchDiscardsOutcome)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    SmartDirQueryController controller(&backend, queryContext(root));
    backend.handler = [&](const SmartDirSearchRequest &) {
        controller.cancel();
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_TRUE(outcome.cancelled);
    EXPECT_TRUE(outcome.hits.isEmpty());
    EXPECT_EQ(backend.cancelCount, 1);
}

TEST(SmartDirQueryControllerTest, TypeExtensionsAndPresetExclusionsReachOptions)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();

    SmartDirDefinition definition = singleRootDefinition(root);
    definition.fileTypes = { QStringLiteral("word") };
    definition.excludePaths = { QStringLiteral("$HOME/.cache") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return SmartDirSearchResult();
    };

    SmartDirQueryContext context = queryContext(root);

    SmartDirQueryController controller(&backend, context);
    controller.query(definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    ASSERT_EQ(backend.requests.size(), 1);
    DFMSEARCH::FileNameOptionsAPI api(backend.requests.first().options);
    EXPECT_EQ(api.fileExtensions(), QStringList({ QStringLiteral("docx"),
                                                  QStringLiteral("doc") }));
    EXPECT_TRUE(backend.requests.first().options.searchExcludedPaths().contains(
            root + QStringLiteral("/.cache")));
}

TEST(SmartDirQueryControllerTest, FileNameIndexUnavailableWithoutIndexDataDoesNotUseRealtime)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        ADD_FAILURE() << "realtime fallback must not run without index data";
        return resultWith({});
    };

    SmartDirQueryContext context = queryContext(root);
    context.index.fileNameIndexReady = false;
    context.index.fileNameIndexDirectoryAvailable = false;

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Empty);
    EXPECT_TRUE(outcome.state.degradedTargets.contains(QStringLiteral("fileName")));
    EXPECT_TRUE(outcome.hits.isEmpty());
    EXPECT_TRUE(backend.requests.isEmpty());
}

TEST(SmartDirQueryControllerTest, HiddenRootUsesRealtimeAndDegrades)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        EXPECT_EQ(request.options.method(), DFMSEARCH::SearchMethod::Realtime);
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryContext context = queryContext(root);
    context.index.isHiddenPathOrInHiddenDir = [](const QString &) { return true; };

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Degraded);
    EXPECT_TRUE(outcome.state.degradedTargets.contains(QStringLiteral("fileName")));
    EXPECT_EQ(outcome.hits.size(), 1);
}

TEST(SmartDirQueryControllerTest, IndexableRootUsesIndexed)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        EXPECT_EQ(request.options.method(), DFMSEARCH::SearchMethod::Indexed);
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Ok);
    EXPECT_EQ(outcome.hits.size(), 1);
}

TEST(SmartDirQueryControllerTest, PartialContentRootsDegrade)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString indexedRoot = dir.path() + QStringLiteral("/indexed");
    const QString otherRoot = dir.path() + QStringLiteral("/other");
    ASSERT_TRUE(QDir().mkpath(indexedRoot));
    ASSERT_TRUE(QDir().mkpath(otherRoot));

    SmartDirDefinition definition = singleRootDefinition(indexedRoot);
    definition.roots.append({ QUrl::fromLocalFile(otherRoot), true });
    definition.targets = { QStringLiteral("content") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ indexedRoot + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryContext context = queryContext(indexedRoot);
    context.index.isInContentIndex = [&](const QString &path) {
        return path == indexedRoot;
    };

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Degraded);
    EXPECT_TRUE(outcome.state.degradedRoots.contains(otherRoot));
    ASSERT_EQ(outcome.hits.size(), 1);
}

TEST(SmartDirQueryControllerTest, ZeroSizeBoundIsExact)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.size.max = 0;
    definition.size.maxInclusive = true;

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        SmartDirSearchResult result;
        result.hits.append(makeHit(root + QStringLiteral("/empty.pdf"), 0));
        result.hits.append(makeHit(root + QStringLiteral("/nonempty.pdf"), 10));
        return result;
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    ASSERT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(outcome.hits.first().path, root + QStringLiteral("/empty.pdf"));
}

TEST(SmartDirQueryControllerTest, EmptyKeywordsUseFileNameOnly)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords.clear();
    definition.targets = { QStringLiteral("content"), QStringLiteral("ocr") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryContext context = queryContext(root);
    context.index.contentIndexAvailable = false;
    context.index.ocrIndexAvailable = false;

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Ok);
    EXPECT_EQ(backend.requests.size(), 1);
    EXPECT_EQ(backend.requests.first().target, SmartDirTarget::FileName);
}

TEST(SmartDirQueryControllerTest, CancelBeforeQuerySkipsBackend)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    SmartDirQueryController controller(&backend, queryContext(root));
    controller.cancel();

    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_TRUE(outcome.cancelled);
    EXPECT_TRUE(backend.requests.isEmpty());
}

TEST(SmartDirQueryControllerTest, GenerationIncreases)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [](const SmartDirSearchRequest &) { return SmartDirSearchResult(); };
    SmartDirQueryController controller(&backend, queryContext(root));

    const auto first = controller.query(definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));
    const auto second = controller.query(definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_GE(first.state.generation, 1u);
    EXPECT_GT(second.state.generation, first.state.generation);
}

TEST(SmartDirQueryControllerTest, MixedRootsSplitIndexedAndRealtime)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString indexedRoot = dir.path() + QStringLiteral("/indexed");
    const QString realtimeRoot = dir.path() + QStringLiteral("/realtime");
    ASSERT_TRUE(QDir().mkpath(indexedRoot));
    ASSERT_TRUE(QDir().mkpath(realtimeRoot));

    SmartDirDefinition definition = singleRootDefinition(indexedRoot);
    definition.roots.append({ QUrl::fromLocalFile(realtimeRoot), true });

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        if (request.options.method() == DFMSEARCH::SearchMethod::Indexed)
            return resultWith({ indexedRoot + QStringLiteral("/a.pdf") });
        return resultWith({ realtimeRoot + QStringLiteral("/b.pdf") });
    };

    SmartDirQueryContext context = queryContext(indexedRoot);
    const QString indexedCanonical = QFileInfo(indexedRoot).canonicalFilePath();
    context.index.isInFileNameIndex = [indexedRoot, indexedCanonical](const QString &path) {
        return path == indexedRoot || (!indexedCanonical.isEmpty() && path == indexedCanonical);
    };

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Degraded);
    EXPECT_TRUE(outcome.state.degradedTargets.contains(QStringLiteral("fileName")));
    ASSERT_EQ(backend.requests.size(), 2);
    EXPECT_EQ(backend.requests.at(0).options.method(), DFMSEARCH::SearchMethod::Indexed);
    EXPECT_EQ(backend.requests.at(0).options.searchPaths(), QStringList { indexedRoot });
    EXPECT_EQ(backend.requests.at(1).options.method(), DFMSEARCH::SearchMethod::Realtime);
    EXPECT_EQ(backend.requests.at(1).options.searchPaths(), QStringList { realtimeRoot });

    ASSERT_EQ(outcome.hits.size(), 2);
    QStringList paths;
    for (const SmartDirSearchHit &hit : outcome.hits)
        paths.append(hit.path);
    EXPECT_TRUE(paths.contains(indexedRoot + QStringLiteral("/a.pdf")));
    EXPECT_TRUE(paths.contains(realtimeRoot + QStringLiteral("/b.pdf")));
}

TEST(SmartDirQueryControllerTest, MixedRootsMergeAcrossGroups)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString indexedRoot = dir.path() + QStringLiteral("/indexed");
    const QString realtimeRoot = dir.path() + QStringLiteral("/realtime");
    ASSERT_TRUE(QDir().mkpath(indexedRoot));
    ASSERT_TRUE(QDir().mkpath(realtimeRoot));

    SmartDirDefinition definition = singleRootDefinition(indexedRoot);
    definition.roots.append({ QUrl::fromLocalFile(realtimeRoot), true });

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        if (request.options.method() == DFMSEARCH::SearchMethod::Indexed)
            return resultWith({ indexedRoot + QStringLiteral("/a.pdf"),
                                indexedRoot + QStringLiteral("/b.pdf") });
        return resultWith({ realtimeRoot + QStringLiteral("/c.pdf"),
                            realtimeRoot + QStringLiteral("/d.pdf") });
    };

    SmartDirQueryContext context = queryContext(indexedRoot);
    const QString indexedCanonical = QFileInfo(indexedRoot).canonicalFilePath();
    context.index.isInFileNameIndex = [indexedRoot, indexedCanonical](const QString &path) {
        return path == indexedRoot || (!indexedCanonical.isEmpty() && path == indexedCanonical);
    };

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Degraded);
    ASSERT_EQ(outcome.hits.size(), 4);
    QStringList paths;
    for (const SmartDirSearchHit &hit : outcome.hits)
        paths.append(hit.path);
    EXPECT_TRUE(paths.contains(indexedRoot + QStringLiteral("/a.pdf")));
    EXPECT_TRUE(paths.contains(indexedRoot + QStringLiteral("/b.pdf")));
    EXPECT_TRUE(paths.contains(realtimeRoot + QStringLiteral("/c.pdf")));
    EXPECT_TRUE(paths.contains(realtimeRoot + QStringLiteral("/d.pdf")));
}

TEST(SmartDirQueryControllerTest, MixedRootsCancelSkipsRealtimeGroup)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString indexedRoot = dir.path() + QStringLiteral("/indexed");
    const QString realtimeRoot = dir.path() + QStringLiteral("/realtime");
    ASSERT_TRUE(QDir().mkpath(indexedRoot));
    ASSERT_TRUE(QDir().mkpath(realtimeRoot));

    SmartDirDefinition definition = singleRootDefinition(indexedRoot);
    definition.roots.append({ QUrl::fromLocalFile(realtimeRoot), true });

    FakeBackend backend;
    SmartDirQueryContext context = queryContext(indexedRoot);
    const QString indexedCanonical = QFileInfo(indexedRoot).canonicalFilePath();
    context.index.isInFileNameIndex = [indexedRoot, indexedCanonical](const QString &path) {
        return path == indexedRoot || (!indexedCanonical.isEmpty() && path == indexedCanonical);
    };
    SmartDirQueryController controller(&backend, context);
    backend.handler = [&](const SmartDirSearchRequest &) {
        controller.cancel();
        return resultWith({ indexedRoot + QStringLiteral("/a.pdf") });
    };

    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_TRUE(outcome.cancelled);
    EXPECT_TRUE(outcome.hits.isEmpty());
    EXPECT_EQ(backend.requests.size(), 1);
}

TEST(SmartDirIndexStatusTest, IndexedDirectoryBoundary)
{
    const QStringList dirs { QStringLiteral("/home/u") };
    EXPECT_TRUE(SmartDirIndexStatus::isPathInIndexedDirectory(
            QStringLiteral("/home/u"), dirs));
    EXPECT_TRUE(SmartDirIndexStatus::isPathInIndexedDirectory(
            QStringLiteral("/home/u/Desktop"), dirs));
    EXPECT_TRUE(SmartDirIndexStatus::isPathInIndexedDirectory(
            QStringLiteral("/home/u/Desktop/"), dirs));
    EXPECT_FALSE(SmartDirIndexStatus::isPathInIndexedDirectory(
            QStringLiteral("/home/u2/Desktop"), dirs));
    EXPECT_TRUE(SmartDirIndexStatus::isPathInIndexedDirectory(
            QStringLiteral("/home/u/Desktop"), { QStringLiteral("/home/u/") }));
}

TEST(SmartDirIndexStatusTest, HiddenHomeRootUsesRealtimeWhenShowingHidden)
{
    SmartDirIndexSnapshot snapshot;
    snapshot.fileIndexSearchEnabled = true;
    snapshot.fileNameIndexReady = true;
    snapshot.fileNameIndexDirectoryAvailable = true;
    snapshot.isExternalMount = [](const QString &) { return false; };
    snapshot.isHiddenPathOrInHiddenDir = [](const QString &) { return false; };
    snapshot.isInFileNameIndex = [](const QString &) { return true; };

    const QString home = QDir::homePath();
    const SmartDirTargetRoots hidden =
            SmartDirIndexStatus::resolve(SmartDirTarget::FileName, { home }, snapshot, true);
    EXPECT_TRUE(hidden.roots.isEmpty());
    EXPECT_EQ(hidden.realtimeRoots, QStringList { home });
    EXPECT_TRUE(hidden.degraded);

    const SmartDirTargetRoots normal =
            SmartDirIndexStatus::resolve(SmartDirTarget::FileName, { home }, snapshot, false);
    EXPECT_EQ(normal.roots, QStringList { home });
    EXPECT_TRUE(normal.realtimeRoots.isEmpty());
    EXPECT_FALSE(normal.degraded);
}

TEST(SmartDirIndexStatusTest, BlacklistBoundaryAndSegments)
{
    const QStringList absoluteRules { QStringLiteral("/home/u/.cache") };
    EXPECT_TRUE(SmartDirIndexStatus::isPathBlacklisted(
            QStringLiteral("/home/u/.cache"), absoluteRules));
    EXPECT_TRUE(SmartDirIndexStatus::isPathBlacklisted(
            QStringLiteral("/home/u/.cache/data"), absoluteRules));
    EXPECT_FALSE(SmartDirIndexStatus::isPathBlacklisted(
            QStringLiteral("/home/u/.cache2/data"), absoluteRules));

    const QStringList segmentRules { QStringLiteral("Desktop") };
    EXPECT_TRUE(SmartDirIndexStatus::isPathBlacklisted(
            QStringLiteral("/home/u/Desktop/a.pdf"), segmentRules));
    EXPECT_FALSE(SmartDirIndexStatus::isPathBlacklisted(
            QStringLiteral("/home/u/Desktop2/a.pdf"), segmentRules));

    EXPECT_TRUE(SmartDirIndexStatus::isPathBlacklisted(
            QStringLiteral("/home/u/Desktop"), { QStringLiteral("/") }));
}

TEST(SmartDirQueryControllerTest, EntryKindControlsDirectoryFiltering)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords.clear();
    definition.targets = { QStringLiteral("fileName") };

    const QString file = root + QStringLiteral("/a.pdf");
    const QString subdir = root + QStringLiteral("/sub");

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        SmartDirSearchResult result;
        result.hits.append(makeHit(file));
        SmartDirSearchHit dirHit = makeHit(subdir);
        dirHit.isDir = true;
        result.hits.append(dirHit);
        return result;
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    definition.entryKind = SmartDirEntryKind::Any;
    SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-any")));
    EXPECT_EQ(outcome.hits.size(), 2);

    definition.entryKind = SmartDirEntryKind::DirectoriesOnly;
    outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-dir")));
    ASSERT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(outcome.hits.first().path, subdir);

    definition.entryKind = SmartDirEntryKind::FilesOnly;
    outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-file")));
    ASSERT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(outcome.hits.first().path, file);
}

TEST(SmartDirQueryControllerTest, KeywordOnlyRuleIncludesDirectories)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords = { QStringLiteral("obj-x86_64-linux-gnu") };
    definition.targets = { QStringLiteral("fileName") };
    EXPECT_EQ(definition.entryKind, SmartDirEntryKind::Any);

    const QString file = root + QStringLiteral("/obj-x86_64-linux-gnu.txt");
    const QString subdir = root + QStringLiteral("/obj-x86_64-linux-gnu");

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        DFMSEARCH::FileNameOptionsAPI api(
                const_cast<DFMSEARCH::SearchOptions &>(request.options));
        EXPECT_EQ(api.entryKind(), DFMSEARCH::SearchEntryKind::Any);
        SmartDirSearchResult result;
        result.hits.append(makeHit(file));
        SmartDirSearchHit dirHit = makeHit(subdir);
        dirHit.isDir = true;
        result.hits.append(dirHit);
        return result;
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-keyword")));
    EXPECT_EQ(outcome.hits.size(), 2);
}

TEST(SmartDirQueryControllerTest, FileTypeConditionForcesFilesOnlyAndFiltersDirectories)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords = { QStringLiteral("invoice") };
    definition.targets = { QStringLiteral("fileName") };
    definition.entryKind = SmartDirEntryKind::Any;
    definition.extensions = { QStringLiteral("xlsx") };
    EXPECT_EQ(definition.effectiveEntryKind(), SmartDirEntryKind::FilesOnly);

    const QString file = root + QStringLiteral("/invoice.xlsx");
    const QString subdir = root + QStringLiteral("/invoice-dir.xlsx");

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        DFMSEARCH::FileNameOptionsAPI api(
                const_cast<DFMSEARCH::SearchOptions &>(request.options));
        EXPECT_EQ(api.entryKind(), DFMSEARCH::SearchEntryKind::FilesOnly);
        SmartDirSearchResult result;
        result.hits.append(makeHit(file));
        SmartDirSearchHit dirHit = makeHit(subdir);
        dirHit.isDir = true;
        result.hits.append(dirHit);
        return result;
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-type")));
    ASSERT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(outcome.hits.first().path, file);
}

TEST(SmartDirQueryControllerTest, HiddenFlagsReachOptionsAndAllowHiddenHits)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords.clear();
    definition.targets = { QStringLiteral("fileName") };
    definition.hiddenOnly = true;
    definition.includeHidden = true;

    SmartDirSearchHit hidden = makeHit(root + QStringLiteral("/.hidden.pdf"));
    hidden.isHidden = true;
    SmartDirSearchHit visible = makeHit(root + QStringLiteral("/visible.pdf"));

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        const auto &opts = request.options;
        EXPECT_TRUE(opts.hiddenOnly());
        EXPECT_TRUE(opts.includeHidden());
        SmartDirSearchResult result;
        result.hits.append(hidden);
        result.hits.append(visible);
        return result;
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(backend.requests.size(), 1);
    EXPECT_EQ(outcome.hits.size(), 2);
}

TEST(SmartDirQueryControllerTest, ShortContentKeywordAlsoSearchesContentTarget)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords = { QStringLiteral("a") };
    definition.targets = { QStringLiteral("fileName"), QStringLiteral("content") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Ok);
    ASSERT_EQ(backend.requests.size(), 2);
    EXPECT_EQ(backend.requests.at(0).target, SmartDirTarget::FileName);
    EXPECT_EQ(backend.requests.at(1).target, SmartDirTarget::Content);
}

TEST(SmartDirQueryControllerTest, ShortKeywordOnlyContentSearchesContent)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords = { QStringLiteral("a") };
    definition.targets = { QStringLiteral("content") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };
    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Ok);
    ASSERT_EQ(backend.requests.size(), 1);
    EXPECT_EQ(backend.requests.first().target, SmartDirTarget::Content);
    ASSERT_EQ(outcome.hits.size(), 1);
}

TEST(SmartDirQueryControllerTest, EntryKindFlagsReachFileNameOptions)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords.clear();
    definition.targets = { QStringLiteral("fileName") };
    definition.entryKind = SmartDirEntryKind::DirectoriesOnly;
    definition.extensions = { QStringLiteral("pdf") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        DFMSEARCH::FileNameOptionsAPI api(
                const_cast<DFMSEARCH::SearchOptions &>(request.options));
        EXPECT_EQ(api.entryKind(), DFMSEARCH::SearchEntryKind::DirectoriesOnly);
        return resultWith({});
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    controller.query(definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));
    EXPECT_EQ(backend.requests.size(), 1);
}


TEST(SmartDirQueryControllerTest, ExcludeNamePatternsFilterMatchingFileNames)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.keywords.clear();
    definition.targets = { QStringLiteral("fileName") };
    definition.excludeNamePatterns = { QStringLiteral("*_thumb.jpg") };

    const QString thumb = root + QStringLiteral("/abc_thumb.jpg");
    const QString keep = root + QStringLiteral("/abc.jpg");

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        return resultWith({ thumb, keep });
    };

    SmartDirQueryController controller(&backend, queryContext(root));
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    ASSERT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(outcome.hits.first().path, keep);
}

TEST(SmartDirQueryControllerTest, FileIndexDisabledHardStopsWithoutRealtimeFallback)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        ADD_FAILURE() << "realtime fallback must not run when file index is off";
        return resultWith({});
    };

    SmartDirQueryContext context = queryContext(root);
    context.index.fileIndexSearchEnabled = false;

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Failed);
    EXPECT_EQ(outcome.state.errorString, QStringLiteral("file-index-disabled"));
    EXPECT_TRUE(outcome.hits.isEmpty());
    EXPECT_TRUE(backend.requests.isEmpty());
    EXPECT_TRUE(outcome.state.degradedTargets.contains(QStringLiteral("fileName")));
}

TEST(SmartDirQueryControllerTest, FileIndexFailureHardStopsWithoutRealtimeFallback)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        ADD_FAILURE() << "realtime fallback must not run when file index failed";
        return resultWith({});
    };

    SmartDirQueryContext context = queryContext(root);
    context.runtime.fileName.enabled = true;
    context.runtime.fileName.known = true;
    context.runtime.fileName.state = QStringLiteral("Failed");

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Failed);
    EXPECT_EQ(outcome.state.errorString, QStringLiteral("file-index-failed"));
    EXPECT_TRUE(outcome.hits.isEmpty());
    EXPECT_TRUE(backend.requests.isEmpty());
}

TEST(SmartDirQueryControllerTest, FileIndexBuildingWithoutOldIndexDoesNotRealtime)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &) {
        ADD_FAILURE() << "realtime fallback must not run while the index is building";
        return resultWith({});
    };

    SmartDirQueryContext context = queryContext(root);
    context.index.fileNameIndexReady = false;
    context.index.fileNameIndexDirectoryAvailable = false;
    context.runtime.fileName.enabled = true;
    context.runtime.fileName.known = true;
    context.runtime.fileName.state = QStringLiteral("Running");

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Empty);
    EXPECT_TRUE(outcome.hits.isEmpty());
    EXPECT_TRUE(backend.requests.isEmpty());
}

TEST(SmartDirQueryControllerTest, FileIndexBuildingWithOldIndexUsesIndexed)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        EXPECT_EQ(request.options.method(), DFMSEARCH::SearchMethod::Indexed);
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryContext context = queryContext(root);
    context.index.fileNameIndexReady = false;
    context.index.fileNameIndexDirectoryAvailable = true;
    context.runtime.fileName.enabled = true;
    context.runtime.fileName.known = true;
    context.runtime.fileName.state = QStringLiteral("Running");

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    EXPECT_EQ(outcome.state.status, SmartDirQueryStatus::Ok);
    EXPECT_EQ(outcome.hits.size(), 1);
    ASSERT_EQ(backend.requests.size(), 1);
    EXPECT_EQ(backend.requests.first().options.method(),
              DFMSEARCH::SearchMethod::Indexed);
}

TEST(SmartDirQueryControllerTest, DisabledContentAndOcrTargetsAreNotSearched)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    SmartDirDefinition definition = singleRootDefinition(root);
    definition.targets = { QStringLiteral("fileName"), QStringLiteral("content"),
                           QStringLiteral("ocr") };

    FakeBackend backend;
    backend.handler = [&](const SmartDirSearchRequest &request) {
        EXPECT_EQ(request.target, SmartDirTarget::FileName);
        return resultWith({ root + QStringLiteral("/a.pdf") });
    };

    SmartDirQueryContext context = queryContext(root);
    context.runtime.content.enabled = false;
    context.runtime.ocr.enabled = false;

    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    ASSERT_EQ(backend.requests.size(), 1);
    EXPECT_EQ(backend.requests.first().target, SmartDirTarget::FileName);
    EXPECT_TRUE(outcome.state.degradedTargets.contains(QStringLiteral("content")));
    EXPECT_TRUE(outcome.state.degradedTargets.contains(QStringLiteral("ocr")));
    EXPECT_EQ(outcome.hits.size(), 1);
}

TEST(SmartDirQueryControllerTest, MimeCategoriesUseSharedClassificationPostFilter)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString root = dir.path();
    const QString pngPath = root + QStringLiteral("/image.png");
    const QString txtPath = root + QStringLiteral("/notes.txt");
    {
        QFile png(pngPath);
        ASSERT_TRUE(png.open(QIODevice::WriteOnly));
        png.write("\x89PNG\r\n\x1a\n", 8);
    }
    {
        QFile txt(txtPath);
        ASSERT_TRUE(txt.open(QIODevice::WriteOnly));
        txt.write("hello");
    }

    SmartDirDefinition definition = singleRootDefinition(root);
    definition.mimeCategories = { QStringLiteral("image") };

    FakeBackend backend;
    backend.handler = [pngPath, txtPath](const SmartDirSearchRequest &) {
        return resultWith({ pngPath, txtPath });
    };
    SmartDirQueryContext context = queryContext(root);
    SmartDirQueryController controller(&backend, context);
    const SmartDirQueryOutcome outcome = controller.query(
            definition, {}, QUrl(QStringLiteral("smartdirectory:///sd-test")));

    ASSERT_EQ(outcome.hits.size(), 1);
    EXPECT_EQ(outcome.hits.first().path, pngPath);
}
