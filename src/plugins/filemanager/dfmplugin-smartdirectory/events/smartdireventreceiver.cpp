// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdireventreceiver.h"
#include "common/smartdirhelper.h"
#include "common/smartdirreadonlyguard.h"
#include "storage/smartdirstorage.h"
#include "views/smartdireditordialog.h"
#include "views/smartdirhomeview.h"
#include "views/smartdirsearchsnapshot.h"

#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/widgets/filemanagerwindow.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <QMenu>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE
using namespace dfmplugin_smartdirectory;

SmartDirEventReceiver *SmartDirEventReceiver::instance()
{
    static SmartDirEventReceiver ins;
    return &ins;
}

SmartDirEventReceiver::SmartDirEventReceiver(QObject *parent)
    : QObject(parent)
{
}

void SmartDirEventReceiver::sidebarContextMenu(quint64 windowId, const QUrl &url, const QPoint &globalPos)
{
    QMenu *menu = new QMenu;
    menu->setObjectName("SmartDirectoryContextMenu");
    menu->setAccessibleName("SmartDirectoryContextMenu");

    menu->addAction(QObject::tr("Open in new window"), [url]() {
        dpfSignalDispatcher->publish(GlobalEventType::kOpenNewWindow, url);
    });

    auto newTabAct = menu->addAction(QObject::tr("Open in new tab"), [windowId, url]() {
        dpfSignalDispatcher->publish(GlobalEventType::kOpenNewTab, windowId, url);
    });
    newTabAct->setDisabled(!dpfSlotChannel->push("dfmplugin_titlebar", "slot_Tab_Addable", windowId).toBool());

    menu->exec(globalPos);
    delete menu;
}

bool SmartDirEventReceiver::sepateTitlebarCrumb(const QUrl &url, QList<QVariantMap> *mapGroup)
{
    Q_ASSERT(mapGroup);

    if (SmartDirHelper::isHomeUrl(url)) {
        // home: single level, icon only. Icon and display text are exclusive
        // in UrlPushButton::setCrumbDatas, so no DisplayText here (pit 5).
        QVariantMap map;
        map["CrumbData_Key_Url"] = SmartDirHelper::homeRootUrl();
        map["CrumbData_Key_IconName"] = SmartDirHelper::iconName();
        mapGroup->push_back(map);
        return true;
    }

    if (url.scheme() == SmartDirHelper::resultScheme()) {
        // result page: two levels. The first crumb URL MUST be the home root
        // so clicking the icon returns to the home page (guide section 4.3).
        QVariantMap root;
        root["CrumbData_Key_Url"] = SmartDirHelper::homeRootUrl();
        root["CrumbData_Key_IconName"] = SmartDirHelper::iconName();
        mapGroup->push_back(root);

        // second level: rule name (P0 placeholder = URL segment)
        const QString &ruleName = SmartDirHelper::ruleName(url);
        QVariantMap current;
        current["CrumbData_Key_Url"] = url;
        current["CrumbData_Key_DisplayText"] = ruleName.isEmpty() ? QObject::tr("Smart Directory") : ruleName;
        mapGroup->push_back(current);
        return true;
    }

    return false;
}

bool SmartDirEventReceiver::redirectResultRootUrl(quint64 winId, const QUrl &url)
{
    // The bare result root has no content of its own. Going up (Backspace /
    // cdUp) from "smartdirectory:///sd-xxx" lands here: redirect to the home
    // page so Esc/return-up navigation stays consistent (guide section 4.3).
    if (!SmartDirHelper::isResultRootUrl(url))
        return false;

    dpfSignalDispatcher->publish(GlobalEventType::kChangeCurrentUrl, winId, SmartDirHelper::homeRootUrl());
    return true;
}

bool SmartDirEventReceiver::handleSearchRequest(quint64 winId, const QString &text, bool *handled)
{
    auto window = FMWindowsIns.findWindowById(winId);
    if (!window || !SmartDirHelper::isHomeUrl(window->currentUrl()))
        return false;

    SmartDirHomeView *view = SmartDirHomeView::viewForWindow(winId);
    if (!view)
        return false;

    view->setNameFilter(text);
    if (handled)
        *handled = true;
    return true;
}

void SmartDirEventReceiver::handleNewSmartDirRequested(quint64 winId)
{
    openEditor(winId, static_cast<int>(SmartDirEditorDialog::Mode::Create), QString());
}

void SmartDirEventReceiver::handleEditSmartDirRequested(quint64 winId, const QString &ruleId)
{
    if (ruleId.isEmpty())
        return;
    const SmartDirDefinition *definition = SmartDirStorage::instance()->definition(ruleId);
    if (!definition || definition->kind != SmartDirKind::User)
        return;
    openEditor(winId, static_cast<int>(SmartDirEditorDialog::Mode::Edit), ruleId);
}

void SmartDirEventReceiver::handleSaveAsSmartDirRequested(quint64 winId, const QVariantMap &snapshot)
{
    const SmartDirEditorState state = SmartDirSearchSnapshotImporter::import(snapshot);
    openEditor(winId, static_cast<int>(SmartDirEditorDialog::Mode::Create), QString(), &state);
}

void SmartDirEventReceiver::openEditor(quint64 winId, int mode, const QString &ruleId,
                                       const SmartDirEditorState *initialState)
{
    const auto existing = editorDialogs.constFind(winId);
    if (existing != editorDialogs.constEnd() && existing.value()) {
        existing.value()->raise();
        existing.value()->activateWindow();
        return;
    }

    auto *window = FMWindowsIns.findWindowById(winId);
    auto *dialog = new SmartDirEditorDialog(
            winId,
            mode == static_cast<int>(SmartDirEditorDialog::Mode::Edit)
                    ? SmartDirEditorDialog::Mode::Edit
                    : SmartDirEditorDialog::Mode::Create,
            ruleId,
            window ? static_cast<QWidget *>(window) : nullptr,
            initialState);
    editorDialogs.insert(winId, dialog);
    connect(dialog, &SmartDirEditorDialog::closed, this, [this, winId, dialog]() {
        if (editorDialogs.value(winId) == dialog)
            editorDialogs.remove(winId);
        dialog->deleteLater();
    });
    dialog->show();
}

void SmartDirEventReceiver::handleWindowUrlChanged(quint64 winId, const QUrl &url)
{
    // Smart directory file views are read-only (formal results and preview
    // alike); keep the workspace view flag in step with the current URL so
    // inline rename and item drop acceptance follow the same rule.
    SmartDirReadOnlyGuard::instance()->refreshReadOnlyForUrl(winId, url);

    const auto it = editorDialogs.constFind(winId);
    if (it == editorDialogs.constEnd() || !it.value())
        return;
    it.value()->handleExternalNavigation(url);
}

bool SmartDirEventReceiver::handleShortCutCutFiles(quint64 winId, const QList<QUrl> &urls,
                                                   const QUrl &rootUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockCut(winId, urls, rootUrl);
}

bool SmartDirEventReceiver::handleShortCutDeleteFiles(quint64 winId, const QList<QUrl> &urls,
                                                      const QUrl &rootUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockDelete(winId, urls, rootUrl);
}

bool SmartDirEventReceiver::handleShortCutMoveToTrash(quint64 winId, const QList<QUrl> &urls,
                                                      const QUrl &rootUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockMoveToTrash(winId, urls, rootUrl);
}

bool SmartDirEventReceiver::handleShortCutPasteFiles(quint64 winId,
                                                     const QList<QUrl> &fromUrls,
                                                     const QUrl &toUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockPaste(winId, fromUrls, toUrl);
}

bool SmartDirEventReceiver::handleShortCutEnterPressed(quint64 winId,
                                                       const QList<QUrl> &urls)
{
    Q_UNUSED(winId)
    Q_UNUSED(urls)
    // Opening files is allowed; the read-only view blocks the write paths.
    return false;
}

bool SmartDirEventReceiver::handleShortCutUndoFiles(quint64 winId, const QUrl &rootUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockUndo(winId, rootUrl);
}

bool SmartDirEventReceiver::handleShortCutRedoFiles(quint64 winId, const QUrl &rootUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockRedo(winId, rootUrl);
}

bool SmartDirEventReceiver::handleShortCutTouchFolder(quint64 winId, const QUrl &rootUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockTouchFolder(winId, rootUrl);
}

bool SmartDirEventReceiver::handleDragDropIsDrop(const QUrl &url)
{
    Q_UNUSED(url)
    // Files never accept drops themselves; a drop on the preview/root is
    // redirected to the virtual root and then blocked in handleDragDropFileDrop.
    return false;
}

bool SmartDirEventReceiver::handleDragDropFileDrop(const QList<QUrl> &fromUrls,
                                                   const QUrl &toUrl)
{
    return SmartDirReadOnlyGuard::instance()->blockDrop(fromUrls, toUrl);
}

bool SmartDirEventReceiver::handleDragDropCheckAction(const QList<QUrl> &urls,
                                                      const QUrl &urlTo,
                                                      Qt::DropAction *action)
{
    return SmartDirReadOnlyGuard::instance()->checkDragDropAction(urls, urlTo, action);
}

bool SmartDirEventReceiver::handleDragDropFileCanMove(const QUrl &url)
{
    Q_UNUSED(url)
    // Returning false is not a reliable reject (guide section 6.3); the hard
    // block is handled in handleDragDropCheckAction/CutFiles.
    return false;
}
