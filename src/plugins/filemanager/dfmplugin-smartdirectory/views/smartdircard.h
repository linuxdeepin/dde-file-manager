// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRCARD_H
#define SMARTDIRCARD_H

#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdircarddata.h"

#include <DFrame>
#include <QLabel>

DPSMARTDIR_BEGIN_NAMESPACE

class ElidedLabel : public QLabel
{
public:
    explicit ElidedLabel(QWidget *parent = nullptr);

    void setFullText(const QString &text);
    QString fullText() const { return completeText; }

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QString completeText;
};

class SmartDirCard : public DTK_WIDGET_NAMESPACE::DFrame
{
    Q_OBJECT

public:
    explicit SmartDirCard(QWidget *parent = nullptr);

    void setCardData(const SmartDirCardData &data);
    const SmartDirCardData &cardData() const { return data; }

    void setSelected(bool selected);
    bool isSelected() const { return selected; }

Q_SIGNALS:
    void activated();
    void focused();
    void menuRequested(const QPoint &globalPos);
    void moveRequested(int key);

protected:
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;

private:
    SmartDirCardData data;
    ElidedLabel *nameLabel { nullptr };
    ElidedLabel *descriptionLabel { nullptr };
    QLabel *sourceLabel { nullptr };
    bool selected { false };
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRCARD_H
