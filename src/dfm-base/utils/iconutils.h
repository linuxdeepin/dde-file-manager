// SPDX-FileCopyrightText: 2023 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ICONUTILS_H
#define ICONUTILS_H

#include <dfm-base/dfm_base_global.h>

#include <DIconButton>
#include <DStyleOption>

#include <QIcon>
#include <QPixmap>

DFMBASE_BEGIN_NAMESPACE

namespace IconUtils {

/*!
 * \class IconLabel
 * \brief 非交互式的图标显示控件，继承自 DIconButton 但屏蔽所有交互效果
 *
 * 该控件用于需要显示主题感知图标但不需要交互的场景。
 * 通过重写事件处理方法为空实现，完全屏蔽鼠标和键盘交互，
 * 同时保留 DIconButton 的主题切换自动更新图标能力。
 */
class IconLabel : public DTK_WIDGET_NAMESPACE::DIconButton
{
    Q_OBJECT

public:
    explicit IconLabel(QWidget *parent = nullptr)
        : DIconButton(parent)
    {
        // 设置为扁平样式，移除按钮装饰
        setFlat(true);
        // 禁止键盘焦点
        setFocusPolicy(Qt::NoFocus);
        // 使用箭头光标
        setCursor(Qt::ArrowCursor);
    }

protected:
    // 重写 initStyleOption，移除悬停和按下状态标志，阻止样式渲染交互效果
    void initStyleOption(DTK_WIDGET_NAMESPACE::DStyleOptionButton *option) const override
    {
        DIconButton::initStyleOption(option);
        // 清除悬停和按下状态标志
        option->state &= ~(QStyle::State_MouseOver | QStyle::State_Sunken);
    }

    // 屏蔽所有鼠标交互事件
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent *) override { }
#else
    void enterEvent(QEvent *) override { }
#endif
    void leaveEvent(QEvent *) override { }
    void mousePressEvent(QMouseEvent *) override { }
    void mouseReleaseEvent(QMouseEvent *) override { }
    void mouseMoveEvent(QMouseEvent *) override { }
    void mouseDoubleClickEvent(QMouseEvent *) override { }
    void keyPressEvent(QKeyEvent *) override { }
};

struct IconStyle
{
    int stroke { 2 };
    int radius { 4 };
    int shadowOffset { 1 };
    int shadowRange { 3 };
};
QPixmap renderIconBackground(const QSize &size, const IconStyle &style = IconStyle {});
QPixmap renderIconBackground(const QSizeF &size, const IconStyle &style = IconStyle {});
QPixmap addShadowToPixmap(const QPixmap &originalPixmap, int shadowOffsetY, qreal blurRadius, qreal shadowOpacity);
IconStyle getIconStyle(int size);
bool shouldSkipThumbnailFrame(const QString &mimeType);

/*!
 * \brief 规范化图标名称：将部分 mime 解析出的图标名映射为主题中实际存在的等价名。
 *
 * 集中维护 deb / rar / htmlhelp / Zoom 等历史兼容映射，供 SyncFileInfo /
 * AsyncFileInfo 共用，避免在两处重复维护同一张表（#6）。
 *
 * \param iconName 经 mime 解析得到的原始图标名
 * \return 映射后的图标名（无需映射时原样返回）
 */
QString normalizeIconName(const QString &iconName);

/*!
 * \brief Generate a HiDPI-aware pixmap from QIcon.
 * Returns a pixmap scaled by the given widget's devicePixelRatio,
 * so it renders crisply on high-DPI screens.
 * \param icon Source QIcon
 * \param size Logical pixel size (e.g. 128x128)
 * \param widget Target widget to read devicePixelRatio from
 */
QPixmap hiDpiPixmap(const QIcon &icon, const QSize &size, const QWidget *widget);

/*!
 * \brief 获取按设备像素渲染的图标位图
 *
 * 部分图标引擎（如 DTK 的 DCI 引擎）不会处理 QIcon::pixmap() 的
 * devicePixelRatio 参数，会返回逻辑尺寸的 1x 位图，在 HiDPI 下绘制时
 * 被平滑放大而模糊。检测到该情况后按设备像素重新请求一次。
 *
 * \param icon 源图标
 * \param size 逻辑像素尺寸
 * \param devicePixelRatio 目标绘制设备的 devicePixelRatio
 */
QPixmap iconPixmap(const QIcon &icon, const QSize &size, qreal devicePixelRatio,
                   QIcon::Mode mode = QIcon::Normal, QIcon::State state = QIcon::Off);
}   // end namespace IconUtils

DFMBASE_END_NAMESPACE

#endif   // ICONUTILS_H
