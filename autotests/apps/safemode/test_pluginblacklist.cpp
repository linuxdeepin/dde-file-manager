// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// test_pluginblacklist.cpp - 插件崩溃拉黑单元测试
// 直接重编译 src/apps/common/safemode 下的实现进测试二进制，通过 stub_ext
// 隔离 DConfig 与 session bus，验证：
//   - 插件名归一化
//   - 崩溃次数阈值判定（<3 不拉黑、>=3 拉黑）
//   - 内置插件永不拉黑
//   - .so 哈希变化后自动恢复 / 哈希不变保持拉黑
//   - 无法定位 .so 时 fail-safe 保持拉黑
//   - markForRetry / retryState 语义
//   - safemode 入口的 hook 与过滤器注册

#include <gtest/gtest.h>
#include "stubext.h"

#include "pluginblacklist.h"
#include "safemode.h"

#include <dfm-base/base/configs/dconfig/dconfigmanager.h>
#include <dfm-framework/backtrace/backtrace.h>
#include <dfm-framework/lifecycle/lifecycle.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <csignal>

DFMBASE_USE_NAMESPACE
using namespace GlobalDConfDefines::ConfigPath;
DPF_USE_NAMESPACE

namespace {

constexpr char kDConfKey[] { "plugin.crash.blacklist" };

QByteArray fileHash(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f))
        return {};
    return hash.result().toHex();
}

void writeFile(const QString &path, const QByteArray &content)
{
    QFile f(path);
    ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(content);
    f.close();
}

}   // namespace

class SafemodeTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        stub.clear();

        cacheDir = std::make_unique<QTemporaryDir>();
        ASSERT_TRUE(cacheDir->isValid());
        oldCache = qgetenv("XDG_CACHE_HOME");
        qputenv("XDG_CACHE_HOME", cacheDir->path().toUtf8());

        QDir(extensionsDir()).removeRecursively();
        QDir().mkpath(extensionsDir());

        qApp->setProperty("dfm_crash_blacklist", QStringList {});

        // DConfig: keep everything in memory.
        persisted.clear();
        using AddConfigFunc = bool (DConfigManager::*)(const QString &, QString *);
        stub.set_lamda(static_cast<AddConfigFunc>(&DConfigManager::addConfig),
                       [](DConfigManager *, const QString &, QString *) -> bool { return true; });

        using ValueFunc = QVariant (DConfigManager::*)(const QString &, const QString &, const QVariant &) const;
        stub.set_lamda(static_cast<ValueFunc>(&DConfigManager::value),
                       [this](DConfigManager *, const QString &, const QString &key, const QVariant &) -> QVariant {
                           Q_UNUSED(key)
                           return QVariant(persisted);
                       });

        using SetValueFunc = void (DConfigManager::*)(const QString &, const QString &, const QVariant &);
        stub.set_lamda(static_cast<SetValueFunc>(&DConfigManager::setValue),
                       [this](DConfigManager *, const QString &, const QString &key, const QVariant &value) {
                           Q_UNUSED(key)
                           persisted = value.toStringList();
                       });

        // No notification daemon in unit tests.
        using RegisteredFunc = QDBusReply<bool> (QDBusConnectionInterface::*)(const QString &) const;
        stub.set_lamda(static_cast<RegisteredFunc>(&QDBusConnectionInterface::isServiceRegistered),
                       [](QDBusConnectionInterface *, const QString &) -> QDBusReply<bool> {
                           return QDBusReply<bool>();
                       });
    }

    void TearDown() override
    {
        stub.clear();
        if (oldCache.isEmpty())
            qunsetenv("XDG_CACHE_HOME");
        else
            qputenv("XDG_CACHE_HOME", oldCache);
        QDir(extensionsDir()).removeRecursively();
        cacheDir.reset();
    }

    static QString extensionsDir()
    {
        return QString::fromUtf8(UT_EXTENSIONS_PATH);
    }

    QString logPath() const
    {
        return cacheDir->path() + "/deepin/dde-file-manager/plugin-crash.log";
    }

    void writeCrashLog(const QStringList &pluginNames, const QString &soPath,
                       qint64 timestamp = QDateTime::currentSecsSinceEpoch())
    {
        QDir().mkpath(QFileInfo(logPath()).absolutePath());
        QFile f(logPath());
        ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        for (const auto &name : pluginNames)
            f.write(QString("%1\t%2\t11\t%3\n").arg(timestamp).arg(name, soPath).toUtf8());
    }

    QString readLog() const
    {
        QFile f(logPath());
        if (!f.open(QIODevice::ReadOnly))
            return {};
        return QString::fromUtf8(f.readAll());
    }

    stub_ext::StubExt stub;
    std::unique_ptr<QTemporaryDir> cacheDir;
    QByteArray oldCache;
    QStringList persisted;
};

// ── normalizeName ──────────────────────────────────────────────────────

TEST_F(SafemodeTest, NormalizeName_StripsPathSoAndLibPrefix)
{
    EXPECT_EQ(PluginBlackList::normalizeName("libfakeplugin.so"), QString("fakeplugin"));
    EXPECT_EQ(PluginBlackList::normalizeName("/tmp/ext-test-plugins/libfakeplugin.so"), QString("fakeplugin"));
    EXPECT_EQ(PluginBlackList::normalizeName("fakeplugin.so"), QString("fakeplugin"));
    EXPECT_EQ(PluginBlackList::normalizeName("fakeplugin"), QString("fakeplugin"));
    // Built-in plugin names must stay intact.
    EXPECT_EQ(PluginBlackList::normalizeName("dfmplugin-core.so"), QString("dfmplugin-core"));
}

// ── threshold / core plugin ────────────────────────────────────────────

TEST_F(SafemodeTest, BelowThreshold_NotBlacklisted)
{
    const QString soPath = extensionsDir() + "/libfakeplugin.so";
    writeFile(soPath, "fake");
    writeCrashLog({ "fakeplugin", "fakeplugin" }, soPath);

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_TRUE(result.isEmpty());
    EXPECT_TRUE(persisted.isEmpty());
    EXPECT_FALSE(PluginBlackList::isBlackListed("fakeplugin"));
}

TEST_F(SafemodeTest, ReachingThreshold_BlacklistedAndPersisted)
{
    const QString soPath = extensionsDir() + "/libfakeplugin.so";
    writeFile(soPath, "fake");
    writeCrashLog({ "fakeplugin", "fakeplugin", "fakeplugin" }, soPath);

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_EQ(result, QStringList { "fakeplugin" });
    ASSERT_EQ(persisted.size(), 1);
    EXPECT_TRUE(persisted.first().startsWith("fakeplugin:"));
    EXPECT_TRUE(persisted.first().endsWith(":disabled"));

    // Same process view: filter must consult the persisted entry.
    EXPECT_TRUE(PluginBlackList::isBlackListed("fakeplugin"));
    EXPECT_TRUE(PluginBlackList::isBlackListed("libfakeplugin.so"));
    EXPECT_EQ(PluginBlackList::retryState("fakeplugin"), PluginBlackList::RetryState::Disabled);
}

TEST_F(SafemodeTest, CorePlugin_NeverBlacklisted)
{
    const QString soPath = extensionsDir() + "/libdfmplugin-core.so";
    writeFile(soPath, "core");
    writeCrashLog({ "dfmplugin-core", "dfmplugin-core", "dfmplugin-core" }, soPath);

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_TRUE(result.isEmpty());
    EXPECT_FALSE(PluginBlackList::isBlackListed("dfmplugin-core"));
}

// ── hash-based recovery ────────────────────────────────────────────────

TEST_F(SafemodeTest, PluginUpdated_AutoRecovered)
{
    const QString soPath = extensionsDir() + "/librecover.so";
    writeFile(soPath, "old-binary");
    const QByteArray oldHash = fileHash(soPath);
    ASSERT_FALSE(oldHash.isEmpty());

    persisted = { QString("recover:%1:disabled").arg(QString::fromLatin1(oldHash)) };
    // Crash records written by the old binary.
    writeCrashLog({ "recover", "recover", "recover" }, soPath, QDateTime::currentSecsSinceEpoch() - 60);

    // Plugin update: same path, different content.
    writeFile(soPath, "new-binary");
    ASSERT_NE(fileHash(soPath), oldHash);

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_TRUE(result.isEmpty());
    EXPECT_TRUE(persisted.isEmpty());
    EXPECT_FALSE(PluginBlackList::isBlackListed("recover"));

    // Records of the old binary must be pruned, otherwise the next startup
    // would count them again and re-blacklist the updated plugin.
    EXPECT_TRUE(readLog().isEmpty());
    EXPECT_TRUE(PluginBlackList::loadAndApplyBlacklist().isEmpty());
}

TEST_F(SafemodeTest, PluginUpdatedBeforeStartup_NotBlacklisted)
{
    const QString soPath = extensionsDir() + "/libpreupdated.so";
    // Crashes were recorded an hour ago; the plugin was installed afterwards.
    writeCrashLog({ "preupdated", "preupdated", "preupdated" }, soPath,
                  QDateTime::currentSecsSinceEpoch() - 3600);
    writeFile(soPath, "new-binary");   // ctime is updated after the crashes

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_TRUE(result.isEmpty());
    EXPECT_TRUE(persisted.isEmpty());
    EXPECT_FALSE(PluginBlackList::isBlackListed("preupdated"));
    // Stale crash records for the old binary are dropped.
    EXPECT_FALSE(readLog().contains("preupdated"));
}

TEST_F(SafemodeTest, UnreadableBinary_StaysBlacklisted)
{
    const QString soPath = extensionsDir() + "/libunreadable.so";
    writeFile(soPath, "binary");
    const QByteArray hash = fileHash(soPath);
    ASSERT_FALSE(hash.isEmpty());
    persisted = { QString("unreadable:%1:disabled").arg(QString::fromLatin1(hash)) };

    // hash read failure must NOT be treated as "plugin updated".
    ASSERT_TRUE(QFile::setPermissions(soPath, QFileDevice::Permissions()));

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_EQ(result, QStringList { "unreadable" });
    EXPECT_EQ(persisted.size(), 1);
    EXPECT_TRUE(PluginBlackList::isBlackListed("unreadable"));
}

TEST_F(SafemodeTest, SameHash_StaysBlacklisted)
{
    const QString soPath = extensionsDir() + "/libstays.so";
    writeFile(soPath, "same-binary");
    const QByteArray hash = fileHash(soPath);
    ASSERT_FALSE(hash.isEmpty());

    persisted = { QString("stays:%1:disabled").arg(QString::fromLatin1(hash)) };

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_EQ(result, QStringList { "stays" });
    EXPECT_EQ(persisted.size(), 1);
    EXPECT_TRUE(persisted.first().startsWith("stays:"));
}

TEST_F(SafemodeTest, UnresolvablePlugin_FailsSafeKeepsBlacklist)
{
    // No .so under EXTENSIONS_PATH: resolvePluginPath() returns empty.
    persisted = { "ghost:abcdef:disabled" };

    QStringList result = PluginBlackList::loadAndApplyBlacklist();
    EXPECT_EQ(result, QStringList { "ghost" });
    EXPECT_EQ(persisted, QStringList { "ghost:abcdef:disabled" });
}

// ── retry ──────────────────────────────────────────────────────────────

TEST_F(SafemodeTest, RetryFailedState_IsReported)
{
    persisted = { "fakeplugin:abcdef:retry_failed" };
    EXPECT_TRUE(PluginBlackList::isBlackListed("fakeplugin"));
    EXPECT_EQ(PluginBlackList::retryState("fakeplugin"), PluginBlackList::RetryState::RetryFailed);
}

TEST_F(SafemodeTest, MarkForRetry_RemovesEntryAndCrashRecords)
{
    const QString fakeSo = extensionsDir() + "/libfakeplugin.so";
    const QString otherSo = extensionsDir() + "/libotherplugin.so";
    writeFile(fakeSo, "fake");
    writeFile(otherSo, "other");

    QDir().mkpath(QFileInfo(logPath()).absolutePath());
    QFile f(logPath());
    ASSERT_TRUE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(QString("1700000000\tfakeplugin\t11\t%1\n").arg(fakeSo).toUtf8());
    f.write(QString("1700000001\totherplugin\t11\t%1\n").arg(otherSo).toUtf8());
    f.close();

    persisted = { "fakeplugin:abcdef:disabled" };

    PluginBlackList::markForRetry("fakeplugin");

    EXPECT_TRUE(persisted.isEmpty());
    EXPECT_FALSE(PluginBlackList::isBlackListed("fakeplugin"));
    // Only the retried plugin's crash records are pruned.
    EXPECT_FALSE(readLog().contains("1700000000\tfakeplugin"));
    EXPECT_TRUE(readLog().contains("1700000001\totherplugin"));
}

// ── safemode entrypoints ───────────────────────────────────────────────

TEST_F(SafemodeTest, InstallCrashCounter_WiresHookToRecorder)
{
    backtrace::CrashHook captured = nullptr;
    stub.set_lamda(&backtrace::setCrashHook,
                   [&captured](backtrace::CrashHook hook) { captured = hook; });

    int recordedSig = -1;
    stub.set_lamda(&PluginBlackList::writePluginCrashRecord,
                   [&recordedSig](int sig) {
                       recordedSig = sig;
                       return true;
                   });

    safemode::installCrashCounter();

    ASSERT_NE(captured, nullptr);
    captured(SIGSEGV);
    EXPECT_EQ(recordedSig, SIGSEGV);
}

TEST_F(SafemodeTest, ApplyCrashBlacklist_NoBlacklist_RegistersNoFilter)
{
    bool filterRegistered = false;
    stub.set_lamda(&PluginBlackList::loadAndApplyBlacklist, []() { return QStringList {}; });
    stub.set_lamda(&LifeCycle::setBlackListFilter,
                   [&filterRegistered](std::function<bool(const QString &)>) { filterRegistered = true; });

    EXPECT_FALSE(safemode::applyCrashBlacklist());
    EXPECT_FALSE(filterRegistered);
    EXPECT_TRUE(qApp->property("dfm_crash_blacklist").toStringList().isEmpty());
}

TEST_F(SafemodeTest, ApplyCrashBlacklist_WithBlacklist_RegistersFilterAndProperty)
{
    bool filterRegistered = false;
    std::function<bool(const QString &)> installedFilter;
    stub.set_lamda(&PluginBlackList::loadAndApplyBlacklist, []() { return QStringList { "fakeplugin" }; });
    stub.set_lamda(&PluginBlackList::isBlackListed,
                   [](const QString &name) { return name == "fakeplugin"; });
    stub.set_lamda(&LifeCycle::setBlackListFilter,
                   [&filterRegistered, &installedFilter](std::function<bool(const QString &)> filter) {
                       filterRegistered = true;
                       installedFilter = filter;
                   });

    EXPECT_TRUE(safemode::applyCrashBlacklist());
    EXPECT_TRUE(filterRegistered);
    EXPECT_EQ(qApp->property("dfm_crash_blacklist").toStringList(), QStringList { "fakeplugin" });

    ASSERT_TRUE(installedFilter != nullptr);
    EXPECT_TRUE(installedFilter("fakeplugin"));
    EXPECT_FALSE(installedFilter("otherplugin"));
}
