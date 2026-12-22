// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirquerycontroller.h"

#include "preset/smartdirpresetprovider.h"
#include "query/smartdiroptionsbuilder.h"
#include "query/smartdirtimeevaluator.h"
#include "query/smartdirtypeextensions.h"

#include <dfm-base/utils/protocolutils.h>
#include <dfm-search/dsearch_global.h>

#include <QDateTime>
#include <QDir>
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

std::optional<SmartDirTarget> targetFromString(const QString &value)
{
    if (value == QLatin1String("fileName"))
        return SmartDirTarget::FileName;
    if (value == QLatin1String("content"))
        return SmartDirTarget::Content;
    if (value == QLatin1String("ocr"))
        return SmartDirTarget::Ocr;
    return std::nullopt;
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
        return outcome;
    };

    // 1. Validate roots one by one. The engine only validates the first path.
    QStringList validRoots;
    QStringList invalidRoots;
    QHash<QString, bool> rootRecursive;
    for (const SmartDirRoot &root : definition.roots) {
        const QString path = cleanRootPath(root.url.toLocalFile());
        const QFileInfo info(path);
        if (!path.isEmpty() && info.exists() && info.isDir() && info.isReadable()
            && !DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMount(QUrl::fromLocalFile(path))) {
            if (!validRoots.contains(path))
                validRoots.append(path);
            rootRecursive[path] = rootRecursive.value(path, false) || root.recursive;
        } else {
            invalidRoots.append(path);
        }
    }

    QStringList degradedRoots = invalidRoots;
    if (validRoots.isEmpty()) {
        state.degradedRoots = degradedRoots;
        return fail(QStringLiteral("no-valid-roots"));
    }

    // 2. Resolve type extensions from the lib data file.
    QStringList extensions = definition.extensions;
    if (!definition.fileTypes.isEmpty()) {
        QString detail;
        SmartDirTypeExtensions typeExtensions(context.typeRulesPath);
        if (!typeExtensions.load(&detail))
            return fail(detail);
        if (!typeExtensions.resolve(definition.fileTypes, definition.extensions,
                                    &extensions, &detail)) {
            return fail(detail);
        }
    }

    // 3. Effective targets. Without keywords, content/OCR have no criterion;
    // file name search enumerates the filter-only rule. Hidden-only and
    // directory-only intents force fileName in SemanticQueryBuilder.
    QList<SmartDirTarget> targets;
    if (definition.keywords.isEmpty()) {
        targets.append(SmartDirTarget::FileName);
    } else {
        for (const QString &targetText : definition.targets) {
            const auto target = targetFromString(targetText);
            if (!target.has_value())
                return fail(QStringLiteral("unknown-target"));
            if (!targets.contains(target.value()))
                targets.append(target.value());
        }
        if (definition.hiddenOnly
            || definition.entryKind == SmartDirEntryKind::DirectoriesOnly) {
            targets = { SmartDirTarget::FileName };
        }
    }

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
    bool skippedContentForKeywords = false;
    const bool hasValidContentKeyword = std::any_of(
            definition.keywords.cbegin(), definition.keywords.cend(),
            [](const QString &keyword) {
                return keyword.trimmed().length()
                        >= DFMSEARCH::Global::kMinContentSearchKeywordLength;
            });

    for (SmartDirTarget target : targets) {
        // SemanticQueryBuilder disables content search when every keyword is
        // shorter than kMinContentSearchKeywordLength.
        if (target == SmartDirTarget::Content && !hasValidContentKeyword) {
            skippedContentForKeywords = true;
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
            request.entryKind = definition.entryKind;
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
        if (definition.entryKind == SmartDirEntryKind::FilesOnly && hit.isDir)
            continue;
        if (definition.entryKind == SmartDirEntryKind::DirectoriesOnly && !hit.isDir)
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
    return outcome;
}
