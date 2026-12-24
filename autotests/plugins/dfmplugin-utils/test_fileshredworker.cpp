// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "stubext.h"

#include <QSignalSpy>
#include <QProcess>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QUrl>

#include <gtest/gtest.h>

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

// 需要直接校验「文件是否真的被删掉」的判定、失败文本格式化等内部逻辑
#define private public
#include "plugins/common/dfmplugin-utils/shred/fileshredworker.h"
#undef private

using namespace dfmplugin_utils;

namespace {

/*! 创建一个真实的 unix 域套接字文件，返回路径；失败返回空串 */
QString createUnixSocket(const QString &path)
{
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return QString();

    struct sockaddr_un addr;
    ::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;

    const QByteArray nativePath = QFile::encodeName(path);
    if (nativePath.size() >= static_cast<int>(sizeof(addr.sun_path))) {
        ::close(fd);
        return QString();
    }
    ::memcpy(addr.sun_path, nativePath.constData(), nativePath.size());

    const bool ok = ::bind(fd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) == 0;
    ::close(fd);   // 关掉 fd 后套接字文件仍留在文件系统上，正是本次要处理的场景

    return ok ? path : QString();
}

}   // namespace

class UT_FileShredWorker : public testing::Test
{
protected:
    void SetUp() override
    {
        worker = new FileShredWorker();
    }

    void TearDown() override
    {
        delete worker;
        worker = nullptr;
        stub.clear();
        m_startCalls = 0;
    }

    /*! 只统计 shred 进程启动次数（不真正执行 shred） */
    void installShredStartCounter()
    {
        m_startCalls = 0;
        stub.set_lamda(static_cast<void (QProcess::*)(const QString &, const QStringList &, QIODevice::OpenMode)>(&QProcess::start),
                       [this](QProcess *, const QString &, const QStringList &, QIODevice::OpenMode) {
                           __DBG_STUB_INVOKE__
                           ++m_startCalls;
                       });
        stub.set_lamda(ADDR(QProcess, waitForStarted), []() {
            __DBG_STUB_INVOKE__
            return true;
        });
        stub.set_lamda(static_cast<QProcess::ProcessState (QProcess::*)() const>(&QProcess::state),
                       []() -> QProcess::ProcessState {
                           __DBG_STUB_INVOKE__
                           return QProcess::NotRunning;
                       });
        stub.set_lamda(static_cast<int (QProcess::*)() const>(&QProcess::exitCode),
                       []() -> int {
                           __DBG_STUB_INVOKE__
                           return 0;
                       });
    }

    FileShredWorker *worker { nullptr };
    int m_startCalls { 0 };
    stub_ext::StubExt stub;
};

TEST_F(UT_FileShredWorker, Constructor_InitializesMembers)
{
    EXPECT_NE(worker, nullptr);
}

TEST_F(UT_FileShredWorker, stop_SetsShouldStopFlag)
{
    worker->stop();
}

TEST_F(UT_FileShredWorker, shredFile_EmptyList_EmitsFinished)
{
    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);
    QSignalSpy progressSpy(worker, &FileShredWorker::progressUpdated);

    worker->shredFile(QList<QUrl>());

    EXPECT_GE(progressSpy.count(), 1);
    EXPECT_EQ(finishedSpy.count(), 1);

    if (finishedSpy.count() > 0) {
        QList<QVariant> args = finishedSpy.takeFirst();
        EXPECT_TRUE(args.at(0).toBool());
    }
}

TEST_F(UT_FileShredWorker, shredFile_StopRequested_EmitsCancelled)
{
    worker->stop();

    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);

    worker->shredFile({ QUrl::fromLocalFile("/tmp/test.txt") });

    EXPECT_EQ(finishedSpy.count(), 1);

    if (finishedSpy.count() > 0) {
        QList<QVariant> args = finishedSpy.takeFirst();
        EXPECT_FALSE(args.at(0).toBool());
    }
}

// 符号链接的处理语义是「只删链接本身，不碰源文件」，因此判定必须用 lstat 而不是 stat
TEST_F(UT_FileShredWorker, shredFile_SymLink_RemovesLinkOnly)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    const QString target = tempDir.filePath("target.txt");
    const QString link = tempDir.filePath("link.txt");
    {
        QFile f(target);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("payload");
    }
    ASSERT_TRUE(QFile::link(target, link));

    int startCalls = 0;
    stub.set_lamda(static_cast<void (QProcess::*)(const QString &, const QStringList &, QIODevice::OpenMode)>(&QProcess::start),
                   [&startCalls](QProcess *, const QString &, const QStringList &, QIODevice::OpenMode) {
                       __DBG_STUB_INVOKE__
                       ++startCalls;
                   });

    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);
    worker->shredFile({ QUrl::fromLocalFile(link) });

    EXPECT_EQ(startCalls, 0);          // 符号链接不该交给 shred
    EXPECT_FALSE(QFile::exists(link)); // 链接本身被删掉
    EXPECT_TRUE(QFile::exists(target));// 源文件必须还在
    ASSERT_EQ(finishedSpy.count(), 1);
    EXPECT_TRUE(finishedSpy.takeFirst().at(0).toBool());
}

TEST_F(UT_FileShredWorker, shredFile_ProcessStartFailed_EmitsFailure)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    const QString path = tempDir.filePath("normal.txt");
    {
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("payload");
    }

    stub.set_lamda(ADDR(QProcess, waitForStarted),
                   [](QProcess *, int) -> bool {
                       __DBG_STUB_INVOKE__
                       return false;
                   });

    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);

    worker->shredFile({ QUrl::fromLocalFile(path) });

    EXPECT_EQ(finishedSpy.count(), 1);

    if (finishedSpy.count() > 0) {
        QList<QVariant> args = finishedSpy.takeFirst();
        EXPECT_FALSE(args.at(0).toBool());
    }
}


// ===================== PMS sev-2 regression additions =====================

// PMS:333321 大批量文件粉碎时 shred 命令按 kPerMaxCount=50 分批执行，120 个文件应产生 3 次 QProcess::start
TEST_F(UT_FileShredWorker, BUG333321_ShredFile_ManyFiles_BatchesIntoGroupsOf50)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    // 必须是真实存在的普通文件：判定走 lstat()，不存在的路径会被归为特殊文件而不进 shred。
    const int kTotal = 120;
    QList<QUrl> urls;
    for (int i = 0; i < kTotal; ++i) {
        const QString path = tempDir.filePath(QString("shred-%1.dat").arg(i));
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        urls << QUrl::fromLocalFile(path);
    }

    installShredStartCounter();
    worker->shredFile(urls);

    // 修复前不分批，start 只被调用 1 次；修复后 ceil(120/50)=3 次
    EXPECT_EQ(m_startCalls, 3);
}

// PMS:333321 恰好 50 个文件边界情况下只应启动 1 个 shred 进程
TEST_F(UT_FileShredWorker, BUG333321_ShredFile_Exactly50Files_SingleBatch)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    QList<QUrl> urls;
    for (int i = 0; i < 50; ++i) {
        const QString path = tempDir.filePath(QString("edge-%1.dat").arg(i));
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("x");
        f.close();
        urls << QUrl::fromLocalFile(path);
    }

    installShredStartCounter();
    worker->shredFile(urls);

    EXPECT_EQ(m_startCalls, 1);
}


// ===================== PMS:347445 粉碎失败原因定位 =====================
//
// 原始现象：全选一批文件粉碎，其中某个文件因权限原因没删掉，弹窗提示「权限不足」，
// 但提示里的路径在文件系统上根本找不到。
//
// 根因是三处叠加：
// 1. 套接字/管道/设备文件被当成普通文件交给 shred，open() 直接 ENXIO，与权限无关；
// 2. stderr 用 `shred:\s*([^：]+)` 做跨行贪婪匹配（只排除了全角冒号），
//    把整段多行输出吞成一条，取到的是「第一个出现过的路径」——那往往是已经粉碎
//    成功的文件，于是弹窗里的路径不存在；
// 3. 只认「无法以写模式打开」，而真正的权限错误词条是「删除失败: 权限不够」，被漏掉。
//
// 另外部分失败此前会被当成整体成功，用户看不到任何提示。
//
// 最终修法不解析 shred 的措辞，也不依赖退出码（实测部分文件删除失败时退出码仍为 0），
// 而是直接检查文件是否真的不在了：粉碎的语义就是「文件不再存在」。

// 套接字文件 open() 返回 ENXIO，shred 的「覆盖写」前提不成立，应走 unlink 且不启动 shred
TEST_F(UT_FileShredWorker, BUG347445_ShredFile_SocketFile_UnlinksInsteadOfShredding)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    const QString sockPath = tempDir.filePath("srv.sock");
    ASSERT_FALSE(createUnixSocket(sockPath).isEmpty());
    ASSERT_TRUE(QFile::exists(sockPath));

    installShredStartCounter();

    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);
    worker->shredFile({ QUrl::fromLocalFile(sockPath) });

    EXPECT_EQ(m_startCalls, 0);        // 不能交给 shred
    EXPECT_FALSE(QFile::exists(sockPath));

    ASSERT_EQ(finishedSpy.count(), 1);
    EXPECT_TRUE(finishedSpy.takeFirst().at(0).toBool());
}

// 路径已经不存在 → 判定为成功，且不再触碰文件系统
TEST_F(UT_FileShredWorker, BUG347445_RemoveLeftoverFile_MissingPath_IsSuccess)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    const QString missing = tempDir.filePath("already-gone.txt");
    ASSERT_FALSE(QFile::exists(missing));

    QString reason;
    EXPECT_TRUE(worker->removeLeftoverFile(missing, &reason));
    EXPECT_TRUE(reason.isEmpty());
}

// 残留的普通文件 → 判定为失败，原因就是 unlink 报出的 errno，不写死任何文案
TEST_F(UT_FileShredWorker, BUG347445_RemoveLeftoverFile_LeftoverFile_ReportsRealReason)
{
    if (::geteuid() == 0)
        GTEST_SKIP() << "running as root: read-only directory does not block unlink";

    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    // 只读目录（不可写）→ 目录内的文件无法被 unlink
    const QString lockedDir = tempDir.filePath("ro");
    ASSERT_TRUE(QDir().mkpath(lockedDir));
    const QString locked = lockedDir + QStringLiteral("/locked.txt");
    {
        QFile f(locked);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("payload");
    }
    ASSERT_EQ(::chmod(QFile::encodeName(lockedDir).constData(), 0555), 0);

    QString reason;
    const bool ok = worker->removeLeftoverFile(locked, &reason);

    const bool stillThere = QFile::exists(locked);

    // 恢复权限，保证 QTemporaryDir 能清理干净
    ::chmod(QFile::encodeName(lockedDir).constData(), 0755);

    EXPECT_FALSE(ok);
    EXPECT_TRUE(stillThere);
    // 原因来自 strerror(errno)，不是代码里拼的固定文案
    EXPECT_EQ(reason, QString::fromLocal8Bit(strerror(EACCES)));
}

// 失败原因一律用系统给出的原话逐条列出，不写死「权限不足」，
// 也不额外拼汇总行（那会引入新的翻译词条）
TEST_F(UT_FileShredWorker, BUG347445_FormatFailures_KeepsRealReasonsPerEntry)
{
    // 用哨兵串代表"系统给出的真实原因"，而不是 strerror(EACCES)：C/POSIX locale
    // 下 strerror(EACCES) 本身就是 "Permission denied"，与下方"不得出现固定文案
    // Permission denied"的断言自相矛盾（#1175 容器实测假失败；集群 zh_CN 下
    // strerror 返回中文才碰巧通过）。formatFailures 的契约是逐条原样透传原因，
    // 哨兵串同样能验证这一点，且与 locale 无关。
    const QString realReason = QStringLiteral("ut-real-reason-errno-%1").arg(EACCES);

    QList<FileShredWorker::FailureInfo> failures;
    for (int i = 0; i < 5; ++i)
        failures.append({ QStringLiteral("/tmp/f%1").arg(i), realReason });

    const QString text = worker->formatFailures(failures);
    const QStringList lines = text.split(QLatin1Char('\n'));

    EXPECT_EQ(lines.size(), 5);   // 每条失败一行，没有额外的汇总行
    EXPECT_TRUE(lines.first().contains(QStringLiteral("/tmp/f0")));
    EXPECT_TRUE(lines.first().contains(realReason));
    EXPECT_TRUE(lines.last().contains(QStringLiteral("/tmp/f4")));
    // 每条失败都带各自的真实原因，逐条透传不丢失
    for (const QString &line : lines)
        EXPECT_TRUE(line.contains(realReason)) << line.toStdString();

    // 不允许再凭空造「Permission denied」之类的固定文案
    EXPECT_FALSE(text.contains(QStringLiteral("Permission denied")));
}

// 部分失败必须报失败，且失败的条目不能中断其余文件的处理
TEST_F(UT_FileShredWorker, BUG347445_PartialFailure_ReportsFailureAndKeepsProcessing)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    const QString existing = tempDir.filePath("ok.txt");
    {
        QFile f(existing);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("payload");
    }

    // 不存在的路径：lstat 失败 → 归为特殊文件 → unlink 必失败（没有那个文件或目录）
    const QString missing = tempDir.filePath("already-gone.txt");
    ASSERT_FALSE(QFile::exists(missing));

    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);
    worker->shredFile({ QUrl::fromLocalFile(missing), QUrl::fromLocalFile(existing) });

    // 正常的那个文件照常被粉碎，说明失败项没有中断整批处理
    EXPECT_FALSE(QFile::exists(existing));

    ASSERT_EQ(finishedSpy.count(), 1);
    const QList<QVariant> args = finishedSpy.takeFirst();
    EXPECT_FALSE(args.at(0).toBool());                                  // 部分失败 → 报失败
    EXPECT_TRUE(args.at(1).toString().contains(QStringLiteral("already-gone.txt")));
}

// 进度解析的路径捕获同样不能跨行：一次 readAllStandardError 里可能有多行，
// 贪婪匹配会把整段输出吞成「文件名」，弹窗里就会显示成一串拼接的垃圾。
//
// 这里刻意用英文消息：shred 固定在 LC_ALL=C.UTF-8 下运行（见 executeShredCommandBatch），
// 输出语言不随用户系统变化，解析也就不必依赖任何本地化词条。
TEST_F(UT_FileShredWorker, BUG347445_ParseShredOutput_MultiLine_KeepsSingleFileName)
{
    worker->m_totalFiles = 1;
    worker->m_processedFiles = 0;

    const QString output =
            QStringLiteral("shred: /tmp/pass/a.txt: pass 1/3 (random)...\n"
                           "shred: /tmp/pass/a.txt: pass 2/3 (random)...\n");

    QSignalSpy progressSpy(worker, &FileShredWorker::progressUpdated);
    worker->parseShredOutput(output);

    ASSERT_GE(progressSpy.count(), 1);
    const QString shownName = progressSpy.last().at(1).toString();
    EXPECT_EQ(shownName, QStringLiteral("a.txt"));
    EXPECT_FALSE(shownName.contains(QLatin1Char('\n')));
    EXPECT_FALSE(shownName.contains(QStringLiteral("shred")));
}

// "removed" 行的出现次数决定已处理文件数；"removing" 行只用于推进当前文件名。
// 两者都要能在英文（C.UTF-8）输出下被识别，不依赖任何本地化词条。
TEST_F(UT_FileShredWorker, BUG347445_ParseShredOutput_RemovingLine_AdvancesProgress)
{
    worker->m_totalFiles = 4;
    worker->m_processedFiles = 0;

    QSignalSpy progressSpy(worker, &FileShredWorker::progressUpdated);

    // 只有 removed/removing、没有 pass 行时走第二个分支
    worker->parseShredOutput(
            QStringLiteral("shred: /tmp/pass/a.txt: removed\n"
                           "shred: /tmp/pass/b.txt: removing\n"));

    EXPECT_EQ(worker->m_processedFiles, 1);   // 只数 "removed"，不数 "removing"
    ASSERT_GE(progressSpy.count(), 1);
    EXPECT_EQ(progressSpy.last().at(1).toString(), QStringLiteral("b.txt"));
    EXPECT_GT(progressSpy.last().at(0).toInt(), 1);   // 已过统计阶段
}

// 端到端：中文/空格/单引号文件名必须能真的粉碎掉。
// LC_ALL=C 会把这类名字转义成 ''$'\344...''，导致解析出来的路径对不上文件，这里守住这一点。
TEST_F(UT_FileShredWorker, BUG347445_ShredFile_NonAsciiNames_ReallyRemoved)
{
    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    const QStringList names {
        QStringLiteral("中文 文件.txt"),
        QStringLiteral("名字带 空格 .dat"),
        QStringLiteral("quote'inside.txt"),
    };

    QList<QUrl> urls;
    for (const QString &name : names) {
        const QString path = tempDir.filePath(name);
        QFile f(path);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("payload");
        f.close();
        urls << QUrl::fromLocalFile(path);
    }

    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);
    worker->shredFile(urls);

    for (const QString &name : names)
        EXPECT_FALSE(QFile::exists(tempDir.filePath(name))) << name.toStdString();

    ASSERT_EQ(finishedSpy.count(), 1);
    EXPECT_TRUE(finishedSpy.takeFirst().at(0).toBool());
}

// 端到端：真实权限失败必须被上报，且报出的就是那条真的没删掉的路径
TEST_F(UT_FileShredWorker, BUG347445_ShredFile_RealPermissionFailure_ReportsExactPath)
{
    if (::geteuid() == 0)
        GTEST_SKIP() << "running as root: read-only directory does not block unlink";

    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());

    const QString lockedDir = tempDir.filePath("ro");
    ASSERT_TRUE(QDir().mkpath(lockedDir));
    const QString locked = lockedDir + QStringLiteral("/locked.txt");
    {
        QFile f(locked);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("payload");
    }
    ASSERT_TRUE(QFile::exists(locked));
    ASSERT_EQ(::chmod(QFile::encodeName(lockedDir).constData(), 0555), 0);

    // 同批还有一个正常文件，用来确认失败项不会中断其余处理
    const QString normal = tempDir.filePath("normal.txt");
    {
        QFile f(normal);
        ASSERT_TRUE(f.open(QIODevice::WriteOnly));
        f.write("payload");
    }

    QSignalSpy finishedSpy(worker, &FileShredWorker::finished);
    worker->shredFile({ QUrl::fromLocalFile(locked), QUrl::fromLocalFile(normal) });

    const bool stillThere = QFile::exists(locked);
    const bool normalGone = !QFile::exists(normal);

    // 恢复权限，保证 QTemporaryDir 能清理干净
    ::chmod(QFile::encodeName(lockedDir).constData(), 0755);

    ASSERT_TRUE(stillThere) << "shred should not have been able to remove the file";
    EXPECT_TRUE(normalGone);   // 失败项没中断后续文件

    ASSERT_EQ(finishedSpy.count(), 1);
    const QList<QVariant> args = finishedSpy.takeFirst();
    EXPECT_FALSE(args.at(0).toBool());   // 部分失败 → 报失败
    EXPECT_TRUE(args.at(1).toString().contains(locked))
            << args.at(1).toString().toStdString();
    // 弹窗里只该出现真正失败的那条路径，不该把成功的文件也列进去
    EXPECT_FALSE(args.at(1).toString().contains(normal));
}
