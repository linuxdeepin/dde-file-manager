// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SAFEMODE_PLUGINBLACKLIST_H
#define SAFEMODE_PLUGINBLACKLIST_H

#include <QString>
#include <QStringList>

// 插件崩溃自动拉黑：插件级精准防护。
// 所有功能代码集中在 src/apps/common/safemode/ 下，避免散落到 dfm-base /
// dfm-framework。
namespace PluginBlackList {

// 归一化插件标识（.so 路径、文件名、Qt 元数据 Name 字段统一为一种形式）。
// 规则：取 basename → 去 .so 后缀 → 去 lib 前缀。
// signal-safe 版 pluginSoToBaseName（pluginblacklist.cpp 匿名命名空间）执行
// 相同逻辑，二者必须同步维护。
QString normalizeName(const QString &name);

// signal-safe：在 signal handler 中用 dladdr 栈帧扫描归因崩溃到具体插件，
// 写入 plugin-crash.log。init/start 阶段崩溃时 .so 已映射，dladdr 能可靠定位。
// 归因成功返回 true；归因失败返回 false。
// 日志格式：timestamp \t pluginName \t signal \t soPath
bool writePluginCrashRecord(int sig);

// 拉黑重试状态。
enum class RetryState {
    Disabled,      // 累计崩溃 >=3 次后拉黑，可重试
    RetryFailed,   // 重试后仍崩溃，不再重试
};

// 非核心插件累计崩溃达到此阈值才拉黑。低于阈值的崩溃计数会持久化、跨重启累积。
inline constexpr int kCrashThreshold { 3 };

// 启动时（普通上下文，Qt 可用）同步执行：
// 1. 读 plugin-crash.log，按插件名统计崩溃次数
// 2. 达到阈值的非核心插件加入黑名单；核心插件仅记日志永不拉黑
// 3. 检查 .so 文件哈希，插件更新后自动恢复
// 4. 持久化到 DConfig（格式 pluginName:fileHash:state）
// 5. 对新拉黑的插件弹一次通知
// 返回当前被拉黑的非核心插件名列表。
QStringList loadAndApplyBlacklist();

// 查询插件是否在崩溃黑名单中。
bool isBlackListed(const QString &pluginName);

// 查询拉黑插件的重试状态。
RetryState retryState(const QString &pluginName);

// 标记插件重试：从黑名单移除，下次启动尝试加载。若再次崩溃则重新拉黑。
void markForRetry(const QString &pluginName);

}   // namespace PluginBlackList

#endif   // SAFEMODE_PLUGINBLACKLIST_H
