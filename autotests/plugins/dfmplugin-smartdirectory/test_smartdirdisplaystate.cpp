// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include <QDir>
#include <QJsonArray>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
using namespace smartdir_test;

namespace {

int errorCode(SmartDirError error)
{
    return static_cast<int>(error);
}

QJsonObject displayStateObject(const QStringList &hidden, const QStringList &legacyPinned = {})
{
    QJsonArray hiddenArray;
    for (const QString &id : hidden)
        hiddenArray.append(id);

    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), 1);
    object.insert(QStringLiteral("hiddenPresetIds"), hiddenArray);
    if (!legacyPinned.isEmpty()) {
        QJsonArray pinnedArray;
        for (const QString &id : legacyPinned)
            pinnedArray.append(id);
        object.insert(QStringLiteral("pinnedIds"), pinnedArray);
    }
    return object;
}

}   // namespace

TEST(SmartDirDisplayStateTest, UnknownHiddenIdsCleanedOnLoad)
{
    TestEnv env;
    ASSERT_TRUE(writeJson(env.paths.presetDataDirs.first()
                                  + QStringLiteral("/preset-test.json"),
                          presetObject(QStringLiteral("preset-test"))));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    ASSERT_TRUE(writeJson(env.displayStatePath(),
                          displayStateObject({ QStringLiteral("preset-test"),
                                               QStringLiteral("preset-missing") },
                                             { QStringLiteral("sd-legacy") })));

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    EXPECT_EQ(reloaded.displayState().hiddenPresetIds,
              QStringList { QStringLiteral("preset-test") });
    // Legacy pinnedIds entries are ignored rather than treated as corruption.
    const QStringList backups = QDir(env.paths.configRoot).entryList(
            { QStringLiteral("display-state.json.corrupt-*") }, QDir::Files);
    EXPECT_TRUE(backups.isEmpty());
}

TEST(SmartDirDisplayStateTest, CorruptFileBackedUpAndReset)
{
    TestEnv env;
    QDir().mkpath(env.paths.configRoot);
    ASSERT_TRUE(writeRaw(env.displayStatePath(), QByteArray("not json")));
    ASSERT_TRUE(writeJson(env.paths.presetDataDirs.first()
                                  + QStringLiteral("/preset-test.json"),
                          presetObject(QStringLiteral("preset-test"))));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    EXPECT_TRUE(storage.displayState().hiddenPresetIds.isEmpty());

    const QStringList backups = QDir(env.paths.configRoot).entryList(
            { QStringLiteral("display-state.json.corrupt-*") }, QDir::Files);
    EXPECT_EQ(backups.size(), 1);

    QString detail;
    EXPECT_EQ(errorCode(storage.setPresetHidden(QStringLiteral("preset-test"), true, &detail)),
              errorCode(SmartDirError::NoError));
}

TEST(SmartDirDisplayStateTest, HiddenPresets)
{
    TestEnv env;
    ASSERT_TRUE(writeJson(env.paths.presetDataDirs.first()
                                  + QStringLiteral("/preset-test.json"),
                          presetObject(QStringLiteral("preset-test"))));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    QString detail;
    ASSERT_EQ(errorCode(storage.setPresetHidden(QStringLiteral("preset-test"), true, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();
    EXPECT_EQ(storage.displayState().hiddenPresetIds,
              QStringList { QStringLiteral("preset-test") });

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    EXPECT_EQ(reloaded.displayState().hiddenPresetIds,
              QStringList { QStringLiteral("preset-test") });

    ASSERT_EQ(errorCode(reloaded.restoreAllPresets(&detail)), errorCode(SmartDirError::NoError));
    EXPECT_TRUE(reloaded.displayState().hiddenPresetIds.isEmpty());
}

TEST(SmartDirDisplayStateTest, HiddenRejectsUnknownAndWrongKind)
{
    TestEnv env;
    ASSERT_TRUE(writeJson(env.paths.presetDataDirs.first()
                                  + QStringLiteral("/preset-test.json"),
                          presetObject(QStringLiteral("preset-test"))));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    QString detail;
    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError));

    EXPECT_EQ(errorCode(storage.setPresetHidden(QStringLiteral("sd-one"), true, &detail)),
              errorCode(SmartDirError::InvalidField));
    EXPECT_EQ(errorCode(storage.setPresetHidden(QStringLiteral("preset-missing"), true, &detail)),
              errorCode(SmartDirError::NotFound));
}
