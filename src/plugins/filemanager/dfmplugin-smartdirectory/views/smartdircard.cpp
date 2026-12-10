// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdircard.h"

#include <DPalette>
#include <QVBoxLayout>
#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStyleOption>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE
DGUI_USE_NAMESPACE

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
    setToolTip(text);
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
    : DFrame(parent)
{
    setFrameRounded(true);
    setBackgroundRole(DPalette::ItemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumHeight(96);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setContextMenuPolicy(Qt::DefaultContextMenu);

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 10, 12, 10);
    layout->setSpacing(4);

    nameLabel = new ElidedLabel(this);
    QFont nameFont = nameLabel->font();
    nameFont.setBold(true);
    nameLabel->setFont(nameFont);

    descriptionLabel = new ElidedLabel(this);
    descriptionLabel->setForegroundRole(QPalette::PlaceholderText);

    sourceLabel = new QLabel(this);
    sourceLabel->setForegroundRole(QPalette::PlaceholderText);
    QFont sourceFont = sourceLabel->font();
    sourceFont.setPointSizeF(qMax(7.0, sourceFont.pointSizeF() - 1));
    sourceLabel->setFont(sourceFont);
    sourceLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    layout->addWidget(nameLabel);
    layout->addWidget(descriptionLabel);
    layout->addStretch(1);
    layout->addWidget(sourceLabel);
}

void SmartDirCard::setCardData(const SmartDirCardData &data)
{
    this->data = data;
    nameLabel->setFullText(data.displayName);
    descriptionLabel->setFullText(data.description);
    sourceLabel->setText(data.sourceText);

    setAccessibleName(data.displayName);
    setToolTip(data.displayName);
}

void SmartDirCard::setSelected(bool selected)
{
    this->selected = selected;
    if (selected)
        QWidget::setBackgroundRole(QPalette::Button);
    else
        DFrame::setBackgroundRole(DPalette::ItemBackground);
}

void SmartDirCard::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        Q_EMIT activated();
        event->accept();
        return;
    }
    DFrame::mouseDoubleClickEvent(event);
}

void SmartDirCard::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        Q_EMIT focused();
        setFocus(Qt::MouseFocusReason);
    }
    DFrame::mousePressEvent(event);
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
        Q_EMIT moveRequested(event->key());
        event->accept();
        return;
    default:
        break;
    }

    DFrame::keyPressEvent(event);
}

void SmartDirCard::focusInEvent(QFocusEvent *event)
{
    Q_EMIT focused();
    DFrame::focusInEvent(event);
}
