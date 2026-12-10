// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include <QDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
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

}   // namespace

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

TEST(SmartDirExclusionsTest, DeleteRuleCleansExclusionAndPinned)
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
    ASSERT_EQ(errorCode(storage.setPinned(QStringLiteral("sd-one"), true, &detail)),
              errorCode(SmartDirError::NoError));

    ASSERT_EQ(errorCode(storage.deleteDefinition(QStringLiteral("sd-one"), &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();

    EXPECT_FALSE(QFileInfo::exists(exclusionFile(env, QStringLiteral("sd-one"))));
    EXPECT_FALSE(storage.containsDefinition(QStringLiteral("sd-one")));
    EXPECT_TRUE(storage.displayState().pinnedIds.isEmpty());

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    EXPECT_TRUE(reloaded.displayState().pinnedIds.isEmpty());
    EXPECT_FALSE(reloaded.containsDefinition(QStringLiteral("sd-one")));
}
