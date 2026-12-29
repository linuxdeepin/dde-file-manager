// SPDX-FileCopyrightText: 2021 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mimetypedisplaymanager.h"

#include <dfm-base/base/standardpaths.h>

#include <QFile>
#include <QTextStream>
#include <QDebug>
#include <QMimeDatabase>
#include <QMimeType>
#include <algorithm>

using namespace dfmbase;

MimeTypeDisplayManager::MimeTypeDisplayManager(QObject *parent)
    : QObject(parent)
{
    initData();
}

MimeTypeDisplayManager::~MimeTypeDisplayManager()
{
}

void MimeTypeDisplayManager::initData()
{
    displayNamesMap[FileInfo::FileType::kDirectory] = tr("Directory");
    displayNamesMap[FileInfo::FileType::kDesktopApplication] = tr("Application");
    displayNamesMap[FileInfo::FileType::kVideos] = tr("Video");
    displayNamesMap[FileInfo::FileType::kAudios] = tr("Audio");
    displayNamesMap[FileInfo::FileType::kImages] = tr("Image");
    displayNamesMap[FileInfo::FileType::kArchives] = tr("Archive");
    displayNamesMap[FileInfo::FileType::kDocuments] = tr("Text");
    displayNamesMap[FileInfo::FileType::kExecutable] = tr("Executable");
    displayNamesMap[FileInfo::FileType::kBackups] = tr("Backup file");
    displayNamesMap[FileInfo::FileType::kUnknown] = tr("Unknown");

    namesMap[FileInfo::FileType::kDirectory] = "Directory";
    namesMap[FileInfo::FileType::kDesktopApplication] = "Application";
    namesMap[FileInfo::FileType::kVideos] = "Video";
    namesMap[FileInfo::FileType::kAudios] = "Audio";
    namesMap[FileInfo::FileType::kImages] = "Image";
    namesMap[FileInfo::FileType::kArchives] = "Archive";
    namesMap[FileInfo::FileType::kDocuments] = "Text";
    namesMap[FileInfo::FileType::kExecutable] = "Executable";
    namesMap[FileInfo::FileType::kBackups] = "Backup file";
    namesMap[FileInfo::FileType::kUnknown] = "Unknown";

    defaultIconNames[FileInfo::FileType::kDirectory] = "folder";
    defaultIconNames[FileInfo::FileType::kDesktopApplication] = "application-default-icon";
    defaultIconNames[FileInfo::FileType::kVideos] = "video";
    defaultIconNames[FileInfo::FileType::kAudios] = "music";
    defaultIconNames[FileInfo::FileType::kImages] = "image";
    defaultIconNames[FileInfo::FileType::kArchives] = "application-x-archive";
    defaultIconNames[FileInfo::FileType::kDocuments] = "text-plain";
    defaultIconNames[FileInfo::FileType::kExecutable] = "application-x-executable";
    defaultIconNames[FileInfo::FileType::kBackups] = "application-x-archive";   // generic backup file icon?
    defaultIconNames[FileInfo::FileType::kUnknown] = "application-default-icon";

    loadSupportMimeTypes();
}

QMimeType MimeTypeDisplayManager::accurateLocalMimeType(const QString &filePath) const
{
    Q_ASSERT(!filePath.isEmpty());

    return mimeTypeDatabase.mimeTypeForFile(filePath);
}

QString MimeTypeDisplayManager::accurateDisplayTypeFromPath(const QString &filePath) const
{
    QMimeType mimeType = accurateLocalMimeType(filePath);
    if (!mimeType.isValid())
        return displayNamesMap[FileInfo::FileType::kUnknown];

    return displayName(mimeType.name());
}

QString MimeTypeDisplayManager::accurateCategoryIdFromPath(const QString &filePath) const
{
    const QMimeType mimeType = accurateLocalMimeType(filePath);
    if (!mimeType.isValid())
        return categoryIdForFileType(FileInfo::FileType::kUnknown);

    return categoryIdForFileType(displayNameToEnum(mimeType.name()));
}

QString MimeTypeDisplayManager::categoryIdForFileType(FileInfo::FileType type)
{
    switch (type) {
    case FileInfo::FileType::kDesktopApplication:
        return QStringLiteral("application");
    case FileInfo::FileType::kVideos:
        return QStringLiteral("video");
    case FileInfo::FileType::kAudios:
        return QStringLiteral("audio");
    case FileInfo::FileType::kImages:
        return QStringLiteral("image");
    case FileInfo::FileType::kArchives:
        return QStringLiteral("archive");
    case FileInfo::FileType::kDocuments:
        return QStringLiteral("text");
    case FileInfo::FileType::kExecutable:
        return QStringLiteral("executable");
    case FileInfo::FileType::kBackups:
        return QStringLiteral("backup");
    case FileInfo::FileType::kDirectory:
        return QStringLiteral("directory");
    case FileInfo::FileType::kUnknown:
        return QStringLiteral("unknown");
    }
    return QStringLiteral("unknown");
}

QStringList MimeTypeDisplayManager::selectableCategoryIds()
{
    return { QStringLiteral("application"), QStringLiteral("video"),
             QStringLiteral("audio"), QStringLiteral("image"),
             QStringLiteral("archive"), QStringLiteral("text"),
             QStringLiteral("executable"), QStringLiteral("backup") };
}

bool MimeTypeDisplayManager::isSelectableCategoryId(const QString &categoryId)
{
    return selectableCategoryIds().contains(categoryId);
}

QString MimeTypeDisplayManager::accurateLocalMimeTypeName(const QString &filePath) const
{
    QMimeType mimeType = accurateLocalMimeType(filePath);
    if (!mimeType.isValid())
        return displayNamesMap[FileInfo::FileType::kUnknown];

    return fullMimeName(mimeType.name());
}

QString MimeTypeDisplayManager::displayName(const QString &mimeType) const
{
#ifdef QT_DEBUG
    return displayNamesMap.value(displayNameToEnum(mimeType)) + " (" + mimeType + ")";
#endif   // Q_DEBUG
    return displayNamesMap.value(displayNameToEnum(mimeType));
}

QString MimeTypeDisplayManager::fullMimeName(const QString &mimeType) const
{
    return namesMap.value(displayNameToEnum(mimeType)) + " (" + mimeType + ")";
}

FileInfo::FileType MimeTypeDisplayManager::displayNameToEnum(const QString &mimeType) const
{
    const FileInfo::FileType directType = displayNameToEnumDirect(mimeType);
    if (directType != FileInfo::FileType::kUnknown) {
        return directType;
    }

    const QMimeType resolvedMime = mimeTypeDatabase.mimeTypeForName(mimeType);
    if (!resolvedMime.isValid()) {
        return FileInfo::FileType::kUnknown;
    }

    // Check aliases — handles cases where shared-mime-info renames a MIME type
    // but keeps the old name as an alias (e.g. application/vnd.efi.iso aliases
    // application/x-cd-image).
    for (const QString &alias : resolvedMime.aliases()) {
        const FileInfo::FileType aliasType = displayNameToEnumDirect(alias);
        if (aliasType != FileInfo::FileType::kUnknown) {
            return aliasType;
        }
    }

    // Fallback to ancestor MIME types so vendor-specific overrides can still
    // inherit the same top-level category as their standard parent MIME.
    for (const QString &ancestorMimeType : resolvedMime.allAncestors()) {
        if (shouldSkipAncestorMimeType(ancestorMimeType)) {
            continue;
        }

        const FileInfo::FileType ancestorType = displayNameToEnumDirect(ancestorMimeType);
        if (ancestorType != FileInfo::FileType::kUnknown) {
            return ancestorType;
        }
    }

    return FileInfo::FileType::kUnknown;
}

FileInfo::FileType MimeTypeDisplayManager::displayNameToEnumDirect(const QString &mimeType) const
{
    if (mimeType == "application/x-desktop") {
        return FileInfo::FileType::kDesktopApplication;
    } else if (mimeType == "inode/directory") {
        return FileInfo::FileType::kDirectory;
    } else if (mimeType == "application/x-executable" || executableMimeTypes.contains(mimeType)) {
        return FileInfo::FileType::kExecutable;
    } else if (mimeType.startsWith("video/") || videoMimeTypes.contains(mimeType)) {
        return FileInfo::FileType::kVideos;
    } else if (mimeType.startsWith("audio/") || audioMimeTypes.contains(mimeType)) {
        return FileInfo::FileType::kAudios;
    } else if (mimeType.startsWith("image/") || imageMimeTypes.contains(mimeType)) {
        return FileInfo::FileType::kImages;
    } else if (mimeType.startsWith("text/") || textMimeTypes.contains(mimeType)) {
        return FileInfo::FileType::kDocuments;
    } else if (archiveMimeTypes.contains(mimeType)) {
        return FileInfo::FileType::kArchives;
    } else if (backupMimeTypes.contains(mimeType)) {
        return FileInfo::FileType::kBackups;
    } else {
        return FileInfo::FileType::kUnknown;
    }
}

bool MimeTypeDisplayManager::shouldSkipAncestorMimeType(const QString &mimeType) const
{
    return mimeType == "application/octet-stream"
            || mimeType == "application/x-zerosize";
}

QString MimeTypeDisplayManager::defaultIcon(const QString &mimeType) const
{
    return defaultIconNames.value(displayNameToEnum(mimeType));
}

QMap<FileInfo::FileType, QString> MimeTypeDisplayManager::displayNames() const
{
    return displayNamesMap;
}

QStringList MimeTypeDisplayManager::readlines(const QString &path)
{
    QStringList result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return result;
    }
    QTextStream in(&file);
    while (!in.atEnd()) {
        // Read new line
        QString line = in.readLine();
        // Skip empty line or line with invalid format
        if (line.trimmed().isEmpty()) {
            continue;
        }
        result.append(line.trimmed());
    }
    file.close();
    return result;
}

void MimeTypeDisplayManager::loadSupportMimeTypes()
{
    QString textPath = QString("%1/%2").arg(StandardPaths::location(StandardPaths::kMimeTypePath), "text.mimetype");
    QString archivePath = QString("%1/%2").arg(StandardPaths::location(StandardPaths::kMimeTypePath), "archive.mimetype");
    QString videoPath = QString("%1/%2").arg(StandardPaths::location(StandardPaths::kMimeTypePath), "video.mimetype");
    QString audioPath = QString("%1/%2").arg(StandardPaths::location(StandardPaths::kMimeTypePath), "audio.mimetype");
    QString imagePath = QString("%1/%2").arg(StandardPaths::location(StandardPaths::kMimeTypePath), "image.mimetype");
    QString executablePath = QString("%1/%2").arg(StandardPaths::location(StandardPaths::kMimeTypePath), "executable.mimetype");
    QString backupPath = QString("%1/%2").arg(StandardPaths::location(StandardPaths::kMimeTypePath), "backup.mimetype");
    textMimeTypes = readlines(textPath);
    archiveMimeTypes = readlines(archivePath);
    videoMimeTypes = readlines(videoPath);
    audioMimeTypes = readlines(audioPath);
    imageMimeTypes = readlines(imagePath);
    executableMimeTypes = readlines(executablePath);
    backupMimeTypes = readlines(backupPath);
}

QStringList MimeTypeDisplayManager::supportArchiveMimetypes() const
{
    return archiveMimeTypes;
}

QStringList MimeTypeDisplayManager::supportVideoMimeTypes() const
{
    return videoMimeTypes;
}

MimeTypeDisplayManager *MimeTypeDisplayManager::instance()
{
    static MimeTypeDisplayManager *ins = new MimeTypeDisplayManager();
    return ins;
}

bool MimeTypeDisplayManager::isMimeTypeRegistered(const QString &mimeType) const
{
    if (mimeType.isEmpty())
        return false;

    return mimeTypeDatabase.mimeTypeForName(mimeType).isValid();
}

bool MimeTypeDisplayManager::isCategoryRegistered(FileInfo::FileType type) const
{
    if (registeredCategoryCache.contains(type))
        return true;
    if (uncheckedCategoryCache.contains(type))
        return false;

    bool registered = true;
    switch (type) {
    case FileInfo::FileType::kArchives:
        // 无前缀/硬编码规则，纯列表匹配：列表里没有任何系统已注册类型即死分类
        registered = std::any_of(archiveMimeTypes.cbegin(), archiveMimeTypes.cend(),
                                 [this](const QString &mime) { return isMimeTypeRegistered(mime); });
        break;
    case FileInfo::FileType::kBackups:
        registered = std::any_of(backupMimeTypes.cbegin(), backupMimeTypes.cend(),
                                 [this](const QString &mime) { return isMimeTypeRegistered(mime); });
        break;
    default:
        // 目录/应用/可执行走硬编码核心类型，视频/音频/图片/文档走 video/ audio/ image/ text/
        // 前缀规则，这些核心类型在 shared-mime-info 里恒存在
        break;
    }

    if (registered)
        registeredCategoryCache.insert(type);
    else
        uncheckedCategoryCache.insert(type);

    return registered;
}

QStringList MimeTypeDisplayManager::supportAudioMimeTypes() const
{
    return audioMimeTypes;
}
