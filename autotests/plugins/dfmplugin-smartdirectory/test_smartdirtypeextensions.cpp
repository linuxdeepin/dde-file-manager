// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "query/smartdirtypeextensions.h"

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

TEST(SmartDirTypeExtensionsTest, ResolvesKnownTypesAndCustomExtensions)
{
    QString error;
    QStringList extensions;
    ASSERT_TRUE(SmartDirTypeExtensions::resolve(
            { QStringLiteral("word"), QStringLiteral("image") },
            { QStringLiteral("ofd") }, &extensions, &error))
            << error.toStdString();

    EXPECT_TRUE(extensions.contains(QStringLiteral("doc")));
    EXPECT_TRUE(extensions.contains(QStringLiteral("docx")));
    EXPECT_TRUE(extensions.contains(QStringLiteral("png")));
    EXPECT_TRUE(extensions.contains(QStringLiteral("jpg")));
    EXPECT_TRUE(extensions.contains(QStringLiteral("ofd")));
}

TEST(SmartDirTypeExtensionsTest, UnknownTypeRejected)
{
    QStringList extensions;
    QString error;
    EXPECT_FALSE(SmartDirTypeExtensions::resolve(
            { QStringLiteral("bogus") }, {}, &extensions, &error));
    EXPECT_FALSE(error.isEmpty());
}

TEST(SmartDirTypeExtensionsTest, KnownTypesCoverAllThirteen)
{
    EXPECT_EQ(SmartDirTypeExtensions::knownTypes().size(), 13);
    for (const QString &type : SmartDirTypeExtensions::knownTypes()) {
        EXPECT_TRUE(SmartDirTypeExtensions::containsType(type));
        EXPECT_FALSE(SmartDirTypeExtensions::extensionsFor(type).isEmpty()) << type.toStdString();
    }
}

TEST(SmartDirTypeExtensionsTest, MapsParsedExtensionsBackToUiTypes)
{
    EXPECT_EQ(SmartDirTypeExtensions::typesForExtensions({ QStringLiteral("pdf") }),
              QStringList { QStringLiteral("pdf") });
    EXPECT_EQ(SmartDirTypeExtensions::typesForExtensions({ QStringLiteral("xls"), QStringLiteral("xlsx") }),
              QStringList { QStringLiteral("excel") });
    EXPECT_EQ(SmartDirTypeExtensions::typesForExtensions(
                      { QStringLiteral("doc"), QStringLiteral("docx"), QStringLiteral("pdf") }),
              (QStringList { QStringLiteral("word"), QStringLiteral("pdf") }));
    EXPECT_EQ(SmartDirTypeExtensions::typesForExtensions(SmartDirTypeExtensions::extensionsFor(
                      QStringLiteral("spreadsheet"))),
              QStringList { QStringLiteral("spreadsheet") });
}
