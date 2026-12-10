// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirindexstatus.h"

#include <dfm-base/base/application/application.h>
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

QString targetName(SmartDirTarget target)
{
    switch (target) {
    case SmartDirTarget::FileName:
        return QStringLiteral("fileName");
    case SmartDirTarget::Content:
        return QStringLiteral("content");
    case SmartDirTarget::Ocr:
        return QStringLiteral("ocr");
    }
    return QString();
}

// Mirrors the home-directory guard in DFMSearcher::getSearchMethod(): the
// filename index does not cover top-level hidden entries of the home
// directory, so showing hidden files forces realtime for scopes covering home.
bool coversHome(const QString &path)
{
    static const QString homePath = QDir::homePath();
    if (homePath.isEmpty() || path.isEmpty())
        return false;
    return path == homePath
            || homePath.startsWith(path.endsWith(QLatin1Char('/'))
                                           ? path
                                           : path + QLatin1Char('/'));
}

}   // namespace

SmartDirIndexSnapshot SmartDirIndexSnapshot::current()
{
    SmartDirIndexSnapshot snapshot;
    snapshot.fileNameIndexReady = DFMSEARCH::Global::isFileNameIndexReadyForSearch();
    snapshot.fileIndexSearchEnabled = DConfigManager::instance()
            ->value(kSearchCfgPath, kEnableFileIndexSearch, true)
            .toBool();
    snapshot.contentIndexAvailable = DFMSEARCH::Global::isContentIndexAvailable();
    snapshot.ocrIndexAvailable = DFMSEARCH::Global::isOcrTextIndexAvailable();
    snapshot.showHiddenFiles = Application::instance()
            ->genericAttribute(Application::kShowedHiddenFiles)
            .toBool();
    snapshot.isExternalMount = [](const QString &path) {
        return DevProxyMng->isFileOfExternalMounts(path);
    };
    snapshot.isInFileNameIndex = [](const QString &path) {
        return DFMSEARCH::Global::isPathInFileNameIndexDirectory(path);
    };
    snapshot.isInContentIndex = [](const QString &path) {
        return DFMSEARCH::Global::isPathInContentIndexDirectory(path);
    };
    snapshot.isInOcrTextIndex = [](const QString &path) {
        return DFMSEARCH::Global::isPathInOcrTextIndexDirectory(path);
    };
    return snapshot;
}

SmartDirTargetRoots SmartDirIndexStatus::resolve(SmartDirTarget target,
                                                  const QStringList &validRoots,
                                                  const SmartDirIndexSnapshot &snapshot)
{
    SmartDirTargetRoots result;
    if (validRoots.isEmpty()) {
        result.reason = QStringLiteral("no-valid-roots");
        return result;
    }

    if (target == SmartDirTarget::FileName) {
        // Same predicate chain as DFMSearcher::getSearchMethod(): any of these
        // conditions means the index cannot answer this rule, so fall back to
        // realtime and report a degraded state instead of silently lying.
        bool indexUsable = snapshot.fileIndexSearchEnabled
                && snapshot.fileNameIndexReady;

        if (indexUsable) {
            for (const QString &root : validRoots) {
                const QString canonical = QFileInfo(root).canonicalFilePath();
                if (!containsPath(snapshot.isInFileNameIndex, root)
                    || (snapshot.showHiddenFiles && coversHome(root))
                    || (snapshot.isExternalMount && snapshot.isExternalMount(root))
                    || (!canonical.isEmpty()
                        && !containsPath(snapshot.isInFileNameIndex, canonical))) {
                    indexUsable = false;
                    break;
                }
            }
        }

        result.available = true;
        result.roots = validRoots;
        result.method = indexUsable ? DFMSEARCH::SearchMethod::Indexed
                                    : DFMSEARCH::SearchMethod::Realtime;
        if (!indexUsable) {
            result.degraded = true;
            if (!snapshot.fileIndexSearchEnabled)
                result.reason = QStringLiteral("file-index-search-disabled");
            else if (!snapshot.fileNameIndexReady)
                result.reason = QStringLiteral("fileName-index-not-ready");
            else
                result.reason = QStringLiteral("root-not-indexable");
        }
        return result;
    }

    const bool indexAvailable = target == SmartDirTarget::Content
            ? snapshot.contentIndexAvailable
            : snapshot.ocrIndexAvailable;
    if (!indexAvailable) {
        result.reason = QStringLiteral("%1-index-unavailable").arg(targetName(target));
        return result;
    }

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
    if (!result.available)
        result.reason = QStringLiteral("%1-root-not-in-index").arg(targetName(target));
    else if (result.degraded)
        result.reason = QStringLiteral("%1-partial-root-not-in-index").arg(targetName(target));

    return result;
}
