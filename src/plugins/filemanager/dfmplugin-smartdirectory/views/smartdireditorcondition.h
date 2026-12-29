// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREDITORCONDITION_H
#define SMARTDIREDITORCONDITION_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

DPSMARTDIR_BEGIN_NAMESPACE

enum class SmartDirEditorDimension {
    Keyword,
    FileType,
    Time,
    Location,
    Size
};

enum class SmartDirSizeOperator {
    GreaterThan,
    LessThan,
    Between
};

struct SmartDirEditorCondition
{
    SmartDirEditorDimension dimension { SmartDirEditorDimension::Keyword };

    // Keyword group
    QStringList keywords;

    // File type group (categories and custom extensions stay distinct).
    // A full category lives in fileTypes; a partial suffix selection lives in
    // typeExtensionSelections and is stored as extensions when saved.
    QStringList fileTypes;
    QStringList extensions;
    bool customExtensionsEnabled { false };
    QHash<QString, QStringList> typeExtensionSelections;

    // Time group. timeSelected is false for a freshly added empty row so that
    // it does not take part in preview queries until a range is chosen.
    bool timeSelected { false };
    SmartDirTimeCondition time;

    // Location group
    QList<SmartDirRoot> roots;
    // UI-only invalid location state (network path or missing/inaccessible
    // local directory). Kept out of roots so storage and queries never see an
    // invalid root; the row displays it, marks red and blocks saving.
    bool locationInvalid { false };
    QUrl locationInvalidUrl;
    QString locationInvalidMessage;

    // Size group
    SmartDirSizeOperator sizeOperator { SmartDirSizeOperator::GreaterThan };
    std::optional<qint64> sizeMin;
    std::optional<qint64> sizeMax;
    bool sizeMinInclusive { true };
    bool sizeMaxInclusive { true };
    // Imported search filter's first bucket is [0, 100 KB]; allow the zero
    // lower bound until the user edits this size row.
    bool sizeZeroMinAllowed { false };
    // Unit picked in the size row (0 KB, 1 MB, 2 GB). Fresh rows default to MB;
    // rows holding stored values derive the unit from those bytes.
    int sizeUnitIndex { 1 };

    static SmartDirEditorCondition makeKeyword(const QStringList &keywords = {});
    static SmartDirEditorCondition makeFileType(const QStringList &fileTypes = {},
                                                const QStringList &extensions = {});
    static SmartDirEditorCondition makeTime(const SmartDirTimeCondition &time);
    static SmartDirEditorCondition makeEmptyTime(SmartDirTimeField field);
    static SmartDirEditorCondition makeLocation(const QList<SmartDirRoot> &roots = {});
    static SmartDirEditorCondition makeSize(SmartDirSizeOperator op = SmartDirSizeOperator::GreaterThan);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIREDITORCONDITION_H
