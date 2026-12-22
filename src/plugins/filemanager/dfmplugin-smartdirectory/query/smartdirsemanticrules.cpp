// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirsemanticrules.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLocale>
#include <QSet>
#include <QStandardPaths>

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr char kDefaultLocale[] { "zh_CN" };

QString resolveLocaleDir(const QString &baseDir)
{
    const QString locale = QLocale::system().name().simplified();
    const QDir base(baseDir);
    const QString fullLocale = base.absoluteFilePath(locale);
    if (QDir(fullLocale).exists())
        return fullLocale;
    const QString language = locale.section(QLatin1Char('_'), 0, 0);
    if (!language.isEmpty() && language != locale) {
        const QString languagePath = base.absoluteFilePath(language);
        if (QDir(languagePath).exists())
            return languagePath;
    }
    return base.absoluteFilePath(QLatin1String(kDefaultLocale));
}

QStringList ruleDirectories(const QString &rulesDir)
{
    if (!rulesDir.isEmpty())
        return { rulesDir };
    const QString userBase = QStandardPaths::writableLocation(
            QStandardPaths::GenericConfigLocation)
            + QStringLiteral("/deepin/dfm-search/semantic/rules");
    return { resolveLocaleDir(userBase),
             resolveLocaleDir(QStringLiteral("/usr/share/deepin/dfm-search/semantic/rules")) };
}

bool loadExcludePatterns(const QString &path, QHash<QString, QStringList> *patterns)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
        return false;

    const QJsonArray groups = document.object().value(QStringLiteral("groups")).toArray();
    for (const QJsonValue &groupValue : groups) {
        const QJsonArray rules = groupValue.toObject().value(QStringLiteral("rules")).toArray();
        for (const QJsonValue &ruleValue : rules) {
            const QJsonObject rule = ruleValue.toObject();
            const QString id = rule.value(QStringLiteral("id")).toString();
            if (id.isEmpty())
                continue;
            if (!rule.value(QStringLiteral("enabled")).toBool(true)) {
                patterns->remove(id);
                continue;
            }
            QStringList values;
            const QJsonArray array = rule.value(QStringLiteral("metadata"))
                                             .toObject()
                                             .value(QStringLiteral("exclude_patterns"))
                                             .toArray();
            for (const QJsonValue &value : array) {
                if (value.isString() && !value.toString().isEmpty()
                    && !values.contains(value.toString())) {
                    values.append(value.toString());
                }
            }
            if (values.isEmpty())
                patterns->remove(id);
            else
                patterns->insert(id, values);
        }
    }
    return true;
}

}   // namespace

QStringList SmartDirSemanticRules::excludeNamePatternsForRuleIds(const QStringList &ruleIds,
                                                                 const QString &rulesDir)
{
    if (ruleIds.isEmpty())
        return {};

    QHash<QString, QStringList> patterns;
    QSet<QString> seenFiles;
    for (const QString &dirPath : ruleDirectories(rulesDir)) {
        const QDir dir(dirPath);
        const QStringList files = dir.entryList(QStringList { QStringLiteral("*.json") },
                                                QDir::Files | QDir::Readable);
        for (const QString &fileName : files) {
            if (seenFiles.contains(fileName))
                continue;
            if (loadExcludePatterns(dir.absoluteFilePath(fileName), &patterns))
                seenFiles.insert(fileName);
        }
    }

    QStringList result;
    for (const QString &ruleId : ruleIds) {
        const QStringList values = patterns.value(ruleId);
        for (const QString &pattern : values) {
            if (!result.contains(pattern))
                result.append(pattern);
        }
    }
    return result;
}
