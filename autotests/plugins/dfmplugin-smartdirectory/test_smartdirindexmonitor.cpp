// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "query/smartdirindexmonitor.h"

#include <QSignalSpy>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

SmartDirIndexRuntimeSnapshot idleRuntime()
{
    SmartDirIndexRuntimeSnapshot snapshot;
    snapshot.fileName = { true, true, false, QStringLiteral("Idle") };
    snapshot.content = { true, true, false, QStringLiteral("Idle") };
    snapshot.ocr = { true, true, false, QStringLiteral("Idle") };
    return snapshot;
}

}   // namespace

TEST(SmartDirIndexMonitorTest, ChangesAreCoalescedByDebounce)
{
    auto *monitor = SmartDirIndexMonitor::instance();
    monitor->setDebounceIntervalForTest(20);
    QSignalSpy spy(monitor, &SmartDirIndexMonitor::changed);
    spy.clear();

    SmartDirIndexRuntimeSnapshot running = idleRuntime();
    running.content.state = QStringLiteral("Running");
    monitor->setSnapshotForTest(running);
    EXPECT_EQ(spy.count(), 0);
    EXPECT_EQ(monitor->snapshot().content.state, QStringLiteral("Running"));

    SmartDirIndexRuntimeSnapshot idle = idleRuntime();
    monitor->setSnapshotForTest(idle);
    EXPECT_EQ(spy.count(), 0);
    EXPECT_EQ(monitor->snapshot().content.state, QStringLiteral("Idle"));

    ASSERT_TRUE(spy.wait(1000));
    EXPECT_EQ(spy.count(), 1);

    monitor->setDebounceIntervalForTest(500);
    monitor->setSnapshotForTest(idleRuntime());
    const int beforeFlush = spy.count();
    monitor->flush();
    EXPECT_EQ(spy.count(), beforeFlush + 1);
}

TEST(SmartDirIndexMonitorTest, TransientChangesWithinDebounceAreCoalesced)
{
    auto *monitor = SmartDirIndexMonitor::instance();
    monitor->setDebounceIntervalForTest(500);
    SmartDirIndexRuntimeSnapshot running = idleRuntime();
    running.fileName.state = QStringLiteral("Running");
    monitor->setSnapshotForTest(running);

    // A short transient that resolves inside the debounce window must coalesce
    // into a single evaluation so P3/P5 do not flash.
    QSignalSpy spy(monitor, &SmartDirIndexMonitor::changed);
    spy.clear();
    SmartDirIndexRuntimeSnapshot changedAgain = running;
    changedAgain.fileName.state = QStringLiteral("Idle");
    monitor->setSnapshotForTest(changedAgain);
    EXPECT_EQ(spy.count(), 0);
    ASSERT_TRUE(spy.wait(1500));
    EXPECT_EQ(spy.count(), 1);

    monitor->setSnapshotForTest(idleRuntime());
    monitor->flush();
}

TEST(SmartDirIndexMonitorTest, EnabledChangeUpdatesSnapshotImmediately)
{
    auto *monitor = SmartDirIndexMonitor::instance();
    monitor->setDebounceIntervalForTest(500);
    monitor->setSnapshotForTest(idleRuntime());

    monitor->applyEnabledChange(SmartDirIndexMonitor::Slot::Ocr, false);
    const SmartDirIndexRuntimeSnapshot snapshot = monitor->snapshot();
    EXPECT_FALSE(snapshot.ocr.enabled);
    EXPECT_FALSE(snapshot.ocr.known);
    EXPECT_TRUE(snapshot.ocr.state.isEmpty());

    monitor->setSnapshotForTest(idleRuntime());
    monitor->flush();
}