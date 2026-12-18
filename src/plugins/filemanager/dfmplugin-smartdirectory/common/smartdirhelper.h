// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRHELPER_H
#define SMARTDIRHELPER_H

#include "dfmplugin_smartdirectory_global.h"

#include <QIcon>
#include <QString>
#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirHelper final
{
public:
    static QString resultScheme();
    static QString homeScheme();
    static QUrl homeRootUrl();
    static QUrl resultRootUrl();
    static QUrl resultUrl(const QString &ruleId);
    static QUrl previewUrl(const QString &previewId);
    static QIcon icon();
    static QString iconName();
    static QString ruleId(const QUrl &url);
    static QString previewId(const QUrl &url);
    static bool isPreviewUrl(const QUrl &url);
    static bool isResultUrl(const QUrl &url);
    static QString ruleName(const QUrl &url);
    static bool isHomeUrl(const QUrl &url);
    static bool isResultRootUrl(const QUrl &url);
    static bool isSmartDirUrl(const QUrl &url);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRHELPER_H
