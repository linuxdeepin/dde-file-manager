// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirhelper.h"
#include "views/smartdirhomeview.h"
#include "views/smartdirrulebar.h"

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

TEST(SmartDirHomeViewTest, ConstructsAndFiltersWithoutQuerying)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());
    EXPECT_EQ(view.rootUrl(), SmartDirHelper::homeRootUrl());
    EXPECT_TRUE(view.selectedUrlList().isEmpty());
    EXPECT_EQ(view.viewState(), AbstractBaseView::ViewState::kViewIdle);

    view.setNameFilter(QStringLiteral("no-such-card"));
    view.setNameFilter(QString());
    view.refresh();
}

TEST(SmartDirRuleBarTest, BuildsForMissingRuleWithoutCrash)
{
    SmartDirRuleBar bar;
    const QUrl url = SmartDirHelper::resultUrl(QStringLiteral("sd-missing"));
    bar.setUrl(url);
    EXPECT_EQ(bar.url(), url);
}
