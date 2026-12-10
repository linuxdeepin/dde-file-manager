// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdirtypeextensions.h"

#include <QTemporaryDir>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
using namespace smartdir_test;

namespace {

QJsonObject rulesFile()
{
    auto rule = [](const QString &id, const QStringList &extensions) {
        QJsonArray extensionArray;
        for (const QString &extension : extensions)
            extensionArray.append(extension);

        QJsonObject metadata;
        metadata.insert(QStringLiteral("extensions"), extensionArray);

        QJsonObject object;
        object.insert(QStringLiteral("id"), id);
        object.insert(QStringLiteral("enabled"), true);
        object.insert(QStringLiteral("metadata"), metadata);
        return object;
    };

    QJsonObject group;
    group.insert(QStringLiteral("name"), QStringLiteral("filetype"));
    group.insert(QStringLiteral("rules"),
                 QJsonArray { rule(QStringLiteral("filetype_word"),
                                   { QStringLiteral("doc"), QStringLiteral("docx") }),
                              rule(QStringLiteral("filetype_image"),
                                   { QStringLiteral("png"), QStringLiteral("jpg") }) });

    QJsonObject object;
    object.insert(QStringLiteral("version"), QStringLiteral("1.0.0"));
    object.insert(QStringLiteral("groups"), QJsonArray { group });
    return object;
}

}   // namespace

TEST(SmartDirTypeExtensionsTest, ResolvesKnownTypesAndCustomExtensions)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.path() + QStringLiteral("/filetype_rules.json");
    ASSERT_TRUE(writeJson(path, rulesFile()));

    SmartDirTypeExtensions types(path);
    QString error;
    ASSERT_TRUE(types.load(&error)) << error.toStdString();

    QStringList extensions;
    ASSERT_TRUE(types.resolve({ QStringLiteral("word"), QStringLiteral("image") },
                              { QStringLiteral("ofd") }, &extensions, &error))
            << error.toStdString();

    EXPECT_EQ(extensions, QStringList({ QStringLiteral("doc"), QStringLiteral("docx"),
                                        QStringLiteral("jpg"), QStringLiteral("ofd"),
                                        QStringLiteral("png") }));
}

TEST(SmartDirTypeExtensionsTest, UnknownTypeRejected)
{
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.path() + QStringLiteral("/filetype_rules.json");
    ASSERT_TRUE(writeJson(path, rulesFile()));

    SmartDirTypeExtensions types(path);
    ASSERT_TRUE(types.load());

    QStringList extensions;
    QString error;
    EXPECT_FALSE(types.resolve({ QStringLiteral("bogus") }, {}, &extensions, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(SmartDirTypeExtensionsTest, MissingRulesFileFails)
{
    SmartDirTypeExtensions types(QStringLiteral("/nonexistent/filetype_rules.json"));
    QString error;
    EXPECT_FALSE(types.load(&error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(SmartDirTypeExtensionsTest, KnownTypesCoverAllThirteen)
{
    EXPECT_EQ(SmartDirTypeExtensions::knownTypes().size(), 13);
    EXPECT_FALSE(SmartDirTypeExtensions::defaultRuleFilePaths().isEmpty());
}
