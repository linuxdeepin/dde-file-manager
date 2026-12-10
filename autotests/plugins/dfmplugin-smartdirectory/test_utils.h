// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIR_TEST_UTILS_H
#define SMARTDIR_TEST_UTILS_H

#include "config/smartdirconfig.h"
#include "storage/smartdirstorage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

DPSMARTDIR_USE_NAMESPACE

namespace smartdir_test {

inline QJsonObject userRuleObject(const QString &id,
                                  const QString &rootPath,
                                  const QString &name = QStringLiteral("Test rule"),
                                  const QString &description = QString())
{
    QJsonObject root;
    root.insert(QStringLiteral("url"), QUrl::fromLocalFile(rootPath).toString());
    root.insert(QStringLiteral("recursive"), true);

    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("user"));
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("description"), description);
    object.insert(QStringLiteral("nameFollowsDescription"), true);
    object.insert(QStringLiteral("revision"), 1);
    object.insert(QStringLiteral("createdAt"), QStringLiteral("2026-12-10T00:00:00Z"));
    object.insert(QStringLiteral("updatedAt"), QStringLiteral("2026-12-10T00:00:00Z"));
    object.insert(QStringLiteral("roots"), QJsonArray { root });
    object.insert(QStringLiteral("targets"), QJsonArray { QStringLiteral("fileName") });
    return object;
}

inline QJsonObject presetObject(const QString &id,
                                const QString &name = QStringLiteral("Preset"),
                                const QString &rootSpec = QStringLiteral("home"),
                                int order = 100)
{
    QJsonObject spec;
    spec.insert(QStringLiteral("kind"), rootSpec);

    QJsonObject object;
    object.insert(QStringLiteral("schemaVersion"), 1);
    object.insert(QStringLiteral("kind"), QStringLiteral("preset"));
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("order"), order);
    object.insert(QStringLiteral("name"), name);
    object.insert(QStringLiteral("description"), name);
    object.insert(QStringLiteral("rootSpec"), spec);
    object.insert(QStringLiteral("targets"), QJsonArray { QStringLiteral("fileName") });
    object.insert(QStringLiteral("excludePaths"),
                  QJsonArray { QStringLiteral("$HOME/.cache") });
    return object;
}

inline bool writeJson(const QString &path, const QJsonObject &object)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(QJsonDocument(object).toJson(QJsonDocument::Indented)) >= 0;
}

inline bool writeRaw(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(data) == data.size();
}

inline SmartDirDefinition makeDefinition(const QString &id, const QString &rootPath,
                                         const QString &name = QStringLiteral("Test rule"))
{
    SmartDirDefinition definition;
    definition.id = id;
    definition.name = name;
    definition.description = QString();
    definition.targets = { QStringLiteral("fileName") };
    definition.roots = { { QUrl::fromLocalFile(rootPath), true } };
    return definition;
}

struct TestEnv
{
    QTemporaryDir dir;
    SmartDirStoragePaths paths;
    SmartDirConfigValues config;

    TestEnv()
    {
        paths.dataRoot = dir.path() + QStringLiteral("/data");
        paths.configRoot = dir.path() + QStringLiteral("/config");
        paths.homePath = dir.path() + QStringLiteral("/home");
        paths.presetOverrideDirs = { dir.path() + QStringLiteral("/override") };
        paths.presetDataDirs = { dir.path() + QStringLiteral("/presets") };
        paths.locationConfigPaths = { dir.path() + QStringLiteral("/locations.json") };

        QDir().mkpath(paths.homePath);
        QDir().mkpath(paths.presetOverrideDirs.first());
        QDir().mkpath(paths.presetDataDirs.first());
    }

    SmartDirStorage storage() const
    {
        return SmartDirStorage(paths, config);
    }

    QString rulesPath() const
    {
        return paths.dataRoot + QStringLiteral("/rules");
    }

    QString exclusionsPath() const
    {
        return paths.dataRoot + QStringLiteral("/exclusions");
    }

    QString displayStatePath() const
    {
        return paths.configRoot + QStringLiteral("/display-state.json");
    }
};

}   // namespace smartdir_test

#endif   // SMARTDIR_TEST_UTILS_H
