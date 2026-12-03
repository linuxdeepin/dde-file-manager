// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef FILESHREDWORKER_H
#define FILESHREDWORKER_H

#include "dfmplugin_utils_global.h"

#include <QObject>
#include <QList>
#include <QString>

namespace dfmplugin_utils {

class FileShredWorker : public QObject
{
    Q_OBJECT
public:
    explicit FileShredWorker(QObject *parent = nullptr);

    /*!
     * \brief 文件在粉碎流程中的处理方式
     *
     * shred 的前提是「打开文件并覆盖写内容」，只有普通文件满足这个前提。
     * 符号链接、管道、套接字、设备文件都没有可覆盖的数据区：套接字的 open()
     * 返回 ENXIO、管道和设备的 open() 语义也不是普通文件，交给 shred 只会失败。
     * 这些类型正确的删除语义是 unlink()。
     */
    enum class EntryKind {
        Regular,     ///< 普通文件：交给 shred 覆盖写
        Directory,   ///< 目录：递归处理
        Symlink,     ///< 符号链接：unlink 链接本身，不碰源文件
        Special      ///< 管道/套接字/设备/其它：unlink，没有可覆盖的内容
    };

    /// 一条粉碎失败记录：哪条路径、shred 给出的原因
    struct FailureInfo
    {
        QString path;
        QString reason;
    };

public Q_SLOTS:
    void shredFile(const QList<QUrl> &fileList);
    void stop();

Q_SIGNALS:
    void progressUpdated(int percentage, const QString &currentFileName);
    void finished(bool success, const QString &message);

private:
    int countFilesInDirectory(const QString &dirPath);
    void processDirectory(const QString &dirPath, QList<FailureInfo> &failures);
    void executeShredCommandBatch(const QStringList &filePaths, QList<FailureInfo> &failures);
    void parseShredOutput(const QString &output);
    EntryKind classifyPath(const QString &path) const;
    bool removeSpecialFile(const QString &path, QString *errOut) const;
    void collectFailuresFromStderr(const QString &output, QList<FailureInfo> &failures) const;
    QString formatFailures(const QList<FailureInfo> &failures) const;
    int calculateProgress(int processedFiles, int totalFiles, int currentFileProgress = 0);

    // Member variables for state tracking
    int m_totalFiles;
    int m_processedFiles;
    QString m_currentFileName;
    bool m_shouldStop;
};

}   // namespace dfmplugin_utils

#endif   // FILESHREDWORKER_H
