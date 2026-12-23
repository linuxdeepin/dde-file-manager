// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirhelper.h"
#include "views/smartdircard.h"
#include "views/smartdirhomecontrols.h"
#include "views/smartdirhomeview.h"
#include "views/smartdirrulebar.h"

#include <dfm-base/widgets/dfmstatusbar/basicstatusbar.h>

#include <DTipLabel>
#include <QAbstractButton>
#include <QApplication>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QTimer>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE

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

// The status bar at the bottom of the page reports how many cards are
// displayed, mirroring the computer page's status bar: filtering everything
// out must show a zero count, and clearing the filter must restore the
// displayed card count.
TEST(SmartDirHomeViewTest, StatusBarReportsDisplayedCardCount)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());

    BasicStatusBar *statusBar = view.findChild<BasicStatusBar *>();
    ASSERT_TRUE(statusBar);
    DTK_WIDGET_NAMESPACE::DTipLabel *tip = statusBar->findChild<DTK_WIDGET_NAMESPACE::DTipLabel *>();
    ASSERT_TRUE(tip);

    view.setNameFilter(QStringLiteral("no-such-card"));
    EXPECT_EQ(tip->text(), QStringLiteral("0 items"));

    view.setNameFilter(QString());
    // Purge deleteLater'd cards from the filtered rebuild so the live card
    // widgets match what the page displays.
    QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    const QList<SmartDirCard *> cards = view.findChildren<SmartDirCard *>();
    ASSERT_FALSE(cards.isEmpty());
    EXPECT_EQ(tip->text(), QStringLiteral("%1 items").arg(cards.size()));
}

TEST(SmartDirHomeViewTest, ClickingBlankAreaClearsCardSelectionAndFocus)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());
    view.show();
    QApplication::setActiveWindow(&view);

    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(&view, &down);
    ASSERT_FALSE(view.selectedUrlList().isEmpty());

    QWidget *wall = view.findChild<QWidget *>(QStringLiteral("SmartDirCardWall"));
    ASSERT_TRUE(wall);
    const QPoint localPos(2, 2);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(localPos),
                        QPointF(wall->mapToGlobal(localPos)), Qt::LeftButton,
                        Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(wall, &release);

    EXPECT_TRUE(view.selectedUrlList().isEmpty());
    EXPECT_EQ(QApplication::focusWidget(), &view);
}

TEST(SmartDirHomeViewTest, HidingPageClearsCardSelection)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());
    view.show();
    QApplication::setActiveWindow(&view);

    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(&view, &down);
    ASSERT_FALSE(view.selectedUrlList().isEmpty());

    view.hide();
    EXPECT_TRUE(view.selectedUrlList().isEmpty());
}

TEST(SmartDirHomeViewTest, FilterTabsUseDesignOrderAndNewButtonIsSelfDrawn)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());

    SmartDirFilterTabs *tabs = view.findChild<SmartDirFilterTabs *>();
    ASSERT_TRUE(tabs);
    EXPECT_EQ(tabs->mode(), SmartDirHomeFilterMode::All);

    QAbstractButton *allButton = tabs->findChild<QAbstractButton *>(QStringLiteral("smartDirFilterAll"));
    QAbstractButton *presetButton = tabs->findChild<QAbstractButton *>(QStringLiteral("smartDirFilterPresets"));
    QAbstractButton *mineButton = tabs->findChild<QAbstractButton *>(QStringLiteral("smartDirFilterMine"));
    ASSERT_TRUE(allButton);
    ASSERT_TRUE(presetButton);
    ASSERT_TRUE(mineButton);
    EXPECT_TRUE(allButton->isChecked());
    EXPECT_EQ(allButton->text(), QStringLiteral("All"));
    EXPECT_EQ(presetButton->text(), QStringLiteral("System recommendations"));
    EXPECT_EQ(mineButton->text(), QStringLiteral("My directories"));

    presetButton->click();
    EXPECT_EQ(tabs->mode(), SmartDirHomeFilterMode::Presets);
    EXPECT_TRUE(presetButton->isChecked());
    EXPECT_FALSE(allButton->isChecked());

    mineButton->click();
    EXPECT_EQ(tabs->mode(), SmartDirHomeFilterMode::Mine);
    EXPECT_TRUE(mineButton->isChecked());
    EXPECT_FALSE(presetButton->isChecked());

    SmartDirNewButton *newButton = view.findChild<SmartDirNewButton *>();
    ASSERT_TRUE(newButton);
    EXPECT_EQ(newButton->text(), QStringLiteral("New smart directory"));
    EXPECT_EQ(newButton->height(), 30);
    EXPECT_GE(newButton->sizeHint().width(), 100);
}

TEST(SmartDirHomeViewTest, CardMenuReplacesOpenWithNewWindowAndTab)
{
    SmartDirHomeView view(SmartDirHelper::homeRootUrl());

    SmartDirCard *card = nullptr;
    for (SmartDirCard *candidate : view.findChildren<SmartDirCard *>()) {
        const SmartDirCardData &data = candidate->cardData();
        if (data.kind != SmartDirCardKind::Invalid && data.resultUrl.isValid()) {
            card = candidate;
            break;
        }
    }
    ASSERT_NE(card, nullptr);

    QStringList entries;
    bool menuSeen = false;
    QTimer::singleShot(0, [&]() {
        QMenu *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu)
            return;
        menuSeen = true;
        for (QAction *action : menu->actions()) {
            entries << (action->isSeparator() ? QStringLiteral("---") : action->text());
        }
        menu->close();
    });

    const QPoint cardCenter = card->rect().center();
    QContextMenuEvent event(QContextMenuEvent::Keyboard, cardCenter,
                            card->mapToGlobal(cardCenter));
    QApplication::sendEvent(card, &event);

    EXPECT_TRUE(menuSeen);
    EXPECT_FALSE(entries.contains(QStringLiteral("Open")));
    const int newWindowIndex = entries.indexOf(QStringLiteral("Open in new window"));
    const int newTabIndex = entries.indexOf(QStringLiteral("Open in new tab"));
    EXPECT_GE(newWindowIndex, 0);
    EXPECT_GT(newTabIndex, newWindowIndex);
    ASSERT_GT(entries.size(), newTabIndex + 1);
    EXPECT_EQ(entries.at(newTabIndex + 1), QStringLiteral("---"));
}

TEST(SmartDirRuleBarTest, BuildsForMissingRuleWithoutCrash)
{
    SmartDirRuleBar bar;
    const QUrl url = SmartDirHelper::resultUrl(QStringLiteral("sd-missing"));
    bar.setUrl(url);
    EXPECT_EQ(bar.url(), url);
}
