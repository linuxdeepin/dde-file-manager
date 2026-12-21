// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdircard.h"

#include "common/smartdirtextutils.h"

#include <dfm-base/base/application/application.h>

#include <DGuiApplicationHelper>
#include <DPalette>
#include <DPaletteHelper>

#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE
DGUI_USE_NAMESPACE

namespace {

// Compact card matching the computer item look: fixed height, capped width,
// rounded background that only appears on hover/selection like ComputerView.
constexpr int kCardHeight { 104 };
constexpr int kCardRadius { 18 };

}   // namespace

ElidedLabel::ElidedLabel(QWidget *parent)
    : QLabel(parent)
{
    setWordWrap(false);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setMinimumWidth(0);
}

void ElidedLabel::setFullText(const QString &text)
{
    completeText = text;
    setToolTip(SmartDirTextUtils::boundedToolTip(text));
    update();
}

QSize ElidedLabel::sizeHint() const
{
    return QSize(0, fontMetrics().height());
}

void ElidedLabel::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(palette().color(foregroundRole()));
    const QString text = fontMetrics().elidedText(completeText, Qt::ElideRight, width());
    painter.drawText(rect(), alignment() | Qt::TextSingleLine, text);
}

void ElidedLabel::resizeEvent(QResizeEvent *event)
{
    QLabel::resizeEvent(event);
    update();
}

SmartDirCard::SmartDirCard(QWidget *parent)
    : QFrame(parent)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setFixedHeight(kCardHeight);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    setContextMenuPolicy(Qt::DefaultContextMenu);
    setAttribute(Qt::WA_Hover, true);
    setMouseTracking(true);

    auto mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(16, 12, 16, 12);
    mainLayout->setSpacing(12);

    // Icon on the left, text on the right, like a computer item.
    iconLabel = new QLabel(this);
    iconLabel->setFixedSize(32, 32);
    iconLabel->setAlignment(Qt::AlignCenter);
    iconLabel->setPixmap(QIcon::fromTheme(QStringLiteral("folder-saved-search-symbolic"))
                                 .pixmap(32, 32));
    mainLayout->addWidget(iconLabel, 0, Qt::AlignTop);

    auto textLayout = new QVBoxLayout;
    textLayout->setContentsMargins(0, 0, 0, 0);
    textLayout->setSpacing(4);

    nameLabel = new ElidedLabel(this);
    QFont nameFont = nameLabel->font();
    nameFont.setPixelSize(QFontInfo(nameFont).pixelSize() + 2);
    nameFont.setWeight(QFont::Medium);
    nameLabel->setFont(nameFont);

    descriptionLabel = new ElidedLabel(this);
    descriptionLabel->setForegroundRole(QPalette::PlaceholderText);

    sourceLabel = new QLabel(this);
    sourceLabel->setForegroundRole(QPalette::PlaceholderText);
    QFont sourceFont = sourceLabel->font();
    sourceFont.setPointSizeF(qMax(7.0, sourceFont.pointSizeF() - 1));
    sourceLabel->setFont(sourceFont);
    sourceLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    textLayout->addWidget(nameLabel);
    textLayout->addWidget(descriptionLabel);
    textLayout->addStretch(1);
    textLayout->addWidget(sourceLabel, 0, Qt::AlignLeft);

    mainLayout->addLayout(textLayout, 1);
}

void SmartDirCard::setCardData(const SmartDirCardData &data)
{
    this->data = data;
    nameLabel->setFullText(data.displayName);
    descriptionLabel->setFullText(data.description);
    sourceLabel->setText(data.sourceText);

    const QIcon icon = QIcon::fromTheme(data.kind == SmartDirCardKind::Invalid
                                                ? QStringLiteral("dialog-warning-symbolic")
                                                : QStringLiteral("folder-saved-search-symbolic"));
    iconLabel->setPixmap(icon.pixmap(32, 32));

    setAccessibleName(data.displayName);
    setToolTip(SmartDirTextUtils::boundedToolTip(data.displayName));
}

void SmartDirCard::setSelected(bool selected)
{
    if (this->selected == selected)
        return;

    this->selected = selected;
    update();
}

void SmartDirCard::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)

    // Mirror ComputerItemDelegate::prepareColor: base background by default,
    // a lighter/stronger rounded rect on hover and a stronger one when
    // selected, so the card does not look like a permanently filled box.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const DPalette palette = DPaletteHelper::instance()->palette(this);
    QColor baseColor = palette.color(DPalette::Active, DPalette::ItemBackground);

    const bool darkTheme = DGuiApplicationHelper::instance()->themeType()
            == DGuiApplicationHelper::DarkType;

    if (selected) {
        baseColor.setAlpha(qMin(255, baseColor.alpha() + 40));
    } else if (underMouse()) {
        baseColor = darkTheme ? DGuiApplicationHelper::adjustColor(baseColor, 0, 0, 5, 0, 0, 0, 0)
                              : baseColor.lighter();
    }
    // The design keeps a visible card surface at rest; hover and selection only
    // strengthen it (computer items behave the same way).

    painter.setPen(Qt::NoPen);
    painter.setBrush(baseColor);
    painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), kCardRadius, kCardRadius);

    if (hasFocus()) {
        QPen focusPen(palette.color(DPalette::Active, DPalette::Highlight));
        focusPen.setWidth(2);
        painter.setPen(focusPen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(rect().adjusted(2, 2, -2, -2), kCardRadius - 1, kCardRadius - 1);
    }
}

void SmartDirCard::enterEvent(QEnterEvent *event)
{
    QFrame::enterEvent(event);
    update();
}

void SmartDirCard::leaveEvent(QEvent *event)
{
    QFrame::leaveEvent(event);
    update();
}

void SmartDirCard::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        Q_EMIT activated();
        event->accept();
        return;
    }
    QFrame::mouseDoubleClickEvent(event);
}

void SmartDirCard::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        Q_EMIT focused();
        setFocus(Qt::MouseFocusReason);

        // Match ComputerView: single click opens when the user configured
        // "Click" as the open action; double click always opens.
        const int openMode = DFMBASE_NAMESPACE::Application::appAttribute(
                                     DFMBASE_NAMESPACE::Application::kOpenFileMode)
                                     .toInt();
        if (openMode == 0)
            Q_EMIT activated();
    }
    QFrame::mousePressEvent(event);
}

void SmartDirCard::contextMenuEvent(QContextMenuEvent *event)
{
    Q_EMIT menuRequested(event->globalPos());
    event->accept();
}

void SmartDirCard::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        Q_EMIT activated();
        event->accept();
        return;
    case Qt::Key_Menu:
        Q_EMIT menuRequested(mapToGlobal(rect().center()));
        event->accept();
        return;
    case Qt::Key_F10:
        if (event->modifiers() & Qt::ShiftModifier) {
            Q_EMIT menuRequested(mapToGlobal(rect().center()));
            event->accept();
            return;
        }
        break;
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        // Modified arrows are navigation, not focus movement: Ctrl/Alt+Left/
        // Right are back/forward (FileManagerWindowPrivate::processKeyPressEvent)
        // and the home view owns Ctrl+Up/Ctrl+Down. Accepting them here would
        // swallow those shortcuts before they can reach their owner, the same
        // class of bug as BUG370967 in FileView.
        if (event->modifiers() & ~Qt::KeypadModifier)
            break;

        Q_EMIT moveRequested(event->key());
        event->accept();
        return;
    default:
        break;
    }

    QFrame::keyPressEvent(event);
}

void SmartDirCard::focusInEvent(QFocusEvent *event)
{
    Q_EMIT focused();
    update();
    QFrame::focusInEvent(event);
}

void SmartDirCard::focusOutEvent(QFocusEvent *event)
{
    update();
    QFrame::focusOutEvent(event);
}
