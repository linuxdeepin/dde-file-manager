// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirhelper.h"
#include "views/smartdircard.h"
#include "views/smartdirhomeview.h"
#include "views/smartdirrulebar.h"

#include <QApplication>
#include <QKeyEvent>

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

// Entering the page must not pre-select the first card: focus goes to the page
// itself — the widget that owns the WidgetWithChildrenShortcut navigation
// actions, the same hand-off WorkspaceWidget::focusInEvent does for FileView —
// and cards stay unselected until the user navigates.
TEST(SmartDirHomeViewTest, ShowingPageFocusesPageWithoutSelectingCard)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());
    view.show();
    // Offscreen windows have no window manager: activation applies the focus
    // Qt deferred while the window was inactive (hidden_focus_widget), which
    // is what a WM does in the real app.
    QApplication::setActiveWindow(&view);

    EXPECT_EQ(QApplication::focusWidget(), &view);
    EXPECT_TRUE(view.selectedUrlList().isEmpty());

    for (SmartDirCard *card : view.findChildren<SmartDirCard *>())
        EXPECT_FALSE(card->hasFocus()) << "card" << card->cardData().displayName.toStdString();
}

// The page holding focus is the "no card entered yet" state: a plain arrow
// starts card navigation from the first card, matching FileView where the
// first Down selects the first item.
TEST(SmartDirHomeViewTest, PlainArrowOnPageFocusesFirstCard)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());
    view.show();
    QApplication::setActiveWindow(&view);
    ASSERT_EQ(QApplication::focusWidget(), &view);

    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(&view, &down);
    EXPECT_TRUE(down.isAccepted());

    const QList<SmartDirCard *> cards = view.findChildren<SmartDirCard *>();
    ASSERT_FALSE(cards.isEmpty());
    EXPECT_TRUE(cards.first()->hasFocus());
    EXPECT_EQ(view.selectedUrlList().value(0), cards.first()->cardData().resultUrl);
}

TEST(SmartDirRuleBarTest, BuildsForMissingRuleWithoutCrash)
{
    SmartDirRuleBar bar;
    const QUrl url = SmartDirHelper::resultUrl(QStringLiteral("sd-missing"));
    bar.setUrl(url);
    EXPECT_EQ(bar.url(), url);
}
