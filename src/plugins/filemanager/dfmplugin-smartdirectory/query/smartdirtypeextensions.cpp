// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirtypeextensions.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLocale>
#include <QStandardPaths>

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr char kDefaultLocale[] { "zh_CN" };

const QHash<QString, QString> &typeRuleIds()
{
    static const QHash<QString, QString> map {
        { QStringLiteral("word"), QStringLiteral("filetype_word") },
        { QStringLiteral("pdf"), QStringLiteral("filetype_pdf") },
        { QStringLiteral("excel"), QStringLiteral("filetype_excel") },
        { QStringLiteral("ppt"), QStringLiteral("filetype_ppt") },
        { QStringLiteral("document"), QStringLiteral("filetype_document_general") },
        { QStringLiteral("spreadsheet"), QStringLiteral("filetype_spreadsheet_general") },
        { QStringLiteral("presentation"), QStringLiteral("filetype_presentation_general") },
        { QStringLiteral("image"), QStringLiteral("filetype_image") },
        { QStringLiteral("video"), QStringLiteral("filetype_video") },
        { QStringLiteral("audio"), QStringLiteral("filetype_audio") },
        { QStringLiteral("archive"), QStringLiteral("filetype_archive") },
        { QStringLiteral("application"), QStringLiteral("filetype_application") },
        { QStringLiteral("design"), QStringLiteral("filetype_design_source") }
    };
    return map;
}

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

QStringList normalizeExtensions(const QStringList &extensions)
{
    QStringList result;
    for (QString extension : extensions) {
        extension = extension.trimmed();
        while (extension.startsWith(QLatin1Char('.')))
            extension.remove(0, 1);
        extension = extension.toLower();
        if (!extension.isEmpty() && !result.contains(extension))
            result.append(extension);
    }
    result.sort();
    return result;
}

}   // namespace

SmartDirTypeExtensions::SmartDirTypeExtensions(const QString &rulesFilePath)
    : rulesFilePath(rulesFilePath)
{
}

QStringList SmartDirTypeExtensions::knownTypes()
{
    return typeRuleIds().keys();
}

QString SmartDirTypeExtensions::typeForRuleId(const QString &ruleId)
{
    const auto &rules = typeRuleIds();
    for (auto it = rules.constBegin(); it != rules.constEnd(); ++it) {
        if (it.value() == ruleId)
            return it.key();
    }
    return QString();
}

QStringList SmartDirTypeExtensions::defaultRuleFilePaths()
{
    const QString base = QStringLiteral("deepin/dfm-search/semantic/rules");
    QStringList searchDirs;
    searchDirs.append(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                      + QLatin1Char('/') + base);
    searchDirs.append(QStringLiteral("/usr/local/share/") + base);
    searchDirs.append(QStringLiteral("/usr/share/") + base);

    QStringList paths;
    for (const QString &dir : searchDirs) {
        const QString path = resolveLocaleDir(dir) + QStringLiteral("/filetype_rules.json");
        if (!paths.contains(path))
            paths.append(path);
    }
    return paths;
}

bool SmartDirTypeExtensions::load(QString *error)
{
    loaded = false;
    extensionMap.clear();

    if (!rulesFilePath.isEmpty()) {
        if (!parseRulesFile(rulesFilePath, &extensionMap, error))
            return false;
        loaded = true;
        return true;
    }

    for (const QString &path : defaultRuleFilePaths()) {
        if (!QFileInfo::exists(path))
            continue;
        if (parseRulesFile(path, &extensionMap, error)) {
            loaded = true;
            return true;
        }
    }

    if (error)
        *error = QStringLiteral("filetype_rules.json not found");
    return false;
}

bool SmartDirTypeExtensions::parseRulesFile(const QString &path,
                                            QHash<QString, QStringList> *extensions,
                                            QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("cannot read type rules");
        return false;
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error)
            *error = QStringLiteral("invalid type rules JSON");
        return false;
    }

    const QJsonArray groups = document.object().value(QStringLiteral("groups")).toArray();
    QHash<QString, QStringList> parsed;
    for (const QJsonValue &groupValue : groups) {
        const QJsonArray rules = groupValue.toObject().value(QStringLiteral("rules")).toArray();
        for (const QJsonValue &ruleValue : rules) {
            const QJsonObject rule = ruleValue.toObject();
            if (!rule.value(QStringLiteral("enabled")).toBool(true))
                continue;

            const QString id = rule.value(QStringLiteral("id")).toString();
            const QJsonArray extensionArray = rule.value(QStringLiteral("metadata"))
                                                     .toObject()
                                                     .value(QStringLiteral("extensions"))
                                                     .toArray();
            if (id.isEmpty() || extensionArray.isEmpty())
                continue;

            QStringList values;
            for (const QJsonValue &extension : extensionArray) {
                if (extension.isString())
                    values.append(extension.toString());
            }
            if (!values.isEmpty())
                parsed.insert(id, normalizeExtensions(values));
        }
    }

    if (parsed.isEmpty()) {
        if (error)
            *error = QStringLiteral("type rules contain no extensions");
        return false;
    }

    *extensions = parsed;
    return true;
}

QStringList SmartDirTypeExtensions::extensionsFor(const QString &type) const
{
    const auto ruleIt = typeRuleIds().constFind(type);
    if (ruleIt == typeRuleIds().constEnd())
        return {};
    return extensionMap.value(ruleIt.value());
}

bool SmartDirTypeExtensions::containsType(const QString &type) const
{
    return typeRuleIds().contains(type);
}

bool SmartDirTypeExtensions::resolve(const QStringList &fileTypes,
                                     const QStringList &customExtensions,
                                     QStringList *extensions,
                                     QString *error) const
{
    if (!loaded) {
        if (error)
            *error = QStringLiteral("type rules not loaded");
        return false;
    }

    QStringList result;
    for (const QString &type : fileTypes) {
        if (!containsType(type)) {
            if (error)
                *error = QStringLiteral("unknown file type");
            return false;
        }

        const QStringList values = extensionsFor(type);
        if (values.isEmpty()) {
            if (error)
                *error = QStringLiteral("file type has no extensions");
            return false;
        }
        result.append(values);
    }

    result.append(normalizeExtensions(customExtensions));
    *extensions = normalizeExtensions(result);
    return true;
}
