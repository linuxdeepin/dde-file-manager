// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdireventreceiver.h"
#include "common/smartdirhelper.h"
#include "storage/smartdirstorage.h"
#include "views/smartdirhomeview.h"

#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>

#include <dfm-framework/dpf.h>

#include <QMenu>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE
using namespace dfmplugin_smartdirectory;

namespace {

QVariantMap pinnedProperties(const SmartDirDefinition &definition)
{
    return {
        { QStringLiteral("Property_Key_Group"), QStringLiteral("Group_Common") },
        { QStringLiteral("Property_Key_DisplayName"), definition.name },
        { QStringLiteral("Property_Key_Icon"), QVariant::fromValue(SmartDirHelper::icon()) },
        { QStringLiteral("Property_Key_ReportName"), QStringLiteral("SmartDirectory") },
        { QStringLiteral("Property_Key_VisiableControl"), QStringLiteral("hidden_me") }
    };
}

}   // namespace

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

void SmartDirEventReceiver::restorePinnedEntries()
{
    SmartDirStorage *storage = SmartDirStorage::instance();
    const SmartDirDisplayState &display = storage->displayState();
    for (const QString &id : display.pinnedIds) {
        const SmartDirDefinition *definition = storage->definition(id);
        if (!definition || definition->kind != SmartDirKind::User)
            continue;

        dpfSlotChannel->push("dfmplugin_sidebar", "slot_Item_Add",
                             SmartDirHelper::resultUrl(id), pinnedProperties(*definition));
    }
}
