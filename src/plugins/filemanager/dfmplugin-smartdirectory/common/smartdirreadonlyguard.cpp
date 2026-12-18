// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirreadonlyguard.h"

#include "common/smartdirhelper.h"

#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <QApplication>
#include <QCursor>
#include <QList>
#include <QTimer>
#include <QWidget>

DFMBASE_USE_NAMESPACE

DPSMARTDIR_USE_NAMESPACE

SmartDirReadOnlyGuard *SmartDirReadOnlyGuard::instance()
{
    static SmartDirReadOnlyGuard ins;
    return &ins;
}

// The view flag gates inline rename and item drop acceptance; menus,
// shortcuts and drag & drop are blocked separately by the hooks below.
void SmartDirReadOnlyGuard::refreshReadOnlyForUrl(quint64 winId, const QUrl &url)
{
    if (winId == 0)
        return;
    applyReadOnly(winId, SmartDirHelper::isResultUrl(url));
}

void SmartDirReadOnlyGuard::refreshReadOnly(quint64 winId)
{
    if (winId == 0)
        return;
    applyReadOnly(winId, isSmartDirViewWindow(winId));
}

void SmartDirReadOnlyGuard::enterPreview(quint64 winId, const QUrl &previewUrl)
{
    Q_UNUSED(previewUrl)
    if (winId == 0)
        return;
    // The window may still sit on the previous page when the preview session
    // starts; force the flag on, the URL change re-applies it afterwards.
    applyReadOnly(winId, true);
}

void SmartDirReadOnlyGuard::leavePreview(quint64 winId)
{
    refreshReadOnly(winId);
}

bool SmartDirReadOnlyGuard::isSmartDirViewWindow(quint64 winId) const
{
    auto *window = FMWindowsIns.findWindowById(winId);
    return window && SmartDirHelper::isResultUrl(window->currentUrl());
}

namespace {

bool blockedWriteRoot(quint64 winId, const QUrl &rootUrl)
{
    return SmartDirHelper::isResultUrl(rootUrl)
            || SmartDirReadOnlyGuard::instance()->isSmartDirViewWindow(winId);
}

}   // namespace

bool SmartDirReadOnlyGuard::blockCut(quint64 winId, const QList<QUrl> &urls,
                                     const QUrl &rootUrl) const
{
    Q_UNUSED(urls)
    return blockedWriteRoot(winId, rootUrl);
}

bool SmartDirReadOnlyGuard::blockDelete(quint64 winId, const QList<QUrl> &urls,
                                        const QUrl &rootUrl) const
{
    Q_UNUSED(urls)
    return blockedWriteRoot(winId, rootUrl);
}

bool SmartDirReadOnlyGuard::blockMoveToTrash(quint64 winId, const QList<QUrl> &urls,
                                             const QUrl &rootUrl) const
{
    Q_UNUSED(urls)
    return blockedWriteRoot(winId, rootUrl);
}

bool SmartDirReadOnlyGuard::blockUndo(quint64 winId, const QUrl &rootUrl) const
{
    return blockedWriteRoot(winId, rootUrl);
}

bool SmartDirReadOnlyGuard::blockRedo(quint64 winId, const QUrl &rootUrl) const
{
    return blockedWriteRoot(winId, rootUrl);
}

bool SmartDirReadOnlyGuard::blockTouchFolder(quint64 winId, const QUrl &rootUrl) const
{
    return blockedWriteRoot(winId, rootUrl);
}

bool SmartDirReadOnlyGuard::blockPaste(quint64 winId, const QList<QUrl> &fromUrls,
                                       const QUrl &toUrl) const
{
    Q_UNUSED(fromUrls)
    // The paste target is the current view root; smart directory pages never
    // accept paste, other windows keep normal behaviour.
    return SmartDirHelper::isSmartDirUrl(toUrl)
            || isSmartDirViewWindow(winId);
}

bool SmartDirReadOnlyGuard::blockDrop(const QList<QUrl> &fromUrls,
                                      const QUrl &toUrl) const
{
    if (SmartDirHelper::isSmartDirUrl(toUrl))
        return true;
    if (isSmartDirDropTarget())
        return true;
    return isSmartDirDragSource(fromUrls);
}

bool SmartDirReadOnlyGuard::checkDragDropAction(const QList<QUrl> &urls,
                                                const QUrl &urlTo,
                                                Qt::DropAction *action) const
{
    if (!blockDrop(urls, urlTo))
        return false;
    if (action)
        *action = Qt::IgnoreAction;
    return true;
}

void SmartDirReadOnlyGuard::applyReadOnly(quint64 winId, bool readOnly) const
{
    if (winId == 0)
        return;

    dpfSlotChannel->push("dfmplugin_workspace", "slot_View_SetReadOnly", winId, readOnly);
    // Navigating to the page can create a new FileView after this call;
    // re-apply the state the window should be in once it exists.
    QTimer::singleShot(0, [winId]() {
        const bool nowReadOnly = SmartDirReadOnlyGuard::instance()->isSmartDirViewWindow(winId);
        dpfSlotChannel->push("dfmplugin_workspace", "slot_View_SetReadOnly", winId, nowReadOnly);
    });
}

quint64 SmartDirReadOnlyGuard::windowIdAtCursor() const
{
    if (QWidget *widget = QApplication::widgetAt(QCursor::pos())) {
        const quint64 winId = FMWindowsIns.findWindowId(widget);
        if (winId != 0)
            return winId;
    }
    if (QWidget *active = QApplication::activeWindow())
        return FMWindowsIns.findWindowId(active);
    return 0;
}

bool SmartDirReadOnlyGuard::isSmartDirDropTarget() const
{
    const quint64 winId = windowIdAtCursor();
    return winId != 0 && isSmartDirViewWindow(winId);
}

bool SmartDirReadOnlyGuard::isSmartDirDragSource(const QList<QUrl> &urls) const
{
    if (urls.isEmpty())
        return false;

    if (QWidget *active = QApplication::activeWindow()) {
        const quint64 activeId = FMWindowsIns.findWindowId(active);
        if (activeId != 0 && isSmartDirViewWindow(activeId))
            return true;
    }

    // Drag & drop hooks carry no source window id; the drag source can only
    // be recognized by matching the dragged urls against the current
    // selection of every smart directory view.
    const QList<quint64> winIds = FMWindowsIns.windowIdList();
    for (quint64 winId : winIds) {
        if (!isSmartDirViewWindow(winId))
            continue;
        const QList<QUrl> selected = dpfSlotChannel->push(
                "dfmplugin_workspace", "slot_View_GetSelectedUrls",
                winId).value<QList<QUrl>>();
        for (const QUrl &url : selected) {
            if (urls.contains(url))
                return true;
        }
    }
    return false;
}
