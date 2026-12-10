// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirhomefilter.h"

DPSMARTDIR_USE_NAMESPACE

bool SmartDirHomeFilter::matches(const SmartDirCardData &card,
                                 SmartDirHomeFilterMode mode,
                                 const QString &nameFilter)
{
    const bool kindMatches = mode == SmartDirHomeFilterMode::All
            || (mode == SmartDirHomeFilterMode::Presets
                && card.kind == SmartDirCardKind::Preset)
            || (mode == SmartDirHomeFilterMode::Mine
                && card.kind != SmartDirCardKind::Preset);
    if (!kindMatches)
        return false;

    const QString filter = nameFilter.trimmed();
    if (filter.isEmpty())
        return true;

    return card.displayName.contains(filter, Qt::CaseInsensitive);
}

int SmartDirHomeFilter::columnCountForWidth(int width)
{
    if (width < 600)
        return 1;
    if (width < 900)
        return 2;
    return 3;
}

SmartDirHomeEmptyState SmartDirHomeFilter::emptyState(SmartDirHomeFilterMode mode,
                                                      bool hasVisibleCards,
                                                      bool hasHiddenPresets,
                                                      bool hasUsers,
                                                      bool hasNameFilter)
{
    if (hasVisibleCards)
        return SmartDirHomeEmptyState::None;

    if (hasNameFilter)
        return SmartDirHomeEmptyState::NoSearchMatch;

    switch (mode) {
    case SmartDirHomeFilterMode::Mine:
        return SmartDirHomeEmptyState::MineEmpty;
    case SmartDirHomeFilterMode::Presets:
        return SmartDirHomeEmptyState::PresetsEmpty;
    case SmartDirHomeFilterMode::All:
        return SmartDirHomeEmptyState::AllEmpty;
    }

    Q_UNUSED(hasHiddenPresets)
    Q_UNUSED(hasUsers)
    return SmartDirHomeEmptyState::AllEmpty;
}
