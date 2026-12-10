// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIREVENTRECEIVER_H
#define SMARTDIREVENTRECEIVER_H

#include "dfmplugin_smartdirectory_global.h"

#include <functional>
#include <QObject>
#include <QPoint>
#include <QUrl>
#include <QVariantMap>

// The sidebar context menu callback typedef must match
// dfmplugin_sidebar::ContextMenuCallback (guide section 5).
namespace dfmplugin_smartdirectory {
using ContextMenuCallback = std::function<void(quint64 windowId, const QUrl &url, const QPoint &globalPos)>;
}
Q_DECLARE_METATYPE(dfmplugin_smartdirectory::ContextMenuCallback);

namespace dfmplugin_smartdirectory {

class SmartDirEventReceiver : public QObject
{
    Q_OBJECT

public:
    static SmartDirEventReceiver *instance();
    static void sidebarContextMenu(quint64 windowId, const QUrl &url, const QPoint &globalPos);
    static void restorePinnedEntries();

public slots:
    bool sepateTitlebarCrumb(const QUrl &url, QList<QVariantMap> *mapGroup);
    bool redirectResultRootUrl(quint64 winId, const QUrl &url);
    bool handleSearchRequest(quint64 winId, const QString &text, bool *handled);

private:
    explicit SmartDirEventReceiver(QObject *parent = nullptr);
};

}

#endif   // SMARTDIREVENTRECEIVER_H
