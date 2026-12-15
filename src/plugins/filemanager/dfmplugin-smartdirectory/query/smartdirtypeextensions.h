// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRTYPEEXTENSIONS_H
#define SMARTDIRTYPEEXTENSIONS_H

#include "dfmplugin_smartdirectory_global.h"

#include <QHash>
#include <QString>
#include <QStringList>

DPSMARTDIR_BEGIN_NAMESPACE

// Resolves the 13 rule-level file types to extensions by reading the same
// filetype_rules.json used by libdfm6-search. The mapping is data, not a
// second compiled copy of the type rules.
class SmartDirTypeExtensions
{
public:
    explicit SmartDirTypeExtensions(const QString &rulesFilePath = QString());

    bool load(QString *error = nullptr);
    bool isLoaded() const { return loaded; }

    bool resolve(const QStringList &fileTypes,
                 const QStringList &customExtensions,
                 QStringList *extensions,
                 QString *error = nullptr) const;

    QStringList extensionsFor(const QString &type) const;
    bool containsType(const QString &type) const;

    static QStringList knownTypes();
    static QString typeForRuleId(const QString &ruleId);
    static QStringList defaultRuleFilePaths();

private:
    static bool parseRulesFile(const QString &path,
                               QHash<QString, QStringList> *extensions,
                               QString *error);

    QString rulesFilePath;
    QHash<QString, QStringList> extensionMap;
    bool loaded { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRTYPEEXTENSIONS_H
