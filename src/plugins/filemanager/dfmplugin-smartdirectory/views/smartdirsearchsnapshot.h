// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRSEARCHSNAPSHOT_H
#define SMARTDIRSEARCHSNAPSHOT_H

#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdireditormodel.h"

#include <QVariantMap>

DPSMARTDIR_BEGIN_NAMESPACE

// Maps the versioned snapshot emitted by the search plugin into an editor
// draft. Invalid/missing snapshot parts are logged and skipped; the dialog
// keeps its existing validation and alert flow unchanged.
class SmartDirSearchSnapshotImporter
{
public:
    static SmartDirEditorState import(const QVariantMap &snapshot);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRSEARCHSNAPSHOT_H