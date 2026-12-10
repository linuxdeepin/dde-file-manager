// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdiroperations.h"

DPSMARTDIR_USE_NAMESPACE

SmartDirOperations *SmartDirOperations::instance()
{
    static SmartDirOperations ins;
    return &ins;
}

SmartDirStorage *SmartDirOperations::storage() const
{
    return SmartDirStorage::instance();
}

const QList<SmartDirDefinition> &SmartDirOperations::userDefinitions()
{
    return storage()->userDefinitions();
}

const QList<SmartDirDefinition> &SmartDirOperations::presetDefinitions()
{
    return storage()->presetDefinitions();
}

QList<SmartDirDefinition> SmartDirOperations::allDefinitions()
{
    return storage()->allDefinitions();
}

const SmartDirDefinition *SmartDirOperations::definition(const QString &id)
{
    return storage()->definition(id);
}

QString SmartDirOperations::definitionName(const QString &id)
{
    return storage()->definitionName(id);
}

QString SmartDirOperations::definitionDescription(const QString &id)
{
    return storage()->definitionDescription(id);
}

bool SmartDirOperations::containsDefinition(const QString &id)
{
    return storage()->containsDefinition(id);
}

int SmartDirOperations::userRuleFileCount()
{
    return storage()->userRuleFileCount();
}

const QList<SmartDirLoadIssue> &SmartDirOperations::loadIssues()
{
    return storage()->loadIssues();
}

const QHash<QString, SmartDirPresetAvailability> &SmartDirOperations::presetAvailability()
{
    return storage()->presetAvailability();
}

SmartDirError SmartDirOperations::save(SmartDirDefinition definition, int expectedRevision,
                                       QString *detail)
{
    return storage()->saveDefinition(definition, expectedRevision, detail);
}

SmartDirError SmartDirOperations::remove(const QString &id, QString *detail)
{
    return storage()->deleteDefinition(id, detail);
}

SmartDirError SmartDirOperations::removeRuleFile(const QString &filePath, QString *detail)
{
    return storage()->deleteRuleFile(filePath, detail);
}

const SmartDirDisplayState &SmartDirOperations::displayState()
{
    return storage()->displayState();
}

SmartDirError SmartDirOperations::setPinned(const QString &id, bool pinned, QString *detail)
{
    return storage()->setPinned(id, pinned, detail);
}

SmartDirError SmartDirOperations::setPresetHidden(const QString &id, bool hidden, QString *detail)
{
    return storage()->setPresetHidden(id, hidden, detail);
}

SmartDirError SmartDirOperations::restoreAllPresets(QString *detail)
{
    return storage()->restoreAllPresets(detail);
}

const QStringList &SmartDirOperations::exclusions(const QString &id)
{
    return storage()->exclusions(id);
}

SmartDirError SmartDirOperations::addExclusion(const QString &id, const QString &path,
                                               QString *detail)
{
    return storage()->addExclusion(id, path, detail);
}

SmartDirError SmartDirOperations::removeExclusion(const QString &id, const QString &path,
                                                  QString *detail)
{
    return storage()->removeExclusion(id, path, detail);
}
