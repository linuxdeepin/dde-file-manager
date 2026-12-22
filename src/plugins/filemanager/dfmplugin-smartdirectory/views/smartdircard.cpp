// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdircard.h"

#include "common/smartdirtextutils.h"

#include <dfm-base/base/application/application.h>

#include <DGuiApplicationHelper>
#include <DDciIcon>
#include <DDciIconPalette>
#include <DPalette>
#include <DPaletteHelper>

#include <QContextMenuEvent>
#include <QEvent>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QHash>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE
DGUI_USE_NAMESPACE

namespace {

// Compact card matching the computer item look: fixed height, capped width,
// rounded white card surface that strengthens on hover/selection like ComputerView.
constexpr int kCardHeight { 104 };
constexpr int kCardRadius { 16 };
constexpr int kCardPadding { 12 };
constexpr int kCardIconSize { 24 };
constexpr int kTagHeight { 16 };
constexpr int kTagRadius { 4 };
constexpr int kTagHorizontalPadding { 6 };
constexpr int kTagFontPixelSize { 10 };

}   // namespace

namespace dfmplugin_smartdirectory {

class SmartDirTagLabel final : public QLabel
{
public:
    explicit SmartDirTagLabel(QWidget *parent = nullptr)
        : QLabel(parent)
    {
        setTextFormat(Qt::PlainText);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setFixedHeight(kTagHeight);
        setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);

        QFont tagFont = font();
        tagFont.setPixelSize(kTagFontPixelSize);
        setFont(tagFont);
    }

    void setAccent(bool value)
    {
        if (accent == value)
            return;
        accent = value;
        update();
    }

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + kTagHorizontalPadding * 2,
                     kTagHeight);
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
        painter.setFont(font());

        const QPalette::ColorGroup group = palette().currentColorGroup();
        const QColor accentColor = palette().color(group, QPalette::Highlight);
        const QColor textColor = palette().color(group, QPalette::Text);

        QColor background = accent ? accentColor : textColor;
        background.setAlphaF(0.05);
        painter.setPen(Qt::NoPen);
        painter.setBrush(background);
        painter.drawRoundedRect(rect(), kTagRadius, kTagRadius);

        QColor foreground = accent ? accentColor : textColor;
        if (!accent)
            foreground.setAlphaF(0.70);
        painter.setPen(foreground);
        const QRect textRect = rect().adjusted(kTagHorizontalPadding, 0,
                                               -kTagHorizontalPadding, 0);
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                         fontMetrics().elidedText(text(), Qt::ElideRight, textRect.width()));
    }

private:
    bool accent { false };
};

}   // namespace dfmplugin_smartdirectory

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

void ElidedLabel::setTextOpacity(qreal opacity)
{
    textOpacity = qBound<qreal>(0.0, opacity, 1.0);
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
    QColor textColor = palette().color(foregroundRole());
    if (textOpacity < 1.0)
        textColor.setAlphaF(textOpacity);
    painter.setPen(textColor);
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

    auto mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(kCardPadding, kCardPadding, kCardPadding, kCardPadding);
    mainLayout->setSpacing(0);

    auto topRow = new QHBoxLayout;
    topRow->setContentsMargins(0, 0, 0, 0);
    topRow->setSpacing(8);

    iconLabel = new QLabel(this);
    iconLabel->setObjectName(QStringLiteral("smartDirCardIcon"));
    iconLabel->setFixedSize(kCardIconSize, kCardIconSize);
    iconLabel->setAlignment(Qt::AlignCenter);
    topRow->addWidget(iconLabel, 0, Qt::AlignVCenter);
    updateCardIcon();

    nameLabel = new ElidedLabel(this);
    QFont nameFont = nameLabel->font();
    nameFont.setPixelSize(QFontInfo(nameFont).pixelSize() + 2);
    nameFont.setWeight(QFont::Medium);
    nameLabel->setFont(nameFont);
    topRow->addWidget(nameLabel, 1, Qt::AlignVCenter);
    mainLayout->addLayout(topRow);
    mainLayout->addSpacing(8);

    descriptionLabel = new ElidedLabel(this);
    descriptionLabel->setObjectName(QStringLiteral("smartDirCardDescription"));
    descriptionLabel->setForegroundRole(QPalette::Text);
    descriptionLabel->setTextOpacity(0.56);
    QFont descriptionFont = descriptionLabel->font();
    descriptionFont.setPixelSize(12);
    descriptionLabel->setFont(descriptionFont);
    mainLayout->addWidget(descriptionLabel);
    mainLayout->addSpacing(7);

    sourceLabel = new SmartDirTagLabel(this);
    sourceLabel->setObjectName(QStringLiteral("smartDirCardTag"));
    mainLayout->addWidget(sourceLabel, 0, Qt::AlignLeft);
    mainLayout->addStretch(1);
}

QString SmartDirCard::iconNameForData(const SmartDirCardData &data)
{
    if (data.kind == SmartDirCardKind::Invalid)
        return QStringLiteral("dialog-warning-symbolic");
    if (data.kind == SmartDirCardKind::User)
        return QStringLiteral("smartdir-card-custom");

    static const QHash<QString, QString> presetIcons {
        { QStringLiteral("preset-spreadsheet"), QStringLiteral("smartdir-card-spreadsheet") },
        { QStringLiteral("preset-document"), QStringLiteral("smartdir-card-document") },
        { QStringLiteral("preset-pdf"), QStringLiteral("smartdir-card-pdf") },
        { QStringLiteral("preset-presentation"), QStringLiteral("smartdir-card-presentation") },
        { QStringLiteral("preset-image"), QStringLiteral("smartdir-card-image") },
        { QStringLiteral("preset-chat"), QStringLiteral("smartdir-card-chat") }
    };
    return presetIcons.value(data.id, QStringLiteral("folder-saved-search-symbolic"));
}

void SmartDirCard::setCardData(const SmartDirCardData &data)
{
    this->data = data;
    nameLabel->setFullText(data.displayName);
    descriptionLabel->setFullText(data.description);
    sourceLabel->setText(data.sourceText);
    sourceLabel->setAccent(data.kind == SmartDirCardKind::User);
    updateCardIcon();

    setAccessibleName(data.displayName);
    setToolTip(SmartDirTextUtils::boundedToolTip(data.displayName));
}

void SmartDirCard::updateCardIcon()
{
    if (!iconLabel)
        return;

    const QString iconName = SmartDirCard::iconNameForData(data);
    const qreal dpr = devicePixelRatioF();
    const bool darkTheme = DGuiApplicationHelper::instance()->themeType()
            == DGuiApplicationHelper::DarkType;
    const DDciIcon::Theme theme = darkTheme ? DDciIcon::Dark : DDciIcon::Light;

    const DDciIcon dciIcon = DDciIcon::fromTheme(iconName);
    if (!dciIcon.isNull()) {
        const DDciIconPalette iconPalette(palette().color(QPalette::Text),
                                          palette().color(QPalette::Window));
        const QPixmap pixmap = dciIcon.pixmap(qMax<qreal>(1.0, dpr), kCardIconSize,
                                              theme, DDciIcon::Normal, iconPalette);
        if (!pixmap.isNull()) {
            iconLabel->setPixmap(pixmap);
            return;
        }
    }

    const QIcon fallback = QIcon::fromTheme(iconName);
    if (!fallback.isNull())
        iconLabel->setPixmap(fallback.pixmap(QSize(kCardIconSize, kCardIconSize), dpr));
    else
        iconLabel->clear();
}

void SmartDirCard::changeEvent(QEvent *event)
{
    if (event && (event->type() == QEvent::PaletteChange
                  || event->type() == QEvent::ApplicationPaletteChange)) {
        updateCardIcon();
    }
    QFrame::changeEvent(event);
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

    // Mirror ComputerItemDelegate::prepareColor: the resting card is the
    // window base surface; hover and selection add a subtle stronger tint.
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QPalette widgetPalette = palette();
    const bool darkTheme = DGuiApplicationHelper::instance()->themeType()
            == DGuiApplicationHelper::DarkType;

    QColor baseColor = widgetPalette.color(QPalette::Base);
    if (selected) {
        baseColor = darkTheme ? DGuiApplicationHelper::adjustColor(baseColor, 0, 0, 8, 0, 0, 0, 0)
                              : baseColor.darker(106);
    } else if (underMouse()) {
        baseColor = darkTheme ? DGuiApplicationHelper::adjustColor(baseColor, 0, 0, 4, 0, 0, 0, 0)
                              : baseColor.darker(103);
    }

    const QRect cardRect = rect().adjusted(1, 1, -1, -1);
    QColor shadowColor = widgetPalette.color(QPalette::Text);
    shadowColor.setAlpha(14);
    painter.setPen(Qt::NoPen);
    painter.setBrush(shadowColor);
    painter.drawRoundedRect(cardRect.translated(0, 1), kCardRadius, kCardRadius);
    painter.setBrush(baseColor);
    painter.drawRoundedRect(cardRect, kCardRadius, kCardRadius);

    if (hasFocus()) {
        QPen focusPen(DPaletteHelper::instance()->palette(this).color(DPalette::Active, DPalette::Highlight));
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
