// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRCONTROLS_H
#define SMARTDIRCONTROLS_H

#include "common/smartdirfieldalert.h"
#include "common/smartdirtextutils.h"
#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <dtkwidget_global.h>

#include <QCalendarWidget>
#include <QColor>
#include <QPalette>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QStringList>
#include <QComboBox>
#include <QDate>
#include <QDoubleSpinBox>
#include <QEnterEvent>
#include <QFocusEvent>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <QValidator>

#include <DComboBox>
#include <DDoubleSpinBox>
#include <DLabel>
#include <DLineEdit>
#include <DSpinBox>

DWIDGET_USE_NAMESPACE

DPSMARTDIR_BEGIN_NAMESPACE

inline constexpr int kRoleKind { Qt::UserRole + 1 };
inline constexpr int kRoleValue { Qt::UserRole + 2 };
inline constexpr int kKindPlaceholder { -1 };

QPalette explicitCalendarPalette(const QPalette &source);
void applyPaletteRecursively(QWidget *root, const QPalette &palette);

enum class SizeParseStatus {
    Empty,
    Zero,
    Overflow,
    Valid
};

struct SizeParseResult
{
    SizeParseStatus status { SizeParseStatus::Empty };
    qint64 bytes { 0 };
};

// Parses the typed number exactly (decimal string, no double round-trip) into
// bytes using the selected unit and rejects values above the qint64 storage
// limit so an out-of-range entry becomes a field alert instead of silently
// collapsing into "greater than 0".

SizeParseResult parseSizeText(const QString &text, int unitIndex);

class TokenDLineEdit : public DLineEdit
{
    Q_OBJECT

public:
    explicit TokenDLineEdit(QWidget *parent = nullptr)
        : DLineEdit(parent)
    {
        lineEdit()->installEventFilter(this);
    }

Q_SIGNALS:
    void commitRequested();
    void backspaceOnEmpty();
    void blurRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == lineEdit()) {
            if (event->type() == QEvent::KeyPress) {
                auto *keyEvent = static_cast<QKeyEvent *>(event);
                if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
                    Q_EMIT commitRequested();
                    return true;
                }
                if (keyEvent->text() == QLatin1String(",")
                    || keyEvent->text() == QStringLiteral("，")
                    || keyEvent->text() == QStringLiteral("、")) {
                    Q_EMIT commitRequested();
                    return true;
                }
                if (keyEvent->key() == Qt::Key_Backspace && lineEdit()->text().isEmpty()) {
                    Q_EMIT backspaceOnEmpty();
                    return true;
                }
            } else if (event->type() == QEvent::FocusOut) {
                QTimer::singleShot(0, this, [this]() { Q_EMIT blurRequested(); });
            }
        }
        return DLineEdit::eventFilter(watched, event);
    }
};

class DaySpinBox : public DSpinBox
{
    Q_OBJECT

public:
    explicit DaySpinBox(QWidget *parent = nullptr)
        : DSpinBox(parent)
    {
        setRange(1, kMaxRelativeDays);
        setValue(30);
        setFixedHeight(30);
        // DTK draws the spin arrows as two separate round buttons beside the
        // field unless the embedded style is enabled; embedded keeps the
        // native up/down arrows inside the field like the design.
        setEnabledEmbedStyle(true);
        lineEdit()->setPlaceholderText(tr("Days"));
        if (auto *inner = findChild<DLineEdit *>())
            inner->setClearButtonEnabled(true);
        lineEdit()->installEventFilter(this);
        connect(lineEdit(), &QLineEdit::textChanged, this, [this](const QString &text) {
            if (!updating)
                Q_EMIT textEdited(text);
        });
    }

    // Raw text as typed: allows empty and out-of-range values so the position-A
    // check can report the 1-kMaxRelativeDays range error instead of the spin box
    // silently clamping them.
    QString rawText() const { return lineEdit()->text().trimmed(); }

    void setRawText(const QString &text)
    {
        lineEdit()->setText(text);
    }

    bool rawValid() const
    {
        const QString text = rawText();
        bool ok = false;
        const int value = text.toInt(&ok);
        return !text.isEmpty() && ok && value >= 1 && value <= kMaxRelativeDays;
    }

    int rawValue() const
    {
        bool ok = false;
        const int value = rawText().toInt(&ok);
        return ok ? value : 0;
    }

    QValidator::State validate(QString &input, int &pos) const override
    {
        Q_UNUSED(pos)
        if (input.isEmpty())
            return QValidator::Intermediate;
        for (const QChar ch : input) {
            if (!ch.isDigit())
                return QValidator::Invalid;
        }
        return QValidator::Acceptable;
    }

    int valueFromText(const QString &text) const override
    {
        bool ok = false;
        const int value = text.toInt(&ok);
        return ok ? value : 0;
    }

    QString textFromValue(int value) const override { return QString::number(value); }

Q_SIGNALS:
    void textEdited(const QString &text);
    void editingFinished();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == lineEdit()) {
            if (event->type() == QEvent::KeyPress) {
                auto *keyEvent = static_cast<QKeyEvent *>(event);
                if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
                    normalizeOnCommit();
                    Q_EMIT editingFinished();
                    return true;
                }
            } else if (event->type() == QEvent::FocusOut) {
                QTimer::singleShot(0, this, [this]() {
                    normalizeOnCommit();
                    Q_EMIT editingFinished();
                });
            }
        }
        return DSpinBox::eventFilter(watched, event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        // Arrow keys keep the spin-box stepping behaviour; character input
        // reaches the line edit and is mirrored through textEdited below.
        QSpinBox::keyPressEvent(event);
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        // Preserve the raw text: QSpinBox would otherwise revert empty or
        // over-range text back to its last valid value and hide the error.
        const QString raw = lineEdit()->text();
        DSpinBox::focusOutEvent(event);
        lineEdit()->setText(raw);
    }

private:
    void normalizeOnCommit()
    {
        if (!rawValid())
            return;
        const int value = rawValue();
        const bool wasUpdating = updating;
        updating = true;
        setValue(value);
        lineEdit()->setText(QString::number(value));
        updating = wasUpdating;
    }

public:
    bool updating { false };
};

class SizeSpinBox : public DDoubleSpinBox
{
    Q_OBJECT

public:
    explicit SizeSpinBox(QWidget *parent = nullptr)
        : DDoubleSpinBox(parent)
    {
        setDecimals(3);
        setRange(0.0, 1e15);
        setValue(0.0);
        setSingleStep(10.0);
        setFixedHeight(30);
        setEnabledEmbedStyle(true);
        if (auto *inner = findChild<DLineEdit *>())
            inner->setClearButtonEnabled(true);
        lineEdit()->installEventFilter(this);
        connect(lineEdit(), &QLineEdit::textChanged, this, [this](const QString &text) {
            if (!updating)
                Q_EMIT textEdited(text);
        });
    }

    // Raw text as typed: accepts empty, zero and over-limit numbers so the
    // position-A check can report them instead of the spin box clamping.
    QString rawText() const { return lineEdit()->text().trimmed(); }
    void setRawText(const QString &text) { lineEdit()->setText(text); }
    void setPlaceholderText(const QString &text) { lineEdit()->setPlaceholderText(text); }

    QValidator::State validate(QString &input, int &pos) const override
    {
        Q_UNUSED(pos)
        if (input.isEmpty())
            return QValidator::Intermediate;
        static const QRegularExpression acceptable(QStringLiteral("^\\d+(\\.\\d{0,3})?$"));
        if (acceptable.match(input).hasMatch())
            return QValidator::Acceptable;
        static const QRegularExpression partial(QStringLiteral("^\\d*\\.?\\d{0,3}$"));
        return partial.match(input).hasMatch() ? QValidator::Intermediate : QValidator::Invalid;
    }

    double valueFromText(const QString &text) const override
    {
        bool ok = false;
        const double value = text.trimmed().toDouble(&ok);
        return ok ? value : 0.0;
    }

    QString textFromValue(double value) const override
    {
        if (value <= 0.0)
            return QString();
        QString text = QString::number(value, 'f', 3);
        while (text.contains(QLatin1Char('.')) && text.endsWith(QLatin1Char('0')))
            text.chop(1);
        if (text.endsWith(QLatin1Char('.')))
            text.chop(1);
        return text;
    }

Q_SIGNALS:
    void textEdited(const QString &text);
    void editingFinished();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == lineEdit()) {
            if (event->type() == QEvent::KeyPress) {
                auto *keyEvent = static_cast<QKeyEvent *>(event);
                if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
                    Q_EMIT editingFinished();
                    return true;
                }
            } else if (event->type() == QEvent::FocusOut) {
                QTimer::singleShot(0, this, [this]() { Q_EMIT editingFinished(); });
            }
        }
        return DDoubleSpinBox::eventFilter(watched, event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        // Native up/down stepping stays with QDoubleSpinBox.
        QDoubleSpinBox::keyPressEvent(event);
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        // Preserve the raw text: QDoubleSpinBox would otherwise revert empty,
        // zero or over-range text back to its last valid value.
        const QString raw = lineEdit()->text();
        DDoubleSpinBox::focusOutEvent(event);
        lineEdit()->setText(raw);
    }

public:
    bool updating { false };
};

class ChipWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ChipWidget(const QString &text, QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setToolTip(SmartDirTextUtils::boundedToolTip(text));
        setAttribute(Qt::WA_Hover, true);
        setAutoFillBackground(false);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(6, 0, 2, 0);
        layout->setSpacing(0);

        auto *label = new DLabel(text, this);
        label->setTextFormat(Qt::PlainText);

        closeButton = new QToolButton(this);
        closeButton->setText(QStringLiteral("×"));
        closeButton->setAutoRaise(true);
        closeButton->setFixedSize(16, 16);
        closeButton->setCursor(Qt::PointingHandCursor);
        closeButton->setToolTip(tr("Remove"));
        closeEffect = new QGraphicsOpacityEffect(closeButton);
        closeEffect->setOpacity(0.0);
        closeButton->setGraphicsEffect(closeEffect);
        connect(closeButton, &QToolButton::clicked, this, [this]() {
            Q_EMIT removeRequested();
        });

        layout->addWidget(label);
        layout->addWidget(closeButton);
        setFixedHeight(22);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        const QSize hint = layout()->sizeHint();
        return QSize(hint.width(), 22);
    }

Q_SIGNALS:
    void removeRequested();

protected:
    void enterEvent(QEnterEvent *event) override
    {
        if (closeEffect)
            closeEffect->setOpacity(1.0);
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        if (closeEffect)
            closeEffect->setOpacity(0.0);
        QWidget::leaveEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QColor color = palette().color(QPalette::Text);
        color.setAlpha(10);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 6, 6);
    }

private:
    QToolButton *closeButton { nullptr };
    QGraphicsOpacityEffect *closeEffect { nullptr };
};

class ChipBar : public QWidget
{
    Q_OBJECT

public:
    explicit ChipBar(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setAutoFillBackground(false);
        layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);
        ellipsis = new DLabel(QStringLiteral("…"), this);
        ellipsis->hide();
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(22);
        hide();
    }

    void setItems(const QStringList &newItems)
    {
        items = newItems;
        for (ChipWidget *chip : chips) {
            layout->removeWidget(chip);
            chip->deleteLater();
        }
        chips.clear();
        while (QLayoutItem *item = layout->takeAt(0))
            delete item;
        ellipsis->hide();

        if (items.isEmpty()) {
            hide();
            return;
        }

        show();
        for (int index = 0; index < items.size(); ++index) {
            const QString item = items.at(index);
            auto *chip = new ChipWidget(item, this);
            connect(chip, &ChipWidget::removeRequested, this, [this, item]() {
                Q_EMIT removeRequested(item);
            });
            chips.append(chip);
            layout->insertWidget(index, chip);
        }
        layout->addWidget(ellipsis);
        layout->addStretch(1);
        ellipsis->setToolTip(SmartDirTextUtils::boundedToolTip(
                items.join(QStringLiteral(", "))));
        relayout();
        QTimer::singleShot(0, this, [this]() { relayout(); });
    }

    QSize sizeHint() const override
    {
        return QSize(100, 22);
    }

Q_SIGNALS:
    void removeRequested(const QString &item);

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        relayout();
    }

private:
    void relayout()
    {
        if (items.isEmpty() || chips.isEmpty())
            return;

        const int available = width() > 0 ? width() : 360;
        int total = 0;
        for (ChipWidget *chip : chips)
            total += chip->sizeHint().width() + layout->spacing();
        if (!chips.isEmpty())
            total -= layout->spacing();

        if (total <= available) {
            for (ChipWidget *chip : chips)
                chip->show();
            ellipsis->hide();
            return;
        }

        const int ellipsisWidth = ellipsis->sizeHint().width() + layout->spacing();
        int used = 0;
        int visible = 0;
        for (ChipWidget *chip : chips) {
            const int chipWidth = chip->sizeHint().width();
            if (visible > 0 && used + chipWidth + layout->spacing() + ellipsisWidth > available)
                break;
            if (visible == 0 && chipWidth + ellipsisWidth > available)
                break;
            chip->show();
            used += chipWidth + layout->spacing();
            ++visible;
        }
        for (int index = visible; index < chips.size(); ++index)
            chips.at(index)->hide();
        ellipsis->show();
    }

    QHBoxLayout *layout { nullptr };
    QLabel *ellipsis { nullptr };
    QList<ChipWidget *> chips;
    QStringList items;
};

class MenuCombo : public DComboBox
{
    Q_OBJECT

public:
    explicit MenuCombo(QWidget *parent = nullptr)
        : DComboBox(parent)
    {
    }

    void showPopup() override
    {
        Q_EMIT popupRequested();
    }

Q_SIGNALS:
    void popupRequested();

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *helpEvent = static_cast<QHelpEvent *>(event);
            const QString displayText = currentText();
            if (!isDisplayTextElided(displayText)) {
                return DComboBox::event(event);
            }
            QToolTip::showText(helpEvent->globalPos(),
                               SmartDirTextUtils::boundedToolTip(displayText), this);
            return true;
        }
        return DComboBox::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            setFocus(Qt::MouseFocusReason);
            event->accept();
            return;
        }
        DComboBox::mousePressEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)
        QStylePainter painter(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);

        const QString text = option.currentText;
        // The combo style reserves a wide icon/padding gutter even when no
        // icon is present. Paint the native control chrome first, then draw
        // the label in a tighter rect so design-width combos keep short
        // labels complete while long values still elide cleanly.
        option.currentText.clear();
        painter.drawComplexControl(QStyle::CC_ComboBox, option);
        SmartDirFieldAlert::paintAlertTint(this, &painter, 8);
        if (text.isEmpty())
            return;

        const QRect editRect = style()->subControlRect(
                QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this);
        QRect textRect = editRect.adjusted(10, 0, -4, 0);
        if (textRect.width() <= 0)
            return;
        if (fontMetrics().horizontalAdvance(text) > textRect.width()) {
            const QRect tightRect = editRect.adjusted(8, 0, 0, 0);
            if (tightRect.width() > textRect.width()
                && fontMetrics().horizontalAdvance(text) <= tightRect.width()) {
                textRect = tightRect;
            }
        }
        const QString shown = fontMetrics().elidedText(
                text, Qt::ElideRight, textRect.width());
        // Follow the palette group from the style option rather than
        // hasFocus(): DTK keeps the same label color when focus moves
        // between sibling widgets and only switches on window activation
        // or the disabled state.
        const QPalette::ColorGroup group = isEnabled()
                ? option.palette.currentColorGroup()
                : QPalette::Disabled;
        const bool placeholderItem = currentIndex() >= 0
                && itemData(currentIndex(), kRoleKind).toInt() == kKindPlaceholder;
        painter.setPen(option.palette.color(
                group, placeholderItem ? QPalette::PlaceholderText : QPalette::ButtonText));
        painter.setFont(font());
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, shown);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            Q_EMIT popupRequested();
            event->accept();
            return;
        }
        DComboBox::mouseReleaseEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Space || event->key() == Qt::Key_Down
            || event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            Q_EMIT popupRequested();
            event->accept();
            return;
        }
        DComboBox::keyPressEvent(event);
    }

private:
    bool isDisplayTextElided(const QString &text) const
    {
        if (text.isEmpty())
            return false;
        QStyleOptionComboBox option;
        initStyleOption(&option);
        option.currentText.clear();
        const QRect editRect = style()->subControlRect(
                QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this);
        const QRect textRect = editRect.adjusted(10, 0, -4, 0);
        if (textRect.width() <= 0)
            return true;
        const int textWidth = fontMetrics().horizontalAdvance(text);
        if (textWidth <= textRect.width())
            return false;
        const QRect tightRect = editRect.adjusted(8, 0, 0, 0);
        return textWidth > tightRect.width();
    }
};

class ComboTrigger : public MenuCombo
{
    Q_OBJECT

public:
    explicit ComboTrigger(QWidget *parent = nullptr)
        : MenuCombo(parent)
    {
        addItem(QString());
        setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    }

    void setDisplayText(const QString &text, bool placeholder = false)
    {
        placeholderText = placeholder;
        if (count() == 0)
            addItem(text);
        else
            setItemText(0, text);
        setCurrentIndex(0);
        setAccessibleName(text);
        update();
    }

    bool isPlaceholder() const { return placeholderText; }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        if (!placeholderText || currentText().isEmpty()) {
            MenuCombo::paintEvent(event);
            return;
        }
        QStylePainter painter(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        const QString text = option.currentText;
        option.currentText.clear();
        painter.drawComplexControl(QStyle::CC_ComboBox, option);
        SmartDirFieldAlert::paintAlertTint(this, &painter, 8);
        const QRect editRect = style()->subControlRect(
                QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, this);
        const QRect textRect = editRect.adjusted(10, 0, -4, 0);
        if (textRect.width() <= 0)
            return;
        const QPalette::ColorGroup group = isEnabled()
                ? option.palette.currentColorGroup()
                : QPalette::Disabled;
        painter.setPen(option.palette.color(group, QPalette::PlaceholderText));
        painter.setFont(font());
        painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                         fontMetrics().elidedText(text, Qt::ElideRight, textRect.width()));
    }

private:
    bool placeholderText { false };
};

class CalendarPopup final : public QFrame
{
    Q_OBJECT

public:
    explicit CalendarPopup(ComboTrigger *anchor, const QDate &initialDate,
                           QWidget *parent = nullptr)
        : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
    {
        setObjectName(QStringLiteral("smartDirCalendarPopup"));
        setFrameShape(QFrame::NoFrame);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(12, 12, 12, 8);
        layout->setSpacing(8);

        calendar = new QCalendarWidget(this);
        calendar->setObjectName(QStringLiteral("smartDirCalendarWidget"));
        calendar->setGridVisible(false);
        calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
        calendar->setSelectedDate(initialDate);
        calendar->setMaximumHeight(220);
        layout->addWidget(calendar);

        auto *footer = new QHBoxLayout;
        footer->setContentsMargins(0, 0, 0, 0);
        footer->setSpacing(8);
        auto *clearButton = new QPushButton(tr("Clear"), this);
        clearButton->setObjectName(QStringLiteral("smartDirCalendarClear"));
        clearButton->setFlat(true);
        auto *todayButton = new QPushButton(tr("Today"), this);
        todayButton->setObjectName(QStringLiteral("smartDirCalendarToday"));
        todayButton->setFlat(true);
        footer->addWidget(clearButton);
        footer->addStretch(1);
        footer->addWidget(todayButton);
        layout->addLayout(footer);

        connect(calendar, &QCalendarWidget::clicked, this, [this](const QDate &date) {
            Q_EMIT dateChosen(date);
            close();
        });
        connect(clearButton, &QPushButton::clicked, this, [this]() {
            Q_EMIT dateChosen(QDate());
            close();
        });
        connect(todayButton, &QPushButton::clicked, this, [this]() {
            Q_EMIT dateChosen(QDate::currentDate());
            close();
        });
        setAttribute(Qt::WA_DeleteOnClose);

        if (anchor) {
            applyPaletteRecursively(this, anchor->palette());
            const QPoint anchorPos = anchor->mapToGlobal(QPoint(0, anchor->height() + 4));
            adjustSize();
            move(anchorPos);
        }
    }

Q_SIGNALS:
    void dateChosen(const QDate &date);

public:
    QCalendarWidget *calendar { nullptr };
};

// Narrow scope selector rendered in the design's button style: centered label,
// no arrow gutter, while keeping combo popup/keyboard behavior from MenuCombo.
class ButtonCombo : public MenuCombo
{
public:
    using MenuCombo::MenuCombo;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        Q_UNUSED(event)
        QPainter painter(this);
        QStyleOptionButton option;
        option.initFrom(this);
        option.rect = rect();
        option.text.clear();
        style()->drawControl(QStyle::CE_PushButton, &option, &painter, this);
        SmartDirFieldAlert::paintAlertTint(this, &painter, 8);

        const QString text = currentText();
        if (text.isEmpty())
            return;
        const QPalette::ColorGroup group = isEnabled()
                ? palette().currentColorGroup()
                : QPalette::Disabled;
        painter.setPen(palette().color(group, QPalette::ButtonText));
        painter.setFont(font());
        painter.drawText(rect().adjusted(4, 0, -4, 0), Qt::AlignCenter,
                         fontMetrics().elidedText(text, Qt::ElideRight, width() - 8));
    }
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRCONTROLS_H
