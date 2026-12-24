// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "query/smartdirqueryplanner.h"
#include "storage/smartdirdefinition.h"

#include <QDir>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

SmartDirDefinition makeDefinition(const QString &rootPath,
                                  const QStringList &keywords = { QStringLiteral("invoice") },
                                  const QStringList &targets = { QStringLiteral("fileName"),
                                                                 QStringLiteral("content"),
                                                                 QStringLiteral("ocr") })
{
    SmartDirDefinition definition;
    definition.id = QStringLiteral("sd-test");
    definition.name = QStringLiteral("Test");
    definition.keywords = keywords;
    definition.targets = targets;
    definition.roots = { SmartDirRoot { QUrl::fromLocalFile(rootPath), true } };
    return definition;
}

SmartDirValidRoots rootsFor(const QString &rootPath)
{
    SmartDirValidRoots roots;
    roots.validRoots = { QDir::cleanPath(rootPath) };
    roots.recursive.insert(QDir::cleanPath(rootPath), true);
    return roots;
}

SmartDirIndexSnapshot coveredSnapshot(bool contentCovered, bool ocrCovered)
{
    SmartDirIndexSnapshot snapshot;
    snapshot.isInFileNameIndex = [](const QString &) { return true; };
    snapshot.isInContentIndex = [contentCovered](const QString &) { return contentCovered; };
    snapshot.isInOcrTextIndex = [ocrCovered](const QString &) { return ocrCovered; };
    return snapshot;
}

}   // namespace

TEST(SmartDirQueryPlannerTest, NoKeywordsCollapsesToFileNameDependency)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    SmartDirDefinition definition = makeDefinition(dir.path(), {});
    definition.targets = { QStringLiteral("content"), QStringLiteral("ocr") };

    const SmartDirTargetPlan plan = SmartDirQueryPlanner::planTargets(
            definition, rootsFor(dir.path()), coveredSnapshot(true, true));

    EXPECT_EQ(plan.effectiveTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
    EXPECT_EQ(plan.dependencyTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
    EXPECT_TRUE(plan.entryKindForcedFileName);
}

TEST(SmartDirQueryPlannerTest, HiddenAndDirectoryOnlyForceFileName)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    SmartDirDefinition hidden = makeDefinition(dir.path());
    hidden.hiddenOnly = true;
    SmartDirDefinition directories = makeDefinition(dir.path());
    directories.entryKind = SmartDirEntryKind::DirectoriesOnly;

    const SmartDirTargetPlan hiddenPlan = SmartDirQueryPlanner::planTargets(
            hidden, rootsFor(dir.path()), coveredSnapshot(true, true));
    const SmartDirTargetPlan dirsPlan = SmartDirQueryPlanner::planTargets(
            directories, rootsFor(dir.path()), coveredSnapshot(true, true));

    EXPECT_EQ(hiddenPlan.effectiveTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
    EXPECT_EQ(dirsPlan.effectiveTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
}

TEST(SmartDirQueryPlannerTest, ShortKeywordsSkipContentDependency)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    SmartDirDefinition definition = makeDefinition(dir.path(), { QStringLiteral("a") },
                                                   { QStringLiteral("fileName"),
                                                     QStringLiteral("content") });

    const SmartDirTargetPlan plan = SmartDirQueryPlanner::planTargets(
            definition, rootsFor(dir.path()), coveredSnapshot(true, true));

    EXPECT_EQ(plan.effectiveTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
    EXPECT_EQ(plan.dependencyTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
    EXPECT_TRUE(plan.contentSkippedForShortKeywords);
    EXPECT_FALSE(plan.hasValidContentKeyword);
}

TEST(SmartDirQueryPlannerTest, DependencyRequiresRootCoveredByIndexDirectory)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    SmartDirDefinition definition = makeDefinition(dir.path());

    const SmartDirTargetPlan covered = SmartDirQueryPlanner::planTargets(
            definition, rootsFor(dir.path()), coveredSnapshot(true, true));
    const SmartDirTargetPlan uncovered = SmartDirQueryPlanner::planTargets(
            definition, rootsFor(dir.path()), coveredSnapshot(false, false));

    EXPECT_EQ(covered.effectiveTargets,
              (QList<SmartDirTarget> { SmartDirTarget::FileName,
                                       SmartDirTarget::Content,
                                       SmartDirTarget::Ocr }));
    EXPECT_EQ(covered.dependencyTargets,
              (QList<SmartDirTarget> { SmartDirTarget::FileName,
                                       SmartDirTarget::Content,
                                       SmartDirTarget::Ocr }));
    EXPECT_EQ(uncovered.effectiveTargets, covered.effectiveTargets);
    EXPECT_EQ(uncovered.dependencyTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
}

TEST(SmartDirQueryPlannerTest, UnknownTargetsAreRecordedAndValidRootsSeparated)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    SmartDirDefinition definition = makeDefinition(
            dir.path(), { QStringLiteral("invoice") },
            { QStringLiteral("fileName"), QStringLiteral("bogus") });
    definition.roots.append(SmartDirRoot {
        QUrl::fromLocalFile(dir.path() + QStringLiteral("/missing")), true });

    const SmartDirValidRoots roots = SmartDirQueryPlanner::resolveValidRoots(definition);
    const SmartDirTargetPlan plan = SmartDirQueryPlanner::planTargets(
            definition, roots, coveredSnapshot(true, true));

    ASSERT_EQ(roots.validRoots.size(), 1);
    EXPECT_EQ(roots.validRoots.first(), QDir::cleanPath(dir.path()));
    ASSERT_EQ(roots.invalidRoots.size(), 1);
    EXPECT_TRUE(roots.invalidRoots.first().endsWith(QStringLiteral("/missing")));
    EXPECT_EQ(plan.effectiveTargets, QList<SmartDirTarget> { SmartDirTarget::FileName });
    EXPECT_EQ(plan.unknownTargets, QStringList { QStringLiteral("bogus") });
}
