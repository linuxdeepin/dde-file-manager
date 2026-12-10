// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirhomeview.h"

#include "common/smartdirhelper.h"
#include "config/smartdirconfig.h"
#include "preset/smartdirpresetprovider.h"
#include "storage/smartdiroperations.h"
#include "storage/smartdirstorage.h"
#include "views/smartdircard.h"

#include <dfm-base/utils/dialogmanager.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <DDialog>
#include <QAction>
#include <QButtonGroup>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QVBoxLayout>

DFMBASE_USE_NAMESPACE
using namespace DPSMARTDIR_NAMESPACE;

namespace {

QHash<quint64, QPointer<SmartDirHomeView>> &registeredViews()
{
    static QHash<quint64, QPointer<SmartDirHomeView>> views;
    return views;
}

QVariantMap sidebarProperties(const SmartDirDefinition &definition)
{
    return {
        { QStringLiteral("Property_Key_Group"), QStringLiteral("Group_Common") },
        { QStringLiteral("Property_Key_DisplayName"), definition.name },
        { QStringLiteral("Property_Key_Icon"), QVariant::fromValue(SmartDirHelper::icon()) },
        { QStringLiteral("Property_Key_ReportName"), QStringLiteral("SmartDirectory") },
        { QStringLiteral("Property_Key_VisiableControl"), QStringLiteral("hidden_me") }
    };
}

bool addPinnedSidebarItem(const SmartDirDefinition &definition)
{
    return dpfSlotChannel->push("dfmplugin_sidebar", "slot_Item_Add",
                                SmartDirHelper::resultUrl(definition.id),
                                sidebarProperties(definition))
            .toBool();
}

void removePinnedSidebarItem(const QString &id)
{
    dpfSlotChannel->push("dfmplugin_sidebar", "slot_Item_Remove",
                         SmartDirHelper::resultUrl(id));
}

bool hasUserCards(const QList<SmartDirCardData> &cards)
{
    for (const SmartDirCardData &card : cards) {
        if (card.kind != SmartDirCardKind::Preset)
            return true;
    }
    return false;
}

}   // namespace

SmartDirHomeView::SmartDirHomeView(const QUrl &url, QWidget *parent)
    : QWidget(parent)
    , currentRootUrl(url)
{
    buildUi();
    registerWindow();
    reloadFromStorage();
}

SmartDirHomeView::~SmartDirHomeView()
{
    registeredViews().remove(windowId);
}

QWidget *SmartDirHomeView::widget() const
{
    return const_cast<SmartDirHomeView *>(this);
}

QWidget *SmartDirHomeView::contentWidget() const
{
    return scrollArea;
}

QUrl SmartDirHomeView::rootUrl() const
{
    return currentRootUrl.isValid() ? currentRootUrl : SmartDirHelper::homeRootUrl();
}

AbstractBaseView::ViewState SmartDirHomeView::viewState() const
{
    return ViewState::kViewIdle;
}

bool SmartDirHomeView::setRootUrl(const QUrl &url)
{
    if (!SmartDirHelper::isHomeUrl(url))
        return false;

    currentRootUrl = url;
    registerWindow();
    clearNameFilter();
    reloadFromStorage();
    notifyStateChanged();
    return true;
}

QList<QUrl> SmartDirHomeView::selectedUrlList() const
{
    if (!selectedCard)
        return {};
    const SmartDirCardData &data = selectedCard->cardData();
    if (data.kind == SmartDirCardKind::Invalid || data.resultUrl.isEmpty())
        return {};
    return { data.resultUrl };
}

void SmartDirHomeView::refresh()
{
    reloadFromStorage();
}

void SmartDirHomeView::setNameFilter(const QString &text)
{
    if (nameFilter == text)
        return;

    nameFilter = text;
    rebuildCards();
}

SmartDirHomeView *SmartDirHomeView::viewForWindow(quint64 winId)
{
    const auto it = registeredViews().constFind(winId);
    if (it == registeredViews().constEnd())
        return nullptr;
    return it.value().data();
}

void SmartDirHomeView::buildUi()
{
    mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    toolbar = new QWidget(this);
    auto toolbarLayout = new QHBoxLayout(toolbar);
    toolbarLayout->setContentsMargins(12, 8, 12, 8);
    toolbarLayout->setSpacing(8);

    filterGroup = new QButtonGroup(this);
    filterGroup->setExclusive(true);

    auto addFilter = [this, toolbarLayout](const QString &text, int id) {
        auto button = new QPushButton(text, toolbar);
        button->setCheckable(true);
        button->setFlat(true);
        filterGroup->addButton(button, id);
        toolbarLayout->addWidget(button);
    };
    addFilter(tr("All"), 0);
    addFilter(tr("System recommendations"), 1);
    addFilter(tr("My directories"), 2);
    filterGroup->button(0)->setChecked(true);
    connect(filterGroup, &QButtonGroup::idClicked, this, [this](int id) {
        filterMode = id == 1 ? SmartDirHomeFilterMode::Presets
                             : (id == 2 ? SmartDirHomeFilterMode::Mine
                                        : SmartDirHomeFilterMode::All);
        rebuildCards();
    });

    toolbarLayout->addStretch(1);
    newButton = new QPushButton(tr("New smart directory"), toolbar);
    toolbarLayout->addWidget(newButton);
    connect(newButton, &QPushButton::clicked, this, [this]() {
        if (windowId == 0)
            registerWindow();
        dpfSignalDispatcher->publish("dfmplugin_smartdirectory",
                                     "signal_NewSmartDirRequested", windowId);
    });

    mainLayout->addWidget(toolbar);

    scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    cardWall = new QWidget(scrollArea);
    auto wallLayout = new QVBoxLayout(cardWall);
    wallLayout->setContentsMargins(12, 12, 12, 12);
    wallLayout->setSpacing(12);

    grid = new QGridLayout;
    grid->setSpacing(12);
    grid->setContentsMargins(0, 0, 0, 0);
    wallLayout->addLayout(grid, 1);

    emptyLabel = new QLabel(cardWall);
    emptyLabel->setAlignment(Qt::AlignCenter);
    emptyLabel->setWordWrap(true);
    emptyLabel->setForegroundRole(QPalette::PlaceholderText);
    emptyLabel->setMinimumHeight(120);
    wallLayout->addWidget(emptyLabel, 1);

    scrollArea->setWidget(cardWall);
    cardWall->setContextMenuPolicy(Qt::CustomContextMenu);
    emptyLabel->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(cardWall, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { showContainerMenu(cardWall->mapToGlobal(pos)); });
    connect(emptyLabel, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { showContainerMenu(emptyLabel->mapToGlobal(pos)); });

    mainLayout->addWidget(scrollArea, 1);
}

void SmartDirHomeView::reloadFromStorage()
{
    SmartDirStorage *storage = SmartDirStorage::instance();
    storage->reload();

    const SmartDirDisplayState &display = storage->displayState();
    allCards.clear();
    hiddenPresets.clear();

    for (const SmartDirDefinition &definition : storage->presetDefinitions()) {
        SmartDirCardData data;
        data.kind = SmartDirCardKind::Preset;
        data.id = definition.id;
        data.displayName = SmartDirPresetProvider::displayName(definition);
        data.description = SmartDirPresetProvider::displayDescription(definition);
        data.sourceText = tr("System recommendation");
        data.resultUrl = SmartDirHelper::resultUrl(definition.id);
        data.presetAvailable = storage->presetAvailability().value(definition.id).status
                == SmartDirPresetStatus::Available;

        if (display.hiddenPresetIds.contains(definition.id))
            hiddenPresets.append(data);
        else
            allCards.append(data);
    }

    for (const SmartDirDefinition &definition : storage->userDefinitions()) {
        SmartDirCardData data;
        data.kind = SmartDirCardKind::User;
        data.id = definition.id;
        data.displayName = definition.name;
        data.description = definition.description;
        data.sourceText = tr("My directory");
        data.resultUrl = SmartDirHelper::resultUrl(definition.id);
        data.pinned = display.pinnedIds.contains(definition.id);
        allCards.append(data);
    }

    for (const SmartDirLoadIssue &issue : storage->loadIssues()) {
        SmartDirCardData data;
        data.kind = SmartDirCardKind::Invalid;
        data.id = QFileInfo(issue.sourceFile).completeBaseName();
        data.displayName = QFileInfo(issue.sourceFile).fileName();
        data.description = tr("Cannot load");
        data.sourceText = tr("Cannot load");
        data.sourceFile = issue.sourceFile;
        allCards.append(data);
    }

    updateNewButton();
    rebuildCards();
}

void SmartDirHomeView::rebuildCards()
{
    for (SmartDirCard *card : cards) {
        card->hide();
        card->deleteLater();
    }
    cards.clear();
    selectedCard = nullptr;

    while (QLayoutItem *item = grid->takeAt(0))
        delete item;

    for (const SmartDirCardData &data : allCards) {
        if (!SmartDirHomeFilter::matches(data, filterMode, nameFilter))
            continue;

        auto card = new SmartDirCard(cardWall);
        card->setCardData(data);
        connect(card, &SmartDirCard::focused, this, [this, card]() { selectCard(card); });
        connect(card, &SmartDirCard::activated, this,
                [this, card]() { openCard(card->cardData()); });
        connect(card, &SmartDirCard::menuRequested, this,
                [this, card](const QPoint &pos) { showCardMenu(card, pos); });
        connect(card, &SmartDirCard::moveRequested, this, &SmartDirHomeView::moveFocus);
        cards.append(card);
    }

    updateEmptyState();
    layoutCards();
}

void SmartDirHomeView::layoutCards()
{
    const int viewportWidth = scrollArea && scrollArea->viewport()
            ? scrollArea->viewport()->width()
            : width();
    const int columns = SmartDirHomeFilter::columnCountForWidth(qMax(viewportWidth, width()));
    currentColumns = columns;

    while (QLayoutItem *item = grid->takeAt(0))
        delete item;

    for (int column = 0; column < 3; ++column)
        grid->setColumnStretch(column, column < columns ? 1 : 0);

    for (int index = 0; index < cards.size(); ++index)
        grid->addWidget(cards.at(index), index / columns, index % columns);

    emptyLabel->setVisible(cards.isEmpty());
}

void SmartDirHomeView::updateEmptyState()
{
    const SmartDirHomeEmptyState state = SmartDirHomeFilter::emptyState(
            filterMode, !cards.isEmpty(), !hiddenPresets.isEmpty(),
            hasUserCards(allCards), !nameFilter.trimmed().isEmpty());

    switch (state) {
    case SmartDirHomeEmptyState::None:
        emptyLabel->clear();
        emptyLabel->hide();
        return;
    case SmartDirHomeEmptyState::MineEmpty:
        emptyLabel->setText(tr("No smart directories yet. Create one to get started."));
        break;
    case SmartDirHomeEmptyState::PresetsEmpty:
        emptyLabel->setText(QString());
        break;
    case SmartDirHomeEmptyState::AllEmpty:
        emptyLabel->setText(tr("Create a smart directory, or restore system recommendations from the context menu."));
        break;
    case SmartDirHomeEmptyState::NoSearchMatch:
        emptyLabel->setText(tr("No matching smart directories."));
        break;
    }

    emptyLabel->show();
}

void SmartDirHomeView::updateNewButton()
{
    const int maxDefinitions = SmartDirConfig::instance()->maxUserDefinitions();
    const int count = SmartDirOperations::instance()->userRuleFileCount();
    const bool canCreate = count < maxDefinitions;
    newButton->setEnabled(canCreate);
    newButton->setToolTip(canCreate ? QString()
                                    : tr("Reached the limit (%1)").arg(maxDefinitions));
}

void SmartDirHomeView::selectCard(SmartDirCard *card)
{
    if (selectedCard == card)
        return;

    if (selectedCard)
        selectedCard->setSelected(false);
    selectedCard = card;
    if (selectedCard)
        selectedCard->setSelected(true);
}

void SmartDirHomeView::moveFocus(int key)
{
    if (cards.isEmpty())
        return;

    int index = selectedCard ? cards.indexOf(selectedCard) : 0;
    if (index < 0)
        index = 0;

    switch (key) {
    case Qt::Key_Left:
        --index;
        break;
    case Qt::Key_Right:
        ++index;
        break;
    case Qt::Key_Up:
        index -= qMax(1, currentColumns);
        break;
    case Qt::Key_Down:
        index += qMax(1, currentColumns);
        break;
    default:
        return;
    }

    index = qBound(0, index, cards.size() - 1);
    cards.at(index)->setFocus(Qt::OtherFocusReason);
    selectCard(cards.at(index));
}

void SmartDirHomeView::openCard(const SmartDirCardData &data)
{
    if (data.kind == SmartDirCardKind::Invalid || data.resultUrl.isEmpty())
        return;
    requestCdTo(data.resultUrl);
}

void SmartDirHomeView::showCardMenu(SmartDirCard *card, const QPoint &globalPos)
{
    if (!card)
        return;

    const SmartDirCardData data = card->cardData();
    QMenu menu(this);

    if (data.kind != SmartDirCardKind::Invalid) {
        QAction *open = menu.addAction(tr("Open"));
        connect(open, &QAction::triggered, this, [this, data]() { openCard(data); });
    }

    if (data.kind == SmartDirCardKind::User) {
        QAction *pin = menu.addAction(data.pinned ? tr("Unpin from quick access")
                                                  : tr("Pin to quick access"));
        connect(pin, &QAction::triggered, this,
                [this, data]() { pinCard(data, !data.pinned); });
    }

    if (data.kind == SmartDirCardKind::Preset) {
        QAction *hide = menu.addAction(tr("Hide"));
        connect(hide, &QAction::triggered, this, [this, data]() { hidePreset(data); });
    }

    if (data.kind != SmartDirCardKind::Preset) {
        menu.addSeparator();
        QAction *remove = menu.addAction(tr("Delete"));
        connect(remove, &QAction::triggered, this, [this, data]() { deleteCard(data); });
    }

    menu.exec(globalPos);
}

void SmartDirHomeView::showContainerMenu(const QPoint &globalPos)
{
    if (hiddenPresets.isEmpty())
        return;

    QMenu menu(this);
    QMenu *restoreMenu = menu.addMenu(tr("Restore hidden recommendations"));
    for (const SmartDirCardData &data : hiddenPresets) {
        QAction *restore = restoreMenu->addAction(data.displayName);
        const QString id = data.id;
        connect(restore, &QAction::triggered, this, [this, id]() { restorePreset(id); });
    }
    restoreMenu->addSeparator();
    QAction *restoreAll = restoreMenu->addAction(tr("Restore all"));
    connect(restoreAll, &QAction::triggered, this, [this]() { restoreAllPresets(); });

    menu.exec(globalPos);
}

void SmartDirHomeView::pinCard(const SmartDirCardData &data, bool pinned)
{
    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(data.id);
    if (!definition)
        return;

    QString detail;
    const SmartDirError error = SmartDirOperations::instance()->setPinned(data.id, pinned, &detail);
    if (error != SmartDirError::NoError) {
        notifyError(detail);
        return;
    }

    if (pinned) {
        if (!addPinnedSidebarItem(*definition)) {
            SmartDirOperations::instance()->setPinned(data.id, false, &detail);
            notifyError(tr("Could not add the quick access entry."));
            return;
        }
    } else {
        removePinnedSidebarItem(data.id);
    }

    reloadFromStorage();
}

void SmartDirHomeView::deleteCard(const SmartDirCardData &data)
{
    if (!confirmDelete(data))
        return;

    QString detail;
    const SmartDirError error = data.kind == SmartDirCardKind::Invalid
            ? SmartDirOperations::instance()->removeRuleFile(data.sourceFile, &detail)
            : SmartDirOperations::instance()->remove(data.id, &detail);
    if (error != SmartDirError::NoError) {
        notifyError(detail);
        return;
    }

    if (data.pinned)
        removePinnedSidebarItem(data.id);
    reloadFromStorage();
}

void SmartDirHomeView::hidePreset(const SmartDirCardData &data)
{
    QString detail;
    const SmartDirError error = SmartDirOperations::instance()->setPresetHidden(data.id, true, &detail);
    if (error != SmartDirError::NoError) {
        notifyError(detail);
        return;
    }
    reloadFromStorage();
}

void SmartDirHomeView::restorePreset(const QString &id)
{
    QString detail;
    const SmartDirError error = SmartDirOperations::instance()->setPresetHidden(id, false, &detail);
    if (error != SmartDirError::NoError) {
        notifyError(detail);
        return;
    }
    reloadFromStorage();
}

void SmartDirHomeView::restoreAllPresets()
{
    QString detail;
    const SmartDirError error = SmartDirOperations::instance()->restoreAllPresets(&detail);
    if (error != SmartDirError::NoError) {
        notifyError(detail);
        return;
    }
    reloadFromStorage();
}

bool SmartDirHomeView::confirmDelete(const SmartDirCardData &data)
{
    const QString title = tr("Delete smart directory?");
    const QString body = data.pinned
            ? tr("Delete \"%1\" and its rule? It will also be removed from Quick Access. "
                 "Original files and other smart directories are not affected.")
                      .arg(data.displayName)
            : tr("Delete \"%1\" and its rule? Original files and other smart directories "
                 "are not affected.")
                      .arg(data.displayName);

    DDialog dialog(title, body, window());
    dialog.setIcon(QIcon::fromTheme("dialog-warning"));
    dialog.addButton(tr("Cancel"), true);
    const int deleteIndex = dialog.addButton(tr("Delete"), false, DDialog::ButtonWarning);
    return dialog.exec() == deleteIndex;
}

void SmartDirHomeView::notifyError(const QString &detail)
{
    DFMBASE_NAMESPACE::DialogManager::instance()->showErrorDialog(
            tr("Smart directory operation failed"),
            detail.isEmpty() ? tr("Unknown error") : detail);
}

void SmartDirHomeView::registerWindow()
{
    const quint64 id = FMWindowsIns.findWindowId(this);
    if (id == 0)
        return;

    if (windowId != 0 && windowId != id)
        registeredViews().remove(windowId);

    windowId = id;
    registeredViews().insert(windowId, this);
}

void SmartDirHomeView::clearNameFilter()
{
    nameFilter.clear();
}

void SmartDirHomeView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int widthNow = scrollArea && scrollArea->viewport()
            ? scrollArea->viewport()->width()
            : this->width();
    const int columns = SmartDirHomeFilter::columnCountForWidth(qMax(widthNow, this->width()));
    if (columns != currentColumns)
        layoutCards();
}

void SmartDirHomeView::hideEvent(QHideEvent *event)
{
    if (!nameFilter.isEmpty()) {
        nameFilter.clear();
        rebuildCards();
    }
    QWidget::hideEvent(event);
}

void SmartDirHomeView::showEvent(QShowEvent *event)
{
    registerWindow();
    QWidget::showEvent(event);
}
