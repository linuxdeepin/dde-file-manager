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
#include <dfm-base/widgets/dfmstatusbar/basicstatusbar.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>
#include <dfm-base/dfm_global_defines.h>

#include <dfm-framework/dpf.h>

#include <DDialog>
#include <DButtonBox>
#include <DCommandLinkButton>
#include <DFrame>
#include <DPushButton>
#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShowEvent>
#include <QVBoxLayout>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE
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
    // The page must be able to hold keyboard focus on itself: the navigation
    // shortcuts are WidgetWithChildrenShortcut actions owned by this widget,
    // and on entry no card is focused or selected — the page is the receiver.
    setFocusPolicy(Qt::StrongFocus);
    buildUi();
    registerShortcuts();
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
    toolbarLayout = new QGridLayout(toolbar);
    toolbarLayout->setContentsMargins(20, 8, 20, 8);
    toolbarLayout->setHorizontalSpacing(12);
    toolbarLayout->setVerticalSpacing(8);

    // Use a DButtonBox segment control like the rest of the file manager
    // instead of three independent flat buttons.
    filterBox = new DButtonBox(toolbar);
    auto addFilterButton = [this](const QString &text) {
        auto button = new DButtonBoxButton(text, filterBox);
        button->setCheckable(true);
        return button;
    };
    DButtonBoxButton *allButton = addFilterButton(tr("All"));
    DButtonBoxButton *presetButton = addFilterButton(tr("System recommendations"));
    DButtonBoxButton *mineButton = addFilterButton(tr("My directories"));
    filterBox->setButtonList({ allButton, presetButton, mineButton }, true);
    filterBox->setId(allButton, 0);
    filterBox->setId(presetButton, 1);
    filterBox->setId(mineButton, 2);
    allButton->setChecked(true);

    // DButtonBox splits the available width evenly and elides labels; reserve
    // each label's full text width (after setButtonList, which sizeHint needs)
    // so "System recommendations" is never cut in half at narrow sizes.
    for (QAbstractButton *button : filterBox->buttonList()) {
        if (auto *boxButton = qobject_cast<DButtonBoxButton *>(button))
            boxButton->setMinimumWidth(boxButton->sizeHint().width());
    }
    connect(filterBox, &DButtonBox::buttonToggled, this, [this](QAbstractButton *button, bool checked) {
        if (!checked || !button)
            return;
        const int id = filterBox->id(button);
        filterMode = id == 1 ? SmartDirHomeFilterMode::Presets
                             : (id == 2 ? SmartDirHomeFilterMode::Mine
                                        : SmartDirHomeFilterMode::All);
        rebuildCards();
    });

    newButton = new DPushButton(tr("New smart directory"), toolbar);
    newButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add-symbolic")));
    newButton->setFixedHeight(30);
    connect(newButton, &QPushButton::clicked, this, [this]() {
        if (windowId == 0)
            registerWindow();
        dpfSignalDispatcher->publish("dfmplugin_smartdirectory",
                                     "signal_NewSmartDirRequested", windowId);
    });

    layoutToolbar();

    mainLayout->addWidget(toolbar);

    scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    cardWall = new QWidget(scrollArea);
    cardWall->setObjectName(QStringLiteral("SmartDirCardWall")); // NOLINT
    auto wallLayout = new QVBoxLayout(cardWall);
    wallLayout->setContentsMargins(20, 16, 20, 20);
    wallLayout->setSpacing(16);

    // A grid with equal-width columns; card width is computed per pass so the
    // columns fill the wall instead of leaving gaps.
    cardsLayout = new QGridLayout;
    cardsLayout->setContentsMargins(0, 0, 0, 0);
    cardsLayout->setHorizontalSpacing(16);
    cardsLayout->setVerticalSpacing(16);
    cardsLayout->setAlignment(Qt::AlignTop);
    wallLayout->addLayout(cardsLayout);

    emptyLabel = new QLabel(cardWall);
    emptyLabel->setAlignment(Qt::AlignCenter);
    emptyLabel->setWordWrap(true);
    emptyLabel->setForegroundRole(QPalette::PlaceholderText);
    emptyLabel->setMinimumHeight(120);
    wallLayout->addWidget(emptyLabel, 1);

    scrollArea->setWidget(cardWall);
    // The card grid depends on the viewport width, which changes without the
    // home view itself being resized.
    scrollArea->viewport()->installEventFilter(this);
    cardWall->setContextMenuPolicy(Qt::CustomContextMenu);
    emptyLabel->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(cardWall, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { showContainerMenu(cardWall->mapToGlobal(pos)); });
    connect(emptyLabel, &QWidget::customContextMenuRequested, this,
            [this](const QPoint &pos) { showContainerMenu(emptyLabel->mapToGlobal(pos)); });

    mainLayout->addWidget(scrollArea, 1);

    // The bottom status bar reports how many cards are displayed, mirroring
    // the status bar of the computer page.
    statusBar = new BasicStatusBar(this);
    mainLayout->addWidget(statusBar);
}

void SmartDirHomeView::layoutToolbar()
{
    if (!toolbarLayout || !filterBox || !newButton)
        return;

    // Wide: filters left, new button right on the same row.
    // Narrow: filters on the first row, new button on the second row, so the
    // segmented control is never squeezed into elided text and the new button
    // cannot be pushed outside the window.
    const QMargins margins = toolbarLayout->contentsMargins();
    const int available = (toolbar ? toolbar->width() : width())
            - margins.left() - margins.right();
    // Keep slack: DTK buttons paint a bit wider than sizeHint(), and without it
    // the new button ends up clipped at the window edge.
    constexpr int kSlack = 40;
    const int needed = filterBox->sizeHint().width() + newButton->sizeHint().width()
            + toolbarLayout->horizontalSpacing() + kSlack;
    const bool wide = available >= needed;

    toolbarLayout->removeWidget(filterBox);
    toolbarLayout->removeWidget(newButton);

    if (wide) {
        toolbarLayout->addWidget(filterBox, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
        toolbarLayout->addWidget(newButton, 0, 1, Qt::AlignRight | Qt::AlignVCenter);
        toolbarLayout->setColumnStretch(0, 0);
        toolbarLayout->setColumnStretch(1, 1);
    } else {
        toolbarLayout->addWidget(filterBox, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
        toolbarLayout->addWidget(newButton, 1, 0, Qt::AlignLeft | Qt::AlignVCenter);
        toolbarLayout->setColumnStretch(0, 0);
        toolbarLayout->setColumnStretch(1, 0);
    }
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
    // Rebuilding deletes the focused card, which would silently drop focus (and
    // with it the page's keyboard shortcuts) to the window; remember it and
    // hand it back to a card below.
    auto *focusedCard = qobject_cast<SmartDirCard *>(QApplication::focusWidget());
    const bool hadCardFocus = focusedCard && cards.contains(focusedCard);

    for (SmartDirCard *card : cards) {
        card->hide();
        card->deleteLater();
    }
    cards.clear();
    selectedCard = nullptr;

    while (QLayoutItem *item = cardsLayout->takeAt(0))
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

    if (hadCardFocus)
        focusCardOrFirst();
}

void SmartDirHomeView::layoutCards()
{
    // The columns must fit the content area, not the outer widget: a visible
    // vertical scrollbar narrows the viewport and can push the 600/900
    // thresholds over a boundary.
    int viewportWidth = scrollArea && scrollArea->viewport()
            ? scrollArea->viewport()->width()
            : 0;
    if (viewportWidth <= 0)
        viewportWidth = width();

    const int columns = SmartDirHomeFilter::columnCountForWidth(viewportWidth);
    currentColumns = columns;

    // Clearing the grid does not touch the card widgets; they are reused and
    // re-added below in visible order, so a filtered subset starts at the
    // first cell instead of keeping holes from hidden cards.
    while (QLayoutItem *item = cardsLayout->takeAt(0))
        delete item;

    const int wallMargins = 20 * 2;
    constexpr int kCardSpacing = 16;
    const int cardWidth = SmartDirHomeFilter::cardWidthForAvailable(
            qMax(0, viewportWidth - wallMargins), columns, kCardSpacing);

    for (int column = 0; column < 3; ++column) {
        cardsLayout->setColumnMinimumWidth(column, 0);
        cardsLayout->setColumnStretch(column, column < columns ? 1 : 0);
    }

    int cell = 0;
    for (SmartDirCard *card : cards) {
        if (!SmartDirHomeFilter::matches(card->cardData(), filterMode, nameFilter))
            continue;
        card->setFixedWidth(cardWidth);
        cardsLayout->addWidget(card, cell / columns, cell % columns);
        ++cell;
    }

    cardsLayout->invalidate();
    emptyLabel->setVisible(cell == 0);

    // `cell` is the number of cards actually laid out; every path that changes
    // it (filter tabs, name search, storage reloads) goes through here, so the
    // status bar count stays in step with what is on screen.
    statusBar->itemCounted(cell);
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

void SmartDirHomeView::registerShortcuts()
{
    // The workspace's ShortcutHelper is bound to FileView, so the home page has
    // to own the navigation keys it is expected to support. They are QActions
    // with WidgetWithChildrenShortcut (the mechanism ShortcutHelper itself uses)
    // because QAbstractScrollArea consumes arrow keys: with a card focused, a
    // plain arrow keyPressEvent never bubbles past the scroll area to
    // FileManagerWindow, so window-level Ctrl+Left/Right never fire.
    auto addShortcut = [this](const QKeySequence &sequence, void (SmartDirHomeView::*slot)()) {
        auto action = new QAction(this);
        action->setShortcut(sequence);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        addAction(action);
        connect(action, &QAction::triggered, this, slot);
    };

    addShortcut(QKeySequence(Qt::CTRL | Qt::Key_Left), &SmartDirHomeView::navigateBack);
    addShortcut(QKeySequence(Qt::CTRL | Qt::Key_Right), &SmartDirHomeView::navigateForward);
    addShortcut(QKeySequence(Qt::CTRL | Qt::Key_Up), &SmartDirHomeView::cdUp);
    addShortcut(QKeySequence(Qt::CTRL | Qt::Key_Down), &SmartDirHomeView::openSelected);
    // Alt+Left/Right are the other back/forward binding of
    // FileManagerWindowPrivate::processKeyPressEvent; they would be consumed by
    // the scroll area as well, so they are mirrored here.
    addShortcut(QKeySequence(Qt::ALT | Qt::Key_Left), &SmartDirHomeView::navigateBack);
    addShortcut(QKeySequence(Qt::ALT | Qt::Key_Right), &SmartDirHomeView::navigateForward);
}

void SmartDirHomeView::navigateBack()
{
    // The history stack lives in the title bar, so ask it to move instead of
    // keeping a second stack here; this is the same call the mouse back button
    // and FileView use.
    if (windowId == 0)
        registerWindow();
    if (windowId != 0)
        dpfSlotChannel->push("dfmplugin_titlebar", "slot_Navigator_Backward", windowId);
}

void SmartDirHomeView::navigateForward()
{
    if (windowId == 0)
        registerWindow();
    if (windowId != 0)
        dpfSlotChannel->push("dfmplugin_titlebar", "slot_Navigator_Forward", windowId);
}

void SmartDirHomeView::cdUp()
{
    // Home is the root of the smart directory tree and its FileInfo declares no
    // parent, so "up" falls back to the computer root, the same way
    // FileView::cdUp handles a root URL that has no parent.
    QUrl computerRoot;
    computerRoot.setScheme(Global::Scheme::kComputer);
    computerRoot.setPath("/");
    requestCdTo(computerRoot);
}

void SmartDirHomeView::openSelected()
{
    // Mirror FileView's Ctrl+Down (open the selection). With nothing selected
    // yet, focus the first card instead of opening it, so a single keystroke
    // never navigates away from the page unasked.
    if (!selectedCard) {
        focusCardOrFirst();
        return;
    }

    openCard(selectedCard->cardData());
}

void SmartDirHomeView::focusCardOrFirst()
{
    if (selectedCard) {
        selectedCard->setFocus(Qt::OtherFocusReason);
        return;
    }

    if (cards.isEmpty())
        return;

    // setFocus() fires the card's focusInEvent, which selects it.
    cards.first()->setFocus(Qt::OtherFocusReason);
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

    // A menu is already open: ignore the request instead of nesting another
    // exec() loop (which made menus stack up forever).
    if (activeMenu)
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

        QAction *edit = menu.addAction(tr("Edit"));
        connect(edit, &QAction::triggered, this, [this, data]() { requestEdit(data); });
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

    activeMenu = &menu;
    menu.exec(globalPos);
    activeMenu = nullptr;
}

void SmartDirHomeView::showContainerMenu(const QPoint &globalPos)
{
    if (hiddenPresets.isEmpty())
        return;

    if (activeMenu)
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

    activeMenu = &menu;
    menu.exec(globalPos);
    activeMenu = nullptr;
}

void SmartDirHomeView::requestEdit(const SmartDirCardData &data)
{
    if (data.id.isEmpty())
        return;
    if (windowId == 0)
        registerWindow();

    dpfSignalDispatcher->publish("dfmplugin_smartdirectory",
                                 "signal_EditSmartDirRequested", windowId, data.id);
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
            ? tr("\"%1\" and its rule will be deleted, and its Quick Access entry will be "
                 "removed. Original files and other smart directories are not affected.")
                      .arg(data.displayName)
            : tr("\"%1\" and its rule will be deleted. Original files and other smart "
                 "directories are not affected.")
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

void SmartDirHomeView::keyPressEvent(QKeyEvent *event)
{
    // The page itself holding focus is the "no card entered yet" state: a
    // plain arrow starts card navigation from the first card, matching
    // FileView where the first Down selects the first item. Modified arrows
    // are owned by the QAction shortcuts above and are consumed before they
    // reach this handler; the guard keeps that ownership explicit in case the
    // bindings change. When a card holds focus it consumes the arrows itself,
    // so this handler only ever sees the page-level state.
    const bool plainArrow = (event->key() == Qt::Key_Left
                             || event->key() == Qt::Key_Right
                             || event->key() == Qt::Key_Up
                             || event->key() == Qt::Key_Down)
            && !(event->modifiers() & ~Qt::KeypadModifier);
    if (plainArrow && QApplication::focusWidget() == this && !cards.isEmpty()) {
        focusCardOrFirst();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void SmartDirHomeView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layoutToolbar();
    layoutCards();
}

bool SmartDirHomeView::eventFilter(QObject *watched, QEvent *event)
{
    if (scrollArea && watched == scrollArea->viewport()
        && event->type() == QEvent::Resize) {
        layoutCards();
    }
    return QWidget::eventFilter(watched, event);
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

    // Keep the page keyboard-reachable without selecting a card: the
    // WidgetWithChildrenShortcut actions only fire while the focus widget is
    // inside this page, and focusing the page itself (the widget that owns
    // the actions) is enough. WorkspaceWidget::focusInEvent hands focus to
    // FileView the same way — the view holds focus, no item is selected.
    // A plain arrow key or Ctrl+Down starts card navigation on demand.
    QWidget *focus = QApplication::focusWidget();
    if (!focus || !isAncestorOf(focus))
        setFocus(Qt::OtherFocusReason);
}
