// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirectory.h"
#include "common/smartdirhelper.h"
#include "common/smartdirfileinfo.h"
#include "common/smartdiriterator.h"
#include "common/smartdirreadonlyguard.h"
#include "common/smartdirwatcher.h"
#include "config/smartdirconfig.h"
#include "storage/smartdirstorage.h"
#include "views/smartdirhomeview.h"
#include "views/smartdirindexhintcontroller.h"
#include "views/smartdirrulebar.h"
#include "events/smartdireventreceiver.h"
#include "menus/smartdirmenuscene.h"

#include "plugins/common/dfmplugin-menu/menu_eventinterface_helper.h"

#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/base/urlroute.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/widgets/filemanagerwindowsmanager.h>
#include <dfm-base/widgets/filemanagerwindow.h>

#include <QVariantMap>
#include <Qt>

#include <functional>

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE

namespace {

using CreateTopWidgetCallback = std::function<QWidget *()>;
using ShowTopWidgetCallback = std::function<bool(QWidget *, const QUrl &)>;

}   // namespace

Q_DECLARE_METATYPE(CreateTopWidgetCallback)
Q_DECLARE_METATYPE(ShowTopWidgetCallback)
Q_DECLARE_METATYPE(Qt::DropAction *)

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
    dfmplugin_menu_util::menuSceneRegisterScene(SmartDirMenuCreator::name(),
                                                new SmartDirMenuCreator());
    dpfSlotChannel->push("dfmplugin_workspace", "slot_RegisterFileView", SmartDirHelper::resultScheme());
    dpfSlotChannel->push("dfmplugin_workspace", "slot_RegisterMenuScene",
                         SmartDirHelper::resultScheme(), SmartDirMenuCreator::name());
    dpfSlotChannel->push("dfmplugin_workspace", "slot_Model_RegisterLoadStrategy",
                         SmartDirHelper::resultScheme(), DirectoryLoadStrategy::kPreserve);

    // Result page: icon/list only. Tree mode is explicitly disabled because
    // tree expansion browses the real directory instead of rule hits, which
    // this product decision excludes.
    QVariantMap resultProps;
    resultProps[ViewCustomKeys::kSupportTreeMode] = false;
    resultProps[ViewCustomKeys::kDefaultViewMode] = static_cast<int>(Global::ViewMode::kListMode);
    dpfSlotChannel->push("dfmplugin_workspace", "slot_View_SetCustomViewProperty",
                         SmartDirHelper::resultScheme(), resultProps);

    // result rule bar (condition tags + refresh/alert)
    CreateTopWidgetCallback createTopWidget { []() { return new SmartDirRuleBar; } };
    ShowTopWidgetCallback showTopWidget { SmartDirRuleBar::showForUrl };
    QVariantMap topWidgetMap {
        { QStringLiteral("Property_Key_Scheme"), SmartDirHelper::resultScheme() },
        { QStringLiteral("Property_Key_KeepShow"), true },
        { QStringLiteral("Property_Key_KeepTop"), true },
        { QStringLiteral("Property_Key_CreateTopWidgetCallback"), QVariant::fromValue(createTopWidget) },
        { QStringLiteral("Property_Key_ShowTopWidgetCallback"), QVariant::fromValue(showTopWidget) }
    };
    dpfSlotChannel->push("dfmplugin_workspace", "slot_RegisterCustomTopWidget", topWidgetMap);

    SmartDirIndexHintController::instance()->start();

    // In-result search reuses the generic titlebar search flow: the search
    // plugin falls back to IteratorSearcher for non-file schemes, which walks
    // SmartDirIterator and matches file names against the keyword, the same
    // way the recent page searches.

    return true;
}

void SmartDirectory::onWindowOpened(quint64 winId)
{
    auto window = FMWindowsIns.findWindowById(winId);
    Q_ASSERT_X(window, "SmartDirectory", "Cannot find window by id");

    // Smart directory file views are read-only; cd() is the one funnel every
    // navigation passes through (home cards, breadcrumbs, editor preview and
    // tab switches), so the view read-only flag is applied here. The
    // kChangeCurrentUrl subscription alone misses direct cd() calls that
    // never publish the event.
    connect(window, &FileManagerWindow::currentUrlChanged, this, [winId](const QUrl &url) {
        SmartDirReadOnlyGuard::instance()->refreshReadOnlyForUrl(winId, url);
    }, Qt::DirectConnection);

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

        // Result page: hide the tree-view button as well. The titlebar chain
        // and the workspace chain must agree, otherwise the button stays
        // visible/usable.
        QVariantMap resultProps;
        resultProps[ViewCustomKeys::kSupportTreeMode] = false;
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
    dpfHookSequence->follow("dfmplugin_titlebar", "hook_TitleBar_SearchRequest",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleSearchRequest);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_SendChangeCurrentUrl",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::redirectResultRootUrl);

    // Read-only preview and virtual-root write protection (guide section 6).
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_CutFiles",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutCutFiles);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_DeleteFiles",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutDeleteFiles);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_MoveToTrash",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutMoveToTrash);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_PasteFiles",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutPasteFiles);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_EnterPressed",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutEnterPressed);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_UndoFiles",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutUndoFiles);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_RedoFiles",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutRedoFiles);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_ShortCut_TouchFolder",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleShortCutTouchFolder);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_DragDrop_IsDrop",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleDragDropIsDrop);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_DragDrop_FileDrop",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleDragDropFileDrop);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_DragDrop_CheckDragDropAction",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleDragDropCheckAction);
    dpfHookSequence->follow("dfmplugin_workspace", "hook_DragDrop_FileCanMove",
                            SmartDirEventReceiver::instance(), &SmartDirEventReceiver::handleDragDropFileCanMove);

    dpfSignalDispatcher->subscribe("dfmplugin_smartdirectory", "signal_NewSmartDirRequested",
                                   SmartDirEventReceiver::instance(),
                                   &SmartDirEventReceiver::handleNewSmartDirRequested);
    dpfSignalDispatcher->subscribe("dfmplugin_smartdirectory", "signal_EditSmartDirRequested",
                                   SmartDirEventReceiver::instance(),
                                   &SmartDirEventReceiver::handleEditSmartDirRequested);
    dpfSignalDispatcher->subscribe("dfmplugin_search", "signal_SaveAsSmartDirRequested",
                                   SmartDirEventReceiver::instance(),
                                   &SmartDirEventReceiver::handleSaveAsSmartDirRequested);
    dpfSignalDispatcher->subscribe(GlobalEventType::kChangeCurrentUrl,
                                   SmartDirEventReceiver::instance(),
                                   &SmartDirEventReceiver::handleWindowUrlChanged);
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
