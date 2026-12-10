// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "views/smartdirhomefilter.h"

#include <gtest/gtest.h>

DPSMARTDIR_USE_NAMESPACE

namespace {

SmartDirCardData card(SmartDirCardKind kind, const QString &name)
{
    SmartDirCardData data;
    data.kind = kind;
    data.displayName = name;
    return data;
}

}   // namespace

TEST(SmartDirHomeFilterTest, ColumnBoundaries)
{
    EXPECT_EQ(SmartDirHomeFilter::columnCountForWidth(599), 1);
    EXPECT_EQ(SmartDirHomeFilter::columnCountForWidth(600), 2);
    EXPECT_EQ(SmartDirHomeFilter::columnCountForWidth(899), 2);
    EXPECT_EQ(SmartDirHomeFilter::columnCountForWidth(900), 3);
}

TEST(SmartDirHomeFilterTest, ModesAndNameFilter)
{
    const SmartDirCardData preset = card(SmartDirCardKind::Preset, QStringLiteral("Invoices"));
    const SmartDirCardData user = card(SmartDirCardKind::User, QStringLiteral("My invoices"));
    const SmartDirCardData invalid = card(SmartDirCardKind::Invalid, QStringLiteral("broken.json"));

    EXPECT_TRUE(SmartDirHomeFilter::matches(preset, SmartDirHomeFilterMode::All, {}));
    EXPECT_TRUE(SmartDirHomeFilter::matches(user, SmartDirHomeFilterMode::Mine, {}));
    EXPECT_FALSE(SmartDirHomeFilter::matches(preset, SmartDirHomeFilterMode::Mine, {}));
    EXPECT_TRUE(SmartDirHomeFilter::matches(invalid, SmartDirHomeFilterMode::Mine, {}));
    EXPECT_FALSE(SmartDirHomeFilter::matches(user, SmartDirHomeFilterMode::Presets, {}));

    EXPECT_TRUE(SmartDirHomeFilter::matches(preset, SmartDirHomeFilterMode::All,
                                            QStringLiteral("voice")));
    EXPECT_FALSE(SmartDirHomeFilter::matches(preset, SmartDirHomeFilterMode::All,
                                             QStringLiteral("missing")));
}

TEST(SmartDirHomeFilterTest, EmptyStates)
{
    EXPECT_EQ(SmartDirHomeFilter::emptyState(SmartDirHomeFilterMode::Mine, false, false, false, false),
              SmartDirHomeEmptyState::MineEmpty);
    EXPECT_EQ(SmartDirHomeFilter::emptyState(SmartDirHomeFilterMode::Presets, false, true, false, false),
              SmartDirHomeEmptyState::PresetsEmpty);
    EXPECT_EQ(SmartDirHomeFilter::emptyState(SmartDirHomeFilterMode::All, false, true, false, false),
              SmartDirHomeEmptyState::AllEmpty);
    EXPECT_EQ(SmartDirHomeFilter::emptyState(SmartDirHomeFilterMode::All, false, true, false, true),
              SmartDirHomeEmptyState::NoSearchMatch);
    EXPECT_EQ(SmartDirHomeFilter::emptyState(SmartDirHomeFilterMode::All, true, true, true, true),
              SmartDirHomeEmptyState::None);
}
