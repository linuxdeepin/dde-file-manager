// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "views/smartdircard.h"

#include <QApplication>
#include <QKeyEvent>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

// Plain arrows belong to the card (focus movement), everything with a modifier
// belongs to the window/view: Ctrl/Alt+Left/Right are back/forward and the home
// view owns Ctrl+Up/Ctrl+Down. Accepting the modified keys here reintroduces
// BUG370967 on the home page, where the card is the focused widget.
TEST(SmartDirCardTest, PlainArrowsMoveFocusAndModifiedArrowsBubbleUp)
{
    SmartDirCard card;

    int moves = 0;
    QObject::connect(&card, &SmartDirCard::moveRequested, &card, [&moves](int) { ++moves; });

    QKeyEvent plain(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
    QApplication::sendEvent(&card, &plain);
    EXPECT_TRUE(plain.isAccepted());
    EXPECT_EQ(moves, 1);

    const QList<QPair<Qt::Key, Qt::KeyboardModifier>> modifiedKeys {
        { Qt::Key_Left, Qt::ControlModifier },
        { Qt::Key_Right, Qt::ControlModifier },
        { Qt::Key_Up, Qt::ControlModifier },
        { Qt::Key_Down, Qt::ControlModifier },
        { Qt::Key_Left, Qt::AltModifier }
    };

    for (const auto &entry : modifiedKeys) {
        QKeyEvent event(QEvent::KeyPress, entry.first, entry.second);
        QApplication::sendEvent(&card, &event);
        EXPECT_FALSE(event.isAccepted()) << "key" << int(entry.first) << "modifier" << int(entry.second);
    }

    // Modified arrows must not move the selection either.
    EXPECT_EQ(moves, 1);
}
