// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirhomecontrols.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QPainter>
#include <QStyleOptionButton>

DPSMARTDIR_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

namespace {

constexpr int kControlHeight { 30 };
constexpr int kTabRadius { 6 };
constexpr int kTabMinWidth { 48 };
constexpr int kTabHorizontalPadding { 8 };
constexpr int kTabSpacing { 0 };
constexpr int kTabFontPixelSize { 14 };
constexpr int kNewButtonRadius { 6 };
constexpr int kNewButtonFontPixelSize { 14 };
constexpr int kNewButtonLeftPadding { 10 };
constexpr int kNewButtonRightPadding { 16 };
constexpr int kNewButtonPlusSize { 10 };
constexpr int kNewButtonPlusGap { 6 };

QColor withAlpha(const QColor &color, qreal alpha)
{
    QColor result = color;
    result.setAlphaF(alpha);
    return result;
}

}   // namespace

class SmartDirFilterTabs::TabButton final : public QAbstractButton
{
public:
    TabButton(const QString &text, const QString &objectName, QWidget *parent = nullptr)
        : QAbstractButton(parent)
    {
        setText(text);
        setObjectName(objectName);
        setAccessibleName(text);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover, true);
        setFixedHeight(kControlHeight);

        QFont labelFont = font();
        labelFont.setPixelSize(kTabFontPixelSize);
        setFont(labelFont);
    }

    QSize sizeHint() const override
    {
        const int textWidth = fontMetrics().horizontalAdvance(text());
        return QSize(qMax(kTabMinWidth, textWidth + kTabHorizontalPadding * 2),
                     kControlHeight);
    }

    QSize minimumSizeHint() const override
    {
        return sizeHint();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)

        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const QColor textColor = palette().color(palette().currentColorGroup(), QPalette::Text);
        const QColor accentColor = palette().color(palette().currentColorGroup(), QPalette::Highlight);
        const bool enabled = isEnabled();
        const bool checked = isChecked();

        if (checked || underMouse()) {
            QColor background = withAlpha(textColor, checked ? 0.10 : 0.05);
            painter.setPen(Qt::NoPen);
            painter.setBrush(background);
            painter.drawRoundedRect(rect(), kTabRadius, kTabRadius);
        }

        QColor foreground;
        if (!enabled)
            foreground = palette().color(QPalette::Disabled, QPalette::Text);
        else if (checked)
            foreground = accentColor;
        else
            foreground = withAlpha(textColor, 0.70);

        if (hasFocus()) {
            painter.setBrush(Qt::NoBrush);
            QPen focusPen = withAlpha(accentColor, 0.60);
            focusPen.setWidth(1);
            painter.setPen(focusPen);
            painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), kTabRadius - 1, kTabRadius - 1);
        }

        painter.setPen(foreground);
        painter.setFont(font());
        painter.drawText(rect(), Qt::AlignCenter, text());
    }
};

SmartDirFilterTabs::SmartDirFilterTabs(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, false);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setFixedHeight(kControlHeight);

    auto layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(kTabSpacing);

    allButton = new TabButton(tr("All"), QStringLiteral("smartDirFilterAll"), this);
    presetButton = new TabButton(tr("System recommendations"),
                                 QStringLiteral("smartDirFilterPresets"), this);
    mineButton = new TabButton(tr("My directories"),
                               QStringLiteral("smartDirFilterMine"), this);

    layout->addWidget(allButton);
    layout->addWidget(presetButton);
    layout->addWidget(mineButton);

    auto bindTab = [this](TabButton *button, SmartDirHomeFilterMode mode) {
        connect(button, &QAbstractButton::clicked, this, [this, mode]() {
            setMode(mode);
        });
    };
    bindTab(allButton, SmartDirHomeFilterMode::All);
    bindTab(presetButton, SmartDirHomeFilterMode::Presets);
    bindTab(mineButton, SmartDirHomeFilterMode::Mine);

    allButton->setChecked(true);
}

void SmartDirFilterTabs::setMode(SmartDirHomeFilterMode mode)
{
    const bool changed = currentMode != mode;
    currentMode = mode;

    allButton->setChecked(mode == SmartDirHomeFilterMode::All);
    presetButton->setChecked(mode == SmartDirHomeFilterMode::Presets);
    mineButton->setChecked(mode == SmartDirHomeFilterMode::Mine);

    if (changed)
        Q_EMIT modeChanged(mode);
}

QSize SmartDirFilterTabs::sizeHint() const
{
    return QSize(allButton->sizeHint().width() + presetButton->sizeHint().width()
                         + mineButton->sizeHint().width(),
                 kControlHeight);
}

QSize SmartDirFilterTabs::minimumSizeHint() const
{
    return sizeHint();
}

SmartDirNewButton::SmartDirNewButton(QWidget *parent)
    : QPushButton(parent)
{
    setFixedHeight(kControlHeight);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);

    QFont labelFont = font();
    labelFont.setPixelSize(kNewButtonFontPixelSize);
    setFont(labelFont);
}

QSize SmartDirNewButton::sizeHint() const
{
    const int textWidth = fontMetrics().horizontalAdvance(text());
    return QSize(kNewButtonLeftPadding + kNewButtonPlusSize + kNewButtonPlusGap
                         + textWidth + kNewButtonRightPadding,
                 kControlHeight);
}

QSize SmartDirNewButton::minimumSizeHint() const
{
    return sizeHint();
}

void SmartDirNewButton::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);

    QStyleOptionButton option;
    option.initFrom(this);
    option.rect = rect();
    option.text.clear();
    option.icon = QIcon();
    style()->drawControl(QStyle::CE_PushButton, &option, &painter, this);

    const QPalette::ColorGroup colorGroup = isEnabled()
            ? palette().currentColorGroup()
            : QPalette::Disabled;
    QColor foreground = palette().color(colorGroup, QPalette::Highlight);
    if (!isEnabled())
        foreground = palette().color(colorGroup, QPalette::ButtonText);

    const int plusTop = (height() - kNewButtonPlusSize) / 2;
    const QRectF plusRect(kNewButtonLeftPadding + 0.5, plusTop + 0.5,
                          kNewButtonPlusSize - 1.0, kNewButtonPlusSize - 1.0);
    QPen plusPen(foreground, 1.5);
    plusPen.setCapStyle(Qt::RoundCap);
    painter.setPen(plusPen);
    const QPointF center = plusRect.center();
    painter.drawLine(QPointF(center.x(), plusRect.top()),
                     QPointF(center.x(), plusRect.bottom()));
    painter.drawLine(QPointF(plusRect.left(), center.y()),
                     QPointF(plusRect.right(), center.y()));

    const int textLeft = kNewButtonLeftPadding + kNewButtonPlusSize + kNewButtonPlusGap;
    const QRect textRect(textLeft, 0, qMax(0, width() - textLeft - kNewButtonRightPadding),
                         height());
    painter.setPen(foreground);
    painter.setFont(font());
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                     fontMetrics().elidedText(text(), Qt::ElideRight, textRect.width()));
}

}  // namespace dfmplugin_smartdirectory