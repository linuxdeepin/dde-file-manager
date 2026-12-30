// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirmenuscene.h"

#include "common/smartdirhelper.h"
#include "common/smartdirwatcher.h"
#include "storage/smartdiroperations.h"

#include "plugins/common/dfmplugin-menu/menu_eventinterface_helper.h"
#include "plugins/common/dfmplugin-menu/menuscene/action_defines.h"

#include <DDesktopServices>
#include <dfm-base/dfm_menu_defines.h>
#include <dfm-base/utils/dialogmanager.h>
#include <dfm-base/utils/sysinfoutils.h>
#include <dfm-framework/dpf.h>

#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QProcess>
#include <QStringList>

DFMBASE_USE_NAMESPACE
DGUI_USE_NAMESPACE
DPSMARTDIR_USE_NAMESPACE

namespace dfmplugin_smartdirectory {

namespace {

constexpr char kWorkspaceMenuSceneName[] = "WorkspaceMenu";
constexpr char kDConfigMenuFilterSceneName[] = "DConfigMenuFilter";
constexpr char kRemoveFromSmartDirActionId[] = "smartdir-remove-from-here";
constexpr char kOpenFileLocationActionId[] = "open-file-location";
constexpr char kWorkspaceEventSpace[] = "dfmplugin_workspace";
constexpr char kRefreshDirSlot[] = "slot_RefreshDir";
constexpr char kShowViewHintSlot[] = "slot_ShowViewHint";

QString actionId(const QAction *action)
{
    return action ? action->property(ActionPropertyKey::kActionID).toString()
                  : QString();
}

QString actionSceneName(const AbstractMenuScene *scene, QAction *action)
{
    if (auto *owner = scene->scene(action))
        return owner->name();
    return QString();
}

bool openFileLocation(const QString &path)
{
    // why? because 'DDesktopServices::showFileItem(realUrl(event->url()))' will call session bus 'org.freedesktop.FileManager1'
    // but cannot find session bus when user is root!
    if (SysInfoUtils::isRootUser()) {
        const QStringList urls { path };
        return QProcess::startDetached("dde-file-manager",
                                       QStringList() << "--show-item" << urls << "--raw");
    }

    return DDesktopServices::showFileItem(path);
}

// Scenes whose actions may appear on a smart directory page. Every other
// scene — third-party extension menus (ExtendMenu), OEM menus, new-create,
// send-to, share, tag, bookmark — is hidden wholesale. This is the
// OpticalMenuScene pattern for a read-only file view.
QStringList whiteSceneList()
{
    static const QStringList scenes {
        QStringLiteral("WorkspaceMenu"),
        QStringLiteral("ClipBoardMenu"),
        QStringLiteral("OpenDirMenu"),
        QStringLiteral("FileOperatorMenu"),
        QStringLiteral("OpenWithMenu"),
        QStringLiteral("SortAndDisplayMenu"),
        QStringLiteral("PropertyMenu")
    };
    return scenes;
}

// Read-only operations on result items: opening, copying and viewing.
QStringList whiteFileActIdList()
{
    static const QStringList ids {
        QString::fromLatin1(dfmplugin_menu::ActionID::kOpen),
        QString::fromLatin1(dfmplugin_menu::ActionID::kOpenWith),
        QString::fromLatin1(dfmplugin_menu::ActionID::kOpenInNewWindow),
        QString::fromLatin1(dfmplugin_menu::ActionID::kOpenInNewTab),
        QString::fromLatin1(dfmplugin_menu::ActionID::kCopy),
        QString::fromLatin1(dfmplugin_menu::ActionID::kCopyFilePath),
        QString::fromLatin1(dfmplugin_menu::ActionID::kCopyFolderPath),
        QString::fromLatin1(dfmplugin_menu::ActionID::kReverseSelect),
        QStringLiteral("property")
    };
    return ids;
}

// The result root is a virtual directory: view configuration, selection and
// refresh only. No paste, no new-folder/new-document (the virtual root does
// not accept writes). No property either: the empty-area action targets the
// virtual root, so the dialog would show a non-filesystem directory with a
// zero child count — matching the old search page, which omits it too.
QStringList whiteEmptyActIdList()
{
    static const QStringList ids {
        QStringLiteral("refresh"),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSelectAll),
        QString::fromLatin1(dfmplugin_menu::ActionID::kDisplayAs),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSortBy),
        QString::fromLatin1(dfmplugin_menu::ActionID::kGroupBy)
    };
    return ids;
}

// Behavioral safety net: even if a hidden write action ever reaches
// triggered(), it must not run.
bool isWriteAction(const QString &actionId)
{
    static const QStringList ids {
        QString::fromLatin1(dfmplugin_menu::ActionID::kRename),
        QString::fromLatin1(dfmplugin_menu::ActionID::kDelete),
        QString::fromLatin1(dfmplugin_menu::ActionID::kCut),
        QString::fromLatin1(dfmplugin_menu::ActionID::kPaste),
        QString::fromLatin1(dfmplugin_menu::ActionID::kNewFolder),
        QString::fromLatin1(dfmplugin_menu::ActionID::kNewDoc),
        QString::fromLatin1(dfmplugin_menu::ActionID::kNewOfficeText),
        QString::fromLatin1(dfmplugin_menu::ActionID::kNewSpreadsheets),
        QString::fromLatin1(dfmplugin_menu::ActionID::kNewPresentation),
        QString::fromLatin1(dfmplugin_menu::ActionID::kNewPlainText),
        QString::fromLatin1(dfmplugin_menu::ActionID::kCreateSymlink),
        QString::fromLatin1(dfmplugin_menu::ActionID::kShare),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSendTo),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSendToDesktop),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSendToBluetooth),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSetAsWallpaper),
        QString::fromLatin1(dfmplugin_menu::ActionID::kEmptyTrash),
        QStringLiteral("move-to-trash"),
        QStringLiteral("undo"),
        QStringLiteral("redo")
    };
    return ids.contains(actionId);
}

}   // namespace

AbstractMenuScene *SmartDirMenuCreator::create()
{
    return new SmartDirMenuScene();
}

SmartDirMenuScene::SmartDirMenuScene(QObject *parent)
    : AbstractMenuScene(parent)
{
}

QString SmartDirMenuScene::name() const
{
    return SmartDirMenuCreator::name();
}

bool SmartDirMenuScene::initialize(const QVariantHash &params)
{
    currentDir = params.value(MenuParamKey::kCurrentDir).toUrl();
    windowId = params.value(MenuParamKey::kWindowId).toULongLong();
    isEmptyArea = params.value(MenuParamKey::kIsEmptyArea).toBool();
    selectFiles = params.value(MenuParamKey::kSelectFiles).value<QList<QUrl>>();
    removeAction = nullptr;
    openFileLocationAction = nullptr;
    removeFileUrls.clear();
    removeFilePaths.clear();
    openLocationPaths.clear();
    ruleId.clear();
    previewMode = false;
    canRemove = false;
    if (!currentDir.isValid())
        return false;

    // The preview page has no refresh entry anywhere (guide section 4.4);
    // formal result pages keep it in the rule bar and the empty-area menu.
    previewMode = SmartDirHelper::isPreviewUrl(currentDir);
    ruleId = SmartDirHelper::ruleId(currentDir);
    canRemove = collectRemovableFiles();

    if (!isEmptyArea) {
        for (const QUrl &selected : selectFiles) {
            if (!selected.isLocalFile())
                continue;
            const QString path = selected.toLocalFile();
            if (!path.isEmpty() && QDir::isAbsolutePath(path))
                openLocationPaths.append(path);
        }
    }

    QList<AbstractMenuScene *> currentScene;
    if (auto workspaceScene = dfmplugin_menu_util::menuSceneCreateScene(kWorkspaceMenuSceneName))
        currentScene.append(workspaceScene);
    if (auto filterScene = dfmplugin_menu_util::menuSceneCreateScene(kDConfigMenuFilterSceneName))
        currentScene.append(filterScene);
    currentScene.append(subScene);
    setSubscene(currentScene);

    return AbstractMenuScene::initialize(params);
}

bool SmartDirMenuScene::collectRemovableFiles()
{
    if (isEmptyArea || previewMode || selectFiles.isEmpty())
        return false;
    if (currentDir.scheme() != SmartDirHelper::resultScheme() || ruleId.isEmpty())
        return false;

    const SmartDirDefinition *definition = SmartDirOperations::instance()->definition(ruleId);
    if (!definition || definition->kind != SmartDirKind::User)
        return false;

    for (const QUrl &selected : selectFiles) {
        if (!selected.isLocalFile())
            continue;
        const QString path = selected.toLocalFile();
        if (path.isEmpty() || !QDir::isAbsolutePath(path) || removeFilePaths.contains(path))
            continue;
        const QFileInfo info(path);
        if (!info.exists() || !info.isFile())
            continue;
        removeFileUrls.append(selected);
        removeFilePaths.append(path);
    }
    return !removeFilePaths.isEmpty();
}

bool SmartDirMenuScene::create(QMenu *parent)
{
    const bool created = AbstractMenuScene::create(parent);
    if (parent && !isEmptyArea && !openFileLocationAction) {
        openFileLocationAction = parent->addAction(tr("Open file location"));
        openFileLocationAction->setObjectName(QStringLiteral("smartDirOpenFileLocationAction"));
        openFileLocationAction->setProperty(
                ActionPropertyKey::kActionID,
                QString::fromLatin1(kOpenFileLocationActionId));
    }
    if (parent && canRemove && !removeAction) {
        removeAction = parent->addAction(tr("Remove from this smart directory"));
        removeAction->setObjectName(QStringLiteral("smartDirRemoveAction"));
        removeAction->setProperty(ActionPropertyKey::kActionID,
                                  QString::fromLatin1(kRemoveFromSmartDirActionId));
    }
    return created;
}

AbstractMenuScene *SmartDirMenuScene::scene(QAction *action) const
{
    if (action && (action == removeAction || action == openFileLocationAction))
        return const_cast<SmartDirMenuScene *>(this);
    return AbstractMenuScene::scene(action);
}

void SmartDirMenuScene::updateState(QMenu *parent)
{
    AbstractMenuScene::updateState(parent);
    if (!parent)
        return;

    const QStringList scenes = whiteSceneList();
    const QStringList fileIds = whiteFileActIdList();
    const QStringList emptyIds = whiteEmptyActIdList();

    for (QAction *action : parent->actions()) {
        if (!action)
            continue;
        if (action->isSeparator()) {
            action->setVisible(true);
            continue;
        }

        if (action == removeAction) {
            action->setVisible(canRemove && !isEmptyArea && !previewMode);
            continue;
        }

        if (action == openFileLocationAction) {
            action->setVisible(!isEmptyArea && !openLocationPaths.isEmpty());
            continue;
        }

        const QString sceneName = actionSceneName(this, action);
        if (!scenes.contains(sceneName)) {
            action->setVisible(false);
            continue;
        }

        const QString id = actionId(action);
        const QStringList &allowed = isEmptyArea ? emptyIds : fileIds;
        const bool refreshHidden = previewMode && id == QLatin1String("refresh");
        if (refreshHidden || !allowed.contains(id))
            action->setVisible(false);
    }

    if (openFileLocationAction && openFileLocationAction->isVisible()) {
        QList<QAction *> actions = parent->actions();
        if (actions.removeOne(openFileLocationAction)) {
            actions.insert(qMin(1, actions.size()), openFileLocationAction);
            parent->addActions(actions);
        }
    }
}

bool SmartDirMenuScene::triggered(QAction *action)
{
    if (action) {
        if (action == removeAction) {
            handleRemoveSelectedFiles();
            return true;
        }

        if (action == openFileLocationAction) {
            handleOpenFileLocation();
            return true;
        }

        const QString id = actionId(action);
        // Write actions are swallowed wherever they come from; the preview
        // page additionally has no refresh path (guide section 4.4).
        if (isWriteAction(id) || (previewMode && id == QLatin1String("refresh")))
            return true;
    }
    return AbstractMenuScene::triggered(action);
}

void SmartDirMenuScene::handleRemoveSelectedFiles()
{
    if (ruleId.isEmpty() || removeFilePaths.isEmpty())
        return;

    QList<QUrl> removedUrls;
    for (int i = 0; i < removeFilePaths.size(); ++i) {
        QString detail;
        const SmartDirError result =
                SmartDirOperations::instance()->addExclusion(ruleId, removeFilePaths.at(i), &detail);
        if (result == SmartDirError::NoError) {
            removedUrls.append(removeFileUrls.at(i));
            continue;
        }
        if (result == SmartDirError::LimitReached)
            notifyExclusionLimit();
        else
            notifyExclusionFailure(result, detail);
        break;
    }

    if (removedUrls.isEmpty())
        return;

    // Remove just the affected rows through the standard watcher path,
    // matching how a normal file view reacts to deleted files. Only fall
    // back to a full refresh if no result view holds a watcher for this rule.
    bool watcherNotified = false;
    for (const QUrl &url : removedUrls) {
        if (SmartDirWatcher::notifyFileDeleted(currentDir, url) > 0)
            watcherNotified = true;
    }
    if (!watcherNotified) {
        const QList<QUrl> urls { currentDir };
        dpfSlotChannel->push(kWorkspaceEventSpace, kRefreshDirSlot, urls);
    }
}

void SmartDirMenuScene::handleOpenFileLocation()
{
    for (const QString &path : openLocationPaths)
        openFileLocation(path);
}

void SmartDirMenuScene::notifyExclusionLimit()
{
    if (windowId == 0)
        return;
    QVariantMap content;
    content.insert(QStringLiteral("icon"), QStringLiteral("dialog-information"));
    content.insert(QStringLiteral("text"),
                   tr("Unable to remove. The removal limit for this directory has been reached."));
    dpfSlotChannel->push(kWorkspaceEventSpace, kShowViewHintSlot, windowId, content);
}

void SmartDirMenuScene::notifyExclusionFailure(SmartDirError error, const QString &detail)
{
    DialogManager::instance()->showErrorDialog(
            tr("Failed to remove from smart directory"),
            detail.isEmpty() ? SmartDirDefinition::errorString(error) : detail);
}

}  // namespace dfmplugin_smartdirectory