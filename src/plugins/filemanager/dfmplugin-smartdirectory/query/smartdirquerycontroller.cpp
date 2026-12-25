// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirquerycontroller.h"

#include "preset/smartdirpresetprovider.h"
#include "query/smartdirindexmonitor.h"
#include "query/smartdiroptionsbuilder.h"
#include "query/smartdirtimeevaluator.h"
#include "query/smartdirtypeextensions.h"
#include "query/smartdirqueryplanner.h"

#include <dfm-base/utils/protocolutils.h>
#include <dfm-search/dsearch_global.h>

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <algorithm>

DPSMARTDIR_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

std::atomic<quint64> gGeneration { 0 };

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

void appendUnique(QStringList *list, const QString &value)
{
    if (!value.isEmpty() && !list->contains(value))
        list->append(value);
}

QString cleanRootPath(const QString &path)
{
    return QDir::cleanPath(path);
}

bool pathAllowedByRoots(const QString &path, const QList<SmartDirRoot> &roots)
{
    const QString cleanPath = QDir::cleanPath(path);
    for (const SmartDirRoot &root : roots) {
        const QString rootPath = cleanRootPath(root.url.toLocalFile());
        if (rootPath.isEmpty())
            continue;

        if (!root.recursive) {
            if (QFileInfo(cleanPath).absolutePath() == rootPath)
                return true;
            continue;
        }

        if (cleanPath == rootPath)
            return true;
        const QString prefix = rootPath.endsWith(QLatin1Char('/'))
                ? rootPath
                : rootPath + QLatin1Char('/');
        if (cleanPath.startsWith(prefix))
            return true;
    }
    return false;
}

bool sizeMatches(qint64 size, const SmartDirSize &range)
{
    if (range.min.has_value()) {
        if (range.minInclusive ? size < range.min.value() : size <= range.min.value())
            return false;
    }
    if (range.max.has_value()) {
        if (range.maxInclusive ? size > range.max.value() : size >= range.max.value())
            return false;
    }
    return true;
}

}   // namespace

SmartDirQueryContext SmartDirQueryContext::current()
{
    SmartDirQueryContext context;
    context.config = SmartDirConfig::instance()->values();
    context.index = SmartDirIndexSnapshot::current();
    context.runtime = SmartDirIndexMonitor::instance()->snapshot();
    context.homePath = QDir::homePath();
    context.useDefaultBlacklist = true;
    return context;
}

SmartDirQueryController::SmartDirQueryController(SmartDirSearchBackend *backend,
                                                 const SmartDirQueryContext &context,
                                                 QObject *parent)
    : QObject(parent)
    , backend(backend)
    , context(context)
{
    qRegisterMetaType<SmartDirQueryState>("SmartDirQueryState");
    if (!this->backend) {
        this->backend = new DfmSearchBackend;
        ownsBackend = true;
    }
}

SmartDirQueryController::~SmartDirQueryController()
{
    if (ownsBackend)
        delete backend;
}

void SmartDirQueryController::cancel()
{
    cancelFlag.store(true, std::memory_order_release);
    if (backend)
        backend->cancel();
}

void SmartDirQueryController::emitState(const SmartDirQueryState &state)
{
    Q_EMIT stateChanged(state);
}

SmartDirQueryOutcome SmartDirQueryController::query(const SmartDirDefinition &definition,
                                                    const QStringList &userExclusions,
                                                    const QUrl &url)
{
    QElapsedTimer elapsed;
    elapsed.start();

    SmartDirQueryOutcome outcome;
    if (cancelFlag.load(std::memory_order_acquire)) {
        outcome.cancelled = true;
        return outcome;
    }

    SmartDirQueryState state;
    state.url = url;
    state.generation = ++gGeneration;
    state.status = SmartDirQueryStatus::Querying;
    emitState(state);

    const auto fail = [&](const QString &error) {
        state.status = SmartDirQueryStatus::Failed;
        state.errorString = error;
        outcome.state = state;
        outcome.hits.clear();
        emitState(state);
        fmDebug() << "SmartDir query failed:" << definition.id
                  << "keywords:" << definition.keywords
                  << "targets:" << definition.targets
                  << "error:" << error
                  << "elapsed:" << elapsed.elapsed() << "ms";
        return outcome;
    };

    // 1. Validate roots one by one. The engine only validates the first path.
    const SmartDirValidRoots roots = SmartDirQueryPlanner::resolveValidRoots(definition);
    const QStringList &validRoots = roots.validRoots;
    const QStringList &invalidRoots = roots.invalidRoots;
    const QHash<QString, bool> &rootRecursive = roots.recursive;

    QStringList degradedRoots = invalidRoots;
    const SmartDirTargetPlan plan = SmartDirQueryPlanner::planTargets(
            definition, roots, context.index);

    // P0/P2 (file index off / failed) hard-stop the query: smart directories
    // rely on the file index and must not fall back to a realtime scan.
    const bool fileIndexDisabled = !context.index.fileIndexSearchEnabled
            || !context.runtime.fileName.enabled;
    const bool fileIndexFailed = context.runtime.fileName.enabled
            && (context.runtime.fileName.serviceUnavailable
                || context.runtime.fileName.state == QLatin1String("Failed"));
    if (fileIndexDisabled || fileIndexFailed) {
        for (SmartDirTarget target : plan.effectiveTargets)
            appendUnique(&state.degradedTargets, targetName(target));
        if (state.degradedTargets.isEmpty())
            state.degradedTargets.append(targetName(SmartDirTarget::FileName));
        state.degradedRoots = degradedRoots;
        return fail(fileIndexDisabled ? QStringLiteral("file-index-disabled")
                                      : QStringLiteral("file-index-failed"));
    }

    if (validRoots.isEmpty()) {
        state.degradedRoots = degradedRoots;
        return fail(QStringLiteral("no-valid-roots"));
    }

    // 2. Resolve type extensions from the lib data file.
    QStringList extensions = definition.extensions;
    if (!definition.fileTypes.isEmpty()) {
        QString detail;
        if (!SmartDirTypeExtensions::resolve(definition.fileTypes, definition.extensions,
                                             &extensions, &detail)) {
            return fail(detail);
        }
    }

    if (!plan.unknownTargets.isEmpty())
        return fail(QStringLiteral("unknown-target"));

    const QList<SmartDirTarget> &targets = plan.effectiveTargets;
    const SmartDirEntryKind entryKind = definition.effectiveEntryKind();

    const auto logCompletion = [&]() {
        QStringList rootPaths;
        for (const SmartDirRoot &root : definition.roots)
            rootPaths.append(root.url.toLocalFile() + (root.recursive ? QStringLiteral("/*") : QString()));
        fmDebug() << "SmartDir query:" << definition.id
                  << "url:" << url.toString()
                  << "roots:" << rootPaths
                  << "targets:" << definition.targets
                  << "keywords:" << definition.keywords
                  << "types:" << definition.fileTypes
                  << "extensions:" << extensions
                  << "entryKind:" << static_cast<int>(entryKind)
                  << "hiddenOnly:" << definition.hiddenOnly
                  << "includeHidden:" << definition.includeHidden
                  << "sizeMin:" << definition.size.min.value_or(-1)
                  << "sizeMax:" << definition.size.max.value_or(-1)
                  << "timeConditions:" << definition.timeConditions.size()
                  << "excludeNames:" << definition.excludeNamePatterns
                  << "excludePaths:" << definition.excludePaths
                  << "userExclusions:" << userExclusions
                  << "status:" << static_cast<int>(state.status)
                  << "hits:" << state.resultCount
                  << "elapsed:" << elapsed.elapsed() << "ms";
    };

    QStringList pushdownExclusions;
    if (context.useDefaultBlacklist)
        pushdownExclusions.append(Global::defaultBlacklistPaths());
    if (!definition.excludePaths.isEmpty()) {
        pushdownExclusions.append(SmartDirPresetProvider::expandExcludePaths(
                definition.excludePaths, context.homePath));
    }
    QStringList uniqueExclusions;
    for (const QString &path : pushdownExclusions)
        appendUnique(&uniqueExclusions, QDir::cleanPath(path));

    // 4. Resolve index availability per target.
    QHash<int, SmartDirTargetRoots> rootsByTarget;
    QList<SmartDirTarget> availableTargets;
    QStringList degradedTargets;
    const bool skippedContentForKeywords = plan.contentSkippedForShortKeywords;

    for (SmartDirTarget target : targets) {
        if (target == SmartDirTarget::Content && !context.runtime.content.enabled) {
            appendUnique(&degradedTargets, targetName(target));
            continue;
        }
        if (target == SmartDirTarget::Ocr && !context.runtime.ocr.enabled) {
            appendUnique(&degradedTargets, targetName(target));
            continue;
        }
        const SmartDirTargetRoots targetRoots = SmartDirIndexStatus::resolve(
                target, validRoots, context.index);
        if (!targetRoots.available) {
            appendUnique(&degradedTargets, targetName(target));
            continue;
        }

        if (targetRoots.degraded) {
            appendUnique(&degradedTargets, targetName(target));
            for (const QString &root : targetRoots.excludedRoots)
                appendUnique(&degradedRoots, root);
        }

        rootsByTarget.insert(static_cast<int>(target), targetRoots);
        availableTargets.append(target);
    }

    if (availableTargets.isEmpty()) {
        if (skippedContentForKeywords) {
            state.degradedTargets = degradedTargets;
            state.degradedRoots = degradedRoots;
            state.status = SmartDirQueryStatus::Empty;
            outcome.state = state;
            emitState(state);
            logCompletion();
            return outcome;
        }
        // The only way the file-name target is unavailable is that there is
        // no searchable index data (first build / rebuild without an old
        // index). Realtime scanning is deliberately not used in that case, so
        // this is "temporarily no data", not a failure. The P3/P6
        // notification explains the state.
        if (plan.effectiveTargets.contains(SmartDirTarget::FileName)) {
            state.degradedTargets = degradedTargets;
            state.degradedRoots = degradedRoots;
            state.status = SmartDirQueryStatus::Empty;
            outcome.state = state;
            emitState(state);
            logCompletion();
            return outcome;
        }
        state.degradedTargets = degradedTargets;
        state.degradedRoots = degradedRoots;
        return fail(QStringLiteral("no-available-target"));
    }

    QSet<int> timeFields;
    for (const SmartDirTimeCondition &condition : definition.timeConditions) {
        const int field = static_cast<int>(condition.field);
        if (timeFields.contains(field)) {
            state.degradedTargets = degradedTargets;
            state.degradedRoots = degradedRoots;
            return fail(QStringLiteral("duplicate-time-field"));
        }
        timeFields.insert(field);
    }

    const QDateTime now = QDateTime::currentDateTime();

    // 5. Run each target once; all time conditions are ANDed in one query.
    // fileName may have both indexed and realtime roots: they run as separate
    // queries so a non-indexed root does not drag indexed roots into a
    // realtime scan.
    QHash<QString, SmartDirSearchHit> hitMap;
    QStringList hitOrder;
    QSet<QString> seenPaths;
    int successfulTargets = 0;
    int failedTargets = 0;
    QString firstError;

    struct RootGroup
    {
        DFMSEARCH::SearchMethod method;
        QStringList roots;
        bool recursive { true };
    };

    for (SmartDirTarget target : availableTargets) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            outcome.cancelled = true;
            return outcome;
        }

        const SmartDirTargetRoots targetRoots = rootsByTarget.value(static_cast<int>(target));

        QList<RootGroup> groups;
        const auto appendGroups = [&groups, &rootRecursive](DFMSEARCH::SearchMethod method,
                                                            const QStringList &roots) {
            QStringList recursiveRoots;
            QStringList directRoots;
            for (const QString &root : roots) {
                if (rootRecursive.value(root, true))
                    recursiveRoots.append(root);
                else
                    directRoots.append(root);
            }
            if (!recursiveRoots.isEmpty())
                groups.append({ method, recursiveRoots, true });
            if (!directRoots.isEmpty())
                groups.append({ method, directRoots, false });
        };
        appendGroups(DFMSEARCH::SearchMethod::Indexed, targetRoots.roots);
        appendGroups(DFMSEARCH::SearchMethod::Realtime, targetRoots.realtimeRoots);

        QHash<QString, SmartDirSearchHit> targetHits;
        for (const RootGroup &group : groups) {
            if (cancelFlag.load(std::memory_order_acquire)) {
                outcome.cancelled = true;
                return outcome;
            }

            SmartDirOptionsRequest request;
            request.target = target;
            request.keywords = definition.keywords;
            request.roots = group.roots;
            request.excludedPaths = uniqueExclusions;
            request.extensions = extensions;
            request.entryKind = entryKind;
            request.hiddenOnly = definition.hiddenOnly;
            request.includeHidden = definition.includeHidden;
            request.recursive = group.recursive;
            request.size = definition.size;
            request.timeConditions = definition.timeConditions;
            request.now = now;
            request.method = group.method;

            SearchQuery query;
            SearchOptions options;
            QString detail;
            if (!SmartDirOptionsBuilder::build(request, &query, &options, &detail)) {
                ++failedTargets;
                firstError = detail;
                appendUnique(&degradedTargets, targetName(target));
                continue;
            }

            SmartDirSearchRequest searchRequest;
            searchRequest.target = target;
            searchRequest.query = query;
            searchRequest.options = options;

            const SmartDirSearchResult result = backend->search(searchRequest);
            if (cancelFlag.load(std::memory_order_acquire)) {
                outcome.cancelled = true;
                return outcome;
            }

            if (result.error) {
                ++failedTargets;
                firstError = result.errorString;
                appendUnique(&degradedTargets, targetName(target));
                continue;
            }

            ++successfulTargets;

            for (const SmartDirSearchHit &hit : result.hits) {
                if (!targetHits.contains(hit.path))
                    targetHits.insert(hit.path, hit);
            }
        }

        QStringList targetPaths = targetHits.keys();
        targetPaths.sort();
        for (const QString &path : targetPaths) {
            if (seenPaths.contains(path))
                continue;
            seenPaths.insert(path);
            hitOrder.append(path);
            hitMap.insert(path, targetHits.value(path));
        }
    }

    // 6. Post-filter user exclusions, root recursion semantics and exact size.
    QSet<QString> userExcluded;
    for (const QString &path : userExclusions)
        userExcluded.insert(path);

    QList<SmartDirSearchHit> filteredHits;
    filteredHits.reserve(hitOrder.size());
    for (const QString &path : hitOrder) {
        const SmartDirSearchHit hit = hitMap.value(path);
        if (userExcluded.contains(path))
            continue;
        if (!definition.excludeNamePatterns.isEmpty()) {
            const QString fileName = QFileInfo(path).fileName();
            bool excluded = false;
            for (const QString &pattern : definition.excludeNamePatterns) {
                if (QDir::match(pattern, fileName)) {
                    excluded = true;
                    break;
                }
            }
            if (excluded)
                continue;
        }
        if (entryKind == SmartDirEntryKind::FilesOnly && hit.isDir)
            continue;
        if (entryKind == SmartDirEntryKind::DirectoriesOnly && !hit.isDir)
            continue;
        // Hidden filtering is done by SearchOptions in the engine (the same
        // path dfm-searcher uses); post-filtering here would diverge when the
        // index metadata and filesystem disagree.
        if (!pathAllowedByRoots(path, definition.roots))
            continue;
        if (!sizeMatches(hit.size, definition.size))
            continue;
        filteredHits.append(hit);
    }

    // 7. Aggregate status.
    state.resultCount = filteredHits.size();
    state.degradedTargets = degradedTargets;
    state.degradedRoots = degradedRoots;

    if (successfulTargets == 0) {
        state.status = SmartDirQueryStatus::Failed;
        state.errorString = firstError.isEmpty() ? QStringLiteral("all-targets-failed") : firstError;
    } else if (!degradedTargets.isEmpty() || !degradedRoots.isEmpty()
               || failedTargets > 0) {
        state.status = SmartDirQueryStatus::Degraded;
        state.errorString = firstError;
    } else if (filteredHits.isEmpty()) {
        state.status = SmartDirQueryStatus::Empty;
    } else {
        state.status = SmartDirQueryStatus::Ok;
    }

    outcome.state = state;
    outcome.hits = filteredHits;
    emitState(state);
    logCompletion();
    return outcome;
}
