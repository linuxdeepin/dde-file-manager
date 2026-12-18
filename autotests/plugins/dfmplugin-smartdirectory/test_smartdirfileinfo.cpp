// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirfileinfo.h"
#include "common/smartdirhelper.h"

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE

TEST(SmartDirFileInfoTest, ResultRootExistsSoUpNavigationCanReachTheRedirect)
{
    // "up" from a rule page resolves to the bare result root, which has no rule
    // id. It is a virtual landing page that redirects to the home page, so it
    // must report existence: FileOperatorHelper::openFilesByMode aborts the
    // navigation on !exists() before the redirect hook can run, which surfaced
    // as "Failed to open file - file not found: smartdirectory:/".
    SmartDirFileInfo root(SmartDirHelper::resultRootUrl());
    EXPECT_TRUE(root.exists());
    EXPECT_TRUE(root.isAttributes(FileInfo::FileIsType::kIsDir));

    // The declared parent of the result root is the home page.
    EXPECT_EQ(root.urlOf(FileInfo::FileUrlInfoType::kParentUrl), SmartDirHelper::homeRootUrl());
}

TEST(SmartDirFileInfoTest, ResultPageOfAnUnknownRuleDoesNotExist)
{
    SmartDirStorage::instance()->reload();

    SmartDirFileInfo missing(SmartDirHelper::resultUrl(QStringLiteral("sd-unknown-for-test")));
    EXPECT_FALSE(missing.exists());
}

TEST(SmartDirFileInfoTest, ResultRootReportsWritableToKeepShortcutsSilent)
{
    // Smart directory pages enforce read-only through hooks and menu
    // filtering. The fileoperations plugin follows the same workspace
    // shortcut hooks and pops a "no permission" dialog for non-writable
    // roots before the smart directory hook runs, so the virtual root has
    // to report itself writable; the write is then blocked silently.
    SmartDirFileInfo root(SmartDirHelper::resultUrl(QStringLiteral("sd-writable-test")));
    EXPECT_TRUE(root.isAttributes(FileInfo::FileIsType::kIsWritable));
}
