// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirindexstatus.h"

#include <dfm-base/base/configs/dconfig/dconfigmanager.h>
#include <dfm-base/base/device/deviceproxymanager.h>

#include <QDir>
#include <QFileInfo>
#include <QStringList>

DFMBASE_USE_NAMESPACE

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr char kSearchCfgPath[] { "org.deepin.dde.file-manager.search" };
constexpr char kEnableFileIndexSearch[] { "enableFileIndexSearch" };

bool containsPath(const std::function<bool(const QString &)> &check, const QString &root)
{
    return check && check(root);
}

QString normalizedDirectory(const QString &path)
{
    QString normalized = path;
    if (normalized.endsWith(QLatin1Char('/')) && normalized.size() > 1)
        normalized.chop(1);
    return normalized;
}

}   // namespace

SmartDirIndexSnapshot SmartDirIndexSnapshot::current()
{
    SmartDirIndexSnapshot snapshot;
    snapshot.fileNameIndexReady = DFMSEARCH::Global::isFileNameIndexReadyForSearch();
    snapshot.fileNameIndexDirectoryAvailable =
            DFMSEARCH::Global::isFileNameIndexDirectoryAvailable();
    snapshot.fileIndexSearchEnabled = DConfigManager::instance()
            ->value(kSearchCfgPath, kEnableFileIndexSearch, true)
            .toBool();
    snapshot.contentIndexAvailable = DFMSEARCH::Global::isContentIndexAvailable();
    snapshot.ocrIndexAvailable = DFMSEARCH::Global::isOcrTextIndexAvailable();

    // Capture the directory configuration once per snapshot so resolve() only
    // does string work instead of reopening index metadata for every root.
    // Keep the blacklist process-cached like the lookup it replaces.
    const QStringList indexedDirectories = DFMSEARCH::Global::defaultIndexedDirectory();
    static const QStringList cachedBlacklistEntries =
            DFMSEARCH::Global::defaultBlacklistPaths();
    const QStringList blacklistEntries = cachedBlacklistEntries;

    snapshot.isExternalMount = [](const QString &path) {
        return DevProxyMng->isFileOfExternalMounts(path);
    };
    snapshot.isHiddenPathOrInHiddenDir = [](const QString &path) {
        return DFMSEARCH::Global::isHiddenPathOrInHiddenDir(path);
    };
    snapshot.isInFileNameIndex = [indexedDirectories, blacklistEntries](const QString &path) {
        return SmartDirIndexStatus::isPathInIndexedDirectory(path, indexedDirectories)
                && !SmartDirIndexStatus::isPathBlacklisted(path, blacklistEntries);
    };
    snapshot.isInContentIndex = [indexedDirectories](const QString &path) {
        return SmartDirIndexStatus::isPathInIndexedDirectory(path, indexedDirectories);
    };
    snapshot.isInOcrTextIndex = [indexedDirectories](const QString &path) {
        return SmartDirIndexStatus::isPathInIndexedDirectory(path, indexedDirectories);
    };
    return snapshot;
}

bool SmartDirIndexStatus::isPathInIndexedDirectory(const QString &path,
                                                   const QStringList &indexedDirectories)
{
    const QString normalizedPath = normalizedDirectory(path);
    for (const QString &dir : indexedDirectories) {
        const QString normalizedDir = normalizedDirectory(dir);
        if (normalizedPath == normalizedDir)
            return true;
        if (normalizedPath.startsWith(normalizedDir + QLatin1Char('/')))
            return true;
    }
    return false;
}

bool SmartDirIndexStatus::isPathBlacklisted(const QString &path,
                                            const QStringList &blacklistEntries)
{
    const QString normalizedPath = QDir::cleanPath(path.trimmed());
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QStringList pathSegments = normalizedPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
#else
    const QStringList pathSegments = normalizedPath.split(QLatin1Char('/'), QString::SkipEmptyParts);
#endif
    for (const QString &entry : blacklistEntries) {
        const QString trimmedEntry = entry.trimmed();
        if (trimmedEntry.isEmpty())
            continue;

        if (QDir::isAbsolutePath(trimmedEntry)) {
            const QString normalizedRule = QDir::cleanPath(trimmedEntry);
            if (normalizedRule == QLatin1String("/")) {
                if (normalizedPath.startsWith(QLatin1Char('/')))
                    return true;
                continue;
            }
            if (normalizedPath == normalizedRule
                || normalizedPath.startsWith(normalizedRule + QLatin1Char('/')))
                return true;
            continue;
        }

        if (pathSegments.contains(trimmedEntry))
            return true;
    }
    return false;
}

SmartDirTargetRoots SmartDirIndexStatus::resolve(SmartDirTarget target,
                                                  const QStringList &validRoots,
                                                  const SmartDirIndexSnapshot &snapshot,
                                                  bool includeHidden)
{
    SmartDirTargetRoots result;
    if (validRoots.isEmpty())
        return result;

    if (target == SmartDirTarget::FileName) {
        // Same predicate chain as DFMSearcher::getSearchMethod(): any of these
        // conditions means the index cannot answer this rule, so fall back to
        // realtime and report a degraded state instead of silently lying.
        // Each root is classified independently so indexed roots keep using
        // the index when another root has to fall back to realtime.
        //
        // While the index is rebuilding, isFileNameIndexReadyForSearch() is
        // false but the old index directory is still readable. Prefer the old
        // index over a realtime traversal so a P3 build does not trigger a
        // full filesystem scan alongside the rebuild.
        const bool indexUsable = snapshot.fileIndexSearchEnabled
                && (snapshot.fileNameIndexReady
                    || snapshot.fileNameIndexDirectoryAvailable);

        if (!indexUsable) {
            // No searchable index data (e.g. first build). Never fall back to
            // realtime here: P3 owns the explanation and the empty state.
            result.available = false;
            return result;
        }

        for (const QString &root : validRoots) {
            bool rootIndexed = containsPath(snapshot.isInFileNameIndex, root)
                    && !containsPath(snapshot.isHiddenPathOrInHiddenDir, root)
                    && !(snapshot.isExternalMount && snapshot.isExternalMount(root));

            if (rootIndexed) {
                const QString canonical = QFileInfo(root).canonicalFilePath();
                if (!canonical.isEmpty()
                    && !containsPath(snapshot.isInFileNameIndex, canonical)) {
                    rootIndexed = false;
                }
            }

            // DFMSearcher::getSearchMethod() falls back to realtime when the
            // global show-hidden option is on and the root covers home, since
            // the index omits first-level hidden entries under home.
            if (rootIndexed && includeHidden) {
                static const QString homePath = QDir::homePath();
                const QString rootWithSlash = root.endsWith(QLatin1Char('/'))
                        ? root
                        : root + QLatin1Char('/');
                const bool coversHome = root == homePath || homePath.startsWith(rootWithSlash);
                if (coversHome)
                    rootIndexed = false;
            }

            if (rootIndexed)
                result.roots.append(root);
            else
                result.realtimeRoots.append(root);
        }

        result.available = true;
        result.method = result.roots.isEmpty() ? DFMSEARCH::SearchMethod::Realtime
                                               : DFMSEARCH::SearchMethod::Indexed;
        result.degraded = !result.realtimeRoots.isEmpty();
        return result;
    }

    const bool indexAvailable = target == SmartDirTarget::Content
            ? snapshot.contentIndexAvailable
            : snapshot.ocrIndexAvailable;
    if (!indexAvailable)
        return result;

    const auto &check = target == SmartDirTarget::Content
            ? snapshot.isInContentIndex
            : snapshot.isInOcrTextIndex;
    for (const QString &root : validRoots) {
        if (containsPath(check, root))
            result.roots.append(root);
        else
            result.excludedRoots.append(root);
    }

    result.available = !result.roots.isEmpty();
    result.method = DFMSEARCH::SearchMethod::Indexed;
    result.degraded = !result.excludedRoots.isEmpty();
    return result;
}
