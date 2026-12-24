// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirindexhintcontroller.h"

#include "common/smartdirhelper.h"
#include "query/smartdirindexactions.h"
#include "query/smartdirindexmonitor.h"
#include "query/smartdirquerycoordinator.h"
#include "storage/smartdirstorage.h"

#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <DSpinner>

#include <QTimer>

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

SmartDirIndexHintController *SmartDirIndexHintController::instance()
{
    static SmartDirIndexHintController controller;
    return &controller;
}

SmartDirIndexHintController::SmartDirIndexHintController(QObject *parent)
    : QObject(parent)
{
    connect(&FMWindowsIns, &FileManagerWindowsManager::windowOpened,
            this, &SmartDirIndexHintController::onWindowOpened);
    connect(&FMWindowsIns, &FileManagerWindowsManager::windowClosed,
            this, &SmartDirIndexHintController::onWindowClosed);
    connect(&FMWindowsIns, &FileManagerWindowsManager::currentUrlChanged,
            this, &SmartDirIndexHintController::onWindowUrlChanged);
    connect(SmartDirIndexMonitor::instance(), &SmartDirIndexMonitor::changed,
            this, &SmartDirIndexHintController::onMonitorChanged);
    connect(SmartDirQueryCoordinator::instance(), &SmartDirQueryCoordinator::stateChanged,
            this, &SmartDirIndexHintController::onQueryStateChanged);
}

void SmartDirIndexHintController::start()
{
    if (started)
        return;
    started = true;

    for (quint64 winId : FMWindowsIns.windowIdList()) {
        auto *window = FMWindowsIns.findWindowById(winId);
        if (window && isFormalResultUrl(window->currentUrl()))
            onWindowUrlChanged(winId, window->currentUrl());
    }
}

bool SmartDirIndexHintController::isFormalResultUrl(const QUrl &url) const
{
    if (!SmartDirHelper::isResultUrl(url) || SmartDirHelper::isPreviewUrl(url)
        || SmartDirHelper::isResultRootUrl(url)) {
        return false;
    }
    const QString ruleId = SmartDirHelper::ruleId(url);
    return !ruleId.isEmpty() && SmartDirStorage::instance()->containsDefinition(ruleId);
}

void SmartDirIndexHintController::onWindowOpened(quint64 winId)
{
    QTimer::singleShot(0, this, [this, winId]() {
        auto *window = FMWindowsIns.findWindowById(winId);
        if (window)
            onWindowUrlChanged(winId, window->currentUrl());
    });
}

void SmartDirIndexHintController::onWindowClosed(quint64 winId)
{
    resetPage(winId);
    pages.remove(winId);
}

void SmartDirIndexHintController::onWindowUrlChanged(quint64 winId, const QUrl &url)
{
    auto it = pages.find(winId);
    if (it != pages.end() && it->url == url) {
        // Same URL (e.g. refresh): keep this page visit's dismissal state.
        evaluateWindow(winId);
        return;
    }

    resetPage(winId);

    if (!isFormalResultUrl(url))
        return;

    PageState page;
    page.url = url;
    pages.insert(winId, page);
    SmartDirIndexMonitor::instance()->requestStatusRefresh();
    evaluateWindow(winId);
}

void SmartDirIndexHintController::onMonitorChanged()
{
    const QList<quint64> ids = pages.keys();
    for (quint64 winId : ids)
        evaluateWindow(winId);
}

void SmartDirIndexHintController::onQueryStateChanged(const SmartDirQueryState &state)
{
    if (state.status != SmartDirQueryStatus::Querying || !state.url.isValid())
        return;

    for (auto it = pages.begin(); it != pages.end(); ++it) {
        if (it->url != state.url)
            continue;
        it->awaitingCompletion = false;
        if (it->shownKey == QLatin1String("P6_COMPLETED")) {
            closeHint(it.value());
            it->dismissedKeys.insert(QStringLiteral("P6_COMPLETED"));
        }
    }
}

void SmartDirIndexHintController::resetPage(quint64 winId)
{
    auto it = pages.find(winId);
    if (it == pages.end())
        return;
    closeHint(it.value());
    pages.erase(it);
}

void SmartDirIndexHintController::closeHint(PageState &page)
{
    if (page.hint) {
        page.hint->close();
        page.hint = nullptr;
    }
    page.shownKey.clear();
    page.shownText.clear();
}

QVariantMap SmartDirIndexHintController::buildHintContent(const SmartDirHint &hint) const
{
    QVariantMap content;
    content[QStringLiteral("icon")] = hint.icon;
    content[QStringLiteral("text")] = hint.text;

    QVariantList actions;
    for (const SmartDirHintAction &action : hint.actions) {
        actions.append(QVariantMap {
            { QStringLiteral("id"), action.id },
            { QStringLiteral("label"), action.label }
        });
    }
    content[QStringLiteral("actions")] = actions;
    return content;
}

void SmartDirIndexHintController::showHint(quint64 winId, PageState &page, const SmartDirHint &hint)
{
    closeHint(page);

    auto object = dpfSlotChannel->push(QStringLiteral("dfmplugin_workspace"),
                                       QStringLiteral("slot_ShowViewHint"),
                                       winId, buildHintContent(hint))
                          .value<QObject *>();
    auto *viewHint = qobject_cast<ViewHintMessage *>(object);
    if (!viewHint)
        return;

    if (hint.spinner) {
        ViewHintCustomWidgetFactory spinnerFactory {
            [](QWidget *parent) -> QWidget * {
                auto *spinner = new DSpinner(parent);
                spinner->setFixedSize(16, 16);
                spinner->start();
                return spinner;
            }
        };
        viewHint->setCustomWidgetFactory(spinnerFactory, ViewHintMessage::Side::Left);
    }

    page.hint = viewHint;
    page.shownKey = hint.key;
    page.shownText = hint.text;

    connect(viewHint, &ViewHintMessage::actionTriggered,
            this, [this, winId](const QString &actionId) {
                onHintAction(winId, actionId);
            });

    if (hint.level == SmartDirHintLevel::P3 || hint.level == SmartDirHintLevel::P5)
        page.awaitingCompletion = true;
}

void SmartDirIndexHintController::evaluateWindow(quint64 winId)
{
    auto it = pages.find(winId);
    if (it == pages.end())
        return;
    PageState &page = it.value();
    dpfSlotChannel->push(QStringLiteral("dfmplugin_workspace"),
                         QStringLiteral("slot_View_RefreshEmptyTip"), winId);

    if (!isFormalResultUrl(page.url)) {
        closeHint(page);
        return;
    }

    const QString ruleId = SmartDirHelper::ruleId(page.url);
    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
    if (!definition) {
        closeHint(page);
        return;
    }

    const SmartDirIndexEvaluation evaluation =
            SmartDirIndexAdvisory::evaluateForDefinition(*definition, page.awaitingCompletion);
    if (!evaluation.advisory.hint.has_value()) {
        closeHint(page);
        return;
    }

    const SmartDirHint &candidate = evaluation.advisory.hint.value();
    if (page.dismissedKeys.contains(candidate.key)) {
        closeHint(page);
        return;
    }

    if (page.hint && page.shownKey == candidate.key && page.shownText == candidate.text) {
        if (candidate.level == SmartDirHintLevel::P3 || candidate.level == SmartDirHintLevel::P5)
            page.awaitingCompletion = true;
        return;
    }

    showHint(winId, page, candidate);
}

void SmartDirIndexHintController::onHintAction(quint64 winId, const QString &actionId)
{
    auto it = pages.find(winId);
    if (it == pages.end())
        return;
    PageState &page = it.value();
    const QString hintKey = page.shownKey;
    if (hintKey.isEmpty())
        return;

    page.dismissedKeys.insert(hintKey);
    closeHint(page);

    if (actionId == QLatin1String("close")) {
        evaluateWindow(winId);
        return;
    }

    const QString ruleId = SmartDirHelper::ruleId(page.url);
    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
    if (!definition) {
        evaluateWindow(winId);
        return;
    }

    const SmartDirIndexEvaluation evaluation =
            SmartDirIndexAdvisory::evaluateForDefinition(*definition, false);
    if (actionId != QLatin1String(SmartDirHintActionId::kOpenSettings))
        page.awaitingCompletion = false;

    SmartDirIndexActions::Request request;
    request.actionId = actionId;
    request.hintKey = hintKey;
    request.plan = evaluation.plan;
    request.runtime = evaluation.runtime;
    request.pageUrl = page.url;
    request.winId = winId;
    SmartDirIndexActions::perform(request);

    evaluateWindow(winId);
}
