// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRINDEXHINTCONTROLLER_H
#define SMARTDIRINDEXHINTCONTROLLER_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirindexadvisory.h"
#include "query/smartdirquerytypes.h"

#include <dfm-base/widgets/viewhintmessage/viewhintmessage.h>

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>
#include <QUrl>
#include <QVariantMap>

DPSMARTDIR_BEGIN_NAMESPACE

// Drives the formal smart-directory result page ViewHintMessage (P0-P6),
// per-window page-session dismissal, P6 completion tracking and actions.
class SmartDirIndexHintController : public QObject
{
    Q_OBJECT

public:
    static SmartDirIndexHintController *instance();

    void start();

private:
    struct PageState
    {
        QUrl url;
        QPointer<DFMBASE_NAMESPACE::ViewHintMessage> hint;
        QSet<QString> dismissedKeys;
        QString shownKey;
        QString shownText;
        bool awaitingCompletion { false };
    };

    explicit SmartDirIndexHintController(QObject *parent = nullptr);

    bool isFormalResultUrl(const QUrl &url) const;
    void onWindowOpened(quint64 winId);
    void onWindowClosed(quint64 winId);
    void onWindowUrlChanged(quint64 winId, const QUrl &url);
    void onMonitorChanged();
    void onQueryStateChanged(const SmartDirQueryState &state);
    void resetPage(quint64 winId);
    void closeHint(PageState &page);
    void evaluateWindow(quint64 winId);
    void showHint(quint64 winId, PageState &page, const SmartDirHint &hint);
    QVariantMap buildHintContent(const SmartDirHint &hint) const;
    void onHintAction(quint64 winId, const QString &actionId);

    QHash<quint64, PageState> pages;
    bool started { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRINDEXHINTCONTROLLER_H
