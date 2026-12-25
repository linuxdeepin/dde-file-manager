// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "private/framelogmanager_p.h"

#include <DLog>

Q_LOGGING_CATEGORY(logDPF, "org.deepin.dde.filemanager.lib.framework")

DCORE_USE_NAMESPACE
DPF_USE_NAMESPACE

FrameLogManagerPrivate::FrameLogManagerPrivate(FrameLogManager *qq)
    : q(qq)
{
}

/*!
 * \class The FrameLogManager class
 * re-wrap the log function of dtk, add filter function
 */

FrameLogManager *FrameLogManager::instance()
{
    static FrameLogManager ins;
    return &ins;
}

void FrameLogManager::applySuggestedLogSettings()
{
    // DtkCore's DLogManager installs its own org.deepin.dtk.preference rules
    // during construction (DLogManagerPrivate::initLoggingRules()) and watches
    // later rule changes, which would overwrite the rules installed by
    // LoggerRules (DConfig log_rules). initLoggingRules() checks
    // DTK_DISABLED_LOGGING_RULES synchronously while DLogManager is being
    // constructed and skips its rule setup when the flag is set, so set it
    // around the appender registration calls and restore it afterwards so
    // child processes are unaffected.
    const bool hadDisableRuleFlag = qEnvironmentVariableIsSet("DTK_DISABLED_LOGGING_RULES");
    const QByteArray oldDisableRuleFlag = qgetenv("DTK_DISABLED_LOGGING_RULES");
    qputenv("DTK_DISABLED_LOGGING_RULES", "1");

// DtkCore 5.6.8版本，支持journal方式日志存储，
#if (DTK_VERSION >= DTK_VERSION_CHECK(5, 6, 8, 0))
    DLogManager::registerJournalAppender();   // 开启journal日志存储
#    ifdef QT_DEBUG
    DLogManager::registerConsoleAppender();   // Release下，标准输出需要禁止，否则会导致一系列问题
#    endif
// 为保证兼容性，在该版本以下，采用原有log文件日志输出方式保存日志
#else
    DLogManager::registerConsoleAppender();
#endif

    if (hadDisableRuleFlag)
        qputenv("DTK_DISABLED_LOGGING_RULES", oldDisableRuleFlag);
    else
        qunsetenv("DTK_DISABLED_LOGGING_RULES");
}

Dtk::Core::Logger *FrameLogManager::globalDtkLogger()
{
    return DTK_CORE_NAMESPACE::Logger::globalInstance();
}

FrameLogManager::FrameLogManager(QObject *parent)
    : QObject(parent),
      d(new FrameLogManagerPrivate(this))
{
}

FrameLogManager::~FrameLogManager()
{
}
