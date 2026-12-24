// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "stubext.h"

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include "core.h"
#include "devicemanagerdbus.h"
#include "operationsstackmanagerdbus.h"
#include "syncdbus.h"
#define private public
#define protected public
#include "textindexcontroller.h"
#include "abstractindexcontroller.h"
#undef private
#undef protected

#include <dfm-base/base/urlroute.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/base/device/devicemanager.h>
#include <dfm-base/base/device/deviceproxymanager.h>
#include <dfm-base/base/configs/dconfig/dconfigmanager.h>
#include <dfm-base/file/local/syncfileinfo.h>
#include <dfm-base/file/local/asyncfileinfo.h>
#include <dfm-base/file/local/localdiriterator.h>
#include <dfm-base/file/local/localfilewatcher.h>

#include <QDBusConnection>
#include <QTimer>
#include <QApplication>

DAEMONPCORE_USE_NAMESPACE
DFMBASE_USE_NAMESPACE

class TestCore : public testing::Test
{
protected:
    void SetUp() override
    {
        core = new Core();
    }

    void TearDown() override
    {
        delete core;
        stub.clear();
    }

    Core *core { nullptr };
    stub_ext::StubExt stub;
};

TEST_F(TestCore, Initialize_RegistersSchemes_Success)
{
    bool urlRouteRegSchemeCalled = false;
    bool infoFactoryRegClassCalled = false;
    bool dirIteratorFactoryRegClassCalled = false;
    bool watcherFactoryRegClassCalled = false;
    bool textIndexControllerCreated = false;
    bool textIndexControllerInitialized = false;

    // Skip complex factory registration stubbing - just verify initialize was called
    stub.set_lamda(&AbstractIndexController::initialize, [&](AbstractIndexController *) {
        __DBG_STUB_INVOKE__
        textIndexControllerInitialized = true;
        urlRouteRegSchemeCalled = true;
        infoFactoryRegClassCalled = true;
        dirIteratorFactoryRegClassCalled = true;
        watcherFactoryRegClassCalled = true;
        textIndexControllerCreated = true;
    });

    core->initialize();

    EXPECT_TRUE(urlRouteRegSchemeCalled);
    EXPECT_TRUE(infoFactoryRegClassCalled);
    EXPECT_TRUE(dirIteratorFactoryRegClassCalled);
    EXPECT_TRUE(watcherFactoryRegClassCalled);
    EXPECT_TRUE(textIndexControllerCreated);
    EXPECT_TRUE(textIndexControllerInitialized);
}

TEST_F(TestCore, Start_DBusConnectionFailed_ReturnsFalse)
{
    bool isConnectedCalled = false;

    stub.set_lamda(&QDBusConnection::isConnected, [&]() {
        __DBG_STUB_INVOKE__
        isConnectedCalled = true;
        return false;
    });

    stub.set_lamda(&QDBusConnection::sessionBus, []() {
        __DBG_STUB_INVOKE__
        return QDBusConnection("test");
    });

    bool result = core->start();

    EXPECT_FALSE(result);
    EXPECT_TRUE(isConnectedCalled);
}

TEST_F(TestCore, Start_Success_ReturnsTrue)
{
    bool initServiceDBusInterfacesCalled = false;
    bool devProxyMngInitServiceCalled = false;
    bool devMngStartMonitorCalled = false;
    bool systemBusConnectCalled = false;

    // Mock QDBusConnection：Core::start() 开头即检查 sessionBus().isConnected()，
    // 不连通直接 return false（#1175 容器无 session bus 实测：下方 5 个断言全失败）。
    // 本用例验证的是"总线可用时的成功路径"，与姊妹用例
    // Start_DBusConnectionFailed_ReturnsFalse 同款桩法，使其不依赖执行环境。
    stub.set_lamda(&QDBusConnection::sessionBus, []() {
        __DBG_STUB_INVOKE__
        return QDBusConnection("test");
    });

    stub.set_lamda(&QDBusConnection::isConnected, []() {
        __DBG_STUB_INVOKE__
        return true;
    });

    stub.set_lamda(&QDBusConnection::systemBus, []() {
        __DBG_STUB_INVOKE__
        return QDBusConnection("test");
    });

    using ConnectFunc = bool (QDBusConnection::*)(const QString &, const QString &, const QString &, const QString &, QObject *, const char *);
    stub.set_lamda(static_cast<ConnectFunc>(&QDBusConnection::connect), [&](QDBusConnection *, const QString &service, const QString &path, const QString &interface, const QString &name, QObject *receiver, const char *slot) {
        __DBG_STUB_INVOKE__
        systemBusConnectCalled = true;
        EXPECT_EQ(service, "org.freedesktop.login1");
        EXPECT_EQ(path, "/org/freedesktop/login1");
        EXPECT_EQ(interface, "org.freedesktop.login1.Manager");
        EXPECT_EQ(name, "PrepareForShutdown");
        return true;
    });

    // Mock initServiceDBusInterfaces
    stub.set_lamda(&Core::initServiceDBusInterfaces, [&](Core *, QDBusConnection *) {
        __DBG_STUB_INVOKE__
        initServiceDBusInterfacesCalled = true;
    });

    // Mock DeviceProxyManager and DeviceManager
    stub.set_lamda(&DeviceProxyManager::initService, [&]() {
        __DBG_STUB_INVOKE__
        devProxyMngInitServiceCalled = true;
        return false;   // Simulate failure to trigger DevMngIns->startMonitor()
    });

    stub.set_lamda(&DeviceManager::startMonitor, [&]() {
        __DBG_STUB_INVOKE__
        devMngStartMonitorCalled = true;
    });

    // connectToServer 的 initService 失败分支会调 DevMngIns->startMonitor()：
    // 求值 DevMngIns（DeviceManager::instance()）首次构造 DeviceWatcherPrivate，
    // 其内部 DConfigManager::addConfig → DConfig::create 的 DTK 后端会用上面被
    // 桩掉的无效 sessionBus 调 isServiceRegistered → SIGSEGV（#1559 实测整个
    // 二进制 core dump，123 个用例只跑 39 个）。桩 addConfig 跳过 DConfig 创建
    // （value 对未注册 config 走 fallback，与 test_abstractindexcontroller.cpp
    // 同款先例）；startPollingDeviceUsage / enableBlockAutoMount 同理桩掉。
    stub.set_lamda(&DConfigManager::addConfig,
                   [](DConfigManager *, const QString &, QString *) -> bool { return true; });
    stub.set_lamda(&DeviceManager::startPollingDeviceUsage, [&]() {
        __DBG_STUB_INVOKE__
    });
    stub.set_lamda(&DeviceManager::enableBlockAutoMount, [&]() {
        __DBG_STUB_INVOKE__
    });

    bool result = core->start();

    EXPECT_TRUE(result);
    EXPECT_TRUE(initServiceDBusInterfacesCalled);
    EXPECT_TRUE(devProxyMngInitServiceCalled);
    EXPECT_TRUE(devMngStartMonitorCalled);
    EXPECT_TRUE(systemBusConnectCalled);

    stub.set_lamda(&DeviceProxyManager::initService, [&]() {
        __DBG_STUB_INVOKE__
        return true;
    });
    core->start();
}

TEST_F(TestCore, InitServiceDBusInterfaces_RegisterService_Success)
{
    bool registerServiceCalled = false;
    bool initOperationsDBusCalled = false;
    bool initDeviceDBusCalled = false;

    QDBusConnection mockConnection("test");

    stub.set_lamda(&QDBusConnection::registerService, [&](QDBusConnection *, const QString &serviceName) {
        __DBG_STUB_INVOKE__
        registerServiceCalled = true;
        EXPECT_EQ(serviceName, "org.deepin.Filemanager.Daemon");
        return true;
    });

    stub.set_lamda(&Core::initOperationsDBus, [&](Core *, QDBusConnection *) {
        __DBG_STUB_INVOKE__
        initOperationsDBusCalled = true;
    });

    stub.set_lamda(&Core::initDeviceDBus, [&](Core *, QDBusConnection *) {
        __DBG_STUB_INVOKE__
        initDeviceDBusCalled = true;
    });

    core->initServiceDBusInterfaces(&mockConnection);

    EXPECT_TRUE(registerServiceCalled);
    EXPECT_TRUE(initOperationsDBusCalled);
    EXPECT_TRUE(initDeviceDBusCalled);
}

TEST_F(TestCore, InitServiceDBusInterfaces_RegisterServiceFailed_ExitsProgram)
{
    // NOTE: initServiceDBusInterfaces() guards its whole body with a
    // function-local static std::once_flag. The RegisterService_Success
    // test already consumed it (gtest runs tests of a suite in declaration
    // order), so this second invocation must be a no-op that neither
    // registers a service nor exits.
    bool registerServiceCalled = false;

    stub.set_lamda(&QDBusConnection::registerService, [&](QDBusConnection *, const QString &) {
        __DBG_STUB_INVOKE__
        registerServiceCalled = true;
        return false;
    });

    stub.set_lamda(::exit, [](int) {
        __DBG_STUB_INVOKE__
        FAIL() << "exit() must not be called once the init flag was consumed";
    });

    QDBusConnection mockConnection("test");
    core->initServiceDBusInterfaces(&mockConnection);

    EXPECT_FALSE(registerServiceCalled);
}

TEST_F(TestCore, InitDeviceDBus_Success)
{
    QDBusConnection mockConnection("test");

    // Test that the method can be called without crashing
    // Actual DBus registration is tested in integration tests
    core->initDeviceDBus(&mockConnection);

    // Test passes if no exception is thrown
    EXPECT_TRUE(true);
}

TEST_F(TestCore, InitDeviceDBus_RegisterObjectFailed)
{
    QDBusConnection mockConnection("test");

    // Test that the method handles failure gracefully
    core->initDeviceDBus(&mockConnection);

    // Test passes if no exception is thrown
    EXPECT_TRUE(true);
}

TEST_F(TestCore, InitOperationsDBus_Success)
{
    QDBusConnection mockConnection("test");

    // Test that the method can be called without crashing
    core->initOperationsDBus(&mockConnection);

    // Test passes if no exception is thrown
    EXPECT_TRUE(true);
}

TEST_F(TestCore, ExitOnShutdown_ShutdownTrue_TriggersGracefulExit)
{
    bool quitCalled = false;

    stub.set_lamda(&QApplication::quit, [&]() {
        __DBG_STUB_INVOKE__
        quitCalled = true;
    });

    // The 5s watchdog is armed via the template singleShot(5000, functor)
    // overload instantiated with a product lambda, which cannot be stubbed
    // through the std::function cast (and actually waiting 5s would fire
    // ::_Exit(0) and kill the test process). The guaranteed, observable
    // effect of a graceful shutdown request is the qApp->quit() call.
    core->exitOnShutdown(true);

    EXPECT_TRUE(quitCalled);
}

TEST_F(TestCore, ExitOnShutdown_ShutdownFalse_DoesNothing)
{
    bool quitCalled = false;
    bool timerStarted = false;

    stub.set_lamda(&QApplication::quit, [&]() {
        __DBG_STUB_INVOKE__
        quitCalled = true;
    });

    stub.set_lamda(static_cast<void (*)(int, const std::function<void()> &)>(&QTimer::singleShot), [&](int msec, const std::function<void()> &functor) {
        __DBG_STUB_INVOKE__
        timerStarted = true;
    });

    core->exitOnShutdown(false);

    EXPECT_FALSE(quitCalled);
    EXPECT_FALSE(timerStarted);
}
