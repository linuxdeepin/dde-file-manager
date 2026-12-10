// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRCARDDATA_H
#define SMARTDIRCARDDATA_H

#include "dfmplugin_smartdirectory_global.h"

#include <QString>
#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

enum class SmartDirCardKind {
    User,
    Preset,
    Invalid
};

struct SmartDirCardData
{
    SmartDirCardKind kind { SmartDirCardKind::User };
    QString id;
    QString displayName;
    QString description;
    QString sourceText;
    QUrl resultUrl;
    QString sourceFile;
    bool pinned { false };
    bool presetAvailable { true };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRCARDDATA_H
