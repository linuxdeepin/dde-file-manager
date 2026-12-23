// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "preset/smartdirpresetprovider.h"
#include "query/smartdirtypeextensions.h"

#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

TEST(SmartDirPresetProviderDefaultsTest, SourcesPresetsFromSourceTreeInDebugBuild)
{
#ifdef SMARTDIR_SOURCE_ASSET_DIR
    const QStringList dataDirs = SmartDirPresetProvider::defaultDataDirs();
    ASSERT_FALSE(dataDirs.isEmpty());
    EXPECT_TRUE(dataDirs.first().startsWith(QStringLiteral(SMARTDIR_SOURCE_ASSET_DIR)));
    EXPECT_TRUE(dataDirs.first().endsWith(QStringLiteral("/presets")));

    // Admin overrides still take precedence over the source tree.
    const QStringList overrideDirs = SmartDirPresetProvider::defaultOverrideDirs();
    ASSERT_FALSE(overrideDirs.isEmpty());
    EXPECT_TRUE(overrideDirs.first().startsWith(QStringLiteral("/etc/xdg")));

    const QStringList locations = SmartDirPresetProvider::defaultLocationConfigPaths();
    ASSERT_GE(locations.size(), 2);
    EXPECT_TRUE(locations.first().startsWith(QStringLiteral("/etc/xdg")));
    EXPECT_TRUE(locations.at(1).startsWith(QStringLiteral(SMARTDIR_SOURCE_ASSET_DIR)));
#endif
}

TEST(SmartDirPresetProviderDefaultsTest, LoadsSixBundledPresetsWithoutInstallation)
{
#ifdef SMARTDIR_SOURCE_ASSET_DIR
    SmartDirPresetProvider provider(SmartDirPresetProvider::defaultOverrideDirs(),
                                    SmartDirPresetProvider::defaultDataDirs(),
                                    QDir::homePath());
    QHash<QString, SmartDirPresetAvailability> availability;
    const QList<SmartDirDefinition> loaded = provider.load(&availability);
    EXPECT_EQ(loaded.size(), 6);

    QStringList ids;
    for (const SmartDirDefinition &definition : loaded)
        ids.append(definition.id);
    EXPECT_TRUE(ids.contains(QStringLiteral("preset-spreadsheet")));
    EXPECT_TRUE(ids.contains(QStringLiteral("preset-chat")));

    for (const SmartDirDefinition &definition : loaded) {
        if (definition.id == QLatin1String("preset-chat")) {
            EXPECT_EQ(definition.entryKind, SmartDirEntryKind::FilesOnly);
            EXPECT_EQ(definition.effectiveEntryKind(), SmartDirEntryKind::FilesOnly);
        }
    }

    // Presets must be ordered by their order field, not by file name.
    for (int index = 1; index < loaded.size(); ++index)
        EXPECT_LE(loaded.at(index - 1).order, loaded.at(index).order);
#endif
}

TEST(SmartDirPresetProviderDefaultsTest, BundledTypePresetsUseCompleteFileTypes)
{
#ifdef SMARTDIR_SOURCE_ASSET_DIR
    SmartDirPresetProvider provider(SmartDirPresetProvider::defaultOverrideDirs(),
                                    SmartDirPresetProvider::defaultDataDirs(),
                                    QDir::homePath());
    const QList<SmartDirDefinition> loaded = provider.load();

    const QHash<QString, QString> expectedTypes {
        { QStringLiteral("preset-document"), QStringLiteral("document") },
        { QStringLiteral("preset-spreadsheet"), QStringLiteral("spreadsheet") },
        { QStringLiteral("preset-presentation"), QStringLiteral("presentation") },
        { QStringLiteral("preset-image"), QStringLiteral("image") },
        { QStringLiteral("preset-pdf"), QStringLiteral("pdf") }
    };
    for (const SmartDirDefinition &definition : loaded) {
        const auto expected = expectedTypes.constFind(definition.id);
        if (expected == expectedTypes.cend())
            continue;

        EXPECT_EQ(definition.fileTypes, QStringList { expected.value() })
                << definition.id.toStdString();
        EXPECT_TRUE(definition.extensions.isEmpty()) << definition.id.toStdString();

        QStringList extensions;
        ASSERT_TRUE(SmartDirTypeExtensions::resolve(definition.fileTypes,
                                                    definition.extensions,
                                                    &extensions, nullptr))
                << definition.id.toStdString();
        EXPECT_EQ(extensions, SmartDirTypeExtensions::extensionsFor(expected.value()))
                << definition.id.toStdString();
    }
#endif
}
