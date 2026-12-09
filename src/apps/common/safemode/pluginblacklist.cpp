// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "pluginblacklist.h"

#include "config.h"   // cmake: DFM_PLUGIN_*_DIR / EXTENSIONS_PATH

#include <dfm-base/base/configs/dconfig/dconfigmanager.h>
#include <dfm-base/dfm_plugin_defines.h>

#include <QCoreApplication>
#include <QFileInfo>
#include <QDir>
#include <QCryptographicHash>
#include <QFile>
#include <QDateTime>
#include <QDebug>
#include <QLoggingCategory>
#include <QSet>

#ifdef QT_DBUS_LIB
#    include <QDBusMessage>
#    include <QDBusConnection>
#    include <QDBusConnectionInterface>
#endif

#include <csignal>
#include <cstring>
#include <cstdlib>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <execinfo.h>
#include <dlfcn.h>

DFMBASE_USE_NAMESPACE
using namespace GlobalDConfDefines::ConfigPath;

namespace PluginBlackList {

namespace {

// ── constants ──────────────────────────────────────────────

inline constexpr char kCrashLogName[] { "plugin-crash.log" };
inline constexpr char kDConfigKey[] { "plugin.crash.blacklist" };
inline constexpr int kMaxLogEntries { 1000 };

// Retry state strings stored in DConfig (third field).
inline constexpr char kStateDisabled[] { "disabled" };
inline constexpr char kStateRetryFailed[] { "retry_failed" };

// ── path helpers (signal-safe subset) ──────────────────────

// Build crash log path under $XDG_CACHE_HOME or ~/.cache
// Returns 0 on success, -1 on failure.  Signal-safe.
int buildLogPath(char *buf, size_t buflen)
{
    const char *base = ::getenv("XDG_CACHE_HOME");
    if (!base || !*base) {
        base = ::getenv("HOME");
        if (!base || !*base)
            return -1;
        int n = ::snprintf(buf, buflen, "%s/.cache/deepin/dde-file-manager/%s", base, kCrashLogName);
        return (n > 0 && static_cast<size_t>(n) < buflen) ? 0 : -1;
    }
    int n = ::snprintf(buf, buflen, "%s/deepin/dde-file-manager/%s", base, kCrashLogName);
    return (n > 0 && static_cast<size_t>(n) < buflen) ? 0 : -1;
}

// Ensure parent directories exist.  Signal-safe (mkdir only).
void ensureParentDirs(const char *path)
{
    char tmp[PATH_MAX];
    size_t len = ::strnlen(path, sizeof(tmp));
    if (len >= sizeof(tmp))
        return;
    ::memcpy(tmp, path, len + 1);
    for (size_t i = 1; i < len; ++i) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            ::mkdir(tmp, 0700);
            tmp[i] = '/';
        }
    }
}

// ── signal-safe crash attribution ──────────────────────────

// Check if a .so path belongs to our plugins. Signal-safe: prefix match on
// the built-in install dirs (DFM_PLUGIN_*_DIR) plus extension path patterns.
bool isPluginPath(const char *fname)
{
    if (!fname)
        return false;
    // Built-in plugins live under DFM_PLUGIN_*_DIR.
    static constexpr const char *kBuiltInPrefixes[] = {
        DFM_PLUGIN_COMMON_CORE_DIR, DFM_PLUGIN_DESKTOP_CORE_DIR,
        DFM_PLUGIN_FILEMANAGER_CORE_DIR, DFM_PLUGIN_COMMON_EDGE_DIR,
        DFM_PLUGIN_DAEMON_EDGE_DIR, DFM_PLUGIN_SERVER_EDGE_DIR,
        DFM_PLUGIN_DESKTOP_EDGE_DIR, DFM_PLUGIN_FILEMANAGER_EDGE_DIR
    };
    for (const auto *pfx : kBuiltInPrefixes) {
        const char *f = fname, *p = pfx;
        while (*p && *f == *p) { ++f; ++p; }
        if (*p == '\0')
            return true;
    }
    // Third-party extensions.
    return ::strstr(fname, "extensions/") != nullptr
        || ::strstr(fname, "ext-test-plugins") != nullptr;
}

// Extract basename, strip ".so" and "lib" prefix.  Signal-safe.
// MUST stay in sync with PluginBlackList::normalizeName() — both produce
// the canonical plugin identifier from different input forms.
void pluginSoToBaseName(const char *fname, char *buf, size_t buflen)
{
    const char *slash = ::strrchr(fname, '/');
    const char *base = slash ? slash + 1 : fname;
    size_t len = ::strnlen(base, buflen);
    if (len >= buflen)
        len = buflen - 1;
    // Strip ".so" suffix if present
    if (len > 3 && ::strcmp(base + len - 3, ".so") == 0)
        len -= 3;
    // Strip "lib" prefix if present
    if (len > 3 && ::strncmp(base, "lib", 3) == 0) {
        base += 3;
        len -= 3;
    }
    ::memcpy(buf, base, len);
    buf[len] = '\0';
}

// Scan backtrace frames to find the first plugin .so.  Signal-safe.
// On success, copies the base name to nameBuf and the full .so path to
// pathBuf (if non-null).  Returns the name pointer or nullptr.
const char *attribByStackFrame(char *nameBuf, size_t nameLen,
                                char *pathBuf, size_t pathLen)
{
    void *frames[32];
    int n = ::backtrace(frames, 32);
    for (int i = 0; i < n; ++i) {
        Dl_info info {};
        if (::dladdr(frames[i], &info) == 0 || !info.dli_fname)
            continue;

        if (!isPluginPath(info.dli_fname))
            continue;
        pluginSoToBaseName(info.dli_fname, nameBuf, nameLen);

        if (pathBuf && pathLen > 0) {
            size_t pl = ::strnlen(info.dli_fname, pathLen);
            if (pl >= pathLen)
                pl = pathLen - 1;
            ::memcpy(pathBuf, info.dli_fname, pl);
            pathBuf[pl] = '\0';
        }
        return nameBuf;
    }
    return nullptr;
}

}   // namespace

// ── writePluginCrashRecord: called from signal handler ─────
// Attribute the crash to a plugin, then append a record to plugin-crash.log.
// Returns true if attributed (and logged); false if no plugin found.

bool writePluginCrashRecord(int sig)
{
    char stackNameBuf[256];
    char stackPathBuf[PATH_MAX];
    stackPathBuf[0] = '\0';

    // dladdr stack frame scan: for init/start-phase crashes the plugin .so
    // is already mapped, so dladdr finds it reliably.
    const char *suspect = attribByStackFrame(stackNameBuf, sizeof(stackNameBuf),
                                              stackPathBuf, sizeof(stackPathBuf));
    if (!suspect)
        return false;

    // Write crash record: timestamp \t pluginName \t signal \t soPath
    char path[PATH_MAX];
    if (buildLogPath(path, sizeof(path)) != 0)
        return true;   // attributed but can't log — still consume the crash

    time_t now = ::time(nullptr);
    char line[PATH_MAX + 320];
    int n = ::snprintf(line, sizeof(line), "%ld\t%s\t%d\t%s\n",
                       static_cast<long>(now), suspect, sig, stackPathBuf);
    if (n <= 0)
        return true;

    int fd = ::open(path, O_WRONLY | O_CREAT | O_APPEND, 0600);
    if (fd < 0) {
        ensureParentDirs(path);
        fd = ::open(path, O_WRONLY | O_CREAT | O_APPEND, 0600);
    }
    if (fd < 0)
        return true;

    ssize_t off = 0;
    while (off < n) {
        ssize_t w = ::write(fd, line + off, static_cast<size_t>(n - off));
        if (w < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        off += w;
    }
    ::close(fd);
    return true;
}

// ── startup: read, judge, persist, register ───────────────

namespace {

// Compute SHA256 hash of a file.  Returns empty QByteArray on failure.
QByteArray fileHash(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f))
        return {};
    return hash.result().toHex();
}

// Read crash log and count per-plugin crash occurrences.
// Each line: timestamp \t pluginName \t signal \t soPath
// Returns a map of pluginName -> crash count.
// Also collects the soPath (last seen) and the last crash timestamp per plugin.
QMap<QString, int> readCrashCounts(const QString &logPath,
                                    QMap<QString, QString> *soPaths,
                                    QMap<QString, qint64> *lastCrashTimes)
{
    QFile f(logPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    QMap<QString, int> counts;
    int lineCount = 0;
    while (!f.atEnd() && lineCount < kMaxLogEntries) {
        QByteArray line = f.readLine();
        ++lineCount;
        QList<QByteArray> parts = line.split('\t');
        if (parts.size() < 2)
            continue;
        QString name = QString::fromUtf8(parts[1].trimmed());
        if (name.isEmpty())
            continue;
        counts[name]++;
        if (soPaths && parts.size() >= 4) {
            QString soPath = QString::fromUtf8(parts[3].trimmed());
            if (!soPath.isEmpty())
                soPaths->insert(name, soPath);
        }
        if (lastCrashTimes) {
            bool ok = false;
            qint64 ts = parts.at(0).trimmed().toLongLong(&ok);
            if (ok && ts > lastCrashTimes->value(name, 0))
                lastCrashTimes->insert(name, ts);
        }
    }
    return counts;
}

// Prune crash log: remove records for plugins that have been blacklisted
// (they won't be loaded again, so their crash records are stale), but keep
// records for plugins still below the threshold so crash counts accumulate
// across restarts.  Also caps total lines at kMaxLogEntries to bound growth.
void pruneCrashLog(const QString &logPath, const QSet<QString> &blacklisted)
{
    QFile f(logPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return;
    QList<QByteArray> kept;
    while (!f.atEnd()) {
        QByteArray line = f.readLine();
        QList<QByteArray> parts = line.split('\t');
        if (parts.size() >= 2) {
            QString name = QString::fromUtf8(parts[1].trimmed());
            if (blacklisted.contains(name))
                continue;   // drop blacklisted plugin records
        }
        kept.append(line);
    }
    f.close();

    // Cap growth: keep only the most recent kMaxLogEntries lines.
    while (kept.size() > kMaxLogEntries)
        kept.removeFirst();

    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QFile::remove(logPath);   // fallback: remove entirely
        return;
    }
    for (const QByteArray &line : kept)
        f.write(line);
    f.close();
}

// Resolve .so path for a plugin by name.
// For built-in plugins: search DFM_PLUGIN_DIRS.
// For extension plugins: search EXTENSIONS_PATH.
QString resolvePluginPath(const QString &pluginName)
{
    // Try common plugin directories
    QStringList searchPaths;
#ifdef DFM_PLUGIN_COMMON_CORE_DIR
    searchPaths << DFM_PLUGIN_COMMON_CORE_DIR;
#endif
#ifdef DFM_PLUGIN_FILEMANAGER_CORE_DIR
    searchPaths << DFM_PLUGIN_FILEMANAGER_CORE_DIR;
#endif
#ifdef DFM_PLUGIN_COMMON_EDGE_DIR
    searchPaths << DFM_PLUGIN_COMMON_EDGE_DIR;
#endif
#ifdef DFM_PLUGIN_FILEMANAGER_EDGE_DIR
    searchPaths << DFM_PLUGIN_FILEMANAGER_EDGE_DIR;
#endif
#ifdef EXTENSIONS_PATH
    searchPaths << EXTENSIONS_PATH;
#endif
    // Also try a generic approach: search all known plugin dirs for lib<name>.so or <name>.so
    for (const QString &dir : searchPaths) {
        QDir d(dir);
        QStringList candidates;
        candidates << (pluginName + ".so")
                   << ("lib" + pluginName + ".so")
                   << ("dfmplugin-" + pluginName + ".so");
        for (const QString &candidate : candidates) {
            QString full = d.absoluteFilePath(candidate);
            if (QFileInfo::exists(full))
                return full;
        }
        // Also search subdirectories
        for (const QFileInfo &entry : d.entryInfoList(QStringList() << "*.so", QDir::Files)) {
            if (entry.completeBaseName() == pluginName)
                return entry.absoluteFilePath();
        }
    }
    return {};
}

// Check if a plugin is built-in (must never be blacklisted).
// Built-in = appears in any app's *AllPlugins() set (filemanager/desktop/filedialog);
// third-party extensions are not in any All set, so they can be blacklisted.
bool isCorePlugin(const QString &pluginName)
{
    static const QSet<QString> builtinSet = []() {
        QSet<QString> s;
        using namespace Plugins::Utils;
        for (const auto &name : filemanagerAllPlugins())
            s.insert(name);
        for (const auto &name : desktopAllPlugins())
            s.insert(name);
        for (const auto &name : filedialogAllPlugins())
            s.insert(name);
        return s;
    }();
    return builtinSet.contains(pluginName);
}

// Show desktop notification. In a normal user session — even a "-d" daemon —
// the notification lands in the notification center. Skipped only when no
// notification daemon is reachable on the session bus (true headless server).
void showNotification(const QStringList &plugins)
{
#ifdef QT_DBUS_LIB
    // Skip only when there is genuinely no daemon to deliver to; a user-session
    // daemon still reaches the notification center via the shared session bus.
    auto *iface = QDBusConnection::sessionBus().interface();
    if (!iface)
        return;   // no session bus (e.g. headless start)
    auto registered = iface->isServiceRegistered(
        QStringLiteral("org.freedesktop.Notifications"));
    if (!registered.isValid() || !registered.value())
        return;
    QString body;
    if (plugins.size() == 1) {
        body = QCoreApplication::translate("PluginBlackList",
                  "Plugin \"%1\" caused repeated file manager crashes and has been temporarily disabled. "
                  "It will auto-recover after the plugin is updated.")
                       .arg(plugins.first());
    } else {
        body = QCoreApplication::translate("PluginBlackList",
                  "The following plugins caused repeated file manager crashes and have been temporarily disabled:\n%1\n"
                  "They will auto-recover after being updated.")
                       .arg(plugins.join("\n"));
    }

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.Notifications",
        "/org/freedesktop/Notifications",
        "org.freedesktop.Notifications",
        "Notify");
    msg << "dde-file-manager"             // app_name
        << static_cast<uint>(0)           // replaces_id
        << QString()                      // app_icon
        << QCoreApplication::translate("PluginBlackList", "Crash-disabled plugins")  // summary
        << body                           // body
        << QStringList()                  // actions
        << QVariantMap()                  // hints
        << 5000;                          // expire_timeout

    QDBusConnection::sessionBus().call(msg);
#endif
    qCWarning(logDFMBase) << "PluginBlackList: plugins blacklisted due to repeated crashes:" << plugins;
}

// Parse a DConfig entry "name:hash:state" into components.
struct BlacklistEntry {
    QString name;
    QByteArray hash;
    RetryState state { RetryState::Disabled };
};

BlacklistEntry parseEntry(const QString &entry)
{
    BlacklistEntry result;
    QStringList parts = entry.split(':');
    if (parts.isEmpty())
        return result;
    result.name = parts[0];
    if (parts.size() >= 2)
        result.hash = parts[1].toLatin1();
    if (parts.size() >= 3)
        result.state = (parts[2] == QLatin1String(kStateRetryFailed))
                           ? RetryState::RetryFailed
                           : RetryState::Disabled;
    return result;
}

QString formatEntry(const QString &name, const QByteArray &hash, RetryState state)
{
    return name + ":" + QString::fromLatin1(hash) + ":"
           + (state == RetryState::RetryFailed ? kStateRetryFailed : kStateDisabled);
}

}   // namespace

// Normalize: take basename, strip ".so", strip "lib" prefix.
// This is the single source of truth for plugin identity — used by
// DConfig matching (isBlackListed, retryState, markForRetry) and
// must stay consistent with the signal-safe pluginSoToBaseName.
QString normalizeName(const QString &name)
{
    QString result = name;
    // If it's a path, take the basename
    int slash = result.lastIndexOf('/');
    if (slash >= 0)
        result = result.mid(slash + 1);
    // Strip ".so" suffix
    if (result.endsWith(QLatin1String(".so")))
        result.chop(3);
    // Strip "lib" prefix
    if (result.startsWith(QLatin1String("lib")))
        result = result.mid(3);
    return result;
}

QStringList loadAndApplyBlacklist()
{
    // 1. Read crash log — count per-plugin crash occurrences
    QString logPath;
    {
        char buf[PATH_MAX];
        if (buildLogPath(buf, sizeof(buf)) == 0)
            logPath = QString::fromUtf8(buf);
    }
    if (logPath.isEmpty()) {
        qCWarning(logDFMBase) << "PluginBlackList: cannot build crash log path";
        return {};
    }

    QMap<QString, QString> soPathsFromLog;   // pluginName -> soPath
    QMap<QString, qint64> lastCrashTimes;   // pluginName -> last crash timestamp
    QMap<QString, int> crashCounts = readCrashCounts(logPath, &soPathsFromLog, &lastCrashTimes);

    if (!crashCounts.isEmpty())
        qCInfo(logDFMBase) << "PluginBlackList: crash counts from log:" << crashCounts;

    // 2. Read persisted blacklist from DConfig: format "pluginName:fileHash:state"
    auto *cfg = DConfigManager::instance();
    cfg->addConfig(kPluginsDConfName);
    QStringList persistedEntries = cfg->value(kPluginsDConfName, kDConfigKey).toStringList();

    // Parse existing entries
    QMap<QString, BlacklistEntry> existingBlacklist;
    for (const QString &entry : persistedEntries) {
        BlacklistEntry e = parseEntry(entry);
        if (!e.name.isEmpty())
            existingBlacklist[e.name] = e;
    }

    // 3. For each plugin with new crash records:
    //    - If crash count >= kCrashThreshold AND plugin is non-core AND not already blacklisted → blacklist
    //    - If plugin is core → log only, never blacklist
    QStringList newlyBlacklisted;
    QStringList updatedBeforeStartup;
    for (auto it = crashCounts.begin(); it != crashCounts.end(); ++it) {
        const QString &name = it.key();
        int count = it.value();

        if (existingBlacklist.contains(name))
            continue;   // already in blacklist

        if (count < kCrashThreshold) {
            qCDebug(logDFMBase) << "PluginBlackList:" << name << "crash count" << count
                                << "< threshold" << kCrashThreshold << ", not blacklisting yet";
            continue;
        }

        if (isCorePlugin(name)) {
            qCInfo(logDFMBase) << "PluginBlackList: core plugin crash count" << count
                               << "but not blacklisting (core):" << name;
            continue;
        }

        // Resolve .so path: prefer path from crash log, fallback to search
        QString soPath = soPathsFromLog.value(name);
        if (soPath.isEmpty())
            soPath = resolvePluginPath(name);

        // The plugin may have been installed/updated after the recorded
        // crashes but before this startup. The crash records then describe
        // the old binary, and blacklisting with the current hash would lock
        // the updated plugin out forever. Use the inode change time (updated
        // on package install even when mtime is preserved) as the signal.
        if (!soPath.isEmpty()) {
            struct stat st {};
            const QByteArray localPath = QFile::encodeName(soPath);
            if (::stat(localPath.constData(), &st) == 0) {
                const qint64 lastCrash = lastCrashTimes.value(name, 0);
                if (lastCrash > 0 && static_cast<qint64>(st.st_ctime) > lastCrash) {
                    updatedBeforeStartup << name;
                    qCInfo(logDFMBase) << "PluginBlackList: plugin updated after recorded crashes,"
                                       << "skip blacklisting:" << name;
                    continue;
                }
            }
        }

        QByteArray hash = soPath.isEmpty() ? QByteArray() : fileHash(soPath);
        existingBlacklist[name] = BlacklistEntry { name, hash, RetryState::Disabled };
        newlyBlacklisted << name;
        qCWarning(logDFMBase) << "PluginBlackList: blacklisting plugin after" << count << "crashes:" << name;
    }

    // 4. Check existing blacklist entries: if .so hash changed, auto-recover
    QStringList blacklisted;
    QStringList autoRecovered;
    QStringList newPersistedEntries;

    for (auto it = existingBlacklist.begin(); it != existingBlacklist.end(); ++it) {
        const QString &name = it.key();
        const BlacklistEntry &entry = it.value();

        QString soPath = resolvePluginPath(name);
        if (soPath.isEmpty()) {
            // Can't find the .so — keep blacklisted (safer)
            if (!isCorePlugin(name))
                blacklisted << name;
            newPersistedEntries << formatEntry(name, entry.hash, entry.state);
            continue;
        }

        QByteArray newHash = fileHash(soPath);
        if (newHash.isEmpty()) {
            // Fail-safe: an unreadable binary is not evidence that the plugin
            // was updated. Treating it as "file changed" would re-enable a
            // plugin that may still be crashing.
            if (isCorePlugin(name)) {
                qCInfo(logDFMBase) << "PluginBlackList: removing core plugin from blacklist:" << name;
                continue;
            }
            blacklisted << name;
            newPersistedEntries << formatEntry(name, entry.hash, entry.state);
            qCWarning(logDFMBase) << "PluginBlackList: cannot read plugin binary, keep blacklisted:" << name;
            continue;
        }

        if (!entry.hash.isEmpty() && newHash != entry.hash) {
            // Plugin updated -> auto-recover
            autoRecovered << name;
            qCInfo(logDFMBase) << "PluginBlackList: auto-recovered (file changed):" << name;
        } else {
            // Still blacklisted — include if not a core plugin
            if (isCorePlugin(name)) {
                qCInfo(logDFMBase) << "PluginBlackList: removing core plugin from blacklist:" << name;
                continue;
            }
            blacklisted << name;
            newPersistedEntries << formatEntry(name, newHash, entry.state);
        }
    }

    // 5. Persist updated blacklist
    cfg->setValue(kPluginsDConfName, kDConfigKey, newPersistedEntries);

    // 6. Prune crash log: drop stale records for plugins that are now
    //    blacklisted, were auto-recovered (their crashes belong to the old
    //    binary and would otherwise blacklist it again on the next start),
    //    or were updated before this start. Keep the rest so counts for
    //    plugins still below the threshold accumulate across restarts.
    QSet<QString> dropSet(blacklisted.begin(), blacklisted.end());
    for (const QString &name : autoRecovered)
        dropSet.insert(name);
    for (const QString &name : updatedBeforeStartup)
        dropSet.insert(name);
    pruneCrashLog(logPath, dropSet);

    // 7. Show notification only for newly-blacklisted plugins (not every restart)
    if (!newlyBlacklisted.isEmpty())
        showNotification(newlyBlacklisted);

    if (!autoRecovered.isEmpty())
        qCInfo(logDFMBase) << "PluginBlackList: auto-recovered plugins:" << autoRecovered;

    return blacklisted;
}

bool isBlackListed(const QString &pluginName)
{
    auto *cfg = DConfigManager::instance();
    QStringList entries = cfg->value(kPluginsDConfName, kDConfigKey).toStringList();
    const QString norm = normalizeName(pluginName);
    for (const QString &entry : entries) {
        BlacklistEntry e = parseEntry(entry);
        if (normalizeName(e.name) == norm)
            return true;
    }
    return false;
}

RetryState retryState(const QString &pluginName)
{
    auto *cfg = DConfigManager::instance();
    QStringList entries = cfg->value(kPluginsDConfName, kDConfigKey).toStringList();
    const QString norm = normalizeName(pluginName);
    for (const QString &entry : entries) {
        BlacklistEntry e = parseEntry(entry);
        if (normalizeName(e.name) == norm)
            return e.state;
    }
    return RetryState::Disabled;
}

void markForRetry(const QString &pluginName)
{
    auto *cfg = DConfigManager::instance();
    QStringList entries = cfg->value(kPluginsDConfName, kDConfigKey).toStringList();
    const QString norm = normalizeName(pluginName);
    QStringList updated;
    for (const QString &entry : entries) {
        BlacklistEntry e = parseEntry(entry);
        if (normalizeName(e.name) == norm)
            continue;   // remove from blacklist
        updated << entry;
    }
    cfg->setValue(kPluginsDConfName, kDConfigKey, updated);

    // 只删目标插件的崩溃记录，保留其他插件的累计计数。
    char buf[PATH_MAX];
    if (buildLogPath(buf, sizeof(buf)) == 0)
        pruneCrashLog(QString::fromUtf8(buf), { pluginName });

    qCInfo(logDFMBase) << "PluginBlackList: marked for retry:" << pluginName;
}

}   // namespace PluginBlackList
