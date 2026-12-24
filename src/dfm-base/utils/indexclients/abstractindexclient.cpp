// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "abstractindexclient.h"

#include <dfm-base/utils/finallyutil.h>
#include <dfm-base/base/configs/dconfig/dconfigmanager.h>

#include <QApplication>
#include <QDBusAbstractInterface>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QMap>
#include <QThread>

DFMBASE_USE_NAMESPACE

AbstractIndexClient::AbstractIndexClient(IndexClientDescriptor descriptor, QObject *parent)
    : QObject(parent),
      m_descriptor(std::move(descriptor))
{
    // 事件驱动监测后端服务注册/注销（与 daemon-core 插件同构）：服务退出时立即
    // 通知界面显示错误状态而不是转圈等待，重新上线时触发重查询自愈
    serviceWatcher = new QDBusServiceWatcher(m_descriptor.dbusServiceName,
                                             QDBusConnection::sessionBus(),
                                             QDBusServiceWatcher::WatchForRegistration
                                                     | QDBusServiceWatcher::WatchForUnregistration,
                                             this);
    connect(serviceWatcher, &QDBusServiceWatcher::serviceRegistered, this, [this]() {
        qCInfo(logDFMBase) << "[" << m_descriptor.clientName << "] backend service registered";
        emit serviceAvailabilityChanged(true);
    });
    connect(serviceWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this]() {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] backend service unregistered";
        // 旧代理随服务消亡：丢弃以触发下次调用时重新拉起服务并重建
        interface.reset();
        emit serviceAvailabilityChanged(false);
    });
}

AbstractIndexClient::~AbstractIndexClient() = default;

bool AbstractIndexClient::ensureInterface()
{
    if (interface && interface->isValid()) {
        qCDebug(logDFMBase) << "[" << m_descriptor.clientName << "] interface already available and valid";
        return true;
    }

    Q_ASSERT(qApp->thread() == QThread::currentThread());

    QDBusConnectionInterface *sessionBusIface = QDBusConnection::sessionBus().interface();
    if (!sessionBusIface) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] failed to get session bus interface";
        return false;
    }

    if (!m_descriptor.configPath.isEmpty() && !m_descriptor.enableKey.isEmpty()) {
        const bool enabled = DConfigManager::instance()->value(
                m_descriptor.configPath, m_descriptor.enableKey, false).toBool();
        if (!enabled) {
            qCInfo(logDFMBase) << "[" << m_descriptor.clientName << "] index disabled in DConfig, skip activating service";
            return false;
        }
    }

    if (!sessionBusIface->isServiceRegistered(m_descriptor.dbusServiceName)) {
        auto reply = sessionBusIface->startService(m_descriptor.dbusServiceName);
        if (!reply.isValid()) {
            qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] failed to start service:" << reply.error().message();
        }
    } else {
        qCDebug(logDFMBase) << "[" << m_descriptor.clientName << "] service already registered";
    }

    if (!m_descriptor.interfaceFactory) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] missing DBus interface factory";
        return false;
    }

    qCDebug(logDFMBase) << "[" << m_descriptor.clientName << "] creating new D-Bus interface";
    interface.reset(m_descriptor.interfaceFactory(this));
    if (!interface || !interface->isValid()) {
        const QString error = interface ? interface->lastError().message() : QString();
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] failed to create valid interface:" << error;
        interface.reset();
        return false;
    }

    connect(interface.get(), SIGNAL(TaskFinished(QString, QString, bool)),
            this, SLOT(onDBusTaskFinished(QString, QString, bool)));
    connect(interface.get(), SIGNAL(TaskProgressChanged(QString, QString, qlonglong, qlonglong)),
            this, SLOT(onDBusTaskProgressChanged(QString, QString, qlonglong, qlonglong)));
    connect(interface.get(), SIGNAL(IndexStatusChanged(QString, QString)),
            this, SLOT(onDBusIndexStatusChanged(QString, QString)));

    qCInfo(logDFMBase) << "[" << m_descriptor.clientName << "] interface successfully initialized";
    return true;
}

const IndexClientDescriptor &AbstractIndexClient::descriptor() const
{
    return m_descriptor;
}

void AbstractIndexClient::checkServiceStatus()
{
    if (!ensureInterface()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] cannot check service status: interface unavailable";
        emit serviceStatusResult(ServiceStatus::Unavailable);
        return;
    }

    auto watcher = new QDBusPendingCallWatcher(interface->asyncCall(QStringLiteral("HasRunningTask")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this](QDBusPendingCallWatcher *watcher) {
                handleServiceTestReply(watcher);
            });
}

void AbstractIndexClient::handleServiceTestReply(QDBusPendingCallWatcher *watcher)
{
    FinallyUtil finaly([watcher]() {
        watcher->deleteLater();
    });
    QDBusPendingReply<bool> reply = *watcher;

    if (reply.isError()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] service test failed:" << reply.error().message();
        emit serviceStatusResult(ServiceStatus::Error);
    } else {
        qCDebug(logDFMBase) << "[" << m_descriptor.clientName << "] service is available and responding";
        emit serviceStatusResult(ServiceStatus::Available);
    }
}

void AbstractIndexClient::checkIndexExists()
{
    if (!ensureInterface()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] cannot check index existence: interface unavailable";
        emit indexExistsResult(false, false);
        return;
    }

    auto watcher = new QDBusPendingCallWatcher(interface->asyncCall(QStringLiteral("IndexDatabaseExists")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this](QDBusPendingCallWatcher *watcher) {
                handleIndexExistsReply(watcher);
            });
}

void AbstractIndexClient::handleIndexExistsReply(QDBusPendingCallWatcher *watcher)
{
    FinallyUtil finaly([watcher]() {
        watcher->deleteLater();
    });
    QDBusPendingReply<bool> reply = *watcher;

    if (reply.isError()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] failed to check if database exists:" << reply.error().message();
        emit indexExistsResult(false, false);
    } else {
        emit indexExistsResult(reply.value(), true);
    }
}

void AbstractIndexClient::startTask(TaskType type, const QStringList &paths, const QVariantMap &options)
{
    if (!ensureInterface()) {
        qCCritical(logDFMBase) << "[" << m_descriptor.clientName << "] cannot start task: interface unavailable";
        emit taskFailed(type, paths.join("|"), "Failed to connect to service");
        return;
    }

    QString method;
    switch (type) {
    case TaskType::Create:
        method = QStringLiteral("CreateIndexTask");
        break;
    case TaskType::Update:
        method = QStringLiteral("UpdateIndexTask");
        break;
    default:
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] unknown task type:" << static_cast<int>(type);
        return;
    }

    qCDebug(logDFMBase) << "[" << m_descriptor.clientName << "] sending" << method << "request for paths:" << paths << "options:" << options;
    auto watcher = new QDBusPendingCallWatcher(interface->asyncCall(method, QVariant::fromValue(paths), options), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this, type, paths](QDBusPendingCallWatcher *watcher) {
                FinallyUtil finaly([watcher]() {
                    watcher->deleteLater();
                });
                QDBusPendingReply<bool> reply = *watcher;

                if (reply.isError() || !reply.value()) {
                    const QString errorMsg = reply.isError() ? reply.error().message() : "Failed to start task";
                    qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] task start failed:" << errorMsg;
                    emit taskFailed(type, paths.join("|"), errorMsg);
                    return;
                }

                emit taskStarted(type, paths.join("|"));
            });
}

bool AbstractIndexClient::isSupportedTaskType(const QString &type) const
{
    static const QStringList supportedTypes {
        QStringLiteral("create"),
        QStringLiteral("update"),
        QStringLiteral("create-file-list"),
        QStringLiteral("update-file-list"),
        QStringLiteral("remove-file-list"),
        QStringLiteral("move-file-list")
    };

    return supportedTypes.contains(type);
}

AbstractIndexClient::TaskType AbstractIndexClient::stringToTaskType(const QString &type) const
{
    static const QMap<QString, TaskType> typeMap {
        { QStringLiteral("create"), TaskType::Create },
        { QStringLiteral("update"), TaskType::Update },
        { QStringLiteral("create-file-list"), TaskType::CreateFileList },
        { QStringLiteral("update-file-list"), TaskType::UpdateFileList },
        { QStringLiteral("remove-file-list"), TaskType::RemoveFileList },
        { QStringLiteral("move-file-list"), TaskType::MoveFileList }
    };

    const auto it = typeMap.find(type);
    if (it == typeMap.end()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] unknown task type string:" << type
                    << "using default Create type";
        return TaskType::Create;
    }

    return it.value();
}

void AbstractIndexClient::onDBusTaskFinished(const QString &type, const QString &path, bool success)
{
    if (!isSupportedTaskType(type)) {
        return;
    }

    const TaskType taskType = stringToTaskType(type);
    if (success) {
        qCDebug(logDFMBase) << "[" << m_descriptor.clientName << "] task completed successfully:" << type << "path:" << path;
        emit taskFinished(taskType, path, true);
    } else {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] task failed:" << type << "path:" << path;
        emit taskFailed(taskType, path, "Task failed");
    }
}

void AbstractIndexClient::onDBusTaskProgressChanged(const QString &type, const QString &path, qlonglong count, qlonglong total)
{
    if (!isSupportedTaskType(type)) {
        return;
    }

    emit taskProgressChanged(stringToTaskType(type), path, count, total);
}

void AbstractIndexClient::checkHasRunningTask()
{
    if (!ensureInterface()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] cannot check running tasks: interface unavailable";
        emit hasRunningTaskResult(false, false);
        return;
    }

    auto watcher = new QDBusPendingCallWatcher(interface->asyncCall(QStringLiteral("HasRunningTask")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this](QDBusPendingCallWatcher *watcher) {
                handleHasRunningTaskReply(watcher);
            });
}

void AbstractIndexClient::handleHasRunningTaskReply(QDBusPendingCallWatcher *watcher)
{
    FinallyUtil finaly([watcher]() {
        watcher->deleteLater();
    });
    QDBusPendingReply<bool> reply = *watcher;

    if (reply.isError()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] failed to check running task:" << reply.error().message();
        emit hasRunningTaskResult(false, false);
    } else {
        emit hasRunningTaskResult(reply.value(), true);
    }
}

void AbstractIndexClient::checkHasRunningRootTask()
{
    if (!ensureInterface()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] cannot check running root tasks: interface unavailable";
        emit hasRunningRootTaskResult(false, false);
        return;
    }

    auto watcher = new QDBusPendingCallWatcher(interface->asyncCall(QStringLiteral("HasRunningTask")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this](QDBusPendingCallWatcher *watcher) {
                FinallyUtil finaly([watcher]() {
                    watcher->deleteLater();
                });
                QDBusPendingReply<bool> reply = *watcher;

                if (reply.isError()) {
                    qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] failed to check root task:" << reply.error().message();
                    emit hasRunningRootTaskResult(false, false);
                    return;
                }

                emit hasRunningRootTaskResult(reply.value(), true);
            });
}

void AbstractIndexClient::getLastUpdateTime()
{
    if (!ensureInterface()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] cannot get last update time: interface unavailable";
        emit lastUpdateTimeResult(QString(), false);
        return;
    }

    auto watcher = new QDBusPendingCallWatcher(interface->asyncCall(QStringLiteral("GetLastUpdateTime")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this](QDBusPendingCallWatcher *watcher) {
                handleGetLastUpdateTimeReply(watcher);
            });
}

void AbstractIndexClient::handleGetLastUpdateTimeReply(QDBusPendingCallWatcher *watcher)
{
    FinallyUtil finaly([watcher]() {
        watcher->deleteLater();
    });
    QDBusPendingReply<QString> reply = *watcher;

    if (reply.isError()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] get last update time failed:" << reply.error().message();
        emit lastUpdateTimeResult(QString(), false);
    } else {
        emit lastUpdateTimeResult(reply.value(), true);
    }
}

void AbstractIndexClient::getIndexStatus()
{
    if (!ensureInterface()) {
        qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] cannot get index status: interface unavailable";
        emit indexStatusResult(QString(), QString(), false);
        return;
    }

    auto watcher = new QDBusPendingCallWatcher(interface->asyncCall(QStringLiteral("GetIndexStatus")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished,
            this, [this](QDBusPendingCallWatcher *watcher) {
                FinallyUtil finaly([watcher]() { watcher->deleteLater(); });
                QDBusPendingReply<QVariantMap> reply = *watcher;

                if (reply.isError()) {
                    qCWarning(logDFMBase) << "[" << m_descriptor.clientName << "] get index status failed:" << reply.error().message();
                    emit indexStatusResult(QString(), QString(), false);
                    return;
                }

                const QVariantMap status = reply.value();
                const QString state = status.value("state").toString();
                const QString grade = status.value("grade").toString();
                emit indexStatusResult(state, grade, true);
            });
}

void AbstractIndexClient::forceUpdateIndex(const QStringList &paths)
{
    if (!ensureInterface()) {
        qCCritical(logDFMBase) << "[" << m_descriptor.clientName << "] cannot force update: interface unavailable";
        return;
    }

    qCInfo(logDFMBase) << "[" << m_descriptor.clientName << "] requesting force update for" << paths.size() << "paths";
    QVariantMap options;
    options["manual"] = true;
    interface->asyncCall(QStringLiteral("ForceUpdateIndex"), QVariant::fromValue(paths), options);
}

void AbstractIndexClient::updateIndexBypassEnv(const QStringList &paths)
{
    if (!ensureInterface()) {
        qCCritical(logDFMBase) << "[" << m_descriptor.clientName << "] cannot update (bypass env): interface unavailable";
        return;
    }

    qCInfo(logDFMBase) << "[" << m_descriptor.clientName << "] requesting update (bypass env, CPU limited) for" << paths.size() << "paths";
    QVariantMap options;
    options["manual"] = false;
    interface->asyncCall(QStringLiteral("ForceUpdateIndex"), QVariant::fromValue(paths), options);
}

void AbstractIndexClient::onDBusIndexStatusChanged(const QString &state, const QString &grade)
{
    qCDebug(logDFMBase) << "[" << m_descriptor.clientName << "] index status changed - state:" << state << "grade:" << grade;
    emit indexStatusChanged(state, grade);
}
