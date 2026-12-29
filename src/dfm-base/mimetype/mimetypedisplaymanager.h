// SPDX-FileCopyrightText: 2021 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef MIMETYPEDISPLAYMANAGER_H
#define MIMETYPEDISPLAYMANAGER_H

#include <dfm-base/interfaces/fileinfo.h>

#include <QObject>
#include <QMap>
#include <QSet>

namespace dfmbase {

class MimeTypeDisplayManager : public QObject
{
    Q_OBJECT

public:
    static MimeTypeDisplayManager *instance();

    QString displayName(const QString &mimeType) const;
    QString fullMimeName(const QString &mimeType) const;
    FileInfo::FileType displayNameToEnum(const QString &mimeType) const;
    QString defaultIcon(const QString &mimeType) const;
    QMap<FileInfo::FileType, QString> displayNames() const;
    QStringList supportArchiveMimetypes() const;
    QStringList supportVideoMimeTypes() const;
    QStringList supportAudioMimeTypes() const;
    QString accurateDisplayTypeFromPath(const QString &filePath) const;
    // Stable, translation-independent category id for the same 8 user-facing
    // file-type buckets exposed by the search advanced filter. Storage and
    // cross-plugin snapshots must use these ids rather than display strings.
    QString accurateCategoryIdFromPath(const QString &filePath) const;
    QString accurateLocalMimeTypeName(const QString &filePath) const;
    bool isCategoryRegistered(FileInfo::FileType type) const;

    static QString categoryIdForFileType(FileInfo::FileType type);
    static QStringList selectableCategoryIds();
    static bool isSelectableCategoryId(const QString &categoryId);

private:
    explicit MimeTypeDisplayManager(QObject *parent = nullptr);
    ~MimeTypeDisplayManager();
    void initData();
    void loadSupportMimeTypes();
    QStringList readlines(const QString &path);
    FileInfo::FileType displayNameToEnumDirect(const QString &mimeType) const;
    bool shouldSkipAncestorMimeType(const QString &mimeType) const;
    QMimeType accurateLocalMimeType(const QString &filePath) const;
    bool isMimeTypeRegistered(const QString &mimeType) const;

private:
    QMimeDatabase mimeTypeDatabase;
    mutable QSet<FileInfo::FileType> registeredCategoryCache;
    mutable QSet<FileInfo::FileType> uncheckedCategoryCache;
    QMap<FileInfo::FileType, QString> namesMap;
    QMap<FileInfo::FileType, QString> displayNamesMap;
    QMap<FileInfo::FileType, QString> defaultIconNames;
    QStringList archiveMimeTypes;
    QStringList avfsBlackList;
    QStringList textMimeTypes;
    QStringList videoMimeTypes;
    QStringList audioMimeTypes;
    QStringList imageMimeTypes;
    QStringList executableMimeTypes;
    QStringList backupMimeTypes;
};

}

#endif   // MIMETYPEDISPLAYMANAGER_H
