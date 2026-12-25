// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirindexadvisory.h"

DPSMARTDIR_USE_NAMESPACE

namespace {

constexpr char kStateIdle[] { "Idle" };
constexpr char kStateRunning[] { "Running" };
constexpr char kStateFailed[] { "Failed" };
constexpr char kStateWaitingPower[] { "WaitingPower" };
constexpr char kStateWaitingPowerSave[] { "WaitingPowerSave" };
constexpr char kStateWaitingIdle[] { "WaitingIdle" };
constexpr char kStateWaitingUpgrade[] { "WaitingUpgrade" };

QString waitingStateForPriority(int priority)
{
    switch (priority) {
    case 0:
        return QString::fromLatin1(kStateWaitingPower);
    case 1:
        return QString::fromLatin1(kStateWaitingPowerSave);
    case 2:
        return QString::fromLatin1(kStateWaitingIdle);
    case 3:
        return QString::fromLatin1(kStateWaitingUpgrade);
    default:
        return QString();
    }
}

int waitingPriority(const QString &state)
{
    if (state == QLatin1String(kStateWaitingPower))
        return 0;
    if (state == QLatin1String(kStateWaitingPowerSave))
        return 1;
    if (state == QLatin1String(kStateWaitingIdle))
        return 2;
    if (state == QLatin1String(kStateWaitingUpgrade))
        return 3;
    return -1;
}

SmartDirHintAction action(const char *id, const QString &label)
{
    return SmartDirHintAction { QString::fromLatin1(id), label };
}

QString readyMask(bool fileNameReady, bool contentReady, bool ocrReady)
{
    QString mask;
    if (fileNameReady)
        mask.append(QLatin1Char('F'));
    if (contentReady)
        mask.append(QLatin1Char('C'));
    if (ocrReady)
        mask.append(QLatin1Char('O'));
    return mask.isEmpty() ? QStringLiteral("NONE") : mask;
}

QString p5Key(bool contentRunning, bool ocrRunning, const QString &mask)
{
    return QStringLiteral("P5_RUNNING_C%1_O%2_%3")
            .arg(contentRunning ? 1 : 0)
            .arg(ocrRunning ? 1 : 0)
            .arg(mask);
}

QString waitingIssueText(const QString &targetLabel, const QString &state)
{
    if (state == QLatin1String(kStateWaitingPower))
        return SmartDirIndexAdvisory::tr("%1 index paused on battery").arg(targetLabel);
    if (state == QLatin1String(kStateWaitingPowerSave))
        return SmartDirIndexAdvisory::tr("%1 index paused in power saving mode").arg(targetLabel);
    if (state == QLatin1String(kStateWaitingIdle))
        return SmartDirIndexAdvisory::tr("%1 index waiting for the device to be idle").arg(targetLabel);
    return SmartDirIndexAdvisory::tr("%1 index waiting for service upgrade").arg(targetLabel);
}

void appendIssue(QList<SmartDirIndexIssue> *issues,
                 const QString &key,
                 SmartDirHintLevel level,
                 const QString &text)
{
    for (const SmartDirIndexIssue &issue : std::as_const(*issues)) {
        if (issue.key == key)
            return;
    }
    issues->append(SmartDirIndexIssue { key, level, text });
}

}   // namespace

bool SmartDirIndexAdvisory::isFailure(const SmartDirIndexRuntime &runtime)
{
    return runtime.enabled
            && (runtime.serviceUnavailable || runtime.state == QLatin1String(kStateFailed));
}

bool SmartDirIndexAdvisory::isWaiting(const SmartDirIndexRuntime &runtime)
{
    return runtime.enabled && waitingPriority(runtime.state) >= 0;
}

SmartDirIndexEvaluation SmartDirIndexAdvisory::evaluateForDefinition(
        const SmartDirDefinition &definition,
        bool p6Pending)
{
    SmartDirIndexEvaluation evaluation;
    const SmartDirIndexSnapshot index = SmartDirIndexSnapshot::current();
    evaluation.runtime = SmartDirIndexMonitor::instance()->snapshot();
    evaluation.roots = SmartDirQueryPlanner::resolveValidRoots(definition);
    evaluation.plan = SmartDirQueryPlanner::planTargets(definition, evaluation.roots, index);
    evaluation.advisory = evaluate(evaluation.plan, evaluation.runtime, p6Pending,
                                   index.fileNameIndexReady);
    return evaluation;
}

SmartDirAdvisoryResult SmartDirIndexAdvisory::evaluate(const SmartDirTargetPlan &plan,
                                                       const SmartDirIndexRuntimeSnapshot &runtime,
                                                       bool p6Pending,
                                                       bool fileNameIndexReady)
{
    SmartDirAdvisoryResult result;
    const bool dependsContent = plan.dependencyTargets.contains(SmartDirTarget::Content);
    const bool dependsOcr = plan.dependencyTargets.contains(SmartDirTarget::Ocr);
    const bool fileNameEnabled = runtime.fileName.enabled;
    // The file index reports Running for ordinary incremental tasks (new or
    // renamed files) as well as full builds. Only an unready index can make
    // results incomplete; a ready index stays searchable during incremental
    // updates and must not flash P3 over P5.
    const bool fileNameBuilding = runtime.fileName.state == QLatin1String(kStateRunning)
            && !fileNameIndexReady;

    // Build the complete unresolved issue list first (rule bar tooltip and
    // workspace empty-state use). P6 completion is not an issue.

    if (!fileNameEnabled) {
        appendIssue(&result.issues, QStringLiteral("ISSUE_FILE_OFF"),
                    SmartDirHintLevel::P0, tr("File index is off"));
    } else if (isFailure(runtime.fileName)) {
        appendIssue(&result.issues, QStringLiteral("ISSUE_FILE_FAIL"),
                    SmartDirHintLevel::P2, tr("File index error"));
    } else if (fileNameBuilding) {
        appendIssue(&result.issues, QStringLiteral("ISSUE_FILE_RUNNING"),
                    SmartDirHintLevel::P3, tr("File index is building"));
    }

    if (dependsContent) {
        if (!runtime.content.enabled) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_CONTENT_OFF"),
                        SmartDirHintLevel::P1, tr("Full-text search is off"));
        } else if (isFailure(runtime.content)) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_CONTENT_FAIL"),
                        SmartDirHintLevel::P2, tr("Content index update failed"));
        } else if (isWaiting(runtime.content)) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_CONTENT_WAITING_%1").arg(runtime.content.state),
                        SmartDirHintLevel::P4, waitingIssueText(tr("Content"), runtime.content.state));
        } else if (runtime.content.state == QLatin1String(kStateRunning)) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_CONTENT_RUNNING"),
                        SmartDirHintLevel::P5, tr("Content index is updating"));
        }
    }

    if (dependsOcr) {
        if (!runtime.ocr.enabled) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_OCR_OFF"),
                        SmartDirHintLevel::P1, tr("Image content search is off"));
        } else if (isFailure(runtime.ocr)) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_OCR_FAIL"),
                        SmartDirHintLevel::P2, tr("Image content index update failed"));
        } else if (isWaiting(runtime.ocr)) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_OCR_WAITING_%1").arg(runtime.ocr.state),
                        SmartDirHintLevel::P4, waitingIssueText(tr("Image content"), runtime.ocr.state));
        } else if (runtime.ocr.state == QLatin1String(kStateRunning)) {
            appendIssue(&result.issues, QStringLiteral("ISSUE_OCR_RUNNING"),
                        SmartDirHintLevel::P5, tr("Image content index is updating"));
        }
    }

    // P0: file index switch off completely blocks the directory.
    if (!fileNameEnabled) {
        SmartDirHint hint;
        hint.key = QStringLiteral("P0_FILE_OFF");
        hint.level = SmartDirHintLevel::P0;
        hint.icon = QStringLiteral("warning");
        hint.text = tr("File index is off; unable to get files for this directory");
        hint.actions = { action(SmartDirHintActionId::kEnableFileIndex, tr("Enable")),
                         action(SmartDirHintActionId::kOpenSettings, tr("View")) };
        result.hint = hint;
        return result;
    }

    // P1: depended content / OCR index is switched off.
    const bool contentOff = dependsContent && !runtime.content.enabled;
    const bool ocrOff = dependsOcr && !runtime.ocr.enabled;
    if (contentOff || ocrOff) {
        const bool onlyContentTarget = plan.effectiveTargets.size() == 1
                && plan.effectiveTargets.first() == SmartDirTarget::Content;
        SmartDirHint hint;
        hint.level = SmartDirHintLevel::P1;
        hint.icon = QStringLiteral("warning");
        if (onlyContentTarget && contentOff) {
            hint.key = QStringLiteral("P1_ONLY_CONTENT_OFF");
            hint.text = tr("Full-text search is off; unable to get files for this directory");
        } else if (contentOff && ocrOff) {
            hint.key = QStringLiteral("P1_BOTH_OFF");
            hint.text = tr("Full-text and image content search are off; directory results may be incomplete");
        } else if (contentOff) {
            hint.key = QStringLiteral("P1_CONTENT_OFF");
            hint.text = tr("Full-text search is off; unable to match file contents");
        } else {
            hint.key = QStringLiteral("P1_OCR_OFF");
            hint.text = tr("Image content search is off; unable to match text in images");
        }
        hint.actions = { action(SmartDirHintActionId::kEnableMissingIndexes, tr("Enable")),
                         action(SmartDirHintActionId::kOpenSettings, tr("View")) };
        result.hint = hint;
        return result;
    }

    // P2: file index failure blocks data; partial content/OCR failure leaves
    // the remaining targets usable.
    if (isFailure(runtime.fileName)) {
        SmartDirHint hint;
        hint.key = QStringLiteral("P2_FILE_FAIL");
        hint.level = SmartDirHintLevel::P2;
        hint.icon = QStringLiteral("warning");
        hint.text = tr("File index error; unable to get complete directory files");
        hint.actions = { action(SmartDirHintActionId::kForceUpdate, tr("Retry update")),
                         action(SmartDirHintActionId::kOpenSettings, tr("View")) };
        result.hint = hint;
        return result;
    }
    if ((dependsContent && isFailure(runtime.content))
        || (dependsOcr && isFailure(runtime.ocr))) {
        SmartDirHint hint;
        hint.key = QStringLiteral("P2_PART_FAIL");
        hint.level = SmartDirHintLevel::P2;
        hint.icon = QStringLiteral("warning");
        hint.text = tr("Some index updates failed; directory results may be incomplete");
        hint.actions = { action(SmartDirHintActionId::kForceUpdate, tr("Retry update")),
                         action(SmartDirHintActionId::kOpenSettings, tr("View")) };
        result.hint = hint;
        return result;
    }

    // P3: file index is building and cannot answer queries reliably.
    if (fileNameBuilding) {
        SmartDirHint hint;
        hint.key = QStringLiteral("P3_FILE_RUNNING");
        hint.level = SmartDirHintLevel::P3;
        hint.spinner = true;
        hint.text = tr("File index is building; directory results are temporarily incomplete");
        hint.actions = { action(SmartDirHintActionId::kOpenSettings, tr("View")) };
        result.hint = hint;
        return result;
    }

    // P4: depended content/OCR index paused (battery > power save > idle > upgrade).
    int waiting = -1;
    if (dependsContent && isWaiting(runtime.content))
        waiting = waitingPriority(runtime.content.state);
    if (dependsOcr && isWaiting(runtime.ocr)) {
        const int ocrPriority = waitingPriority(runtime.ocr.state);
        if (waiting < 0 || ocrPriority < waiting)
            waiting = ocrPriority;
    }
    if (waiting >= 0) {
        const QString state = waitingStateForPriority(waiting);
        SmartDirHint hint;
        hint.level = SmartDirHintLevel::P4;
        hint.icon = QStringLiteral("waiting");
        if (state == QLatin1String(kStateWaitingPower)) {
            hint.key = QStringLiteral("P4_BATTERY");
            hint.text = tr("Currently on battery; some content indexing is paused");
        } else if (state == QLatin1String(kStateWaitingPowerSave)) {
            hint.key = QStringLiteral("P4_POWERSAVE");
            hint.text = tr("Power saving mode is enabled; some content indexing is paused");
        } else if (state == QLatin1String(kStateWaitingIdle)) {
            hint.key = QStringLiteral("P4_IDLE");
            hint.text = tr("Waiting for the device to be idle before updating; some content indexing is paused");
        } else {
            hint.key = QStringLiteral("P4_UPGRADE");
            hint.text = tr("Waiting for index service upgrade; some content indexing is paused");
        }
        const char *actionId = state == QLatin1String(kStateWaitingUpgrade)
                ? SmartDirHintActionId::kForceUpdate
                : SmartDirHintActionId::kBypassPause;
        const QString actionLabel = state == QLatin1String(kStateWaitingUpgrade)
                ? tr("Retry update")
                : tr("Continue updating");
        hint.actions = { action(actionId, actionLabel),
                         action(SmartDirHintActionId::kOpenSettings, tr("View")) };
        result.hint = hint;
        return result;
    }

    // P5: depended content/OCR index is updating. Derive the copy from the
    // actually effective/ready targets; never claim targets that are not used.
    const bool contentRunning = dependsContent && runtime.content.enabled
            && runtime.content.state == QLatin1String(kStateRunning);
    const bool ocrRunning = dependsOcr && runtime.ocr.enabled
            && runtime.ocr.state == QLatin1String(kStateRunning);
    if (contentRunning || ocrRunning) {
        const bool fileNameReady = plan.effectiveTargets.contains(SmartDirTarget::FileName);
        const bool contentReady = plan.effectiveTargets.contains(SmartDirTarget::Content)
                && runtime.content.enabled
                && runtime.content.state == QLatin1String(kStateIdle);
        const bool ocrReady = plan.effectiveTargets.contains(SmartDirTarget::Ocr)
                && runtime.ocr.enabled
                && runtime.ocr.state == QLatin1String(kStateIdle);

        QStringList readyNames;
        if (fileNameReady)
            readyNames.append(tr("file name"));
        if (contentReady)
            readyNames.append(tr("file content"));
        if (ocrReady)
            readyNames.append(tr("image content"));

        SmartDirHint hint;
        hint.level = SmartDirHintLevel::P5;
        hint.spinner = true;
        hint.key = p5Key(contentRunning, ocrRunning,
                         readyMask(fileNameReady, contentReady, ocrReady));
        if (readyNames.isEmpty()) {
            hint.text = tr("Index is updating; current results may be incomplete");
        } else if (readyNames == QStringList { tr("file name") }) {
            hint.text = tr("Index is updating; only file name matches are shown");
        } else {
            hint.text = tr("Index is updating; %1 matches are shown")
                                .arg(readyNames.join(QStringLiteral(", ")));
        }
        hint.actions = { action(SmartDirHintActionId::kOpenSettings, tr("View")) };
        result.hint = hint;
        return result;
    }

    // P6: completion prompt only after an actually shown P3/P5 transitioned
    // back to Idle with all issues resolved.
    if (p6Pending) {
        SmartDirHint hint;
        hint.key = QStringLiteral("P6_COMPLETED");
        hint.level = SmartDirHintLevel::P6;
        hint.icon = QStringLiteral("ok");
        hint.text = tr("Index update completed; refresh to view complete directory results");
        hint.actions = { action(SmartDirHintActionId::kRefreshNow, tr("Refresh now")) };
        result.hint = hint;
    }
    return result;
}
