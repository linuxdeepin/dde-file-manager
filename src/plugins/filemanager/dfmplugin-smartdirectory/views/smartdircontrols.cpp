// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdircontrols.h"

DPSMARTDIR_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

QPalette explicitCalendarPalette(const QPalette &source)
{
    QPalette result(source);
    for (int group = 0; group < QPalette::NColorGroups; ++group) {
        const QPalette::ColorGroup colorGroup = static_cast<QPalette::ColorGroup>(group);
        for (int role = 0; role < QPalette::NColorRoles; ++role) {
            const QPalette::ColorRole colorRole = static_cast<QPalette::ColorRole>(role);
            result.setColor(colorGroup, colorRole, source.color(colorGroup, colorRole));
        }
    }
    return result;
}

void applyPaletteRecursively(QWidget *root, const QPalette &palette)
{
    if (!root)
        return;
    const QPalette copied = explicitCalendarPalette(palette);
    root->setPalette(copied);
    root->setAutoFillBackground(true);
    for (QWidget *child : root->findChildren<QWidget *>())
        child->setPalette(copied);
}

SizeParseResult parseSizeText(const QString &text, int unitIndex)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return { SizeParseStatus::Empty, 0 };
    static const QRegularExpression pattern(QStringLiteral("^(\\d+)(?:\\.(\\d{1,3}))?$"));
    const QRegularExpressionMatch match = pattern.match(trimmed);
    if (!match.hasMatch())
        return { SizeParseStatus::Zero, 0 };

    const QString intText = match.captured(1);
    const QString fracText = match.captured(2);
    const quint64 multiplier = unitIndex == 0
            ? 1024ULL
            : (unitIndex == 1 ? 1024ULL * 1024ULL : 1024ULL * 1024ULL * 1024ULL);
    const quint64 maxBytes = static_cast<quint64>(std::numeric_limits<qint64>::max());

    bool ok = false;
    const quint64 intPart = intText.toULongLong(&ok);
    if (!ok || intPart > maxBytes / multiplier)
        return { SizeParseStatus::Overflow, 0 };
    quint64 bytes = intPart * multiplier;

    if (!fracText.isEmpty()) {
        quint64 frac = fracText.toULongLong(&ok);
        if (!ok)
            return { SizeParseStatus::Overflow, 0 };
        int digits = fracText.size();
        while (digits < 3) {
            frac *= 10;
            ++digits;
        }
        const quint64 fracBytes = (frac * multiplier + 500) / 1000;
        if (fracBytes > maxBytes - bytes)
            return { SizeParseStatus::Overflow, 0 };
        bytes += fracBytes;
    }

    if (bytes == 0)
        return { SizeParseStatus::Zero, 0 };
    return { SizeParseStatus::Valid, static_cast<qint64>(bytes) };
}

}   // namespace dfmplugin_smartdirectory
