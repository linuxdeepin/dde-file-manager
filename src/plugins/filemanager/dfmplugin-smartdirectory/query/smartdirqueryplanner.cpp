// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirqueryplanner.h"

#include <dfm-base/utils/protocolutils.h>
#include <dfm-search/dsearch_global.h>

#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <optional>

DPSMARTDIR_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

QString cleanRootPath(const QString &path)
{
    return QDir::cleanPath(path);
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

void appendUnique(QList<SmartDirTarget> *targets, SmartDirTarget target)
{
    if (!targets->contains(target))
        targets->append(target);
}

bool rootCovered(const SmartDirValidRoots &roots,
                 const std::function<bool(const QString &)> &check)
{
    if (!check)
        return false;
    for (const QString &root : roots.validRoots) {
        if (check(root))
            return true;
    }
    return false;
}

}   // namespace

SmartDirValidRoots SmartDirQueryPlanner::resolveValidRoots(const SmartDirDefinition &definition)
{
    SmartDirValidRoots roots;
    for (const SmartDirRoot &root : definition.roots) {
        const QString path = cleanRootPath(root.url.toLocalFile());
        const QFileInfo info(path);
        const bool valid = !path.isEmpty() && info.exists() && info.isDir() && info.isReadable()
                && !DFMBASE_NAMESPACE::ProtocolUtils::isRemoteOrNetworkMount(QUrl::fromLocalFile(path));
        if (!valid) {
            roots.invalidRoots.append(path);
            continue;
        }
        if (!roots.validRoots.contains(path))
            roots.validRoots.append(path);
        roots.recursive[path] = roots.recursive.value(path, false) || root.recursive;
    }
    return roots;
}

SmartDirTargetPlan SmartDirQueryPlanner::planTargets(const SmartDirDefinition &definition,
                                                     const SmartDirValidRoots &roots,
                                                     const SmartDirIndexSnapshot &index)
{
    SmartDirTargetPlan plan;
    plan.hasValidContentKeyword = std::any_of(
            definition.keywords.cbegin(), definition.keywords.cend(),
            [](const QString &keyword) {
                return keyword.trimmed().length() >= DFMSEARCH::Global::kMinContentSearchKeywordLength;
            });

    const SmartDirEntryKind entryKind = definition.effectiveEntryKind();
    if (definition.keywords.isEmpty()) {
        plan.effectiveTargets.append(SmartDirTarget::FileName);
        plan.entryKindForcedFileName = true;
    } else if (definition.hiddenOnly || entryKind == SmartDirEntryKind::DirectoriesOnly) {
        plan.effectiveTargets.append(SmartDirTarget::FileName);
        plan.entryKindForcedFileName = true;
    } else {
        for (const QString &targetText : definition.targets) {
            const auto target = targetFromString(targetText);
            if (!target.has_value()) {
                if (!plan.unknownTargets.contains(targetText))
                    plan.unknownTargets.append(targetText);
                continue;
            }
            if (target.value() == SmartDirTarget::Content && !plan.hasValidContentKeyword) {
                plan.contentSkippedForShortKeywords = true;
                continue;
            }
            appendUnique(&plan.effectiveTargets, target.value());
        }
    }

    // The file-name index is the base capability every smart directory page
    // depends on, so it is always tracked for advisory evaluation.
    plan.dependencyTargets.append(SmartDirTarget::FileName);
    if (containsTarget(plan.effectiveTargets, SmartDirTarget::Content)
        && rootCovered(roots, index.isInContentIndex)) {
        appendUnique(&plan.dependencyTargets, SmartDirTarget::Content);
    }
    if (containsTarget(plan.effectiveTargets, SmartDirTarget::Ocr)
        && rootCovered(roots, index.isInOcrTextIndex)) {
        appendUnique(&plan.dependencyTargets, SmartDirTarget::Ocr);
    }
    return plan;
}

bool SmartDirQueryPlanner::containsTarget(const QList<SmartDirTarget> &targets,
                                          SmartDirTarget target)
{
    return targets.contains(target);
}
