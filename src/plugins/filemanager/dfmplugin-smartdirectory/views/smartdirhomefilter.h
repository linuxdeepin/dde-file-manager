// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRHOMEFILTER_H
#define SMARTDIRHOMEFILTER_H

#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdircarddata.h"

#include <QString>

DPSMARTDIR_BEGIN_NAMESPACE

enum class SmartDirHomeFilterMode {
    All,
    Presets,
    Mine
};

enum class SmartDirHomeEmptyState {
    None,
    MineEmpty,
    PresetsEmpty,
    AllEmpty,
    NoSearchMatch
};

class SmartDirHomeFilter
{
public:
    static bool matches(const SmartDirCardData &card,
                        SmartDirHomeFilterMode mode,
                        const QString &nameFilter);

    static int columnCountForWidth(int width);

    // Card width is capped (design shows ~300px cards left-aligned with empty
    // space on the right); narrow viewports shrink it down to a readable min.
    static int cardWidthForAvailable(int availableWidth, int columns, int spacing);

    static SmartDirHomeEmptyState emptyState(SmartDirHomeFilterMode mode,
                                             bool hasVisibleCards,
                                             bool hasHiddenPresets,
                                             bool hasUsers,
                                             bool hasNameFilter);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRHOMEFILTER_H
