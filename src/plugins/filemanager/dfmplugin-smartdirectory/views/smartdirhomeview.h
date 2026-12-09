// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRHOMEVIEW_H
#define SMARTDIRHOMEVIEW_H

#include "dfmplugin_smartdirectory_global.h"

#include <dfm-base/interfaces/abstractbaseview.h>

#include <QWidget>
#include <QUrl>

DFMBASE_USE_NAMESPACE
namespace dfmplugin_smartdirectory {

// P0 placeholder home shell: QWidget + AbstractBaseView, following the
// ComputerViewContainer pattern. The card wall lands in P3.
class SmartDirHomeView : public QWidget, public AbstractBaseView
{
    Q_OBJECT

public:
    explicit SmartDirHomeView(const QUrl &url, QWidget *parent = nullptr);

    virtual QWidget *widget() const override;
    virtual QWidget *contentWidget() const override;
    virtual QUrl rootUrl() const override;
    virtual ViewState viewState() const override;
    virtual bool setRootUrl(const QUrl &url) override;
    virtual QList<QUrl> selectedUrlList() const override;
    virtual void refresh() override;

private:
    QUrl currentRootUrl;
};

}

#endif   // SMARTDIRHOMEVIEW_H
