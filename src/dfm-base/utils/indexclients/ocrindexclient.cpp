// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ocrindexclient.h"
#include "indexclientconstants.h"
#include "ocrindex_interface.h"

#include <QDBusAbstractInterface>
#include <QDBusConnection>

DFMBASE_USE_NAMESPACE

namespace {

void registerMetaTypes()
{
    static bool registered = false;
    if (!registered) {
        int id = qRegisterMetaType<DFMBASE_NAMESPACE::OcrIndexClient::TaskType>("DFMBASE_NAMESPACE::OcrIndexClient::TaskType");
        qCDebug(logDFMBase) << "OcrIndex meta type registered with id:" << id;
        registered = true;
    }
}

IndexClientDescriptor buildDescriptor()
{
    return IndexClientDescriptor {
        QStringLiteral("OcrIndexClient"),
        QStringLiteral("org.deepin.Filemanager.OcrIndex"),
        QStringLiteral("/org/deepin/Filemanager/OcrIndex"),
        IndexClientConfig::kSearchCfgPath,
        IndexClientConfig::kEnableOcrTextSearch,
        [](QObject *parent) -> QDBusAbstractInterface * {
            return new OrgDeepinFilemanagerOcrIndexInterface(
                    QStringLiteral("org.deepin.Filemanager.OcrIndex"),
                    QStringLiteral("/org/deepin/Filemanager/OcrIndex"),
                    QDBusConnection::sessionBus(),
                    parent);
        }
    };
}

}   // namespace

OcrIndexClient *OcrIndexClient::instance()
{
    static OcrIndexClient instance;
    return &instance;
}

OcrIndexClient::OcrIndexClient(QObject *parent)
    : AbstractIndexClient(buildDescriptor(), parent)
{
    registerMetaTypes();
}

OcrIndexClient::~OcrIndexClient() = default;
