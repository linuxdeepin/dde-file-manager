// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef INDEXCLIENTDESCRIPTOR_H
#define INDEXCLIENTDESCRIPTOR_H

#include <dfm-base/dfm_base_global.h>

#include <functional>

class QDBusAbstractInterface;

DFMBASE_BEGIN_NAMESPACE

struct IndexClientDescriptor
{
    QString clientName;
    QString dbusServiceName;
    QString dbusObjectPath;
    QString configPath;
    QString enableKey;
    std::function<QDBusAbstractInterface *(QObject *parent)> interfaceFactory;
};

DFMBASE_END_NAMESPACE

#endif   // INDEXCLIENTDESCRIPTOR_H
