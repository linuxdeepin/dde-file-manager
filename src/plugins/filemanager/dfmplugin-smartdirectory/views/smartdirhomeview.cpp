// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirhomeview.h"
#include "common/smartdirhelper.h"

#include <QLabel>
#include <QVBoxLayout>

namespace dfmplugin_smartdirectory {

SmartDirHomeView::SmartDirHomeView(const QUrl &url, QWidget *parent)
    : QWidget(parent)
    , currentRootUrl(url)
{
    auto mainLay = new QVBoxLayout(this);
    mainLay->setContentsMargins(0, 0, 0, 0);
    mainLay->setSpacing(0);

    // P0 empty state: centered hint only; the card wall (filter bar, cards,
    // empty-state menus) is implemented in P3.
    auto placeholder = new QLabel(tr("Smart Directory"), this);
    placeholder->setObjectName("SmartDirHomePlaceholder");
    placeholder->setAlignment(Qt::AlignCenter);

    mainLay->addWidget(placeholder);
}

QWidget *SmartDirHomeView::widget() const
{
    return const_cast<SmartDirHomeView *>(this);
}

QWidget *SmartDirHomeView::contentWidget() const
{
    return const_cast<SmartDirHomeView *>(this);
}

QUrl SmartDirHomeView::rootUrl() const
{
    return currentRootUrl;
}

AbstractBaseView::ViewState SmartDirHomeView::viewState() const
{
    return ViewState::kViewIdle;
}

bool SmartDirHomeView::setRootUrl(const QUrl &url)
{
    if (!SmartDirHelper::isHomeUrl(url))
        return false;

    currentRootUrl = url;
    notifyStateChanged();
    return true;
}

QList<QUrl> SmartDirHomeView::selectedUrlList() const
{
    return {};
}

void SmartDirHomeView::refresh()
{
    // P0: nothing to refresh; the card wall rebuilds in P3.
}

}   // namespace dfmplugin_smartdirectory
