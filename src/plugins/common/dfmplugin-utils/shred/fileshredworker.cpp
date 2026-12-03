// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fileshredworker.h"

#include <dfm-base/utils/fileutils.h>
#include <dfm-base/dfm_base_global.h>

#include <QFileInfo>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QFile>

#include <cerrno>
#include <cstring>
#include <algorithm>

#include <sys/stat.h>
#include <unistd.h>

inline constexpr int kPerMaxCount = 50;

DFMBASE_USE_NAMESPACE
using namespace dfmplugin_utils;

FileShredWorker::FileShredWorker(QObject *parent)
    : QObject(parent), m_totalFiles(0), m_processedFiles(0), m_shouldStop(false)
{
}

void FileShredWorker::shredFile(const QList<QUrl> &fileList)
{
    m_totalFiles = 0;
    m_processedFiles = 0;
    m_shouldStop = false;

    QStringList regularFiles;
    QStringList directories;

    // 全程收集失败项，单个文件/目录失败不中断整批处理
    QList<FailureInfo> failures;

    // Phase 1: File statistics (0-1% progress)
    emit progressUpdated(0, tr("Analyzing files..."));

    for (const auto &file : fileList) {
        if (m_shouldStop) {
            emit finished(false, tr("Operation cancelled"));
            return;
        }

        const auto &localFile = file.toLocalFile();

        switch (classifyPath(localFile)) {
        case EntryKind::Directory:
            directories << localFile;
            m_totalFiles += countFilesInDirectory(localFile);
            break;
        case EntryKind::Regular:
            regularFiles << localFile;
            m_totalFiles++;
            break;
        case EntryKind::Symlink:
        case EntryKind::Special: {
            // 符号链接只删链接本身（不碰源文件）；管道/套接字/设备没有可覆盖
            // 的数据区，unlink 才是正确的删除语义，不能交给 shred。
            QString reason;
            if (!removeSpecialFile(localFile, &reason))
                failures.append({ localFile, reason });
            break;
        }
        }
    }

    fmInfo() << "Total files to shred: " << m_totalFiles;
    emit progressUpdated(1, tr("Starting file shredding..."));

    // Phase 2: File shredding (1-100% progress)
    if (!regularFiles.isEmpty())
        executeShredCommandBatch(regularFiles, failures);

    // Process directories
    for (const QString &dir : directories) {
        if (m_shouldStop) {
            emit finished(false, tr("Operation cancelled"));
            return;
        }

        processDirectory(dir, failures);
    }

    if (!failures.isEmpty()) {
        fmWarning() << "Shred finished with" << failures.size() << "failure(s)";
        emit finished(false, formatFailures(failures));
        return;
    }

    emit finished(true, tr("All files have been successfully shredded"));
}

void FileShredWorker::stop()
{
    m_shouldStop = true;
}

int FileShredWorker::countFilesInDirectory(const QString &dirPath)
{
    int count = 0;
    QDir dir(dirPath);

    // Use QDir::Hidden flag to include hidden files and directories
    QFileInfoList entries = dir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);

    for (const QFileInfo &entry : entries) {
        if (entry.isSymLink()) {
            count++;
        } else if (entry.isDir()) {
            count += countFilesInDirectory(entry.absoluteFilePath());
            count++;
        } else {
            count++;
        }
    }

    return count;
}

void FileShredWorker::processDirectory(const QString &dirPath, QList<FailureInfo> &failures)
{
    if (m_shouldStop)
        return;

    QDir dir(dirPath);
    // Use QDir::Hidden and QDir::System flags to include hidden and system files
    QFileInfoList entries = dir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);

    // Collect regular files and hidden files paths
    QStringList filesToShred;
    QStringList dirsToProcess;

    for (const QFileInfo &entry : entries) {
        if (m_shouldStop)
            return;

        const QString entryPath = entry.absoluteFilePath();

        switch (classifyPath(entryPath)) {
        case EntryKind::Directory:
            dirsToProcess << entryPath;
            break;
        case EntryKind::Regular:
            filesToShred << entryPath;
            break;
        case EntryKind::Symlink:
        case EntryKind::Special: {
            // 同 shredFile：符号链接与特殊文件的删除语义是 unlink
            QString reason;
            if (!removeSpecialFile(entryPath, &reason))
                failures.append({ entryPath, reason });
            break;
        }
        }
    }

    // Process files in batch first
    if (!filesToShred.isEmpty())
        executeShredCommandBatch(filesToShred, failures);

    // Recursively process subdirectories
    for (const QString &subDir : dirsToProcess) {
        if (m_shouldStop)
            return;

        processDirectory(subDir, failures);
    }

    // Finally remove the current directory。目录非空说明其中还有没删掉的条目，
    // 此时 rmdir 会失败，用 strerror 记录原因而不是静默忽略。
    // 不引入新的翻译词条：原因直接取系统本地化后的错误描述。
    if (!dir.rmdir(dirPath)) {
        const QByteArray nativePath = dirPath.toLocal8Bit();
        errno = 0;
        if (::rmdir(nativePath.constData()) != 0)
            failures.append({ dirPath, QString::fromLocal8Bit(strerror(errno)) });
        // 第二次 rmdir 反而成功说明只是瞬时状态（如刚被外部清理），不算失败
    }
}

void FileShredWorker::executeShredCommandBatch(const QStringList &filePaths, QList<FailureInfo> &failures)
{
    if (filePaths.isEmpty())
        return;

    int offset = 0;
    while (offset < filePaths.count()) {
        if (m_shouldStop)
            return;

        const auto &subFileList = filePaths.mid(offset, kPerMaxCount);
        offset += kPerMaxCount;

        QStringList args;
        args << "-u"
             << "-f"
             << "-v"
             << "-n"
             << "3";
        args.append(subFileList);

        QProcess process;

        // shred 的进度与错误都写在 stderr 上，无法按流区分，只能解析文本。
        // 为了让解析不依赖用户系统的语言设置，这里固定为 C.UTF-8：
        // - 消息是英文，不受是否安装中文语言包影响；
        // - 字符集是 UTF-8，非 ASCII 文件名不会被 shred 转义成 ''$'\344...''。
        // C.UTF-8 由 libc-bin 提供（Essential 包，随 glibc 2.35+ 内置），
        // 目标系统上必定存在。
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("LC_ALL", "C.UTF-8");
        process.setProcessEnvironment(env);

        process.start("shred", args);

        if (!process.waitForStarted()) {
            fmWarning() << "Failed to start shred command for batch operation" << process.error();
            // 整批都没跑起来，把这一批全部记为失败，避免"报错但不知道是哪些文件"
            for (const QString &path : subFileList)
                failures.append({ path, tr("Failed to start shred command") });
            return;
        }

        // 进度只能流式解析：shred 的输出可能被拆成多次 readyRead 到达。
        while (process.state() != QProcess::NotRunning) {
            if (m_shouldStop) {
                process.kill();
                process.waitForFinished(3000);
                return;
            }

            process.waitForReadyRead(100);
            const QString output = QString::fromLocal8Bit(process.readAllStandardError());
            if (output.isEmpty())
                continue;

            parseShredOutput(output);
        }

        // 收尾：把 process 内部缓冲的剩余 stderr 也读出来
        process.readAllStandardError();

        // 判定成败不看 shred 的文字，也不看退出码：实测 shred 在部分文件删除
        // 失败时依然返回 0，而 stderr 的措辞会随 locale 变化，都不可靠。
        // 唯一可靠的事实是「文件是否真的没了」——粉碎的语义就是文件不再存在。
        // 对残留的文件重试一次 unlink，顺手拿到准确的 errno 作为失败原因，
        // 不需要任何文本解析，也不会引入翻译词条。
        for (const QString &path : subFileList) {
            QString reason;
            if (!removeLeftoverFile(path, &reason))
                failures.append({ path, reason });
        }
    }
}

/*!
 * \brief FileShredWorker::removeLeftoverFile 检查某个路径是否已被彻底删除
 *
 * shred 交付的语义是「文件不存在」，而不是「shred 没报错」。这里用 lstat 判断
 * 路径是否还在：
 * - 已不存在：成功；
 * - 还在：失败，再尝试 removeSpecialFile() 取准确的 errno 说明原因。
 *
 * 用 lstat 而不是 QFileInfo::exists()：断链的符号链接 QFileInfo 认为不存在，
 * 但它在文件系统上确实还在，需要按失败处理并由 unlink 报出真实原因。
 *
 * \param reason 失败时写入可直接展示给用户的原因
 * \return 路径已不存在返回 true
 */
bool FileShredWorker::removeLeftoverFile(const QString &path, QString *reason) const
{
    struct stat sb;
    if (lstat(path.toLocal8Bit().constData(), &sb) == -1 && errno == ENOENT)
        return true;

    return removeSpecialFile(path, reason);
}

/*!
 * \brief FileShredWorker::classifyPath 判断一个路径该如何删除
 *
 * 用 lstat() 而不是 stat()：判断的是路径本身，符号链接不跟随到目标，
 * 这样「链接文件源文件不粉碎」的语义才能成立。
 */
FileShredWorker::EntryKind FileShredWorker::classifyPath(const QString &path) const
{
    struct stat sb;
    if (lstat(path.toLocal8Bit().constData(), &sb) == -1) {
        // 路径已经不存在（可能被前一轮删掉了）。按特殊文件处理，
        // 交给 unlink 走一次，失败信息是准确的 ENOTDIR/ENOENT。
        return EntryKind::Special;
    }

    if (S_ISLNK(sb.st_mode))
        return EntryKind::Symlink;
    if (S_ISDIR(sb.st_mode))
        return EntryKind::Directory;
    if (S_ISREG(sb.st_mode))
        return EntryKind::Regular;

    // FIFO / 套接字 / 字符设备 / 块设备 / 其它
    return EntryKind::Special;
}

/*!
 * \brief FileShredWorker::removeSpecialFile 用 unlink 删除符号链接和特殊文件
 *
 * 这类文件没有可覆盖的数据区，shred 的「覆盖写」前提不成立：
 * 对套接字 open() 直接返回 ENXIO（没有那个设备或地址），与权限无关。
 * unlink 才是它们正确的删除语义。
 *
 * \param errOut 失败时写入可直接展示给用户的原因
 * \return 成功返回 true
 */
bool FileShredWorker::removeSpecialFile(const QString &path, QString *errOut) const
{
    if (QFile::remove(path))
        return true;

    // QFile::remove 不给出 errno，这里重新用 unlink 拿一次准确原因
    errno = 0;
    if (::unlink(path.toLocal8Bit().constData()) == 0)
        return true;

    if (errOut)
        *errOut = QString::fromLocal8Bit(strerror(errno));

    return false;
}

/*!
 * \brief FileShredWorker::formatFailures 把失败列表整理成可读文本
 *
 * 每行形如「路径: 原因」，原因一律用 shred 原话，不凭空造「权限不足」。
 * 这里不额外添加「另有 N 项」之类的汇总行：那会引入新的翻译词条，
 * 而弹窗本身就能容纳多条，用户悬停 tooltip 也能看到完整内容。
 */
QString FileShredWorker::formatFailures(const QList<FailureInfo> &failures) const
{
    if (failures.isEmpty())
        return tr("The file has been moved or the process has exited");

    QStringList lines;
    for (const auto &failure : failures)
        lines << QStringLiteral("%1: %2").arg(failure.path, failure.reason);

    return lines.join(QLatin1Char('\n'));
}

void FileShredWorker::parseShredOutput(const QString &output)
{
    if (output.isEmpty())
        return;

    // shred 每完成一个文件会打印 "shred: <path>: removed"；只匹配以它结尾的行，
    // 不会误命中 "renamed to ..."。
    int deletedCount = output.count(QStringLiteral(": removed"));
    if (deletedCount > 0) {
        m_processedFiles += deletedCount;
    }

    // 路径段必须排除 ":" 与换行：shred 每轮都会打印一行 "shred: <path>: pass N/M"，
    // 一次 readyRead 里可能同时到达多行。若允许跨行，贪婪匹配会吞掉整段输出，
    // 弹窗里「正在粉碎 xxx」就会显示成一串拼接的垃圾路径。
    // shred 固定在 C.UTF-8 下运行（见 executeShredCommandBatch），输出是英文。
    static QRegularExpression infoReg(R"(shred:\s*([^:\r\n]+):\s*pass\s*(\d+)\s*/\s*(\d+)\s*\(random\)\.\.\.((?:[\.\d]+[GM]iB/[\.\d]+[GM]iB\s*)?(\d+)?%)?)");
    auto match = infoReg.match(output);
    if (!match.hasMatch()) {
        static QRegularExpression rmReg(R"(shred:\s*([^:\r\n]+):\s*removing)");
        match = rmReg.match(output);
        if (match.hasMatch()) {
            int value = qMin(99, 1 + (m_processedFiles * 99 / m_totalFiles));
            const auto &path = match.captured(1).trimmed();
            emit progressUpdated(value, path.section('/', -1, -1));
        }
        return;
    }

    // Extract information from regex capture groups
    QString filePath = match.captured(1).trimmed();   // Add trimmed() to remove possible whitespace
    int currentPass = match.captured(2).toInt();
    int totalPasses = match.captured(3).toInt();

    // Get filename
    QFileInfo fileInfo(filePath);
    QString currentFile = fileInfo.fileName();
    m_currentFileName = currentFile;

    fmDebug() << "Extracted file path: " << filePath;
    int totalProgress = 0;

    // If total files is 1, it's single file mode
    if (m_totalFiles == 1) {
        // Get progress percentage
        int currentPassProgress = match.captured(5).isEmpty() ? 0 : match.captured(5).toInt();

        if (!match.captured(4).isEmpty()) {
            // Large file format, use detailed progress
            // Calculate overall progress of single file
            double fileProgress = ((currentPass - 1) * 100.0 / totalPasses)   // Progress of completed passes
                    + (currentPassProgress / 100.0) * (100.0 / totalPasses);   // Progress of current pass
            totalProgress = static_cast<int>(fileProgress);
        } else {
            // Small file format, calculate only based on current pass
            totalProgress = ((currentPass - 1) * 100) / totalPasses;
        }

        if (!match.captured(4).isEmpty()) {
            fmDebug() << "\n    - Size info: " << match.captured(4).toStdString();
        }

        fmDebug() << "\n    - Total progress: " << totalProgress << "%";
    } else {
        totalProgress = calculateProgress(m_processedFiles, m_totalFiles,
                                          ((currentPass - 1) * 100) / totalPasses);

        fmDebug() << "Multi-file progress details:"
                  << "\n    - Current file: " << currentFile
                  << "\n    - Processed files: " << m_processedFiles
                  << "\n    - Total files: " << m_totalFiles
                  << "\n    - Total progress: " << totalProgress << "%";
    }

    totalProgress = std::min(totalProgress, 99);
    emit progressUpdated(totalProgress, currentFile);
}

int FileShredWorker::calculateProgress(int processedFiles, int totalFiles, int currentFileProgress)
{
    if (totalFiles <= 0) return 0;

    // Statistics phase takes 1%, shredding takes 99%
    int baseProgress = 1 + (processedFiles * 99 / totalFiles);

    // Add current file progress contribution
    if (currentFileProgress > 0 && totalFiles > 0) {
        int currentFileContribution = (90 / totalFiles) * (currentFileProgress / 100);
        baseProgress += currentFileContribution;
    }

    return std::min(baseProgress, 99);
}
