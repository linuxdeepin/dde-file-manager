// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "query/smartdirindexadvisory.h"

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

SmartDirTargetPlan makePlan(const QList<SmartDirTarget> &deps,
                            const QList<SmartDirTarget> &effective = { SmartDirTarget::FileName })
{
    SmartDirTargetPlan plan;
    plan.dependencyTargets = deps;
    plan.effectiveTargets = effective;
    return plan;
}

SmartDirIndexRuntimeSnapshot runtimeSnapshot()
{
    SmartDirIndexRuntimeSnapshot runtime;
    runtime.fileName.enabled = true;
    runtime.fileName.known = true;
    runtime.fileName.state = QStringLiteral("Idle");
    runtime.content.enabled = true;
    runtime.content.known = true;
    runtime.content.state = QStringLiteral("Idle");
    runtime.ocr.enabled = true;
    runtime.ocr.known = true;
    runtime.ocr.state = QStringLiteral("Idle");
    return runtime;
}

QStringList actionIds(const SmartDirHint &hint)
{
    QStringList ids;
    for (const SmartDirHintAction &action : hint.actions)
        ids.append(action.id);
    return ids;
}

}   // namespace

TEST(SmartDirIndexAdvisoryTest, FileIndexOffIsP0AndHighestPriority)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.fileName.enabled = false;
    runtime.content.enabled = false;
    runtime.content.state = QStringLiteral("Running");

    const SmartDirTargetPlan plan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content });
    const SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(plan, runtime);

    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->key, QStringLiteral("P0_FILE_OFF"));
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P0);
    EXPECT_EQ(result.hint->icon, QStringLiteral("warning"));
    EXPECT_EQ(actionIds(*result.hint),
              (QStringList { QStringLiteral("enable_file_index"), QStringLiteral("open_settings") }));
    EXPECT_TRUE(result.hasIssues());
    EXPECT_FALSE(result.issues.isEmpty());
}

TEST(SmartDirIndexAdvisoryTest, ContentOffIsIgnoredWhenContentIsNotDepended)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.content.enabled = false;

    const SmartDirTargetPlan plan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Ocr },
            { SmartDirTarget::FileName, SmartDirTarget::Ocr });
    const SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(plan, runtime);

    EXPECT_FALSE(result.hint.has_value());
    EXPECT_TRUE(result.issues.isEmpty());
}

TEST(SmartDirIndexAdvisoryTest, P1VariantsFollowActualDependencies)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.content.enabled = false;

    const SmartDirTargetPlan contentPlan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content },
            { SmartDirTarget::FileName, SmartDirTarget::Content });
    SmartDirAdvisoryResult contentResult = SmartDirIndexAdvisory::evaluate(contentPlan, runtime);
    ASSERT_TRUE(contentResult.hint.has_value());
    EXPECT_EQ(contentResult.hint->key, QStringLiteral("P1_CONTENT_OFF"));
    EXPECT_EQ(contentResult.hint->level, SmartDirHintLevel::P1);

    runtime.ocr.enabled = false;
    const SmartDirTargetPlan bothPlan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content, SmartDirTarget::Ocr });
    SmartDirAdvisoryResult bothResult = SmartDirIndexAdvisory::evaluate(bothPlan, runtime);
    ASSERT_TRUE(bothResult.hint.has_value());
    EXPECT_EQ(bothResult.hint->key, QStringLiteral("P1_BOTH_OFF"));

    const SmartDirTargetPlan onlyContentPlan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content },
            { SmartDirTarget::Content });
    SmartDirAdvisoryResult onlyContentResult = SmartDirIndexAdvisory::evaluate(onlyContentPlan, runtime);
    ASSERT_TRUE(onlyContentResult.hint.has_value());
    EXPECT_EQ(onlyContentResult.hint->key, QStringLiteral("P1_ONLY_CONTENT_OFF"));

    runtime.content.enabled = true;
    SmartDirAdvisoryResult ocrResult = SmartDirIndexAdvisory::evaluate(
            makePlan({ SmartDirTarget::FileName, SmartDirTarget::Ocr }), runtime);
    ASSERT_TRUE(ocrResult.hint.has_value());
    EXPECT_EQ(ocrResult.hint->key, QStringLiteral("P1_OCR_OFF"));
}

TEST(SmartDirIndexAdvisoryTest, FileFailureIsP2AndPartialFailureIsP2)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.fileName.state = QStringLiteral("Failed");

    const SmartDirTargetPlan plan = makePlan({ SmartDirTarget::FileName, SmartDirTarget::Content });
    SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(plan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->key, QStringLiteral("P2_FILE_FAIL"));
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P2);

    runtime = runtimeSnapshot();
    runtime.content.state = QStringLiteral("Failed");
    result = SmartDirIndexAdvisory::evaluate(plan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->key, QStringLiteral("P2_PART_FAIL"));
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P2);

    runtime.content.state = QStringLiteral("Idle");
    result = SmartDirIndexAdvisory::evaluate(plan, runtime);
    EXPECT_FALSE(result.hint.has_value());
}

TEST(SmartDirIndexAdvisoryTest, FileBuildingIsP3WithSpinner)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.fileName.state = QStringLiteral("Running");

    const SmartDirTargetPlan plan = makePlan({ SmartDirTarget::FileName, SmartDirTarget::Content });
    const SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(
            plan, runtime, false, false);

    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->key, QStringLiteral("P3_FILE_RUNNING"));
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P3);
    EXPECT_TRUE(result.hint->spinner);
    EXPECT_EQ(actionIds(*result.hint), QStringList { QStringLiteral("open_settings") });
}

TEST(SmartDirIndexAdvisoryTest, IncrementalFileIndexRunningDoesNotPreemptP5)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.fileName.state = QStringLiteral("Running");
    runtime.content.state = QStringLiteral("Running");

    const SmartDirTargetPlan plan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content },
            { SmartDirTarget::FileName, SmartDirTarget::Content });
    const SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(
            plan, runtime, false, true);

    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P5);
    EXPECT_EQ(result.hint->key, QStringLiteral("P5_RUNNING_C1_O0_F"));
    EXPECT_FALSE(result.hint->text.contains(QStringLiteral("building")));
    for (const SmartDirIndexIssue &issue : result.issues)
        EXPECT_NE(issue.key, QStringLiteral("ISSUE_FILE_RUNNING"));
}

TEST(SmartDirIndexAdvisoryTest, WaitingPriorityAndActions)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.content.state = QStringLiteral("WaitingIdle");
    runtime.ocr.state = QStringLiteral("WaitingPower");

    const SmartDirTargetPlan plan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content, SmartDirTarget::Ocr });
    SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(plan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->key, QStringLiteral("P4_BATTERY"));
    EXPECT_EQ(result.hint->icon, QStringLiteral("waiting"));
    EXPECT_EQ(actionIds(*result.hint),
              (QStringList { QStringLiteral("bypass_pause"), QStringLiteral("open_settings") }));

    runtime = runtimeSnapshot();
    runtime.ocr.state = QStringLiteral("WaitingUpgrade");
    result = SmartDirIndexAdvisory::evaluate(plan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->key, QStringLiteral("P4_UPGRADE"));
    EXPECT_EQ(actionIds(*result.hint),
              (QStringList { QStringLiteral("force_update"), QStringLiteral("open_settings") }));
}

TEST(SmartDirIndexAdvisoryTest, FileWaitingStateIsIgnored)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.fileName.state = QStringLiteral("WaitingPower");

    const SmartDirTargetPlan plan = makePlan({ SmartDirTarget::FileName });
    const SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(plan, runtime);

    EXPECT_FALSE(result.hint.has_value());
    EXPECT_TRUE(result.issues.isEmpty());
}

TEST(SmartDirIndexAdvisoryTest, P5CopyReflectsReadyTargets)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    runtime.ocr.state = QStringLiteral("Running");

    const SmartDirTargetPlan defaultPlan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content, SmartDirTarget::Ocr },
            { SmartDirTarget::FileName, SmartDirTarget::Content, SmartDirTarget::Ocr });
    SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(defaultPlan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P5);
    EXPECT_TRUE(result.hint->spinner);
    EXPECT_TRUE(result.hint->text.contains(QStringLiteral("file name")));
    EXPECT_TRUE(result.hint->text.contains(QStringLiteral("file content")));
    EXPECT_FALSE(result.hint->text.contains(QStringLiteral("image content")));

    runtime = runtimeSnapshot();
    runtime.content.state = QStringLiteral("Running");
    result = SmartDirIndexAdvisory::evaluate(defaultPlan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_TRUE(result.hint->text.contains(QStringLiteral("image content")));

    runtime.ocr.state = QStringLiteral("Running");
    result = SmartDirIndexAdvisory::evaluate(defaultPlan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_TRUE(result.hint->text.contains(QStringLiteral("only file name")));

    runtime = runtimeSnapshot();
    runtime.content.state = QStringLiteral("Running");
    runtime.ocr.state = QStringLiteral("Running");
    const SmartDirTargetPlan contentOcrPlan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content, SmartDirTarget::Ocr },
            { SmartDirTarget::Content, SmartDirTarget::Ocr });
    result = SmartDirIndexAdvisory::evaluate(contentOcrPlan, runtime);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->text, QStringLiteral("Index is updating; current results may be incomplete"));
}

TEST(SmartDirIndexAdvisoryTest, P6RequiresPendingFlagAndNoIssues)
{
    SmartDirIndexRuntimeSnapshot runtime = runtimeSnapshot();
    const SmartDirTargetPlan plan = makePlan({ SmartDirTarget::FileName });

    SmartDirAdvisoryResult result = SmartDirIndexAdvisory::evaluate(plan, runtime, true);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->key, QStringLiteral("P6_COMPLETED"));
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P6);
    EXPECT_EQ(result.hint->icon, QStringLiteral("ok"));
    EXPECT_EQ(actionIds(*result.hint), QStringList { QStringLiteral("refresh_now") });
    EXPECT_TRUE(result.issues.isEmpty());

    runtime.content.enabled = false;
    const SmartDirTargetPlan contentPlan = makePlan(
            { SmartDirTarget::FileName, SmartDirTarget::Content });
    result = SmartDirIndexAdvisory::evaluate(contentPlan, runtime, true);
    ASSERT_TRUE(result.hint.has_value());
    EXPECT_EQ(result.hint->level, SmartDirHintLevel::P1);
}
