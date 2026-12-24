// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRRULEBAR_H
#define SMARTDIRRULEBAR_H

#include "dfmplugin_smartdirectory_global.h"
#include "query/smartdirquerytypes.h"
#include "views/smartdirruletagbuilder.h"

#include <QList>
#include <QUrl>
#include <QWidget>

#include <dtkwidget_global.h>

class QHBoxLayout;
class QResizeEvent;

DWIDGET_BEGIN_NAMESPACE
class DLabel;
class DToolButton;
class DSpinner;
DWIDGET_END_NAMESPACE

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirRuleBar : public QWidget
{
    Q_OBJECT

public:
    explicit SmartDirRuleBar(QWidget *parent = nullptr);

    static bool showForUrl(QWidget *widget, const QUrl &url);

    void setUrl(const QUrl &url);
    QUrl url() const { return currentUrl; }

protected:
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateActionIcons();
    void rebuildTags(const SmartDirDefinition &definition);
    void relayoutTags();
    void applyState(const SmartDirQueryState &state);
    void updateAlert();
    void showMoreMenu();
    void openSearchSettings();
    void editRule();
    void refresh();

    QUrl currentUrl;
    QString ruleId;
    QList<SmartDirRuleTag> tags;
    QList<SmartDirRuleTag> hiddenTags;

    QHBoxLayout *mainLayout { nullptr };
    QHBoxLayout *tagsLayout { nullptr };
    DTK_WIDGET_NAMESPACE::DLabel *titleLabel { nullptr };
    QList<QWidget *> tagLabels;
    DTK_WIDGET_NAMESPACE::DToolButton *moreButton { nullptr };
    DTK_WIDGET_NAMESPACE::DToolButton *alertButton { nullptr };
    DTK_WIDGET_NAMESPACE::DToolButton *refreshButton { nullptr };
    DTK_WIDGET_NAMESPACE::DToolButton *editButton { nullptr };
    DTK_WIDGET_NAMESPACE::DSpinner *spinner { nullptr };
    SmartDirQueryState lastState;
    bool userRule { false };
    bool previewMode { false };
    bool querying { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRRULEBAR_H
