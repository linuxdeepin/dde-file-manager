// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIROPERATIONS_H
#define SMARTDIROPERATIONS_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirstorage.h"

DPSMARTDIR_BEGIN_NAMESPACE

// Storage-level facade used by UI layers (P3/P4/P5). It intentionally contains
// no dialogs or user-facing copy; callers map SmartDirError to approved copy.
class SmartDirOperations
{
public:
    static SmartDirOperations *instance();

    const QList<SmartDirDefinition> &userDefinitions();
    const QList<SmartDirDefinition> &presetDefinitions();
    QList<SmartDirDefinition> allDefinitions();
    const SmartDirDefinition *definition(const QString &id);
    QString definitionName(const QString &id);
    QString definitionDescription(const QString &id);
    bool containsDefinition(const QString &id);
    int userRuleFileCount();
    const QList<SmartDirLoadIssue> &loadIssues();
    const QHash<QString, SmartDirPresetAvailability> &presetAvailability();

    SmartDirError save(SmartDirDefinition definition, int expectedRevision,
                       QString *detail = nullptr);
    SmartDirError remove(const QString &id, QString *detail = nullptr);
    SmartDirError removeRuleFile(const QString &filePath, QString *detail = nullptr);

    const SmartDirDisplayState &displayState();
    SmartDirError setPinned(const QString &id, bool pinned, QString *detail = nullptr);
    SmartDirError setPresetHidden(const QString &id, bool hidden, QString *detail = nullptr);
    SmartDirError restoreAllPresets(QString *detail = nullptr);

    const QStringList &exclusions(const QString &id);
    SmartDirError addExclusion(const QString &id, const QString &path, QString *detail = nullptr);
    SmartDirError removeExclusion(const QString &id, const QString &path, QString *detail = nullptr);

private:
    explicit SmartDirOperations() = default;
    SmartDirStorage *storage() const;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIROPERATIONS_H
