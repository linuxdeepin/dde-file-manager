// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRTEXTUTILS_H
#define SMARTDIRTEXTUTILS_H

#include "dfmplugin_smartdirectory_global.h"

#include <QString>

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirTextUtils final
{
public:
    static constexpr int kMenuTextMaxWidth { 280 };

    static QString boundedToolTip(const QString &text);
    static QString elidedMenuText(const QString &text);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRTEXTUTILS_H
