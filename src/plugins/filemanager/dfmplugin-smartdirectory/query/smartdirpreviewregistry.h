// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRPREVIEWREGISTRY_H
#define SMARTDIRPREVIEWREGISTRY_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <QHash>
#include <QMutex>
#include <QString>
#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

// Runtime-only bridge between the editor's draft rule and the result view.
// Preview URLs are never persisted; the iterator, breadcrumb and rule bar all
// resolve the draft from here while the editor is open.
class SmartDirPreviewRegistry
{
public:
    static SmartDirPreviewRegistry *instance();

    void set(const QUrl &url, const SmartDirDefinition &definition);
    void remove(const QUrl &url);
    bool contains(const QUrl &url) const;
    bool definition(const QUrl &url, SmartDirDefinition *out = nullptr) const;
    QString name(const QUrl &url) const;
    void clear();

private:
    SmartDirPreviewRegistry() = default;

    mutable QMutex mutex;
    QHash<QString, SmartDirDefinition> definitions;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRPREVIEWREGISTRY_H
