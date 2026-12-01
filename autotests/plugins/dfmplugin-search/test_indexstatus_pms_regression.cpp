// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// PMS sev-2 regression tests for IndexStatusController waiting/failed states.
//
// PMS:384803 — anything keeps crashing, index stuck in "WaitingUpgrade".
//   The "立即更新" (href="manual") link must trigger forceUpdateIndex so the
//   user can force a re-index even while the upgrade-wait state is active.
//
// PMS:384711 — clicking "立即更新索引" button prompts "等待空闲" (WaitingIdle).
//   The "仍要更新" (href="bypass") link must trigger updateIndexBypassEnv so
//   the user can bypass the idle-wait and start indexing.
//
// PMS:383887 — after system upgrade, file index update fails.  The controller
//   must show the Failed status with a retry link when indexStatusResult
//   reports success=false, and the retry link (href="manual") must trigger
//   forceUpdateIndex.

#include <gtest/gtest.h>
#include <QSignalSpy>

#include "stubext.h"

#include <dfm-search/dsearch_global.h>

#include "utils/indexstatuscheckbox.h"
#include "utils/indexclientdescriptor.h"
#include "utils/abstractindexclient.h"
#include "utils/indexstatuscontroller.h"

using namespace dfmplugin_search;

class IndexStatusPmsRegressionTest : public testing::Test
{
protected:
    void SetUp() override
    {
        IndexClientDescriptor desc;
        desc.clientName = "pmsregression";
        desc.dbusServiceName = "com.deepin.pmsregression.Controller";
        desc.dbusObjectPath = "/com/deepin/pmsregression/Controller";
        desc.interfaceFactory = nullptr;

        client = new AbstractIndexClient(desc);
        view = new IndexStatusCheckBox();

        IndexStatusControllerOptions opts;
        opts.logTag = QStringLiteral("pms");
        opts.inactiveText = QStringLiteral("inactive");
        opts.indexingInitialText = QStringLiteral("indexing");
        opts.indexingFilesText = QStringLiteral("%1 files");
        opts.indexingItemsText = QStringLiteral("%1/%2 items");
        opts.failedMainText = QStringLiteral("index failed");
        opts.failedLinkText = QStringLiteral("retry");
        opts.completedMainText = QStringLiteral("done at %1");
        opts.completedLinkText = QStringLiteral("update");
        opts.waitingPowerMainText = QStringLiteral("waiting power");
        opts.waitingPowerSaveMainText = QStringLiteral("waiting power save");
        opts.waitingIdleMainText = QStringLiteral("waiting idle");
        opts.waitingUpgradeMainText = QStringLiteral("waiting upgrade");
        opts.waitingUpdateLinkText = QStringLiteral("continue anyway");
        opts.waitingUpgradeLinkText = QStringLiteral("update now");

        controller = new IndexStatusController(view, client, opts, nullptr);

        stub.set_lamda(&AbstractIndexClient::getIndexStatus,
                       [this](AbstractIndexClient *) { ++getIndexStatusCalls; });
        stub.set_lamda(&AbstractIndexClient::forceUpdateIndex,
                       [this](AbstractIndexClient *, const QStringList &paths) {
                           ++forceUpdateCalls;
                           lastForcePaths = paths;
                       });
        stub.set_lamda(&AbstractIndexClient::updateIndexBypassEnv,
                       [this](AbstractIndexClient *, const QStringList &paths) {
                           ++bypassEnvCalls;
                           lastBypassPaths = paths;
                       });
        stub.set_lamda(&AbstractIndexClient::getLastUpdateTime,
                       [this](AbstractIndexClient *) { ++getLastUpdateTimeCalls; });
        stub.set_lamda(&AbstractIndexClient::checkServiceStatus,
                       [](AbstractIndexClient *) {});
    }

    void TearDown() override
    {
        delete controller;
        delete view;
        delete client;
        stub.clear();
    }

    AbstractIndexClient *client { nullptr };
    IndexStatusCheckBox *view { nullptr };
    IndexStatusController *controller { nullptr };
    stub_ext::StubExt stub;

    int getIndexStatusCalls { 0 };
    int forceUpdateCalls { 0 };
    int bypassEnvCalls { 0 };
    int getLastUpdateTimeCalls { 0 };
    QStringList lastForcePaths;
    QStringList lastBypassPaths;
};

// ---------------------------------------------------------------------------
// PMS:384803 — WaitingUpgrade state: "立即更新" (href="manual") link must
// trigger forceUpdateIndex so the user can force re-index during upgrade wait.
// ---------------------------------------------------------------------------
TEST_F(IndexStatusPmsRegressionTest, BUG384803_WaitingUpgrade_ManualLink_ForcesUpdate)
{
    // Arrange: enable the view and set WaitingUpgrade status
    view->setChecked(true);
    controller->applyServerStatus(QStringLiteral("WaitingUpgrade"));
    ASSERT_EQ(view->status(), IndexStatusCheckBox::Status::WaitingUpgrade);
    ASSERT_EQ(forceUpdateCalls, 0);

    // Act: user clicks "立即更新" (href="manual")
    emit view->resetRequested(QStringLiteral("manual"));

    // Assert: forceUpdateIndex must be called
    EXPECT_EQ(forceUpdateCalls, 1);
    EXPECT_FALSE(lastForcePaths.isEmpty());
}

// PMS:384803 — WaitingUpgrade state must show the correct waiting text with
// the "立即更新" link (href="manual"), not the bypass link.
TEST_F(IndexStatusPmsRegressionTest, BUG384803_WaitingUpgrade_UsesManualHref)
{
    // Arrange & Act
    view->setChecked(true);
    controller->applyServerStatus(QStringLiteral("WaitingUpgrade"));

    // Assert: status is WaitingUpgrade
    EXPECT_EQ(view->status(), IndexStatusCheckBox::Status::WaitingUpgrade);

    // The bypass link should NOT trigger forceUpdateIndex in WaitingUpgrade
    // (bypass triggers updateIndexBypassEnv instead)
    ASSERT_EQ(bypassEnvCalls, 0);
    emit view->resetRequested(QStringLiteral("bypass"));
    EXPECT_EQ(bypassEnvCalls, 1);
    EXPECT_EQ(forceUpdateCalls, 0);
}

// ---------------------------------------------------------------------------
// PMS:384711 — WaitingIdle state: "仍要更新" (href="bypass") link must
// trigger updateIndexBypassEnv so the user can bypass idle-wait.
// ---------------------------------------------------------------------------
TEST_F(IndexStatusPmsRegressionTest, BUG384711_WaitingIdle_BypassLink_BypassesEnv)
{
    // Arrange: enable the view and set WaitingIdle status
    view->setChecked(true);
    controller->applyServerStatus(QStringLiteral("WaitingIdle"));
    ASSERT_EQ(view->status(), IndexStatusCheckBox::Status::WaitingIdle);
    ASSERT_EQ(bypassEnvCalls, 0);

    // Act: user clicks "仍要更新" (href="bypass")
    emit view->resetRequested(QStringLiteral("bypass"));

    // Assert: updateIndexBypassEnv must be called
    EXPECT_EQ(bypassEnvCalls, 1);
    EXPECT_FALSE(lastBypassPaths.isEmpty());
}

// PMS:384711 — WaitingIdle state: "manual" href should trigger forceUpdateIndex
// (the manual link is for force update, distinct from bypass).
TEST_F(IndexStatusPmsRegressionTest, BUG384711_WaitingIdle_ManualLink_ForcesUpdate)
{
    // Arrange
    view->setChecked(true);
    controller->applyServerStatus(QStringLiteral("WaitingIdle"));
    ASSERT_EQ(view->status(), IndexStatusCheckBox::Status::WaitingIdle);
    ASSERT_EQ(forceUpdateCalls, 0);

    // Act
    emit view->resetRequested(QStringLiteral("manual"));

    // Assert
    EXPECT_EQ(forceUpdateCalls, 1);
}

// ---------------------------------------------------------------------------
// PMS:383887 — After system upgrade, file index update fails.  The controller
// must show Failed status when indexStatusResult reports success=false.
// ---------------------------------------------------------------------------
TEST_F(IndexStatusPmsRegressionTest, BUG383887_IndexStatusResult_Failure_ShowsFailed)
{
    // Arrange: enable the view
    view->setChecked(true);

    // Act: emit indexStatusResult with success=false (service unavailable/failure)
    emit client->indexStatusResult(QStringLiteral("Failed"), QStringLiteral(""), false);

    // Assert: Failed status must be shown
    EXPECT_EQ(view->status(), IndexStatusCheckBox::Status::Failed);
}

// PMS:383887 — Failed status: retry link (href="manual") must trigger
// forceUpdateIndex so the user can retry after a system upgrade failure.
TEST_F(IndexStatusPmsRegressionTest, BUG383887_FailedStatus_RetryLink_ForcesUpdate)
{
    // Arrange: set Failed status
    view->setChecked(true);
    controller->applyServerStatus(QStringLiteral("Failed"));
    ASSERT_EQ(view->status(), IndexStatusCheckBox::Status::Failed);
    ASSERT_EQ(forceUpdateCalls, 0);

    // Act: user clicks retry (href="manual")
    emit view->resetRequested(QStringLiteral("manual"));

    // Assert: forceUpdateIndex must be called
    EXPECT_EQ(forceUpdateCalls, 1);
    EXPECT_FALSE(lastForcePaths.isEmpty());
}

// PMS:383887 — serviceAvailabilityChanged(false) must immediately show Failed
// status (one-vote veto: service gone → index cannot progress).
TEST_F(IndexStatusPmsRegressionTest, BUG383887_ServiceUnavailable_ShowsFailedImmediately)
{
    // Arrange: enable the view and set a non-failed status
    view->setChecked(true);
    controller->applyServerStatus(QStringLiteral("Idle"));
    ASSERT_EQ(view->status(), IndexStatusCheckBox::Status::Completed);

    // Act: service becomes unavailable
    emit client->serviceAvailabilityChanged(false);

    // Assert: Failed status must be shown immediately
    EXPECT_EQ(view->status(), IndexStatusCheckBox::Status::Failed);
}

// PMS:383887 — when service comes back, the controller must re-query the
// authoritative status (getIndexStatus called).
TEST_F(IndexStatusPmsRegressionTest, BUG383887_ServiceAvailable_RequeriesStatus)
{
    // Arrange: enable the view
    view->setChecked(true);
    const int baseline = getIndexStatusCalls;

    // Act: service becomes available
    emit client->serviceAvailabilityChanged(true);

    // Assert: getIndexStatus must be called to re-query
    EXPECT_GT(getIndexStatusCalls, baseline);
}
