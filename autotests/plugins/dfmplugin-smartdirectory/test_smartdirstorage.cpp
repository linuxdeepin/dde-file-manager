// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include <QFileInfo>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
using namespace smartdir_test;

namespace {

int errorCode(SmartDirError error)
{
    return static_cast<int>(error);
}

QString ruleFile(const TestEnv &env, const QString &id)
{
    return env.rulesPath() + QLatin1Char('/') + id + QStringLiteral(".json");
}

}   // namespace

TEST(SmartDirStorageTest, SaveReloadAndEdit)
{
    TestEnv env;
    const SmartDirDefinition definition = makeDefinition(QStringLiteral("sd-1234"),
                                                         env.paths.homePath);

    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    ASSERT_EQ(errorCode(storage.saveDefinition(definition, 0, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();

    const QString path = ruleFile(env, definition.id);
    ASSERT_TRUE(QFileInfo::exists(path));

    const QFile::Permissions permissions = QFileInfo(path).permissions();
    EXPECT_TRUE(permissions.testFlag(QFileDevice::ReadOwner));
    EXPECT_TRUE(permissions.testFlag(QFileDevice::WriteOwner));
    EXPECT_FALSE(permissions.testFlag(QFileDevice::ReadGroup));
    EXPECT_FALSE(permissions.testFlag(QFileDevice::ReadOther));

    const QFile::Permissions directoryPermissions = QFileInfo(env.rulesPath()).permissions();
    EXPECT_TRUE(directoryPermissions.testFlag(QFileDevice::ReadOwner));
    EXPECT_TRUE(directoryPermissions.testFlag(QFileDevice::WriteOwner));
    EXPECT_TRUE(directoryPermissions.testFlag(QFileDevice::ExeOwner));
    EXPECT_FALSE(directoryPermissions.testFlag(QFileDevice::ReadGroup));
    EXPECT_FALSE(directoryPermissions.testFlag(QFileDevice::ReadOther));

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    const SmartDirDefinition *loaded = reloaded.definition(definition.id);
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->name, definition.name);
    EXPECT_EQ(loaded->revision, 1);

    SmartDirDefinition edited = definition;
    edited.name = QStringLiteral("Edited");
    const QDateTime createdAt = loaded->createdAt;

    ASSERT_EQ(errorCode(reloaded.saveDefinition(edited, 1, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();

    const SmartDirDefinition *updated = reloaded.definition(definition.id);
    ASSERT_NE(updated, nullptr);
    EXPECT_EQ(updated->name, QStringLiteral("Edited"));
    EXPECT_EQ(updated->revision, 2);
    EXPECT_EQ(updated->createdAt, createdAt);
    EXPECT_GE(updated->updatedAt, updated->createdAt);

    EXPECT_EQ(errorCode(reloaded.saveDefinition(edited, 1, &detail)),
              errorCode(SmartDirError::Conflict));
}

TEST(SmartDirStorageTest, CountLimit)
{
    TestEnv env;
    env.config.maxUserDefinitions = 1;

    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();

    EXPECT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-two"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::LimitReached));
}

TEST(SmartDirStorageTest, TotalBytesLimit)
{
    TestEnv env;
    env.config.maxTotalRuleBytes = 50;

    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    EXPECT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::LimitReached));
}

TEST(SmartDirStorageTest, DescriptionLimit)
{
    TestEnv env;
    env.config.maxDescriptionLength = 5;

    SmartDirDefinition definition = makeDefinition(QStringLiteral("sd-one"), env.paths.homePath);
    definition.description = QStringLiteral("123456");

    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    EXPECT_EQ(errorCode(storage.saveDefinition(definition, 0, &detail)),
              errorCode(SmartDirError::LimitReached));
}

TEST(SmartDirStorageTest, CorruptFileIsIsolated)
{
    TestEnv env;
    QDir().mkpath(env.rulesPath());

    ASSERT_TRUE(writeJson(ruleFile(env, QStringLiteral("sd-good")),
                          userRuleObject(QStringLiteral("sd-good"), env.paths.homePath)));
    ASSERT_TRUE(writeRaw(ruleFile(env, QStringLiteral("sd-bad")), QByteArray("not json")));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    EXPECT_EQ(storage.userDefinitions().size(), 1);
    EXPECT_EQ(storage.loadIssues().size(), 1);
    EXPECT_EQ(errorCode(storage.loadIssues().first().error),
              errorCode(SmartDirError::InvalidJson));

    QString detail;
    ASSERT_EQ(errorCode(storage.deleteDefinition(QStringLiteral("sd-bad"), &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();
    EXPECT_FALSE(QFileInfo::exists(ruleFile(env, QStringLiteral("sd-bad"))));
    EXPECT_TRUE(storage.loadIssues().isEmpty());

    const QString outside = env.dir.path() + QStringLiteral("/outside.json");
    ASSERT_TRUE(writeRaw(outside, QByteArray("{}")));
    EXPECT_EQ(errorCode(storage.deleteRuleFile(outside, &detail)),
              errorCode(SmartDirError::InvalidField));
}

TEST(SmartDirStorageTest, FileNameMustMatchId)
{
    TestEnv env;
    QDir().mkpath(env.rulesPath());
    ASSERT_TRUE(writeJson(ruleFile(env, QStringLiteral("sd-other")),
                          userRuleObject(QStringLiteral("sd-1234"), env.paths.homePath)));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    EXPECT_TRUE(storage.userDefinitions().isEmpty());
    ASSERT_EQ(storage.loadIssues().size(), 1);
    EXPECT_EQ(errorCode(storage.loadIssues().first().error),
              errorCode(SmartDirError::IdMismatch));
}

TEST(SmartDirStorageTest, PresetLoadedAndNamed)
{
    TestEnv env;
    ASSERT_TRUE(writeJson(env.paths.presetDataDirs.first()
                                  + QStringLiteral("/preset-test.json"),
                          presetObject(QStringLiteral("preset-test"),
                                       QStringLiteral("Preset Name"))));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    ASSERT_EQ(storage.presetDefinitions().size(), 1);
    EXPECT_EQ(storage.presetDefinitions().first().id, QStringLiteral("preset-test"));
    EXPECT_EQ(storage.definitionName(QStringLiteral("preset-test")),
              QStringLiteral("Preset Name"));
    EXPECT_TRUE(storage.containsDefinition(QStringLiteral("preset-test")));
}

TEST(SmartDirStorageTest, UserRuleFileCountIncludesInvalidFiles)
{
    TestEnv env;
    QDir().mkpath(env.rulesPath());

    ASSERT_TRUE(writeJson(ruleFile(env, QStringLiteral("sd-good")),
                          userRuleObject(QStringLiteral("sd-good"), env.paths.homePath)));
    ASSERT_TRUE(writeRaw(ruleFile(env, QStringLiteral("sd-bad")), QByteArray("bad")));
    ASSERT_TRUE(writeJson(ruleFile(env, QStringLiteral(".hidden")),
                          userRuleObject(QStringLiteral("sd-hidden"), env.paths.homePath)));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();
    EXPECT_EQ(storage.userRuleFileCount(), 2);
}

TEST(SmartDirStorageTest, DefinitionNameFallsBackForUnknown)
{
    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    EXPECT_TRUE(storage.definitionName(QStringLiteral("sd-missing")).isEmpty());
    EXPECT_FALSE(storage.containsDefinition(QStringLiteral("sd-missing")));
}
