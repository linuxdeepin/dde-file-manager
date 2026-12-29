// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "searcheditwidget.h"
#include "utils/titlebarhelper.h"
#include "events/titlebareventcaller.h"

#include <dfm-base/utils/fileutils.h>
#include <dfm-base/base/urlroute.h>
#include <dfm-base/base/configs/dconfig/dconfigmanager.h>
#include <dfm-base/base/application/application.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>
#include <dfm-base/widgets/dfmcustombuttons/customiconbutton.h>
#include <dfm-base/widgets/dfmcustombuttons/customdtoolbutton.h>

#include <DToolButton>
#include <DIconButton>
#include <DSearchEdit>
#include <DSpinner>
#include <DDialog>
#include <DGuiApplicationHelper>
#include <DPalette>

#include <QHBoxLayout>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QInputMethod>
#include <QMetaObject>
#include <QResizeEvent>
#include <QKeyEvent>
#include <QVariantAnimation>
#include <QPropertyAnimation>
#include <QGraphicsOpacityEffect>

DGUI_USE_NAMESPACE
DWIDGET_USE_NAMESPACE
DFMBASE_USE_NAMESPACE
DPTITLEBAR_USE_NAMESPACE

inline constexpr int kSearchEditMaxWidth { 240 };   // Maximum width of search box
inline constexpr int kSearchEditMediumWidth { 200 };   // Medium width of search box
inline constexpr int kWidthThresholdCollapse { 900 };   // Threshold width to collapse search box
inline constexpr int kWidthThresholdExpand { 1100 };   // Threshold width to expand search box

inline constexpr int kSearchAnimationDuration { 250 };   // Search box expand/collapse animation duration in ms

SearchEditWidget::SearchEditWidget(QWidget *parent)
    : QWidget(parent)
{
    initUI();
    initConnect();
    if (qApp) {
        connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() {
            // Fix: stop delayed search before shutdown tears down the owning window.
            delayTimer->stop();
            pendingSearchText.clear();
        });
    }
    searchEdit->lineEdit()->installEventFilter(this);
    searchEdit->installEventFilter(this);
    advancedButton->installEventFilter(this);
}

SearchEditWidget::~SearchEditWidget()
{
    if (delayTimer) {
        delayTimer->stop();
    }
    if (widthAnimation) {
        widthAnimation->stop();
    }
    if (searchEditFadeAnimation) {
        searchEditFadeAnimation->stop();
    }
}

void SearchEditWidget::activateEdit(bool setAdvanceBtn)
{
    if (!searchEdit || !advancedButton || !searchButton) {
        fmWarning() << "Cannot activate edit - one or more widgets are null";
        return;
    }

    if (parentWidget() && parentWidget()->width() >= kWidthThresholdExpand)
        setSearchMode(SearchMode::kExtraLarge);
    else
        setSearchMode(SearchMode::kExpanded);

    if (searchEdit->hasFocus() && setAdvanceBtn) {
        advancedButton->setChecked(!advancedButton->isChecked());
        TitleBarHelper::tryLoadSearchPlugin();
        TitleBarEventCaller::sendShowFilterView(this, advancedButton->isChecked());
    } else {
        searchEdit->lineEdit()->setFocus();
    }
}

void SearchEditWidget::deactivateEdit()
{
    if (!searchEdit || !advancedButton) {
        fmWarning() << "Cannot deactivate edit - searchEdit or advancedButton is null";
        return;
    }

    quitSearchActive = false;
    bool wasChecked = advancedButton->isChecked();
    advancedButton->setChecked(false);
    advancedButton->setVisible(false);

    // programmatic setChecked() does not emit clicked(), so explicitly notify
    // workspace to hide the advance filter widget
    if (wasChecked)
        TitleBarEventCaller::sendShowFilterView(this, false);

    // A consumer-owned filter (home page) must clear its cards as well.
    if (!searchEdit->text().isEmpty())
        TitleBarHelper::handleSearchRequestCleared(this);

    searchEdit->clearEdit();
    searchEdit->clearFocus();
    if (parentWidget())
        updateSearchEditWidget(parentWidget()->width());
}

bool SearchEditWidget::isAdvancedButtonVisible() const
{
    return advancedButton->isVisible();
}

bool SearchEditWidget::isAdvancedButtonChecked() const
{
    return advancedButton->isChecked();
}

void SearchEditWidget::setAdvancedButtonChecked(bool checked)
{
    advancedButton->setChecked(checked);
}

void SearchEditWidget::setAdvancedButtonVisible(bool visible)
{
    advancedButton->setVisible(visible);
}

void SearchEditWidget::updateSearchEditWidget(int parentWidth)
{
    if (parentWidth >= kWidthThresholdExpand) {
        setSearchMode(SearchMode::kExtraLarge);
    } else if (parentWidth > kWidthThresholdCollapse) {
        setSearchMode(SearchMode::kExpanded);
    } else {
        setSearchMode(SearchMode::kCollapsed);
    }
}

void SearchEditWidget::setSearchMode(SearchMode mode)
{
    if (advancedButton->isChecked() || searchEdit->hasFocus() || quitSearchActive) {
        fmDebug() << "Cannot change search mode - advanced button checked or search edit has focus or quit search in progress";
        return;
    }

    currentMode = mode;
    updateSearchWidgetLayout();
}

void SearchEditWidget::setText(const QString &text)
{
    searchEdit->setText(text);
    pendingSearchText = text;

    // 如果文本不为空，触发搜索
    if (!text.isEmpty())
        delayTimer->start(determineSearchDelay(text));
}

void SearchEditWidget::onUrlChanged(const QUrl &url)
{
    if (TitleBarHelper::checkKeepTitleStatus(url)) {
        QUrlQuery query { url.query() };
        QString searchKey { query.queryItemValue("keyword", QUrl::FullyDecoded) };
        if (!searchKey.isEmpty()) {
            fmDebug() << "Found search keyword in URL:" << searchKey;
            activateEdit(false);
            if (searchKey != lastExecutedSearchText && searchKey != searchEdit->text()) {
                fmDebug() << "Setting search text from URL";
                searchEdit->setText(searchKey);
            }
        }
        return;
    }

    fmDebug() << "URL changed to non-search view, cleaning up search edit state";
    bool wasQuitSearch = quitSearchActive;

    lastSearchTime = 0;
    lastExecutedSearchText.clear();
    searchEdit->clearEdit();
    if (delayTimer && delayTimer->isActive())
        delayTimer->stop();
    advancedButton->setChecked(false);

    if (wasQuitSearch) {
        // quitSearch-triggered CD: keep focus and search box for continued searching
        // Delay flag reset to protect setSearchMode during the entire transition
        QTimer::singleShot(0, this, [this]() {
            if (!quitSearchActive) return;
            if (searchEdit && searchEdit->lineEdit()) {
                searchEdit->lineEdit()->setFocus(Qt::OtherFocusReason);
            }
            quitSearchActive = false;
        });
        return;
    }

    quitSearchActive = false;

    // Passive navigation (user clicked breadcrumb/file): full cleanup
    advancedButton->setVisible(false);

    // Clear focus to allow mode change
    searchEdit->clearFocus();

    // Force update layout to collapse search edit
    if (parentWidget()) {
        updateSearchEditWidget(parentWidget()->width());
    }
}

void SearchEditWidget::onAdvancedButtonClicked()
{
    TitleBarEventCaller::sendShowFilterView(this, advancedButton->isChecked());
}

void SearchEditWidget::onTextEdited(const QString &text)
{
    lastEditedString = text;
    pendingSearchText = text;

    if (text.isEmpty()) {
        fmDebug() << "Search text is empty, stopping search and navigating back";
        // Clear a consumer-side filter (home page cards) but do not run the
        // normal search-quit flow: it would CD back to the previous URL.
        TitleBarHelper::handleSearchRequestCleared(this);
        lastSearchTime = 0;
        lastExecutedSearchText.clear();
        delayTimer->stop();
        return;
    }

    delayTimer->stop();

    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
    bool isFirstInputAfterLongGap = (lastSearchTime != 0) && (currentTime - lastSearchTime) > 2000;   // 2秒的毫秒数
    if (isFirstInputAfterLongGap && !shouldDelaySearch(text)) {
        // 超过2秒后的第一次输入，立即触发搜索
        performSearch();
    } else {
        delayTimer->start(determineSearchDelay(text));
    }
}

void SearchEditWidget::expandSearchEdit()
{
    setSearchMode(SearchMode::kExpanded);
    searchEdit->lineEdit()->setFocus();
}

void SearchEditWidget::performSearch()
{
    currentCursorPos = searchEdit->lineEdit()->cursorPosition();
    if (pendingSearchText.isEmpty()) {
        fmDebug() << "Pending search text is empty, skipping search";
        return;
    }

    // Trim whitespace from the search string
    QString trimmedSearchText = pendingSearchText.trimmed();
    if (trimmedSearchText.isEmpty()) {
        fmDebug() << "Trimmed search text is empty, skipping search";
        return;
    }

    if (TitleBarHelper::windowId(this) < 1) {
        // Fix: ignore delayed search callbacks once the owner window is already invalid.
        fmInfo() << "Skip delayed search because owner window is no longer valid";
        pendingSearchText.clear();
        return;
    }

    // Check if this is the same as the last executed search
    if (trimmedSearchText == lastExecutedSearchText) {
        fmDebug() << "Search text unchanged from last search, skipping";
        return;
    }

    lastExecutedSearchText = trimmedSearchText;
    lastSearchTime = QDateTime::currentMSecsSinceEpoch();

    // 执行搜索
    TitleBarHelper::handleSearch(this, trimmedSearchText);
}

bool SearchEditWidget::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == searchEdit->lineEdit()) {
        if (event->type() == QEvent::FocusOut) {
            handleFocusOutEvent(static_cast<QFocusEvent *>(event));
        } else if (event->type() == QEvent::FocusIn) {
            handleFocusInEvent(static_cast<QFocusEvent *>(event));
        } else if (event->type() == QEvent::InputMethod) {
            handleInputMethodEvent(static_cast<QInputMethodEvent *>(event));
        } else if (event->type() == QEvent::KeyPress) {
            QKeyEvent *keyEvent = static_cast<QKeyEvent *>(event);
            if (keyEvent->key() == Qt::Key_Escape) {
                fmDebug() << "ESC key pressed in search edit";
                if (searchEdit->text().isEmpty()) {
                    // Already cleared: lose focus and collapse search box
                    deactivateEdit();
                } else if (TitleBarHelper::interceptSearchRequest(this, searchEdit->text())) {
                    // A consumer (e.g. home-page card name filter) owns this
                    // search box; just clear it instead of running quitSearch(),
                    // which would CD back to the previous url.
                    clearConsumerSearchState();
                    searchEdit->clearEdit();
                    TitleBarHelper::handleSearchRequestCleared(this);
                } else {
                    // Has text: quit search, CD back, but keep focus
                    quitSearch();
                }
                return true;
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}

void SearchEditWidget::initUI()
{
    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->setSizeConstraint(QLayout::SetNoConstraint);

    // search button
    searchButton = new CustomDIconButton(this);
    searchButton->setObjectName("SearchButton");
    searchButton->setAccessibleName("SearchButton");
    searchButton->setIcon(QIcon::fromTheme("dfm_search_button"));
    searchButton->setFixedSize(kToolButtonSize, kToolButtonSize);
    searchButton->setIconSize(QSize(kToolButtonIconSize, kToolButtonIconSize));
    searchButton->setFocusPolicy(Qt::NoFocus);
    searchButton->setToolTip(QObject::tr("search"));
    searchButton->setFlat(true);
    searchButton->setVisible(false);

    // search edit
    searchEdit = new DSearchEdit(this);
    searchEdit->setObjectName("SearchEdit");
    searchEdit->setAccessibleName("SearchEdit");
    searchEdit->setVisible(true);
    // searchEdit->setFocusPolicy(Qt::StrongFocus);
    searchEdit->lineEdit()->setFocusPolicy(Qt::ClickFocus);

    searchEditOpacityEffect = new QGraphicsOpacityEffect(searchEdit);
    searchEditOpacityEffect->setOpacity(1.0);
    searchEdit->setGraphicsEffect(searchEditOpacityEffect);

    // advanced search button
    advancedButton = new CustomDToolButton(this);
    advancedButton->setObjectName("AdvancedButton");
    advancedButton->setAccessibleName("AdvancedButton");
    advancedButton->setIcon(QIcon::fromTheme("dfm_view_filter"));
    advancedButton->setFixedSize(kToolButtonSize, kToolButtonSize);
    advancedButton->setFocusPolicy(Qt::NoFocus);
    advancedButton->setToolTip(QObject::tr("advanced search"));
    advancedButton->setCheckable(true);
    advancedButton->setVisible(false);

    layout->addWidget(searchButton);
    layout->addWidget(searchEdit);
    // Create a spacer item to control spacing dynamically
    spacingItem = new QSpacerItem(10, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
    layout->addItem(spacingItem);
    layout->addWidget(advancedButton);

    delayTimer = new QTimer(this);
    delayTimer->setSingleShot(true);

    widthAnimation = new QVariantAnimation(this);
    connect(widthAnimation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        setFixedWidth(value.toInt());
    });
    connect(widthAnimation, &QVariantAnimation::finished, this, [this]() {
        // Re-assert the final width to lock it against any subsequent
        // layout invalidation that could override setFixedWidth (BUG-306509).
        setFixedWidth(widthAnimation->endValue().toInt());
    });
    searchEditFadeAnimation = new QPropertyAnimation(searchEditOpacityEffect, "opacity", this);
}

void SearchEditWidget::initConnect()
{
    connect(searchButton, &DIconButton::clicked, this, &SearchEditWidget::expandSearchEdit);
    connect(searchEdit, &DSearchEdit::textEdited, this, &SearchEditWidget::onTextEdited, Qt::QueuedConnection);
    connect(searchEdit, &DSearchEdit::searchAborted, this, [this]() {
        // Emitted when the built-in clear button is clicked. dtkwidget clears
        // the text programmatically there, so no textEdited() arrives and
        // quitSearch() alone is a no-op for pages that filter in place (the
        // smart-directory home page keeps its cards filtered forever). Drop the
        // pending state and explicitly tell the consumer the request is gone.
        clearConsumerSearchState();
        TitleBarHelper::handleSearchRequestCleared(this);
        quitSearch();
        quitSearchActive = false;
    });
    connect(advancedButton, &DToolButton::clicked, this, &SearchEditWidget::onAdvancedButtonClicked);
    connect(delayTimer, &QTimer::timeout, this, &SearchEditWidget::performSearch);   // 连接计时器超时信号

    connect(searchEditFadeAnimation, &QPropertyAnimation::finished, this, [this]() {
        if (qFuzzyIsNull(searchEditOpacityEffect->opacity()))
            searchEdit->setVisible(false);
    });

    // fix bug#31692 搜索框输入中文后,全选已输入的,再次输入未覆盖之前的内容
    // 选中内容时，记录光标开始位置以及选中的长度
    connect(searchEdit, &DSearchEdit::selectionChanged, this, [=] {
        int posStart = searchEdit->lineEdit()->selectionStart();
        int posEnd = searchEdit->lineEdit()->selectionEnd();
        selectPosStart = posStart < posEnd ? posStart : posEnd;
        selectLength = searchEdit->lineEdit()->selectionLength();
    });
}

QString SearchEditWidget::text() const
{
    return searchEdit->text();
}

void SearchEditWidget::handleFocusInEvent(QFocusEvent *e)
{
    // Route through updateSearchWidgetLayout so advanced button visibility
    // and spacing changes are handled via the animation path, preventing
    // sudden layout jumps after the width animation finishes.
    updateSearchWidgetLayout();

    QMetaObject::invokeMethod(this, [this] {
        if (searchEdit->lineEdit()->hasFocus())
            QGuiApplication::inputMethod()->show();
    }, Qt::QueuedConnection);
}

void SearchEditWidget::handleFocusOutEvent(QFocusEvent *e)
{
    if (quitSearchActive) {
        // Focus lost during quitSearch transition — focus will be restored shortly
        return;
    }

    fmDebug() << "Focus out event, reason:" << e->reason()
              << "hasText:" << !searchEdit->text().isEmpty()
              << "focusWidget:" << (QApplication::focusWidget() ? QApplication::focusWidget()->metaObject()->className() : "nullptr");

    // Let updateSearchEditWidget -> setSearchMode -> updateSearchWidgetLayout
    // handle advanced button visibility and spacing through the animation path.
    if (parentWidget()) {
        updateSearchEditWidget(parentWidget()->width());
    }
}

void SearchEditWidget::handleInputMethodEvent(QInputMethodEvent *e)
{
    if (searchEdit->lineEdit()->hasSelectedText()) {
        // fix bug#31692 搜索框输入中文后,全选已输入的,再次输入未覆盖之前的内容
        int pos = selectPosStart;
        searchEdit->setText(lastEditedString.remove(selectPosStart, selectLength));
        // 设置光标到修改处
        searchEdit->lineEdit()->setCursorPosition(pos);
    }
}

void SearchEditWidget::updateSearchWidgetLayout()
{
    int targetWidth;
    bool showSearchEdit;
    bool showSearchButton;
    bool showAdvancedButton;

    if (currentMode == SearchMode::kCollapsed && searchEdit->text().isEmpty()) {
        targetWidth = searchButton->width();
        showSearchEdit = false;
        showSearchButton = true;
        showAdvancedButton = false;
        updateSpacing(false);
    } else {
        int width = kSearchEditMediumWidth;
        if (currentMode == SearchMode::kExtraLarge)
            width = (parentWidget()->width() - kWidthThresholdExpand) + kSearchEditMediumWidth;
        targetWidth = qMin(width, kSearchEditMaxWidth);
        showSearchEdit = true;
        showSearchButton = false;
        showAdvancedButton = searchEdit->hasFocus() || !searchEdit->text().isEmpty() || advancedButton->isChecked();
        updateSpacing(showAdvancedButton);
    }

    if (isVisible() && (width() != targetWidth
                         || searchEdit->isVisible() != showSearchEdit
                         || searchButton->isVisible() != showSearchButton)) {
        animateToLayout(targetWidth, showSearchEdit, showSearchButton, showAdvancedButton);
    } else {
        applyLayoutDirectly(targetWidth, showSearchEdit, showSearchButton, showAdvancedButton);
    }
}

void SearchEditWidget::animateToLayout(int targetWidth, bool showSearchEdit,
                                       bool showSearchButton, bool showAdvancedButton)
{
    widthAnimation->stop();
    searchEditFadeAnimation->stop();

    int startWidth = width();

    // Update child widget visibility first, then re-assert setFixedWidth.
    // setVisible() on children triggers layout invalidation; with
    // SetDefaultConstraint the layout could override setFixedWidth by
    // raising minimumWidth above the current fixed width, forcing Qt to
    // adjust maximumWidth upward — the ~30px post-animation jump (BUG-306509).
    // SetNoConstraint on the layout prevents this, and re-asserting
    // setFixedWidth here locks the width before the animation takes over.
    searchButton->setVisible(showSearchButton);
    advancedButton->setVisible(showAdvancedButton);
    setFixedWidth(startWidth);

    if (startWidth != targetWidth) {
        widthAnimation->setDuration(kSearchAnimationDuration);
        widthAnimation->setStartValue(startWidth);
        widthAnimation->setEndValue(targetWidth);
        widthAnimation->setEasingCurve(QEasingCurve::OutCubic);
        widthAnimation->start();
    }

    if (showSearchEdit) {
        if (!searchEdit->isVisible()) {
            searchEdit->setVisible(true);
            searchEditOpacityEffect->setOpacity(0.0);
        }
        searchEditFadeAnimation->setDuration(kSearchAnimationDuration);
        searchEditFadeAnimation->setStartValue(searchEditOpacityEffect->opacity());
        searchEditFadeAnimation->setEndValue(1.0);
        searchEditFadeAnimation->setEasingCurve(QEasingCurve::OutCubic);
        searchEditFadeAnimation->start();
    } else if (searchEdit->isVisible()) {
        searchEditFadeAnimation->setDuration(kSearchAnimationDuration);
        searchEditFadeAnimation->setStartValue(searchEditOpacityEffect->opacity());
        searchEditFadeAnimation->setEndValue(0.0);
        searchEditFadeAnimation->setEasingCurve(QEasingCurve::OutCubic);
        searchEditFadeAnimation->start();
    }

}

void SearchEditWidget::applyLayoutDirectly(int targetWidth, bool showSearchEdit,
                                           bool showSearchButton, bool showAdvancedButton)
{
    searchEdit->setVisible(showSearchEdit);
    searchEditOpacityEffect->setOpacity(showSearchEdit ? 1.0 : 0.0);
    searchButton->setVisible(showSearchButton);
    advancedButton->setVisible(showAdvancedButton);
    setFixedWidth(targetWidth);
}

void SearchEditWidget::clearConsumerSearchState()
{
    // A consumer-owned search box (e.g. the smart-directory home-page card
    // filter) filters the current page in place: no URL change happens, and the
    // clear button clears the text without textEdited(). Reset the delayed
    // search and the "already executed" guard, otherwise a pending search would
    // re-apply the filter on an empty box and re-typing the same keyword would
    // be swallowed by performSearch().
    pendingSearchText.clear();
    lastSearchTime = 0;
    lastExecutedSearchText.clear();
    if (delayTimer && delayTimer->isActive())
        delayTimer->stop();
}

void SearchEditWidget::quitSearch()
{
    lastSearchTime = 0;
    delayTimer->stop();
    quitSearchActive = true;
    Q_EMIT searchQuit();
}

void SearchEditWidget::stopSearch()
{
    lastSearchTime = 0;
    delayTimer->stop();
    Q_EMIT searchStop();
}

void SearchEditWidget::updateSpacing(bool showAdvancedButton)
{
    if (!spacingItem) {
        fmWarning() << "Cannot update spacing - spacingItem is null";
        return;
    }

    // Apply spacing based on advanced button visibility
    // 10px spacing when button is visible, 0px when hidden for consistent right margin
    int spacing = showAdvancedButton ? 10 : 0;
    if (spacing == currentSpacing)
        return;
    currentSpacing = spacing;
    spacingItem->changeSize(spacing, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);

    // Layout will be re-activated by setFixedWidth() in animateToLayout()
    // or applyLayoutDirectly(), or by setVisible() on child widgets.
    // Do NOT call layout()->invalidate() here — it forces a layout
    // recalculation that can override setFixedWidth() during animation,
    // causing the visual width jump (BUG-306509).

    fmDebug() << "Updated spacing to" << spacing << "px, advancedButton visible:" << showAdvancedButton;
}

int SearchEditWidget::determineSearchDelay(const QString &inputText)
{
    // 基础等待时间
    int delay = 200;   // 毫秒

    // 获取输入文本的字节数
    int byteCount = inputText.toUtf8().size();

    // 针对短输入增加延迟
    if (byteCount <= 2) {
        delay += 150;

        if (inputText == ".")
            delay += 1000;
    } else if (byteCount >= 6) {   // 通常中文2字为6字节
        delay = 100;
    }

    return delay;
}

bool SearchEditWidget::shouldDelaySearch(const QString &inputText)
{
    // 对于过短或者通配符搜索，应该延迟
    return inputText.length() < 2 || inputText == "." || inputText == "*";
}
