// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "iconutils.h"

#include <dfm-base/dfm_global_defines.h>

#include <QPainter>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsScene>
#include <QGraphicsPixmapItem>
#include <QWidget>
#include <QApplication>
#include <QtMath>

DFMBASE_USE_NAMESPACE

QPixmap IconUtils::renderIconBackground(const QSize &size, const IconStyle &style)
{
    QPixmap pm { size };
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHints(p.renderHints() | QPainter::Antialiasing | QPainter::SmoothPixmapTransform, true);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);

    QRect rect { { 0, 0 }, size };
    p.drawRoundedRect(rect, style.radius, style.radius);
    p.end();
    return pm;
}

QPixmap IconUtils::addShadowToPixmap(const QPixmap &originalPixmap, int shadowOffsetY, qreal blurRadius, qreal shadowOpacity)
{
    auto size { originalPixmap.size() };
    size.rwidth() += (2 * blurRadius);
    size.rheight() += (2 * blurRadius);

    QGraphicsDropShadowEffect *shadowEffect { new QGraphicsDropShadowEffect };
    shadowEffect->setBlurRadius(blurRadius);   // 设置模糊半径
    shadowEffect->setColor(QColor(0, 0, 0, int(shadowOpacity * 255)));   // 设置颜色和透明度
    shadowEffect->setOffset(0, shadowOffsetY);   // 设置阴影偏移量

    QGraphicsScene scene;
    QGraphicsPixmapItem pixmapItem(originalPixmap);
    pixmapItem.setGraphicsEffect(shadowEffect);
    scene.addItem(&pixmapItem);

    QPixmap resultPixmap(size);
    resultPixmap.fill(Qt::transparent);
    QPainter painter(&resultPixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    scene.render(&painter, QRectF(), QRectF(-blurRadius, -blurRadius, size.width(), size.height()));

    painter.end();

    delete shadowEffect;
    return resultPixmap;
}

IconUtils::IconStyle IconUtils::getIconStyle(int size)
{
    IconStyle style;
    const int normalizedSize = qMax(0, size);
    // Base ratio from 96px thumbnails:
    // stroke=3 (1/32), radius=6 (1/16), shadowOffset=2 (1/48), shadowRange=4 (1/24).
    style.stroke = qMax(1, normalizedSize / 32);
    style.radius = qMax(1, normalizedSize / 16);
    style.shadowOffset = qMax(1, normalizedSize / 48);
    style.shadowRange = qMax(1, normalizedSize / 24);

    return style;
}

QPixmap IconUtils::renderIconBackground(const QSizeF &size, const IconStyle &style)
{
    QSize pixSize(qRound(size.width()), qRound(size.height()));
    QPixmap pm { pixSize };
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHints(p.renderHints() | QPainter::Antialiasing | QPainter::SmoothPixmapTransform, true);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);

    QRectF rect { { 0, 0 }, size };
    p.drawRoundedRect(rect, style.radius, style.radius);
    p.end();
    return pm;
}

bool IconUtils::shouldSkipThumbnailFrame(const QString &mimeType)
{
    // appimage, uab 不显示缩略图底板
    static const QStringList kExcludedMimes = {
        Global::Mime::kTypeAppAppimage,
        Global::Mime::kTypeAppUab
    };
    return kExcludedMimes.contains(mimeType);
}

QString IconUtils::normalizeIconName(const QString &iconName)
{
    // 历史 mime -> 主题图标名兼容映射，集中维护（#6）
    if (iconName == QLatin1String("application-vnd.debian.binary-package"))
        return QStringLiteral("application-x-deb");
    if (iconName == QLatin1String("application-vnd.rar"))
        return QStringLiteral("application-zip");
    if (iconName == QLatin1String("application-vnd.ms-htmlhelp"))
        return QStringLiteral("chmsee");
    if (iconName == QLatin1String("Zoom.png"))
        return QStringLiteral("application-x-zoom");
    return iconName;
}

QPixmap IconUtils::hiDpiPixmap(const QIcon &icon, const QSize &size, const QWidget *widget)
{
    qreal dpr = widget ? widget->devicePixelRatioF() : qApp->devicePixelRatio();
    QPixmap pix = icon.pixmap(size * dpr);
    pix.setDevicePixelRatio(dpr);
    return pix;
}

QPixmap IconUtils::iconPixmap(const QIcon &icon, const QSize &size, qreal devicePixelRatio,
                              QIcon::Mode mode, QIcon::State state)
{
    if (icon.isNull() || !size.isValid() || size.isEmpty() || devicePixelRatio <= 0)
        return {};

    QPixmap px = icon.pixmap(size, devicePixelRatio, mode, state);
    if (px.isNull() || px.size().isEmpty())
        return {};

    // 部分图标引擎（如 DTK 的 DCI 引擎）不识别 QIcon::pixmap() 的 dpr 参数，
    // 会返回逻辑尺寸的 1x 位图。按设备像素重新请求，避免在 HiDPI 下被平滑放大而模糊。
    if (devicePixelRatio > 1.0
        && px.devicePixelRatio() < devicePixelRatio
        && px.deviceIndependentSize().toSize() == size) {
        const QSize deviceSize(qCeil(size.width() * devicePixelRatio),
                               qCeil(size.height() * devicePixelRatio));
        QPixmap devicePixmap = icon.pixmap(deviceSize, 1.0, mode, state);
        if (!devicePixmap.isNull() && !devicePixmap.size().isEmpty()) {
            devicePixmap.setDevicePixelRatio(devicePixelRatio);
            px = devicePixmap;
        }
    }

    return px;
}
