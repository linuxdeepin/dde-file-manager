// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirtypeextensions.h"

#include <dfm-search/semanticfiletypes.h>

#include <QHash>
#include <QSet>

#include <algorithm>

DPSMARTDIR_BEGIN_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

QStringList normalizeList(const QStringList &extensions)
{
    QStringList result;
    for (QString extension : extensions) {
        extension = extension.trimmed();
        while (extension.startsWith(QLatin1Char('.')))
            extension.remove(0, 1);
        extension = extension.toLower();
        if (!extension.isEmpty() && !result.contains(extension))
            result.append(extension);
    }
    return result;
}

QStringList sortedCopy(QStringList extensions)
{
    extensions.sort();
    return extensions;
}

bool isGeneralType(const QString &type)
{
    return type == QLatin1String("document")
            || type == QLatin1String("spreadsheet")
            || type == QLatin1String("presentation");
}

const QHash<QString, QString> &typeRuleIds()
{
    static const QHash<QString, QString> map {
        { QStringLiteral("word"), QStringLiteral("filetype_word") },
        { QStringLiteral("pdf"), QStringLiteral("filetype_pdf") },
        { QStringLiteral("excel"), QStringLiteral("filetype_excel") },
        { QStringLiteral("ppt"), QStringLiteral("filetype_ppt") },
        { QStringLiteral("document"), QStringLiteral("filetype_document_general") },
        { QStringLiteral("spreadsheet"), QStringLiteral("filetype_spreadsheet_general") },
        { QStringLiteral("presentation"), QStringLiteral("filetype_presentation_general") },
        { QStringLiteral("image"), QStringLiteral("filetype_image") },
        { QStringLiteral("video"), QStringLiteral("filetype_video") },
        { QStringLiteral("audio"), QStringLiteral("filetype_audio") },
        { QStringLiteral("archive"), QStringLiteral("filetype_archive") },
        { QStringLiteral("application"), QStringLiteral("filetype_application") },
        { QStringLiteral("design"), QStringLiteral("filetype_design_source") }
    };
    return map;
}

const QHash<QString, QStringList> &typeExtensions()
{
    static const QHash<QString, QStringList> map = []() {
        QHash<QString, QStringList> result;
        const QHash<QString, QString> &rules = typeRuleIds();
        for (auto it = rules.cbegin(); it != rules.cend(); ++it) {
            const QStringList extensions =
                    SemanticFileTypes::extensionsForRule(it.value());
            if (!extensions.isEmpty())
                result.insert(it.key(), normalizeList(extensions));
        }
        return result;
    }();
    return map;
}

}   // namespace

namespace SmartDirTypeExtensions {

QStringList knownTypes()
{
    return { QStringLiteral("word"), QStringLiteral("pdf"), QStringLiteral("excel"),
             QStringLiteral("ppt"), QStringLiteral("document"), QStringLiteral("spreadsheet"),
             QStringLiteral("presentation"), QStringLiteral("image"), QStringLiteral("video"),
             QStringLiteral("audio"), QStringLiteral("archive"), QStringLiteral("application"),
             QStringLiteral("design") };
}

bool containsType(const QString &type)
{
    return typeRuleIds().contains(type);
}

QStringList extensionsFor(const QString &type)
{
    return typeExtensions().value(type);
}

QStringList normalizeExtensions(const QStringList &extensions)
{
    return normalizeList(extensions);
}

bool resolve(const QStringList &fileTypes,
             const QStringList &customExtensions,
             QStringList *extensions,
             QString *error)
{
    const auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };

    QStringList result;
    for (const QString &type : fileTypes) {
        if (!containsType(type))
            return fail(QStringLiteral("unknown file type"));
        const QStringList values = extensionsFor(type);
        if (values.isEmpty())
            return fail(QStringLiteral("file type has no extensions"));
        result.append(values);
    }
    result.append(normalizeList(customExtensions));
    if (extensions)
        *extensions = normalizeList(result);
    return true;
}

QStringList typesForExtensions(const QStringList &extensions)
{
    const QStringList expected = normalizeList(extensions);
    if (expected.isEmpty())
        return {};

    const QStringList expectedSorted = sortedCopy(expected);
    const QHash<QString, QStringList> &types = typeExtensions();
    const QStringList orderedTypes = knownTypes();

    QStringList exactMatches;
    for (const QString &type : orderedTypes) {
        if (sortedCopy(types.value(type)) == expectedSorted)
            exactMatches.append(type);
    }
    if (!exactMatches.isEmpty())
        return exactMatches;

    const QSet<QString> expectedSet(expected.cbegin(), expected.cend());
    QStringList subsetMatches;
    for (const QString &type : orderedTypes) {
        const QStringList typeExtensions = normalizeList(types.value(type));
        if (typeExtensions.isEmpty())
            continue;
        const bool contained = std::all_of(typeExtensions.cbegin(), typeExtensions.cend(),
                                           [&expectedSet](const QString &extension) {
                                               return expectedSet.contains(extension);
                                           });
        if (contained)
            subsetMatches.append(type);
    }

    QStringList generalMatches;
    for (const QString &type : subsetMatches) {
        if (isGeneralType(type))
            generalMatches.append(type);
    }
    if (!generalMatches.isEmpty())
        return generalMatches;
    return subsetMatches;
}

}   // namespace SmartDirTypeExtensions

DPSMARTDIR_END_NAMESPACE
