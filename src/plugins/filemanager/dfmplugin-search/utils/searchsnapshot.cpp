// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "searchsnapshot.h"
#include "searchhelper.h"
#include "topwidget/advancesearchbar_p.h"
#include "searchmanager/searchmanager.h"
#include "searchmanager/searcher/dfmsearch/querystrategies.h"

#include <dfm-base/base/application/application.h>
#include <dfm-base/mimetype/mimetypedisplaymanager.h>

#include <dfm-framework/dpf.h>
#include <dfm-search/dsearch_global.h>

DPSEARCH_USE_NAMESPACE
DFMBASE_USE_NAMESPACE
DFM_SEARCH_USE_NS

namespace {

QString syntaxName(QuerySyntaxType syntax)
{
    switch (syntax) {
    case QuerySyntaxType::Boolean:
        return QStringLiteral("boolean");
    case QuerySyntaxType::Wildcard:
        return QStringLiteral("wildcard");
    case QuerySyntaxType::Simple:
        return QStringLiteral("simple");
    }
    return QStringLiteral("simple");
}

QString calendarName(int dayCode)
{
    switch (dayCode) {
    case 1:
        return QStringLiteral("today");
    case 2:
        return QStringLiteral("yesterday");
    case 7:
        return QStringLiteral("thisWeek");
    case 14:
        return QStringLiteral("lastWeek");
    case 30:
        return QStringLiteral("thisMonth");
    case 60:
        return QStringLiteral("lastMonth");
    case 365:
        return QStringLiteral("thisYear");
    case 730:
        return QStringLiteral("lastYear");
    default:
        return QString();
    }
}

void appendTimeCondition(QVariantList *times,
                         const AdvanceSearchBarPrivate::FilterData &data, int key,
                         const QString &field)
{
    const QString calendar = calendarName(data.value(key).toInt());
    if (calendar.isEmpty())
        return;
    QVariantMap condition;
    condition.insert(QStringLiteral("field"), field);
    condition.insert(QStringLiteral("preset"), calendar);
    times->append(condition);
}

QVariant unwrapVariant(const QVariant &value)
{
    QVariant current = value;
    while (current.userType() == QMetaType::QVariant)
        current = current.value<QVariant>();
    return current;
}

}   // namespace

QString SearchSnapshotBuilder::syntaxForKeyword(const QString &keyword)
{
    return syntaxName(QuerySyntaxUtils::detect(keyword, SearchType::FileName));
}

bool SearchSnapshotBuilder::effectiveIncludeHidden(const QUrl &targetUrl, bool globalShowHidden)
{
    if (globalShowHidden)
        return true;
    return targetUrl.isLocalFile()
            && DFMSEARCH::Global::isHiddenPathOrInHiddenDir(targetUrl.toLocalFile());
}

bool SearchSnapshotBuilder::currentSearchIncludesHidden(const QUrl &targetUrl)
{
    const bool globalShowHidden =
            Application::instance()->genericAttribute(Application::kShowedHiddenFiles).toBool();
    return effectiveIncludeHidden(targetUrl, globalShowHidden);
}

QVariantMap SearchSnapshotBuilder::build(const QUrl &targetUrl,
                                         const QString &keyword,
                                         const QVariant &filterData,
                                         const SearchSnapshotContext &context,
                                         bool globalShowHidden)
{
    QVariantMap snapshot;
    snapshot.insert(QStringLiteral("version"), 1);
    snapshot.insert(QStringLiteral("targetUrl"), targetUrl);
    snapshot.insert(QStringLiteral("keyword"), keyword);
    snapshot.insert(QStringLiteral("syntax"),
                    context.syntax.isEmpty() ? syntaxForKeyword(keyword) : context.syntax);
    snapshot.insert(QStringLiteral("semantic"), context.semantic);
    snapshot.insert(QStringLiteral("targets"),
                    context.targets.isEmpty() ? SearchHelper::enabledSearchTargets()
                                              : context.targets);

    bool recursive = true;
    QString mimeCategory;
    QVariantMap size;
    QVariantList times;

    const QVariant unwrapped = unwrapVariant(filterData);
    if (unwrapped.isValid() && unwrapped.canConvert<AdvanceSearchBarPrivate::FilterData>()) {
        const AdvanceSearchBarPrivate::FilterData data =
                unwrapped.value<AdvanceSearchBarPrivate::FilterData>();

        const QVariant searchRange = data.value(AdvanceSearchBarPrivate::kSearchRange);
        if (searchRange.isValid())
            recursive = searchRange.toBool();

        mimeCategory = data.value(AdvanceSearchBarPrivate::kFileType).toString();
        if (!MimeTypeDisplayManager::isSelectableCategoryId(mimeCategory))
            mimeCategory.clear();

        const QVariant sizeRange = data.value(AdvanceSearchBarPrivate::kSizeRange);
        if (sizeRange.isValid()
            && sizeRange.canConvert<QPair<quint64, quint64>>()) {
            const QPair<quint64, quint64> range =
                    sizeRange.value<QPair<quint64, quint64>>();
            size.insert(QStringLiteral("minBytes"), static_cast<qint64>(range.first * 1024ULL));
            size.insert(QStringLiteral("maxBytes"), static_cast<qint64>(range.second * 1024ULL));
            size.insert(QStringLiteral("minInclusive"), true);
            size.insert(QStringLiteral("maxInclusive"), true);
        }

        appendTimeCondition(&times, data, AdvanceSearchBarPrivate::kDateRange,
                            QStringLiteral("modified"));
        appendTimeCondition(&times, data, AdvanceSearchBarPrivate::kCreateDateRange,
                            QStringLiteral("created"));
        appendTimeCondition(&times, data, AdvanceSearchBarPrivate::kAccessDateRange,
                            QStringLiteral("accessed"));
    }

    snapshot.insert(QStringLiteral("recursive"), recursive);
    if (!mimeCategory.isEmpty())
        snapshot.insert(QStringLiteral("mimeCategory"), mimeCategory);
    if (!size.isEmpty())
        snapshot.insert(QStringLiteral("size"), size);
    if (!times.isEmpty())
        snapshot.insert(QStringLiteral("times"), times);

    const bool includeHidden = effectiveIncludeHidden(targetUrl, globalShowHidden);
    snapshot.insert(QStringLiteral("includeHidden"), includeHidden);

    return snapshot;
}

QVariantMap SearchSnapshotBuilder::buildForWindow(quint64 winId, const QUrl &searchUrl)
{
    const QUrl targetUrl = SearchHelper::searchTargetUrl(searchUrl);
    const QString keyword = SearchHelper::searchKeyword(searchUrl);

    SearchSnapshotContext context = SearchManager::instance()->contextForWindow(winId);
    if (!context.valid) {
        context.syntax = syntaxForKeyword(keyword);
        context.semantic = SearchHelper::shouldEnableSemanticSearch(keyword);
        context.targets = SearchHelper::enabledSearchTargets();
        context.valid = true;
    }

    const QVariant filterData = dpfSlotChannel->push(
            QStringLiteral("dfmplugin_workspace"),
            QStringLiteral("slot_Model_GetCustomFilterData"),
            winId, searchUrl);
    const bool globalShowHidden =
            Application::instance()->genericAttribute(Application::kShowedHiddenFiles).toBool();

    return build(targetUrl, keyword, filterData, context, globalShowHidden);
}