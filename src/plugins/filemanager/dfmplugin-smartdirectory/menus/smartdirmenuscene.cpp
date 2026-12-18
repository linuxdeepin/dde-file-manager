// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirmenuscene.h"

#include "common/smartdirhelper.h"

#include "plugins/common/dfmplugin-menu/menu_eventinterface_helper.h"
#include "plugins/common/dfmplugin-menu/menuscene/action_defines.h"

#include <dfm-base/dfm_menu_defines.h>

#include <QAction>
#include <QMenu>
#include <QStringList>

DFMBASE_USE_NAMESPACE
DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr char kWorkspaceMenuSceneName[] = "WorkspaceMenu";
constexpr char kDConfigMenuFilterSceneName[] = "DConfigMenuFilter";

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
// not accept writes).
QStringList whiteEmptyActIdList()
{
    static const QStringList ids {
        QStringLiteral("refresh"),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSelectAll),
        QString::fromLatin1(dfmplugin_menu::ActionID::kDisplayAs),
        QString::fromLatin1(dfmplugin_menu::ActionID::kSortBy),
        QString::fromLatin1(dfmplugin_menu::ActionID::kGroupBy),
        QStringLiteral("property")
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
    if (!currentDir.isValid())
        return false;

    // The preview page has no refresh entry anywhere (guide section 4.4);
    // formal result pages keep it in the rule bar and the empty-area menu.
    previewMode = SmartDirHelper::isPreviewUrl(currentDir);

    QList<AbstractMenuScene *> currentScene;
    if (auto workspaceScene = dfmplugin_menu_util::menuSceneCreateScene(kWorkspaceMenuSceneName))
        currentScene.append(workspaceScene);
    if (auto filterScene = dfmplugin_menu_util::menuSceneCreateScene(kDConfigMenuFilterSceneName))
        currentScene.append(filterScene);
    currentScene.append(subScene);
    setSubscene(currentScene);

    return AbstractMenuScene::initialize(params);
}

bool SmartDirMenuScene::create(QMenu *parent)
{
    return AbstractMenuScene::create(parent);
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
}

bool SmartDirMenuScene::triggered(QAction *action)
{
    if (action) {
        const QString id = actionId(action);
        // Write actions are swallowed wherever they come from; the preview
        // page additionally has no refresh path (guide section 4.4).
        if (isWriteAction(id) || (previewMode && id == QLatin1String("refresh")))
            return true;
    }
    return AbstractMenuScene::triggered(action);
}
