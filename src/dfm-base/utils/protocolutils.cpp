// SPDX-FileCopyrightText: 2024 - 2026 UnionTech Software Technology Co., Ltd.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "protocolutils.h"

#include "private/protocolutils_p.h"

#include <dfm-base/base/schemefactory.h>
#include <dfm-base/base/device/deviceproxymanager.h>

#include <QDir>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>

#include <libmount.h>
#include <sys/stat.h>

DFMBASE_BEGIN_NAMESPACE

namespace ProtocolUtils {

static QString matchPath(const QUrl &url)
{
    return url.isLocalFile() ? url.toLocalFile() : url.path();
}

static int gvfsPathStart(const QString &path)
{
    static const QString kUserPrefix = QStringLiteral("/run/user/");
    static const QString kUserGvfsPrefix = QStringLiteral("/gvfs/");
    static const QString kRootGvfsPrefix = QStringLiteral("/root/.gvfs/");

    if (path.startsWith(kRootGvfsPrefix))
        return kRootGvfsPrefix.size();

    if (!path.startsWith(kUserPrefix))
        return -1;

    int pos = kUserPrefix.size();
    const int size = path.size();
    while (pos < size && path.at(pos).isDigit())
        ++pos;

    if (pos == kUserPrefix.size() || !path.mid(pos).startsWith(kUserGvfsPrefix))
        return -1;

    return pos + kUserGvfsPrefix.size();
}

static bool isGvfsPath(const QString &path)
{
    return gvfsPathStart(path) >= 0;
}

static bool isGvfsProtocolPath(const QString &path, const QString &protocolPrefix)
{
    const int start = gvfsPathStart(path);
    return start >= 0 && path.mid(start).startsWith(protocolPrefix);
}

/*!
 * \brief ProtocolUtils::gvfsMountRoot
 *
 * Returns the mount root of a GVFS path, i.e. everything up to but excluding the
 * mount spec, e.g.
 *   \c /run/user/1000/gvfs/sftp:host=h,user=u/home/u/doc  ->  \c /run/user/1000/gvfs/sftp:host=h,user=u
 *   \c /root/.gvfs/ftp:host=h/var/www                     ->  \c /root/.gvfs/ftp:host=h
 *
 * An empty string is returned when \a path is not a GVFS path.
 *
 * Used by callers that must map a remote absolute path onto the GVFS mount: the
 * mount point reported by GIO is the mount's default location (for sftp/ftp the
 * login home directory), not the root where the remote '/' is exposed.
 */
QString gvfsMountRoot(const QString &path)
{
    const int specStart = gvfsPathStart(path);
    if (specStart < 0)
        return QString();

    // The mount spec itself must be non-empty: '/run/user/1000/gvfs/' ends right at
    // the prefix, so it carries no mount and therefore has no root.
    if (specStart >= path.size())
        return QString();

    const int specEnd = path.indexOf('/', specStart);
    return specEnd < 0 ? path : path.left(specEnd);
}

static bool isMediaSmbMountPath(const QString &path)
{
    if (!path.startsWith(QStringLiteral("/media/")) && !path.startsWith(QStringLiteral("/run/media/")))
        return false;

    return path.contains(QStringLiteral("/smbmounts"));
}

bool isRemoteFile(const QUrl &url)
{
    if (!url.isValid())
        return false;

    // Fast path: known remote schemes
    const auto &scheme = url.scheme();
    static const QSet<QString> kRemoteSchemes {
        Global::Scheme::kSmb, Global::Scheme::kFtp, Global::Scheme::kSFtp,
        Global::Scheme::kGPhoto, Global::Scheme::kGPhoto2, Global::Scheme::kMtp,
        Global::Scheme::kAfc, Global::Scheme::kDav, Global::Scheme::kDavs,
        Global::Scheme::kNfs
    };
    if (kRemoteSchemes.contains(scheme))
        return true;

    const QString path = matchPath(url);
    return isGvfsPath(path) || isMediaSmbMountPath(path);
}

bool isNetworkFileSystemType(const QString &fsType)
{
    static const QSet<QString> kNetworkFsTypes {
        QStringLiteral("cifs"), QStringLiteral("smb3"), QStringLiteral("smbfs"),
        QStringLiteral("nfs"), QStringLiteral("nfs4"),
        QStringLiteral("afs"), QStringLiteral("coda"), QStringLiteral("9p"),
        QStringLiteral("ceph"), QStringLiteral("cephfs"), QStringLiteral("glusterfs"),
        QStringLiteral("sshfs"), QStringLiteral("fuse.sshfs"),
        QStringLiteral("rclone"), QStringLiteral("fuse.rclone"),
        QStringLiteral("davfs"), QStringLiteral("davfs2"),
        QStringLiteral("fuse.davfs"), QStringLiteral("fuse.davfs2"),
        QStringLiteral("curlftpfs"), QStringLiteral("fuse.curlftpfs"),
        QStringLiteral("s3fs"), QStringLiteral("fuse.s3fs"),
        QStringLiteral("smbnetfs"), QStringLiteral("fuse.smbnetfs"),
        QStringLiteral("webdav"), QStringLiteral("fuse.webdav"),
        QStringLiteral("fuse.gvfsd-fuse")
    };
    return kNetworkFsTypes.contains(fsType.trimmed().toLower());
}

bool isPathOnNetworkMount(const QString &path, const QList<MountEntry> &mounts)
{
    if (path.isEmpty() || mounts.isEmpty())
        return false;

    const QString cleanPath = QDir::cleanPath(path);
    if (!QDir::isAbsolutePath(cleanPath))
        return false;

    int bestLength = -1;
    QString bestFsType;
    for (const MountEntry &entry : mounts) {
        if (entry.mountPoint.isEmpty())
            continue;
        const QString mountPoint = QDir::cleanPath(entry.mountPoint);
        if (!QDir::isAbsolutePath(mountPoint))
            continue;

        const bool matches = mountPoint == QLatin1String("/")
                ? cleanPath.startsWith(QLatin1Char('/'))
                : (cleanPath == mountPoint
                   || cleanPath.startsWith(mountPoint + QLatin1Char('/')));
        if (!matches)
            continue;

        // Longest mount point wins (nested mounts). For stacked mounts at the
        // same point, keep the later mountinfo entry, which is the visible one.
        if (mountPoint.size() >= bestLength) {
            bestLength = mountPoint.size();
            bestFsType = entry.fsType;
        }
    }
    return bestLength >= 0 && isNetworkFileSystemType(bestFsType);
}

namespace {

QList<MountEntry> readMountTable()
{
    QList<MountEntry> entries;
    libmnt_table *table = mnt_new_table();
    libmnt_iter *iter = mnt_new_iter(MNT_ITER_FORWARD);
    if (!table || !iter) {
        if (iter)
            mnt_free_iter(iter);
        if (table)
            mnt_free_table(table);
        return entries;
    }

    if (mnt_table_parse_mtab(table, nullptr) == 0) {
        libmnt_fs *fs = nullptr;
        while (mnt_table_next_fs(table, iter, &fs) == 0) {
            if (!fs)
                continue;
            const char *target = mnt_fs_get_target(fs);
            const char *fsType = mnt_fs_get_fstype(fs);
            if (!target || !fsType || !*target || !*fsType)
                continue;
            entries.append(MountEntry { QDir::cleanPath(QString::fromLocal8Bit(target)),
                                        QString::fromLatin1(fsType) });
        }
    }

    mnt_free_iter(iter);
    mnt_free_table(table);
    return entries;
}

QList<MountEntry> cachedMountTable()
{
    static QMutex mutex;
    static QList<MountEntry> entries;
    static bool loaded = false;
    static time_t mtimeSec = 0;
    static long mtimeNsec = 0;

    struct stat st {};
    const bool hasStat = ::stat("/proc/self/mountinfo", &st) == 0;
    const time_t sec = hasStat ? st.st_mtim.tv_sec : 0;
    const long nsec = hasStat ? st.st_mtim.tv_nsec : 0;

    QMutexLocker locker(&mutex);
    if (hasStat) {
        if (!loaded || sec != mtimeSec || nsec != mtimeNsec) {
            entries = readMountTable();
            loaded = true;
            mtimeSec = sec;
            mtimeNsec = nsec;
        }
    } else if (!loaded) {
        entries = readMountTable();
        loaded = true;
    }
    return entries;
}

}   // namespace

bool isRemoteOrNetworkMount(const QUrl &url)
{
    if (!url.isValid())
        return false;
    if (isRemoteFile(url))
        return true;
    if (!url.isLocalFile())
        return false;

    const QString path = url.toLocalFile();
    if (path.isEmpty())
        return false;
    return isPathOnNetworkMount(path, cachedMountTable());
}

bool isRemoteOrNetworkMountOrContains(const QUrl &url)
{
    if (!url.isValid())
        return false;
    if (isRemoteFile(url))
        return true;
    if (!url.isLocalFile())
        return false;

    const QString rawPath = url.toLocalFile();
    if (rawPath.isEmpty())
        return false;

    const QList<MountEntry> mounts = cachedMountTable();
    const QString path = QDir::cleanPath(rawPath);
    if (isPathOnNetworkMount(path, mounts))
        return true;

    const QString canonical = QFileInfo(path).canonicalFilePath();
    if (!canonical.isEmpty() && canonical != path
        && isPathOnNetworkMount(canonical, mounts)) {
        return true;
    }

    if (path == QLatin1String("/")) {
        return std::any_of(mounts.cbegin(), mounts.cend(), [](const MountEntry &entry) {
            return isNetworkFileSystemType(entry.fsType);
        });
    }

    const QString prefix = path + QLatin1Char('/');
    return std::any_of(mounts.cbegin(), mounts.cend(), [&path, &prefix](const MountEntry &entry) {
        if (!isNetworkFileSystemType(entry.fsType))
            return false;
        const QString mountPoint = QDir::cleanPath(entry.mountPoint);
        return mountPoint == path || mountPoint.startsWith(prefix);
    });
}

bool isMTPFile(const QUrl &url)
{
    if (!url.isValid())
        return false;

    if (url.scheme() == Global::Scheme::kMtp)
        return true;

    return isGvfsProtocolPath(matchPath(url), QStringLiteral("mtp:host"));
}

bool isGphotoFile(const QUrl &url)
{
    if (!url.isValid())
        return false;

    const auto &scheme = url.scheme();
    if (scheme == Global::Scheme::kGPhoto || scheme == Global::Scheme::kGPhoto2)
        return true;

    return isGvfsProtocolPath(matchPath(url), QStringLiteral("gphoto2:host"));
}

bool isFTPFile(const QUrl &url)
{
    if (!url.isValid())
        return false;
    if (url.scheme() == Global::Scheme::kFtp)
        return true;

    const QString path = matchPath(url);
    return isGvfsProtocolPath(path, QStringLiteral("ftp"))
            || isGvfsProtocolPath(path, QStringLiteral("sftp"));
}

bool isSFTPFile(const QUrl &url)
{
    if (!url.isValid())
        return false;
    if (url.scheme() == Global::Scheme::kSFtp)
        return true;

    return isGvfsProtocolPath(matchPath(url), QStringLiteral("sftp"));
}

bool isSMBFile(const QUrl &url)
{
    if (!url.isValid())
        return false;
    if (url.scheme() == Global::Scheme::kSmb)
        return true;
    // TODO(xust) smbmounts path might be changed in the future.
    const QString path = matchPath(url);
    return isGvfsProtocolPath(path, QStringLiteral("smb")) || isMediaSmbMountPath(path);
}

bool isLocalFile(const QUrl &url)
{
    Q_ASSERT(!url.scheme().isEmpty());

    if (!url.isLocalFile())
        return false;
    if (isRemoteFile(url))
        return false;
    if (DevProxyMng->isFileOfExternalBlockMounts(url.path()))
        return false;
    if (DevProxyMng->isFileOfProtocolMounts(url.path()))
        return false;

    return true;
}

bool isNFSFile(const QUrl &url)
{
    if (!url.isValid())
        return false;

    if (url.scheme() == Global::Scheme::kNfs)
        return true;

    return isGvfsProtocolPath(matchPath(url), QStringLiteral("nfs"));
}

bool isDavFile(const QUrl &url)
{
    if (!url.isValid())
        return false;

    if (url.scheme() == Global::Scheme::kDav)
        return true;

    const QString path = matchPath(url);
    return isGvfsProtocolPath(path, QStringLiteral("dav:")) && path.contains(QStringLiteral("ssl=false"));
}

bool isDavsFile(const QUrl &url)
{
    if (!url.isValid())
        return false;

    if (url.scheme() == Global::Scheme::kDavs)
        return true;

    const QString path = matchPath(url);
    return isGvfsProtocolPath(path, QStringLiteral("dav:")) && path.contains(QStringLiteral("ssl=true"));
}

}   // namespace ProtocolUtils

DFMBASE_END_NAMESPACE
