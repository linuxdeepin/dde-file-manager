// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirconditionrow.h"

#include "smartdircontrols.h"

#include "common/smartdirtextutils.h"
#include "query/smartdirtypeextensions.h"
#include "views/smartdireditormodel.h"

#include <dfm-base/utils/protocolutils.h>

#include <DComboBox>
#include <DLabel>
#include <DLineEdit>
#include <DDoubleSpinBox>
#include <DSpinBox>
#include <DToolButton>

#include <QAction>
#include <QDate>
#include <QCalendarWidget>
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
#include <QPushButton>
#include <QFrame>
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

QStringList splitTokens(const QString &text)
{
    static const QRegularExpression splitter(QStringLiteral("[\\s,;，、]+"));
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
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9]+$"));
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

SmartDirConditionRow::SmartDirConditionRow(const SmartDirEditorCondition &condition, QWidget *parent)
    : QWidget(parent), data(condition)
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
        timeRelativeCustom = !relativePresetDays(data.time.durationValue);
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

void SmartDirConditionRow::setFieldIssueHandler(FieldIssueHandler handler)
{
    fieldIssueHandler = std::move(handler);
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
    startDateTrigger = nullptr;
    endDateTrigger = nullptr;
    relativeValueSpin = nullptr;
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

    clearTrackedFieldErrors();
    timeRelativeCustom = false;
    rebuildUi();
    Q_EMIT structureChanged();
    Q_EMIT conditionChanged();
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
    connect(tokenInput, &TokenDLineEdit::blurRequested, this,
            &SmartDirConditionRow::checkKeywordOnBlur);
    connect(keywordInput, &DLineEdit::textEdited, this, [this](const QString &) {
        checkKeywordAfterTyping();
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
        checkKeywordAfterTyping();
        Q_EMIT conditionChanged();
    });
    bodyLayout->addWidget(keywordChips, 0, Qt::AlignLeft);
    updateKeywordChips();
}

QString SmartDirConditionRow::pendingKeywordText() const
{
    return keywordInput ? keywordInput->text().trimmed() : QString();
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
    updateFieldError(QStringLiteral("kw"), keywordInput, QString(), true);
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
    connect(extensionTokenInput, &TokenDLineEdit::blurRequested, this,
            [this]() { checkExtensionOnBlur(); });
    connect(extensionInput, &DLineEdit::textEdited, this, [this](const QString &) {
        checkExtensionAfterTyping();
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
    const QString text = count == 0 ? tr("Select file type")
                                    : tr("Selected %1 types").arg(count);
    fileTypeTrigger->setDisplayText(text, count == 0);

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

bool SmartDirConditionRow::hasAnyTypeSelection() const
{
    if (!data.fileTypes.isEmpty() || !data.extensions.isEmpty())
        return true;
    for (auto it = data.typeExtensionSelections.cbegin();
         it != data.typeExtensionSelections.cend(); ++it) {
        if (!it.value().isEmpty())
            return true;
    }
    return false;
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
        checkTypeAfterSelection();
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
            updateFieldError(QStringLiteral("ext"), extensionInput, QString(), false);
            updateFieldError(QStringLiteral("type"), fileTypeTrigger, QString(), false);
        }
        updateExtensionChips();
        if (state->commit)
            state->commit();
    });

    state->refresh();
    connect(menu, &QMenu::aboutToHide, menu, [menu]() { menu->deleteLater(); });
    showDeferredMenu(menu, trigger);
}

bool SmartDirConditionRow::extensionInputHasIllegalChars(const QString &text) const
{
    if (text.trimmed().isEmpty())
        return false;
    // A dot is only allowed as the extension prefix; every other character
    // must be a letter or digit (separators split tokens, not part of them).
    static const QRegularExpression illegal(QStringLiteral("[^A-Za-z0-9\\s,;，、.]"));
    if (illegal.match(text).hasMatch())
        return true;
    static const QRegularExpression validToken(QStringLiteral("^[A-Za-z0-9]+$"));
    for (const QString &token : splitTokens(text)) {
        QString cleaned = token.trimmed();
        while (cleaned.startsWith(QLatin1Char('.')))
            cleaned.remove(0, 1);
        if (cleaned.isEmpty() || !validToken.match(cleaned).hasMatch())
            return true;
    }
    return false;
}

QString SmartDirConditionRow::pendingExtensionText() const
{
    return extensionInput ? extensionInput->text().trimmed() : QString();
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
    if (extensionInputHasIllegalChars(text)) {
        updateFieldError(QStringLiteral("ext"), extensionInput,
                         tr("Enter a valid extension (letters and digits only)."), true);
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
    updateFieldError(QStringLiteral("ext"), extensionInput, QString(), true);
    updateFieldError(QStringLiteral("type"), fileTypeTrigger, QString(), true);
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

    startDateTrigger = new ComboTrigger(timeFixedRow);
    startDateTrigger->setObjectName(QStringLiteral("smartDirStartDateEdit"));
    startDateTrigger->setMinimumWidth(120);
    startDateTrigger->setFixedHeight(30);
    startDateTrigger->setToolTip(tr("Start date"));
    fixedLayout->addWidget(startDateTrigger, 1);

    auto *fixedDash = new DLabel(QStringLiteral("–"), timeFixedRow);
    fixedDash->setForegroundRole(QPalette::PlaceholderText);
    fixedDash->setFixedSize(24, 30);
    fixedDash->setAlignment(Qt::AlignCenter);
    fixedLayout->addWidget(fixedDash);

    endDateTrigger = new ComboTrigger(timeFixedRow);
    endDateTrigger->setObjectName(QStringLiteral("smartDirEndDateEdit"));
    endDateTrigger->setMinimumWidth(120);
    endDateTrigger->setFixedHeight(30);
    endDateTrigger->setToolTip(tr("End date"));
    fixedLayout->addWidget(endDateTrigger, 1);

    bodyLayout->addWidget(timeFixedRow, 0, Qt::AlignLeft);
    connect(startDateTrigger, &ComboTrigger::popupRequested, this,
            [this]() { openDatePopup(startDateTrigger, true); });
    connect(endDateTrigger, &ComboTrigger::popupRequested, this,
            [this]() { openDatePopup(endDateTrigger, false); });

    timeRelativeRow = new QWidget(bodyWidget);
    timeRelativeRow->setAutoFillBackground(false);
    auto *relativeLayout = new QHBoxLayout(timeRelativeRow);
    relativeLayout->setContentsMargins(0, 0, 0, 0);
    relativeLayout->setSpacing(6);
    auto *lastLabel = new DLabel(tr("Last"), timeRelativeRow);
    relativeLayout->addWidget(lastLabel);
    auto *daySpin = new DaySpinBox(timeRelativeRow);
    daySpin->setObjectName(QStringLiteral("smartDirTimeDaysSpin"));
    relativeValueSpin = daySpin;
    daySpin->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    relativeLayout->addWidget(daySpin, 1);
    auto *daySuffix = new DLabel(tr("days"), timeRelativeRow);
    relativeLayout->addWidget(daySuffix);
    bodyLayout->addWidget(timeRelativeRow, 0, Qt::AlignLeft);
    connect(daySpin, &DaySpinBox::editingFinished, this,
            [this]() { checkTimeAfterDaysBlur(); });
    connect(daySpin, &DaySpinBox::textEdited, this, [this](const QString &) {
        checkTimeAfterDaysTyping();
        updateRelativeFromUi();
    });
    connect(daySpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
        auto *spin = qobject_cast<DaySpinBox *>(relativeValueSpin);
        if (!spin || spin->updating || updatingUi)
            return;
        // Step arrows update the number programmatically; re-read the raw text
        // once the spin box has synced its edit field.
        QPointer<DaySpinBox> guard(spin);
        QTimer::singleShot(0, this, [this, guard]() {
            if (!guard || updatingUi)
                return;
            checkTimeAfterDaysTyping();
            updateRelativeFromUi();
        });
    });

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
            && !timeRelativeCustom && data.time.durationValue == days) {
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
        timeRelativeCustom = false;
        break;
    case 3:
        data.time.semantic = SmartDirTimeSemantic::Relative;
        if (data.time.durationValue <= 0)
            data.time.durationValue = 30;
        timeRelativeCustom = true;
        break;
    case 4: {
        data.time.semantic = SmartDirTimeSemantic::Fixed;
        data.time.includeLower = true;
        data.time.includeUpper = true;
        timeRelativeCustom = false;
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
    updateDateTriggers();
    if (auto *daySpin = qobject_cast<DaySpinBox *>(relativeValueSpin)) {
        const int days = data.time.durationValue > 0 ? data.time.durationValue : 30;
        daySpin->updating = true;
        daySpin->setRawText(QString::number(days));
        daySpin->setValue(days);
        daySpin->updating = false;
    }
    updatingUi = false;
    updateTimeSubRows();
    checkTimeAfterSelection();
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
    updateDateTriggers();
    if (auto *daySpin = qobject_cast<DaySpinBox *>(relativeValueSpin)) {
        const int days = data.time.durationValue > 0 ? data.time.durationValue : 30;
        daySpin->updating = true;
        daySpin->setRawText(QString::number(days));
        daySpin->setValue(days);
        daySpin->updating = false;
    }
    updatingUi = wasUpdating;
}

void SmartDirConditionRow::updateDateTriggers()
{
    if (!startDateTrigger || !endDateTrigger)
        return;
    const QDate startDate = data.time.start.isValid()
            ? data.time.start.toLocalTime().date()
            : QDate();
    const QDate endDate = data.time.end.isValid()
            ? data.time.end.toLocalTime().date()
            : QDate();
    const auto formatText = [](const QDate &date) {
        return date.isValid() ? date.toString(QStringLiteral("yyyy-MM-dd")) : QString();
    };
    startDateTrigger->setDisplayText(startDate.isValid()
                                             ? formatText(startDate)
                                             : tr("Start date"),
                                     !startDate.isValid());
    endDateTrigger->setDisplayText(endDate.isValid()
                                           ? formatText(endDate)
                                           : tr("End date"),
                                   !endDate.isValid());
}

void SmartDirConditionRow::setFixedBound(bool startBound, const QDate &date)
{
    data.timeSelected = true;
    data.time.semantic = SmartDirTimeSemantic::Fixed;
    if (startBound) {
        data.time.start = date.isValid()
                ? QDateTime(date, QTime(0, 0, 0))
                : QDateTime();
    } else {
        data.time.end = date.isValid()
                ? QDateTime(date, QTime(23, 59, 59, 999))
                : QDateTime();
    }
    updateDateTriggers();
    checkTimeAfterDatePick();
    Q_EMIT conditionChanged();
}

void SmartDirConditionRow::openDatePopup(ComboTrigger *trigger, bool startBound)
{
    if (!trigger)
        return;
    closeActivePopup();
    const QDateTime &current = startBound ? data.time.start : data.time.end;
    const QDate initial = current.isValid()
            ? current.toLocalTime().date()
            : QDate::currentDate();
    auto *popup = new CalendarPopup(trigger, initial, this);
    activePopup = popup;
    connect(popup, &CalendarPopup::dateChosen, this,
            [this, startBound](const QDate &date) { setFixedBound(startBound, date); });
    connect(popup, &QObject::destroyed, this, [this, popup]() {
        if (activePopup == popup)
            activePopup.clear();
    });
    QTimer::singleShot(0, popup, [popup]() {
        if (popup)
            popup->show();
    });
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

void SmartDirConditionRow::updateRelativeFromUi()
{
    if (updatingUi || !relativeValueSpin)
        return;
    auto *daySpin = qobject_cast<DaySpinBox *>(relativeValueSpin);
    if (!daySpin || daySpin->updating)
        return;
    data.timeSelected = true;
    data.time.semantic = SmartDirTimeSemantic::Relative;
    const QString raw = daySpin->rawText();
    bool ok = false;
    const int value = raw.toInt(&ok);
    data.time.durationValue = (!raw.isEmpty() && ok && value >= 1 && value <= kMaxRelativeDays)
            ? value
            : 0;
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

bool SmartDirConditionRow::applyLocationSelection(const QUrl &url)
{
    if (!url.isValid())
        return false;
    const bool networkOrRemote =
            DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMountOrContains(url);
    const QString rawPath = url.isLocalFile() ? url.toLocalFile() : url.toString();
    if (networkOrRemote) {
        data.locationInvalid = true;
        data.locationInvalidUrl = url;
        data.locationInvalidMessage = tr("Network paths are not supported. Select a local directory.");
        updateLocationTrigger();
        checkLocationAfterChange();
        Q_EMIT conditionChanged();
        return true;
    }
    if (!url.isLocalFile()) {
        data.locationInvalid = true;
        data.locationInvalidUrl = url;
        data.locationInvalidMessage = tr("The selected directory does not exist or is not accessible. "
                                         "Select another local directory.");
        updateLocationTrigger();
        checkLocationAfterChange();
        Q_EMIT conditionChanged();
        return true;
    }
    const QString path = QDir::cleanPath(rawPath);
    if (path.isEmpty())
        return false;
    if (!SmartDirEditorModel::isAvailableRootPath(path)) {
        data.locationInvalid = true;
        data.locationInvalidUrl = QUrl::fromLocalFile(path);
        data.locationInvalidMessage = tr("The selected directory does not exist or is not accessible. "
                                         "Select another local directory.");
        updateLocationTrigger();
        checkLocationAfterChange();
        Q_EMIT conditionChanged();
        return true;
    }

    const QUrl localUrl = QUrl::fromLocalFile(path);
    for (int index = 0; index < data.roots.size(); ++index) {
        if (QDir::cleanPath(data.roots.at(index).url.toLocalFile()) == path) {
            data.roots.removeAt(index);
            data.locationInvalid = false;
            data.locationInvalidUrl = QUrl();
            data.locationInvalidMessage.clear();
            updateLocationTrigger();
            checkLocationAfterChange();
            Q_EMIT conditionChanged();
            return true;
        }
    }
    data.roots.append(SmartDirRoot { localUrl, locationRecursive });
    data.locationInvalid = false;
    data.locationInvalidUrl = QUrl();
    data.locationInvalidMessage.clear();
    updateLocationTrigger();
    checkLocationAfterChange();
    Q_EMIT conditionChanged();
    return true;
}

void SmartDirConditionRow::toggleLocationRoot(const QUrl &url)
{
    applyLocationSelection(url);
}

QString SmartDirConditionRow::invalidLocationLabel() const
{
    if (!data.locationInvalid || !data.locationInvalidUrl.isValid())
        return QString();
    if (data.locationInvalidUrl.isLocalFile())
        return SmartDirEditorModel::pathLabel(data.locationInvalidUrl);
    return data.locationInvalidUrl.toString();
}

void SmartDirConditionRow::updateLocationTrigger()
{
    if (!locationTrigger)
        return;
    const QString invalidText = invalidLocationLabel();
    if (!invalidText.isEmpty()) {
        locationTrigger->setDisplayText(invalidText);
        locationTrigger->setToolTip(SmartDirTextUtils::boundedToolTip(
                data.locationInvalidUrl.isLocalFile()
                        ? data.locationInvalidUrl.toLocalFile()
                        : data.locationInvalidUrl.toString()));
        return;
    }
    if (data.roots.isEmpty()) {
        locationTrigger->setDisplayText(tr("Select location"), true);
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
    addCandidate(desktopPath, themedIcon({ "user-desktop-symbolic", "user-desktop", "computer-symbolic" }));
    addCandidate(downloadsPath, themedIcon({ "folder-downloads-symbolic", "folder-downloads" }));
    addCandidate(documentsPath, themedIcon({ "folder-documents-symbolic", "folder-documents" }));
    addCandidate(picturesPath, themedIcon({ "folder-pictures-symbolic", "folder-pictures" }));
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

    addMenuHeader(menu, tr("Local custom directories"));
    QSet<QString> knownPaths = standardPaths;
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
        applyLocationSelection(url);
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
        data.sizeZeroMinAllowed = false;
        data.sizeOperator = static_cast<SmartDirSizeOperator>(
                sizeOperatorCombo->itemData(index).toInt());
        updateSizeOperatorVisibility();
        updateSizeFromUi();
        checkSizeAfterOperatorChange();
        Q_EMIT conditionChanged();
    });

    sizeRow = new QWidget(bodyWidget);
    sizeRow->setObjectName(QStringLiteral("smartDirSizeRow"));
    sizeRow->setAutoFillBackground(false);
    auto *sizeLayout = new QHBoxLayout(sizeRow);
    sizeLayout->setContentsMargins(0, 0, 0, 0);
    sizeLayout->setSpacing(0);

    auto *minSpin = new SizeSpinBox(sizeRow);
    sizeMinEdit = minSpin;
    sizeMinEdit->setObjectName(QStringLiteral("smartDirSizeMin"));
    sizeMinEdit->setMinimumWidth(90);
    minSpin->setPlaceholderText(tr("Value"));
    sizeLayout->addWidget(sizeMinEdit);
    connect(minSpin, &SizeSpinBox::textEdited, this, [this](const QString &) {
        data.sizeZeroMinAllowed = false;
        updateSizeFromUi();
        checkSizeAfterTyping(false);
        Q_EMIT conditionChanged();
    });
    connect(minSpin, &SizeSpinBox::editingFinished, this, [this]() {
        updateSizeFromUi();
        checkSizeOnBlur(false);
    });
    connect(minSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double) {
        auto *spin = qobject_cast<SizeSpinBox *>(sizeMinEdit);
        if (!spin || spin->updating || updatingUi)
            return;
        QPointer<SizeSpinBox> guard(spin);
        QTimer::singleShot(0, this, [this, guard]() {
            if (!guard || updatingUi)
                return;
            data.sizeZeroMinAllowed = false;
            updateSizeFromUi();
            checkSizeAfterTyping(false);
            Q_EMIT conditionChanged();
        });
    });

    auto *sizeDash = new DLabel(QStringLiteral("–"), sizeRow);
    sizeDash->setForegroundRole(QPalette::PlaceholderText);
    sizeDashLabel = sizeDash;
    sizeDashLabel->setFixedSize(24, 30);
    sizeDashLabel->setAlignment(Qt::AlignCenter);
    sizeLayout->addWidget(sizeDashLabel);

    auto *maxSpin = new SizeSpinBox(sizeRow);
    sizeMaxEdit = maxSpin;
    sizeMaxEdit->setObjectName(QStringLiteral("smartDirSizeMax"));
    sizeMaxEdit->setMinimumWidth(90);
    maxSpin->setPlaceholderText(tr("Upper limit"));
    sizeLayout->addWidget(sizeMaxEdit);
    connect(maxSpin, &SizeSpinBox::textEdited, this, [this](const QString &) {
        data.sizeZeroMinAllowed = false;
        updateSizeFromUi();
        checkSizeAfterTyping(true);
        Q_EMIT conditionChanged();
    });
    connect(maxSpin, &SizeSpinBox::editingFinished, this, [this]() {
        updateSizeFromUi();
        checkSizeOnBlur(true);
    });
    connect(maxSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this](double) {
        auto *spin = qobject_cast<SizeSpinBox *>(sizeMaxEdit);
        if (!spin || spin->updating || updatingUi)
            return;
        QPointer<SizeSpinBox> guard(spin);
        QTimer::singleShot(0, this, [this, guard]() {
            if (!guard || updatingUi)
                return;
            data.sizeZeroMinAllowed = false;
            updateSizeFromUi();
            checkSizeAfterTyping(true);
            Q_EMIT conditionChanged();
        });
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
                data.sizeZeroMinAllowed = false;
                updateSizeFromUi();
                checkSizeAfterUnitChange();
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
    if (auto *minSpin = qobject_cast<SizeSpinBox *>(sizeMinEdit)) {
        minSpin->setPlaceholderText(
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

    // Fresh empty rows default to MB; rows with stored bytes keep the unit
    // derived from the value magnitude so 1 KB stays "1 KB", not "0.001 MB".
    int unitIndex = 1;
    if (reference > 0) {
        if (reference >= 1024LL * 1024LL * 1024LL)
            unitIndex = 2;
        else if (reference >= 1024LL * 1024LL)
            unitIndex = 1;
        else
            unitIndex = 0;
    }
    data.sizeUnitIndex = unitIndex;
    sizeUnitCombo->setCurrentIndex(unitIndex);

    const QList<double> multipliers { 1024.0, 1024.0 * 1024.0, 1024.0 * 1024.0 * 1024.0 };
    const double multiplier = multipliers.value(unitIndex, 1024.0);
    const auto applyText = [](QDoubleSpinBox *edit, const QString &text) {
        auto *spin = qobject_cast<SizeSpinBox *>(edit);
        if (!spin)
            return;
        spin->updating = true;
        spin->setValue(text.isEmpty() ? 0.0 : text.toDouble());
        spin->setRawText(text);
        spin->updating = false;
    };
    if (data.sizeOperator == SmartDirSizeOperator::LessThan) {
        applyText(sizeMinEdit, data.sizeMax.has_value() ? formatNumberForUnit(data.sizeMax.value(), multiplier) : QString());
        applyText(sizeMaxEdit, QString());
    } else {
        applyText(sizeMinEdit, data.sizeMin.has_value() ? formatNumberForUnit(data.sizeMin.value(), multiplier) : QString());
        applyText(sizeMaxEdit, data.sizeMax.has_value() ? formatNumberForUnit(data.sizeMax.value(), multiplier) : QString());
    }
    updatingUi = false;
}

void SmartDirConditionRow::updateSizeFromUi()
{
    if (updatingUi || !sizeMinEdit || !sizeMaxEdit || !sizeUnitCombo)
        return;

    data.sizeUnitIndex = sizeUnitCombo->currentIndex();
    const int unitIndex = sizeUnitCombo->currentIndex();
    const auto parseValue = [unitIndex, this](const QString &text,
                                              bool allowZero) -> std::optional<qint64> {
        const SizeParseResult result = parseSizeText(text, unitIndex);
        if (result.status == SizeParseStatus::Zero && allowZero)
            return qint64(0);
        if (result.status != SizeParseStatus::Valid)
            return std::nullopt;
        return result.bytes;
    };
    const bool allowZeroMin = data.sizeZeroMinAllowed
            && data.sizeOperator == SmartDirSizeOperator::Between;
    const auto rawOf = [](QDoubleSpinBox *edit) {
        auto *spin = qobject_cast<SizeSpinBox *>(edit);
        return spin ? spin->rawText() : QString();
    };

    switch (data.sizeOperator) {
    case SmartDirSizeOperator::GreaterThan:
        data.sizeMin = parseValue(rawOf(sizeMinEdit), allowZeroMin);
        data.sizeMax.reset();
        data.sizeMinInclusive = true;
        data.sizeMaxInclusive = true;
        break;
    case SmartDirSizeOperator::LessThan:
        data.sizeMin.reset();
        data.sizeMax = parseValue(rawOf(sizeMinEdit), false);
        data.sizeMinInclusive = true;
        data.sizeMaxInclusive = true;
        break;
    case SmartDirSizeOperator::Between:
        data.sizeMin = parseValue(rawOf(sizeMinEdit), allowZeroMin);
        data.sizeMax = parseValue(rawOf(sizeMaxEdit), false);
        data.sizeMinInclusive = true;
        data.sizeMaxInclusive = true;
        break;
    }
}

void SmartDirConditionRow::clearTrackedFieldErrors()
{
    const QStringList keys = trackedErrors.keys();
    trackedErrors.clear();
    for (const QString &key : keys) {
        if (fieldIssueHandler)
            fieldIssueHandler(key, fieldTargetFor(key), QString(), false);
    }
}

void SmartDirConditionRow::updateFieldError(const QString &key, QWidget *target,
                                            const QString &message, bool allowBubble)
{
    if (message.isEmpty()) {
        if (trackedErrors.remove(key) > 0 && fieldIssueHandler)
            fieldIssueHandler(key, target, QString(), false);
        return;
    }
    trackedErrors.insert(key, message);
    if (fieldIssueHandler)
        fieldIssueHandler(key, target, message, allowBubble);
}

QWidget *SmartDirConditionRow::fieldTargetFor(const QString &key) const
{
    if (key == QLatin1String("kw"))
        return keywordInput;
    if (key == QLatin1String("type"))
        return fileTypeTrigger;
    if (key == QLatin1String("ext"))
        return extensionInput;
    if (key == QLatin1String("timeRange"))
        return timeValueCombo;
    if (key == QLatin1String("timeStart"))
        return startDateTrigger;
    if (key == QLatin1String("timeEnd"))
        return endDateTrigger;
    if (key == QLatin1String("timeDays"))
        return relativeValueSpin;
    if (key == QLatin1String("loc"))
        return locationTrigger;
    if (key == QLatin1String("sizeMin"))
        return static_cast<QWidget *>(sizeMinEdit);
    if (key == QLatin1String("sizeMax"))
        return static_cast<QWidget *>(sizeMaxEdit);
    return nullptr;
}

QString SmartDirConditionRow::computeKeywordMessage() const
{
    if (!data.keywords.isEmpty()) {
        if (!pendingKeywordText().isEmpty())
            return tr("Press Enter to confirm the keyword.");
        return QString();
    }
    if (!pendingKeywordText().isEmpty())
        return tr("Press Enter to confirm the keyword.");
    return tr("Enter at least one keyword.");
}

QString SmartDirConditionRow::computeExtensionMessage() const
{
    if (!data.customExtensionsEnabled)
        return QString();
    const QString pending = pendingExtensionText();
    if (extensionInput && extensionInputHasIllegalChars(extensionInput->text()))
        return tr("Enter a valid extension (letters and digits only).");
    if (!pending.isEmpty())
        return tr("Press Enter to confirm the custom extension.");
    if (data.extensions.isEmpty())
        return tr("Enter custom extensions.");
    return QString();
}

QString SmartDirConditionRow::computeTypeMessage() const
{
    if (hasAnyTypeSelection())
        return QString();
    if (data.customExtensionsEnabled)
        return QString();
    return tr("Select at least one file type.");
}

QString SmartDirConditionRow::computeLocationMessage() const
{
    if (data.locationInvalid)
        return data.locationInvalidMessage.isEmpty()
                ? tr("The selected directory does not exist or is not accessible. "
                     "Select another local directory.")
                : data.locationInvalidMessage;
    if (data.roots.isEmpty())
        return tr("Select a location.");
    for (const SmartDirRoot &root : data.roots) {
        if (!SmartDirDefinition::isLocalAbsoluteUrl(root.url)
            || !SmartDirEditorModel::isAvailableRootPath(root.url.toLocalFile())) {
            return tr("The selected directory does not exist or is not accessible. "
                      "Select another local directory.");
        }
    }
    return QString();
}

// ---- interactive checks ----

void SmartDirConditionRow::checkKeywordAfterTyping()
{
    // Typing only clears an existing error; blur/submit introduce new ones.
    // Clearing the input back to empty also drops a stale "press Enter" or
    // "at least one keyword" alert until the next blur/submit.
    updateFieldError(QStringLiteral("kw"), keywordInput, QString(), false);
}

void SmartDirConditionRow::checkKeywordOnBlur()
{
    updateFieldError(QStringLiteral("kw"), keywordInput, computeKeywordMessage(), true);
}

void SmartDirConditionRow::checkExtensionAfterTyping()
{
    if (!data.customExtensionsEnabled) {
        updateFieldError(QStringLiteral("ext"), extensionInput, QString(), false);
        return;
    }
    const QString text = extensionInput ? extensionInput->text() : QString();
    if (extensionInputHasIllegalChars(text)) {
        updateFieldError(QStringLiteral("ext"), extensionInput,
                         tr("Enter a valid extension (letters and digits only)."), true);
        return;
    }
    // Legal text (including empty) clears the previous alert; "please enter"
    // and "press Enter" reminders are raised on blur/submit only.
    updateFieldError(QStringLiteral("ext"), extensionInput, QString(), false);
}

void SmartDirConditionRow::checkExtensionOnBlur()
{
    if (!data.customExtensionsEnabled) {
        updateFieldError(QStringLiteral("ext"), extensionInput, QString(), false);
        return;
    }
    updateFieldError(QStringLiteral("ext"), extensionInput, computeExtensionMessage(), true);
}

void SmartDirConditionRow::checkTypeAfterSelection()
{
    // Enabling custom extensions also satisfies the type row (the extension
    // box owns its own alert), so clear the type alert when its condition now
    // passes rather than only when a category is checked.
    if (computeTypeMessage().isEmpty())
        updateFieldError(QStringLiteral("type"), fileTypeTrigger, QString(), false);
    if (!data.customExtensionsEnabled) {
        updateFieldError(QStringLiteral("ext"), extensionInput, QString(), false);
        return;
    }
    // Picking types must not introduce a fresh "custom extension is empty"
    // alert; only re-check an extension error that is already on screen.
    if (trackedErrors.contains(QStringLiteral("ext"))) {
        const QString message = computeExtensionMessage();
        if (message.isEmpty() || message != tr("Enter a valid extension (letters and digits only)."))
            updateFieldError(QStringLiteral("ext"), extensionInput, message, false);
    }
}

QString SmartDirConditionRow::computeDaysMessage() const
{
    auto *daySpin = qobject_cast<DaySpinBox *>(relativeValueSpin);
    if (!daySpin)
        return QString();
    if (daySpin->rawValid())
        return QString();
    return tr("Enter a valid number of days between 1 and %1.").arg(kMaxRelativeDays);
}

void SmartDirConditionRow::checkTimeAfterDaysTyping()
{
    auto *daySpin = qobject_cast<DaySpinBox *>(relativeValueSpin);
    if (!daySpin)
        return;
    // Typing clears an existing alert as soon as the text becomes valid or is
    // emptied; a non-empty invalid value raises the alert immediately, and an
    // empty field only reports on blur/submit.
    if (daySpin->rawText().isEmpty() || daySpin->rawValid()) {
        updateFieldError(QStringLiteral("timeDays"), daySpin, QString(), false);
        return;
    }
    if (data.time.semantic == SmartDirTimeSemantic::Relative && timeRelativeCustom)
        updateFieldError(QStringLiteral("timeDays"), daySpin, computeDaysMessage(), true);
}

void SmartDirConditionRow::checkTimeAfterDaysBlur()
{
    auto *daySpin = qobject_cast<DaySpinBox *>(relativeValueSpin);
    if (!daySpin)
        return;
    if (!timeRelativeCustom || data.time.semantic != SmartDirTimeSemantic::Relative)
        return;
    updateFieldError(QStringLiteral("timeDays"), daySpin, computeDaysMessage(), true);
}

void SmartDirConditionRow::checkTimeAfterSelection()
{
    if (data.timeSelected)
        updateFieldError(QStringLiteral("timeRange"), timeValueCombo, QString(), true);
    const bool customRelative = data.time.semantic == SmartDirTimeSemantic::Relative
            && timeRelativeCustom;
    if (customRelative) {
        // Re-selecting the custom relative row re-checks the committed value;
        // the spin box keeps at least the last valid number of days.
        auto *daySpin = qobject_cast<DaySpinBox *>(relativeValueSpin);
        if (daySpin && trackedErrors.contains(QStringLiteral("timeDays")))
            updateFieldError(QStringLiteral("timeDays"), daySpin, computeDaysMessage(), false);
    } else if (relativeValueSpin) {
        updateFieldError(QStringLiteral("timeDays"), relativeValueSpin, QString(), false);
    }
    if (data.timeSelected && data.time.semantic == SmartDirTimeSemantic::Fixed) {
        // Choosing the fixed mode starts with both bounds empty; the empty
        // pair is reported on submit only, inversion is reported once picked.
        const bool hasStart = data.time.start.isValid();
        const bool hasEnd = data.time.end.isValid();
        const bool inverted = hasStart && hasEnd && data.time.start > data.time.end;
        updateFieldError(QStringLiteral("timeStart"), startDateTrigger, QString(), false);
        updateFieldError(QStringLiteral("timeEnd"), endDateTrigger,
                         inverted ? tr("Start date must not be later than end date.") : QString(),
                         inverted);
    } else {
        updateFieldError(QStringLiteral("timeStart"), startDateTrigger, QString(), false);
        updateFieldError(QStringLiteral("timeEnd"), endDateTrigger, QString(), false);
    }
}

void SmartDirConditionRow::checkTimeAfterDatePick()
{
    if (!data.timeSelected || data.time.semantic != SmartDirTimeSemantic::Fixed)
        return;
    const bool hasStart = data.time.start.isValid();
    const bool hasEnd = data.time.end.isValid();
    const bool inverted = hasStart && hasEnd && data.time.start > data.time.end;
    updateFieldError(QStringLiteral("timeRange"), timeValueCombo, QString(), false);
    updateFieldError(QStringLiteral("timeStart"), startDateTrigger, QString(), false);
    if (inverted) {
        updateFieldError(QStringLiteral("timeEnd"), endDateTrigger,
                         tr("Start date must not be later than end date."), true);
    } else {
        updateFieldError(QStringLiteral("timeEnd"), endDateTrigger, QString(), false);
    }
}

void SmartDirConditionRow::checkLocationAfterChange()
{
    const QString message = computeLocationMessage();
    updateFieldError(QStringLiteral("loc"), locationTrigger, message, !message.isEmpty());
}

QString SmartDirConditionRow::computeSizeMessage(bool upperField) const
{
    if (upperField && data.sizeOperator != SmartDirSizeOperator::Between)
        return QString();
    auto *spin = qobject_cast<SizeSpinBox *>(
            upperField ? sizeMaxEdit : sizeMinEdit);
    if (!spin)
        return QString();
    const QString raw = spin->rawText();

    // Empty is reported on blur/submit instead of while typing.
    if (raw.isEmpty())
        return QString();
    const int unitIndex = sizeUnitCombo ? sizeUnitCombo->currentIndex() : 1;
    const SizeParseResult result = parseSizeText(raw, unitIndex);
    switch (result.status) {
    case SizeParseStatus::Empty:
        return QString();
    case SizeParseStatus::Zero:
        if (!upperField && data.sizeOperator == SmartDirSizeOperator::Between
            && data.sizeZeroMinAllowed) {
            return QString();
        }
        return tr("Enter a value greater than 0.");
    case SizeParseStatus::Overflow:
        return tr("Size value is out of range.");
    case SizeParseStatus::Valid:
        break;
    }

    if (data.sizeOperator == SmartDirSizeOperator::Between && upperField) {
        auto *minSpin = qobject_cast<SizeSpinBox *>(sizeMinEdit);
        const QString minRaw = minSpin ? minSpin->rawText() : QString();
        const SizeParseResult minResult = parseSizeText(minRaw, unitIndex);
        qint64 minBytes = -1;
        if (minResult.status == SizeParseStatus::Valid)
            minBytes = minResult.bytes;
        else if (minResult.status == SizeParseStatus::Zero && data.sizeZeroMinAllowed)
            minBytes = 0;
        if (minBytes >= 0 && result.bytes <= minBytes)
            return tr("Size upper limit must be greater than the lower limit.");
    }
    return QString();
}

void SmartDirConditionRow::checkSizeAfterTyping(bool upperField)
{
    if (upperField && data.sizeOperator != SmartDirSizeOperator::Between)
        return;
    auto *spin = qobject_cast<SizeSpinBox *>(
            upperField ? sizeMaxEdit : sizeMinEdit);
    if (!spin)
        return;
    const QString key = upperField ? QStringLiteral("sizeMax") : QStringLiteral("sizeMin");
    const QString raw = spin->rawText();
    // Empty waits for blur/submit to *introduce* the "greater than 0" alert,
    // but clearing an existing alert as the text empties keeps it consistent.
    const QString message = raw.isEmpty() ? QString() : computeSizeMessage(upperField);
    updateFieldError(key, spin, message, !message.isEmpty());
    if (!upperField && data.sizeOperator == SmartDirSizeOperator::Between) {
        auto *maxSpin = qobject_cast<SizeSpinBox *>(sizeMaxEdit);
        if (maxSpin) {
            // Re-evaluate the dependent upper field even when the lower box is
            // empty (its inversion alert no longer applies then).
            const QString maxMessage = maxSpin->rawText().isEmpty()
                    ? QString()
                    : computeSizeMessage(true);
            updateFieldError(QStringLiteral("sizeMax"), maxSpin, maxMessage,
                             !maxMessage.isEmpty());
        }
    }
}

void SmartDirConditionRow::checkSizeOnBlur(bool upperField)
{
    if (upperField && data.sizeOperator != SmartDirSizeOperator::Between)
        return;
    auto *spin = qobject_cast<SizeSpinBox *>(
            upperField ? sizeMaxEdit : sizeMinEdit);
    if (!spin)
        return;
    const QString key = upperField ? QStringLiteral("sizeMax") : QStringLiteral("sizeMin");
    const QString raw = spin->rawText();
    const QString message = raw.isEmpty()
            ? tr("Enter a value greater than 0.")
            : computeSizeMessage(upperField);
    updateFieldError(key, spin, message, true);
    if (!upperField && data.sizeOperator == SmartDirSizeOperator::Between) {
        auto *maxSpin = qobject_cast<SizeSpinBox *>(sizeMaxEdit);
        if (maxSpin) {
            const QString maxMessage = maxSpin->rawText().isEmpty()
                    ? QString()
                    : computeSizeMessage(true);
            updateFieldError(QStringLiteral("sizeMax"), maxSpin, maxMessage,
                             !maxMessage.isEmpty());
        }
    }
}

void SmartDirConditionRow::checkSizeAfterOperatorChange()
{
    // Switching the operator changes which values are compared (single bound
    // vs range) and hides/shows the upper field, so alerts from the previous
    // context must not linger. Fresh validation waits for typing, blur or
    // submit.
    updateFieldError(QStringLiteral("sizeMin"), sizeMinEdit, QString(), false);
    updateFieldError(QStringLiteral("sizeMax"), sizeMaxEdit, QString(), false);
}

void SmartDirConditionRow::checkSizeAfterUnitChange()
{
    // Changing the unit reinterprets the same raw number under a different
    // scale, so alerts from the previous unit must clear. Fresh validation
    // waits for typing, blur or submit.
    updateFieldError(QStringLiteral("sizeMin"), sizeMinEdit, QString(), false);
    updateFieldError(QStringLiteral("sizeMax"), sizeMaxEdit, QString(), false);
}

QList<SmartDirFieldIssue> SmartDirConditionRow::applySubmitChecks()
{
    // Reset alerts for the keys previously tracked by this row.
    const QStringList previousKeys = trackedErrors.keys();
    trackedErrors.clear();
    for (const QString &key : previousKeys) {
        if (fieldIssueHandler)
            fieldIssueHandler(key, fieldTargetFor(key), QString(), false);
    }

    QList<SmartDirFieldIssue> issues;
    const auto record = [this, &issues](const QString &key, const QString &message) {
        if (message.isEmpty())
            return;
        QWidget *target = fieldTargetFor(key);
        trackedErrors.insert(key, message);
        SmartDirFieldIssue issue;
        issue.key = key;
        issue.message = message;
        issue.target = target;
        issues.append(issue);
        if (fieldIssueHandler)
            fieldIssueHandler(key, target, message, false);
    };

    switch (data.dimension) {
    case SmartDirEditorDimension::Keyword:
        record(QStringLiteral("kw"), computeKeywordMessage());
        break;
    case SmartDirEditorDimension::FileType:
        record(QStringLiteral("type"), computeTypeMessage());
        record(QStringLiteral("ext"), computeExtensionMessage());
        break;
    case SmartDirEditorDimension::Time: {
        if (!data.timeSelected) {
            record(QStringLiteral("timeRange"), tr("Select a time range."));
            break;
        }
        if (data.time.semantic == SmartDirTimeSemantic::Fixed) {
            const bool hasStart = data.time.start.isValid();
            const bool hasEnd = data.time.end.isValid();
            if (!hasStart && !hasEnd) {
                record(QStringLiteral("timeStart"), tr("Select at least a start or end date."));
            } else if (hasStart && hasEnd && data.time.start > data.time.end) {
                record(QStringLiteral("timeEnd"), tr("Start date must not be later than end date."));
            }
        } else if (data.time.semantic == SmartDirTimeSemantic::Relative && timeRelativeCustom) {
            record(QStringLiteral("timeDays"), computeDaysMessage());
        }
        break;
    }
    case SmartDirEditorDimension::Location:
        record(QStringLiteral("loc"), computeLocationMessage());
        break;
    case SmartDirEditorDimension::Size: {
        const auto parseField = [this](bool upperField, bool allowZero,
                                       qint64 *bytesOut) -> QString {
            QDoubleSpinBox *edit = upperField ? sizeMaxEdit : sizeMinEdit;
            auto *spin = qobject_cast<SizeSpinBox *>(edit);
            if (!spin || !sizeUnitCombo)
                return tr("Enter a value greater than 0.");
            const QString raw = spin->rawText();
            if (raw.isEmpty())
                return tr("Enter a value greater than 0.");
            const SizeParseResult result = parseSizeText(raw, sizeUnitCombo->currentIndex());
            switch (result.status) {
            case SizeParseStatus::Empty:
            case SizeParseStatus::Zero:
                if (allowZero && result.status == SizeParseStatus::Zero) {
                    *bytesOut = 0;
                    return QString();
                }
                return tr("Enter a value greater than 0.");
            case SizeParseStatus::Overflow:
                return tr("Size value is out of range.");
            case SizeParseStatus::Valid:
                *bytesOut = result.bytes;
                return QString();
            }
            return tr("Enter a value greater than 0.");
        };

        const bool between = data.sizeOperator == SmartDirSizeOperator::Between;
        if (between) {
            qint64 minBytes = 0;
            qint64 maxBytes = 0;
            const QString minMsg = parseField(false, data.sizeZeroMinAllowed, &minBytes);
            QString maxMsg = parseField(true, false, &maxBytes);
            if (minMsg.isEmpty() && maxMsg.isEmpty() && maxBytes <= minBytes)
                maxMsg = tr("Size upper limit must be greater than the lower limit.");
            record(QStringLiteral("sizeMin"), minMsg);
            record(QStringLiteral("sizeMax"), maxMsg);
        } else {
            qint64 bytes = 0;
            const QString minMsg = parseField(false, false, &bytes);
            record(QStringLiteral("sizeMin"), minMsg);
        }
        break;
    }
    }
    return issues;
}

}   // namespace dfmplugin_smartdirectory
