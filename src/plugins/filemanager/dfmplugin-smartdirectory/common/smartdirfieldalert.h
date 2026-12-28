// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef SMARTDIRFIELDALERT_H
#define SMARTDIRFIELDALERT_H

#include "dfmplugin_smartdirectory_global.h"

#include <dtkwidget_global.h>

#include <QPointer>
#include <QString>
#include <QWidget>

class QPainter;
class QWidget;

DWIDGET_BEGIN_NAMESPACE
class DAlertControl;
DWIDGET_END_NAMESPACE

DPSMARTDIR_BEGIN_NAMESPACE

// One position-A field error. `key` is local to the field (row-relative for
// condition rows); the dialog namespaces row keys when ordering the submit
// scan from top to bottom.
struct SmartDirFieldIssue
{
    QString key;
    QString message;
    QPointer<QWidget> target;
};

// Shared helpers for position-A field alerts: red background on the invalid
// control and the persistent DTK bubble below it. DLineEdit has its own alert
// support; other (custom-painted) controls use a lazily attached DAlertControl
// for the bubble plus a dynamic property that paintAlertTint() reads.
namespace SmartDirFieldAlert {

constexpr char kAlertControlName[] { "smartDirAlertControl" };
constexpr char kAlertProperty[] { "smartDirFieldAlert" };

DTK_WIDGET_NAMESPACE::DAlertControl *controlFor(QWidget *target);
void setAlert(QWidget *target, bool on);
bool isAlert(QWidget *target);
void showBubble(QWidget *target, const QString &message);
void hideBubble(QWidget *target);
void paintAlertTint(QWidget *target, QPainter *painter, int radius);

}   // namespace SmartDirFieldAlert

DPSMARTDIR_END_NAMESPACE

#endif   // SMARTDIRFIELDALERT_H
