// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdiriterator.h"

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

TEST(SmartDirIteratorTest, UnknownRuleReturnsEmptyWithoutQuerying)
{
    const QUrl url(QStringLiteral("smartdirectory:///sd-missing"));
    SmartDirIterator iterator(url, {}, QDir::NoFilter, QDirIterator::NoIteratorFlags);

    EXPECT_EQ(iterator.url(), url);
    EXPECT_FALSE(iterator.oneByOne());
    EXPECT_FALSE(iterator.isWaitingForUpdates());
    EXPECT_TRUE(iterator.sortFileInfoList().isEmpty());
    iterator.close();
}

TEST(SmartDirIteratorTest, HomeResultRootReturnsEmpty)
{
    SmartDirIterator iterator(QUrl(QStringLiteral("smartdirectory:///")),
                              {}, QDir::NoFilter, QDirIterator::NoIteratorFlags);
    EXPECT_TRUE(iterator.sortFileInfoList().isEmpty());
}
