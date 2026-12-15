// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRPRESETPROVIDER_H
#define SMARTDIRPRESETPROVIDER_H

#include "dfmplugin_smartdirectory_global.h"
#include "storage/smartdirdefinition.h"

#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUrl>

DPSMARTDIR_BEGIN_NAMESPACE

enum class SmartDirPresetStatus {
    Available,
    NoChatDirectories,
    NoValidRoots
};

struct SmartDirPresetAvailability
{
    SmartDirPresetStatus status { SmartDirPresetStatus::Available };
    QStringList emptyRootSpecs;
};

class SmartDirPresetProvider
{
public:
    // Directories are ordered from highest to lowest priority.
    SmartDirPresetProvider(const QStringList &overrideDirs,
                           const QStringList &dataDirs,
                           const QString &homePath = QString(),
                           const QStringList &imageBaseDirs = QStringList(),
                           const QStringList &locationConfigPaths = QStringList());

    QList<SmartDirDefinition> load(QHash<QString, SmartDirPresetAvailability> *availability = nullptr) const;

    static QStringList defaultOverrideDirs();
    static QStringList defaultDataDirs();
    static QStringList defaultLocationConfigPaths();
    static QStringList defaultChatReceivePatterns();
    static QList<QUrl> defaultChatReceiveDirs();

    static QString displayName(const SmartDirDefinition &definition);
    static QString displayDescription(const SmartDirDefinition &definition);

    static QList<QUrl> expandRootSpec(SmartDirRootSpec spec,
                                      const QString &homePath,
                                      const QStringList &imageBaseDirs = QStringList(),
                                      const QStringList &chatReceivePatterns = QStringList());
    static QList<QUrl> detectChatReceiveDirs(const QString &homePath,
                                             const QStringList &patterns);
    static QStringList expandExcludePaths(const QStringList &paths, const QString &homePath);

private:
    QList<QUrl> resolveRoots(const SmartDirDefinition &definition,
                             SmartDirPresetAvailability *availability,
                             const QStringList &chatReceivePatterns) const;
    QStringList loadChatReceivePatterns() const;

    QStringList overrideDirs;
    QStringList dataDirs;
    QString homePath;
    QStringList imageBaseDirs;
    QStringList locationConfigPaths;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRPRESETPROVIDER_H
