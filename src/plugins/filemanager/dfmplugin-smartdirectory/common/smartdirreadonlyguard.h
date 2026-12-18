// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREADONLYGUARD_H
#define SMARTDIREADONLYGUARD_H

#include "dfmplugin_smartdirectory_global.h"

#include <QUrl>
#include <Qt>

DPSMARTDIR_BEGIN_NAMESPACE

// Smart directory file views are read-only: every result page (a saved rule
// or the editor preview) must not originate file writes, no matter that the
// listed items point at real file:// targets. The view root URL carries the
// smartdirectory scheme, so blocking is decided from the view root; the
// window check is only a fallback for callers that pass no useful URL.
class SmartDirReadOnlyGuard
{
public:
    static SmartDirReadOnlyGuard *instance();

    // Applies or clears the workspace view read-only flag so the window's
    // current URL matches. Call on every window URL change.
    void refreshReadOnlyForUrl(quint64 winId, const QUrl &url);
    // Re-applies according to the window's current URL, e.g. after a view
    // was recreated or a preview session started/stopped.
    void refreshReadOnly(quint64 winId);

    // Editor-side bookkeeping: preview navigation may briefly lag behind the
    // session start, so entering a preview forces the flag on immediately.
    void enterPreview(quint64 winId, const QUrl &previewUrl);
    void leavePreview(quint64 winId);

    bool isSmartDirViewWindow(quint64 winId) const;

    bool blockCut(quint64 winId, const QList<QUrl> &urls, const QUrl &rootUrl) const;
    bool blockDelete(quint64 winId, const QList<QUrl> &urls, const QUrl &rootUrl) const;
    bool blockMoveToTrash(quint64 winId, const QList<QUrl> &urls, const QUrl &rootUrl) const;
    bool blockUndo(quint64 winId, const QUrl &rootUrl) const;
    bool blockRedo(quint64 winId, const QUrl &rootUrl) const;
    bool blockTouchFolder(quint64 winId, const QUrl &rootUrl) const;
    bool blockPaste(quint64 winId, const QList<QUrl> &fromUrls, const QUrl &toUrl) const;
    bool blockDrop(const QList<QUrl> &fromUrls, const QUrl &toUrl) const;
    bool checkDragDropAction(const QList<QUrl> &urls, const QUrl &urlTo,
                             Qt::DropAction *action) const;

private:
    SmartDirReadOnlyGuard() = default;

    void applyReadOnly(quint64 winId, bool readOnly) const;
    quint64 windowIdAtCursor() const;
    bool isSmartDirDropTarget() const;
    bool isSmartDirDragSource(const QList<QUrl> &urls) const;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIREADONLYGUARD_H
