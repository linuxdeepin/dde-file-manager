// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirfileinfo.h"
#include "common/smartdirhelper.h"
#include "query/smartdirindexmonitor.h"
#include "query/smartdirquerycoordinator.h"

#include "stubext.h"

#include <QDir>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE

TEST(SmartDirFileInfoTest, ResultRootExistsSoUpNavigationCanReachTheRedirect)
{
    // "up" from a rule page resolves to the bare result root, which has no rule
    // id. It is a virtual landing page that redirects to the home page, so it
    // must report existence: FileOperatorHelper::openFilesByMode aborts the
    // navigation on !exists() before the redirect hook can run, which surfaced
    // as "Failed to open file - file not found: smartdirectory:/".
    SmartDirFileInfo root(SmartDirHelper::resultRootUrl());
    EXPECT_TRUE(root.exists());
    EXPECT_TRUE(root.isAttributes(FileInfo::FileIsType::kIsDir));

    // The declared parent of the result root is the home page.
    EXPECT_EQ(root.urlOf(FileInfo::FileUrlInfoType::kParentUrl), SmartDirHelper::homeRootUrl());
}

TEST(SmartDirFileInfoTest, ResultPageOfAnUnknownRuleDoesNotExist)
{
    SmartDirStorage::instance()->reload();

    SmartDirFileInfo missing(SmartDirHelper::resultUrl(QStringLiteral("sd-unknown-for-test")));
    EXPECT_FALSE(missing.exists());
}

TEST(SmartDirFileInfoTest, ResultRootReportsWritableToKeepShortcutsSilent)
{
    // Smart directory pages enforce read-only through hooks and menu
    // filtering. The fileoperations plugin follows the same workspace
    // shortcut hooks and pops a "no permission" dialog for non-writable
    // roots before the smart directory hook runs, so the virtual root has
    // to report itself writable; the write is then blocked silently.
    SmartDirFileInfo root(SmartDirHelper::resultUrl(QStringLiteral("sd-writable-test")));
    EXPECT_TRUE(root.isAttributes(FileInfo::FileIsType::kIsWritable));
}

TEST(SmartDirFileInfoTest, StaleHardStopFailureDoesNotShowGenericSearchFailedAfterEnable)
{
    const QUrl url = SmartDirHelper::resultUrl(QStringLiteral("sd-stale-hardstop"));
    SmartDirQueryState state;
    state.url = url;
    state.generation = 1;
    state.status = SmartDirQueryStatus::Failed;
    state.errorString = QStringLiteral("file-index-disabled");
    SmartDirQueryCoordinator::instance()->publish(state);

    SmartDirFileInfo info(url);
    EXPECT_TRUE(info.viewOfTip(ViewInfoType::kEmptyDir).isEmpty());
    EXPECT_TRUE(info.viewOfTip(ViewInfoType::kEmptyDirDescription).isEmpty());

    state.errorString = QStringLiteral("file-index-failed");
    state.generation = 2;
    SmartDirQueryCoordinator::instance()->publish(state);
    EXPECT_TRUE(info.viewOfTip(ViewInfoType::kEmptyDir).isEmpty());
    EXPECT_TRUE(info.viewOfTip(ViewInfoType::kEmptyDirDescription).isEmpty());
}

TEST(SmartDirFileInfoTest, BuildingHintOverridesStaleHardStopFailureTip)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    SmartDirDefinition rule;
    rule.id = QStringLiteral("sd-building-empty-tip");
    rule.name = QStringLiteral("Building rule");
    rule.targets = { QStringLiteral("fileName") };
    rule.roots = { SmartDirRoot { QUrl::fromLocalFile(root.path()), true } };

    auto *monitor = SmartDirIndexMonitor::instance();
    const SmartDirIndexRuntimeSnapshot previous = monitor->snapshot();
    SmartDirIndexRuntimeSnapshot runtime;
    runtime.fileName = { false, true, false, QString() };
    runtime.content = { true, true, false, QStringLiteral("Idle") };
    runtime.ocr = { true, true, false, QStringLiteral("Idle") };
    monitor->setSnapshotForTest(runtime);

    const QString ruleId = rule.id;
    const QUrl url = SmartDirHelper::resultUrl(ruleId);
    SmartDirQueryState state;
    state.url = url;
    state.generation = 1;
    state.status = SmartDirQueryStatus::Failed;
    state.errorString = QStringLiteral("file-index-disabled");
    SmartDirQueryCoordinator::instance()->publish(state);

    stub_ext::StubExt stub;
    stub.set_lamda(&DFMSEARCH::Global::isFileNameIndexReadyForSearch, []() { return false; });
    stub.set_lamda(ADDR(SmartDirStorage, definition),
                   [&rule](SmartDirStorage *, const QString &id) -> const SmartDirDefinition * {
                       return id == rule.id ? &rule : nullptr;
                   });

    SmartDirFileInfo info(url);
    EXPECT_EQ(info.viewOfTip(ViewInfoType::kEmptyDir),
              QObject::tr("Unable to get files for this directory"));

    // User clicks Enable: the runtime switch flips immediately while the
    // actual daemon state is still unknown. The old hard-stop query failure
    // must not turn into "Search failed" while the build is starting.
    SmartDirIndexRuntimeSnapshot enabledUnknown = runtime;
    enabledUnknown.fileName = { true, false, false, QString() };
    monitor->setSnapshotForTest(enabledUnknown);
    EXPECT_TRUE(info.viewOfTip(ViewInfoType::kEmptyDir).isEmpty());
    EXPECT_TRUE(info.viewOfTip(ViewInfoType::kEmptyDirDescription).isEmpty());

    SmartDirIndexRuntimeSnapshot building = runtime;
    building.fileName = { true, true, false, QStringLiteral("Running") };
    monitor->setSnapshotForTest(building);
    EXPECT_EQ(info.viewOfTip(ViewInfoType::kEmptyDir),
              QObject::tr("No files match the current conditions"));
    EXPECT_EQ(info.viewOfTip(ViewInfoType::kEmptyDirDescription),
              QObject::tr("File index is being built. Click Refresh after it completes to view complete results."));

    monitor->setSnapshotForTest(previous);
    monitor->flush();
}
