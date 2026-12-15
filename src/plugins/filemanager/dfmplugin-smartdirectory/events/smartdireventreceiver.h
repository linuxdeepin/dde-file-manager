// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREVENTRECEIVER_H
#define SMARTDIREVENTRECEIVER_H

#include "dfmplugin_smartdirectory_global.h"

#include <functional>
#include <QHash>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>

// The sidebar context menu callback typedef must match
// dfmplugin_sidebar::ContextMenuCallback (guide section 5).
namespace dfmplugin_smartdirectory {
using ContextMenuCallback = std::function<void(quint64 windowId, const QUrl &url, const QPoint &globalPos)>;
}
Q_DECLARE_METATYPE(dfmplugin_smartdirectory::ContextMenuCallback);

namespace dfmplugin_smartdirectory {

class SmartDirEditorDialog;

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
    void handleWindowUrlChanged(quint64 winId, const QUrl &url);

private:
    explicit SmartDirEventReceiver(QObject *parent = nullptr);
    void openEditor(quint64 winId, int mode, const QString &ruleId);

    QHash<quint64, QPointer<SmartDirEditorDialog>> editorDialogs;
};

}

#endif   // SMARTDIREVENTRECEIVER_H
