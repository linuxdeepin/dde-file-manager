// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirrulebar.h"

#include "common/smartdirhelper.h"
#include "query/smartdirpreviewregistry.h"
#include "query/smartdirquerycoordinator.h"
#include "query/smartdirtypeextensions.h"
#include "storage/smartdirstorage.h"

#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <DSpinner>
#include <DToolButton>

#include <QAction>
#include <QDateTime>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QMenu>
#include <QResizeEvent>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

namespace {

constexpr int kRuleBarHeight { 40 };
constexpr int kTagMaxWidth { 180 };
constexpr int kControlSize { 24 };

// The type rules file is read once per process; when it is unavailable the
// tags simply keep category names instead of expanding their extensions.
const SmartDirTypeExtensions &sharedTypeExtensions()
{
    static SmartDirTypeExtensions extensions;
    static const bool loaded = extensions.load();
    Q_UNUSED(loaded)
    return extensions;
}

}   // namespace

SmartDirRuleBar::SmartDirRuleBar(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kRuleBarHeight);

    mainLayout = new QHBoxLayout(this);
    mainLayout->setContentsMargins(8, 0, 8, 0);
    mainLayout->setSpacing(6);

    tagsLayout = new QHBoxLayout;
    tagsLayout->setContentsMargins(0, 0, 0, 0);
    tagsLayout->setSpacing(6);
    mainLayout->addLayout(tagsLayout);
    mainLayout->addStretch(1);

    moreButton = new DToolButton(this);
    moreButton->setAutoRaise(true);
    moreButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    moreButton->setToolTip(tr("Show all conditions"));
    moreButton->hide();
    connect(moreButton, &DToolButton::clicked, this, &SmartDirRuleBar::showMoreMenu);

    alertButton = new DToolButton(this);
    alertButton->setObjectName(QStringLiteral("smartDirRuleBarAlert"));
    alertButton->setAutoRaise(true);
    alertButton->setIcon(QIcon::fromTheme(QStringLiteral("dialog-warning-symbolic")));
    alertButton->setIconSize(QSize(16, 16));
    alertButton->setFixedSize(kControlSize, kControlSize);
    alertButton->setToolTip(tr("Some search targets or locations are unavailable"));
    alertButton->setAccessibleName(tr("Search warning"));
    alertButton->hide();
    connect(alertButton, &DToolButton::clicked, this, &SmartDirRuleBar::showAlertMenu);
    mainLayout->addWidget(alertButton);

    refreshButton = new DToolButton(this);
    refreshButton->setObjectName(QStringLiteral("smartDirRuleBarRefresh"));
    refreshButton->setAutoRaise(true);
    refreshButton->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh-symbolic")));
    refreshButton->setIconSize(QSize(16, 16));
    refreshButton->setFixedSize(kControlSize, kControlSize);
    refreshButton->setToolTip(tr("Refresh"));
    refreshButton->setAccessibleName(tr("Refresh"));
    connect(refreshButton, &DToolButton::clicked, this, &SmartDirRuleBar::refresh);
    mainLayout->addWidget(refreshButton);

    editButton = new DToolButton(this);
    editButton->setObjectName(QStringLiteral("smartDirRuleBarEdit"));
    editButton->setAutoRaise(true);
    editButton->setIcon(QIcon::fromTheme(QStringLiteral("document-edit-symbolic")));
    editButton->setIconSize(QSize(16, 16));
    editButton->setFixedSize(kControlSize, kControlSize);
    editButton->setToolTip(tr("Edit rule"));
    editButton->setAccessibleName(tr("Edit rule"));
    editButton->hide();
    connect(editButton, &DToolButton::clicked, this, &SmartDirRuleBar::editRule);
    mainLayout->addWidget(editButton);

    spinner = new DSpinner(refreshButton);
    spinner->setFixedSize(16, 16);
    spinner->move(4, 4);
    spinner->hide();

    connect(SmartDirQueryCoordinator::instance(), &SmartDirQueryCoordinator::stateChanged,
            this, [this](const SmartDirQueryState &state) {
                if (state.url == currentUrl)
                    applyState(state);
            });
}

bool SmartDirRuleBar::showForUrl(QWidget *widget, const QUrl &url)
{
    auto bar = qobject_cast<SmartDirRuleBar *>(widget);
    if (!bar)
        return false;

    bar->setUrl(url);
    return true;
}

void SmartDirRuleBar::setUrl(const QUrl &url)
{
    currentUrl = url;
    ruleId = SmartDirHelper::ruleId(url);
    previewMode = SmartDirHelper::isPreviewUrl(url);

    if (previewMode) {
        // Preview reads the draft rule from the editor registry. It keeps the
        // condition tags but never offers refresh/edit controls (guide 4.4).
        SmartDirDefinition preview;
        if (SmartDirPreviewRegistry::instance()->definition(url, &preview))
            rebuildTags(preview);
        else
            rebuildTags(SmartDirDefinition {});
        userRule = false;
        editButton->setVisible(false);
        refreshButton->setVisible(false);
        alertButton->hide();
        return;
    }

    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
    userRule = definition && definition->kind == SmartDirKind::User;
    editButton->setVisible(userRule);
    refreshButton->setVisible(true);

    if (!definition) {
        rebuildTags(SmartDirDefinition {});
        alertButton->hide();
        refreshButton->setEnabled(true);
        return;
    }

    rebuildTags(*definition);

    const SmartDirQueryState state = SmartDirQueryCoordinator::instance()->stateFor(url);
    if (state.url.isValid() && state.generation > 0)
        applyState(state);
    else {
        alertButton->hide();
        refreshButton->setEnabled(true);
    }
}

void SmartDirRuleBar::rebuildTags(const SmartDirDefinition &definition)
{
    for (DToolButton *button : tagButtons) {
        button->hide();
        button->deleteLater();
    }
    tagButtons.clear();
    tags.clear();

    while (QLayoutItem *item = tagsLayout->takeAt(0))
        delete item;

    tags = SmartDirRuleTagBuilder::build(
            definition, QDateTime::currentDateTime(),
            [](const QString &type) {
                const SmartDirTypeExtensions &extensions = sharedTypeExtensions();
                return extensions.isLoaded() ? extensions.extensionsFor(type) : QStringList {};
            });
    const QFontMetrics metrics(font());

    for (const SmartDirRuleTag &tag : tags) {
        auto button = new DToolButton(this);
        button->setAutoRaise(true);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setIcon(QIcon::fromTheme(tag.iconName));
        button->setIconSize(QSize(14, 14));
        button->setMaximumWidth(kTagMaxWidth);
        button->setText(metrics.elidedText(tag.text, Qt::ElideRight, 150));
        button->setToolTip(tag.tooltip);
        button->setAccessibleName(tag.text);
        tagButtons.append(button);
    }

    relayoutTags();
}

void SmartDirRuleBar::relayoutTags()
{
    while (QLayoutItem *item = tagsLayout->takeAt(0))
        delete item;

    for (DToolButton *button : tagButtons)
        button->hide();
    moreButton->hide();

    int rightWidth = 0;
    if (refreshButton->isVisible())
        rightWidth += refreshButton->width() + mainLayout->spacing();
    if (alertButton->isVisible())
        rightWidth += alertButton->width() + mainLayout->spacing();
    if (editButton->isVisible())
        rightWidth += editButton->width() + mainLayout->spacing();
    const int available = qMax(0, width() - rightWidth - 16
                                      - static_cast<QWidget *>(moreButton)->sizeHint().width());

    int used = 0;
    int visibleCount = 0;
    for (DToolButton *button : tagButtons) {
        const int buttonWidth = qMin(static_cast<QWidget *>(button)->sizeHint().width(),
                                     kTagMaxWidth);
        if (used + buttonWidth > available)
            break;

        tagsLayout->addWidget(button);
        button->show();
        used += buttonWidth + tagsLayout->spacing();
        ++visibleCount;
    }

    const int hiddenCount = tagButtons.size() - visibleCount;
    if (hiddenCount > 0) {
        moreButton->setText(QStringLiteral("+%1").arg(hiddenCount));
        tagsLayout->addWidget(moreButton);
        moreButton->show();
    }
}

void SmartDirRuleBar::applyState(const SmartDirQueryState &state)
{
    lastState = state;

    if (previewMode) {
        // Re-read the draft so the tags follow condition edits; the preview
        // has no refresh/alert controls in the rule bar.
        SmartDirDefinition preview;
        if (SmartDirPreviewRegistry::instance()->definition(currentUrl, &preview))
            rebuildTags(preview);
        else
            relayoutTags();
        return;
    }

    if (state.status == SmartDirQueryStatus::Querying) {
        querying = true;
        refreshButton->setEnabled(false);
        refreshButton->setIcon(QIcon());
        spinner->show();
        spinner->start();
        alertButton->hide();
        relayoutTags();
        return;
    }

    querying = false;
    refreshButton->setEnabled(true);
    refreshButton->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh-symbolic")));
    spinner->stop();
    spinner->hide();

    if (state.status == SmartDirQueryStatus::Degraded) {
        QStringList reasons;
        for (const QString &target : state.degradedTargets)
            reasons.append(tr("Unavailable target: %1").arg(target));
        for (const QString &root : state.degradedRoots)
            reasons.append(tr("Unavailable location: %1").arg(root));
        alertButton->setToolTip(reasons.join(QLatin1Char('\n')));
        alertButton->show();
    } else {
        alertButton->hide();
    }

    relayoutTags();
}

void SmartDirRuleBar::showMoreMenu()
{
    QMenu menu(this);

    // Every dimension contributes one line per complete condition; the +N
    // popup must show what the 180px label had to fold away.
    bool firstGroup = true;
    for (const SmartDirRuleTag &tag : tags) {
        const QStringList lines = tag.details.isEmpty()
                ? QStringList { tag.text }
                : tag.details;
        if (lines.isEmpty())
            continue;

        if (!firstGroup)
            menu.addSeparator();
        firstGroup = false;

        const QIcon icon = QIcon::fromTheme(tag.iconName);
        for (const QString &line : lines) {
            QAction *action = menu.addAction(icon, line);
            action->setEnabled(false);
        }
    }

    if (userRule) {
        menu.addSeparator();
        QAction *edit = menu.addAction(QIcon::fromTheme(QStringLiteral("document-edit-symbolic")),
                                       tr("Edit rule"));
        connect(edit, &QAction::triggered, this, &SmartDirRuleBar::editRule);
    }

    menu.exec(moreButton->mapToGlobal(QPoint(0, moreButton->height())));
}

void SmartDirRuleBar::editRule()
{
    const quint64 winId = FMWindowsIns.findWindowId(this);
    if (winId == 0 || ruleId.isEmpty())
        return;

    dpfSignalDispatcher->publish("dfmplugin_smartdirectory",
                                 "signal_EditSmartDirRequested", winId, ruleId);
}

void SmartDirRuleBar::showAlertMenu()
{
    QMenu menu(this);
    for (const QString &target : lastState.degradedTargets) {
        QAction *action = menu.addAction(tr("Unavailable target: %1").arg(target));
        action->setEnabled(false);
    }
    for (const QString &root : lastState.degradedRoots) {
        QAction *action = menu.addAction(tr("Unavailable location: %1").arg(root));
        action->setEnabled(false);
    }
    menu.addSeparator();
    QAction *settings = menu.addAction(tr("Open search settings"));
    connect(settings, &QAction::triggered, this, [this]() {
        const quint64 winId = FMWindowsIns.findWindowId(this);
        if (winId > 0)
            dpfSignalDispatcher->publish(DFMBASE_NAMESPACE::GlobalEventType::kShowSettingDialog,
                                         winId);
    });
    menu.exec(alertButton->mapToGlobal(QPoint(0, alertButton->height())));
}

void SmartDirRuleBar::refresh()
{
    if (querying || currentUrl.isEmpty())
        return;

    QList<QUrl> urls { currentUrl };
    dpfSlotChannel->push("dfmplugin_workspace", "slot_RefreshDir", urls);
}

void SmartDirRuleBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    relayoutTags();
}
