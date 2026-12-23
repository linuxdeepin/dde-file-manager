// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirhelper.h"
#include "common/smartdirwatcher.h"
#include "menus/smartdirmenuscene.h"
#include "storage/smartdiroperations.h"

#include <dfm-base/dfm_menu_defines.h>
#include <dfm-base/utils/dialogmanager.h>
#include <dfm-base/utils/sysinfoutils.h>

#include <dfm-framework/dpf.h>

#include <DDesktopServices>

#include <QAction>
#include <memory>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QProcess>
#include <QScopedPointer>
#include <QVariantMap>

#include <gtest/gtest.h>
#include "stubext.h"

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE
DGUI_USE_NAMESPACE
using namespace smartdir_test;

namespace {

int errorCode(SmartDirError error)
{
    return static_cast<int>(error);
}

QString exclusionFile(const TestEnv &env, const QString &id)
{
    return env.exclusionsPath() + QLatin1Char('/') + id + QStringLiteral(".json");
}

constexpr char kRemoveActionId[] = "smartdir-remove-from-here";
constexpr char kOpenFileLocationActionId[] = "open-file-location";

QAction *findActionById(QMenu &menu, const QString &id)
{
    for (QAction *action : menu.actions()) {
        if (action->property(ActionPropertyKey::kActionID).toString() == id)
            return action;
    }
    return nullptr;
}

QAction *findRemoveAction(QMenu &menu)
{
    return findActionById(menu, QLatin1String(kRemoveActionId));
}

QAction *findOpenFileLocationAction(QMenu &menu)
{
    return findActionById(menu, QLatin1String(kOpenFileLocationActionId));
}

}   // namespace

namespace smartdir_exclusion_menu_test {

class FakeWorkspaceSlots final : public QObject
{
    Q_OBJECT

public:
    struct HintCall
    {
        quint64 winId;
        QVariantMap content;
    };

    static FakeWorkspaceSlots *instance()
    {
        static FakeWorkspaceSlots ins;
        return &ins;
    }

    void install()
    {
        static const bool installed = [this]() {
            dpfSlotChannel->connect(QStringLiteral("dfmplugin_workspace"),
                                    QStringLiteral("slot_RefreshDir"),
                                    this, &FakeWorkspaceSlots::handleRefreshDir);
            dpfSlotChannel->connect(QStringLiteral("dfmplugin_workspace"),
                                    QStringLiteral("slot_ShowViewHint"),
                                    this, &FakeWorkspaceSlots::handleShowViewHint);
            return true;
        }();
        Q_UNUSED(installed)
    }

    void reset()
    {
        refreshCalls.clear();
        hintCalls.clear();
    }

    QList<QList<QUrl>> refreshCalls;
    QList<HintCall> hintCalls;

public slots:
    void handleRefreshDir(const QList<QUrl> &urls)
    {
        refreshCalls.append(urls);
    }

    QObject *handleShowViewHint(const quint64 winId, const QVariantMap &content)
    {
        hintCalls.append({ winId, content });
        return nullptr;
    }
};

class SlotRegistrar final : public ::testing::Environment
{
public:
    void SetUp() override
    {
        static const bool registered = []() {
            dpfEvent->registerEventType(DPF_NAMESPACE::EventStratege::kSlot,
                                        QStringLiteral("dfmplugin_workspace"),
                                        QStringLiteral("slot_RefreshDir"));
            dpfEvent->registerEventType(DPF_NAMESPACE::EventStratege::kSlot,
                                        QStringLiteral("dfmplugin_workspace"),
                                        QStringLiteral("slot_ShowViewHint"));
            return true;
        }();
        Q_UNUSED(registered)
    }
};

const auto exclusionMenuEnvRegistered = []() {
    ::testing::AddGlobalTestEnvironment(new SlotRegistrar);
    return true;
}();

}   // namespace smartdir_exclusion_menu_test

class SmartDirExclusionMenuTest : public ::testing::Test
{
protected:
    using FakeSlots = smartdir_exclusion_menu_test::FakeWorkspaceSlots;

    void SetUp() override
    {
        stub.clear();
        FakeSlots::instance()->install();
        FakeSlots::instance()->reset();

        rule = makeDefinition(QStringLiteral("sd-exclude"), tempDir.path(),
                              QStringLiteral("Exclusion rule"));
        rule.kind = SmartDirKind::User;
        fileA = tempDir.path() + QStringLiteral("/a.pdf");
        fileB = tempDir.path() + QStringLiteral("/b.pdf");
        ASSERT_TRUE(writeRaw(fileA, "a"));
        ASSERT_TRUE(writeRaw(fileB, "b"));

        definitionAvailable = true;
        addResult = SmartDirError::NoError;
        queuedResults.clear();
        exclusionCalls.clear();
        errorDialogs.clear();

        stub.set_lamda(ADDR(SmartDirOperations, definition),
                       [this](SmartDirOperations *, const QString &id) -> const SmartDirDefinition * {
                           return (definitionAvailable && id == rule.id) ? &rule : nullptr;
                       });
        stub.set_lamda(ADDR(SmartDirOperations, addExclusion),
                       [this](SmartDirOperations *, const QString &id, const QString &path,
                              QString *detail) -> SmartDirError {
                           exclusionCalls.append({ id, path });
                           const SmartDirError result =
                                   queuedResults.isEmpty() ? addResult : queuedResults.takeFirst();
                           if (result != SmartDirError::NoError && detail)
                               *detail = QStringLiteral("stub detail");
                           return result;
                       });
        stub.set_lamda(ADDR(DialogManager, showErrorDialog),
                       [this](DialogManager *, const QString &title, const QString &message) {
                           errorDialogs.append({ title, message });
                       });
    }

    void TearDown() override
    {
        stub.clear();
        FakeSlots::instance()->reset();
    }

    std::unique_ptr<SmartDirMenuScene> makeScene(const QUrl &currentDir,
                                                 bool emptyArea,
                                                 const QList<QUrl> &selected,
                                                 quint64 winId = 4242)
    {
        SmartDirMenuCreator creator;
        std::unique_ptr<SmartDirMenuScene> scene(
                dynamic_cast<SmartDirMenuScene *>(creator.create()));
        EXPECT_NE(scene.get(), nullptr);
        QVariantHash params;
        params.insert(MenuParamKey::kCurrentDir, currentDir);
        params.insert(MenuParamKey::kIsEmptyArea, emptyArea);
        params.insert(MenuParamKey::kSelectFiles, QVariant::fromValue(selected));
        params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(winId));
        EXPECT_TRUE(scene->initialize(params));
        return scene;
    }

    QTemporaryDir tempDir;
    SmartDirDefinition rule;
    QString fileA;
    QString fileB;
    bool definitionAvailable { true };
    SmartDirError addResult { SmartDirError::NoError };
    QList<SmartDirError> queuedResults;
    QList<QPair<QString, QString>> exclusionCalls;
    QList<QPair<QString, QString>> errorDialogs;
    stub_ext::StubExt stub;
};

TEST_F(SmartDirExclusionMenuTest, AddsActionForFormalUserResultAndRemovesAllSelected)
{
    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    auto scene =
            makeScene(resultUrl, false, { QUrl::fromLocalFile(fileA), QUrl::fromLocalFile(fileB) });

    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);

    QAction *action = findRemoveAction(menu);
    ASSERT_NE(action, nullptr);
    EXPECT_TRUE(action->isVisible());
    EXPECT_TRUE(action->isEnabled());
    EXPECT_EQ(scene->scene(action), scene.get());

    EXPECT_TRUE(scene->triggered(action));
    ASSERT_EQ(exclusionCalls.size(), 2);
    EXPECT_EQ(exclusionCalls.at(0).first, rule.id);
    EXPECT_EQ(exclusionCalls.at(0).second, fileA);
    EXPECT_EQ(exclusionCalls.at(1).first, rule.id);
    EXPECT_EQ(exclusionCalls.at(1).second, fileB);
    ASSERT_EQ(FakeSlots::instance()->refreshCalls.size(), 1);
    EXPECT_EQ(FakeSlots::instance()->refreshCalls.first(), QList<QUrl> { resultUrl });
    EXPECT_TRUE(FakeSlots::instance()->hintCalls.isEmpty());
    EXPECT_TRUE(errorDialogs.isEmpty());
}

TEST_F(SmartDirExclusionMenuTest, MixedSelectionExcludesOnlyEligibleFiles)
{
    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    auto scene = makeScene(resultUrl, false,
                           { QUrl::fromLocalFile(tempDir.path()),
                             QUrl(QStringLiteral("trash:///a.pdf")),
                             QUrl::fromLocalFile(fileA) });

    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);

    QAction *action = findRemoveAction(menu);
    ASSERT_NE(action, nullptr);
    EXPECT_TRUE(action->isVisible());

    EXPECT_TRUE(scene->triggered(action));
    ASSERT_EQ(exclusionCalls.size(), 1);
    EXPECT_EQ(exclusionCalls.first().second, fileA);
}

TEST_F(SmartDirExclusionMenuTest, HiddenWhenNotUserFormalFileContext)
{
    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    auto expectNoAction = [this](const QUrl &url, bool emptyArea, const QList<QUrl> &selected) {
        auto scene = makeScene(url, emptyArea, selected);
        QMenu menu;
        EXPECT_TRUE(scene->create(&menu));
        scene->updateState(&menu);
        EXPECT_EQ(findRemoveAction(menu), nullptr);
    };

    expectNoAction(SmartDirHelper::previewUrl(QStringLiteral("preview-exclude")), false,
                   { QUrl::fromLocalFile(fileA) });
    expectNoAction(resultUrl, true, { QUrl::fromLocalFile(fileA) });
    expectNoAction(resultUrl, false, {});
    expectNoAction(resultUrl, false, { QUrl(QStringLiteral("trash:///a.pdf")) });
    expectNoAction(resultUrl, false, { QUrl::fromLocalFile(tempDir.path()) });

    rule.kind = SmartDirKind::Preset;
    expectNoAction(resultUrl, false, { QUrl::fromLocalFile(fileA) });
    rule.kind = SmartDirKind::User;

    definitionAvailable = false;
    expectNoAction(resultUrl, false, { QUrl::fromLocalFile(fileA) });
}

TEST_F(SmartDirExclusionMenuTest, LimitShowsInAppHintWithoutRefreshing)
{
    addResult = SmartDirError::LimitReached;
    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    auto scene =
            makeScene(resultUrl, false, { QUrl::fromLocalFile(fileA) }, 7777);

    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);
    QAction *action = findRemoveAction(menu);
    ASSERT_NE(action, nullptr);

    EXPECT_TRUE(scene->triggered(action));
    ASSERT_EQ(exclusionCalls.size(), 1);
    EXPECT_TRUE(FakeSlots::instance()->refreshCalls.isEmpty());
    ASSERT_EQ(FakeSlots::instance()->hintCalls.size(), 1);
    EXPECT_EQ(FakeSlots::instance()->hintCalls.first().winId, 7777);
    EXPECT_EQ(FakeSlots::instance()->hintCalls.first().content.value(QStringLiteral("text")).toString(),
              QStringLiteral("Unable to remove. The removal limit for this directory has been reached."));
    EXPECT_TRUE(errorDialogs.isEmpty());
}

TEST_F(SmartDirExclusionMenuTest, MultiSelectionStopsAtLimitAndKeepsCompletedRemovals)
{
    queuedResults = { SmartDirError::NoError, SmartDirError::LimitReached };
    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    auto scene =
            makeScene(resultUrl, false, { QUrl::fromLocalFile(fileA), QUrl::fromLocalFile(fileB) });

    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);
    QAction *action = findRemoveAction(menu);
    ASSERT_NE(action, nullptr);

    EXPECT_TRUE(scene->triggered(action));
    ASSERT_EQ(exclusionCalls.size(), 2);
    EXPECT_EQ(exclusionCalls.at(0).second, fileA);
    EXPECT_EQ(exclusionCalls.at(1).second, fileB);
    ASSERT_EQ(FakeSlots::instance()->refreshCalls.size(), 1);
    EXPECT_EQ(FakeSlots::instance()->refreshCalls.first(), QList<QUrl> { resultUrl });
    ASSERT_EQ(FakeSlots::instance()->hintCalls.size(), 1);
    EXPECT_TRUE(errorDialogs.isEmpty());
}

TEST_F(SmartDirExclusionMenuTest, NotifiesMatchingWatcherInsteadOfFullRefresh)
{
    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    SmartDirWatcher watcher(resultUrl);
    QList<QUrl> removed;
    QObject::connect(&watcher, &AbstractFileWatcher::fileDeleted, &watcher,
                     [&removed](const QUrl &url) { removed.append(url); });

    auto scene = makeScene(resultUrl, false,
                           { QUrl::fromLocalFile(fileA), QUrl::fromLocalFile(fileB) });
    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);
    QAction *action = findRemoveAction(menu);
    ASSERT_NE(action, nullptr);

    EXPECT_TRUE(scene->triggered(action));
    ASSERT_EQ(exclusionCalls.size(), 2);
    EXPECT_EQ(removed, (QList<QUrl> { QUrl::fromLocalFile(fileA), QUrl::fromLocalFile(fileB) }));
    EXPECT_TRUE(FakeSlots::instance()->refreshCalls.isEmpty());
}

TEST(SmartDirWatcherTest, NotifyFileDeletedTargetsMatchingRootsOnly)
{
    const QUrl root = SmartDirHelper::resultUrl(QStringLiteral("sd-watch-root"));
    const QUrl otherRoot = SmartDirHelper::resultUrl(QStringLiteral("sd-watch-other"));
    const QUrl fileUrl = QUrl::fromLocalFile(QStringLiteral("/tmp/watch.pdf"));

    QList<QUrl> first;
    QList<QUrl> second;
    QList<QUrl> other;
    {
        SmartDirWatcher firstWatcher(root);
        SmartDirWatcher secondWatcher(root);
        SmartDirWatcher otherWatcher(otherRoot);
        QObject::connect(&firstWatcher, &AbstractFileWatcher::fileDeleted, &firstWatcher,
                         [&first](const QUrl &url) { first.append(url); });
        QObject::connect(&secondWatcher, &AbstractFileWatcher::fileDeleted, &secondWatcher,
                         [&second](const QUrl &url) { second.append(url); });
        QObject::connect(&otherWatcher, &AbstractFileWatcher::fileDeleted, &otherWatcher,
                         [&other](const QUrl &url) { other.append(url); });

        EXPECT_EQ(SmartDirWatcher::notifyFileDeleted(root, fileUrl), 2);
        EXPECT_EQ(first, QList<QUrl> { fileUrl });
        EXPECT_EQ(second, QList<QUrl> { fileUrl });
        EXPECT_TRUE(other.isEmpty());

        EXPECT_EQ(SmartDirWatcher::notifyFileDeleted(otherRoot, fileUrl), 1);
        EXPECT_EQ(other, QList<QUrl> { fileUrl });
    }
    EXPECT_EQ(SmartDirWatcher::notifyFileDeleted(root, fileUrl), 0);
}

TEST_F(SmartDirExclusionMenuTest, FailureReportsErrorWithoutRefreshing)
{
    addResult = SmartDirError::IoError;
    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    auto scene =
            makeScene(resultUrl, false, { QUrl::fromLocalFile(fileA) });

    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);
    QAction *action = findRemoveAction(menu);
    ASSERT_NE(action, nullptr);

    EXPECT_TRUE(scene->triggered(action));
    ASSERT_EQ(exclusionCalls.size(), 1);
    EXPECT_TRUE(FakeSlots::instance()->refreshCalls.isEmpty());
    EXPECT_TRUE(FakeSlots::instance()->hintCalls.isEmpty());
    ASSERT_EQ(errorDialogs.size(), 1);
    EXPECT_EQ(errorDialogs.first().second, QStringLiteral("stub detail"));
}

TEST_F(SmartDirExclusionMenuTest, OpenFileLocationActionOpensSelectedLocalFiles)
{
    stub.set_lamda(SysInfoUtils::isRootUser, [] { return false; });
    QStringList opened;
    auto showFileItem =
            qOverload<const QString &, const QString &>(&DDesktopServices::showFileItem);
    stub.set_lamda(showFileItem,
                   [&opened](const QString &path, const QString &) -> bool {
                       opened.append(path);
                       return true;
                   });

    const QUrl resultUrl = SmartDirHelper::resultUrl(rule.id);
    auto scene = makeScene(resultUrl, false,
                           { QUrl::fromLocalFile(fileA),
                             QUrl(QStringLiteral("trash:///virtual.pdf")),
                             QUrl::fromLocalFile(fileB) });

    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);

    QAction *action = findOpenFileLocationAction(menu);
    ASSERT_NE(action, nullptr);
    EXPECT_TRUE(action->isVisible());
    EXPECT_EQ(scene->scene(action), scene.get());

    EXPECT_TRUE(scene->triggered(action));
    EXPECT_EQ(opened, (QStringList { fileA, fileB }));
}

TEST_F(SmartDirExclusionMenuTest, OpenFileLocationActionRootUserUsesCommandLine)
{
    stub.set_lamda(SysInfoUtils::isRootUser, [] { return true; });
    QString program;
    QStringList arguments;
    typedef bool (*StartFunc)(const QString &, const QStringList &, const QString &, qint64 *);
    auto startDetached = static_cast<StartFunc>(QProcess::startDetached);
    stub.set_lamda(startDetached,
                   [&program, &arguments](const QString &cmd, const QStringList &args,
                                          const QString &, qint64 *) -> bool {
                       program = cmd;
                       arguments = args;
                       return true;
                   });

    auto scene = makeScene(SmartDirHelper::resultUrl(rule.id), false,
                           { QUrl::fromLocalFile(fileA) });
    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    scene->updateState(&menu);
    QAction *action = findOpenFileLocationAction(menu);
    ASSERT_NE(action, nullptr);

    EXPECT_TRUE(scene->triggered(action));
    EXPECT_EQ(program, QStringLiteral("dde-file-manager"));
    EXPECT_EQ(arguments, (QStringList { QStringLiteral("--show-item"), fileA,
                                        QStringLiteral("--raw") }));
}

TEST_F(SmartDirExclusionMenuTest, OpenFileLocationActionVisibility)
{
    const QList<QUrl> selected { QUrl::fromLocalFile(fileA) };
    auto expectVisible = [this](const QUrl &url, bool emptyArea, const QList<QUrl> &files,
                                bool visible) {
        auto scene = makeScene(url, emptyArea, files);
        QMenu menu;
        EXPECT_TRUE(scene->create(&menu));
        scene->updateState(&menu);
        QAction *action = findOpenFileLocationAction(menu);
        if (!visible)
            EXPECT_TRUE(!action || !action->isVisible());
        else
            EXPECT_TRUE(action && action->isVisible());
    };

    expectVisible(SmartDirHelper::resultUrl(rule.id), false, selected, true);
    expectVisible(SmartDirHelper::previewUrl(QStringLiteral("preview-open-location")), false,
                  selected, true);
    expectVisible(SmartDirHelper::resultUrl(rule.id), true, selected, false);
    expectVisible(SmartDirHelper::resultUrl(rule.id), false, {}, false);
    expectVisible(SmartDirHelper::resultUrl(rule.id), false,
                  { QUrl(QStringLiteral("trash:///virtual.pdf")) }, false);
}

TEST(SmartDirExclusionsTest, AddRemovePersist)
{
    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    QString detail;

    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();

    const QString path = env.dir.path() + QStringLiteral("/file.pdf");
    ASSERT_EQ(errorCode(storage.addExclusion(QStringLiteral("sd-one"), path, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();
    EXPECT_EQ(storage.exclusions(QStringLiteral("sd-one")), QStringList { path });
    EXPECT_TRUE(QFileInfo::exists(exclusionFile(env, QStringLiteral("sd-one"))));

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    EXPECT_EQ(reloaded.exclusions(QStringLiteral("sd-one")), QStringList { path });

    ASSERT_EQ(errorCode(reloaded.addExclusion(QStringLiteral("sd-one"), path, &detail)),
              errorCode(SmartDirError::NoError));
    EXPECT_EQ(reloaded.exclusions(QStringLiteral("sd-one")).size(), 1);

    ASSERT_EQ(errorCode(reloaded.removeExclusion(QStringLiteral("sd-one"), path, &detail)),
              errorCode(SmartDirError::NoError));
    EXPECT_TRUE(reloaded.exclusions(QStringLiteral("sd-one")).isEmpty());
}

TEST(SmartDirExclusionsTest, LimitAndValidation)
{
    TestEnv env;
    env.config.maxExclusionsPerDefinition = 1;

    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError));

    EXPECT_EQ(errorCode(storage.addExclusion(QStringLiteral("sd-one"),
                                             QStringLiteral("relative/path"), &detail)),
              errorCode(SmartDirError::InvalidField));

    ASSERT_EQ(errorCode(storage.addExclusion(QStringLiteral("sd-one"),
                                             env.dir.path() + QStringLiteral("/a.pdf"), &detail)),
              errorCode(SmartDirError::NoError));
    EXPECT_EQ(errorCode(storage.addExclusion(QStringLiteral("sd-one"),
                                             env.dir.path() + QStringLiteral("/b.pdf"), &detail)),
              errorCode(SmartDirError::LimitReached));
}

TEST(SmartDirExclusionsTest, PresetReadOnly)
{
    TestEnv env;
    ASSERT_TRUE(writeJson(env.paths.presetDataDirs.first()
                                  + QStringLiteral("/preset-test.json"),
                          presetObject(QStringLiteral("preset-test"))));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    QString detail;
    EXPECT_EQ(errorCode(storage.addExclusion(QStringLiteral("preset-test"),
                                             env.dir.path() + QStringLiteral("/a.pdf"), &detail)),
              errorCode(SmartDirError::PresetReadOnly));
}

TEST(SmartDirExclusionsTest, CorruptFileBackedUp)
{
    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError));

    QDir().mkpath(env.exclusionsPath());
    ASSERT_TRUE(writeRaw(exclusionFile(env, QStringLiteral("sd-one")), QByteArray("bad")));

    EXPECT_TRUE(storage.exclusions(QStringLiteral("sd-one")).isEmpty());
    const QStringList backups = QDir(env.exclusionsPath()).entryList(
            { QStringLiteral("sd-one.json.corrupt-*") }, QDir::Files);
    EXPECT_EQ(backups.size(), 1);

    ASSERT_EQ(errorCode(storage.addExclusion(QStringLiteral("sd-one"),
                                             env.dir.path() + QStringLiteral("/a.pdf"), &detail)),
              errorCode(SmartDirError::NoError));
}

TEST(SmartDirExclusionsTest, DeleteRuleCleansExclusion)
{
    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError));
    ASSERT_EQ(errorCode(storage.addExclusion(QStringLiteral("sd-one"),
                                             env.dir.path() + QStringLiteral("/a.pdf"), &detail)),
              errorCode(SmartDirError::NoError));

    ASSERT_EQ(errorCode(storage.deleteDefinition(QStringLiteral("sd-one"), &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();

    EXPECT_FALSE(QFileInfo::exists(exclusionFile(env, QStringLiteral("sd-one"))));
    EXPECT_FALSE(storage.containsDefinition(QStringLiteral("sd-one")));

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    EXPECT_FALSE(reloaded.containsDefinition(QStringLiteral("sd-one")));
}

#include "test_smartdirexclusions.moc"
