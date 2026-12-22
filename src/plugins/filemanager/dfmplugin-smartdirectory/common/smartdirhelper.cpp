// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirhelper.h"

#include "query/smartdirpreviewregistry.h"
#include "storage/smartdirstorage.h"

#include <DIconTheme>

#include <QVariantMap>

DPSMARTDIR_USE_NAMESPACE
DGUI_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

inline constexpr char kHomeScheme[] { "smartdirectory-home" };
inline constexpr char kResultScheme[] { "smartdirectory" };
inline constexpr char kIconName[] { "smartdir-symbolic" };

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

QUrl SmartDirHelper::previewUrl(const QString &previewId)
{
    QUrl url = resultRootUrl();
    url.setPath("/" + previewId);
    return url;
}

QIcon SmartDirHelper::icon()
{
    const QIcon icon = DIconTheme::findQIcon(kIconName);
    return icon.isNull() ? QIcon::fromTheme(QStringLiteral("folder-saved-search-symbolic"))
                         : icon;
}

QString SmartDirHelper::iconName()
{
    return kIconName;
}

QString SmartDirHelper::ruleId(const QUrl &url)
{
    if (url.scheme() != kResultScheme)
        return QString();

    QString path = url.path();
    while (path.startsWith(QLatin1Char('/')))
        path.remove(0, 1);
    if (path.isEmpty())
        return QString();

    return path.section(QLatin1Char('/'), 0, 0);
}

QString SmartDirHelper::previewId(const QUrl &url)
{
    return isPreviewUrl(url) ? ruleId(url) : QString();
}

bool SmartDirHelper::isPreviewUrl(const QUrl &url)
{
    return url.scheme() == kResultScheme
            && ruleId(url).startsWith(QLatin1String("preview-"));
}

bool SmartDirHelper::isResultUrl(const QUrl &url)
{
    // Every result page (formal rule or editor preview) is a read-only file
    // view per the product decision; only the home card wall is not.
    return url.scheme() == kResultScheme;
}

QString SmartDirHelper::ruleName(const QUrl &url)
{
    const QString id = ruleId(url);
    if (id.isEmpty())
        return QString();

    if (isPreviewUrl(url)) {
        const QString previewName = SmartDirPreviewRegistry::instance()->name(url);
        return previewName.isEmpty() ? id : previewName;
    }

    // Stored rules take precedence; fall back to the URL segment so a stale
    // pinned entry or a hand-written URL still renders something stable.
    const QString name = SmartDirStorage::instance()->definitionName(id);
    return name.isEmpty() ? id : name;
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
