// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRTYPEEXTENSIONS_H
#define SMARTDIRTYPEEXTENSIONS_H

#include "dfmplugin_smartdirectory_global.h"

#include <QString>
#include <QStringList>

DPSMARTDIR_BEGIN_NAMESPACE

// Application-layer mapping from smart directory UI file-type categories to
// dfm-search semantic file type rule IDs. Extension lists themselves come
// from dfm-search public API, not from local copies.
namespace SmartDirTypeExtensions {

QStringList knownTypes();
bool containsType(const QString &type);
QStringList extensionsFor(const QString &type);
QStringList normalizeExtensions(const QStringList &extensions);

bool resolve(const QStringList &fileTypes,
             const QStringList &customExtensions,
             QStringList *extensions,
             QString *error = nullptr);

// Map a parsed extension set back to UI file-type categories. An exact
// match wins; otherwise subset matches are used, preferring general
// categories when they are fully covered.
QStringList typesForExtensions(const QStringList &extensions);

}   // namespace SmartDirTypeExtensions

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRTYPEEXTENSIONS_H
