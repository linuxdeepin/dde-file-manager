// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirindexactions.h"

#include "query/smartdirindexmonitor.h"

#include <dfm-base/base/configs/dconfig/dconfigmanager.h>
#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/utils/indexclients/filenameindexclient.h>
#include <dfm-base/utils/indexclients/indexclientconstants.h>
#include <dfm-base/utils/indexclients/ocrindexclient.h>
#include <dfm-base/utils/indexclients/textindexclient.h>

#include <dfm-framework/dpf.h>

#include <dfm-search/dsearch_global.h>

DPSMARTDIR_USE_NAMESPACE
DFMBASE_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

void setConfigEnabled(const char *key, bool enabled)
{
    DConfigManager::instance()->setValue(IndexClientConfig::kSearchCfgPath, key, enabled);
}

bool depended(const SmartDirTargetPlan &plan, SmartDirTarget target)
{
    return plan.dependencyTargets.contains(target);
}

}   // namespace

void SmartDirIndexActions::perform(const Request &request)
{
    if (request.actionId == QLatin1String(SmartDirHintActionId::kEnableFileIndex)) {
        enableFileIndex();
    } else if (request.actionId == QLatin1String(SmartDirHintActionId::kEnableMissingIndexes)) {
        enableMissingIndexes(request);
    } else if (request.actionId == QLatin1String(SmartDirHintActionId::kForceUpdate)) {
        forceUpdate(request);
    } else if (request.actionId == QLatin1String(SmartDirHintActionId::kBypassPause)) {
        bypassPause(request);
    } else if (request.actionId == QLatin1String(SmartDirHintActionId::kOpenSettings)) {
        openSettings(request.winId);
    } else if (request.actionId == QLatin1String(SmartDirHintActionId::kRefreshNow)) {
        refreshNow(request.pageUrl);
    }
}

void SmartDirIndexActions::enableFileIndex()
{
    setConfigEnabled(IndexClientConfig::kEnableFileIndexSearch, true);
    auto *monitor = SmartDirIndexMonitor::instance();
    monitor->applyEnabledChange(SmartDirIndexMonitor::Slot::FileName, true);
    monitor->flush();
}

void SmartDirIndexActions::enableMissingIndexes(const Request &request)
{
    auto *monitor = SmartDirIndexMonitor::instance();
    if (depended(request.plan, SmartDirTarget::Content) && !request.runtime.content.enabled) {
        setConfigEnabled(IndexClientConfig::kEnableFullTextSearch, true);
        monitor->applyEnabledChange(SmartDirIndexMonitor::Slot::Content, true);
    }
    if (depended(request.plan, SmartDirTarget::Ocr) && !request.runtime.ocr.enabled) {
        setConfigEnabled(IndexClientConfig::kEnableOcrTextSearch, true);
        monitor->applyEnabledChange(SmartDirIndexMonitor::Slot::Ocr, true);
    }
    monitor->flush();
}

void SmartDirIndexActions::forceUpdate(const Request &request)
{
    const QStringList paths = Global::defaultIndexedDirectory();
    if (request.hintKey == QLatin1String("P4_UPGRADE")) {
        if (depended(request.plan, SmartDirTarget::Content) && request.runtime.content.enabled
            && request.runtime.content.state == QLatin1String("WaitingUpgrade")) {
            TextIndexClient::instance()->forceUpdateIndex(paths);
        }
        if (depended(request.plan, SmartDirTarget::Ocr) && request.runtime.ocr.enabled
            && request.runtime.ocr.state == QLatin1String("WaitingUpgrade")) {
            OcrIndexClient::instance()->forceUpdateIndex(paths);
        }
        return;
    }

    if (SmartDirIndexAdvisory::isFailure(request.runtime.fileName))
        FileNameIndexClient::instance()->forceUpdateIndex(paths);
    if (depended(request.plan, SmartDirTarget::Content)
        && SmartDirIndexAdvisory::isFailure(request.runtime.content)) {
        TextIndexClient::instance()->forceUpdateIndex(paths);
    }
    if (depended(request.plan, SmartDirTarget::Ocr)
        && SmartDirIndexAdvisory::isFailure(request.runtime.ocr)) {
        OcrIndexClient::instance()->forceUpdateIndex(paths);
    }
}

void SmartDirIndexActions::bypassPause(const Request &request)
{
    QString targetState;
    if (request.hintKey == QLatin1String("P4_BATTERY"))
        targetState = QStringLiteral("WaitingPower");
    else if (request.hintKey == QLatin1String("P4_POWERSAVE"))
        targetState = QStringLiteral("WaitingPowerSave");
    else if (request.hintKey == QLatin1String("P4_IDLE"))
        targetState = QStringLiteral("WaitingIdle");
    if (targetState.isEmpty())
        return;

    const QStringList paths = Global::defaultIndexedDirectory();
    if (depended(request.plan, SmartDirTarget::Content) && request.runtime.content.enabled
        && request.runtime.content.state == targetState) {
        TextIndexClient::instance()->updateIndexBypassEnv(paths);
    }
    if (depended(request.plan, SmartDirTarget::Ocr) && request.runtime.ocr.enabled
        && request.runtime.ocr.state == targetState) {
        OcrIndexClient::instance()->updateIndexBypassEnv(paths);
    }
}

void SmartDirIndexActions::openSettings(quint64 winId)
{
    dpfSignalDispatcher->publish(GlobalEventType::kShowSettingDialog, winId,
                                 QString::fromLatin1(IndexClientConfig::kSearchSettingGroup));
}

void SmartDirIndexActions::refreshNow(const QUrl &url)
{
    if (!url.isValid())
        return;
    dpfSlotChannel->push(QStringLiteral("dfmplugin_workspace"),
                         QStringLiteral("slot_RefreshDir"), QList<QUrl> { url });
}
