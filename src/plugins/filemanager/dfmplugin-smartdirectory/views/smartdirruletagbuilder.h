// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRRULETAGBUILDER_H
#define SMARTDIRRULETAGBUILDER_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirRuleTag
{
    QString iconName;
    QString text;          // label surface; may be abbreviated with +N
    QString tooltip;       // complete text for hover
    QStringList details;   // one complete condition per line, used by the +N popup
};

class SmartDirRuleTagBuilder
{
    Q_DECLARE_TR_FUNCTIONS(dfmplugin_smartdirectory::SmartDirRuleBar)

public:
    // Optional: expand a type category (e.g. "document") to the extensions it
    // contains. Kept injectable so the builder stays a pure function in tests.
    using TypeExtensionResolver = std::function<QStringList(const QString &type)>;

    static QList<SmartDirRuleTag> build(const SmartDirDefinition &definition,
                                        const QDateTime &now = QDateTime::currentDateTime(),
                                        const TypeExtensionResolver &typeResolver = {});
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRRULETAGBUILDER_H
