// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirpresetprovider.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr char kPresetTranslationContext[] { "SmartDirPreset" };

QString rootSpecName(SmartDirRootSpec spec)
{
    switch (spec) {
    case SmartDirRootSpec::None:
        return QString();
    case SmartDirRootSpec::Home:
        return QStringLiteral("home");
    case SmartDirRootSpec::ImageLocations:
        return QStringLiteral("imageLocations");
    case SmartDirRootSpec::ChatReceive:
        return QStringLiteral("chatReceive");
    }
    return QString();
}

QStringList imageBaseDirectories(const QStringList &injected)
{
    if (!injected.isEmpty())
        return injected;

    QStringList dirs;
    for (const auto location : { QStandardPaths::DesktopLocation,
                                 QStandardPaths::PicturesLocation,
                                 QStandardPaths::DownloadLocation,
                                 QStandardPaths::DocumentsLocation }) {
        const QString dir = QStandardPaths::writableLocation(location);
        if (!dir.isEmpty() && !dirs.contains(dir))
            dirs.append(dir);
    }
    return dirs;
}

QList<QUrl> cleanAndDedupe(const QStringList &candidatePaths)
{
    QStringList paths;
    for (const QString &candidate : candidatePaths) {
        const QString path = QDir::cleanPath(candidate);
        if (path.isEmpty() || paths.contains(path))
            continue;

        const QFileInfo info(path);
        if (!info.exists() || !info.isDir() || !info.isReadable())
            continue;

        paths.append(path);
    }

    // Shorter paths first so an ancestor can absorb its descendants.
    std::sort(paths.begin(), paths.end(), [](const QString &lhs, const QString &rhs) {
        if (lhs.size() != rhs.size())
            return lhs.size() < rhs.size();
        return lhs < rhs;
    });

    QStringList result;
    for (const QString &path : paths) {
        bool covered = false;
        for (const QString &kept : result) {
            if (path == kept || path.startsWith(kept + QLatin1Char('/'))) {
                covered = true;
                break;
            }
        }
        if (!covered)
            result.append(path);
    }

    QList<QUrl> urls;
    urls.reserve(result.size());
    for (const QString &path : result)
        urls.append(QUrl::fromLocalFile(path));
    return urls;
}

QStringList expandPattern(const QString &homePath, const QString &pattern)
{
    QStringList current { homePath };
    const QStringList segments = pattern.split(QLatin1Char('/'), Qt::SkipEmptyParts);

    for (const QString &segment : segments) {
        QStringList next;
        for (const QString &base : current) {
            if (segment == QLatin1String("*")) {
                const QDir dir(base);
                if (!dir.exists())
                    continue;

                const QFileInfoList entries = dir.entryInfoList(
                        QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDir::Name);
                for (const QFileInfo &entry : entries)
                    next.append(entry.absoluteFilePath());
            } else {
                const QDir dir(base);
                const QString path = dir.absoluteFilePath(segment);
                const QFileInfo info(path);
                if (info.exists() && info.isDir())
                    next.append(QDir::cleanPath(path));
            }
        }

        current = next;
        if (current.isEmpty())
            break;
    }

    return current;
}

bool isValidChatPattern(const QString &pattern)
{
    if (pattern.isEmpty() || pattern.size() > 4096 || QDir::isAbsolutePath(pattern))
        return false;

    const QStringList segments = pattern.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (segments.isEmpty())
        return false;

    for (const QString &segment : segments) {
        if (segment == QLatin1String(".") || segment == QLatin1String(".."))
            return false;
    }

    return true;
}

bool readStrictInt(const QJsonValue &value, int *out)
{
    if (!value.isDouble())
        return false;

    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number)
        return false;

    *out = static_cast<int>(number);
    return true;
}

}   // namespace

SmartDirPresetProvider::SmartDirPresetProvider(const QStringList &overrideDirs,
                                               const QStringList &dataDirs,
                                               const QString &homePath,
                                               const QStringList &imageBaseDirs,
                                               const QStringList &locationConfigPaths)
    : overrideDirs(overrideDirs)
    , dataDirs(dataDirs)
    , homePath(homePath.isEmpty() ? QDir::homePath() : homePath)
    , imageBaseDirs(imageBaseDirs)
    , locationConfigPaths(locationConfigPaths)
{
}

QStringList SmartDirPresetProvider::defaultOverrideDirs()
{
    return { QStringLiteral("/etc/xdg/deepin/dde-file-manager/smart-directory/presets") };
}

QStringList SmartDirPresetProvider::defaultDataDirs()
{
    QStringList dirs;
#ifdef SMARTDIR_SOURCE_ASSET_DIR
    // Debug builds read the source tree first so presets can be edited and
    // tested without installing them under /usr. Admin overrides in /etc/xdg
    // still take precedence (see defaultOverrideDirs()).
    dirs.append(QStringLiteral(SMARTDIR_SOURCE_ASSET_DIR) + QStringLiteral("/presets"));
#endif
    dirs.append(QStringLiteral("/usr/local/share/deepin/dde-file-manager/smart-directory/presets"));
    dirs.append(QStringLiteral("/usr/share/deepin/dde-file-manager/smart-directory/presets"));
    return dirs;
}

QStringList SmartDirPresetProvider::defaultLocationConfigPaths()
{
    QStringList paths;
    paths.append(QStringLiteral("/etc/xdg/deepin/dde-file-manager/smart-directory/locations.json"));
#ifdef SMARTDIR_SOURCE_ASSET_DIR
    paths.append(QStringLiteral(SMARTDIR_SOURCE_ASSET_DIR) + QStringLiteral("/locations.json"));
#endif
    paths.append(QStringLiteral("/usr/local/share/deepin/dde-file-manager/smart-directory/locations.json"));
    paths.append(QStringLiteral("/usr/share/deepin/dde-file-manager/smart-directory/locations.json"));
    return paths;
}

QStringList SmartDirPresetProvider::defaultChatReceivePatterns()
{
    SmartDirPresetProvider provider(defaultOverrideDirs(), defaultDataDirs(),
                                    QString(), QStringList(),
                                    defaultLocationConfigPaths());
    return provider.loadChatReceivePatterns();
}

QList<QUrl> SmartDirPresetProvider::defaultChatReceiveDirs()
{
    return detectChatReceiveDirs(QDir::homePath(), defaultChatReceivePatterns());
}

QStringList SmartDirPresetProvider::loadChatReceivePatterns() const
{
    const QStringList paths = locationConfigPaths.isEmpty()
            ? defaultLocationConfigPaths()
            : locationConfigPaths;

    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.exists())
            continue;

        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            fmWarning() << "Failed to read smart directory locations:" << info.fileName();
            continue;
        }

        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            fmWarning() << "Invalid smart directory locations JSON:" << info.fileName()
                        << parseError.errorString();
            continue;
        }

        const QJsonObject object = document.object();
        int schemaVersion = 0;
        if (!readStrictInt(object.value(QStringLiteral("schemaVersion")), &schemaVersion)
            || schemaVersion != kSmartDirSchemaVersion) {
            fmWarning() << "Unsupported smart directory locations version:" << info.fileName();
            continue;
        }

        const QJsonValue patternsValue = object.value(QStringLiteral("locationPatterns"))
                                                 .toObject()
                                                 .value(QStringLiteral("chatReceive"));
        if (patternsValue.isUndefined())
            return QStringList();   // explicit empty override

        if (!patternsValue.isArray()) {
            fmWarning() << "Invalid chatReceive patterns:" << info.fileName();
            continue;
        }

        QStringList patterns;
        bool valid = true;
        const QJsonArray array = patternsValue.toArray();
        for (const QJsonValue &item : array) {
            if (!item.isString() || !isValidChatPattern(item.toString())) {
                valid = false;
                break;
            }
            patterns.append(item.toString());
        }

        if (!valid) {
            fmWarning() << "Invalid chatReceive pattern entry:" << info.fileName();
            continue;
        }

        return patterns;
    }

    return QStringList();
}

QList<SmartDirDefinition> SmartDirPresetProvider::load(
        QHash<QString, SmartDirPresetAvailability> *availability) const
{
    QList<SmartDirDefinition> definitions;
    QSet<QString> loadedIds;
    const QStringList chatReceivePatterns = loadChatReceivePatterns();

    QStringList searchDirs;
    searchDirs.append(overrideDirs);
    searchDirs.append(dataDirs);
    fmDebug() << "Smart directory preset search dirs:" << searchDirs;

    for (const QString &dirPath : searchDirs) {
        const QDir dir(dirPath);
        if (!dir.exists())
            continue;

        const QFileInfoList files = dir.entryInfoList(
                { QStringLiteral("*.json") },
                QDir::Files | QDir::Readable,
                QDir::Name);

        for (const QFileInfo &fileInfo : files) {
            if (fileInfo.isSymLink() || fileInfo.fileName().startsWith(QLatin1Char('.')))
                continue;

            const QString id = fileInfo.completeBaseName();
            if (id.isEmpty() || loadedIds.contains(id))
                continue;

            QFile file(fileInfo.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly)) {
                fmWarning() << "Failed to read smart directory preset:" << fileInfo.fileName();
                continue;
            }

            QJsonParseError parseError;
            const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
            if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
                fmWarning() << "Invalid smart directory preset JSON:" << fileInfo.fileName()
                            << parseError.errorString();
                continue;
            }

            SmartDirDefinition definition;
            QString detail;
            const SmartDirError error = SmartDirDefinition::fromJson(
                    document.object(), SmartDirKind::Preset, &definition, &detail);
            if (error != SmartDirError::NoError) {
                fmWarning() << "Failed to load smart directory preset:" << fileInfo.fileName()
                            << SmartDirDefinition::errorString(error) << detail;
                continue;
            }

            if (definition.id != id) {
                fmWarning() << "Smart directory preset id does not match file name:"
                            << fileInfo.fileName();
                continue;
            }

            definition.sourceFile = fileInfo.absoluteFilePath();

            SmartDirPresetAvailability presetAvailability;
            const QList<QUrl> resolvedRoots = resolveRoots(definition, &presetAvailability,
                                                           chatReceivePatterns);
            definition.roots.clear();
            for (const QUrl &root : resolvedRoots)
                definition.roots.append({ root, true });

            if (availability)
                availability->insert(definition.id, presetAvailability);

            definitions.append(definition);
            loadedIds.insert(definition.id);
        }
    }

    std::stable_sort(definitions.begin(), definitions.end(),
                     [](const SmartDirDefinition &lhs, const SmartDirDefinition &rhs) {
                         if (lhs.order != rhs.order)
                             return lhs.order < rhs.order;
                         return lhs.id < rhs.id;
                     });

    if (definitions.isEmpty())
        fmWarning() << "No smart directory presets loaded; searched:" << searchDirs;

    return definitions;
}

QList<QUrl> SmartDirPresetProvider::resolveRoots(
        const SmartDirDefinition &definition,
        SmartDirPresetAvailability *availability,
        const QStringList &chatReceivePatterns) const
{
    SmartDirPresetAvailability status;

    if (definition.rootSpec != SmartDirRootSpec::None) {
        const QList<QUrl> roots = expandRootSpec(definition.rootSpec, homePath,
                                                 imageBaseDirs, chatReceivePatterns);
        if (roots.isEmpty()) {
            status.status = definition.rootSpec == SmartDirRootSpec::ChatReceive
                    ? SmartDirPresetStatus::NoChatDirectories
                    : SmartDirPresetStatus::NoValidRoots;
            status.emptyRootSpecs.append(rootSpecName(definition.rootSpec));
        }
        if (availability)
            *availability = status;
        return roots;
    }

    QStringList paths;
    for (const SmartDirRoot &root : definition.roots)
        paths.append(root.url.toLocalFile());

    const QList<QUrl> roots = cleanAndDedupe(paths);
    if (roots.isEmpty()) {
        status.status = SmartDirPresetStatus::NoValidRoots;
        status.emptyRootSpecs.append(QStringLiteral("roots"));
    }
    if (availability)
        *availability = status;
    return roots;
}

QString SmartDirPresetProvider::displayName(const SmartDirDefinition &definition)
{
    if (definition.kind != SmartDirKind::Preset)
        return definition.name;

    const QString translated = QCoreApplication::translate(
            kPresetTranslationContext, definition.name.toUtf8().constData());
    return translated.isEmpty() ? definition.name : translated;
}

QString SmartDirPresetProvider::displayDescription(const SmartDirDefinition &definition)
{
    if (definition.kind != SmartDirKind::Preset)
        return definition.description;

    const QString translated = QCoreApplication::translate(
            kPresetTranslationContext, definition.description.toUtf8().constData());
    return translated.isEmpty() ? definition.description : translated;
}

QList<QUrl> SmartDirPresetProvider::expandRootSpec(SmartDirRootSpec spec,
                                                   const QString &homePath,
                                                   const QStringList &imageBaseDirs,
                                                   const QStringList &chatReceivePatterns)
{
    if (spec == SmartDirRootSpec::None)
        return {};

    if (spec == SmartDirRootSpec::Home)
        return cleanAndDedupe({ homePath });

    if (spec == SmartDirRootSpec::ChatReceive) {
        QStringList paths;
        for (const QUrl &url : detectChatReceiveDirs(homePath, chatReceivePatterns))
            paths.append(url.toLocalFile());
        return cleanAndDedupe(paths);
    }

    QStringList paths = imageBaseDirectories(imageBaseDirs);
    for (const QUrl &url : detectChatReceiveDirs(homePath, chatReceivePatterns))
        paths.append(url.toLocalFile());
    return cleanAndDedupe(paths);
}

QList<QUrl> SmartDirPresetProvider::detectChatReceiveDirs(const QString &homePath,
                                                          const QStringList &patterns)
{
    QStringList paths;
    for (const QString &pattern : patterns) {
        if (isValidChatPattern(pattern))
            paths.append(expandPattern(homePath, pattern));
    }

    return cleanAndDedupe(paths);
}

QStringList SmartDirPresetProvider::expandExcludePaths(const QStringList &paths,
                                                       const QString &homePath)
{
    const QString home = homePath.isEmpty() ? QDir::homePath() : homePath;

    QStringList result;
    for (const QString &path : paths) {
        QString expanded = path;
        if (expanded == QLatin1String("$HOME")) {
            expanded = home;
        } else if (expanded.startsWith(QLatin1String("$HOME/"))) {
            constexpr int kHomePrefixLength = 5;   // strlen("$HOME")
            expanded = home + expanded.mid(kHomePrefixLength);
        }

        if (!expanded.isEmpty() && !result.contains(expanded))
            result.append(expanded);
    }
    return result;
}
