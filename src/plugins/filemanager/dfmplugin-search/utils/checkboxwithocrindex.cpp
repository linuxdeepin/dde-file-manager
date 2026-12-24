// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "checkboxwithocrindex.h"

#include "indexstatuscontroller.h"
#include <dfm-base/utils/indexclients/ocrindexclient.h>
#include "searchmanager/searchmanager.h"

DFMBASE_USE_NAMESPACE

namespace dfmplugin_search {

CheckBoxWithOcrIndex::CheckBoxWithOcrIndex(QWidget *parent)
    : IndexStatusCheckBox(parent)
{
    IndexStatusControllerOptions options;
    options.logTag = QStringLiteral("OcrIndex");
    options.inactiveText = tr("Enable to search text in images");
    options.indexingInitialText = tr("Building index");
    options.indexingFilesText = tr("Building index, %1 files indexed");
    options.indexingItemsText = tr("Building index, %1/%2 items indexed");
    options.failedMainText = tr("Index update failed, please");
    options.failedLinkText = tr("try updating again");
    options.completedMainText = tr("Index update completed, last update time: %1");
    options.completedLinkText = tr("Update index now");
    options.waitingPowerMainText = tr("Currently using battery, index update has been paused");
    options.waitingPowerSaveMainText = tr("Power saving mode is enabled, index update has been paused");
    options.waitingIdleMainText = tr("Waiting for the device to become idle to continue updating");
    options.waitingUpgradeMainText = tr("Waiting for index service upgrade");
    options.waitingUpdateLinkText = tr("Continue updating");
    options.waitingUpgradeLinkText = tr("Update index now");

    m_controller = new IndexStatusController(this, OcrIndexClient::instance(), options, this);
    connect(SearchManager::instance(), &SearchManager::enableOcrTextSearchChanged, this, [this](bool enable) {
        m_controller->syncCheckedState(enable);
    });
}

void CheckBoxWithOcrIndex::connectToBackend()
{
    m_controller->connectToBackend();
}

void CheckBoxWithOcrIndex::initStatusBar()
{
    m_controller->initStatusBar();
}

}   // namespace dfmplugin_search
