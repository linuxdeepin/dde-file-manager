// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdireditordialog.h"

#include "common/smartdirfieldalert.h"
#include "common/smartdirhelper.h"
#include "common/smartdirreadonlyguard.h"
#include "common/smartdirtextutils.h"
#include "config/smartdirconfig.h"
#include "query/smartdirpreviewregistry.h"
#include "query/smartdirquerycoordinator.h"
#include "storage/smartdiroperations.h"
#include "storage/smartdirstorage.h"
#include "views/smartdirconditionrow.h"

#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/utils/private/ddeshellwindow_p.h>
#include <dfm-base/utils/universalutils.h>
#include <dfm-base/utils/windowutils.h>
#include <dfm-base/widgets/filemanagerwindow.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <DDialog>
#include <DDialogCloseButton>
#include <DLabel>
#include <DLineEdit>
#include <DPaletteHelper>
#include <DPushButton>
#include <DSuggestButton>

#include <QCloseEvent>
#include <QDateTime>
#include <QFrame>
#include <QGuiApplication>
#include <QAbstractButton>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPaintEvent>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <QWindow>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE
DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

namespace {

QString localizedSaveError(SmartDirError result, const QString &detail)
{
    const SmartDirConfigValues values = SmartDirConfig::instance()->values();
    if (result == SmartDirError::LimitReached) {
        if (detail == QLatin1String("user rule count limit")) {
            return QCoreApplication::translate(
                           "dfmplugin_smartdirectory::SmartDirEditorDialog",
                           "Failed to save: the limit of self-created smart directories (%1) has been reached. "
                           "Delete some directories and try again.")
                    .arg(values.maxUserDefinitions);
        }
        if (detail == QLatin1String("user rule total bytes limit")) {
            const double mib = static_cast<double>(values.maxTotalRuleBytes) / (1024.0 * 1024.0);
            return QCoreApplication::translate(
                           "dfmplugin_smartdirectory::SmartDirEditorDialog",
                           "Failed to save: the configuration file exceeds the size limit (%1 MiB). "
                           "Simplify the rule and try again.")
                    .arg(mib, 0, 'g', 4);
        }
    }

    if (result == SmartDirError::NotFound || detail == QLatin1String("rule not found")) {
        return QCoreApplication::translate(
                "dfmplugin_smartdirectory::SmartDirEditorDialog",
                "Failed to save: the smart directory no longer exists. "
                "Current edits are kept; please try again.");
    }
    if (result == SmartDirError::Conflict
        || detail == QLatin1String("revision conflict")) {
        return QCoreApplication::translate(
                "dfmplugin_smartdirectory::SmartDirEditorDialog",
                "Failed to save: the smart directory was modified in another window. "
                "Current edits are kept; please try again.");
    }
    if (result == SmartDirError::IoError
        || detail.contains(QLatin1String("write"), Qt::CaseInsensitive)
        || detail.contains(QLatin1String("cannot"), Qt::CaseInsensitive)) {
        return QCoreApplication::translate(
                "dfmplugin_smartdirectory::SmartDirEditorDialog",
                "Failed to save: the local configuration file cannot be written or disk space "
                "is insufficient. Current edits are kept; please try again.");
    }
    const QString reason = detail.isEmpty() ? SmartDirDefinition::errorString(result) : detail;
    return QCoreApplication::translate(
                   "dfmplugin_smartdirectory::SmartDirEditorDialog",
                   "Failed to save: %1. Current edits are kept; please try again.")
            .arg(reason);
}

QString friendlyQueryError(const QString &error)
{
    if (error == QLatin1String("no-valid-roots"))
        return QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog", "No valid location");
    if (error == QLatin1String("no-available-target")
        || error == QLatin1String("all-targets-failed")) {
        return QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog", "Search targets are unavailable");
    }
    if (error == QLatin1String("duplicate-time-field")) {
        return QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog", "Duplicate time field");
    }
    if (error.isEmpty())
        return QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog", "Search failed");
    return error;
}

void makeWidgetTransparent(QWidget *widget)
{
    if (!widget)
        return;
    widget->setAutoFillBackground(false);
}

QPalette explicitPalette(const QPalette &source)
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

// The conditions scroller must not paint any surface of its own: the dialog
// background is provided by DDialog's translucent window chrome.
class TransparentScrollViewport final : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override {}
};

class TransparentScrollArea final : public QScrollArea
{
public:
    explicit TransparentScrollArea(QWidget *parent = nullptr)
        : QScrollArea(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setAutoFillBackground(false);
        auto *transparentViewport = new TransparentScrollViewport(this);
        transparentViewport->setObjectName(QStringLiteral("SmartDirConditionsViewport"));
        transparentViewport->setAutoFillBackground(false);
        setViewport(transparentViewport);
        if (QWidget *topLevel = window())
            topLevel->installEventFilter(this);
        syncViewportPalette();
    }

protected:
    void changeEvent(QEvent *event) override
    {
        QScrollArea::changeEvent(event);
        if (event->type() == QEvent::PaletteChange
            || event->type() == QEvent::StyleChange
            || event->type() == QEvent::ApplicationPaletteChange
            || event->type() == QEvent::ThemeChange
            || event->type() == QEvent::Polish) {
            syncViewportPalette();
        }
    }

    void showEvent(QShowEvent *event) override
    {
        if (QWidget *topLevel = window())
            topLevel->installEventFilter(this);
        QScrollArea::showEvent(event);
        syncViewportPalette();
        QTimer::singleShot(0, this, [this]() { syncViewportPalette(); });
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == window()) {
            const QEvent::Type type = event->type();
            if (type == QEvent::PaletteChange
                || type == QEvent::StyleChange
                || type == QEvent::ApplicationPaletteChange
                || type == QEvent::ThemeChange
                || type == QEvent::Polish
                || type == QEvent::Show) {
                syncViewportPalette();
            }
        }
        return QScrollArea::eventFilter(watched, event);
    }

private:
    void syncViewportPalette()
    {
        QWidget *viewportWidget = viewport();
        if (!viewportWidget)
            return;
        // Keep the viewport palette identical to the dialog theme so child
        // widgets (date edits, line edits...) inherit the normal theme colors.
        // The viewport itself stays transparent by skipping background painting
        // (empty paintEvent + autoFillBackground disabled), not by making its
        // palette colors transparent.
        const QPalette source = window() ? window()->palette() : palette();
        const QPalette target = explicitPalette(source);
        const QPalette current = viewportWidget->palette();
        if (current.color(QPalette::Window) != target.color(QPalette::Window)
            || current.color(QPalette::Base) != target.color(QPalette::Base)) {
            viewportWidget->setPalette(target);
        }
    }
};

QWidget *makeVerticalSpacer(QWidget *parent, int height)
{
    auto *spacer = new QWidget(parent);
    spacer->setObjectName(QStringLiteral("SmartDirSpacer"));
    spacer->setFixedHeight(height);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    makeWidgetTransparent(spacer);
    return spacer;
}

QIcon fileManagerAppIcon()
{
    QIcon appIcon = QIcon::fromTheme(QStringLiteral("dde-file-manager"));
    if (appIcon.isNull())
        appIcon = QIcon::fromTheme(QStringLiteral("system-file-manager"));
    if (appIcon.isNull())
        appIcon = QIcon(QStringLiteral(":/images/images/dde-file-manager.svg"));
    if (appIcon.isNull())
        appIcon = QIcon(QStringLiteral(":/images/images/dde-file-manager.png"));
    return appIcon;
}

void hideSystemTitlebarOf(QWidget *dialog)
{
    if (!dialog)
        return;
    const QList<QWidget *> directChildren =
            dialog->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget *child : directChildren) {
        if (QString::fromLatin1(child->metaObject()->className())
                    .contains(QStringLiteral("DTitlebar"))) {
            child->hide();
        }
    }
}

class SmartDirDiscardDialog final : public DDialog
{
public:
    explicit SmartDirDiscardDialog(QWidget *parent = nullptr)
        : DDialog(parent)
    {
        setObjectName(QStringLiteral("smartDirDiscardDialog"));
        setModal(true);
        setWindowModality(Qt::WindowModal);
        setOnButtonClickedClose(false);
        setCloseButtonVisible(false);
        setContentLayoutContentsMargins(QMargins(0, 0, 0, 0));
        setWindowTitle(QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog",
                                                   "Discard changes?"));
        hideSystemTitlebarOf(this);
        buildUi();
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        hideSystemTitlebarOf(this);
        DDialog::showEvent(event);
        hideSystemTitlebarOf(this);
        updateDialogSize();
        centerOnParent();
        cancelButton->setFocus(Qt::OtherFocusReason);
        QTimer::singleShot(0, this, [this]() {
            hideSystemTitlebarOf(this);
            centerOnParent();
        });
    }

private:
    static constexpr int kDialogWidth { 380 };
    static constexpr int kHeaderHeight { 50 };
    static constexpr int kMessageSpacing { 8 };
    static constexpr int kTitleHeight { 20 };
    static constexpr int kTitleSpacing { 16 };
    static constexpr int kButtonHeight { 30 };
    static constexpr int kBottomSpacing { 10 };

    void buildUi()
    {
        contentWidget = new QWidget(this);
        contentWidget->setObjectName(QStringLiteral("SmartDirDiscardContent"));
        contentWidget->setFixedWidth(kDialogWidth);
        makeWidgetTransparent(contentWidget);
        auto *rootLayout = new QVBoxLayout(contentWidget);
        rootLayout->setContentsMargins(0, 0, 0, 0);
        rootLayout->setSpacing(0);

        auto *headerWidget = new QWidget(contentWidget);
        headerWidget->setObjectName(QStringLiteral("SmartDirDiscardHeader"));
        headerWidget->setFixedSize(kDialogWidth, kHeaderHeight);
        makeWidgetTransparent(headerWidget);

        iconLabel = new QLabel(headerWidget);
        iconLabel->setObjectName(QStringLiteral("smartDirDiscardIcon"));
        iconLabel->setFixedSize(28, 28);
        iconLabel->move(10, 10);
        const QIcon appIcon = fileManagerAppIcon();
        if (!appIcon.isNull())
            iconLabel->setPixmap(appIcon.pixmap(QSize(28, 28)));
        iconLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);

        closeButton = new DDialogCloseButton(headerWidget);
        closeButton->setObjectName(QStringLiteral("smartDirDiscardCloseButton"));
        closeButton->setFixedSize(40, 40);
        closeButton->move(kDialogWidth - 40, 0);
        closeButton->setToolTip(QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog",
                                                             "Close"));
        connect(closeButton, &QAbstractButton::clicked, this, [this]() { reject(); });
        rootLayout->addWidget(headerWidget);

        auto *bodyWidget = new QWidget(contentWidget);
        bodyWidget->setObjectName(QStringLiteral("SmartDirDiscardBody"));
        makeWidgetTransparent(bodyWidget);
        auto *bodyLayout = new QVBoxLayout(bodyWidget);
        bodyLayout->setContentsMargins(20, 0, 20, 0);
        bodyLayout->setSpacing(0);

        const int textWidth = kDialogWidth - 40;
        messageLabel = new DLabel(
                QCoreApplication::translate(
                        "dfmplugin_smartdirectory::SmartDirEditorDialog",
                        "The smart directory rule has not been saved. Discarding will lose "
                        "the entered description, conditions, and name, and restore the "
                        "previous page."),
                bodyWidget);
        messageLabel->setObjectName(QStringLiteral("smartDirDiscardMessage"));
        messageLabel->setForegroundRole(DPalette::TextTitle);
        messageLabel->setWordWrap(true);
        messageLabel->setAlignment(Qt::AlignHCenter);
        messageLabel->setFixedWidth(textWidth);
        const QRect textBounds = messageLabel->fontMetrics().boundingRect(
                QRect(0, 0, textWidth, 2000),
                Qt::TextWordWrap | Qt::AlignHCenter,
                messageLabel->text());
        messageHeight = qMax(textBounds.height(),
                             messageLabel->fontMetrics().lineSpacing() * 2) + 2;
        messageLabel->setFixedHeight(messageHeight);
        bodyLayout->addWidget(messageLabel);
        bodyLayout->addSpacing(kMessageSpacing);

        titleLabel = new DLabel(QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog",
                                                            "Discard changes?"),
                                bodyWidget);
        titleLabel->setObjectName(QStringLiteral("smartDirDiscardTitle"));
        titleLabel->setForegroundRole(DPalette::TextTips);
        titleLabel->setAlignment(Qt::AlignHCenter);
        titleLabel->setFixedHeight(kTitleHeight);
        bodyLayout->addWidget(titleLabel);
        rootLayout->addWidget(bodyWidget);

        rootLayout->addSpacing(kTitleSpacing);

        auto *buttonsRow = new QWidget(contentWidget);
        buttonsRow->setObjectName(QStringLiteral("SmartDirDiscardButtons"));
        buttonsRow->setFixedHeight(kButtonHeight);
        makeWidgetTransparent(buttonsRow);
        auto *buttonsLayout = new QHBoxLayout(buttonsRow);
        buttonsLayout->setContentsMargins(20, 0, 20, 0);
        buttonsLayout->setSpacing(8);

        cancelButton = new DPushButton(QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog",
                                                                   "Cancel"),
                                       buttonsRow);
        cancelButton->setObjectName(QStringLiteral("smartDirDiscardCancelButton"));
        cancelButton->setFixedHeight(kButtonHeight);
        cancelButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        cancelButton->setDefault(true);
        connect(cancelButton, &QPushButton::clicked, this, [this]() { reject(); });
        buttonsLayout->addWidget(cancelButton, 1);

        discardButton = new DPushButton(QCoreApplication::translate("dfmplugin_smartdirectory::SmartDirEditorDialog",
                                                                    "Discard"),
                                        buttonsRow);
        discardButton->setObjectName(QStringLiteral("smartDirDiscardDiscardButton"));
        discardButton->setFixedHeight(kButtonHeight);
        discardButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        discardButton->setAutoDefault(false);
        const DPalette warningPalette = DPaletteHelper::instance()->palette(discardButton);
        QPalette buttonPalette = discardButton->palette();
        buttonPalette.setColor(QPalette::ButtonText,
                               warningPalette.color(DPalette::Active, DPalette::TextWarning));
        discardButton->setPalette(buttonPalette);
        connect(discardButton, &QPushButton::clicked, this, [this]() { accept(); });
        buttonsLayout->addWidget(discardButton, 1);

        rootLayout->addWidget(buttonsRow);
        rootLayout->addSpacing(kBottomSpacing);

        addContent(contentWidget);
        updateDialogSize();
    }

    int contentHeight() const
    {
        return kHeaderHeight + messageHeight + kMessageSpacing + kTitleHeight
                + kTitleSpacing + kButtonHeight + kBottomSpacing;
    }

    void updateDialogSize()
    {
        if (contentWidget)
            contentWidget->setFixedHeight(contentHeight());
        setFixedSize(kDialogWidth, contentHeight() + 10);
        if (layout()) {
            layout()->invalidate();
            layout()->activate();
        }
    }

    void centerOnParent()
    {
        QWidget *target = parentWidget() ? parentWidget()->window() : nullptr;
        if (!target || !target->isVisible() || target->width() <= 0
            || target->height() <= 0) {
            moveToCenter();
            return;
        }
        const QRect geometry = target->geometry();
        const QSize dialogSize = size();
        const QPoint topLeft(geometry.x() + (geometry.width() - dialogSize.width()) / 2,
                             geometry.y() + (geometry.height() - dialogSize.height()) / 2);
        if (WindowUtils::isWayLand()) {
            if (QWindow *handle = windowHandle())
                ddeshell::setPositionHint(handle, topLeft);
            return;
        }
        moveToCenterByRect(geometry);
    }

    QWidget *contentWidget { nullptr };
    QLabel *iconLabel { nullptr };
    DDialogCloseButton *closeButton { nullptr };
    DLabel *messageLabel { nullptr };
    DLabel *titleLabel { nullptr };
    DPushButton *cancelButton { nullptr };
    DPushButton *discardButton { nullptr };
    int messageHeight { 0 };
};

}   // namespace

SmartDirEditorDialog::SmartDirEditorDialog(quint64 winId,
                                           Mode mode,
                                           const QString &ruleId,
                                           QWidget *parent,
                                           const SmartDirEditorState *initialState)
    : DDialog(parent)
    , editorMode(mode)
    , windowId(winId)
    , editingRuleId(ruleId)
{
    setModal(true);
    setWindowModality(Qt::WindowModal);
    setOnButtonClickedClose(false);
    setCloseButtonVisible(false);
    setWindowTitle(editorMode == Mode::Edit ? tr("Edit smart directory")
                                            : tr("New smart directory"));
    hideSystemTitlebar();

    entry = windowId != 0 ? windowCurrentUrl() : QUrl();
    if (!entry.isValid())
        entry = SmartDirHelper::homeRootUrl();

    previewId = QStringLiteral("preview-")
            + QUuid::createUuid().toString(QUuid::WithoutBraces);
    currentPreviewUrl = SmartDirHelper::previewUrl(previewId);

    const int debounceMs = SmartDirConfig::instance()->previewDebounceMs();
    parseTimer = new QTimer(this);
    parseTimer->setSingleShot(true);
    parseTimer->setInterval(debounceMs);
    connect(parseTimer, &QTimer::timeout, this, &SmartDirEditorDialog::applyParsedDescription);

    previewTimer = new QTimer(this);
    previewTimer->setSingleShot(true);
    previewTimer->setInterval(debounceMs);
    connect(previewTimer, &QTimer::timeout, this, &SmartDirEditorDialog::applyPreviewNow);

    buildUi();

    if (editorMode == Mode::Edit) {
        const SmartDirDefinition *definition =
                SmartDirStorage::instance()->definition(editingRuleId);
        if (definition && definition->kind == SmartDirKind::User) {
            originalDefinition = *definition;
            expectedRevision = definition->revision;
            nameManuallyEdited = true;   // existing name is protected while editing
            nameFollowsDescription = definition->nameFollowsDescription;
            originalQuerySignature = SmartDirEditorModel::querySignature(originalDefinition);
            entryIsEditingResult = UniversalUtils::urlEquals(
                    entry, SmartDirHelper::resultUrl(editingRuleId));
            populateState(SmartDirEditorModel::fromDefinition(*definition));
        } else {
            populateState(SmartDirEditorState());
        }
    } else if (initialState) {
        nameManuallyEdited = false;
        nameFollowsDescription = true;
        populateState(*initialState);
        QTimer::singleShot(0, this, [this]() {
            if (!finished && !previewActive && !inPlacePreview)
                applyPreviewNow();
        });
    } else {
        nameManuallyEdited = false;
        nameFollowsDescription = true;
        SmartDirEditorState initial;
        initial.name = SmartDirEditorModel::autoName(QString(), {});
        initial.targets = SmartDirEditorModel::defaultTargets();
        populateState(initial);
    }

    connect(SmartDirQueryCoordinator::instance(), &SmartDirQueryCoordinator::stateChanged,
            this, [this](const SmartDirQueryState &state) {
                if ((previewActive && state.url == currentPreviewUrl)
                    || (inPlacePreview && state.url == entry))
                    onPreviewState(state);
            });
}

SmartDirEditorDialog::~SmartDirEditorDialog()
{
    if (parseTimer)
        parseTimer->stop();
    if (previewTimer)
        previewTimer->stop();
    cleanupPreview();
}

void SmartDirEditorDialog::buildUi()
{
    QRect available;
    if (QScreen *currentScreen = screen())
        available = currentScreen->availableGeometry();
    else if (QGuiApplication::primaryScreen())
        available = QGuiApplication::primaryScreen()->availableGeometry();
    if (!available.isValid())
        available = QRect(0, 0, 1280, 800);

    dialogWidth = qMin(440, qMax(360, available.width() - 24));
    const int contentWidth = dialogWidth - 40;
    setFixedWidth(dialogWidth);
    setContentLayoutContentsMargins(QMargins(0, 0, 0, 0));

    contentWidget = new QWidget(this);
    contentWidget->setObjectName(QStringLiteral("SmartDirEditorContent"));
    makeWidgetTransparent(contentWidget);
    contentWidget->setFixedWidth(dialogWidth);
    auto *rootLayout = new QVBoxLayout(contentWidget);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    // Header: app icon at the top-left, centered title, close button top-right.
    // The dialog chrome (translucent background, rounded corners) is drawn by
    // DTK/DDialog; only the static layout is built here.
    headerWidget = new QWidget(contentWidget);
    headerWidget->setObjectName(QStringLiteral("SmartDirEditorHeader"));
    makeWidgetTransparent(headerWidget);
    headerWidget->setFixedSize(dialogWidth, 87);

    auto *appIconLabel = new QLabel(headerWidget);
    appIconLabel->setObjectName(QStringLiteral("smartDirAppIcon"));
    appIconLabel->setFixedSize(20, 20);
    appIconLabel->move(10, 10);
    const QIcon appIcon = fileManagerAppIcon();
    if (!appIcon.isNull())
        appIconLabel->setPixmap(appIcon.pixmap(QSize(20, 20)));
    appIconLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    auto *titleLabel = new DLabel(editorMode == Mode::Edit ? tr("Edit smart directory")
                                                           : tr("New smart directory"),
                                  headerWidget);
    titleLabel->setForegroundRole(DPalette::TextTitle);
    titleLabel->setObjectName(QStringLiteral("smartDirTitleLabel"));
    titleLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    titleLabel->setGeometry(20, 44, contentWidth, 26);
    titleLabel->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    dialogCloseButton = new DDialogCloseButton(headerWidget);
    dialogCloseButton->setObjectName(QStringLiteral("smartDirCloseButton"));
    dialogCloseButton->setFixedSize(40, 40);
    dialogCloseButton->move(dialogWidth - 40, 0);
    dialogCloseButton->setToolTip(tr("Close"));
    connect(dialogCloseButton, &QAbstractButton::clicked, this,
            &SmartDirEditorDialog::attemptClose);

    rootLayout->addWidget(headerWidget);

    bodyWidget = new QWidget(contentWidget);
    bodyWidget->setObjectName(QStringLiteral("SmartDirEditorBody"));
    makeWidgetTransparent(bodyWidget);
    bodyLayout = new QVBoxLayout(bodyWidget);
    bodyLayout->setContentsMargins(20, 0, 20, 6);
    bodyLayout->setSpacing(0);
    rootLayout->addWidget(bodyWidget);

    descriptionSection = new QWidget(bodyWidget);
    descriptionSection->setObjectName(QStringLiteral("SmartDirDescriptionSection"));
    descriptionSection->setFixedWidth(contentWidth);
    descriptionSection->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    makeWidgetTransparent(descriptionSection);
    auto *descriptionLayout = new QVBoxLayout(descriptionSection);
    descriptionLayout->setContentsMargins(0, 0, 0, 0);
    descriptionLayout->setSpacing(0);

    auto *descriptionLabel = new DLabel(tr("Describe the file collection"),
                                        descriptionSection);
    descriptionLabel->setForegroundRole(DPalette::TextTitle);
    descriptionLabel->setObjectName(QStringLiteral("smartDirDescriptionLabel"));
    descriptionLayout->addWidget(descriptionLabel);
    descriptionLayout->addSpacing(10);

    descriptionEdit = new DLineEdit(descriptionSection);
    descriptionEdit->setObjectName(QStringLiteral("smartDirDescriptionEdit"));
    descriptionEdit->setFixedHeight(30);
    descriptionEdit->setClearButtonEnabled(true);
    descriptionEdit->setPlaceholderText(
            tr("For example: invoice PDFs modified in the last 30 days"));
    connect(descriptionEdit, &DLineEdit::textEdited, this,
            [this](const QString &) { onDescriptionEdited(); });
    connect(descriptionEdit, &DLineEdit::focusChanged, this, [this](bool focused) {
        if (!focused)
            updateDescriptionUi(true);
    });
    descriptionLayout->addWidget(descriptionEdit);
    bodyLayout->addWidget(descriptionSection);

    auto *spacerAfterDescription = makeVerticalSpacer(bodyWidget, 20);
    bodyLayout->addWidget(spacerAfterDescription);

    classificationRow = new QWidget(bodyWidget);
    classificationRow->setObjectName(QStringLiteral("SmartDirClassificationHeader"));
    classificationRow->setFixedWidth(contentWidth);
    classificationRow->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    makeWidgetTransparent(classificationRow);
    auto *classificationLayout = new QHBoxLayout(classificationRow);
    classificationLayout->setContentsMargins(0, 0, 0, 0);
    classificationLayout->setSpacing(8);

    auto *conditionsTitleLabel = new DLabel(tr("Classification conditions"),
                                            classificationRow);
    conditionsTitleLabel->setForegroundRole(DPalette::TextTitle);
    conditionsTitleLabel->setObjectName(QStringLiteral("smartDirConditionsTitle"));
    conditionsTitleLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    classificationLayout->addWidget(conditionsTitleLabel);

    auto *previewStatus = new DLabel(classificationRow);
    previewStatus->setForegroundRole(DPalette::TextTips);
    previewStatusLabel = previewStatus;
    previewStatusLabel->setObjectName(QStringLiteral("smartDirPreviewStatus"));
    previewStatusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    previewStatusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    previewStatusLabel->setMinimumWidth(0);
    previewStatusLabel->setWordWrap(false);
    previewStatusLabel->hide();
    classificationLayout->addWidget(previewStatusLabel, 1);

    bodyLayout->addWidget(classificationRow);

    auto *spacerAfterClassification = makeVerticalSpacer(bodyWidget, 10);
    bodyLayout->addWidget(spacerAfterClassification);

    conditionsScroll = new TransparentScrollArea(bodyWidget);
    conditionsScroll->setObjectName(QStringLiteral("SmartDirConditionsScroll"));
    conditionsScroll->setWidgetResizable(true);
    conditionsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    conditionsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    conditionsScroll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    makeWidgetTransparent(conditionsScroll);

    conditionsContainer = new QWidget(conditionsScroll);
    conditionsContainer->setObjectName(QStringLiteral("SmartDirConditionsContainer"));
    makeWidgetTransparent(conditionsContainer);
    conditionsLayout = new QVBoxLayout(conditionsContainer);
    conditionsLayout->setContentsMargins(0, 0, 0, 0);
    conditionsLayout->setSpacing(0);
    conditionsLayout->setAlignment(Qt::AlignTop);
    conditionsScroll->setWidget(conditionsContainer);
    makeWidgetTransparent(conditionsContainer);
    makeWidgetTransparent(conditionsScroll->viewport());
    bodyLayout->addWidget(conditionsScroll);

    spacerAfterConditions = makeVerticalSpacer(bodyWidget, 8);
    spacerAfterConditions->hide();
    bodyLayout->addWidget(spacerAfterConditions);

    addConditionButton = new DPushButton(QStringLiteral("+ ") + tr("Add condition"), bodyWidget);
    addConditionButton->setObjectName(QStringLiteral("smartDirAddCondition"));
    addConditionButton->setFixedWidth(contentWidth);
    addConditionButton->setFixedHeight(30);
    addConditionButton->setCursor(Qt::PointingHandCursor);
    connect(addConditionButton, &QPushButton::clicked, this,
            &SmartDirEditorDialog::addNextCondition);
    bodyLayout->addWidget(addConditionButton, 0, Qt::AlignLeft);

    auto *spacerBeforeName = makeVerticalSpacer(bodyWidget, 20);
    bodyLayout->addWidget(spacerBeforeName);

    nameSection = new QWidget(bodyWidget);
    nameSection->setObjectName(QStringLiteral("SmartDirNameSection"));
    nameSection->setFixedWidth(contentWidth);
    nameSection->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    makeWidgetTransparent(nameSection);
    auto *nameSectionLayout = new QVBoxLayout(nameSection);
    nameSectionLayout->setContentsMargins(0, 0, 0, 0);
    nameSectionLayout->setSpacing(0);

    auto *nameHeader = new QHBoxLayout;
    nameHeader->setContentsMargins(0, 0, 0, 0);
    nameHeader->setSpacing(8);
    auto *nameLabel = new DLabel(tr("Name"), nameSection);
    nameLabel->setForegroundRole(DPalette::TextTitle);
    nameLabel->setObjectName(QStringLiteral("smartDirNameLabel"));
    nameHeader->addWidget(nameLabel);
    nameHeader->addStretch(1);
    auto *restoreName = new DLabel(nameSection);
    restoreNameLabel = restoreName;
    restoreNameLabel->setObjectName(QStringLiteral("smartDirRestoreName"));
    restoreNameLabel->setTextFormat(Qt::RichText);
    restoreNameLabel->setOpenExternalLinks(false);
    restoreNameLabel->setText(QStringLiteral(
            "<style> a {text-decoration: none; color: #0081FF;} a:hover {color: #40A9FF;} </style>"
            "<a href=\"restore\">%1</a>")
                                      .arg(tr("Restore auto name")));
    restoreNameLabel->setTextInteractionFlags(Qt::LinksAccessibleByMouse);
    restoreNameLabel->setCursor(Qt::PointingHandCursor);
    restoreNameLabel->hide();
    connect(restoreNameLabel, &QLabel::linkActivated, this,
            [this](const QString &) { restoreAutoName(); });
    nameHeader->addWidget(restoreNameLabel);
    nameSectionLayout->addLayout(nameHeader);
    nameSectionLayout->addSpacing(10);

    nameEdit = new DLineEdit(nameSection);
    nameEdit->setObjectName(QStringLiteral("smartDirNameEdit"));
    nameEdit->setFixedHeight(30);
    nameEdit->setClearButtonEnabled(true);
    connect(nameEdit, &DLineEdit::textEdited, this, [this](const QString &) { onNameEdited(); });
    connect(nameEdit, &DLineEdit::focusChanged, this, [this](bool focused) {
        if (!focused)
            updateNameUi(true);
    });
    nameSectionLayout->addWidget(nameEdit);
    bodyLayout->addWidget(nameSection);

    validationContainer = new QWidget(bodyWidget);
    validationContainer->setObjectName(QStringLiteral("SmartDirValidationContainer"));
    validationContainer->setFixedWidth(contentWidth);
    validationContainer->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    makeWidgetTransparent(validationContainer);
    auto *validationLayout = new QVBoxLayout(validationContainer);
    validationLayout->setContentsMargins(0, 6, 0, 0);
    validationLayout->setSpacing(0);
    auto *validation = new DLabel(validationContainer);
    validation->setForegroundRole(DPalette::TextWarning);
    validationLabel = validation;
    validationLabel->setObjectName(QStringLiteral("smartDirValidationLabel"));
    validationLabel->setWordWrap(true);
    validationLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    validationLabel->setTextFormat(Qt::PlainText);
    validationLayout->addWidget(validationLabel);
    validationContainer->hide();
    bodyLayout->addWidget(validationContainer);

    auto *spacerBeforeButtons = makeVerticalSpacer(bodyWidget, 10);
    bodyLayout->addWidget(spacerBeforeButtons);

    auto *buttonsRow = new QWidget(bodyWidget);
    buttonsRow->setObjectName(QStringLiteral("SmartDirButtonsRow"));
    buttonsRow->setFixedWidth(contentWidth);
    buttonsRow->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    makeWidgetTransparent(buttonsRow);
    auto *buttonsLayout = new QHBoxLayout(buttonsRow);
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    buttonsLayout->setSpacing(6);
    cancelButton = new DPushButton(tr("Cancel"), buttonsRow);
    cancelButton->setObjectName(QStringLiteral("smartDirCancelButton"));
    cancelButton->setFixedHeight(30);
    cancelButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(cancelButton, &QPushButton::clicked, this, &SmartDirEditorDialog::attemptClose);
    buttonsLayout->addWidget(cancelButton, 1);

    saveButton = new DSuggestButton(tr("Save"), buttonsRow);
    saveButton->setObjectName(QStringLiteral("smartDirSaveButton"));
    saveButton->setFixedHeight(30);
    saveButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    saveButton->setDefault(true);
    connect(saveButton, &QPushButton::clicked, this, [this]() { onSaveClicked(); });
    buttonsLayout->addWidget(saveButton, 1);
    bodyLayout->addWidget(buttonsRow);

    addContent(contentWidget);
}

void SmartDirEditorDialog::populateState(const SmartDirEditorState &state)
{
    updatingUi = true;
    descriptionEdit->setText(state.description);
    nameEdit->setText(state.name);
    targets = state.targets;
    targetsExplicit = state.targetsExplicit;
    entryKind = state.entryKind;
    hiddenOnly = state.hiddenOnly;
    includeHidden = state.includeHidden;
    mimeCategories = state.mimeCategories;
    excludeNamePatterns = state.excludeNamePatterns;
    clearFieldAlerts();
    clearConditionRows();
    for (const SmartDirEditorCondition &condition : state.conditions)
        addConditionRow(condition);
    updatingUi = false;

    refreshRowOptions();
    updateAddConditionButton();
    updateConditionsLayout();
    scheduleConditionsLayoutRefresh();
    updateAutoName();
    updateNameUi();
    updateValidation();
    updatePreviewStatusLabel();
}

void SmartDirEditorDialog::updateAutoName()
{
    if (!nameEdit || editorMode != Mode::Create || nameManuallyEdited)
        return;
    const QString computed = SmartDirEditorModel::autoName(
            descriptionEdit ? descriptionEdit->text() : QString(), rowConditions());
    if (nameEdit->text() == computed)
        return;
    const bool wasUpdating = updatingUi;
    updatingUi = true;
    nameEdit->setText(computed);
    updatingUi = wasUpdating;
}

void SmartDirEditorDialog::recheckFieldAlert(const QString &key, QWidget *target,
                                             const QString &message)
{
    if (message.isEmpty()) {
        if (fieldAlerts.contains(key))
            applyFieldAlert(key, target, QString(), false);
        return;
    }
    if (fieldAlerts.contains(key))
        applyFieldAlert(key, target, message, false);
}

void SmartDirEditorDialog::updateNameUi(bool introduce)
{
    if (!nameEdit)
        return;
    if (restoreNameLabel)
        restoreNameLabel->setVisible(editorMode == Mode::Create && nameManuallyEdited);
    const SmartDirEditorState state = currentState();
    const QString error = SmartDirEditorModel::nameError(state);

    if (!introduce) {
        recheckFieldAlert(QStringLiteral("name"), nameEdit, error);
    } else {
        // Empty is reported on blur/submit, not when the user clears the
        // field while it still has focus; over-length and whitespace-only
        // text are real-time checks and show their bubble immediately.
        const bool focused = nameEdit->lineEdit() && nameEdit->lineEdit()->hasFocus();
        if (state.name.isEmpty() && focused)
            recheckFieldAlert(QStringLiteral("name"), nameEdit, error);
        else
            applyFieldAlert(QStringLiteral("name"), nameEdit, error, true);
    }
    if (contentWidget) {
        updateDialogSize();
        QTimer::singleShot(0, this, [this]() {
            if (!finished && contentWidget)
                updateDialogSize();
        });
    }
}

void SmartDirEditorDialog::updateDescriptionUi(bool introduce)
{
    if (!descriptionEdit)
        return;
    const QString error = SmartDirEditorModel::descriptionError(
            descriptionEdit->text(), SmartDirConfig::instance()->maxDescriptionLength());
    if (introduce)
        applyFieldAlert(QStringLiteral("nl"), descriptionEdit, error, true);
    else
        recheckFieldAlert(QStringLiteral("nl"), descriptionEdit, error);
}

void SmartDirEditorDialog::onDescriptionEdited()
{
    if (updatingUi || finished)
        return;
    markDirty();
    if (editorMode == Mode::Create && !nameManuallyEdited)
        updateAutoName();
    if (parseTimer)
        parseTimer->start();
    updateDescriptionUi(true);
    updateValidation();
}

void SmartDirEditorDialog::onNameEdited()
{
    if (updatingUi || finished)
        return;
    nameManuallyEdited = true;
    nameFollowsDescription = false;
    markDirty();
    updateNameUi(true);
    updateValidation();
    schedulePreviewUpdate();
}

void SmartDirEditorDialog::restoreAutoName()
{
    if (updatingUi || finished)
        return;
    nameManuallyEdited = false;
    nameFollowsDescription = true;
    markDirty();
    updateAutoName();
    updateNameUi();
    updateValidation();
    schedulePreviewUpdate();
}

void SmartDirEditorDialog::addConditionRow(const SmartDirEditorCondition &condition)
{
    auto *row = new SmartDirConditionRow(condition, conditionsContainer);
    conditionsLayout->addWidget(row);
    conditionRows.append(row);
    const QString token = QStringLiteral("row%1").arg(++rowTokenSeq);
    rowTokens.insert(row, token);
    row->setFieldIssueHandler([this, row](const QString &localKey, QWidget *target,
                                          const QString &message, bool showBubble) {
        handleRowFieldIssue(row, localKey, target, message, showBubble);
    });
    connect(row, &SmartDirConditionRow::conditionChanged, this,
            [this, row]() { onRowConditionChanged(row); });
    connect(row, &SmartDirConditionRow::structureChanged, this,
            [this, row]() { onRowStructureChanged(row); });
    connect(row, &SmartDirConditionRow::deleteRequested, this,
            [this, row]() { removeConditionRow(row); });
}

void SmartDirEditorDialog::removeConditionRow(SmartDirConditionRow *row)
{
    if (!row || !conditionRows.contains(row))
        return;
    clearRowFieldAlerts(row);
    rowTokens.remove(row);
    conditionRows.removeAll(row);
    conditionsLayout->removeWidget(row);
    row->deleteLater();

    if (updatingUi)
        return;

    markDirty();
    refreshRowOptions();
    updateAddConditionButton();
    updateConditionsLayout();
    scheduleConditionsLayoutRefresh();
    updateAutoName();
    updateNameUi();
    updateValidation();
    schedulePreviewUpdate();
}

void SmartDirEditorDialog::clearConditionRows()
{
    for (SmartDirConditionRow *row : conditionRows) {
        clearRowFieldAlerts(row);
        rowTokens.remove(row);
        conditionsLayout->removeWidget(row);
        row->deleteLater();
    }
    conditionRows.clear();
}

void SmartDirEditorDialog::addNextCondition()
{
    if (finished || !addConditionButton)
        return;

    SmartDirEditorDimension dimension = SmartDirEditorDimension::Keyword;
    SmartDirTimeField timeField = SmartDirTimeField::Modified;
    if (!nextAvailableDimension(&dimension, &timeField))
        return;

    SmartDirEditorCondition condition;
    switch (dimension) {
    case SmartDirEditorDimension::Keyword:
        condition = SmartDirEditorCondition::makeKeyword();
        break;
    case SmartDirEditorDimension::FileType:
        condition = SmartDirEditorCondition::makeFileType();
        break;
    case SmartDirEditorDimension::Time:
        condition = SmartDirEditorCondition::makeEmptyTime(timeField);
        break;
    case SmartDirEditorDimension::Location:
        condition = SmartDirEditorCondition::makeLocation();
        break;
    case SmartDirEditorDimension::Size:
        condition = SmartDirEditorCondition::makeSize();
        break;
    }

    // Adding an empty row changes the form, so any earlier position-B error
    // clears immediately.
    globalError.clear();
    updateSaveErrorUi();

    addConditionRow(condition);
    SmartDirConditionRow *newRow = conditionRows.last();
    markDirty();
    refreshRowOptions();
    updateAddConditionButton();
    updateConditionsLayout();
    scheduleConditionsLayoutRefresh();
    updateAutoName();
    updateValidation();
    schedulePreviewUpdate();

    QTimer::singleShot(0, this, [this, newRow]() {
        if (conditionsScroll && conditionRows.contains(newRow))
            conditionsScroll->ensureWidgetVisible(newRow);
    });
}

bool SmartDirEditorDialog::nextAvailableDimension(SmartDirEditorDimension *dimension,
                                                  SmartDirTimeField *timeField) const
{
    QSet<SmartDirEditorDimension> usedDimensions;
    QSet<int> usedTimeFields;
    for (SmartDirConditionRow *row : conditionRows) {
        usedDimensions.insert(row->dimension());
        if (row->dimension() == SmartDirEditorDimension::Time)
            usedTimeFields.insert(static_cast<int>(row->condition().time.field));
    }

    const QList<SmartDirEditorDimension> order {
        SmartDirEditorDimension::Keyword,
        SmartDirEditorDimension::FileType,
        SmartDirEditorDimension::Time,
        SmartDirEditorDimension::Location,
        SmartDirEditorDimension::Size
    };
    const QList<SmartDirTimeField> fields = SmartDirEditorModel::timeFields();
    for (SmartDirEditorDimension candidate : order) {
        // Time joins the first pass once; extra time rows are only added
        // after every other dimension already exists.
        if (candidate == SmartDirEditorDimension::Time) {
            if (!usedDimensions.contains(SmartDirEditorDimension::Time)) {
                for (SmartDirTimeField field : fields) {
                    if (usedTimeFields.contains(static_cast<int>(field)))
                        continue;
                    if (dimension)
                        *dimension = candidate;
                    if (timeField)
                        *timeField = field;
                    return true;
                }
            }
            continue;
        }
        if (!usedDimensions.contains(candidate)) {
            if (dimension)
                *dimension = candidate;
            if (timeField)
                *timeField = fields.isEmpty() ? SmartDirTimeField::Modified : fields.first();
            return true;
        }
    }
    // All dimensions already exist: append another unused time field.
    if (usedTimeFields.size() < fields.size()) {
        for (SmartDirTimeField field : fields) {
            if (usedTimeFields.contains(static_cast<int>(field)))
                continue;
            if (dimension)
                *dimension = SmartDirEditorDimension::Time;
            if (timeField)
                *timeField = field;
            return true;
        }
    }
    return false;
}

bool SmartDirEditorDialog::nextUnusedTimeField(SmartDirTimeField *field) const
{
    QSet<int> used;
    for (SmartDirConditionRow *row : conditionRows) {
        if (row->dimension() == SmartDirEditorDimension::Time)
            used.insert(static_cast<int>(row->condition().time.field));
    }
    const QList<SmartDirTimeField> fields = SmartDirEditorModel::timeFields();
    for (SmartDirTimeField candidate : fields) {
        if (!used.contains(static_cast<int>(candidate))) {
            if (field)
                *field = candidate;
            return true;
        }
    }
    if (field)
        *field = fields.isEmpty() ? SmartDirTimeField::Modified : fields.first();
    return false;
}

void SmartDirEditorDialog::refreshRowOptions()
{
    for (int index = 0; index < conditionRows.size(); ++index) {
        SmartDirConditionRow *row = conditionRows.at(index);
        QSet<SmartDirEditorDimension> otherDimensions;
        QSet<int> otherTimeFields;
        for (int other = 0; other < conditionRows.size(); ++other) {
            if (other == index)
                continue;
            SmartDirConditionRow *otherRow = conditionRows.at(other);
            otherDimensions.insert(otherRow->dimension());
            if (otherRow->dimension() == SmartDirEditorDimension::Time)
                otherTimeFields.insert(static_cast<int>(otherRow->condition().time.field));
        }
        row->setUnusedTimeFieldProvider([this]() {
            SmartDirTimeField field = SmartDirTimeField::Modified;
            nextUnusedTimeField(&field);
            return field;
        });
        row->setUsedByOthers(otherDimensions, otherTimeFields);
    }
}

void SmartDirEditorDialog::updateAddConditionButton()
{
    if (!addConditionButton)
        return;
    QSet<SmartDirEditorDimension> usedDimensions;
    QSet<int> usedTimeFields;
    for (SmartDirConditionRow *row : conditionRows) {
        usedDimensions.insert(row->dimension());
        if (row->dimension() == SmartDirEditorDimension::Time)
            usedTimeFields.insert(static_cast<int>(row->condition().time.field));
    }

    bool available = false;
    for (SmartDirEditorDimension dimension : { SmartDirEditorDimension::Keyword,
                                               SmartDirEditorDimension::FileType,
                                               SmartDirEditorDimension::Time,
                                               SmartDirEditorDimension::Location,
                                               SmartDirEditorDimension::Size }) {
        if (dimension == SmartDirEditorDimension::Time) {
            if (usedTimeFields.size() < SmartDirEditorModel::timeFields().size()) {
                available = true;
                break;
            }
        } else if (!usedDimensions.contains(dimension)) {
            available = true;
            break;
        }
    }
    addConditionButton->setEnabled(available);
    addConditionButton->setText(QStringLiteral("+ ") + tr("Add condition"));
    addConditionButton->setVisible(available);
}

void SmartDirEditorDialog::updateConditionsLayout()
{
    if (!conditionsScroll || !conditionsContainer || !conditionsLayout || !addConditionButton)
        return;

    while (QLayoutItem *item = conditionsLayout->takeAt(0))
        delete item;

    int totalHeight = 0;
    for (int index = 0; index < conditionRows.size(); ++index) {
        SmartDirConditionRow *row = conditionRows.at(index);
        if (row->parentWidget() != conditionsContainer)
            row->setParent(conditionsContainer);
        conditionsLayout->addWidget(row);
        row->updateGeometry();
        row->show();
        const int rowHeight = qMax(row->sizeHint().height(), row->minimumSizeHint().height());
        totalHeight += rowHeight;
        if (index + 1 < conditionRows.size()) {
            const int gap = row->dimension() == SmartDirEditorDimension::Keyword
                    ? 16
                    : (row->dimension() == SmartDirEditorDimension::FileType ? 17 : 16);
            conditionsLayout->addSpacing(gap);
            totalHeight += gap;
        }
    }

    conditionsLayout->invalidate();
    conditionsContainer->updateGeometry();
    conditionsLayout->activate();

    if (conditionRows.isEmpty()) {
        conditionsScroll->hide();
        conditionsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    } else {
        conditionsScroll->show();
        if (conditionRows.size() > 3) {
            conditionsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
            conditionsScroll->setFixedHeight(168);
        } else {
            conditionsScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
            conditionsScroll->setFixedHeight(qMax(30, totalHeight));
        }
    }

    const bool addVisible = !addConditionButton->isHidden();
    if (spacerAfterConditions)
        spacerAfterConditions->setVisible(!conditionRows.isEmpty() && addVisible);

    updateDialogSize();
}

void SmartDirEditorDialog::scheduleConditionsLayoutRefresh()
{
    if (layoutRefreshScheduled || finished)
        return;
    layoutRefreshScheduled = true;
    QTimer::singleShot(0, this, [this]() {
        layoutRefreshScheduled = false;
        if (!finished)
            updateConditionsLayout();
    });
}

void SmartDirEditorDialog::updateDialogSize()
{
    if (!contentWidget || !headerWidget || !bodyWidget || !bodyLayout)
        return;

    if (descriptionSection && descriptionSection->layout())
        descriptionSection->layout()->invalidate();
    if (classificationRow && classificationRow->layout())
        classificationRow->layout()->invalidate();
    if (nameSection && nameSection->layout())
        nameSection->layout()->invalidate();
    if (conditionsLayout)
        conditionsLayout->invalidate();
    bodyLayout->invalidate();
    bodyWidget->updateGeometry();
    bodyLayout->activate();

    // Word-wrapped labels report their final height through heightForWidth();
    // apply it before measuring so the dialog size settles in one pass.
    bool wrappedHeightChanged = false;
    const int fallbackWidth = qMax(120, dialogWidth - 40);
    for (QLabel *label : { validationLabel }) {
        if (!label)
            continue;
        const bool shown = !label->isHidden() && !label->parentWidget()->isHidden();
        const int width = label->width() > 0 ? label->width() : fallbackWidth;
        int wantedHeight = 0;
        if (shown) {
            const int h = label->heightForWidth(width);
            wantedHeight = h > 0 ? h : label->sizeHint().height();
        }
        if (label->minimumHeight() != wantedHeight) {
            label->setMinimumHeight(wantedHeight);
            wrappedHeightChanged = true;
        }
    }
    if (wrappedHeightChanged) {
        bodyLayout->invalidate();
        bodyLayout->activate();
    }

    int bodyHeight = bodyLayout->sizeHint().height();
    int contentHeight = headerWidget->height() + bodyHeight;
    int dialogHeight = contentHeight + 10;   // DDialog keeps a 10px bottom strip

    int availableHeight = 800;
    if (QScreen *currentScreen = screen())
        availableHeight = currentScreen->availableGeometry().height();
    else if (QGuiApplication::primaryScreen())
        availableHeight = QGuiApplication::primaryScreen()->availableGeometry().height();
    const int maxDialogHeight = qMax(360, availableHeight - 40);

    if (dialogHeight > maxDialogHeight && conditionsScroll && !conditionsScroll->isHidden()) {
        const int overflow = dialogHeight - maxDialogHeight;
        const int currentConditionsHeight = conditionsScroll->height() > 0
                ? conditionsScroll->height()
                : conditionsScroll->sizeHint().height();
        const int newConditionsHeight = qMax(60, currentConditionsHeight - overflow);
        conditionsScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        conditionsScroll->setVerticalScrollBarPolicy(
                newConditionsHeight < currentConditionsHeight
                        ? Qt::ScrollBarAsNeeded
                        : Qt::ScrollBarAlwaysOff);
        conditionsScroll->setFixedHeight(newConditionsHeight);
        bodyLayout->invalidate();
        bodyLayout->activate();
        bodyHeight = bodyLayout->sizeHint().height();
        contentHeight = headerWidget->height() + bodyHeight;
        dialogHeight = qMin(contentHeight + 10, maxDialogHeight);
    }

    contentWidget->setFixedHeight(contentHeight);
    setFixedSize(dialogWidth, dialogHeight);
    if (layout()) {
        layout()->invalidate();
        layout()->activate();
    }
}

void SmartDirEditorDialog::onRowConditionChanged(SmartDirConditionRow *row)
{
    Q_UNUSED(row)
    if (updatingUi || finished)
        return;
    markDirty();
    updateAutoName();
    updateNameUi();
    updateValidation();
    updateConditionsLayout();
    scheduleConditionsLayoutRefresh();
    schedulePreviewUpdate();
}

void SmartDirEditorDialog::onRowStructureChanged(SmartDirConditionRow *row)
{
    Q_UNUSED(row)
    if (updatingUi || finished)
        return;
    markDirty();
    refreshRowOptions();
    updateAddConditionButton();
    updateAutoName();
    updateNameUi();
    updateValidation();
    updateConditionsLayout();
    scheduleConditionsLayoutRefresh();
    schedulePreviewUpdate();
}

QList<SmartDirEditorCondition> SmartDirEditorDialog::rowConditions() const
{
    QList<SmartDirEditorCondition> conditions;
    conditions.reserve(conditionRows.size());
    for (SmartDirConditionRow *row : conditionRows)
        conditions.append(row->condition());
    return conditions;
}

SmartDirEditorState SmartDirEditorDialog::currentState() const
{
    SmartDirEditorState state;
    state.description = descriptionEdit ? descriptionEdit->text() : QString();
    state.name = nameEdit ? nameEdit->text() : QString();
    state.nameManuallyEdited = nameManuallyEdited;
    state.conditions = rowConditions();
    state.targets = targets;
    state.targetsExplicit = targetsExplicit;
    state.entryKind = entryKind;
    state.hiddenOnly = hiddenOnly;
    state.includeHidden = includeHidden;
    state.mimeCategories = mimeCategories;
    state.excludeNamePatterns = excludeNamePatterns;
    return state;
}

void SmartDirEditorDialog::parseDescriptionNow()
{
    if (parseTimer)
        parseTimer->stop();
    applyParsedDescription();
}

void SmartDirEditorDialog::applyParsedDescription()
{
    if (finished || !descriptionEdit)
        return;

    SmartDirMappedIntent parsed =
            SmartDirEditorModel::mapDescription(descriptionEdit->text());
    updatingUi = true;
    clearConditionRows();
    for (const SmartDirEditorCondition &condition : parsed.conditions)
        addConditionRow(condition);
    targets = parsed.targets;
    targetsExplicit = false;
    entryKind = parsed.entryKind;
    hiddenOnly = parsed.hiddenOnly;
    includeHidden = parsed.includeHidden;
    mimeCategories.clear();
    excludeNamePatterns = parsed.excludeNamePatterns;
    updatingUi = false;

    markDirty();
    refreshRowOptions();
    updateAddConditionButton();
    updateConditionsLayout();
    scheduleConditionsLayoutRefresh();
    updateAutoName();
    updateNameUi();
    updateValidation();
    applyPreviewNow();
}

void SmartDirEditorDialog::schedulePreviewUpdate(int delayMs)
{
    if (finished || !previewTimer)
        return;
    const int effectiveDelay = delayMs >= 0
            ? delayMs
            : SmartDirConfig::instance()->previewDebounceMs();
    previewTimer->start(effectiveDelay);
}

void SmartDirEditorDialog::applyPreviewNow()
{
    if (finished)
        return;
    if (previewTimer)
        previewTimer->stop();

    SmartDirEditorState state = currentState();
    const QList<SmartDirEditorCondition> complete =
            SmartDirEditorModel::completeConditions(state.conditions);
    const bool hasComplete = !complete.isEmpty() && !state.targets.isEmpty();

    if (!hasComplete) {
        stopPreviewAndRestore();
        updatePreviewStatusLabel();
        return;
    }

    SmartDirEditorBuildOptions options;
    options.id = previewId;
    options.revision = 1;
    options.createdAt = editorMode == Mode::Edit && originalDefinition.createdAt.isValid()
            ? originalDefinition.createdAt
            : QDateTime::currentDateTimeUtc();
    options.updatedAt = QDateTime::currentDateTimeUtc();
    options.nameFollowsDescription = nameFollowsDescription;

    SmartDirEditorState previewState = state;
    if (previewState.name.trimmed().isEmpty()) {
        previewState.name = SmartDirEditorModel::autoName(previewState.description,
                                                         previewState.conditions);
    }

    bool ok = false;
    SmartDirDefinition draft = SmartDirEditorModel::buildDefinition(
            previewState, options, &complete, &ok);
    if (!ok) {
        stopPreviewAndRestore();
        updatePreviewStatusLabel();
        return;
    }
    draft.id = previewId;
    const QString signature = SmartDirEditorModel::querySignature(draft);

    // Editing a rule from its own formal result page: while the draft query
    // is identical to the saved rule (including opening without changes or
    // editing only name/description), the page already shows this exact
    // result set. Stay on it instead of navigating to a preview URL and
    // re-running the full query. Only the first query-affecting edit enters
    // the preview URL, so cancelling untouched work costs no query at all.
    if (!previewActive && entryIsEditingResult
        && signature == originalQuerySignature) {
        inPlacePreview = true;
        waitingForPreviewState = false;
        lastPreviewSignature = signature;
        lastPreviewState = SmartDirQueryCoordinator::instance()->stateFor(entry);
        updatePreviewStatusLabel();
        return;
    }

    // Editing previews keep the rule's existing exclusions, so the preview
    // matches what saving will produce; create/search drafts start empty.
    const QStringList previewExclusions = editorMode == Mode::Edit
            ? SmartDirOperations::instance()->exclusions(editingRuleId)
            : QStringList();
    SmartDirPreviewRegistry::instance()->set(currentPreviewUrl, draft, previewExclusions);

    if (!previewActive) {
        inPlacePreview = false;
        previewActive = true;
        waitingForPreviewState = true;
        lastPreviewSignature = signature;
        lastPreviewState = SmartDirQueryState();
        navigateWindow(currentPreviewUrl);
        SmartDirReadOnlyGuard::instance()->enterPreview(windowId, currentPreviewUrl);
        updatePreviewStatusLabel();
        return;
    }

    if (signature != lastPreviewSignature) {
        lastPreviewSignature = signature;
        waitingForPreviewState = true;
        QList<QUrl> urls { currentPreviewUrl };
        dpfSlotChannel->push("dfmplugin_workspace", "slot_RefreshDir", urls);
    }
    updatePreviewStatusLabel();
}

void SmartDirEditorDialog::stopPreviewAndRestore()
{
    if (!previewActive) {
        if (inPlacePreview) {
            inPlacePreview = false;
            waitingForPreviewState = false;
            lastPreviewSignature.clear();
            lastPreviewState = SmartDirQueryState();
        }
        updatePreviewStatusLabel();
        return;
    }

    previewActive = false;
    inPlacePreview = false;
    waitingForPreviewState = false;
    lastPreviewSignature.clear();
    lastPreviewState = SmartDirQueryState();
    SmartDirPreviewRegistry::instance()->remove(currentPreviewUrl);
    SmartDirReadOnlyGuard::instance()->leavePreview(windowId);

    if (windowId != 0 && windowCurrentUrl() == currentPreviewUrl)
        navigateWindow(entry.isValid() ? entry : SmartDirHelper::homeRootUrl());

    updatePreviewStatusLabel();
}

void SmartDirEditorDialog::updatePreviewStatusLabel()
{
    if (!previewStatusLabel)
        return;

    const bool hasComplete = SmartDirEditorModel::hasCompleteCondition(rowConditions());
    const bool hasTargets = !targets.isEmpty();
    if (!hasComplete || !hasTargets || (!previewActive && !inPlacePreview)) {
        previewStatusLabel->clear();
        previewStatusLabel->hide();
        return;
    }

    QString text;
    QString tooltip;
    if (waitingForPreviewState || lastPreviewState.generation == 0
        || lastPreviewState.status == SmartDirQueryStatus::Querying) {
        text = tr("Searching locally...");
    } else if (lastPreviewState.status == SmartDirQueryStatus::Ok) {
        text = tr("Found %1 files").arg(lastPreviewState.resultCount);
    } else if (lastPreviewState.status == SmartDirQueryStatus::Empty) {
        text = tr("No matching files found");
    } else if (lastPreviewState.status == SmartDirQueryStatus::Degraded) {
        text = tr("Found %1 files (partial results)")
                       .arg(lastPreviewState.resultCount);
        tooltip = lastPreviewState.errorString;
    } else if (lastPreviewState.status == SmartDirQueryStatus::Failed) {
        text = tr("Search failed: %1").arg(
                friendlyQueryError(lastPreviewState.errorString));
        tooltip = lastPreviewState.errorString;
    }
    previewStatusLabel->setText(text);
    previewStatusLabel->setToolTip(SmartDirTextUtils::boundedToolTip(tooltip));
    previewStatusLabel->show();
}

void SmartDirEditorDialog::onPreviewState(const SmartDirQueryState &state)
{
    const QUrl activeUrl = previewActive
            ? currentPreviewUrl
            : (inPlacePreview ? entry : QUrl());
    if (activeUrl.isEmpty() || state.url != activeUrl)
        return;
    lastPreviewState = state;
    waitingForPreviewState = false;
    SmartDirReadOnlyGuard::instance()->refreshReadOnly(windowId);
    updatePreviewStatusLabel();
}

void SmartDirEditorDialog::navigateWindow(const QUrl &url)
{
    if (windowId == 0 || !url.isValid())
        return;
    if (!FMWindowsIns.findWindowById(windowId))
        return;
    dpfSignalDispatcher->publish(GlobalEventType::kChangeCurrentUrl, windowId, url);
}

QUrl SmartDirEditorDialog::windowCurrentUrl() const
{
    if (windowId == 0)
        return QUrl();
    auto *window = FMWindowsIns.findWindowById(windowId);
    return window ? window->currentUrl() : QUrl();
}

void SmartDirEditorDialog::handleExternalNavigation(const QUrl &url)
{
    if (finished)
        return;
    if (previewActive && url == currentPreviewUrl)
        return;
    if (!previewActive && entry.isValid() && url == entry)
        return;

    // Programmatic external navigation while editing (user interaction with
    // the modal parent window is blocked): end the draft without pulling the
    // user back (guide section 3.2).
    finished = true;
    if (parseTimer)
        parseTimer->stop();
    if (previewTimer)
        previewTimer->stop();
    cleanupPreview();
    scheduleClose(QUrl());
}

void SmartDirEditorDialog::cleanupPreview()
{
    if (previewActive || SmartDirPreviewRegistry::instance()->contains(currentPreviewUrl))
        SmartDirPreviewRegistry::instance()->remove(currentPreviewUrl);
    SmartDirReadOnlyGuard::instance()->leavePreview(windowId);
    previewActive = false;
    inPlacePreview = false;
    waitingForPreviewState = false;
}

QString SmartDirEditorDialog::rowToken(SmartDirConditionRow *row) const
{
    return rowTokens.value(row);
}

QString SmartDirEditorDialog::fieldAlertKeyForRow(SmartDirConditionRow *row,
                                                  const QString &localKey) const
{
    return rowToken(row) + QLatin1Char('/') + localKey;
}

void SmartDirEditorDialog::applyFieldAlert(const QString &key, QWidget *target,
                                           const QString &message, bool showBubble)
{
    QWidget *previous = fieldAlertTargets.value(key, nullptr);
    if (message.isEmpty()) {
        fieldAlerts.remove(key);
        fieldAlertTargets.remove(key);
        if (previous) {
            SmartDirFieldAlert::setAlert(previous, false);
            SmartDirFieldAlert::hideBubble(previous);
        }
        if (target && target != previous) {
            SmartDirFieldAlert::setAlert(target, false);
            SmartDirFieldAlert::hideBubble(target);
        }
        if (activeBubbleKey == key)
            activeBubbleKey.clear();
        return;
    }

    if (previous && previous != target)
        SmartDirFieldAlert::hideBubble(previous);
    fieldAlerts.insert(key, message);
    fieldAlertTargets.insert(key, target);
    if (target)
        SmartDirFieldAlert::setAlert(target, true);

    if (showBubble) {
        if (!activeBubbleKey.isEmpty() && activeBubbleKey != key) {
            QWidget *oldTarget = fieldAlertTargets.value(activeBubbleKey);
            if (oldTarget)
                SmartDirFieldAlert::hideBubble(oldTarget);
        }
        activeBubbleKey = key;
        SmartDirFieldAlert::showBubble(target, message);
    } else if (activeBubbleKey == key) {
        SmartDirFieldAlert::showBubble(target, message);
    }
}

void SmartDirEditorDialog::clearFieldAlerts()
{
    for (auto it = fieldAlertTargets.constBegin(); it != fieldAlertTargets.constEnd(); ++it) {
        if (QWidget *target = it.value()) {
            SmartDirFieldAlert::setAlert(target, false);
            SmartDirFieldAlert::hideBubble(target);
        }
    }
    fieldAlerts.clear();
    fieldAlertTargets.clear();
    activeBubbleKey.clear();
}

void SmartDirEditorDialog::clearRowFieldAlerts(SmartDirConditionRow *row)
{
    const QString token = rowToken(row);
    if (token.isEmpty())
        return;
    const QString prefix = token + QLatin1Char('/');
    QStringList keys;
    for (auto it = fieldAlerts.constBegin(); it != fieldAlerts.constEnd(); ++it) {
        if (it.key().startsWith(prefix))
            keys.append(it.key());
    }
    for (const QString &key : keys)
        applyFieldAlert(key, fieldAlertTargets.value(key), QString(), false);
}

void SmartDirEditorDialog::handleRowFieldIssue(SmartDirConditionRow *row,
                                               const QString &localKey,
                                               QWidget *target,
                                               const QString &message,
                                               bool showBubble)
{
    if (!row)
        return;
    const QString key = fieldAlertKeyForRow(row, localKey);
    applyFieldAlert(key, target, message, showBubble);
}

void SmartDirEditorDialog::onSaveClicked()
{
    if (finished)
        return;

    // 1. Position B short-circuit: no condition rows yet -> show the global
    //    error only, do not scan fields.
    if (conditionRows.isEmpty()) {
        clearFieldAlerts();
        saveError.clear();
        globalError = tr("Add at least one condition before saving.");
        updateSaveErrorUi();
        return;
    }

    // 2. Submit scan in visual order: all invalid controls turn red, only the
    //    top-most issue shows its bubble and gets focus.
    clearFieldAlerts();
    QList<SmartDirFieldIssue> issues;
    if (descriptionEdit) {
        const QString message = SmartDirEditorModel::descriptionError(
                descriptionEdit->text(), SmartDirConfig::instance()->maxDescriptionLength());
        if (!message.isEmpty()) {
            SmartDirFieldIssue issue;
            issue.key = QStringLiteral("nl");
            issue.message = message;
            issue.target = descriptionEdit;
            issues.append(issue);
        }
    }
    for (SmartDirConditionRow *row : conditionRows) {
        for (const SmartDirFieldIssue &local : row->applySubmitChecks()) {
            SmartDirFieldIssue issue;
            issue.key = fieldAlertKeyForRow(row, local.key);
            issue.message = local.message;
            issue.target = local.target;
            issues.append(issue);
        }
    }
    if (nameEdit) {
        const QString message = SmartDirEditorModel::nameError(currentState());
        if (!message.isEmpty()) {
            SmartDirFieldIssue issue;
            issue.key = QStringLiteral("name");
            issue.message = message;
            issue.target = nameEdit;
            issues.append(issue);
        }
    }
    if (!issues.isEmpty()) {
        for (const SmartDirFieldIssue &issue : issues)
            applyFieldAlert(issue.key, issue.target, issue.message, false);
        activeBubbleKey = issues.first().key;
        if (QWidget *target = issues.first().target) {
            SmartDirFieldAlert::showBubble(target, issues.first().message);
            if (conditionsScroll && conditionsScroll->isAncestorOf(target))
                conditionsScroll->ensureWidgetVisible(target);
            if (QLineEdit *line = target->findChild<QLineEdit *>())
                line->setFocus(Qt::OtherFocusReason);
            else
                target->setFocus(Qt::OtherFocusReason);
        }
        globalError.clear();
        saveError.clear();
        updateSaveErrorUi();
        return;
    }

    saveError.clear();
    globalError.clear();

    if (editorMode == Mode::Create && !nameManuallyEdited) {
        updateAutoName();
        updateNameUi();
    }
    SmartDirEditorState state = currentState();
    QString detail;
    if (!SmartDirEditorModel::validateState(state,
                                            SmartDirConfig::instance()->maxDescriptionLength(),
                                            &detail)) {
        globalError = detail;
        updateSaveErrorUi();
        return;
    }

    bool ok = false;
    SmartDirEditorBuildOptions options;
    options.id = editorMode == Mode::Edit
            ? editingRuleId
            : SmartDirEditorModel::generateRuleId();
    options.revision = editorMode == Mode::Edit ? expectedRevision : 1;
    options.createdAt = editorMode == Mode::Edit && originalDefinition.createdAt.isValid()
            ? originalDefinition.createdAt
            : QDateTime::currentDateTimeUtc();
    options.updatedAt = QDateTime::currentDateTimeUtc();
    options.nameFollowsDescription = nameFollowsDescription;
    const SmartDirDefinition definition = SmartDirEditorModel::buildDefinition(
            state, options, nullptr, &ok);
    if (!ok) {
        globalError = tr("Unable to build the smart directory rule.");
        updateSaveErrorUi();
        return;
    }

    const SmartDirError result = SmartDirOperations::instance()->save(
            definition, editorMode == Mode::Edit ? expectedRevision : 0, &detail);
    if (result != SmartDirError::NoError) {
        saveError = localizedSaveError(result, detail);
        updateSaveErrorUi();
        return;
    }

    finishSaved(definition.id);
}

void SmartDirEditorDialog::updateValidation()
{
    if (!saveButton)
        return;
    // Field-level errors live in position A and are reevaluated by the
    // controls themselves; only the real-time over-length checks are
    // re-applied here so edits immediately clear a stale alert.
    updateNameUi(false);
    updateDescriptionUi(false);
    updateSaveErrorUi();
    if (contentWidget) {
        updateDialogSize();
        QTimer::singleShot(0, this, [this]() {
            if (!finished && contentWidget)
                updateDialogSize();
        });
    }
}

void SmartDirEditorDialog::updateSaveErrorUi()
{
    if (!saveButton || !validationLabel)
        return;
    // Position B: global rule / persistence errors shown only after Save;
    // the Save button stays enabled and clickable at all times.
    saveButton->setEnabled(true);
    saveButton->setToolTip(QString());
    const QString shown = globalError.isEmpty() ? saveError : globalError;
    validationLabel->setText(shown);
    if (validationContainer)
        validationContainer->setVisible(!shown.isEmpty());
    if (contentWidget) {
        updateDialogSize();
        QTimer::singleShot(0, this, [this]() {
            if (!finished && contentWidget)
                updateDialogSize();
        });
    }
}

void SmartDirEditorDialog::markDirty()
{
    if (updatingUi || finished)
        return;
    dirty = true;
    if (!saveError.isEmpty() || !globalError.isEmpty()) {
        saveError.clear();
        globalError.clear();
        updateSaveErrorUi();
    }
}

void SmartDirEditorDialog::showDiscardConfirmation()
{
    SmartDirDiscardDialog confirm(this);
    if (confirm.exec() == QDialog::Accepted)
        finishCancelled(true);
}

void SmartDirEditorDialog::attemptClose()
{
    if (finished)
        return;
    if (!dirty) {
        finishCancelled(true);
        return;
    }
    showDiscardConfirmation();
}

void SmartDirEditorDialog::scheduleClose(const QUrl &navigateTarget)
{
    if (closeScheduled)
        return;
    closeScheduled = true;
    allowClose = true;
    pendingNavigateTarget = navigateTarget;
    // Closing from inside closeEvent (window close button / title-bar close)
    // is ignored by Qt on the first call; defer the actual close to the next
    // event-loop turn so a single click always closes the dialog.
    QTimer::singleShot(0, this, [this]() { finishScheduledClose(); });
}

void SmartDirEditorDialog::finishScheduledClose()
{
    if (!closeScheduled)
        return;

    // A modal dialog (folder picker / discard confirmation) or popup menu may
    // be running its own nested event loop on top of this dialog. Closing and
    // deleteLater() here would process DeferredDelete inside that nested loop,
    // destroying this dialog (and its children) while the modal stack frame
    // is still active. Retry until the nested loop has unwound.
    QWidget *blocker = QApplication::activePopupWidget();
    if (!blocker)
        blocker = QApplication::activeModalWidget();
    if (blocker && blocker != this) {
        QTimer::singleShot(50, this, [this]() { finishScheduledClose(); });
        return;
    }

    const QUrl target = pendingNavigateTarget;
    pendingNavigateTarget.clear();
    close();
    if (target.isValid())
        navigateWindow(target);
}

void SmartDirEditorDialog::finishCancelled(bool restoreEntry)
{
    if (finished)
        return;
    finished = true;
    if (parseTimer)
        parseTimer->stop();
    if (previewTimer)
        previewTimer->stop();

    const bool shouldRestore = restoreEntry && windowId != 0
            && windowCurrentUrl() == currentPreviewUrl;
    cleanupPreview();
    const QUrl target = shouldRestore
            ? (entry.isValid() ? entry : SmartDirHelper::homeRootUrl())
            : QUrl();
    scheduleClose(target);
}

void SmartDirEditorDialog::finishSaved(const QString &savedRuleId)
{
    if (finished)
        return;
    finished = true;
    if (parseTimer)
        parseTimer->stop();
    if (previewTimer)
        previewTimer->stop();
    cleanupPreview();
    scheduleClose(SmartDirHelper::resultUrl(savedRuleId));
}

void SmartDirEditorDialog::reject()
{
    if (finished) {
        DDialog::reject();
        return;
    }
    attemptClose();
}

void SmartDirEditorDialog::closeEvent(QCloseEvent *event)
{
    if (!allowClose) {
        event->ignore();
        attemptClose();
        return;
    }
    DDialog::closeEvent(event);
    Q_EMIT closed();
}

void SmartDirEditorDialog::hideSystemTitlebar()
{
    hideSystemTitlebarOf(this);
}

QRect SmartDirEditorDialog::centerTargetRect() const
{
    if (parentWidget()) {
        QWidget *topLevel = parentWidget()->window();
        if (topLevel && topLevel->isVisible()
            && topLevel->width() > 0 && topLevel->height() > 0) {
            const QRect target = topLevel->geometry();
            if (target.isValid() && target.width() > 0 && target.height() > 0)
                return target;
        }
    }

    QScreen *cursorScreen = WindowUtils::cursorScreen();
    if (!cursorScreen)
        cursorScreen = QGuiApplication::primaryScreen();
    if (cursorScreen)
        return cursorScreen->availableGeometry();
    return QRect(0, 0, 1280, 800);
}

QPoint SmartDirEditorDialog::centeredTopLeft() const
{
    const QRect target = centerTargetRect();
    QSize sz = size();
    if (sz.isEmpty())
        sz = sizeHint();
    return QPoint(target.x() + (target.width() - sz.width()) / 2,
                  target.y() + (target.height() - sz.height()) / 2);
}

void SmartDirEditorDialog::centerDialogOnShow()
{
    if (WindowUtils::isWayLand()) {
        if (QWindow *handle = windowHandle())
            ddeshell::setPositionHint(handle, centeredTopLeft());
        return;
    }
    moveToCenterByRect(centerTargetRect());
}

void SmartDirEditorDialog::showEvent(QShowEvent *event)
{
    hideSystemTitlebar();
    DDialog::showEvent(event);
    if (!shownOnce) {
        shownOnce = true;
        updateDialogSize();
        centerDialogOnShow();
        // Qt/X11 window managers occasionally ignore a move issued before the
        // window is mapped; re-apply the same target once the show finishes.
        QTimer::singleShot(0, this, [this]() {
            if (finished)
                return;
            hideSystemTitlebar();
            centerDialogOnShow();
        });
        if (editorMode == Mode::Edit)
            applyPreviewNow();
    }
    updateConditionsLayout();
}

}  // namespace dfmplugin_smartdirectory