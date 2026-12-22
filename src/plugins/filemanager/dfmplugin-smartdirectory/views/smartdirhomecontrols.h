// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRHOMECONTROLS_H
#define SMARTDIRHOMECONTROLS_H

#include "dfmplugin_smartdirectory_global.h"
#include "views/smartdirhomefilter.h"

#include <QPushButton>
#include <QWidget>

DPSMARTDIR_BEGIN_NAMESPACE

class SmartDirFilterTabs : public QWidget
{
    Q_OBJECT

public:
    explicit SmartDirFilterTabs(QWidget *parent = nullptr);

    SmartDirHomeFilterMode mode() const { return currentMode; }
    void setMode(SmartDirHomeFilterMode mode);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    void modeChanged(SmartDirHomeFilterMode mode);

private:
    class TabButton;
    TabButton *allButton { nullptr };
    TabButton *presetButton { nullptr };
    TabButton *mineButton { nullptr };
    SmartDirHomeFilterMode currentMode { SmartDirHomeFilterMode::All };
};

class SmartDirNewButton : public QPushButton
{
    Q_OBJECT

public:
    explicit SmartDirNewButton(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRHOMECONTROLS_H
