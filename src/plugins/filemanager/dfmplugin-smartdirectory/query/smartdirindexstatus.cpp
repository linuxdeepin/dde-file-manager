// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirindexstatus.h"

#include <QStringList>

DPSMARTDIR_USE_NAMESPACE

namespace {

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

}   // namespace

SmartDirIndexSnapshot SmartDirIndexSnapshot::current()
{
    SmartDirIndexSnapshot snapshot;
    snapshot.fileNameIndexReady = DFMSEARCH::Global::isFileNameIndexReadyForSearch();
    snapshot.contentIndexAvailable = DFMSEARCH::Global::isContentIndexAvailable();
    snapshot.ocrIndexAvailable = DFMSEARCH::Global::isOcrTextIndexAvailable();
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
        bool allIndexed = snapshot.fileNameIndexReady;
        if (allIndexed) {
            for (const QString &root : validRoots) {
                if (!containsPath(snapshot.isInFileNameIndex, root)) {
                    allIndexed = false;
                    break;
                }
            }
        }

        result.available = true;
        result.roots = validRoots;
        result.method = allIndexed ? DFMSEARCH::SearchMethod::Indexed
                                   : DFMSEARCH::SearchMethod::Realtime;
        if (!allIndexed) {
            result.degraded = true;
            result.reason = snapshot.fileNameIndexReady
                    ? QStringLiteral("root-not-in-fileName-index")
                    : QStringLiteral("fileName-index-not-ready");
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
