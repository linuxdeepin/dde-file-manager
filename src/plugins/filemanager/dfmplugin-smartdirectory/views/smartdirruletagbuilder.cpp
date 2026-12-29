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

QString fieldText(SmartDirTimeField field)
{
    switch (field) {
    case SmartDirTimeField::Created:
        return SmartDirRuleTagBuilder::tr("created");
    case SmartDirTimeField::Modified:
        return SmartDirRuleTagBuilder::tr("modified");
    case SmartDirTimeField::Accessed:
        return SmartDirRuleTagBuilder::tr("accessed");
    case SmartDirTimeField::BirthOrModify:
        return SmartDirRuleTagBuilder::tr("created or modified");
    }
    return SmartDirRuleTagBuilder::tr("modified");
}

QString calendarText(SmartDirCalendar calendar)
{
    switch (calendar) {
    case SmartDirCalendar::Today:
        return SmartDirRuleTagBuilder::tr("today");
    case SmartDirCalendar::Yesterday:
        return SmartDirRuleTagBuilder::tr("yesterday");
    case SmartDirCalendar::DayBeforeYesterday:
        return SmartDirRuleTagBuilder::tr("the day before yesterday");
    case SmartDirCalendar::ThisWeek:
        return SmartDirRuleTagBuilder::tr("this week");
    case SmartDirCalendar::LastWeek:
        return SmartDirRuleTagBuilder::tr("last week");
    case SmartDirCalendar::ThisMonth:
        return SmartDirRuleTagBuilder::tr("this month");
    case SmartDirCalendar::LastMonth:
        return SmartDirRuleTagBuilder::tr("last month");
    case SmartDirCalendar::ThisYear:
        return SmartDirRuleTagBuilder::tr("this year");
    case SmartDirCalendar::LastYear:
        return SmartDirRuleTagBuilder::tr("last year");
    }
    return QString();
}

QString timeText(const SmartDirTimeCondition &condition)
{
    const QString field = fieldText(condition.field);
    switch (condition.semantic) {
    case SmartDirTimeSemantic::Calendar:
        return QStringLiteral("%1 %2").arg(calendarText(condition.calendar), field);
    case SmartDirTimeSemantic::Relative:
        return QStringLiteral("%1 %2 %3").arg(SmartDirRuleTagBuilder::tr("last"),
                                              QString::number(condition.durationValue),
                                              QStringLiteral("%1 %2").arg(SmartDirRuleTagBuilder::tr("days"), field));
    case SmartDirTimeSemantic::Fixed: {
        const bool hasStart = condition.start.isValid();
        const bool hasEnd = condition.end.isValid();
        const QString startText = hasStart
                ? condition.start.toLocalTime().toString(QStringLiteral("MM/dd"))
                : QString();
        const QString endText = hasEnd
                ? condition.end.toLocalTime().toString(QStringLiteral("MM/dd"))
                : QString();
        if (hasStart && hasEnd)
            return QStringLiteral("%1–%2 %3").arg(startText, endText, field);
        if (hasStart)
            return QStringLiteral("%1– %2").arg(startText, field);
        return QStringLiteral("–%1 %2").arg(endText, field);
    }
    }
    return field;
}

QStringList timeDetails(const SmartDirTimeCondition &condition, const QDateTime &now)
{
    QStringList details { timeText(condition) };
    const auto range = SmartDirTimeEvaluator::resolve(condition, now);
    if (range.has_value()) {
        details.append(QStringLiteral("%1 – %2").arg(range->start.toString(Qt::ISODate),
                                                     range->end.toString(Qt::ISODate)));
        details.append(condition.semantic == SmartDirTimeSemantic::Fixed
                               ? SmartDirRuleTagBuilder::tr("Fixed range")
                               : SmartDirRuleTagBuilder::tr("Recalculated on refresh"));
    }
    switch (condition.field) {
    case SmartDirTimeField::Created:
        details.append(SmartDirRuleTagBuilder::tr("Creation time"));
        break;
    case SmartDirTimeField::Modified:
        details.append(SmartDirRuleTagBuilder::tr("Modification time"));
        break;
    case SmartDirTimeField::Accessed:
        details.append(SmartDirRuleTagBuilder::tr("Access time"));
        break;
    case SmartDirTimeField::BirthOrModify:
        details.append(SmartDirRuleTagBuilder::tr("Creation or modification time"));
        break;
    }
    return details;
}

QString typeText(const QString &type)
{
    static const QHash<QString, QString> names {
        { QStringLiteral("word"), SmartDirRuleTagBuilder::tr("Word") },
        { QStringLiteral("pdf"), SmartDirRuleTagBuilder::tr("PDF") },
        { QStringLiteral("excel"), SmartDirRuleTagBuilder::tr("Excel") },
        { QStringLiteral("ppt"), SmartDirRuleTagBuilder::tr("PPT") },
        { QStringLiteral("document"), SmartDirRuleTagBuilder::tr("Documents") },
        { QStringLiteral("spreadsheet"), SmartDirRuleTagBuilder::tr("Spreadsheets") },
        { QStringLiteral("presentation"), SmartDirRuleTagBuilder::tr("Presentations") },
        { QStringLiteral("image"), SmartDirRuleTagBuilder::tr("Images") },
        { QStringLiteral("video"), SmartDirRuleTagBuilder::tr("Videos") },
        { QStringLiteral("audio"), SmartDirRuleTagBuilder::tr("Audio") },
        { QStringLiteral("archive"), SmartDirRuleTagBuilder::tr("Archives") },
        { QStringLiteral("application"), SmartDirRuleTagBuilder::tr("Applications") },
        { QStringLiteral("design"), SmartDirRuleTagBuilder::tr("Design files") }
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
            names.append(SmartDirRuleTagBuilder::tr("file name"));
        else if (target == QLatin1String("content"))
            names.append(SmartDirRuleTagBuilder::tr("content"));
        else if (target == QLatin1String("ocr"))
            names.append(SmartDirRuleTagBuilder::tr("OCR"));
    }
    return names.isEmpty() ? QString() : SmartDirRuleTagBuilder::tr("Search in: %1").arg(names.join(QStringLiteral(", ")));
}

struct SizeDisplay
{
    QString number;
    QString unit;
};

QString formatSizeNumber(double value)
{
    QString text = QString::number(value, 'f', 1);
    if (text.endsWith(QLatin1String(".0")))
        text.chop(2);
    return text;
}

SizeDisplay sizeDisplay(qint64 bytes)
{
    const double value = static_cast<double>(bytes);
    if (bytes >= 1024LL * 1024LL * 1024LL)
        return { formatSizeNumber(value / (1024.0 * 1024.0 * 1024.0)), QStringLiteral("GB") };
    if (bytes >= 1024LL * 1024LL)
        return { formatSizeNumber(value / (1024.0 * 1024.0)), QStringLiteral("MB") };
    if (bytes >= 1024LL)
        return { formatSizeNumber(value / 1024.0), QStringLiteral("KB") };
    return { QString::number(bytes), QStringLiteral("B") };
}

QString sizeValue(qint64 bytes)
{
    const SizeDisplay display = sizeDisplay(bytes);
    return QStringLiteral("%1 %2").arg(display.number, display.unit);
}

QString sizeText(const SmartDirSize &size)
{
    if (size.min.has_value() && size.max.has_value()) {
        const SizeDisplay minDisplay = sizeDisplay(size.min.value());
        const SizeDisplay maxDisplay = sizeDisplay(size.max.value());
        if (size.minInclusive && size.maxInclusive) {
            if (minDisplay.unit == maxDisplay.unit) {
                return SmartDirRuleTagBuilder::tr("Between %1-%2 %3")
                        .arg(minDisplay.number, maxDisplay.number, minDisplay.unit);
            }
            return SmartDirRuleTagBuilder::tr("Between %1 and %2")
                    .arg(sizeValue(size.min.value()), sizeValue(size.max.value()));
        }

        const QString lower = size.minInclusive
                ? SmartDirRuleTagBuilder::tr("Greater than or equal to %1").arg(sizeValue(size.min.value()))
                : SmartDirRuleTagBuilder::tr("Greater than %1").arg(sizeValue(size.min.value()));
        const QString upper = size.maxInclusive
                ? SmartDirRuleTagBuilder::tr("Less than or equal to %1").arg(sizeValue(size.max.value()))
                : SmartDirRuleTagBuilder::tr("Less than %1").arg(sizeValue(size.max.value()));
        return SmartDirRuleTagBuilder::tr("%1 and %2").arg(lower, upper);
    }
    if (size.min.has_value()) {
        return size.minInclusive
                ? SmartDirRuleTagBuilder::tr("Greater than or equal to %1").arg(sizeValue(size.min.value()))
                : SmartDirRuleTagBuilder::tr("Greater than %1").arg(sizeValue(size.min.value()));
    }
    return size.maxInclusive
            ? SmartDirRuleTagBuilder::tr("Less than or equal to %1").arg(sizeValue(size.max.value()))
            : SmartDirRuleTagBuilder::tr("Less than %1").arg(sizeValue(size.max.value()));
}

QStringList locationDetails(const SmartDirDefinition &definition)
{
    QStringList details;
    bool currentOnly = false;
    for (const SmartDirRoot &root : definition.roots) {
        details.append(root.url.toLocalFile());
        if (!root.recursive)
            currentOnly = true;
    }

    if (currentOnly)
        details.append(SmartDirRuleTagBuilder::tr("Current folder only"));
    return details;
}

}   // namespace

QList<SmartDirRuleTag> SmartDirRuleTagBuilder::build(const SmartDirDefinition &definition,
                                                     const QDateTime &now,
                                                     const TypeExtensionResolver &typeResolver)
{
    QList<SmartDirRuleTag> tags;

    if (!definition.keywords.isEmpty()) {
        QStringList visible = definition.keywords.mid(0, 2);
        if (definition.keywords.size() > 2)
            visible.append(QStringLiteral("+%1").arg(definition.keywords.size() - 2));

        QStringList details = definition.keywords;
        const QString scope = targetScope(definition.targets);
        if (!scope.isEmpty())
            details.append(scope);

        tags.append({ QStringLiteral("smartdir-tag-keyword"),
                      visible.join(QStringLiteral(" ")),
                      details.join(QLatin1Char('\n')),
                      details });
    }

    if (!definition.fileTypes.isEmpty() || !definition.extensions.isEmpty()) {
        // Types and extensions share one ordered list so the label never grows
        // past two items; everything else is folded into +N. The details list
        // expands each selected category to its contained extensions.
        QStringList all;
        QStringList details;
        for (const QString &type : definition.fileTypes) {
            const QString name = typeText(type);
            all.append(name);

            QStringList contained;
            if (typeResolver)
                contained = typeResolver(type);
            for (QString &extension : contained)
                extension = extension.toUpper();
            contained.removeDuplicates();

            details.append(contained.isEmpty()
                                   ? name
                                   : QStringLiteral("%1 (%2)").arg(name, contained.join(QStringLiteral(", "))));
        }
        for (const QString &extension : definition.extensions) {
            const QString name = extension.toUpper();
            all.append(name);
            details.append(name);
        }

        QStringList visible = all.mid(0, 2);
        if (all.size() > visible.size())
            visible.append(QStringLiteral("+%1").arg(all.size() - visible.size()));

        tags.append({ QStringLiteral("smartdir-tag-file-type"),
                      visible.join(QStringLiteral(", ")),
                      details.join(QLatin1Char('\n')),
                      details });
    }

    for (const SmartDirTimeCondition &condition : definition.timeConditions) {
        const QStringList details = timeDetails(condition, now);
        tags.append({ QStringLiteral("smartdir-tag-time"),
                      details.first(),
                      details.join(QLatin1Char('\n')),
                      details });
    }

    if (!definition.roots.isEmpty()) {
        QStringList visible;
        for (const SmartDirRoot &root : definition.roots.mid(0, 2)) {
            const QFileInfo info(root.url.toLocalFile());
            visible.append(info.fileName().isEmpty() ? info.absoluteFilePath() : info.fileName());
        }
        if (definition.roots.size() > 2)
            visible.append(QStringLiteral("+%1").arg(definition.roots.size() - 2));

        const QStringList details = locationDetails(definition);
        tags.append({ QStringLiteral("smartdir-tag-location"),
                      visible.join(QStringLiteral(", ")),
                      details.join(QLatin1Char('\n')),
                      details });
    }

    if (!definition.size.isUnbounded()) {
        const QString text = sizeText(definition.size);
        tags.append({ QStringLiteral("smartdir-tag-size"),
                      text, text, QStringList { text } });
    }

    return tags;
}
