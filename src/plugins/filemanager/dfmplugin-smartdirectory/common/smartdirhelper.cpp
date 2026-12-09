// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirhelper.h"

#include <QVariantMap>

DPSMARTDIR_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

inline constexpr char kHomeScheme[] { "smartdirectory-home" };
inline constexpr char kResultScheme[] { "smartdirectory" };
inline constexpr char kIconName[] { "folder-saved-search-symbolic" };

QString SmartDirHelper::resultScheme()
{
    return kResultScheme;
}

QString SmartDirHelper::homeScheme()
{
    return kHomeScheme;
}

QUrl SmartDirHelper::homeRootUrl()
{
    QUrl url;
    url.setScheme(kHomeScheme);
    url.setPath("/");
    return url;
}

QUrl SmartDirHelper::resultRootUrl()
{
    QUrl url;
    url.setScheme(kResultScheme);
    url.setPath("/");
    return url;
}

QUrl SmartDirHelper::resultUrl(const QString &ruleId)
{
    QUrl url = resultRootUrl();
    url.setPath("/" + ruleId);
    return url;
}

QIcon SmartDirHelper::icon()
{
    return QIcon::fromTheme(kIconName);
}

QString SmartDirHelper::iconName()
{
    return kIconName;
}

QString SmartDirHelper::ruleName(const QUrl &url)
{
    if (url.scheme() != kResultScheme)
        return QString();

    // P0: the rule name is displayed as the URL segment, e.g. "smartdirectory:///sd-test" -> "sd-test".
    // It will be replaced with the stored rule name once storage lands in P1.
    QString name = url.path();
    if (name.startsWith('/'))
        name.remove(0, 1);
    return name;
}

bool SmartDirHelper::isHomeUrl(const QUrl &url)
{
    return url.scheme() == kHomeScheme;
}

bool SmartDirHelper::isResultRootUrl(const QUrl &url)
{
    return url.scheme() == kResultScheme
            && (url.path().isEmpty() || url.path() == "/");
}

bool SmartDirHelper::isSmartDirUrl(const QUrl &url)
{
    return isHomeUrl(url) || url.scheme() == kResultScheme;
}

}   // namespace dfmplugin_smartdirectory
