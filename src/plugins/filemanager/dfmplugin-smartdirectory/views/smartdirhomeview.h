// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRHOMEVIEW_H
#define SMARTDIRHOMEVIEW_H

#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdircarddata.h"
#include "views/smartdirhomefilter.h"

#include <dfm-base/interfaces/abstractbaseview.h>

#include <QHash>
#include <QPointer>
#include <QUrl>
#include <QWidget>

class QKeyEvent;
class QMenu;
class QGridLayout;
class QLabel;
class QScrollArea;
class QVBoxLayout;

DFMBASE_USE_NAMESPACE

namespace dfmbase {
class BasicStatusBar;
}

namespace dfmplugin_smartdirectory {

class SmartDirCard;
class SmartDirFilterTabs;
class SmartDirNewButton;

class SmartDirHomeView : public QWidget, public AbstractBaseView
{
    Q_OBJECT

public:
    explicit SmartDirHomeView(const QUrl &url, QWidget *parent = nullptr);
    ~SmartDirHomeView() override;

    virtual QWidget *widget() const override;
    virtual QWidget *contentWidget() const override;
    virtual QUrl rootUrl() const override;
    virtual ViewState viewState() const override;
    virtual bool setRootUrl(const QUrl &url) override;
    virtual QList<QUrl> selectedUrlList() const override;
    virtual void refresh() override;

    void setNameFilter(const QString &text);

    static SmartDirHomeView *viewForWindow(quint64 winId);

protected:
    void keyPressEvent(QKeyEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void buildUi();
    void registerShortcuts();
    void layoutToolbar();
    void reloadFromStorage();
    void rebuildCards();
    void layoutCards();
    void updateEmptyState();
    void updateNewButton();
    void selectCard(SmartDirCard *card);
    void clearCardSelection();
    bool isCardAt(const QPoint &globalPos) const;
    void moveFocus(int key);
    void focusCardOrFirst();
    void navigateBack();
    void navigateForward();
    void cdUp();
    void openSelected();
    void openCard(const SmartDirCardData &data);
    void showCardMenu(SmartDirCard *card, const QPoint &globalPos);
    void showContainerMenu(const QPoint &globalPos);
    void requestEdit(const SmartDirCardData &data);
    void deleteCard(const SmartDirCardData &data);
    void hidePreset(const SmartDirCardData &data);
    void restorePreset(const QString &id);
    void restoreAllPresets();
    bool confirmDelete(const SmartDirCardData &data);
    void notifyError(const QString &detail);
    void registerWindow();
    void clearNameFilter();

    QUrl currentRootUrl;
    quint64 windowId { 0 };

    QVBoxLayout *mainLayout { nullptr };
    QWidget *toolbar { nullptr };
    class QGridLayout *toolbarLayout { nullptr };
    SmartDirFilterTabs *filterBox { nullptr };
    SmartDirNewButton *newButton { nullptr };
    QScrollArea *scrollArea { nullptr };
    QWidget *cardWall { nullptr };
    QGridLayout *cardsLayout { nullptr };
    QLabel *emptyLabel { nullptr };
    DFMBASE_NAMESPACE::BasicStatusBar *statusBar { nullptr };

    QList<SmartDirCardData> allCards;
    QList<SmartDirCardData> hiddenPresets;
    QList<SmartDirCard *> cards;
    SmartDirCard *selectedCard { nullptr };

    // Guards against re-entering the context menu: exec() runs a nested event
    // loop, so a second right click while a menu is open would recursively
    // open another menu and they would stack up visually.
    QPointer<QMenu> activeMenu;
    SmartDirHomeFilterMode filterMode { SmartDirHomeFilterMode::All };
    QString nameFilter;
    int currentColumns { 0 };
};

}

#endif   // SMARTDIRHOMEVIEW_H
