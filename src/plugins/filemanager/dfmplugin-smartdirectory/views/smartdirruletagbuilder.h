// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRRULETAGBUILDER_H
#define SMARTDIRRULETAGBUILDER_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <QDateTime>
#include <QList>
#include <QString>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirRuleTag
{
    QString iconName;
    QString text;
    QString tooltip;
};

class SmartDirRuleTagBuilder
{
public:
    static QList<SmartDirRuleTag> build(const SmartDirDefinition &definition,
                                        const QDateTime &now = QDateTime::currentDateTime());
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRRULETAGBUILDER_H
