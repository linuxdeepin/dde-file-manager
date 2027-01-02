// SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef DEVICEPROXYMANAGER_P_H
#define DEVICEPROXYMANAGER_P_H

#include <QtCore/qglobal.h>

#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
#    include "devicemanager_interface.h"
#else
#    include "devicemanager_interface_qt6.h"
#endif

#include <dfm-base/dfm_base_global.h>
#include <dfm-base/dbusservice/global_server_defines.h>

#include <QScopedPointer>
#include <QList>
#include <QHash>
#include <QMutex>
#include <QtCore/qobjectdefs.h>
#include <QAtomicInteger>
#include <QReadWriteLock>
#include <functional>

using DeviceManagerInterface = OrgDeepinFilemanagerDaemonDeviceManagerInterface;
class QDBusServiceWatcher;
namespace dfmbase {

class DeviceProxyManager;
class DeviceProxyManagerPrivate : public QObject
{
    friend class DeviceProxyManager;
    Q_OBJECT

public:
    explicit DeviceProxyManagerPrivate(DeviceProxyManager *qq, QObject *parent = nullptr);
    ~DeviceProxyManagerPrivate();

    bool isDBusRuning();
    bool isUsingDBus() const;
    void initConnection();
    void initMounts();
    QString canonicalMountPoint(const QString &mpt) const;
    bool isExternalBlock(const QVariantMap &info) const;

    // Device info snapshot cache maintained from the daemon's bulk snapshot
    // and the incremental D-Bus device signals.
    bool ensureBlockInfoCache();
    bool ensureProtocolInfoCache();
    void resetDeviceInfoCaches();
    bool cachedBlockInfo(const QString &id, QVariantMap *out) const;
    bool cachedProtocolInfo(const QString &id, QVariantMap *out) const;
    QStringList cachedBlockIds(GlobalServerDefines::DeviceQueryOptions opts) const;
    QStringList cachedProtocolIds() const;

    void connectToDBus();
    void connectToAPI();
    void disconnCurrentConnections();
    bool matchMounts(const QString &filePath,
                     const QMap<QString, QStringList> &mounts,
                     const std::function<bool(const QString &)> &devFilter);

private Q_SLOTS:
    void addMounts(const QString &id, const QString &mpt);
    void removeMounts(const QString &id, const QString &mpt = {});

private:
    void setCachedBlockInfo(const QString &id, const QVariantMap &info);
    void removeCachedBlockInfo(const QString &id);
    void setCachedProtocolInfo(const QString &id, const QVariantMap &info);
    void removeCachedProtocolInfo(const QString &id);
    void refreshBlockInfoFromDBus(const QString &id, bool reload = false);
    void refreshProtocolInfoFromDBus(const QString &id);
    void updateCachedBlockProperty(const QString &id, const QString &property, const QVariant &value);
    void updateCachedBlockMountPoint(const QString &id, const QString &mpt, bool mounted);
    void updateCachedDeviceUsage(const QString &id, qint64 total, qint64 free);

private:
    DeviceProxyManager *q { nullptr };
    QScopedPointer<DeviceManagerInterface> devMngDBus;
    QScopedPointer<QDBusServiceWatcher> dbusWatcher;
    QList<QMetaObject::Connection> connections;
    QAtomicInteger<bool> isShuttingDown { false };
    QReadWriteLock lock;
    QMap<QString, QStringList> externalMounts;
    QMap<QString, QStringList> allMounts;   // contain system disk

    mutable QReadWriteLock infoCacheLock;
    QMutex infoCacheFetchLock;
    QAtomicInteger<quint64> infoCacheGeneration { 0 };
    QHash<QString, QVariantMap> blockInfoCache;
    QHash<QString, QVariantMap> protocolInfoCache;
    bool blockCacheReady { false };
    bool protocolCacheReady { false };
    bool blockBulkSupported { true };
    bool protocolBulkSupported { true };

    enum {
        kNoneConnection = -1,
        kAPIConnecting,
        kDBusConnecting
    };
    QAtomicInteger<int> currentConnectionType { kNoneConnection };
};

}

#endif   // DEVICEPROXYMANAGER_P_H
