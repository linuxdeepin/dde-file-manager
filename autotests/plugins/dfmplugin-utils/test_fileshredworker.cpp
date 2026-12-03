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
#include <sys/un.h>
#include <unistd.h>

// 需要直接校验 stderr 解析（多行输出、真实权限错误词条）和失败文本格式化等内部逻辑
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

// 多行 stderr 必须逐行解析，取到的应是真正失败的路径，而不是第一个成功的文件
TEST_F(UT_FileShredWorker, BUG347445_CollectFailures_MultiLineOutput_ExtractsRealFailingPath)
{
    const QString stderrOutput =
            QStringLiteral("shred: /tmp/ok/a.txt: 第 1 次，共 3 次 (random)...\n"
                           "shred: /tmp/ok/a.txt: 正在删除\n"
                           "shred: /tmp/protected/srv.sock: 无法以写模式打开: 没有那个设备或地址\n");

    QList<FileShredWorker::FailureInfo> failures;
    worker->collectFailuresFromStderr(stderrOutput, failures);

    ASSERT_EQ(failures.size(), 1);
    EXPECT_EQ(failures.first().path, QStringLiteral("/tmp/protected/srv.sock"));
    EXPECT_TRUE(failures.first().reason.contains(QStringLiteral("没有那个设备或地址")));
}

// 真实的权限错误词条是「删除失败: 权限不够」，只匹配「无法以写模式打开」会漏掉它
TEST_F(UT_FileShredWorker, BUG347445_CollectFailures_PermissionDeniedWordIsCaptured)
{
    const QString stderrOutput =
            QStringLiteral("shred: /tmp/ro/locked.txt: 删除失败: 权限不够\n");

    QList<FileShredWorker::FailureInfo> failures;
    worker->collectFailuresFromStderr(stderrOutput, failures);

    ASSERT_EQ(failures.size(), 1);
    EXPECT_EQ(failures.first().path, QStringLiteral("/tmp/ro/locked.txt"));
    EXPECT_TRUE(failures.first().reason.contains(QStringLiteral("权限不够")));
}

// 同一路径被 shred 重复报告时只保留一条
TEST_F(UT_FileShredWorker, BUG347445_CollectFailures_DuplicatedPath_KeepsOneEntry)
{
    const QString stderrOutput =
            QStringLiteral("shred: /tmp/ro/locked.txt: 删除失败: 权限不够\n"
                           "shred: /tmp/ro/locked.txt: 删除失败: 权限不够\n");

    QList<FileShredWorker::FailureInfo> failures;
    worker->collectFailuresFromStderr(stderrOutput, failures);

    EXPECT_EQ(failures.size(), 1);
}

// 失败原因一律用 shred 原话逐条列出，不写死「权限不足」，也不额外拼汇总行（避免新增翻译词条）
TEST_F(UT_FileShredWorker, BUG347445_FormatFailures_KeepsRealReasonsPerEntry)
{
    QList<FileShredWorker::FailureInfo> failures;
    for (int i = 0; i < 5; ++i)
        failures.append({ QStringLiteral("/tmp/f%1").arg(i), QStringLiteral("权限不够") });

    const QString text = worker->formatFailures(failures);
    const QStringList lines = text.split(QLatin1Char('\n'));

    EXPECT_EQ(lines.size(), 5);   // 每条失败一行，没有额外的汇总行
    EXPECT_TRUE(lines.first().contains(QStringLiteral("/tmp/f0")));
    EXPECT_TRUE(lines.first().contains(QStringLiteral("权限不够")));
    EXPECT_TRUE(lines.last().contains(QStringLiteral("/tmp/f4")));

    // 不允许再凭空造「权限不足」之类的固定文案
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
TEST_F(UT_FileShredWorker, BUG347445_ParseShredOutput_MultiLine_KeepsSingleFileName)
{
    worker->m_totalFiles = 1;
    worker->m_processedFiles = 0;

    const QString output =
            QStringLiteral("shred: /tmp/pass/a.txt: 第 1 次，共 3 次 (random)...\n"
                           "shred: /tmp/pass/a.txt: 第 2 次，共 3 次 (random)...\n");

    QSignalSpy progressSpy(worker, &FileShredWorker::progressUpdated);
    worker->parseShredOutput(output);

    ASSERT_GE(progressSpy.count(), 1);
    const QString shownName = progressSpy.last().at(1).toString();
    EXPECT_EQ(shownName, QStringLiteral("a.txt"));
    EXPECT_FALSE(shownName.contains(QLatin1Char('\n')));
    EXPECT_FALSE(shownName.contains(QStringLiteral("shred")));
}
