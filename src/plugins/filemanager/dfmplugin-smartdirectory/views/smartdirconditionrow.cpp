// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirconditionrow.h"

#include "common/smartdirtextutils.h"
#include "preset/smartdirpresetprovider.h"
#include "query/smartdirtypeextensions.h"
#include "views/smartdireditormodel.h"

#include <dfm-base/utils/protocolutils.h>

#include <DComboBox>
#include <DLabel>
#include <DLineEdit>
#include <DSpinBox>
#include <DToolButton>

#include <QAction>
#include <QDate>
#include <QCalendarWidget>
#include <QDateEdit>
#include <QDir>
#include <QDoubleValidator>
#include <QEnterEvent>
#include <QFileDialog>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QWidgetAction>
#include <QMouseEvent>
#include <memory>
#include <QPainter>
#include <QResizeEvent>
#include <QRegularExpression>
#include <QSet>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionComboBox>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

namespace {

constexpr int kRoleKind { Qt::UserRole + 1 };
constexpr int kRoleValue { Qt::UserRole + 2 };
constexpr int kKindPlaceholder { -1 };

QStringList splitTokens(const QString &text)
{
    static const QRegularExpression splitter(QStringLiteral("[\\s,;]+"));
    QStringList result;
    for (const QString &part : text.split(splitter, Qt::SkipEmptyParts)) {
        const QString cleaned = part.trimmed();
        if (!cleaned.isEmpty() && !result.contains(cleaned))
            result.append(cleaned);
    }
    return result;
}

QString cleanExtension(const QString &token)
{
    QString cleaned = token.trimmed();
    while (cleaned.startsWith(QLatin1Char('.')))
        cleaned.remove(0, 1);
    cleaned = cleaned.toLower();
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9+_-]+$"));
    if (cleaned.isEmpty() || !valid.match(cleaned).hasMatch())
        return QString();
    return cleaned;
}

bool relativePresetDays(int value)
{
    return value == 7 || value == 14 || value == 30 || value == 60
            || value == 90 || value == 180;
}

QStringList typeExtensionsFor(const QString &type)
{
    return SmartDirTypeExtensions::extensionsFor(type);
}

int indexOfExtensionIgnoreCase(const QStringList &extensions, const QString &extension)
{
    for (int index = 0; index < extensions.size(); ++index) {
        if (extensions.at(index).compare(extension, Qt::CaseInsensitive) == 0)
            return index;
    }
    return -1;
}

void setComboItemEnabled(QComboBox *combo, int index, bool enabled)
{
    if (!combo || index < 0 || index >= combo->count())
        return;
    if (auto *model = qobject_cast<QStandardItemModel *>(combo->model())) {
        if (QStandardItem *item = model->item(index)) {
            Qt::ItemFlags flags = item->flags();
            if (enabled)
                flags |= Qt::ItemIsEnabled | Qt::ItemIsSelectable;
            else
                flags &= ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            item->setFlags(flags);
        }
    }
}

QPalette explicitCalendarPalette(const QPalette &source)
{
    QPalette result(source);
    for (int group = 0; group < QPalette::NColorGroups; ++group) {
        const QPalette::ColorGroup colorGroup = static_cast<QPalette::ColorGroup>(group);
        for (int role = 0; role < QPalette::NColorRoles; ++role) {
            const QPalette::ColorRole colorRole = static_cast<QPalette::ColorRole>(role);
            result.setColor(colorGroup, colorRole, source.color(colorGroup, colorRole));
        }
    }
    return result;
}

void applyCalendarPalette(QDateEdit *edit)
{
    if (!edit)
        return;
    QCalendarWidget *calendar = edit->calendarWidget();
    if (!calendar)
        return;
    const QPalette palette = explicitCalendarPalette(edit->palette());
    QWidget *popup = calendar->parentWidget();
    calendar->setPalette(palette);
    calendar->setAutoFillBackground(true);
    for (QWidget *child : calendar->findChildren<QWidget *>())
        child->setPalette(palette);
    if (popup && popup != calendar) {
        popup->setPalette(palette);
        popup->setAutoFillBackground(true);
        for (QWidget *child : popup->findChildren<QWidget *>())
            child->setPalette(palette);
    }
}

class CalendarPaletteFilter final : public QObject
{
public:
    explicit CalendarPaletteFilter(QDateEdit *edit, QObject *parent = nullptr)
        : QObject(parent)
        , edit(edit)
    {
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        Q_UNUSED(watched)
        if (!edit || applying)
            return QObject::eventFilter(watched, event);

        const QEvent::Type type = event->type();
        if (type == QEvent::Show || type == QEvent::StyleChange
            || type == QEvent::PaletteChange || type == QEvent::Polish) {
            applying = true;
            applyCalendarPalette(edit);
            applying = false;
            QPointer<QDateEdit> guard(edit);
            QTimer::singleShot(0, edit.data(), [guard]() {
                if (guard)
                    applyCalendarPalette(guard.data());
            });
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QPointer<QDateEdit> edit;
    bool applying { false };
};

void prepareCalendarPalette(QDateEdit *edit)
{
    if (!edit)
        return;
    QCalendarWidget *calendar = edit->calendarWidget();
    if (!calendar)
        return;
    applyCalendarPalette(edit);
    auto *filter = new CalendarPaletteFilter(edit, edit);
    edit->installEventFilter(filter);
    calendar->installEventFilter(filter);
    if (QWidget *popup = calendar->parentWidget())
        popup->installEventFilter(filter);
}

QIcon themedIcon(std::initializer_list<const char *> names)
{
    for (const char *name : names) {
        const QIcon icon = QIcon::fromTheme(QString::fromLatin1(name));
        if (!icon.isNull())
            return icon;
    }
    return QIcon();
}

void addMenuHeader(QMenu *menu, const QString &text)
{
    if (!menu)
        return;
    auto *action = new QWidgetAction(menu);
    auto *label = new DLabel(text);
    label->setForegroundRole(DPalette::TextTips);
    label->setContentsMargins(10, 6, 10, 2);
    label->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    action->setDefaultWidget(label);
    action->setEnabled(false);
    menu->addAction(action);
}

class CheckableMenu final : public QMenu
{
public:
    explicit CheckableMenu(QWidget *parent = nullptr)
        : QMenu(parent)
    {
    }

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            QAction *action = actionAt(event->pos());
            if (action && !action->isEnabled()) {
                event->accept();
                return;
            }
            if (action && action->isCheckable()) {
                action->trigger();
                if (QMenu *submenu = action->menu()) {
                    if (!submenu->isVisible()) {
                        const QRect geometry = actionGeometry(action);
                        submenu->popup(mapToGlobal(QPoint(width() - 2, geometry.top())));
                    }
                }
                event->accept();
                return;
            }
        }
        QMenu::mouseReleaseEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter
            || event->key() == Qt::Key_Space) {
            QAction *action = activeAction();
            if (action && action->isEnabled() && action->isCheckable()) {
                action->trigger();
                event->accept();
                return;
            }
        }
        QMenu::keyPressEvent(event);
    }
};

QString formatNumberForUnit(qint64 bytes, double multiplier)
{
    const double value = static_cast<double>(bytes) / multiplier;
    QString text = QString::number(value, 'f', 2);
    while (text.contains(QLatin1Char('.')) && text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

}   // namespace

namespace dfmplugin_smartdirectory {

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
                if (keyEvent->text() == QLatin1String(",")) {
                    Q_EMIT commitRequested();
                    return true;
                }
                if (keyEvent->key() == Qt::Key_Backspace && lineEdit()->text().isEmpty()) {
                    Q_EMIT backspaceOnEmpty();
                    return true;
                }
            } else if (event->type() == QEvent::FocusOut && !text().trimmed().isEmpty()) {
                QTimer::singleShot(0, this, [this]() {
                    if (!text().trimmed().isEmpty())
                        Q_EMIT commitRequested();
                });
            }
        }
        return DLineEdit::eventFilter(watched, event);
    }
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
        painter.setPen(option.palette.color(group, QPalette::ButtonText));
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

    void setDisplayText(const QString &text)
    {
        if (count() == 0)
            addItem(text);
        else
            setItemText(0, text);
        setCurrentIndex(0);
        setAccessibleName(text);
    }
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

SmartDirConditionRow::SmartDirConditionRow(const SmartDirEditorCondition &condition, QWidget *parent)
    : QWidget(parent)
    , data(condition)
{
    setObjectName(QStringLiteral("SmartDirConditionRow"));
    rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(4);

    if (!data.roots.isEmpty())
        locationRecursive = data.roots.first().recursive;

    if (data.dimension == SmartDirEditorDimension::Time
        && data.timeSelected
        && data.time.semantic == SmartDirTimeSemantic::Relative) {
        timeRelativeCustom = !(data.time.durationUnit == SmartDirTimeUnit::Day
                               && relativePresetDays(data.time.durationValue));
    }

    rebuildUi();
}

SmartDirConditionRow::~SmartDirConditionRow()
{
    closeActivePopup();
}

void SmartDirConditionRow::setUsedByOthers(const QSet<SmartDirEditorDimension> &usedDimensions,
                                           const QSet<int> &usedTimeFields)
{
    usedDimensionsByOthers = usedDimensions;
    usedTimeFieldsByOthers = usedTimeFields;
    refreshDimensionCombo();
    refreshTimeFieldCombo();
}

void SmartDirConditionRow::setUnusedTimeFieldProvider(std::function<SmartDirTimeField()> provider)
{
    unusedTimeFieldProvider = std::move(provider);
}

void SmartDirConditionRow::closeActivePopup()
{
    if (activePopup) {
        QWidget *popup = activePopup.data();
        activePopup.clear();
        popup->close();
    }
}

void SmartDirConditionRow::showDeferredMenu(QMenu *menu, QWidget *anchor)
{
    if (!menu || !anchor)
        return;
    activePopup = menu;
    QPointer<QMenu> menuGuard(menu);
    QPointer<QWidget> anchorGuard(anchor);
    QTimer::singleShot(0, this, [this, menuGuard, anchorGuard]() {
        if (!menuGuard || !anchorGuard)
            return;
        if (activePopup != menuGuard)
            return;
        menuGuard->popup(anchorGuard->mapToGlobal(QPoint(0, anchorGuard->height() + 4)));
    });
}

void SmartDirConditionRow::openItemMenu(QComboBox *combo)
{
    if (!combo)
        return;
    closeActivePopup();

    auto *menu = new QMenu(this);
    menu->setObjectName(combo->objectName() + QStringLiteral("Menu"));
    auto *model = qobject_cast<QStandardItemModel *>(combo->model());
    const bool headersForDisabled = (combo == timeValueCombo);

    for (int index = 0; index < combo->count(); ++index) {
        if (headersForDisabled
            && combo->itemData(index, kRoleKind).toInt() == kKindPlaceholder) {
            continue;
        }
        bool enabled = true;
        if (model && model->item(index))
            enabled = model->item(index)->flags() & Qt::ItemIsEnabled;
        const QString text = combo->itemText(index);
        if (!enabled && headersForDisabled) {
            addMenuHeader(menu, text);
            continue;
        }
        QAction *action = menu->addAction(text);
        action->setEnabled(enabled);
        action->setCheckable(true);
        action->setChecked(index == combo->currentIndex());
        connect(action, &QAction::triggered, this, [this, combo, index]() {
            if (combo->currentIndex() != index)
                combo->setCurrentIndex(index);
            QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection,
                                      Q_ARG(int, index));
        });
    }

    connect(menu, &QMenu::aboutToHide, menu, [menu]() { menu->deleteLater(); });
    showDeferredMenu(menu, combo);
}

void SmartDirConditionRow::adjustHeight()
{
    if (bodyWidget)
        bodyWidget->updateGeometry();
    if (bodyLayout)
        bodyLayout->activate();
    if (layout())
        layout()->activate();
    updateGeometry();
}

QSize SmartDirConditionRow::sizeHint() const
{
    if (auto *rowLayout = layout()) {
        const_cast<QLayout *>(rowLayout)->activate();
        const QSize hint = rowLayout->sizeHint();
        return QSize(hint.width(), qMax(30, hint.height()));
    }
    return QWidget::sizeHint();
}

void SmartDirConditionRow::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateSecondaryRowWidths();
}

void SmartDirConditionRow::updateSecondaryRowWidths()
{
    // Secondary rows align with the right edge of the main control: reserve
    // the delete button and the gap before it, but keep the width adaptive.
    constexpr int kDeleteReserve = 36;
    constexpr int kDefaultRowWidth = 400;
    const int rowWidth = testAttribute(Qt::WA_Resized) ? width() : kDefaultRowWidth;
    const int secondaryWidth = qMax(220, rowWidth - kDeleteReserve);
    if (keywordChips)
        keywordChips->setFixedWidth(secondaryWidth);
    if (extensionChips)
        extensionChips->setFixedWidth(secondaryWidth);
    if (extensionRow)
        extensionRow->setFixedWidth(secondaryWidth);
    if (timeFixedRow)
        timeFixedRow->setFixedWidth(secondaryWidth);
    if (timeRelativeRow)
        timeRelativeRow->setFixedWidth(secondaryWidth);
    if (sizeRow)
        sizeRow->setFixedWidth(secondaryWidth);

    if (sizeMinEdit && sizeMaxEdit && sizeDashLabel && sizeUnitCombo) {
        constexpr int kDashWidth = 24;
        constexpr int kGap = 6;
        constexpr int kUnitWidth = 74;
        const bool between = data.sizeOperator == SmartDirSizeOperator::Between;
        const int valueWidth = between
                ? (secondaryWidth - kDashWidth - kGap - kUnitWidth) / 2
                : secondaryWidth - kGap - kUnitWidth;
        const int clampedWidth = qMax(90, valueWidth);
        sizeMinEdit->setFixedWidth(clampedWidth);
        if (between)
            sizeMaxEdit->setFixedWidth(clampedWidth);
    }
}

void SmartDirConditionRow::refreshDimensionCombo()
{
    if (!dimensionCombo)
        return;

    const bool canUseTime = usedTimeFieldsByOthers.size()
            < SmartDirEditorModel::timeFields().size();
    for (int index = 0; index < dimensionCombo->count(); ++index) {
        const auto dimension = static_cast<SmartDirEditorDimension>(
                dimensionCombo->itemData(index).toInt());
        bool enabled = dimension == data.dimension;
        if (!enabled) {
            if (dimension == SmartDirEditorDimension::Time)
                enabled = canUseTime;
            else
                enabled = !usedDimensionsByOthers.contains(dimension);
        }
        setComboItemEnabled(dimensionCombo, index, enabled);
    }
}

void SmartDirConditionRow::refreshTimeFieldCombo()
{
    if (!timeFieldCombo)
        return;

    for (int index = 0; index < timeFieldCombo->count(); ++index) {
        const auto field = static_cast<SmartDirTimeField>(timeFieldCombo->itemData(index).toInt());
        const bool enabled = field == data.time.field
                || !usedTimeFieldsByOthers.contains(static_cast<int>(field));
        setComboItemEnabled(timeFieldCombo, index, enabled);
    }
}

void SmartDirConditionRow::rebuildUi()
{
    closeActivePopup();

    if (bodyWidget) {
        rootLayout->removeWidget(bodyWidget);
        bodyWidget->deleteLater();
    }

    bodyWidget = nullptr;
    bodyLayout = nullptr;
    dimensionCombo = nullptr;
    keywordInput = nullptr;
    keywordChips = nullptr;
    fileTypeTrigger = nullptr;
    extensionRow = nullptr;
    extensionInput = nullptr;
    extensionChips = nullptr;
    timeFieldCombo = nullptr;
    timeValueCombo = nullptr;
    timeFixedRow = nullptr;
    timeRelativeRow = nullptr;
    sizeRow = nullptr;
    startDateEdit = nullptr;
    endDateEdit = nullptr;
    relativeValueSpin = nullptr;
    relativeUnitCombo = nullptr;
    locationTrigger = nullptr;
    locationScopeCombo = nullptr;
    sizeOperatorCombo = nullptr;
    sizeMinEdit = nullptr;
    sizeMaxEdit = nullptr;
    sizeDashLabel = nullptr;
    sizeUnitCombo = nullptr;

    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    bodyWidget = new QWidget(this);
    bodyWidget->setObjectName(QStringLiteral("SmartDirConditionBody"));
    bodyWidget->setAutoFillBackground(false);
    bodyLayout = new QVBoxLayout(bodyWidget);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(6);

    auto *topLine = new QHBoxLayout;
    topLine->setContentsMargins(0, 0, 0, 0);
    topLine->setSpacing(0);

    dimensionCombo = new MenuCombo(bodyWidget);
    dimensionCombo->setObjectName(QStringLiteral("smartDirDimensionCombo"));
    connect(static_cast<MenuCombo *>(dimensionCombo), &MenuCombo::popupRequested, this,
            [this]() { openItemMenu(dimensionCombo); });
    dimensionCombo->setFixedSize(100, 30);
    const QList<SmartDirEditorDimension> dimensions {
        SmartDirEditorDimension::Keyword,
        SmartDirEditorDimension::FileType,
        SmartDirEditorDimension::Time,
        SmartDirEditorDimension::Location,
        SmartDirEditorDimension::Size
    };
    for (SmartDirEditorDimension dimension : dimensions) {
        dimensionCombo->addItem(SmartDirEditorModel::dimensionLabel(dimension),
                                static_cast<int>(dimension));
    }
    dimensionCombo->setCurrentIndex(dimensionCombo->findData(static_cast<int>(data.dimension)));
    connect(dimensionCombo, QOverload<int>::of(&QComboBox::activated), this,
            &SmartDirConditionRow::onDimensionActivated);
    topLine->addWidget(dimensionCombo);

    auto *colon = new DLabel(QStringLiteral("："), bodyWidget);
    colon->setFixedSize(24, 30);
    colon->setAlignment(Qt::AlignCenter);
    topLine->addWidget(colon);

    // The main condition row must be inserted before the builders append
    // their secondary rows (chips, extensions, time range, size inputs).
    bodyLayout->addLayout(topLine);

    switch (data.dimension) {
    case SmartDirEditorDimension::Keyword:
        buildKeywordBody(topLine);
        break;
    case SmartDirEditorDimension::FileType:
        buildFileTypeBody(topLine);
        break;
    case SmartDirEditorDimension::Time:
        buildTimeBody(topLine);
        break;
    case SmartDirEditorDimension::Location:
        buildLocationBody(topLine);
        break;
    case SmartDirEditorDimension::Size:
        buildSizeBody(topLine);
        break;
    }

    topLine->addSpacing(6);
    auto *deleteButton = new DToolButton(bodyWidget);
    deleteButton->setObjectName(QStringLiteral("smartDirDeleteCondition"));
    deleteButton->setAutoRaise(true);
    QIcon deleteIcon = QIcon::fromTheme(QStringLiteral("user-trash-symbolic"));
    if (deleteIcon.isNull())
        deleteIcon = QIcon::fromTheme(QStringLiteral("edit-delete-symbolic"));
    if (deleteIcon.isNull())
        deleteIcon = style()->standardIcon(QStyle::SP_TrashIcon);
    deleteButton->setIcon(deleteIcon);
    deleteButton->setIconSize(QSize(16, 16));
    deleteButton->setFixedSize(30, 30);
    deleteButton->setToolTip(tr("Delete condition"));
    deleteButton->setAccessibleName(tr("Delete condition"));
    connect(deleteButton, &DToolButton::clicked, this, [this]() {
        closeActivePopup();
        Q_EMIT deleteRequested();
    });
    topLine->addWidget(deleteButton, 0, Qt::AlignVCenter);

    rootLayout->addWidget(bodyWidget);
    bodyWidget->show();
    updateSecondaryRowWidths();
    refreshDimensionCombo();
    refreshTimeFieldCombo();
    adjustHeight();
}

void SmartDirConditionRow::onDimensionActivated(int index)
{
    if (index < 0 || !dimensionCombo)
        return;

    const auto newDimension = static_cast<SmartDirEditorDimension>(
            dimensionCombo->itemData(index).toInt());
    if (newDimension == data.dimension)
        return;

    switch (newDimension) {
    case SmartDirEditorDimension::Keyword:
        data = SmartDirEditorCondition::makeKeyword();
        break;
    case SmartDirEditorDimension::FileType:
        data = SmartDirEditorCondition::makeFileType();
        break;
    case SmartDirEditorDimension::Time: {
        SmartDirTimeField field = SmartDirTimeField::Modified;
        if (unusedTimeFieldProvider)
            field = unusedTimeFieldProvider();
        data = SmartDirEditorCondition::makeEmptyTime(field);
        break;
    }
    case SmartDirEditorDimension::Location:
        data = SmartDirEditorCondition::makeLocation();
        locationRecursive = true;
        break;
    case SmartDirEditorDimension::Size:
        data = SmartDirEditorCondition::makeSize();
        break;
    }

    timeRelativeCustom = false;
    rebuildUi();
    Q_EMIT structureChanged();
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::commitPendingInputs()
{
    if (data.dimension == SmartDirEditorDimension::Keyword
        && keywordInput && !keywordInput->text().trimmed().isEmpty()) {
        commitKeywordInput();
    } else if (data.dimension == SmartDirEditorDimension::FileType
               && extensionInput && !extensionInput->text().trimmed().isEmpty()) {
        commitExtensionInput();
    }
}

void SmartDirConditionRow::buildKeywordBody(QHBoxLayout *topLine)
{
    auto *tokenInput = new TokenDLineEdit(bodyWidget);
    keywordInput = tokenInput;
    keywordInput->setObjectName(QStringLiteral("smartDirKeywordInput"));
    keywordInput->setMinimumWidth(120);
    keywordInput->setFixedHeight(30);
    keywordInput->setClearButtonEnabled(false);
    keywordInput->setPlaceholderText(tr("Enter keywords, you can add multiple"));
    topLine->addWidget(keywordInput, 1);
    connect(tokenInput, &TokenDLineEdit::commitRequested, this,
            &SmartDirConditionRow::commitKeywordInput);
    connect(tokenInput, &TokenDLineEdit::backspaceOnEmpty, this,
            &SmartDirConditionRow::removeLastKeyword);
    connect(keywordInput, &DLineEdit::textEdited, this, [this](const QString &) {
        Q_EMIT conditionChanged();
    });

    keywordChips = new ChipBar(bodyWidget);
    keywordChips->setObjectName(QStringLiteral("smartDirKeywordChips"));
    connect(keywordChips, &ChipBar::removeRequested, this, [this](const QString &item) {
        const int index = data.keywords.indexOf(item);
        if (index < 0)
            return;
        data.keywords.removeAt(index);
        updateKeywordChips();
        Q_EMIT conditionChanged();
    });
    bodyLayout->addWidget(keywordChips, 0, Qt::AlignLeft);
    updateKeywordChips();
}

void SmartDirConditionRow::commitKeywordInput()
{
    if (!keywordInput)
        return;
    const QString text = keywordInput->text();
    if (text.trimmed().isEmpty()) {
        keywordInput->clear();
        return;
    }

    bool changed = false;
    for (const QString &token : splitTokens(text)) {
        if (!data.keywords.contains(token)) {
            data.keywords.append(token);
            changed = true;
        }
    }
    keywordInput->clear();
    if (changed) {
        updateKeywordChips();
        Q_EMIT conditionChanged();
    }
}

void SmartDirConditionRow::removeLastKeyword()
{
    if (data.keywords.isEmpty())
        return;
    data.keywords.removeLast();
    updateKeywordChips();
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::updateKeywordChips()
{
    if (keywordChips)
        keywordChips->setItems(data.keywords);
    adjustHeight();
}

void SmartDirConditionRow::buildFileTypeBody(QHBoxLayout *topLine)
{
    fileTypeTrigger = new ComboTrigger(bodyWidget);
    fileTypeTrigger->setObjectName(QStringLiteral("smartDirFileTypeTrigger"));
    fileTypeTrigger->setMinimumWidth(120);
    fileTypeTrigger->setFixedHeight(30);
    topLine->addWidget(fileTypeTrigger, 1);
    connect(fileTypeTrigger, &ComboTrigger::popupRequested, this, [this]() {
        openTypePopup(fileTypeTrigger);
    });
    updateFileTypeTrigger();

    auto *extRow = new QWidget(bodyWidget);
    extRow->setObjectName(QStringLiteral("smartDirExtensionRow"));
    extRow->setAutoFillBackground(false);
    extensionRow = extRow;
    auto *extLayout = new QHBoxLayout(extRow);
    extLayout->setContentsMargins(5, 0, 0, 0);
    extLayout->setSpacing(8);

    auto *extLabel = new DLabel(tr("Custom extensions"), extRow);
    extLabel->setForegroundRole(QPalette::PlaceholderText);
    extLayout->addWidget(extLabel);

    auto *extensionTokenInput = new TokenDLineEdit(extRow);
    extensionInput = extensionTokenInput;
    extensionInput->setObjectName(QStringLiteral("smartDirExtensionInput"));
    extensionInput->setFixedHeight(30);
    extensionInput->setClearButtonEnabled(false);
    extensionInput->setPlaceholderText(tr("Enter extensions such as ofd, md"));
    extLayout->addWidget(extensionInput, 1);
    connect(extensionTokenInput, &TokenDLineEdit::commitRequested, this,
            &SmartDirConditionRow::commitExtensionInput);
    connect(extensionInput, &DLineEdit::textEdited, this, [this](const QString &) {
        Q_EMIT conditionChanged();
    });

    bodyLayout->addWidget(extRow, 0, Qt::AlignLeft);

    extensionChips = new ChipBar(bodyWidget);
    extensionChips->setObjectName(QStringLiteral("smartDirExtensionChips"));
    connect(extensionChips, &ChipBar::removeRequested, this, [this](const QString &item) {
        for (int index = 0; index < data.extensions.size(); ++index) {
            if (data.extensions.at(index).compare(item, Qt::CaseInsensitive) == 0) {
                data.extensions.removeAt(index);
                break;
            }
        }
        updateExtensionChips();
        updateFileTypeTrigger();
        Q_EMIT conditionChanged();
    });
    bodyLayout->addWidget(extensionChips, 0, Qt::AlignLeft);
    updateExtensionChips();
}

void SmartDirConditionRow::updateFileTypeTrigger()
{
    if (!fileTypeTrigger)
        return;

    int partialTypeCount = 0;
    for (auto it = data.typeExtensionSelections.cbegin();
         it != data.typeExtensionSelections.cend(); ++it) {
        if (!data.fileTypes.contains(it.key()) && !it.value().isEmpty())
            ++partialTypeCount;
    }
    const int count = data.fileTypes.size() + partialTypeCount + data.extensions.size();
    const QString text = count == 0 ? tr("Select file types")
                                    : tr("Selected %1 types").arg(count);
    fileTypeTrigger->setDisplayText(text);

    QStringList tooltip;
    for (const QString &type : data.fileTypes)
        tooltip.append(SmartDirEditorModel::typeLabel(type));
    for (auto it = data.typeExtensionSelections.cbegin();
         it != data.typeExtensionSelections.cend(); ++it) {
        if (!data.fileTypes.contains(it.key()) && !it.value().isEmpty()) {
            tooltip.append(QStringLiteral("%1 (%2)")
                                   .arg(SmartDirEditorModel::typeLabel(it.key()),
                                        it.value().join(QStringLiteral(", ")).toUpper()));
        }
    }
    for (const QString &extension : data.extensions)
        tooltip.append(extension.toUpper());
    fileTypeTrigger->setToolTip(SmartDirTextUtils::boundedToolTip(
            tooltip.join(QStringLiteral(", "))));
}

bool SmartDirConditionRow::isFileTypeSelected(const QString &type) const
{
    return data.fileTypes.contains(type)
            || !data.typeExtensionSelections.value(type).isEmpty();
}

void SmartDirConditionRow::setWholeFileType(const QString &type, bool selected)
{
    if (selected) {
        data.typeExtensionSelections.remove(type);
        if (!data.fileTypes.contains(type))
            data.fileTypes.append(type);
    } else {
        data.fileTypes.removeAll(type);
        data.typeExtensionSelections.remove(type);
    }
}

void SmartDirConditionRow::togglePartialExtension(const QString &type, const QString &extension)
{
    const QStringList allExtensions = typeExtensionsFor(type);
    QStringList chosen;
    if (data.fileTypes.contains(type)) {
        data.fileTypes.removeAll(type);
        chosen = { extension };
    } else {
        chosen = data.typeExtensionSelections.value(type);
        const int matchIndex = indexOfExtensionIgnoreCase(chosen, extension);
        if (matchIndex >= 0)
            chosen.removeAt(matchIndex);
        else
            chosen.append(extension);
    }

    QStringList ordered;
    for (const QString &candidate : allExtensions) {
        if (indexOfExtensionIgnoreCase(chosen, candidate) >= 0)
            ordered.append(candidate);
    }
    if (ordered.isEmpty()) {
        data.typeExtensionSelections.remove(type);
    } else if (!allExtensions.isEmpty() && ordered.size() == allExtensions.size()) {
        data.typeExtensionSelections.remove(type);
        if (!data.fileTypes.contains(type))
            data.fileTypes.append(type);
    } else {
        data.typeExtensionSelections.insert(type, ordered);
    }
}

void SmartDirConditionRow::openTypePopup(ComboTrigger *trigger)
{
    if (!trigger)
        return;
    closeActivePopup();

    auto *menu = new CheckableMenu(this);
    menu->setObjectName(QStringLiteral("smartDirFileTypeMenu"));

    struct TypeMenuState
    {
        QHash<QString, QAction *> typeActions;
        QHash<QString, QAction *> selectAllActions;
        QHash<QString, QHash<QString, QAction *>> extensionActions;
        QAction *customAction { nullptr };
        std::function<void()> refresh;
        std::function<void()> commit;
    };
    auto state = std::make_shared<TypeMenuState>();

    state->refresh = [this, state]() {
        for (auto it = state->typeActions.cbegin(); it != state->typeActions.cend(); ++it) {
            const QString &type = it.key();
            const bool full = data.fileTypes.contains(type);
            const QStringList partial = data.typeExtensionSelections.value(type);
            it.value()->setChecked(isFileTypeSelected(type));
            if (QAction *selectAll = state->selectAllActions.value(type))
                selectAll->setChecked(full);
            const QHash<QString, QAction *> extensionActions =
                    state->extensionActions.value(type);
            for (auto extIt = extensionActions.cbegin();
                 extIt != extensionActions.cend(); ++extIt) {
                extIt.value()->setChecked(
                        !full && partial.contains(extIt.key(), Qt::CaseInsensitive));
            }
        }
        if (state->customAction)
            state->customAction->setChecked(data.customExtensionsEnabled);
    };

    state->commit = [this, state]() {
        if (state->refresh)
            state->refresh();
        updateFileTypeTrigger();
        adjustHeight();
        Q_EMIT conditionChanged();
    };

    const auto addTypeAction = [this, menu, state](const QString &type) {
        QAction *action = menu->addAction(SmartDirEditorModel::typeLabel(type));
        action->setCheckable(true);
        state->typeActions.insert(type, action);
        connect(action, &QAction::triggered, this, [this, state, type]() {
            const bool wasSelected = isFileTypeSelected(type);
            setWholeFileType(type, !wasSelected);
            if (state->commit)
                state->commit();
        });

        const QStringList extensions = typeExtensionsFor(type);
        if (extensions.size() <= 1)
            return;

        auto *submenu = new CheckableMenu(menu);
        submenu->setObjectName(QStringLiteral("smartDirFileTypeSubmenu"));
        action->setMenu(submenu);

        QAction *selectAll = submenu->addAction(tr("Select all"));
        selectAll->setCheckable(true);
        state->selectAllActions.insert(type, selectAll);
        connect(selectAll, &QAction::triggered, this, [this, state, type]() {
            const bool wasFull = data.fileTypes.contains(type);
            setWholeFileType(type, !wasFull);
            if (state->commit)
                state->commit();
        });
        submenu->addSeparator();

        const QStringList first = extensions.mid(0, 6);
        const QStringList rest = extensions.mid(6);
        QHash<QString, QAction *> extensionActions;
        const auto addExtensionAction = [this, state, type, &extensionActions](
                                                QMenu *target, const QString &extension) {
            QAction *extensionAction = target->addAction(extension.toUpper());
            extensionAction->setCheckable(true);
            extensionActions.insert(extension, extensionAction);
            connect(extensionAction, &QAction::triggered, this,
                    [this, state, type, extension]() {
                        togglePartialExtension(type, extension);
                        if (state->commit)
                            state->commit();
                    });
        };
        for (const QString &extension : first)
            addExtensionAction(submenu, extension);
        if (!rest.isEmpty()) {
            auto *moreMenu = new CheckableMenu(submenu);
            moreMenu->setObjectName(QStringLiteral("smartDirFileTypeMoreMenu"));
            for (const QString &extension : rest)
                addExtensionAction(moreMenu, extension);
            QAction *moreAction = submenu->addAction(tr("Other"));
            moreAction->setMenu(moreMenu);
        }
        state->extensionActions.insert(type, extensionActions);
    };

    addMenuHeader(menu, tr("File types"));
    for (const QString &type : { QStringLiteral("document"), QStringLiteral("spreadsheet"),
                                 QStringLiteral("presentation"), QStringLiteral("image"),
                                 QStringLiteral("video"), QStringLiteral("audio"),
                                 QStringLiteral("archive"), QStringLiteral("application"),
                                 QStringLiteral("design") }) {
        addTypeAction(type);
    }
    addMenuHeader(menu, tr("Office documents"));
    for (const QString &type : { QStringLiteral("word"), QStringLiteral("pdf"),
                                 QStringLiteral("excel"), QStringLiteral("ppt") }) {
        addTypeAction(type);
    }

    addMenuHeader(menu, tr("Custom extensions"));
    QAction *customAction = menu->addAction(tr("Custom extensions"));
    customAction->setCheckable(true);
    state->customAction = customAction;
    connect(customAction, &QAction::triggered, this, [this, state]() {
        data.customExtensionsEnabled = !data.customExtensionsEnabled;
        if (!data.customExtensionsEnabled) {
            data.extensions.clear();
            if (extensionInput)
                extensionInput->clear();
        }
        updateExtensionChips();
        if (state->commit)
            state->commit();
    });

    state->refresh();
    connect(menu, &QMenu::aboutToHide, menu, [menu]() { menu->deleteLater(); });
    showDeferredMenu(menu, trigger);
}

void SmartDirConditionRow::commitExtensionInput()
{
    if (!extensionInput)
        return;

    const QString text = extensionInput->text();
    if (text.trimmed().isEmpty()) {
        extensionInput->clear();
        return;
    }

    bool changed = false;
    for (const QString &token : splitTokens(text)) {
        const QString cleaned = cleanExtension(token);
        if (cleaned.isEmpty())
            continue;
        if (!data.extensions.contains(cleaned)) {
            data.extensions.append(cleaned);
            changed = true;
        }
    }
    extensionInput->clear();
    if (changed) {
        updateExtensionChips();
        updateFileTypeTrigger();
        Q_EMIT conditionChanged();
    }
}

void SmartDirConditionRow::updateExtensionChips()
{
    QStringList display;
    for (const QString &extension : data.extensions)
        display.append(extension.toUpper());
    if (extensionRow)
        extensionRow->setVisible(data.customExtensionsEnabled);
    if (extensionChips) {
        extensionChips->setItems(display);
        extensionChips->setVisible(data.customExtensionsEnabled && !display.isEmpty());
    }
    adjustHeight();
}

void SmartDirConditionRow::buildTimeBody(QHBoxLayout *topLine)
{
    timeFieldCombo = new MenuCombo(bodyWidget);
    timeFieldCombo->setObjectName(QStringLiteral("smartDirTimeFieldCombo"));
    connect(static_cast<MenuCombo *>(timeFieldCombo), &MenuCombo::popupRequested, this,
            [this]() { openItemMenu(timeFieldCombo); });
    timeFieldCombo->setFixedSize(100, 30);
    for (SmartDirTimeField field : SmartDirEditorModel::timeFields()) {
        timeFieldCombo->addItem(SmartDirEditorModel::timeFieldLabel(field),
                                static_cast<int>(field));
    }
    timeFieldCombo->setCurrentIndex(timeFieldCombo->findData(static_cast<int>(data.time.field)));
    topLine->addWidget(timeFieldCombo);
    connect(timeFieldCombo, QOverload<int>::of(&QComboBox::activated), this,
            &SmartDirConditionRow::onTimeFieldActivated);

    topLine->addSpacing(6);
    timeValueCombo = new MenuCombo(bodyWidget);
    timeValueCombo->setObjectName(QStringLiteral("smartDirTimeValueCombo"));
    connect(static_cast<MenuCombo *>(timeValueCombo), &MenuCombo::popupRequested, this,
            [this]() { openItemMenu(timeValueCombo); });
    timeValueCombo->setMinimumWidth(0);
    timeValueCombo->setFixedHeight(30);
    timeValueCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    timeValueCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    topLine->addWidget(timeValueCombo, 1);
    connect(timeValueCombo, QOverload<int>::of(&QComboBox::activated), this,
            &SmartDirConditionRow::onTimeValueActivated);
    populateTimeValueCombo();

    timeFixedRow = new QWidget(bodyWidget);
    timeFixedRow->setAutoFillBackground(false);
    auto *fixedLayout = new QHBoxLayout(timeFixedRow);
    fixedLayout->setContentsMargins(0, 0, 0, 0);
    fixedLayout->setSpacing(0);
    startDateEdit = new QDateEdit(timeFixedRow);
    startDateEdit->setObjectName(QStringLiteral("smartDirStartDateEdit"));
    startDateEdit->setMinimumWidth(120);
    startDateEdit->setFixedHeight(30);
    startDateEdit->setCalendarPopup(true);
    startDateEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    prepareCalendarPalette(startDateEdit);
    auto *fixedDash = new DLabel(QStringLiteral("–"), timeFixedRow);
    fixedDash->setForegroundRole(QPalette::PlaceholderText);
    fixedDash->setFixedSize(24, 30);
    fixedDash->setAlignment(Qt::AlignCenter);
    endDateEdit = new QDateEdit(timeFixedRow);
    endDateEdit->setObjectName(QStringLiteral("smartDirEndDateEdit"));
    endDateEdit->setMinimumWidth(120);
    endDateEdit->setFixedHeight(30);
    endDateEdit->setCalendarPopup(true);
    endDateEdit->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    prepareCalendarPalette(endDateEdit);
    fixedLayout->addWidget(startDateEdit, 1);
    fixedLayout->addWidget(fixedDash);
    fixedLayout->addWidget(endDateEdit, 1);
    bodyLayout->addWidget(timeFixedRow, 0, Qt::AlignLeft);
    connect(startDateEdit, &QDateEdit::dateChanged, this,
            [this](const QDate &) { updateFixedDateTime(); });
    connect(endDateEdit, &QDateEdit::dateChanged, this,
            [this](const QDate &) { updateFixedDateTime(); });

    timeRelativeRow = new QWidget(bodyWidget);
    timeRelativeRow->setAutoFillBackground(false);
    auto *relativeLayout = new QHBoxLayout(timeRelativeRow);
    relativeLayout->setContentsMargins(0, 0, 0, 0);
    relativeLayout->setSpacing(6);
    auto *lastLabel = new DLabel(tr("Last"), timeRelativeRow);
    relativeLayout->addWidget(lastLabel);
    relativeValueSpin = new DSpinBox(timeRelativeRow);
    relativeValueSpin->setFixedHeight(30);
    relativeValueSpin->setRange(1, 3650);
    relativeLayout->addWidget(relativeValueSpin);
    relativeUnitCombo = new MenuCombo(timeRelativeRow);
    relativeUnitCombo->setFixedHeight(30);
    connect(static_cast<MenuCombo *>(relativeUnitCombo), &MenuCombo::popupRequested, this,
            [this]() { openItemMenu(relativeUnitCombo); });
    relativeUnitCombo->addItem(SmartDirEditorModel::timeUnitLabel(SmartDirTimeUnit::Minute),
                               static_cast<int>(SmartDirTimeUnit::Minute));
    relativeUnitCombo->addItem(SmartDirEditorModel::timeUnitLabel(SmartDirTimeUnit::Hour),
                               static_cast<int>(SmartDirTimeUnit::Hour));
    relativeUnitCombo->addItem(SmartDirEditorModel::timeUnitLabel(SmartDirTimeUnit::Day),
                               static_cast<int>(SmartDirTimeUnit::Day));
    relativeUnitCombo->addItem(SmartDirEditorModel::timeUnitLabel(SmartDirTimeUnit::Week),
                               static_cast<int>(SmartDirTimeUnit::Week));
    relativeUnitCombo->addItem(SmartDirEditorModel::timeUnitLabel(SmartDirTimeUnit::Month),
                               static_cast<int>(SmartDirTimeUnit::Month));
    relativeUnitCombo->addItem(SmartDirEditorModel::timeUnitLabel(SmartDirTimeUnit::Year),
                               static_cast<int>(SmartDirTimeUnit::Year));
    relativeLayout->addWidget(relativeUnitCombo);
    relativeLayout->addStretch(1);
    bodyLayout->addWidget(timeRelativeRow, 0, Qt::AlignLeft);
    connect(relativeValueSpin, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) { updateRelativeFromUi(); });
    connect(relativeUnitCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateRelativeFromUi(); });

    updatingUi = true;
    updateTimeWidgetsFromData();
    updatingUi = false;
    updateTimeSubRows();
}

void SmartDirConditionRow::populateTimeValueCombo()
{
    if (!timeValueCombo)
        return;

    updatingUi = true;
    timeValueCombo->clear();
    int selected = -1;

    const auto addItem = [this](const QString &text, int kind, int value) {
        timeValueCombo->addItem(text);
        const int index = timeValueCombo->count() - 1;
        timeValueCombo->setItemData(index, kind, kRoleKind);
        timeValueCombo->setItemData(index, value, kRoleValue);
        return index;
    };
    const auto addHeader = [this, &addItem](const QString &text) {
        const int index = addItem(text, 0, 0);
        setComboItemEnabled(timeValueCombo, index, false);
        return index;
    };

    const int placeholderIndex = addItem(tr("Select time range"), kKindPlaceholder, 0);
    if (!data.timeSelected)
        selected = placeholderIndex;

    addHeader(tr("Common periods"));
    const QList<SmartDirCalendar> calendars {
        SmartDirCalendar::Today,
        SmartDirCalendar::Yesterday,
        SmartDirCalendar::DayBeforeYesterday,
        SmartDirCalendar::ThisWeek,
        SmartDirCalendar::LastWeek,
        SmartDirCalendar::ThisMonth,
        SmartDirCalendar::LastMonth,
        SmartDirCalendar::ThisYear,
        SmartDirCalendar::LastYear
    };
    for (SmartDirCalendar calendar : calendars) {
        const int index = addItem(SmartDirEditorModel::calendarLabel(calendar), 1,
                                  static_cast<int>(calendar));
        if (data.timeSelected && data.time.semantic == SmartDirTimeSemantic::Calendar
            && data.time.calendar == calendar) {
            selected = index;
        }
    }

    addHeader(tr("Recent N days"));
    for (int days : { 7, 14, 30, 60, 90, 180 }) {
        const int index = addItem(tr("Last %1 days").arg(days), 2, days);
        if (data.timeSelected && data.time.semantic == SmartDirTimeSemantic::Relative
            && !timeRelativeCustom && data.time.durationUnit == SmartDirTimeUnit::Day
            && data.time.durationValue == days) {
            selected = index;
        }
    }
    const int customIndex = addItem(tr("Custom..."), 3, 0);
    if (data.timeSelected && data.time.semantic == SmartDirTimeSemantic::Relative
        && timeRelativeCustom) {
        selected = customIndex;
    }

    addHeader(tr("Specific date"));
    const int fixedIndex = addItem(tr("Specific date..."), 4, 0);
    if (data.timeSelected && data.time.semantic == SmartDirTimeSemantic::Fixed)
        selected = fixedIndex;

    if (selected >= 0)
        timeValueCombo->setCurrentIndex(selected);
    else
        timeValueCombo->setCurrentIndex(placeholderIndex);
    updatingUi = false;
}

void SmartDirConditionRow::onTimeFieldActivated(int index)
{
    if (updatingUi || !timeFieldCombo || index < 0)
        return;
    const auto field = static_cast<SmartDirTimeField>(
            timeFieldCombo->itemData(index).toInt());
    if (field == data.time.field)
        return;
    data.time.field = field;
    Q_EMIT structureChanged();
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::onTimeValueActivated(int index)
{
    if (updatingUi || !timeValueCombo || index < 0)
        return;
    const int kind = timeValueCombo->itemData(index, kRoleKind).toInt();
    const int value = timeValueCombo->itemData(index, kRoleValue).toInt();
    if (kind <= 0)
        return;

    data.timeSelected = true;
    switch (kind) {
    case 1:
        data.time.semantic = SmartDirTimeSemantic::Calendar;
        data.time.calendar = static_cast<SmartDirCalendar>(value);
        timeRelativeCustom = false;
        break;
    case 2:
        data.time.semantic = SmartDirTimeSemantic::Relative;
        data.time.durationValue = value;
        data.time.durationUnit = SmartDirTimeUnit::Day;
        timeRelativeCustom = false;
        break;
    case 3:
        data.time.semantic = SmartDirTimeSemantic::Relative;
        if (data.time.durationValue <= 0)
            data.time.durationValue = 30;
        switch (data.time.durationUnit) {
        case SmartDirTimeUnit::Minute:
        case SmartDirTimeUnit::Hour:
        case SmartDirTimeUnit::Day:
        case SmartDirTimeUnit::Week:
        case SmartDirTimeUnit::Month:
        case SmartDirTimeUnit::Year:
            break;
        }
        if (data.time.durationUnit != SmartDirTimeUnit::Day
            && data.time.durationUnit != SmartDirTimeUnit::Week
            && data.time.durationUnit != SmartDirTimeUnit::Month
            && data.time.durationUnit != SmartDirTimeUnit::Year
            && data.time.durationUnit != SmartDirTimeUnit::Hour
            && data.time.durationUnit != SmartDirTimeUnit::Minute) {
            data.time.durationUnit = SmartDirTimeUnit::Day;
        }
        timeRelativeCustom = true;
        break;
    case 4: {
        data.time.semantic = SmartDirTimeSemantic::Fixed;
        timeRelativeCustom = false;
        if (!data.time.start.isValid() || !data.time.end.isValid()) {
            const QDate today = QDate::currentDate();
            data.time.start = QDateTime(today, QTime(0, 0, 0));
            data.time.end = QDateTime(today, QTime(23, 59, 59, 999));
        }
        break;
    }
    default:
        return;
    }

    // The combo already shows the chosen item; only sync the sub-editors so
    // the combo model is not rebuilt inside its own activated() handler.
    updatingUi = true;
    if (timeFieldCombo) {
        timeFieldCombo->setCurrentIndex(
                timeFieldCombo->findData(static_cast<int>(data.time.field)));
    }
    if (startDateEdit && endDateEdit) {
        const QDate today = QDate::currentDate();
        startDateEdit->setDate(data.time.start.isValid()
                                       ? data.time.start.toLocalTime().date()
                                       : today);
        endDateEdit->setDate(data.time.end.isValid()
                                     ? data.time.end.toLocalTime().date()
                                     : today);
    }
    if (relativeValueSpin) {
        relativeValueSpin->setValue(data.time.durationValue > 0
                                            ? data.time.durationValue
                                            : 30);
    }
    if (relativeUnitCombo) {
        const int unitIndex = relativeUnitCombo->findData(
                static_cast<int>(data.time.durationUnit));
        relativeUnitCombo->setCurrentIndex(unitIndex >= 0 ? unitIndex : 0);
    }
    updatingUi = false;
    updateTimeSubRows();
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::updateTimeWidgetsFromData()
{
    if (!timeValueCombo)
        return;

    populateTimeValueCombo();

    const bool wasUpdating = updatingUi;
    updatingUi = true;
    if (timeFieldCombo) {
        timeFieldCombo->setCurrentIndex(
                timeFieldCombo->findData(static_cast<int>(data.time.field)));
    }
    if (startDateEdit && endDateEdit) {
        const QDate today = QDate::currentDate();
        const QDate startDate = data.time.start.isValid()
                ? data.time.start.toLocalTime().date()
                : today;
        const QDate endDate = data.time.end.isValid()
                ? data.time.end.toLocalTime().date()
                : today;
        startDateEdit->setDate(startDate);
        endDateEdit->setDate(endDate);
    }
    if (relativeValueSpin) {
        relativeValueSpin->setValue(data.time.durationValue > 0
                                            ? data.time.durationValue
                                            : 30);
    }
    if (relativeUnitCombo) {
        const int unitIndex = relativeUnitCombo->findData(
                static_cast<int>(data.time.durationUnit));
        relativeUnitCombo->setCurrentIndex(unitIndex >= 0 ? unitIndex : 0);
    }
    updatingUi = wasUpdating;
}

void SmartDirConditionRow::updateTimeSubRows()
{
    if (timeFixedRow) {
        timeFixedRow->setVisible(data.timeSelected
                                 && data.time.semantic == SmartDirTimeSemantic::Fixed);
    }
    if (timeRelativeRow) {
        timeRelativeRow->setVisible(data.timeSelected
                                    && data.time.semantic == SmartDirTimeSemantic::Relative
                                    && timeRelativeCustom);
    }
    adjustHeight();
}

void SmartDirConditionRow::updateFixedDateTime()
{
    if (updatingUi || !startDateEdit || !endDateEdit)
        return;
    const QDate startDate = startDateEdit->date();
    const QDate endDate = endDateEdit->date();
    data.timeSelected = true;
    data.time.semantic = SmartDirTimeSemantic::Fixed;
    data.time.start = QDateTime(startDate, QTime(0, 0, 0));
    data.time.end = QDateTime(endDate, QTime(23, 59, 59, 999));
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::updateRelativeFromUi()
{
    if (updatingUi || !relativeValueSpin || !relativeUnitCombo)
        return;
    data.timeSelected = true;
    data.time.semantic = SmartDirTimeSemantic::Relative;
    data.time.durationValue = relativeValueSpin->value();
    data.time.durationUnit = static_cast<SmartDirTimeUnit>(
            relativeUnitCombo->currentData().toInt());
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::buildLocationBody(QHBoxLayout *topLine)
{
    locationTrigger = new ComboTrigger(bodyWidget);
    locationTrigger->setObjectName(QStringLiteral("smartDirLocationTrigger"));
    locationTrigger->setMinimumWidth(120);
    locationTrigger->setFixedHeight(30);
    topLine->addWidget(locationTrigger, 1);
    connect(locationTrigger, &ComboTrigger::popupRequested, this, [this]() {
        openLocationPopup(locationTrigger);
    });
    updateLocationTrigger();

    locationScopeCombo = new ButtonCombo(bodyWidget);
    locationScopeCombo->setObjectName(QStringLiteral("smartDirLocationScopeCombo"));
    locationScopeCombo->setFixedSize(74, 30);
    locationScopeCombo->addItem(tr("Include subdirectories"), true);
    locationScopeCombo->addItem(tr("Current folder only"), false);
    topLine->addSpacing(6);
    topLine->addWidget(locationScopeCombo);
    connect(static_cast<MenuCombo *>(locationScopeCombo), &MenuCombo::popupRequested, this,
            [this]() { openItemMenu(locationScopeCombo); });
    connect(locationScopeCombo, QOverload<int>::of(&QComboBox::activated), this,
            &SmartDirConditionRow::onLocationScopeChanged);
    updateLocationScopeCombo();
}

void SmartDirConditionRow::updateLocationScopeCombo()
{
    if (!locationScopeCombo)
        return;
    const bool wasUpdating = updatingUi;
    updatingUi = true;
    const int index = locationScopeCombo->findData(locationRecursive);
    locationScopeCombo->setCurrentIndex(index >= 0 ? index : 0);
    updatingUi = wasUpdating;
}

void SmartDirConditionRow::onLocationScopeChanged(int index)
{
    if (updatingUi || !locationScopeCombo || index < 0)
        return;
    const bool recursive = locationScopeCombo->itemData(index).toBool();
    if (recursive == locationRecursive)
        return;
    locationRecursive = recursive;
    for (SmartDirRoot &root : data.roots)
        root.recursive = recursive;
    Q_EMIT conditionChanged();
}

bool SmartDirConditionRow::locationContains(const QUrl &url) const
{
    const QString path = QDir::cleanPath(url.toLocalFile());
    for (const SmartDirRoot &root : data.roots) {
        if (QDir::cleanPath(root.url.toLocalFile()) == path)
            return true;
    }
    return false;
}

void SmartDirConditionRow::toggleLocationRoot(const QUrl &url)
{
    const QString rawPath = url.toLocalFile();
    if (rawPath.isEmpty())
        return;
    const QString path = QDir::cleanPath(rawPath);
    for (int index = 0; index < data.roots.size(); ++index) {
        if (QDir::cleanPath(data.roots.at(index).url.toLocalFile()) == path) {
            data.roots.removeAt(index);
            updateLocationTrigger();
            Q_EMIT conditionChanged();
            return;
        }
    }
    const QUrl localUrl = QUrl::fromLocalFile(path);
    if (DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMount(localUrl))
        return;
    data.roots.append(SmartDirRoot { localUrl, locationRecursive });
    updateLocationTrigger();
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::updateLocationTrigger()
{
    if (!locationTrigger)
        return;
    if (data.roots.isEmpty()) {
        locationTrigger->setDisplayText(tr("Select location"));
        locationTrigger->setToolTip(QString());
        return;
    }

    const QString first = SmartDirEditorModel::pathLabel(data.roots.first().url);
    const QString text = data.roots.size() > 1
            ? QStringLiteral("%1 +%2").arg(first).arg(data.roots.size() - 1)
            : first;
    locationTrigger->setDisplayText(text);

    QStringList paths;
    for (const SmartDirRoot &root : data.roots)
        paths.append(root.url.toLocalFile());
    locationTrigger->setToolTip(SmartDirTextUtils::boundedToolTip(
            paths.join(QLatin1Char('\n'))));
}

void SmartDirConditionRow::openLocationPopup(ComboTrigger *trigger)
{
    if (!trigger)
        return;
    closeActivePopup();

    const auto pathFor = [](QStandardPaths::StandardLocation location) {
        const QString path = QStandardPaths::writableLocation(location);
        return QDir::cleanPath(path);
    };
    const QString homePath = QDir::cleanPath(QDir::homePath());
    const QString desktopPath = pathFor(QStandardPaths::DesktopLocation);
    const QString downloadsPath = pathFor(QStandardPaths::DownloadLocation);
    const QString documentsPath = pathFor(QStandardPaths::DocumentsLocation);
    const QString picturesPath = pathFor(QStandardPaths::PicturesLocation);
    const QString musicPath = pathFor(QStandardPaths::MusicLocation);
    const QString moviesPath = pathFor(QStandardPaths::MoviesLocation);

    struct Candidate
    {
        QUrl url;
        QString label;
        QIcon icon;
    };
    QList<Candidate> candidates;
    QSet<QString> standardPaths;

    const auto addCandidate = [&candidates, &standardPaths](const QString &path,
                                                            const QIcon &icon) {
        if (path.isEmpty())
            return;
        const QString cleaned = QDir::cleanPath(path);
        if (standardPaths.contains(cleaned))
            return;
        standardPaths.insert(cleaned);
        const QUrl url = QUrl::fromLocalFile(cleaned);
        candidates.append(Candidate { url, SmartDirEditorModel::pathLabel(url), icon });
    };

    addCandidate(homePath, themedIcon({ "user-home-symbolic", "user-home", "go-home" }));
    addCandidate(desktopPath, themedIcon({ "user-desktop-symbolic", "user-desktop",
                                           "computer-symbolic" }));
    addCandidate(downloadsPath, themedIcon({ "folder-downloads-symbolic",
                                             "folder-downloads" }));
    addCandidate(documentsPath, themedIcon({ "folder-documents-symbolic",
                                             "folder-documents" }));
    addCandidate(picturesPath, themedIcon({ "folder-pictures-symbolic",
                                            "folder-pictures" }));
    addCandidate(musicPath, themedIcon({ "folder-music-symbolic", "folder-music" }));
    addCandidate(moviesPath, themedIcon({ "folder-videos-symbolic", "folder-videos" }));

    auto *menu = new CheckableMenu(this);
    menu->setObjectName(QStringLiteral("smartDirLocationMenu"));
    menu->setToolTipsVisible(true);

    const auto addCandidateAction = [this, menu](const Candidate &candidate) {
        QAction *action = menu->addAction(
                candidate.icon,
                SmartDirTextUtils::elidedMenuText(candidate.label));
        action->setCheckable(true);
        action->setChecked(locationContains(candidate.url));
        action->setToolTip(SmartDirTextUtils::boundedToolTip(
                candidate.url.toLocalFile()));
        connect(action, &QAction::triggered, this, [this, action, url = candidate.url]() {
            toggleLocationRoot(url);
            action->setChecked(locationContains(url));
        });
    };

    addMenuHeader(menu, tr("System directories"));
    for (const Candidate &candidate : candidates)
        addCandidateAction(candidate);

    const QList<QUrl> chatDirs = SmartDirPresetProvider::defaultChatReceiveDirs();
    QList<QUrl> weChatDirs;
    QList<QUrl> weComDirs;
    for (const QUrl &url : chatDirs) {
        const QString path = QDir::cleanPath(url.toLocalFile());
        if (path.contains(QLatin1String("WXWork"), Qt::CaseInsensitive))
            weComDirs.append(url);
        else
            weChatDirs.append(url);
    }
    const QIcon chatIcon = themedIcon({ "folder-symbolic", "folder" });
    const auto addChatAction = [this, menu, chatIcon](const QString &label,
                                                      const QList<QUrl> &dirs) {
        QAction *action = menu->addAction(chatIcon, label);
        action->setCheckable(true);
        const auto allSelected = [this, dirs]() {
            if (dirs.isEmpty())
                return false;
            for (const QUrl &url : dirs) {
                if (!locationContains(url))
                    return false;
            }
            return true;
        };
        action->setEnabled(!dirs.isEmpty());
        action->setChecked(allSelected());
        if (dirs.isEmpty()) {
            action->setToolTip(QString());
        } else {
            QStringList paths;
            for (const QUrl &url : dirs)
                paths.append(url.toLocalFile());
            action->setToolTip(SmartDirTextUtils::boundedToolTip(
                    paths.join(QLatin1Char('\n'))));
        }
        connect(action, &QAction::triggered, this, [this, action, dirs]() {
            const bool selected = action->isChecked();
            if (selected) {
                for (const QUrl &url : dirs) {
                    if (!locationContains(url))
                        data.roots.append(SmartDirRoot { url, locationRecursive });
                }
            } else {
                for (const QUrl &url : dirs) {
                    const QString path = QDir::cleanPath(url.toLocalFile());
                    for (int index = data.roots.size() - 1; index >= 0; --index) {
                        if (QDir::cleanPath(data.roots.at(index).url.toLocalFile()) == path)
                            data.roots.removeAt(index);
                    }
                }
            }
            updateLocationTrigger();
            Q_EMIT conditionChanged();
        });
    };

    addMenuHeader(menu, tr("Chat receive directories"));
    addChatAction(tr("WeChat received"), weChatDirs);
    addChatAction(tr("WeCom received"), weComDirs);

    addMenuHeader(menu, tr("Local custom directories"));
    QSet<QString> knownPaths = standardPaths;
    for (const QUrl &url : chatDirs)
        knownPaths.insert(QDir::cleanPath(url.toLocalFile()));
    const QIcon folderIcon = themedIcon({ "folder-symbolic", "folder" });
    for (const SmartDirRoot &root : data.roots) {
        if (!root.url.isLocalFile())
            continue;
        const QString cleaned = QDir::cleanPath(root.url.toLocalFile());
        if (knownPaths.contains(cleaned))
            continue;
        knownPaths.insert(cleaned);
        Candidate candidate { QUrl::fromLocalFile(cleaned),
                              SmartDirEditorModel::pathLabel(root.url),
                              folderIcon };
        addCandidateAction(candidate);
    }

    QAction *browseAction = menu->addAction(
            themedIcon({ "computer-symbolic", "computer", "user-desktop-symbolic" }),
            tr("Select directory"));
    connect(browseAction, &QAction::triggered, this, [this]() {
        closeActivePopup();
        const QString title = tr("Select folder");
        const QString startPath = QDir::homePath();
        // The row may be destroyed while the modal folder picker is running
        // (e.g. an external navigation closes the editor); keep the dialog
        // parentless so Qt never frees the stack-allocated dialog as a child
        // of a transient row, and guard this before touching it afterwards.
        QPointer<SmartDirConditionRow> self(this);
        const QString directory = QFileDialog::getExistingDirectory(
                nullptr, title, startPath);
        if (!self)
            return;
        if (directory.isEmpty())
            return;
        const QUrl url = QUrl::fromLocalFile(QDir::cleanPath(directory));
        if (DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMount(url))
            return;
        if (!locationContains(url)) {
            data.roots.append(SmartDirRoot { url, locationRecursive });
            updateLocationTrigger();
            Q_EMIT conditionChanged();
        }
    });

    connect(menu, &QMenu::aboutToHide, menu, [menu]() { menu->deleteLater(); });
    showDeferredMenu(menu, trigger);
}

void SmartDirConditionRow::buildSizeBody(QHBoxLayout *topLine)
{
    sizeOperatorCombo = new MenuCombo(bodyWidget);
    sizeOperatorCombo->setObjectName(QStringLiteral("smartDirSizeOperatorCombo"));
    connect(static_cast<MenuCombo *>(sizeOperatorCombo), &MenuCombo::popupRequested, this,
            [this]() { openItemMenu(sizeOperatorCombo); });
    sizeOperatorCombo->setMinimumWidth(120);
    sizeOperatorCombo->setFixedHeight(30);
    sizeOperatorCombo->addItem(tr("Greater than"), static_cast<int>(SmartDirSizeOperator::GreaterThan));
    sizeOperatorCombo->addItem(tr("Less than"), static_cast<int>(SmartDirSizeOperator::LessThan));
    sizeOperatorCombo->addItem(tr("Between"), static_cast<int>(SmartDirSizeOperator::Between));
    sizeOperatorCombo->setCurrentIndex(
            sizeOperatorCombo->findData(static_cast<int>(data.sizeOperator)));
    topLine->addWidget(sizeOperatorCombo, 1);
    connect(sizeOperatorCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        if (index < 0)
            return;
        data.sizeOperator = static_cast<SmartDirSizeOperator>(
                sizeOperatorCombo->itemData(index).toInt());
        updateSizeOperatorVisibility();
        updateSizeFromUi();
        Q_EMIT conditionChanged();
    });

    sizeRow = new QWidget(bodyWidget);
    sizeRow->setObjectName(QStringLiteral("smartDirSizeRow"));
    sizeRow->setAutoFillBackground(false);
    auto *sizeLayout = new QHBoxLayout(sizeRow);
    sizeLayout->setContentsMargins(0, 0, 0, 0);
    sizeLayout->setSpacing(0);

    sizeMinEdit = new DLineEdit(sizeRow);
    sizeMinEdit->setObjectName(QStringLiteral("smartDirSizeMin"));
    sizeMinEdit->setMinimumWidth(90);
    sizeMinEdit->setFixedHeight(30);
    sizeMinEdit->setClearButtonEnabled(true);
    sizeMinEdit->setPlaceholderText(tr("Value"));
    sizeMinEdit->lineEdit()->setValidator(new QDoubleValidator(0.0, 1e12, 3, sizeMinEdit));
    sizeLayout->addWidget(sizeMinEdit);
    connect(sizeMinEdit, &DLineEdit::textEdited, this, [this](const QString &) {
        updateSizeFromUi();
        Q_EMIT conditionChanged();
    });

    auto *sizeDash = new DLabel(QStringLiteral("–"), sizeRow);
    sizeDash->setForegroundRole(QPalette::PlaceholderText);
    sizeDashLabel = sizeDash;
    sizeDashLabel->setFixedSize(24, 30);
    sizeDashLabel->setAlignment(Qt::AlignCenter);
    sizeLayout->addWidget(sizeDashLabel);

    sizeMaxEdit = new DLineEdit(sizeRow);
    sizeMaxEdit->setObjectName(QStringLiteral("smartDirSizeMax"));
    sizeMaxEdit->setMinimumWidth(90);
    sizeMaxEdit->setFixedHeight(30);
    sizeMaxEdit->setClearButtonEnabled(true);
    sizeMaxEdit->setPlaceholderText(tr("Upper limit"));
    sizeMaxEdit->lineEdit()->setValidator(new QDoubleValidator(0.0, 1e12, 3, sizeMaxEdit));
    sizeLayout->addWidget(sizeMaxEdit);
    connect(sizeMaxEdit, &DLineEdit::textEdited, this, [this](const QString &) {
        updateSizeFromUi();
        Q_EMIT conditionChanged();
    });

    sizeLayout->addSpacing(6);
    sizeLayout->addStretch(1);
    sizeUnitCombo = new MenuCombo(sizeRow);
    sizeUnitCombo->setObjectName(QStringLiteral("smartDirSizeUnit"));
    connect(static_cast<MenuCombo *>(sizeUnitCombo), &MenuCombo::popupRequested, this,
            [this]() { openItemMenu(sizeUnitCombo); });
    sizeUnitCombo->setFixedSize(74, 30);
    sizeUnitCombo->addItem(QStringLiteral("KB"), 0);
    sizeUnitCombo->addItem(QStringLiteral("MB"), 1);
    sizeUnitCombo->addItem(QStringLiteral("GB"), 2);
    sizeLayout->addWidget(sizeUnitCombo);
    connect(sizeUnitCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
                if (updatingUi)
                    return;
                updateSizeFromUi();
                Q_EMIT conditionChanged();
            });

    bodyLayout->addWidget(sizeRow, 0, Qt::AlignLeft);

    updateSizeWidgetsFromData();
    updateSizeOperatorVisibility();
}

void SmartDirConditionRow::updateSizeOperatorVisibility()
{
    const bool between = data.sizeOperator == SmartDirSizeOperator::Between;
    if (sizeDashLabel)
        sizeDashLabel->setVisible(between);
    if (sizeMaxEdit)
        sizeMaxEdit->setVisible(between);
    if (sizeMinEdit) {
        sizeMinEdit->setPlaceholderText(
                data.sizeOperator == SmartDirSizeOperator::LessThan
                        ? tr("Upper limit")
                        : tr("Value"));
    }
    updateSecondaryRowWidths();
}

void SmartDirConditionRow::updateSizeWidgetsFromData()
{
    if (!sizeOperatorCombo || !sizeUnitCombo || !sizeMinEdit || !sizeMaxEdit)
        return;

    updatingUi = true;
    sizeOperatorCombo->setCurrentIndex(
            sizeOperatorCombo->findData(static_cast<int>(data.sizeOperator)));

    qint64 reference = 0;
    if (data.sizeMax.has_value())
        reference = qMax(reference, data.sizeMax.value());
    if (data.sizeMin.has_value())
        reference = qMax(reference, data.sizeMin.value());

    int unitIndex = 0;
    if (reference >= 1024LL * 1024LL * 1024LL)
        unitIndex = 2;
    else if (reference >= 1024LL * 1024LL)
        unitIndex = 1;
    sizeUnitCombo->setCurrentIndex(unitIndex);

    const QList<double> multipliers { 1024.0, 1024.0 * 1024.0, 1024.0 * 1024.0 * 1024.0 };
    const double multiplier = multipliers.value(unitIndex, 1024.0);
    if (data.sizeOperator == SmartDirSizeOperator::LessThan) {
        sizeMinEdit->setText(data.sizeMax.has_value()
                                     ? formatNumberForUnit(data.sizeMax.value(), multiplier)
                                     : QString());
        sizeMaxEdit->clear();
    } else {
        sizeMinEdit->setText(data.sizeMin.has_value()
                                     ? formatNumberForUnit(data.sizeMin.value(), multiplier)
                                     : QString());
        sizeMaxEdit->setText(data.sizeMax.has_value()
                                     ? formatNumberForUnit(data.sizeMax.value(), multiplier)
                                     : QString());
    }
    updatingUi = false;
}

void SmartDirConditionRow::updateSizeFromUi()
{
    if (updatingUi || !sizeMinEdit || !sizeMaxEdit || !sizeUnitCombo)
        return;

    const QList<double> multipliers { 1024.0, 1024.0 * 1024.0, 1024.0 * 1024.0 * 1024.0 };
    const double multiplier = multipliers.value(sizeUnitCombo->currentIndex(), 1024.0);
    const auto parseValue = [multiplier](const QString &text) -> std::optional<qint64> {
        bool ok = false;
        const double value = text.trimmed().toDouble(&ok);
        if (!ok || value <= 0.0)
            return std::nullopt;
        const qint64 bytes = qRound64(value * multiplier);
        return bytes > 0 ? std::optional<qint64>(bytes) : std::nullopt;
    };

    switch (data.sizeOperator) {
    case SmartDirSizeOperator::GreaterThan:
        data.sizeMin = parseValue(sizeMinEdit->text());
        data.sizeMax.reset();
        data.sizeMinInclusive = false;
        data.sizeMaxInclusive = true;
        break;
    case SmartDirSizeOperator::LessThan:
        data.sizeMin.reset();
        data.sizeMax = parseValue(sizeMinEdit->text());
        data.sizeMinInclusive = true;
        data.sizeMaxInclusive = false;
        break;
    case SmartDirSizeOperator::Between:
        data.sizeMin = parseValue(sizeMinEdit->text());
        data.sizeMax = parseValue(sizeMaxEdit->text());
        data.sizeMinInclusive = true;
        data.sizeMaxInclusive = true;
        break;
    }
}

}   // namespace dfmplugin_smartdirectory

#include "smartdirconditionrow.moc"
