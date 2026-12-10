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

class QButtonGroup;
class QGridLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

DFMBASE_USE_NAMESPACE
namespace dfmplugin_smartdirectory {

class SmartDirCard;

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
    void resizeEvent(QResizeEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void buildUi();
    void reloadFromStorage();
    void rebuildCards();
    void layoutCards();
    void updateEmptyState();
    void updateNewButton();
    void selectCard(SmartDirCard *card);
    void moveFocus(int key);
    void openCard(const SmartDirCardData &data);
    void showCardMenu(SmartDirCard *card, const QPoint &globalPos);
    void showContainerMenu(const QPoint &globalPos);
    void pinCard(const SmartDirCardData &data, bool pinned);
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
    QButtonGroup *filterGroup { nullptr };
    QPushButton *newButton { nullptr };
    QScrollArea *scrollArea { nullptr };
    QWidget *cardWall { nullptr };
    QGridLayout *grid { nullptr };
    QLabel *emptyLabel { nullptr };

    QList<SmartDirCardData> allCards;
    QList<SmartDirCardData> hiddenPresets;
    QList<SmartDirCard *> cards;
    SmartDirCard *selectedCard { nullptr };

    SmartDirHomeFilterMode filterMode { SmartDirHomeFilterMode::All };
    QString nameFilter;
    int currentColumns { 0 };
};

}

#endif   // SMARTDIRHOMEVIEW_H
