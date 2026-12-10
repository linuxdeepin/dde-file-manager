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

QJsonObject displayStateObject(const QStringList &pinned, const QStringList &hidden = {})
{
    QJsonArray pinnedArray;
    for (const QString &id : pinned)
        pinnedArray.append(id);

    QJsonArray hiddenArray;
    for (const QString &id : hidden)
        hiddenArray.append(id);

    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), 1);
    object.insert(QStringLiteral("pinnedIds"), pinnedArray);
    object.insert(QStringLiteral("hiddenPresetIds"), hiddenArray);
    return object;
}

}   // namespace

TEST(SmartDirDisplayStateTest, PinnedPersists)
{
    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    QString detail;

    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();

    ASSERT_EQ(errorCode(storage.setPinned(QStringLiteral("sd-one"), true, &detail)),
              errorCode(SmartDirError::NoError)) << detail.toStdString();
    EXPECT_EQ(storage.displayState().pinnedIds, QStringList { QStringLiteral("sd-one") });
    EXPECT_TRUE(QFileInfo::exists(env.displayStatePath()));

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    EXPECT_EQ(reloaded.displayState().pinnedIds, QStringList { QStringLiteral("sd-one") });

    ASSERT_EQ(errorCode(reloaded.setPinned(QStringLiteral("sd-one"), false, &detail)),
              errorCode(SmartDirError::NoError));
    EXPECT_TRUE(reloaded.displayState().pinnedIds.isEmpty());
}

TEST(SmartDirDisplayStateTest, UnknownIdsCleanedOnLoad)
{
    TestEnv env;
    SmartDirStorage storage(env.paths, env.config);
    QString detail;
    ASSERT_EQ(errorCode(storage.saveDefinition(
                      makeDefinition(QStringLiteral("sd-one"), env.paths.homePath), 0, &detail)),
              errorCode(SmartDirError::NoError));

    ASSERT_TRUE(writeJson(env.displayStatePath(),
                          displayStateObject({ QStringLiteral("sd-one"),
                                               QStringLiteral("sd-missing") })));

    SmartDirStorage reloaded(env.paths, env.config);
    reloaded.reload();
    EXPECT_EQ(reloaded.displayState().pinnedIds, QStringList { QStringLiteral("sd-one") });
}

TEST(SmartDirDisplayStateTest, CorruptFileBackedUpAndReset)
{
    TestEnv env;
    QDir().mkpath(env.paths.configRoot);
    ASSERT_TRUE(writeRaw(env.displayStatePath(), QByteArray("not json")));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    EXPECT_TRUE(storage.displayState().pinnedIds.isEmpty());
    EXPECT_TRUE(storage.displayState().hiddenPresetIds.isEmpty());

    const QStringList backups = QDir(env.paths.configRoot).entryList(
            { QStringLiteral("display-state.json.corrupt-*") }, QDir::Files);
    EXPECT_EQ(backups.size(), 1);

    QString detail;
    EXPECT_EQ(errorCode(storage.setPinned(QStringLiteral("sd-one"), false, &detail)),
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

TEST(SmartDirDisplayStateTest, PinAndHideRejectWrongKind)
{
    TestEnv env;
    ASSERT_TRUE(writeJson(env.paths.presetDataDirs.first()
                                  + QStringLiteral("/preset-test.json"),
                          presetObject(QStringLiteral("preset-test"))));

    SmartDirStorage storage(env.paths, env.config);
    storage.reload();

    QString detail;
    EXPECT_EQ(errorCode(storage.setPinned(QStringLiteral("preset-test"), true, &detail)),
              errorCode(SmartDirError::InvalidField));
    EXPECT_EQ(errorCode(storage.setPresetHidden(QStringLiteral("sd-missing"), true, &detail)),
              errorCode(SmartDirError::NotFound));
}
