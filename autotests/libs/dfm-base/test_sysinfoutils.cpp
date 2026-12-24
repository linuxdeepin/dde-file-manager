// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_sysinfoutils.cpp
 * @brief Unit tests for SysInfoUtils (sysinfoutils.cpp)
 */

#include <gtest/gtest.h>
#include <QMimeData>
#include <QCoreApplication>
#include <unistd.h>

#include <dfm-base/utils/sysinfoutils.h>

using namespace dfmbase::SysInfoUtils;

TEST(SysInfoUtilsTest, GetUserReturnsNonEmptyInTestEnv)
{
    // getUser() 返回读取环境变量 USER 的静态缓存（sysinfoutils.cpp:25）。
    // "测试环境 USER 已设置"的前提在 CI 容器中不成立（#1175 实测 USER 未设，
    // 返回空串）。在首次调用前补齐 USER，使本用例真正验证"USER 有值则返回值
    // 非空"的契约，不再依赖执行环境。
    if (qEnvironmentVariableIsEmpty("USER"))
        qputenv("USER", "ut-user");
    QString user = getUser();
    EXPECT_FALSE(user.isEmpty());
}

TEST(SysInfoUtilsTest, GetHostNameNonEmpty)
{
    QString host = getHostName();
    EXPECT_FALSE(host.isEmpty());
}

TEST(SysInfoUtilsTest, GetUserIdNonNegative)
{
    int uid = getUserId();
    EXPECT_GE(uid, 0);
}

TEST(SysInfoUtilsTest, IsRootUserConsistent)
{
    bool root = isRootUser();
    EXPECT_EQ(root, getUserId() == 0);
}

TEST(SysInfoUtilsTest, IsServerAndDesktopAreComplementary)
{
    EXPECT_NE(isServerSys(), isDesktopSys());
}

TEST(SysInfoUtilsTest, GetAllUsersOfHomeReturnsList)
{
    QStringList users = getAllUsersOfHome();
    // /home should exist
    EXPECT_FALSE(users.isEmpty());
}

TEST(SysInfoUtilsTest, SetAndCheckMimeDataUserId)
{
    QMimeData data;
    setMimeDataUserId(&data);
    EXPECT_TRUE(isSameUser(&data));
}

TEST(SysInfoUtilsTest, IsSameUserFalseForEmptyMimeData)
{
    QMimeData data;
    EXPECT_FALSE(isSameUser(&data));
}

TEST(SysInfoUtilsTest, GetMemoryUsageForSelf)
{
    float usage = getMemoryUsage(static_cast<int>(getpid()));
    EXPECT_GE(usage, 0);
}

TEST(SysInfoUtilsTest, GetMemoryUsageForInvalidPid)
{
    float usage = getMemoryUsage(999999);
    EXPECT_EQ(usage, 0.0f);
}

TEST(SysInfoUtilsTest, GetOriginalUserHomeNonEmpty)
{
    QString home = getOriginalUserHome();
    EXPECT_FALSE(home.isEmpty());
}

TEST(SysInfoUtilsTest, IsDeepin23IsBool)
{
    EXPECT_NO_FATAL_FAILURE({ (void)isDeepin23(); });
}

TEST(SysInfoUtilsTest, IsDeveloperModeEnabledIsBool)
{
    EXPECT_NO_FATAL_FAILURE({ (void)isDeveloperModeEnabled(); });
}
