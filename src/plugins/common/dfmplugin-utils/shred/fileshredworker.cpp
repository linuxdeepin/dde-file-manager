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

        // Set fixed Chinese environment
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("LANG", "zh_CN.UTF-8");
        env.insert("LC_ALL", "zh_CN.UTF-8");
        env.insert("LANGUAGE", "zh_CN:zh");
        process.setProcessEnvironment(env);

        process.start("shred", args);

        if (!process.waitForStarted()) {
            fmWarning() << "Failed to start shred command for batch operation" << process.error();
            // 整批都没跑起来，把这一批全部记为失败，避免"报错但不知道是哪些文件"
            for (const QString &path : subFileList)
                failures.append({ path, tr("Failed to start shred command") });
            return;
        }

        // 累积 stderr：shred 的多行输出可能被拆成多次 readyRead 到达，
        // 单次 readAllStandardError() 拿到的是片段，逐行解析必须先拼完整。
        QString stderrBuffer;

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

            stderrBuffer += output;

            // 进度解析仍是流式的；失败路径统一在批次结束后从完整 stderr 解析，
            // 避免同一行被拆到两次 read 里导致正则漏匹配。
            parseShredOutput(output);
        }

        // 收尾：把 process 内部缓冲的剩余 stderr 也读出来
        stderrBuffer += QString::fromLocal8Bit(process.readAllStandardError());

        if (process.exitCode() != 0) {
            const int before = failures.size();
            collectFailuresFromStderr(stderrBuffer, failures);

            // 退出码非 0 但没解析出具体文件时（例如 shred 自身异常退出），
            // 至少把整批路径记下来，保证用户知道哪些文件没处理成功。
            // 复用手上已有的「粉碎失败」文案，不新增翻译词条。
            if (failures.size() == before) {
                for (const QString &path : subFileList)
                    failures.append({ path, tr("Failed to start shred command") });
            }

            fmWarning() << "Batch shred command failed, exit code:" << process.exitCode();
        }
    }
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
 * \brief FileShredWorker::collectFailuresFromStderr 从完整 stderr 中解析失败项
 *
 * shred 的失败信息形如（实测）：
 *   shred: /path/to/socket: 无法以写模式打开: 没有那个设备或地址
 *   shred: /path/to/file: 删除失败: 权限不够
 *   shred: /path/to/missing: 无法以写模式打开: 没有那个文件或目录
 *
 * 注意两点：
 * 1. 必须逐行匹配。早期实现用 [^：]+ 做跨行贪婪匹配，只排除了全角冒号，
 *    结果把整段多行输出吞成一条，取到的是「第一个出现过的路径」——那往往是
 *    已经粉碎成功的文件，于是弹窗提示的路径根本不存在，用户无从查找。
 * 2. 不能只匹配「无法以写模式打开」。真正的权限错误是「删除失败: 权限不够」，
 *    只认前者会漏掉它，也是「提示权限不足却找不到文件」的成因之一。
 */
void FileShredWorker::collectFailuresFromStderr(const QString &output, QList<FailureInfo> &failures) const
{
    if (output.isEmpty())
        return;

    // 逐行匹配：路径用非贪婪 .+? 限定在半角冒号之前，且不跨行
    static const QRegularExpression failureRx(
            QStringLiteral(R"(^shred:\s*(.+?):\s*(无法以写模式打开|删除失败|无法打开|无法删除|无法重命名|无法获取)(.*)$)"));

    const QStringList lines = output.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty() || !line.contains(QStringLiteral("shred:")))
            continue;

        const auto match = failureRx.match(line);
        if (!match.hasMatch())
            continue;

        FailureInfo info;
        info.path = match.captured(1).trimmed();
        info.reason = (match.captured(2) + match.captured(3)).trimmed();
        info.reason.remove(QRegularExpression(QStringLiteral(R"(^[:：\s]+)")));

        if (info.path.isEmpty())
            continue;

        // 同一路径可能被重复报告（shred 每轮都可能失败），去重
        const bool duplicated = std::any_of(failures.cbegin(), failures.cend(),
                                            [&info](const FailureInfo &f) { return f.path == info.path; });
        if (!duplicated)
            failures.append(info);
    }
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

    QString logOutput = output.trimmed();
    int deletedCount = output.count("已删除");
    if (deletedCount > 0) {
        m_processedFiles += deletedCount;
    }

    // Modified regex to more accurately match shred output format
    // 路径段必须排除 \r\n：shred 每轮都会打印一行「shred: <path>: 第 N 次...」，
    // 一次 readyRead 里可能同时到达多行。若允许 . 跨行，贪婪匹配会吞掉整段输出，
    // 弹窗里「正在粉碎 xxx」就会显示成一串拼接的垃圾路径。
    static QRegularExpression infoReg(R"(shred:\s*([^：\r\n]+):\s*第\s*(\d+)\s*次，共\s*(\d+)\s*次\s*\(random\)\.\.\.((?:[\.\d]+[GM]iB/[\.\d]+[GM]iB\s*)?(\d+)?%)?)");
    auto match = infoReg.match(output);
    if (!match.hasMatch()) {
        static QRegularExpression rmReg(R"(shred: ([^:\r\n]+): 正在删除)");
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
