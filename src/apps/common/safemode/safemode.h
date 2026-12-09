// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DDE_FILE_MANAGER_SAFEMODE_H
#define DDE_FILE_MANAGER_SAFEMODE_H

#include <QStringList>

// 插件崩溃自动拉黑：崩溃归因到具体插件，累计达到阈值后仅禁用该插件。
// 全部功能代码集中在 src/apps/common/safemode/ 下。
namespace safemode {

// 注册 crash hook 到 framework signal handler。必须在 installStackTraceHandler() 之后调用。
void installCrashCounter();

// 加载崩溃黑名单并设置插件过滤（必须在 LifeCycle::initialize 之前调用）。
// 返回 true 表示有插件被拉黑。
bool applyCrashBlacklist();

}   // namespace safemode

#endif   // DDE_FILE_MANAGER_SAFEMODE_H
