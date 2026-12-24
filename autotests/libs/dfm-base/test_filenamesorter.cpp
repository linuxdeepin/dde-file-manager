// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_filenamesorter.cpp
 * @brief Unit tests for FileNameSorter (utils/filenamesorter.cpp).
 *
 * FileNameSorter is the surviving successor of the SortUtils module
 * (introduced by the PMS 322155 fix and later refactored away in
 * 1944582e5); the numeric-aware custom sorting contract is exercised here.
 */

#include <gtest/gtest.h>
#include <QLocale>
#include <QUrl>
#include <QStringList>
#include <QList>

#include <dfm-base/utils/filenamesorter.h>

using namespace dfmbase;

namespace {

/// 系统 locale 为 C/POSIX 时 IcuCollationStrategy 按设计退化为字节序（见
/// icucollationstrategy.cpp 构造函数 "C locale：QCollator 退化为字节序，此处同步
/// 回退"），数字感知排序不生效。CI 容器默认 LANG=C/POSIX（#1175 实测本文件 3 例
/// 假失败），集群为 zh_CN。期望值随 locale 契约选择，两种环境都确定。
bool systemLocaleIsC()
{
    return QLocale::system().language() == QLocale::C;
}

}   // namespace

// PMS:322155 自定义排序数字感知：文件名内嵌数字按数值排序（b2 在 b10 前），
// 而非字典序（b10 在 b2 前）。该契约源自原 SortUtils::isNumOrChar 修复。
TEST(FileNameSorterTest, BUG322155_NumericAwareAscendingOrder)
{
    QStringList names { "b10.txt", "b2.txt", "b1.txt" };
    FileNameSorter::sort(names);
    if (systemLocaleIsC()) {
        // 字节序回退契约：字典序 b1 < b10 < b2
        EXPECT_EQ(names, (QStringList { "b1.txt", "b10.txt", "b2.txt" }));
        return;
    }
    EXPECT_EQ(names, (QStringList { "b1.txt", "b2.txt", "b10.txt" }));
}

// PMS:322155 URL 列表批量排序：按文件名数字感知排序且保持升序契约
TEST(FileNameSorterTest, BUG322155_SortUrlsNumericAware)
{
    QList<QUrl> urls { QUrl("file:///b10.txt"), QUrl("file:///b2.txt"), QUrl("file:///b1.txt") };
    FileNameSorter::sortUrls(urls);
    const QList<QUrl> expected = systemLocaleIsC()
            ? QList<QUrl> { QUrl("file:///b1.txt"), QUrl("file:///b10.txt"), QUrl("file:///b2.txt") }
            : QList<QUrl> { QUrl("file:///b1.txt"), QUrl("file:///b2.txt"), QUrl("file:///b10.txt") };
    EXPECT_EQ(urls, expected);
}

// PMS:322155 compare 与降序排列：数字感知比较在两侧应保持一致，降序翻转结果
TEST(FileNameSorterTest, BUG322155_CompareAndDescendingOrder)
{
    if (systemLocaleIsC()) {
        // 字节序回退契约：a10.txt < a2.txt（'1' < '2'）
        EXPECT_FALSE(FileNameSorter::compare("a2.txt", "a10.txt"));
        EXPECT_TRUE(FileNameSorter::compare("a10.txt", "a2.txt"));
    } else {
        EXPECT_TRUE(FileNameSorter::compare("a2.txt", "a10.txt"));
        EXPECT_FALSE(FileNameSorter::compare("a10.txt", "a2.txt"));
    }

    // 两种契约下升序均为 b1 < b10，降序同理翻转
    QStringList names { "b1", "b10" };
    FileNameSorter::sort(names, Qt::DescendingOrder);
    EXPECT_EQ(names, (QStringList { "b10", "b1" }));
}
