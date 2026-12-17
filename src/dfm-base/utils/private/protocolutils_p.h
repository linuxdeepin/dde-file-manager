// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PROTOCOLUTILS_P_H
#define PROTOCOLUTILS_P_H

#include <dfm-base/dfm_base_global.h>

#include <QList>
#include <QString>

DFMBASE_BEGIN_NAMESPACE

namespace ProtocolUtils {

struct MountEntry
{
    QString mountPoint;
    QString fsType;
};

// Pure helpers shared with unit tests. The production implementation feeds
// them the cached /proc/self/mountinfo table.
bool isNetworkFileSystemType(const QString &fsType);
bool isPathOnNetworkMount(const QString &path, const QList<MountEntry> &mounts);

}   // namespace ProtocolUtils

DFMBASE_END_NAMESPACE

#endif   // PROTOCOLUTILS_P_H
