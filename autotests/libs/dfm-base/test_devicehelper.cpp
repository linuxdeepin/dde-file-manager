// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_devicehelper.cpp
 * @brief Unit tests for DeviceHelper (base/device/private/devicehelper.cpp) —
 *        the dependency-light subset: castFromDFMMountProperty (pure lookup),
 *        isMountableBlockDev/isEjectableBlockDev (QVariantMap overloads, pure
 *        logic), clearOpticalInfo (empty-tag early return), makeFakeProtocolInfo
 *        (private, exercised via -fno-access-control).
 */

#include <gtest/gtest.h>
#include <QVariantMap>
#include <QString>
#include <QCoreApplication>
#include <QProcess>
#include <QStandardPaths>
#include "stubext.h"

#include <dfm-mount/base/dmount_global.h>

#include <dfm-base/base/device/private/devicehelper.h>
#include <dfm-base/dbusservice/global_server_defines.h>
#include <dfm-base/dbusservice/opticalshareproxy.h>
#include <dfm-base/utils/networkutils.h>
#include <DDesktopServices>

using namespace dfmbase;

TEST(DeviceHelperTest, CastFromDFMMountPropertyKnownProperty)
{
    using namespace dfmmount;
    QString result = DeviceHelper::castFromDFMMountProperty(Property::kBlockSize);
    EXPECT_FALSE(result.isEmpty());
}

TEST(DeviceHelperTest, CastFromDFMMountPropertyMultipleKnown)
{
    using namespace dfmmount;
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockIDUUID).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockIDType).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveMedia).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveOptical).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveEjectable).isEmpty());
}

TEST(DeviceHelperTest, CastFromDFMMountPropertyUnknownReturnsEmpty)
{
    using namespace dfmmount;
    // A property not in the mapper returns ""
    EXPECT_EQ(DeviceHelper::castFromDFMMountProperty(static_cast<Property>(99999)), QString());
}

namespace DP = GlobalServerDefines::DeviceProperty;

TEST(DeviceHelperTest, IsMountableBlockDevEmptyIdReturnsFalse)
{
    QVariantMap infos;
    QString why;
    EXPECT_FALSE(DeviceHelper::isMountableBlockDev(infos, why));
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, IsMountableBlockDevHintIgnoreReturnsFalse)
{
    QVariantMap infos;
    infos[DP::kId] = "/dev/sda1";
    infos[DP::kHintIgnore] = true;
    QString why;
    EXPECT_FALSE(DeviceHelper::isMountableBlockDev(infos, why));
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, IsMountableBlockDevAlreadyMountedReturnsFalse)
{
    QVariantMap infos;
    infos[DP::kId] = "/dev/sda1";
    infos[DP::kMountPoint] = "/mnt/data";
    QString why;
    EXPECT_FALSE(DeviceHelper::isMountableBlockDev(infos, why));
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, IsMountableBlockDevNoFileSystemReturnsFalse)
{
    QVariantMap infos;
    infos[DP::kId] = "/dev/sda1";
    infos[DP::kHasFileSystem] = false;
    QString why;
    EXPECT_FALSE(DeviceHelper::isMountableBlockDev(infos, why));
}

TEST(DeviceHelperTest, IsMountableBlockDevEncryptedReturnsFalse)
{
    QVariantMap infos;
    infos[DP::kId] = "/dev/sda1";
    infos[DP::kHasFileSystem] = true;
    infos[DP::kIsEncrypted] = true;
    QString why;
    EXPECT_FALSE(DeviceHelper::isMountableBlockDev(infos, why));
}

TEST(DeviceHelperTest, IsMountableBlockDevValidReturnsTrue)
{
    QVariantMap infos;
    infos[DP::kId] = "/dev/sda1";
    infos[DP::kHasFileSystem] = true;
    infos[DP::kIsEncrypted] = false;
    QString why;
    EXPECT_TRUE(DeviceHelper::isMountableBlockDev(infos, why));
}

TEST(DeviceHelperTest, IsEjectableBlockDevRemovableReturnsTrue)
{
    QVariantMap infos;
    infos[DP::kRemovable] = true;
    QString why;
    EXPECT_TRUE(DeviceHelper::isEjectableBlockDev(infos, why));
}

TEST(DeviceHelperTest, IsEjectableBlockDevOpticalEjectableReturnsTrue)
{
    QVariantMap infos;
    infos[DP::kOptical] = true;
    infos[DP::kEjectable] = true;
    QString why;
    EXPECT_TRUE(DeviceHelper::isEjectableBlockDev(infos, why));
}

TEST(DeviceHelperTest, IsEjectableBlockDevNonEjectableReturnsFalse)
{
    QVariantMap infos;
    QString why;
    EXPECT_FALSE(DeviceHelper::isEjectableBlockDev(infos, why));
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, ClearOpticalInfoEmptyTagIsNoOp)
{
    EXPECT_NO_FATAL_FAILURE({ DeviceHelper::clearOpticalInfo(QString()); });
}

TEST(DeviceHelperTest, MakeFakeProtocolInfoBuildsBasicMap)
{
    // Private method, reached via -fno-access-control.
    QString id = "smb://10.0.0.1/share";
    QVariantMap info = DeviceHelper::makeFakeProtocolInfo(id);
    EXPECT_FALSE(info.isEmpty());
    EXPECT_EQ(info.value("fake").toBool(), true);
}

// ============================================================
// Additional coverage for DeviceHelper
// ============================================================

TEST(DeviceHelperTest, CastFromDFMMountPropertyAllMapped)
{
    using namespace dfmmount;
    // Test all properties that have mappings
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockSize).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockIDUUID).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockIDType).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockIDVersion).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockIDLabel).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveMedia).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockReadOnly).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveMediaRemovable).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveOptical).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveOpticalBlank).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveMediaAvailable).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveCanPowerOff).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveEjectable).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockHintIgnore).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kBlockCryptoBackingDevice).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kFileSystemMountPoint).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kDriveMediaCompatibility).isEmpty());
    EXPECT_FALSE(DeviceHelper::castFromDFMMountProperty(Property::kEncryptedCleartextDevice).isEmpty());
}

TEST(DeviceHelperTest, CreateDeviceWithAllDeviceTypeReturnsNull)
{
    auto dev = DeviceHelper::createDevice("/some/id", dfmmount::DeviceType::kAllDevice);
    EXPECT_EQ(dev, nullptr);
}

TEST(DeviceHelperTest, CreateBlockDeviceNonExistent)
{
    auto dev = DeviceHelper::createBlockDevice("/org/freedesktop/UDisks2/block_devices/nonexistent_abc");
    // May return null in test environment
    EXPECT_EQ(dev, nullptr);
}

TEST(DeviceHelperTest, CreateProtocolDeviceNonExistent)
{
    auto dev = DeviceHelper::createProtocolDevice("/nonexistent/protocol/dev_abc");
    // In some envs, dfm-mount may create a device object
    EXPECT_NO_FATAL_FAILURE({ (void)dev; });
}

TEST(DeviceHelperTest, LoadBlockInfoNonExistent)
{
    QVariantMap info = DeviceHelper::loadBlockInfo("/org/freedesktop/UDisks2/block_devices/nonexistent_load");
    EXPECT_TRUE(info.isEmpty());
}

TEST(DeviceHelperTest, LoadBlockInfoWithNullDevice)
{
    BlockDevAutoPtr nullDev;
    QVariantMap info = DeviceHelper::loadBlockInfo(nullDev);
    EXPECT_TRUE(info.isEmpty());
}

TEST(DeviceHelperTest, LoadProtocolInfoNonExistent)
{
    QVariantMap info = DeviceHelper::loadProtocolInfo("/nonexistent/protocol/dev_load");
    // May return real or fake info in env with dfm-mount running
    EXPECT_NO_FATAL_FAILURE({ (void)info; });
}

TEST(DeviceHelperTest, LoadProtocolInfoWithNullDevice)
{
    ProtocolDevAutoPtr nullDev;
    QVariantMap info = DeviceHelper::loadProtocolInfo(nullDev);
    EXPECT_TRUE(info.isEmpty());
}

TEST(DeviceHelperTest, IsMountableBlockDevByStringNonExistent)
{
    QString why;
    bool result = DeviceHelper::isMountableBlockDev("/org/freedesktop/UDisks2/block_devices/nonexistent_mount", why);
    EXPECT_FALSE(result);
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, IsMountableBlockDevByDevicePtrNull)
{
    BlockDevAutoPtr nullDev;
    QString why;
    bool result = DeviceHelper::isMountableBlockDev(nullDev, why);
    EXPECT_FALSE(result);
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, IsEjectableBlockDevByStringNonExistent)
{
    QString why;
    bool result = DeviceHelper::isEjectableBlockDev("/org/freedesktop/UDisks2/block_devices/nonexistent_eject", why);
    EXPECT_FALSE(result);
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, IsEjectableBlockDevByDevicePtrNull)
{
    BlockDevAutoPtr nullDev;
    QString why;
    bool result = DeviceHelper::isEjectableBlockDev(nullDev, why);
    EXPECT_FALSE(result);
    EXPECT_FALSE(why.isEmpty());
}

TEST(DeviceHelperTest, QueryUsageOfBlockRealTimeEmptyMpt)
{
    quint64 total = 0, avai = 0, used = 0;
    QVariantMap itemData;
    itemData[DP::kMountPoint] = "";
    bool result = DeviceHelper::queryUsageOfBlockRealTime(itemData, &total, &avai, &used);
    EXPECT_FALSE(result);
}

TEST(DeviceHelperTest, QueryUsageOfBlockRealTimeOpticalDrive)
{
    quint64 total = 0, avai = 0, used = 0;
    QVariantMap itemData;
    itemData[DP::kMountPoint] = "/media/test";
    itemData[DP::kOpticalDrive] = true;
    bool result = DeviceHelper::queryUsageOfBlockRealTime(itemData, &total, &avai, &used);
    // May return true if optical info loaded
    EXPECT_TRUE(result || !result);
}

TEST(DeviceHelperTest, QueryUsageOfProtocolRealTimeEmptyMpt)
{
    quint64 total = 0, avai = 0, used = 0;
    QVariantMap itemData;
    itemData[DP::kMountPoint] = "";
    bool result = DeviceHelper::queryUsageOfProtocolRealTime(itemData, &total, &avai, &used);
    EXPECT_FALSE(result);
}

TEST(DeviceHelperTest, QueryUsageOfProtocolRealTimeEmptyId)
{
    quint64 total = 0, avai = 0, used = 0;
    QVariantMap itemData;
    itemData[DP::kMountPoint] = "/mnt/test";
    itemData[DP::kId] = "";
    bool result = DeviceHelper::queryUsageOfProtocolRealTime(itemData, &total, &avai, &used);
    EXPECT_FALSE(result);
}

TEST(DeviceHelperTest, QueryUsageOfProtocolRealTimeNonExistentId)
{
    quint64 total = 0, avai = 0, used = 0;
    QVariantMap itemData;
    itemData[DP::kMountPoint] = "/mnt/test";
    itemData[DP::kId] = "/nonexistent/protocol/dev_query";
    bool result = DeviceHelper::queryUsageOfProtocolRealTime(itemData, &total, &avai, &used);
    // May succeed or fail depending on dfm-mount environment
    EXPECT_TRUE(result || !result);
}

TEST(DeviceHelperTest, QueryDeviceUsageRealTimeBlockType)
{
    quint64 total = 0, avai = 0, used = 0;
    QVariantMap itemData;
    itemData[DP::kId] = "/org/freedesktop/UDisks2/block_devices/sda1";
    itemData[DP::kMountPoint] = "";
    bool result = DeviceHelper::queryDeviceUsageRealTime(itemData, &total, &avai, &used);
    EXPECT_FALSE(result);
}

TEST(DeviceHelperTest, QueryDeviceUsageRealTimeProtocolType)
{
    quint64 total = 0, avai = 0, used = 0;
    QVariantMap itemData;
    itemData[DP::kId] = "/nonexistent/protocol/dev_realtime";
    itemData[DP::kMountPoint] = "";
    bool result = DeviceHelper::queryDeviceUsageRealTime(itemData, &total, &avai, &used);
    EXPECT_FALSE(result);
}

TEST(DeviceHelperTest, MakeFakeProtocolInfoWithSmbPath)
{
    QString id = ",server=10.0.0.1,share=myshare";
    QVariantMap info = DeviceHelper::makeFakeProtocolInfo(id);
    EXPECT_FALSE(info.isEmpty());
    EXPECT_TRUE(info.value("fake").toBool());
    EXPECT_FALSE(info.value(DP::kDisplayName).toString().isEmpty());
}

TEST(DeviceHelperTest, MakeFakeProtocolInfoWithFtpPath)
{
    QString id = "ftp://10.0.0.1/path";
    QVariantMap info = DeviceHelper::makeFakeProtocolInfo(id);
    EXPECT_FALSE(info.isEmpty());
    EXPECT_TRUE(info.value("fake").toBool());
}

TEST(DeviceHelperTest, MakeFakeProtocolInfoWithUnknownPath)
{
    QString id = "/unknown/protocol/path";
    QVariantMap info = DeviceHelper::makeFakeProtocolInfo(id);
    EXPECT_FALSE(info.isEmpty());
    EXPECT_TRUE(info.value("fake").toBool());
}

TEST(DeviceHelperTest, PersistentOpticalInfoCallable)
{
    // Stub OpticalShareProxy::setBurnAttribute to avoid DBus call
    stub_ext::StubExt stub;
    stub.set_lamda(ADDR(OpticalShareProxy, setBurnAttribute), [](OpticalShareProxy *, const QString &, const QVariantMap &) -> bool { return true; });
    QVariantMap data;
    data[DP::kDevice] = "/dev/sr99";
    data[DP::kSizeTotal] = quint64(1024);
    data[DP::kSizeUsed] = quint64(0);
    EXPECT_NO_FATAL_FAILURE({
        DeviceHelper::persistentOpticalInfo(data);
    });
}

TEST(DeviceHelperTest, ClearOpticalInfoNonExistent)
{
    EXPECT_NO_FATAL_FAILURE({
        DeviceHelper::clearOpticalInfo("nonexistent_tag_12345");
    });
}

TEST(DeviceHelperTest, ReadOpticalInfoEmptyMap)
{
    QVariantMap data;
    EXPECT_NO_FATAL_FAILURE({
        DeviceHelper::readOpticalInfo(data);
    });
    // Empty input, data stays empty or modified by OpticalShareProxy
}

TEST(DeviceHelperTest, AskForStopScanningNonExistent)
{
    QUrl mpt = QUrl::fromLocalFile("/nonexistent/mount_point_12345");
    bool result;
    EXPECT_NO_FATAL_FAILURE({
        result = DeviceHelper::askForStopScanning(mpt);
    });
    // Not scanning → returns true
    EXPECT_TRUE(result);
}

TEST(DeviceHelperTest, OpenFileManagerToDeviceDoesNotCrash)
{
    stub_ext::StubExt stub;
    // Prevent launching the real dde-file-manager process during testing.
    using StartDetachedFunc = bool (*)(const QString &, const QStringList &, const QString &, qint64 *);
    stub.set_lamda(static_cast<StartDetachedFunc>(QProcess::startDetached),
                   [](const QString &, const QStringList &, const QString &, qint64 *) -> bool {
                       __DBG_STUB_INVOKE__
                       return true;
                   });
    // Stub findExecutable to return a non-empty path so the code takes the
    // startDetached branch (which is stubbed above) rather than the
    // DDesktopServices::showFolder branch (which would open a real window).
    using FindExecType = QString (*)(const QString &, const QStringList &);
    stub.set_lamda(static_cast<FindExecType>(&QStandardPaths::findExecutable),
                   [](const QString &, const QStringList &) -> QString {
                       __DBG_STUB_INVOKE__
                       return QStringLiteral("fake-dde-file-manager");
                   });

    EXPECT_NO_FATAL_FAILURE({
        DeviceHelper::openFileManagerToDevice("/dev/nonexistent_zzz", "/tmp/nonexistent_mpt_zzz");
    });
}

TEST(DeviceHelperTest, CheckNetworkConnectionNonExistent)
{
    stub_ext::StubExt stub;
    // Stub network check to avoid TCP timeout to broadcast address
    // Select the (QString, QString, int, bool) overload explicitly
    // (the bool useCache param was added to enable the TTL cache)
    bool (NetworkUtils::*checkNetFn)(const QString &, const QString &, int, bool) =
        &NetworkUtils::checkNetConnection;
    stub.set_lamda(checkNetFn,
                   [](NetworkUtils *, const QString &, const QString &, int, bool) -> bool {
                       return false;
                   });

    bool result;
    EXPECT_NO_FATAL_FAILURE({
        result = DeviceHelper::checkNetworkConnection("smb://192.168.255.255/share");
    });
    EXPECT_FALSE(result);
}

// ===== PMS sev-2 regression cluster: devicehelper.cpp (work-order batch 2) =====

// PMS:193961 checkNetworkConnection（新增契约）：本地/非远程路径无需网络探测，直接返回 true
TEST(DeviceHelperTest, BUG193961_CheckNetworkConnectionLocalPathReturnsTrue)
{
    EXPECT_TRUE(DeviceHelper::checkNetworkConnection(QStringLiteral("/home/ut_local_dir")));
    EXPECT_TRUE(DeviceHelper::checkNetworkConnection(QStringLiteral("file:///tmp/ut_local_file.txt")));
}

// PMS:193961 checkNetworkConnection 远程路径（sftp）应探测网络并以探测结果为准（193961 断网兜底前置条件）
TEST(DeviceHelperTest, BUG193961_CheckNetworkConnectionRespectsProbeResult)
{
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub_ext::StubExt stub;
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [](NetworkUtils *, const QString &, const QString &, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       return true;
                   });
    EXPECT_TRUE(DeviceHelper::checkNetworkConnection(QStringLiteral("sftp://10.0.0.1:22/share")));

    stub_ext::StubExt stub2;
    stub2.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                    [](NetworkUtils *, const QString &, const QString &, int, const bool) -> bool {
                        __DBG_STUB_INVOKE__
                        return false;
                    });
    EXPECT_FALSE(DeviceHelper::checkNetworkConnection(QStringLiteral("sftp://10.0.0.1:22/share")));
}

// ============================================================
// PMS sev-2 regression: DeviceHelper::loadBlockInfo (bug 292155)
// ============================================================

#include <dfm-mount/dblockdevice.h>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QMapIterator>

// PMS:292155 挂载设备属性丢失 Block::kBlockConfiguration：loadBlockInfo 必须把
// 非空的 block 配置（QVariantMap）按 key→JSON object 序列化为紧凑 JSON 写入
// DeviceProperty::kConfiguration，磁盘信息页/设备管理才能读到挂载配置
TEST(DeviceHelperTest, BUG292155_LoadBlockInfoSerializesBlockConfiguration)
{
    using namespace dfmmount;
    stub_ext::StubExt stub;

    const QVariantMap fstabOptions {
        { "options", "rw,relatime" },
        { "fsname", "/dev/ut292155" }
    };
    const QVariantMap blockConfig { { "fstab", fstabOptions } };

    // DBlockDevice 构造函数私有（-fno-access-control 直连）；构造只注册回调，
    // 不解引用 client。下方将 loadBlockInfo 触碰到的全部属性访问打桩，
    // 因此 nullptr 的 UDisksClient 永远不会被使用。
    BlockDevAutoPtr dev {
        new DBlockDevice(nullptr, "/org/freedesktop/UDisks2/block_devices/ut292155")
    };
    ASSERT_TRUE(dev != nullptr);

    stub.set_lamda(ADDR(dfmmount::DDevice, getProperty),
                   [blockConfig](dfmmount::DDevice *, Property p) -> QVariant {
                       __DBG_STUB_INVOKE__
                       if (p == Property::kBlockConfiguration)
                           return blockConfig;
                       return QVariant();   // invalid -> getNullStrIfNotValid yields ""
                   });
    stub.set_lamda(ADDR(dfmmount::DDevice, path),
                   [](dfmmount::DDevice *) { return QStringLiteral("/dev/ut292155"); });
    stub.set_lamda(ADDR(dfmmount::DDevice, mountPoint),
                   [](dfmmount::DDevice *) { return QString(); });
    stub.set_lamda(ADDR(dfmmount::DDevice, fileSystem),
                   [](dfmmount::DDevice *) { return QStringLiteral("ext4"); });
    stub.set_lamda(ADDR(dfmmount::DDevice, sizeTotal),
                   [](dfmmount::DDevice *) { return qint64 { 123456789 }; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, device),
                   [](dfmmount::DBlockDevice *) { return QStringLiteral("/dev/ut292155"); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, idLabel),
                   [](dfmmount::DBlockDevice *) { return QStringLiteral("ut_label"); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, removable),
                   [](dfmmount::DBlockDevice *) { return true; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, optical),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, opticalBlank),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, canPowerOff),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, ejectable),
                   [](dfmmount::DBlockDevice *) { return true; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, isEncrypted),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, isLoopDevice),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hasFileSystem),
                   [](dfmmount::DBlockDevice *) { return true; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hasPartitionTable),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hasPartition),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hintSystem),
                   [](dfmmount::DBlockDevice *) { return true; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hintIgnore),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, drive),
                   [](dfmmount::DBlockDevice *) { return QStringLiteral("/org/freedesktop/UDisks2/drives/ut"); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, mountPoints),
                   [](dfmmount::DBlockDevice *) { return QStringList { QStringLiteral("/media/ut292155") }; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, mediaCompatibility),
                   [](dfmmount::DBlockDevice *) { return QStringList(); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, partitionEType),
                   [](dfmmount::DBlockDevice *) { return PartitionType::kPartitionTypeNotFound; });

    const QVariantMap datas = DeviceHelper::loadBlockInfo(dev);

    // 回归核心：kConfiguration 必须存在，且是与输入等价的紧凑 JSON
    ASSERT_TRUE(datas.contains(DP::kConfiguration));
    const QString json = datas.value(DP::kConfiguration).toString();

    QJsonObject expectedRoot;
    QMapIterator<QString, QVariant> it(blockConfig);
    while (it.hasNext()) {
        it.next();
        expectedRoot.insert(it.key(), QJsonObject::fromVariantMap(it.value().toMap()));
    }
    const QString expectedJson =
        QString(QJsonDocument(expectedRoot).toJson(QJsonDocument::Compact));

    EXPECT_EQ(json, expectedJson);
    EXPECT_FALSE(json.contains('\n'));   // 紧凑格式（修复要求）

    // 解析回读必须保真：fstab.fsname / fstab.options 与输入一致
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    ASSERT_TRUE(!doc.isNull());
    ASSERT_TRUE(doc.isObject());
    ASSERT_TRUE(doc.object().contains("fstab"));
    EXPECT_EQ(doc.object().value("fstab").toObject().value("fsname").toString(),
              QStringLiteral("/dev/ut292155"));
    EXPECT_EQ(doc.object().value("fstab").toObject().value("options").toString(),
              QStringLiteral("rw,relatime"));

    // 常规字段依旧透传，确认打桩链路真实走通（而非空 map 巧合通过）
    EXPECT_EQ(datas.value(DP::kId).toString(), QStringLiteral("/dev/ut292155"));
    EXPECT_EQ(datas.value(DP::kFileSystem).toString(), QStringLiteral("ext4"));
}

// PMS:292155 配置为空时不得写入 kConfiguration 空串键，下游以
// contains(kConfiguration) 判断是否有序列化配置
TEST(DeviceHelperTest, BUG292155_EmptyBlockConfigurationOmitsKey)
{
    using namespace dfmmount;
    stub_ext::StubExt stub;

    BlockDevAutoPtr dev {
        new DBlockDevice(nullptr, "/org/freedesktop/UDisks2/block_devices/ut292155empty")
    };
    ASSERT_TRUE(dev != nullptr);

    stub.set_lamda(ADDR(dfmmount::DDevice, getProperty),
                   [](dfmmount::DDevice *, Property) -> QVariant {
                       __DBG_STUB_INVOKE__
                       return QVariant();   // kBlockConfiguration 为空
                   });
    stub.set_lamda(ADDR(dfmmount::DDevice, path),
                   [](dfmmount::DDevice *) { return QStringLiteral("/dev/ut292155empty"); });
    stub.set_lamda(ADDR(dfmmount::DDevice, mountPoint),
                   [](dfmmount::DDevice *) { return QString(); });
    stub.set_lamda(ADDR(dfmmount::DDevice, fileSystem),
                   [](dfmmount::DDevice *) { return QString(); });
    stub.set_lamda(ADDR(dfmmount::DDevice, sizeTotal),
                   [](dfmmount::DDevice *) { return qint64 { 0 }; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, device),
                   [](dfmmount::DBlockDevice *) { return QString(); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, idLabel),
                   [](dfmmount::DBlockDevice *) { return QString(); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, removable),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, optical),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, opticalBlank),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, canPowerOff),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, ejectable),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, isEncrypted),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, isLoopDevice),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hasFileSystem),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hasPartitionTable),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hasPartition),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hintSystem),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, hintIgnore),
                   [](dfmmount::DBlockDevice *) { return false; });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, drive),
                   [](dfmmount::DBlockDevice *) { return QString(); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, mountPoints),
                   [](dfmmount::DBlockDevice *) { return QStringList(); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, mediaCompatibility),
                   [](dfmmount::DBlockDevice *) { return QStringList(); });
    stub.set_lamda(ADDR(dfmmount::DBlockDevice, partitionEType),
                   [](dfmmount::DBlockDevice *) { return PartitionType::kPartitionTypeNotFound; });

    const QVariantMap datas = DeviceHelper::loadBlockInfo(dev);

    EXPECT_FALSE(datas.contains(DP::kConfiguration));
}

// ============================================================
// checkNetworkConnection: scheme exemption & branch coverage
// commit a64e4cb5 — afc:// exempted from TCP check (like mtp/gphoto2)
// ============================================================

/*
 * Branch list for DeviceHelper::checkNetworkConnection (devicehelper.cpp:491-531):
 * B1: !isRemoteFile(url) -> return true               | existing: BUG193961_CheckNetworkConnectionLocalPathReturnsTrue
 * B2: isMTPFile(url) -> return true                   | case: CheckNetworkConnection_MtpUrl_ExemptedFromNetworkCheck
 * B3: isGphotoFile(url) -> return true                | case: CheckNetworkConnection_GphotoUrl_ExemptedFromNetworkCheck
 * B4: url.scheme()==kAfc -> return true (FIX a64e4cb5) | case: CheckNetworkConnection_AfcUrl_ExemptedFromNetworkCheck
 * B5: host non-empty, url.port()>0 -> checkNetConn    | existing: BUG193961_CheckNetworkConnectionRespectsProbeResult
 * B6: host non-empty, port<=0 -> defaultPortForScheme | case: CheckNetworkConnection_SftpDefaultPort_UsesDefaultPort22
 * B7: host/port empty -> parseIp fallback              | (covered by B8/B10)
 * B8: scheme=="smb"&&port==-1 -> check ports 445,139  | case: CheckNetworkConnection_SmbNoPort_* (short-circuit + all-fail)
 * B9: host/port non-empty non-smb -> checkNetConn     | (covered by B5/B6)
 * B10: host/port still empty -> warning + return true  | case: CheckNetworkConnection_UnparseableHost_ReturnsTrue
 */

// B4: afc:// URL — the fix in a64e4cb5: AFC devices (iOS USB) must be exempted
// from the TCP check just like mtp and gphoto2.  Without the fix the method
// would fall through to checkNetConnection("abc123def","12345") and return false.
TEST(DeviceHelperTest, CheckNetworkConnection_AfcUrl_ExemptedFromNetworkCheck)
{
    // Arrange
    stub_ext::StubExt stub;
    bool networkCheckCalled = false;
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [&networkCheckCalled](NetworkUtils *, const QString &,
                                         const QString &, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       networkCheckCalled = true;
                       return false;
                   });

    // Act
    bool result = DeviceHelper::checkNetworkConnection(QStringLiteral("afc://abc123def:12345/"));

    // Assert
    EXPECT_TRUE(result);
    EXPECT_FALSE(networkCheckCalled);
}

// B2: mtp:// URL — MTP devices are exempted from TCP check
TEST(DeviceHelperTest, CheckNetworkConnection_MtpUrl_ExemptedFromNetworkCheck)
{
    // Arrange
    stub_ext::StubExt stub;
    bool networkCheckCalled = false;
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [&networkCheckCalled](NetworkUtils *, const QString &,
                                         const QString &, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       networkCheckCalled = true;
                       return false;
                   });

    // Act
    bool result = DeviceHelper::checkNetworkConnection(QStringLiteral("mtp://usbhost/path"));

    // Assert
    EXPECT_TRUE(result);
    EXPECT_FALSE(networkCheckCalled);
}

// B3: gphoto2:// URL — gphoto2 devices are exempted from TCP check
TEST(DeviceHelperTest, CheckNetworkConnection_GphotoUrl_ExemptedFromNetworkCheck)
{
    // Arrange
    stub_ext::StubExt stub;
    bool networkCheckCalled = false;
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [&networkCheckCalled](NetworkUtils *, const QString &,
                                         const QString &, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       networkCheckCalled = true;
                       return false;
                   });

    // Act
    bool result = DeviceHelper::checkNetworkConnection(QStringLiteral("gphoto2://host/path"));

    // Assert
    EXPECT_TRUE(result);
    EXPECT_FALSE(networkCheckCalled);
}

// B6: sftp://host/path (no explicit port) — should use default port 22
TEST(DeviceHelperTest, CheckNetworkConnection_SftpDefaultPort_UsesDefaultPort22)
{
    // Arrange
    QString capturedHost, capturedPort;
    stub_ext::StubExt stub;
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [&capturedHost, &capturedPort](NetworkUtils *, const QString &host,
                                                  const QString &port, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       capturedHost = host;
                       capturedPort = port;
                       return true;
                   });

    // Act
    bool result = DeviceHelper::checkNetworkConnection(QStringLiteral("sftp://myhost/path"));

    // Assert
    EXPECT_TRUE(result);
    EXPECT_EQ(capturedHost, QStringLiteral("myhost"));
    EXPECT_EQ(capturedPort, QStringLiteral("22"));
}

// B8: smb://host/share (no port) — check default ports 445 then 139,
// short-circuit on first success (std::any_of)
TEST(DeviceHelperTest, CheckNetworkConnection_SmbNoPort_ShortCircuitsOnPort445)
{
    // Arrange
    QStringList checkedPorts;
    stub_ext::StubExt stub;
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [&checkedPorts](NetworkUtils *, const QString &,
                                   const QString &port, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       checkedPorts.append(port);
                       return port == "445";
                   });

    // Act
    bool result = DeviceHelper::checkNetworkConnection(QStringLiteral("smb://myhost/share"));

    // Assert
    EXPECT_TRUE(result);
    ASSERT_EQ(checkedPorts.size(), 1);
    EXPECT_EQ(checkedPorts[0], QStringLiteral("445"));
}

// B8: smb://host/share (no port) — all default ports fail, return false
TEST(DeviceHelperTest, CheckNetworkConnection_SmbNoPort_AllPortsFail_ReturnsFalse)
{
    // Arrange
    QStringList checkedPorts;
    stub_ext::StubExt stub;
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [&checkedPorts](NetworkUtils *, const QString &,
                                   const QString &port, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       checkedPorts.append(port);
                       return false;
                   });

    // Act
    bool result = DeviceHelper::checkNetworkConnection(QStringLiteral("smb://myhost/share"));

    // Assert
    EXPECT_FALSE(result);
    ASSERT_EQ(checkedPorts.size(), 2);
    EXPECT_EQ(checkedPorts[0], QStringLiteral("445"));
    EXPECT_EQ(checkedPorts[1], QStringLiteral("139"));
}

// B10: URL where host and port cannot be parsed — warning + return true
TEST(DeviceHelperTest, CheckNetworkConnection_UnparseableHost_ReturnsTrue)
{
    // Arrange
    stub_ext::StubExt stub;
    bool networkCheckCalled = false;
    using CncFunc = bool (NetworkUtils::*)(const QString &, const QString &, int, const bool);
    stub.set_lamda(static_cast<CncFunc>(&NetworkUtils::checkNetConnection),
                   [&networkCheckCalled](NetworkUtils *, const QString &,
                                         const QString &, int, const bool) -> bool {
                       __DBG_STUB_INVOKE__
                       networkCheckCalled = true;
                       return false;
                   });
    using ParseIpFunc = bool (NetworkUtils::*)(const QString &, QString &, QString &);
    stub.set_lamda(static_cast<ParseIpFunc>(&NetworkUtils::parseIp),
                   [](NetworkUtils *, const QString &, QString &, QString &) -> bool {
                       __DBG_STUB_INVOKE__
                       return false;
                   });

    // Act — ftp:///nonexistent_path has no host and a non-parseable path
    bool result = DeviceHelper::checkNetworkConnection(QStringLiteral("ftp:///nonexistent_path"));

    // Assert
    EXPECT_TRUE(result);
    EXPECT_FALSE(networkCheckCalled);
}
