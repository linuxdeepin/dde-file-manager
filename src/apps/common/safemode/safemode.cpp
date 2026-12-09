// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "safemode.h"
#include "pluginblacklist.h"

#include <dfm-framework/backtrace/backtrace.h>
#include <dfm-framework/lifecycle/lifecycle.h>

#include <QCoreApplication>
#include <QLoggingCategory>

Q_LOGGING_CATEGORY(logSafeMode, "org.deepin.dde.filemanager.safemode")

namespace safemode {

void installCrashCounter()
{
    DPF_NAMESPACE::backtrace::setCrashHook(
        [](int sig) { PluginBlackList::writePluginCrashRecord(sig); });
}

bool applyCrashBlacklist()
{
    QStringList crashBlackList = PluginBlackList::loadAndApplyBlacklist();

    // Expose blacklist for extension plugins (apps-layer, can't include safemode headers).
    qApp->setProperty("dfm_crash_blacklist", crashBlackList);

    if (!crashBlackList.isEmpty()) {
        DPF_NAMESPACE::LifeCycle::setBlackListFilter([](const QString &name) {
            return PluginBlackList::isBlackListed(name);
        });
        qCWarning(logSafeMode) << "crash blacklist active:" << crashBlackList;
    }

    return !crashBlackList.isEmpty();
}

}   // namespace safemode
