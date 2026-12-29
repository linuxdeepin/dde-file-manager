// SPDX-FileCopyrightText: 2021 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SEARCHMANAGER_H
#define SEARCHMANAGER_H

#include "dfmplugin_search_global.h"
#include "searchmanager/searcher/searchresult_define.h"
#include "utils/searchsnapshot.h"

#include <QObject>
#include <QMap>
#include <QMultiMap>
#include <QHash>
#include <QPair>
#include <QUrl>

namespace dfmplugin_search {

class MainController;
class SearchManager : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY(SearchManager)

public:
    static SearchManager *instance();

    void init();
    bool search(quint64 winId, const QString &taskId, const QUrl &url, const QString &keyword);

    // 获取统一的搜索结果数据
    DFMSearchResultMap matchedResults(const QString &taskId);

    // 为向后兼容保留的接口，只获取URL列表
    QList<QUrl> matchedResultUrls(const QString &taskId);

    void stop(const QString &taskId);
    void stop(quint64 winId);

    // Query context captured when the window's latest search started.
    SearchSnapshotContext contextForWindow(quint64 winId) const;

public Q_SLOTS:
    void onDConfigValueChanged(const QString &config, const QString &key);
    void onWindowUrlChanged(quint64 winId, const QUrl &url);
    void onWindowClosed(quint64 winId);

signals:
    void matched(const QString &taskId);
    void searchCompleted(const QString &taskId);
    void searchStoped(const QString &taskId);
    void enableFullTextSearchChanged(bool enable);
    void enableOcrTextSearchChanged(bool enable);
    void enableFileIndexSearchChanged(bool enable);
    void enableSemanticSearchChanged(bool enable);

    void fileAdd(const QUrl &url);
    void fileDelete(const QList<QUrl> &urls);
    void fileRename(const QUrl &oldUrl, const QUrl &newUrl);

private:
    using SearchSignature = QPair<QUrl, QString>;

    explicit SearchManager(QObject *parent = nullptr);
    ~SearchManager();

    MainController *mainController = nullptr;
    QMap<quint64, QString> taskIdMap;  // 当前窗口最近一次的搜索taskId
    QMultiMap<quint64, QString> winTasksMap;  // 窗口ID对应的所有搜索任务ID
    QMap<QString, QPair<QUrl, QString>> taskInfoMap; // 保存任务ID对应的url和keyword
    QMap<quint64, SearchSignature> autoGroupedSearches; // 每个窗口最近一次自动应用匹配方式分组的搜索签名
    QHash<quint64, SearchSnapshotContext> windowContexts; // 窗口最近一次搜索的实际查询上下文
};

}

#endif   // SEARCHMANAGER_H
