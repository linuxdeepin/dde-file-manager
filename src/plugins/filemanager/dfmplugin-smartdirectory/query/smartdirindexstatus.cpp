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
    snapshot.isExternalMount = [](const QString &path) {
        return DevProxyMng->isFileOfExternalMounts(path);
    };
    snapshot.isHiddenPathOrInHiddenDir = [](const QString &path) {
        return DFMSEARCH::Global::isHiddenPathOrInHiddenDir(path);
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
    if (validRoots.isEmpty())
        return result;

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
                    || containsPath(snapshot.isHiddenPathOrInHiddenDir, root)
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
        if (!indexUsable)
            result.degraded = true;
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
