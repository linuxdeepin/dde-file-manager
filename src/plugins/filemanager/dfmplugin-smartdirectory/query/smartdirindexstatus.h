// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRINDEXSTATUS_H
#define SMARTDIRINDEXSTATUS_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirquerytypes.h"

#include <dfm-search/dsearch_global.h>

#include <QString>
#include <QStringList>

#include <functional>

DPSMARTDIR_BEGIN_NAMESPACE

struct SmartDirIndexRuntime
{
    bool enabled { true };
    bool known { false };
    bool serviceUnavailable { false };
    QString state;   // Idle / Running / Failed / WaitingPower / WaitingPowerSave / WaitingIdle / WaitingUpgrade
};

struct SmartDirIndexRuntimeSnapshot
{
    SmartDirIndexRuntime fileName;
    SmartDirIndexRuntime content;
    SmartDirIndexRuntime ocr;
};

struct SmartDirIndexSnapshot
{
    bool fileNameIndexReady { false };
    // The index directory may be readable while the index is rebuilding
    // (createInProgress/updateInProgress). In that case the old index data is
    // still searchable and should be used instead of realtime traversal.
    bool fileNameIndexDirectoryAvailable { false };
    // Same user switch the normal search uses to decide Indexed vs Realtime
    // (DFMSearcher::getSearchMethod -> isFileIndexSearchEnabled).
    bool fileIndexSearchEnabled { true };
    bool contentIndexAvailable { false };
    bool ocrIndexAvailable { false };
    // Same extra guards the normal search uses when choosing Indexed vs
    // Realtime (hidden paths, external mounts).
    std::function<bool(const QString &)> isExternalMount;
    std::function<bool(const QString &)> isHiddenPathOrInHiddenDir;
    std::function<bool(const QString &)> isInFileNameIndex;
    std::function<bool(const QString &)> isInContentIndex;
    std::function<bool(const QString &)> isInOcrTextIndex;

    static SmartDirIndexSnapshot current();
};

struct SmartDirTargetRoots
{
    bool available { false };
    // Roots to search with the indexed engine.
    QStringList roots;
    // fileName only: roots that cannot use the index and must be searched in
    // realtime. Keeping them separate lets indexed roots stay on the index.
    QStringList realtimeRoots;
    QStringList excludedRoots;
    // Kept for callers that only deal with a single method; FileName may have
    // both roots and realtimeRoots populated.
    DFMSEARCH::SearchMethod method { DFMSEARCH::SearchMethod::Realtime };
    bool degraded { false };
};

class SmartDirIndexStatus
{
public:
    static SmartDirTargetRoots resolve(SmartDirTarget target,
                                       const QStringList &validRoots,
                                       const SmartDirIndexSnapshot &snapshot,
                                       bool includeHidden = false);

    // Pure path predicates matching DFMSEARCH::Global::isPathIn*IndexDirectory
    // without re-reading index availability from disk.
    static bool isPathInIndexedDirectory(const QString &path,
                                         const QStringList &indexedDirectories);
    static bool isPathBlacklisted(const QString &path,
                                  const QStringList &blacklistEntries);
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRINDEXSTATUS_H
