// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "preset/smartdirpresetprovider.h"

#include <QDir>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
using namespace smartdir_test;

namespace {

QStringList chatPatterns()
{
    return {
        QStringLiteral("Documents/WeChat Files/*/FileStorage/File"),
        QStringLiteral("Documents/xwechat_files/*/msg/file"),
        QStringLiteral(".deepinwine/Deepin-WeChat/drive_c/users/*/My Documents/WeChat Files/*/FileStorage/File"),
        QStringLiteral("Documents/WXWork/*/Cache/File")
    };
}

QJsonObject locationsObject(const QStringList &patterns)
{
    QJsonArray array;
    for (const QString &pattern : patterns)
        array.append(pattern);

    QJsonObject chat;
    chat.insert(QStringLiteral("chatReceive"), array);

    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), 1);
    object.insert(QStringLiteral("locationPatterns"), chat);
    return object;
}

}   // namespace

TEST(SmartDirPresetProviderTest, OverrideWinsAndOrderIsStable)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QString home = dir.path() + QStringLiteral("/home");
    const QString dataDir = dir.path() + QStringLiteral("/presets");
    const QString overrideDir = dir.path() + QStringLiteral("/override");
    ASSERT_TRUE(QDir().mkpath(home));
    ASSERT_TRUE(QDir().mkpath(dataDir));
    ASSERT_TRUE(QDir().mkpath(overrideDir));

    ASSERT_TRUE(writeJson(dataDir + QStringLiteral("/preset-a.json"),
                          presetObject(QStringLiteral("preset-a"),
                                       QStringLiteral("Preset A"), QStringLiteral("home"), 20)));
    ASSERT_TRUE(writeJson(dataDir + QStringLiteral("/preset-b.json"),
                          presetObject(QStringLiteral("preset-b"),
                                       QStringLiteral("Preset B"), QStringLiteral("home"), 10)));
    ASSERT_TRUE(writeJson(overrideDir + QStringLiteral("/preset-a.json"),
                          presetObject(QStringLiteral("preset-a"),
                                       QStringLiteral("Override A"), QStringLiteral("home"), 20)));

    SmartDirPresetProvider provider({ overrideDir }, { dataDir }, home);
    QHash<QString, SmartDirPresetAvailability> availability;
    const QList<SmartDirDefinition> loaded = provider.load(&availability);

    ASSERT_EQ(loaded.size(), 2);
    EXPECT_EQ(loaded.at(0).id, QStringLiteral("preset-b"));
    EXPECT_EQ(loaded.at(1).id, QStringLiteral("preset-a"));
    EXPECT_EQ(loaded.at(1).name, QStringLiteral("Override A"));
    ASSERT_EQ(loaded.at(1).roots.size(), 1);
    EXPECT_EQ(loaded.at(1).roots.first().url, QUrl::fromLocalFile(home));
    EXPECT_EQ(availability.value(QStringLiteral("preset-a")).status,
              SmartDirPresetStatus::Available);
}

TEST(SmartDirPresetProviderTest, InvalidOverrideFallsBackToData)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QString home = dir.path() + QStringLiteral("/home");
    const QString dataDir = dir.path() + QStringLiteral("/presets");
    const QString overrideDir = dir.path() + QStringLiteral("/override");
    ASSERT_TRUE(QDir().mkpath(home));
    ASSERT_TRUE(QDir().mkpath(dataDir));
    ASSERT_TRUE(QDir().mkpath(overrideDir));

    ASSERT_TRUE(writeJson(dataDir + QStringLiteral("/preset-a.json"),
                          presetObject(QStringLiteral("preset-a"), QStringLiteral("Data A"))));
    ASSERT_TRUE(writeRaw(overrideDir + QStringLiteral("/preset-a.json"), QByteArray("bad")));

    SmartDirPresetProvider provider({ overrideDir }, { dataDir }, home);
    const QList<SmartDirDefinition> loaded = provider.load();
    ASSERT_EQ(loaded.size(), 1);
    EXPECT_EQ(loaded.first().name, QStringLiteral("Data A"));
}

TEST(SmartDirPresetProviderTest, ChatReceiveDetection)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QString home = dir.path() + QStringLiteral("/home");
    ASSERT_TRUE(QDir().mkpath(home + QStringLiteral("/Documents/WeChat Files/acct1/FileStorage/File")));
    ASSERT_TRUE(QDir().mkpath(home + QStringLiteral("/Documents/xwechat_files/acct2/msg/file")));
    ASSERT_TRUE(QDir().mkpath(home
                              + QStringLiteral("/.deepinwine/Deepin-WeChat/drive_c/users/u1/"
                                               "My Documents/WeChat Files/acct3/FileStorage/File")));
    ASSERT_TRUE(QDir().mkpath(home + QStringLiteral("/Documents/WXWork/acct4/Cache/File")));

    const QList<QUrl> dirs = SmartDirPresetProvider::detectChatReceiveDirs(home, chatPatterns());
    EXPECT_EQ(dirs.size(), 4);

    const QList<QUrl> empty = SmartDirPresetProvider::detectChatReceiveDirs(
            dir.path() + QStringLiteral("/empty-home"), chatPatterns());
    EXPECT_TRUE(empty.isEmpty());
}

TEST(SmartDirPresetProviderTest, ImageLocationsExpandAndDedupe)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QString home = dir.path() + QStringLiteral("/home");
    const QString imageRoot = home + QStringLiteral("/Pictures");
    const QString child = imageRoot + QStringLiteral("/sub");
    ASSERT_TRUE(QDir().mkpath(child));

    const QList<QUrl> roots = SmartDirPresetProvider::expandRootSpec(
            SmartDirRootSpec::ImageLocations, home, { imageRoot, child });

    ASSERT_EQ(roots.size(), 1);
    EXPECT_EQ(roots.first(), QUrl::fromLocalFile(imageRoot));

    const QList<QUrl> chatRoots = SmartDirPresetProvider::expandRootSpec(
            SmartDirRootSpec::ChatReceive, home, {}, chatPatterns());
    EXPECT_TRUE(chatRoots.isEmpty());
}

TEST(SmartDirPresetProviderTest, ExpandExcludePaths)
{
    const QString home = QStringLiteral("/home/tester");
    const QStringList expanded = SmartDirPresetProvider::expandExcludePaths(
            { QStringLiteral("$HOME/.cache"), QStringLiteral("$HOME/.local/share/Trash"),
              QStringLiteral("/var/tmp/cache"), QStringLiteral("$HOME/.cache") },
            home);

    EXPECT_EQ(expanded, QStringList({ QStringLiteral("/home/tester/.cache"),
                                      QStringLiteral("/home/tester/.local/share/Trash"),
                                      QStringLiteral("/var/tmp/cache") }));
}

TEST(SmartDirPresetProviderTest, ChatPatternsComeFromDataFile)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QString home = dir.path() + QStringLiteral("/home");
    const QString dataDir = dir.path() + QStringLiteral("/presets");
    const QString overrideDir = dir.path() + QStringLiteral("/override");
    const QString locationsPath = dir.path() + QStringLiteral("/locations.json");
    const QString chatDir = home + QStringLiteral("/Documents/WeChat Files/acct/FileStorage/File");
    ASSERT_TRUE(QDir().mkpath(chatDir));
    ASSERT_TRUE(QDir().mkpath(dataDir));
    ASSERT_TRUE(QDir().mkpath(overrideDir));

    ASSERT_TRUE(writeJson(locationsPath,
                          locationsObject({ QStringLiteral("Documents/WeChat Files/*/FileStorage/File") })));
    ASSERT_TRUE(writeJson(dataDir + QStringLiteral("/preset-chat.json"),
                          presetObject(QStringLiteral("preset-chat"),
                                       QStringLiteral("Chat"), QStringLiteral("chatReceive"))));

    SmartDirPresetProvider provider({ overrideDir }, { dataDir }, home, {}, { locationsPath });
    QHash<QString, SmartDirPresetAvailability> availability;
    const QList<SmartDirDefinition> loaded = provider.load(&availability);

    ASSERT_EQ(loaded.size(), 1);
    ASSERT_EQ(loaded.first().roots.size(), 1);
    EXPECT_EQ(loaded.first().roots.first().url, QUrl::fromLocalFile(chatDir));
    EXPECT_EQ(availability.value(QStringLiteral("preset-chat")).status,
              SmartDirPresetStatus::Available);
}

TEST(SmartDirPresetProviderTest, InvalidLocationsFileFallsBack)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QString home = dir.path() + QStringLiteral("/home");
    const QString dataDir = dir.path() + QStringLiteral("/presets");
    const QString overrideDir = dir.path() + QStringLiteral("/override");
    const QString badLocations = dir.path() + QStringLiteral("/bad-locations.json");
    const QString goodLocations = dir.path() + QStringLiteral("/locations.json");
    const QString chatDir = home + QStringLiteral("/Documents/WXWork/acct/Cache/File");
    ASSERT_TRUE(QDir().mkpath(chatDir));
    ASSERT_TRUE(QDir().mkpath(dataDir));
    ASSERT_TRUE(QDir().mkpath(overrideDir));

    ASSERT_TRUE(writeRaw(badLocations, QByteArray("bad")));
    ASSERT_TRUE(writeJson(goodLocations,
                          locationsObject({ QStringLiteral("Documents/WXWork/*/Cache/File") })));
    ASSERT_TRUE(writeJson(dataDir + QStringLiteral("/preset-chat.json"),
                          presetObject(QStringLiteral("preset-chat"),
                                       QStringLiteral("Chat"), QStringLiteral("chatReceive"))));

    SmartDirPresetProvider provider({ overrideDir }, { dataDir }, home, {},
                                    { badLocations, goodLocations });
    const QList<SmartDirDefinition> loaded = provider.load();

    ASSERT_EQ(loaded.size(), 1);
    ASSERT_EQ(loaded.first().roots.size(), 1);
    EXPECT_EQ(loaded.first().roots.first().url, QUrl::fromLocalFile(chatDir));
}

TEST(SmartDirPresetProviderTest, DisplayNameUsesNameForUser)
{
    SmartDirDefinition definition;
    definition.kind = SmartDirKind::User;
    definition.name = QStringLiteral("My rule");
    EXPECT_EQ(SmartDirPresetProvider::displayName(definition), QStringLiteral("My rule"));

    definition.kind = SmartDirKind::Preset;
    definition.name = QStringLiteral("Preset Name");
    EXPECT_EQ(SmartDirPresetProvider::displayName(definition), QStringLiteral("Preset Name"));
}
