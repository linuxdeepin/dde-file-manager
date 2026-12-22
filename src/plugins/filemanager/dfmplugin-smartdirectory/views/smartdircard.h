// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRCARD_H
#define SMARTDIRCARD_H

#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdircarddata.h"

#include <QFrame>
#include <QLabel>

class QLabel;
class QEvent;

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirTagLabel;

class ElidedLabel : public QLabel
{
public:
    explicit ElidedLabel(QWidget *parent = nullptr);

    void setFullText(const QString &text);
    void setTextOpacity(qreal opacity);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QString completeText;
    qreal textOpacity { 1.0 };
};

class SmartDirCard : public QFrame
{
    Q_OBJECT

public:
    explicit SmartDirCard(QWidget *parent = nullptr);

    void setCardData(const SmartDirCardData &data);
    const SmartDirCardData &cardData() const { return data; }

    static QString iconNameForData(const SmartDirCardData &data);

    void setSelected(bool selected);

Q_SIGNALS:
    void activated();
    void focused();
    void menuRequested(const QPoint &globalPos);
    void moveRequested(int key);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void updateCardIcon();

    SmartDirCardData data;
    ElidedLabel *nameLabel { nullptr };
    ElidedLabel *descriptionLabel { nullptr };
    SmartDirTagLabel *sourceLabel { nullptr };
    QLabel *iconLabel { nullptr };
    bool selected { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRCARD_H
