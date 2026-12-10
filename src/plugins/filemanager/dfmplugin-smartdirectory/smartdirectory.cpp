// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirectory.h"
#include "common/smartdirhelper.h"
#include "common/smartdirfileinfo.h"
#include "common/smartdiriterator.h"
#include "common/smartdirwatcher.h"
#include "config/smartdirconfig.h"
#include "storage/smartdirstorage.h"
#include "views/smartdirhomeview.h"
#include "events/smartdireventreceiver.h"

#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/base/urlroute.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>
#include <dfm-base/widgets/filemanagerwindow.h>

#include <QVariantMap>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE

namespace dfmplugin_smartdirectory {
DFM_LOG_REGISTER_CATEGORY(DPSMARTDIR_NAMESPACE)

void SmartDirectory::initialize()
{
    // Registering the config is cheap and must happen early; actually reading
    // rules/presets is deferred to start() so first launch stays fast.
    SmartDirConfig::instance()->initialize();

    UrlRoute::regScheme(SmartDirHelper::homeScheme(), "/", SmartDirHelper::icon(), true, tr("Smart Directory"));
    UrlRoute::regScheme(SmartDirHelper::resultScheme(), "/", SmartDirHelper::icon(), true, tr("Smart Directory"));

    // register the virtual-root file info for both schemes so window titles
    // resolve through InfoFactory (guide section 4.3)
    InfoFactory::regClass<SmartDirFileInfo>(SmartDirHelper::homeScheme());
    InfoFactory::regClass<SmartDirFileInfo>(SmartDirHelper::resultScheme());
    DirIteratorFactory::regClass<SmartDirIterator>(SmartDirHelper::resultScheme());
    WatcherFactory::regClass<SmartDirWatcher>(SmartDirHelper::resultScheme(),
                                              WatcherFactory::RegOpts::kNoCache);
    ViewFactory::regClass<SmartDirHomeView>(SmartDirHelper::homeScheme());

    followEvents();
    bindWindows();
}

bool SmartDirectory::start()
{
    // Load definitions/presets before the workspace registers the result view,
    // so SmartDirFileInfo::exists() and breadcrumb names are ready.
    SmartDirStorage::instance()->reload();

    // register the standard FileView for the result scheme (workspace is
    // ready when start() runs)
    dpfSlotChannel->push("dfmplugin_workspace", "slot_RegisterFileView", SmartDirHelper::resultScheme());
    dpfSlotChannel->push("dfmplugin_workspace", "slot_Model_RegisterLoadStrategy",
                         SmartDirHelper::resultScheme(), DirectoryLoadStrategy::kPreserve);

    // result page keeps default chrome: tree enabled, default list mode
    QVariantMap resultProps;
    resultProps[ViewCustomKeys::kSupportTreeMode] = true;
    resultProps[ViewCustomKeys::kDefaultViewMode] = static_cast<int>(Global::ViewMode::kListMode);
    dpfSlotChannel->push("dfmplugin_workspace", "slot_View_SetCustomViewProperty",
                         SmartDirHelper::resultScheme(), resultProps);

    return true;
}

void SmartDirectory::onWindowOpened(quint64 winId)
{
    auto window = FMWindowsIns.findWindowById(winId);
    Q_ASSERT_X(window, "SmartDirectory", "Cannot find window by id");

    if (window->titleBar())
        regCrumbToTitleBar();
    else
        connect(window, &FileManagerWindow::titleBarInstallFinished, this, &SmartDirectory::regCrumbToTitleBar, Qt::DirectConnection);

    if (window->sideBar())
        updateEntryToSideBar();
    else
        connect(window, &FileManagerWindow::sideBarInstallFinished, this, &SmartDirectory::updateEntryToSideBar, Qt::DirectConnection);
}

void SmartDirectory::regCrumbToTitleBar()
{
    static std::once_flag flag;
    std::call_once(flag, [this]() {
        // home page: no view-mode buttons, no detail-space button (guide section 4.1)
        QVariantMap homeProps;
        homeProps[ViewCustomKeys::kSupportIconMode] = false;
        homeProps[ViewCustomKeys::kSupportListMode] = false;
        homeProps[ViewCustomKeys::kSupportTreeMode] = false;
        homeProps["Property_Key_HideDetailSpaceBtn"] = true;
        dpfSlotChannel->push("dfmplugin_titlebar", "slot_Custom_Register", SmartDirHelper::homeScheme(), homeProps);

        // result page: keep default chrome, tree stays enabled (guide section 4.2)
        QVariantMap resultProps;
        resultProps[ViewCustomKeys::kSupportTreeMode] = true;
        dpfSlotChannel->push("dfmplugin_titlebar", "slot_Custom_Register", SmartDirHelper::resultScheme(), resultProps);
    });
}

void SmartDirectory::updateEntryToSideBar()
{
    // the entry itself is rendered from the plugin JSON metadata; here only
    // the two-item context menu callback is injected
    static std::once_flag flag;
    std::call_once(flag, [this]() {
        ContextMenuCallback contextMenuCb { SmartDirEventReceiver::sidebarContextMenu };
        QVariantMap map {
            { "Property_Key_CallbackContextMenu", QVariant::fromValue(contextMenuCb) },
        };

        dpfSlotChannel->push("dfmplugin_sidebar", "slot_Item_Update", SmartDirHelper::homeRootUrl(), map);
    });
}

void SmartDirectory::followEvents()
{
    dpfHookSequence->follow("dfmplugin_titlebar", "hook_Crumb_Seprate",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::sepateTitlebarCrumb);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_SendChangeCurrentUrl",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::redirectResultRootUrl);
}

void SmartDirectory::bindWindows()
{
    const auto &winIdList { FMWindowsIns.windowIdList() };
    std::for_each(winIdList.begin(), winIdList.end(), [this](quint64 id) {
        onWindowOpened(id);
    });
    connect(&FMWindowsIns, &FileManagerWindowsManager::windowOpened, this, &SmartDirectory::onWindowOpened, Qt::DirectConnection);
}

}   // namespace dfmplugin_smartdirectory
