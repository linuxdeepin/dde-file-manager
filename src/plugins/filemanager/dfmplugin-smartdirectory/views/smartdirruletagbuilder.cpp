// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirruletagbuilder.h"

#include "query/smartdirtimeevaluator.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QHash>
#include <QStringList>

DPSMARTDIR_USE_NAMESPACE

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("SmartDirRuleBar", text);
}

QString fieldText(SmartDirTimeField field)
{
    return field == SmartDirTimeField::Created ? tr("created") : tr("modified");
}

QString calendarText(SmartDirCalendar calendar)
{
    switch (calendar) {
    case SmartDirCalendar::Today:
        return tr("today");
    case SmartDirCalendar::Yesterday:
        return tr("yesterday");
    case SmartDirCalendar::ThisWeek:
        return tr("this week");
    case SmartDirCalendar::LastWeek:
        return tr("last week");
    case SmartDirCalendar::ThisMonth:
        return tr("this month");
    case SmartDirCalendar::LastMonth:
        return tr("last month");
    case SmartDirCalendar::ThisYear:
        return tr("this year");
    case SmartDirCalendar::LastYear:
        return tr("last year");
    }
    return QString();
}

QString unitText(SmartDirTimeUnit unit)
{
    switch (unit) {
    case SmartDirTimeUnit::Day:
        return tr("days");
    case SmartDirTimeUnit::Week:
        return tr("weeks");
    case SmartDirTimeUnit::Month:
        return tr("months");
    case SmartDirTimeUnit::Year:
        return tr("years");
    }
    return QString();
}

QString timeText(const SmartDirTimeCondition &condition, const QDateTime &now)
{
    Q_UNUSED(now)
    const QString field = fieldText(condition.field);
    switch (condition.semantic) {
    case SmartDirTimeSemantic::Calendar:
        return QStringLiteral("%1 %2").arg(calendarText(condition.calendar), field);
    case SmartDirTimeSemantic::Relative:
        return QStringLiteral("%1 %2 %3").arg(tr("last"),
                                              QString::number(condition.durationValue),
                                              QStringLiteral("%1 %2").arg(unitText(condition.durationUnit), field));
    case SmartDirTimeSemantic::Fixed:
        return QStringLiteral("%1–%2 %3").arg(condition.start.toString(QStringLiteral("MM/dd")),
                                              condition.end.toString(QStringLiteral("MM/dd")),
                                              field);
    }
    return field;
}

QString timeTooltip(const SmartDirTimeCondition &condition, const QDateTime &now)
{
    QString tooltip = timeText(condition, now);
    const auto range = SmartDirTimeEvaluator::resolve(condition, now);
    if (range.has_value()) {
        tooltip += QLatin1Char('\n')
                + QStringLiteral("%1 – %2").arg(range->start.toString(Qt::ISODate),
                                                range->end.toString(Qt::ISODate));
        tooltip += QLatin1Char('\n')
                + (condition.semantic == SmartDirTimeSemantic::Fixed
                           ? tr("Fixed range")
                           : tr("Recalculated on refresh"));
    }
    if (condition.field == SmartDirTimeField::Created)
        tooltip += QLatin1Char('\n') + tr("Creation time");
    else
        tooltip += QLatin1Char('\n') + tr("Modification time");
    return tooltip;
}

QString typeText(const QString &type)
{
    static const QHash<QString, QString> names {
        { QStringLiteral("word"), tr("Word") },
        { QStringLiteral("pdf"), tr("PDF") },
        { QStringLiteral("excel"), tr("Excel") },
        { QStringLiteral("ppt"), tr("PPT") },
        { QStringLiteral("document"), tr("Documents") },
        { QStringLiteral("spreadsheet"), tr("Spreadsheets") },
        { QStringLiteral("presentation"), tr("Presentations") },
        { QStringLiteral("image"), tr("Images") },
        { QStringLiteral("video"), tr("Videos") },
        { QStringLiteral("audio"), tr("Audio") },
        { QStringLiteral("archive"), tr("Archives") },
        { QStringLiteral("application"), tr("Applications") },
        { QStringLiteral("design"), tr("Design files") }
    };
    return names.value(type, type);
}

QString targetScope(const QStringList &targets)
{
    if (targets.size() >= 3)
        return QString();

    QStringList names;
    for (const QString &target : targets) {
        if (target == QLatin1String("fileName"))
            names.append(tr("file name"));
        else if (target == QLatin1String("content"))
            names.append(tr("content"));
        else if (target == QLatin1String("ocr"))
            names.append(tr("OCR"));
    }
    return names.isEmpty() ? QString() : tr("Search in: %1").arg(names.join(QStringLiteral(", ")));
}

QString sizeValue(qint64 bytes)
{
    const double value = static_cast<double>(bytes);
    if (bytes >= 1024LL * 1024LL * 1024LL)
        return QStringLiteral("%1 GB").arg(value / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
    if (bytes >= 1024LL * 1024LL)
        return QStringLiteral("%1 MB").arg(value / (1024.0 * 1024.0), 0, 'f', 1);
    if (bytes >= 1024LL)
        return QStringLiteral("%1 KB").arg(value / 1024.0, 0, 'f', 1);
    return QStringLiteral("%1 B").arg(bytes);
}

QString sizeText(const SmartDirSize &size)
{
    if (size.min.has_value() && size.max.has_value()) {
        return QStringLiteral("%1%2 – %3%4")
                .arg(size.minInclusive ? QStringLiteral("≥") : QStringLiteral(">"),
                     sizeValue(size.min.value()),
                     size.maxInclusive ? QStringLiteral("≤") : QStringLiteral("<"),
                     sizeValue(size.max.value()));
    }
    if (size.min.has_value()) {
        return QStringLiteral("%1 %2").arg(size.minInclusive ? QStringLiteral("≥") : QStringLiteral(">"),
                                           sizeValue(size.min.value()));
    }
    return QStringLiteral("%1 %2").arg(size.maxInclusive ? QStringLiteral("≤") : QStringLiteral("<"),
                                       sizeValue(size.max.value()));
}

QString locationTooltip(const SmartDirDefinition &definition)
{
    QStringList paths;
    bool currentOnly = false;
    for (const SmartDirRoot &root : definition.roots) {
        paths.append(root.url.toLocalFile());
        if (!root.recursive)
            currentOnly = true;
    }

    QString tooltip = paths.join(QLatin1Char('\n'));
    if (currentOnly)
        tooltip += QLatin1Char('\n') + tr("Current folder only");
    return tooltip;
}

}   // namespace

QList<SmartDirRuleTag> SmartDirRuleTagBuilder::build(const SmartDirDefinition &definition,
                                                     const QDateTime &now)
{
    QList<SmartDirRuleTag> tags;

    if (!definition.keywords.isEmpty()) {
        QStringList visible = definition.keywords.mid(0, 2);
        if (definition.keywords.size() > 2)
            visible.append(QStringLiteral("+%1").arg(definition.keywords.size() - 2));

        QString tooltip = definition.keywords.join(QLatin1Char('\n'));
        const QString scope = targetScope(definition.targets);
        if (!scope.isEmpty())
            tooltip += QLatin1Char('\n') + scope;

        tags.append({ QStringLiteral("system-search-symbolic"),
                      visible.join(QStringLiteral(" ")), tooltip });
    }

    if (!definition.fileTypes.isEmpty() || !definition.extensions.isEmpty()) {
        QStringList visible;
        for (const QString &type : definition.fileTypes.mid(0, 2))
            visible.append(typeText(type));
        for (const QString &extension : definition.extensions.mid(0, 2))
            visible.append(extension.toUpper());

        const int total = definition.fileTypes.size() + definition.extensions.size();
        if (total > visible.size())
            visible.append(QStringLiteral("+%1").arg(total - visible.size()));

        QStringList tooltipParts;
        for (const QString &type : definition.fileTypes)
            tooltipParts.append(typeText(type));
        for (const QString &extension : definition.extensions)
            tooltipParts.append(extension.toUpper());

        tags.append({ QStringLiteral("text-x-generic-symbolic"),
                      visible.join(QStringLiteral(", ")),
                      tooltipParts.join(QLatin1Char('\n')) });
    }

    for (const SmartDirTimeCondition &condition : definition.timeConditions) {
        tags.append({ QStringLiteral("appointment-new-symbolic"),
                      timeText(condition, now),
                      timeTooltip(condition, now) });
    }

    if (!definition.roots.isEmpty()) {
        QStringList visible;
        for (const SmartDirRoot &root : definition.roots.mid(0, 2)) {
            const QFileInfo info(root.url.toLocalFile());
            visible.append(info.fileName().isEmpty() ? info.absoluteFilePath() : info.fileName());
        }
        if (definition.roots.size() > 2)
            visible.append(QStringLiteral("+%1").arg(definition.roots.size() - 2));

        tags.append({ QStringLiteral("folder-symbolic"),
                      visible.join(QStringLiteral(", ")),
                      locationTooltip(definition) });
    }

    if (!definition.size.isUnbounded()) {
        tags.append({ QStringLiteral("drive-harddisk-symbolic"),
                      sizeText(definition.size),
                      sizeText(definition.size) });
    }

    return tags;
}
