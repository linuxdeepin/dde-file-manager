// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirhelper.h"
#include "views/smartdircard.h"

#include <DDciIcon>
#include <DIconTheme>

#include <QApplication>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE
DGUI_USE_NAMESPACE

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

TEST(SmartDirCardTest, MapsPresetAndUserIconsToDesignAssets)
{
    SmartDirCardData data;
    data.kind = SmartDirCardKind::Preset;
    const QList<QPair<QString, QString>> presets {
        { QStringLiteral("preset-spreadsheet"), QStringLiteral("smartdir-card-spreadsheet") },
        { QStringLiteral("preset-document"), QStringLiteral("smartdir-card-document") },
        { QStringLiteral("preset-pdf"), QStringLiteral("smartdir-card-pdf") },
        { QStringLiteral("preset-presentation"), QStringLiteral("smartdir-card-presentation") },
        { QStringLiteral("preset-image"), QStringLiteral("smartdir-card-image") },
        { QStringLiteral("preset-chat"), QStringLiteral("smartdir-card-chat") }
    };
    for (const auto &entry : presets) {
        data.id = entry.first;
        EXPECT_EQ(SmartDirCard::iconNameForData(data), entry.second);
        EXPECT_TRUE(QFile::exists(QStringLiteral(":/dsg/built-in-icons/%1.dci").arg(entry.second)))
                << entry.second.toStdString();
        EXPECT_FALSE(DDciIcon::fromTheme(entry.second).isNull()) << entry.second.toStdString();
    }

    data.kind = SmartDirCardKind::User;
    data.id = QStringLiteral("user-rule");
    EXPECT_EQ(SmartDirCard::iconNameForData(data), QStringLiteral("smartdir-card-custom"));
    EXPECT_TRUE(QFile::exists(QStringLiteral(":/dsg/built-in-icons/smartdir-card-custom.dci")));

    data.kind = SmartDirCardKind::Invalid;
    EXPECT_EQ(SmartDirCard::iconNameForData(data), QStringLiteral("dialog-warning-symbolic"));

    EXPECT_EQ(SmartDirHelper::iconName(), QStringLiteral("smartdir-symbolic"));
    EXPECT_TRUE(QFile::exists(QStringLiteral(":/dsg/built-in-icons/smartdir-symbolic.dci")));
    EXPECT_FALSE(DDciIcon::fromTheme(QStringLiteral("smartdir-symbolic")).isNull());
    const QIcon themedIcon = DIconTheme::findQIcon(QStringLiteral("smartdir-symbolic"));
    EXPECT_FALSE(themedIcon.isNull());
    EXPECT_EQ(themedIcon.name(), QStringLiteral("smartdir-symbolic"));
    EXPECT_FALSE(SmartDirHelper::icon().isNull());
}

TEST(SmartDirCardTest, DrawsTagWithDesignHeightAndText)
{
    SmartDirCard card;
    SmartDirCardData data;
    data.kind = SmartDirCardKind::Preset;
    data.id = QStringLiteral("preset-pdf");
    data.displayName = QStringLiteral("PDF documents");
    data.description = QStringLiteral("PDF files");
    data.sourceText = QStringLiteral("System recommendation");
    card.setCardData(data);

    QLabel *tag = card.findChild<QLabel *>(QStringLiteral("smartDirCardTag"));
    ASSERT_TRUE(tag);
    EXPECT_EQ(tag->height(), 16);
    EXPECT_EQ(tag->text(), QStringLiteral("System recommendation"));

    data.kind = SmartDirCardKind::User;
    data.sourceText = QStringLiteral("My directory");
    card.setCardData(data);
    EXPECT_EQ(tag->text(), QStringLiteral("My directory"));
    EXPECT_EQ(tag->height(), 16);
}

TEST(SmartDirCardTest, UsesBaseSurfaceAndAlignsContentWithIcon)
{
    SmartDirCard card;
    card.resize(320, 104);

    // 卡面由 paintEvent 用 palette().color(QPalette::Base) 填充。为不依赖
    // DTK 主题/样式的具体色值，先把 Base 设为哨兵色再渲染断言：裸 offscreen
    // 容器下 Qt 的 DrawWindowBackground 会以 Window 背景（#F8F8F8）参与合成，
    // 与浅色主题 Base(#FFFFFF) 混色导致直接比较 Base 色假失败（#1610 实测）。
    // 另外 offscreen 平台的虚拟光标固定在 (10,10)，卡片在原点 show() 会收到
    // Enter 事件进入悬停态，paintEvent 随即改用 Base.darker(103) 填充（#1625
    // 实测读到 #A52163）。这里不让窗口映射到屏幕，使其不会进入悬停态；布局仍会
    // 在 show() 时计算，不影响下面对子控件几何的断言。
    const QColor sentinelBase(0xAA, 0x22, 0x66);
    QPalette pal = card.palette();
    pal.setColor(QPalette::Base, sentinelBase);
    card.setPalette(pal);
    card.setAttribute(Qt::WA_DontShowOnScreen, true);
    card.show();
    QApplication::processEvents();

    QImage rendered(card.size(), QImage::Format_ARGB32);
    rendered.fill(Qt::transparent);
    card.render(&rendered);
    EXPECT_EQ(rendered.pixelColor(160, 52), sentinelBase);

    QLabel *icon = card.findChild<QLabel *>(QStringLiteral("smartDirCardIcon"));
    QLabel *description = card.findChild<QLabel *>(QStringLiteral("smartDirCardDescription"));
    ASSERT_TRUE(icon);
    ASSERT_TRUE(description);
    EXPECT_EQ(icon->geometry().left(), description->geometry().left());
    EXPECT_EQ(description->font().pixelSize(), 12);
}
