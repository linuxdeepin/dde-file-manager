// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirtextutils.h"

#include <DToolTip>

#include <QApplication>
#include <QFontMetrics>

DPSMARTDIR_USE_NAMESPACE

QString SmartDirTextUtils::boundedToolTip(const QString &text)
{
    return DTK_WIDGET_NAMESPACE::DToolTip::wrapToolTipText(text, { Qt::AlignLeft });
}

QString SmartDirTextUtils::elidedMenuText(const QString &text)
{
    return QFontMetrics(QApplication::font())
            .elidedText(text, Qt::ElideRight, kMenuTextMaxWidth);
}
