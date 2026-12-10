// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QCoreApplication>

// Translation keys for the bundled preset JSON files. The JSON files are
// installed data, so lupdate cannot extract their strings; this file registers
// them with the same context used by SmartDirPresetProvider.
[[maybe_unused]] static const char *const kPresetTranslationKeys[] {
    QT_TRANSLATE_NOOP("SmartDirPreset", "Spreadsheets"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Excel, CSV and other spreadsheets"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Documents"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Word, text and other documents"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Presentations"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "PowerPoint, ODP and other presentations"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "PDF documents"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "PDF documents"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Screenshots and images"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Screenshots and images"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Chat received files"),
    QT_TRANSLATE_NOOP("SmartDirPreset", "Files received from chat applications")
};
