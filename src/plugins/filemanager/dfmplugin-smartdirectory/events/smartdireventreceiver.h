// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREVENTRECEIVER_H
#define SMARTDIREVENTRECEIVER_H

#include "dfmplugin_smartdirectory_global.h"

#include <functional>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>
#include <Qt>

// The sidebar context menu callback typedef must match
// dfmplugin_sidebar::ContextMenuCallback (guide section 5).
namespace dfmplugin_smartdirectory {
using ContextMenuCallback = std::function<void(quint64 windowId, const QUrl &url, const QPoint &globalPos)>;
}
Q_DECLARE_METATYPE(dfmplugin_smartdirectory::ContextMenuCallback);

namespace dfmplugin_smartdirectory {

class SmartDirEditorDialog;
struct SmartDirEditorState;

class SmartDirEventReceiver : public QObject
{
    Q_OBJECT

public:
    static SmartDirEventReceiver *instance();
    static void sidebarContextMenu(quint64 windowId, const QUrl &url, const QPoint &globalPos);

public slots:
    bool sepateTitlebarCrumb(const QUrl &url, QList<QVariantMap> *mapGroup);
    bool redirectResultRootUrl(quint64 winId, const QUrl &url);
    bool handleSearchRequest(quint64 winId, const QString &text, bool *handled);
    void handleNewSmartDirRequested(quint64 winId);
    void handleEditSmartDirRequested(quint64 winId, const QString &ruleId);
    void handleSaveAsSmartDirRequested(quint64 winId, const QVariantMap &snapshot);
    void handleWindowUrlChanged(quint64 winId, const QUrl &url);

    bool handleShortCutCutFiles(quint64 winId, const QList<QUrl> &urls, const QUrl &rootUrl);
    bool handleShortCutDeleteFiles(quint64 winId, const QList<QUrl> &urls, const QUrl &rootUrl);
    bool handleShortCutMoveToTrash(quint64 winId, const QList<QUrl> &urls, const QUrl &rootUrl);
    bool handleShortCutPasteFiles(quint64 winId, const QList<QUrl> &fromUrls, const QUrl &toUrl);
    bool handleShortCutEnterPressed(quint64 winId, const QList<QUrl> &urls);
    bool handleShortCutUndoFiles(quint64 winId, const QUrl &rootUrl);
    bool handleShortCutRedoFiles(quint64 winId, const QUrl &rootUrl);
    bool handleShortCutTouchFolder(quint64 winId, const QUrl &rootUrl);
    bool handleDragDropIsDrop(const QUrl &url);
    bool handleDragDropFileDrop(const QList<QUrl> &fromUrls, const QUrl &toUrl);
    bool handleDragDropCheckAction(const QList<QUrl> &urls, const QUrl &urlTo,
                                   Qt::DropAction *action);
    bool handleDragDropFileCanMove(const QUrl &url);

private:
    explicit SmartDirEventReceiver(QObject *parent = nullptr);
    void openEditor(quint64 winId, int mode, const QString &ruleId,
                    const SmartDirEditorState *initialState = nullptr);

    QHash<quint64, QPointer<SmartDirEditorDialog>> editorDialogs;
};

}

#endif   // SMARTDIREVENTRECEIVER_H
