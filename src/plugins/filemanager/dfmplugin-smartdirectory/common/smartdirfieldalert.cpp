// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "smartdirfieldalert.h"

#include <DAlertControl>
#include <DDoubleSpinBox>
#include <DLineEdit>
#include <DSpinBox>

#include <QColor>
#include <QPainter>
#include <QPainterPath>
#include <QWidget>

DPSMARTDIR_USE_NAMESPACE
DWIDGET_USE_NAMESPACE

namespace dfmplugin_smartdirectory {
namespace SmartDirFieldAlert {

namespace {

// Same tint as DAlertControl::defaultAlertColor() (DLineEdit's red alert
// background) so line edits and custom-painted controls match.
const QColor kAlertTint { 241, 57, 50, qRound(0.15 * 255) };

}   // namespace

DAlertControl *controlFor(QWidget *target)
{
    if (!target)
        return nullptr;
    if (auto *lineEdit = qobject_cast<DLineEdit *>(target)) {
        return lineEdit->findChild<DAlertControl *>(
                QString(), Qt::FindDirectChildrenOnly);
    }
    // DSpinBox / DDoubleSpinBox keep their alert control inside the inner
    // DLineEdit, so look one level deeper instead of a direct child lookup.
    if (qobject_cast<DSpinBox *>(target) || qobject_cast<DDoubleSpinBox *>(target)) {
        auto *inner = target->findChild<DLineEdit *>(
                QString(), Qt::FindDirectChildrenOnly);
        return inner ? inner->findChild<DAlertControl *>(
                               QString(), Qt::FindDirectChildrenOnly)
                     : nullptr;
    }

    auto *existing = target->findChild<DAlertControl *>(
            QString::fromLatin1(kAlertControlName), Qt::FindDirectChildrenOnly);
    if (existing)
        return existing;

    auto *control = new DAlertControl(target, target);
    control->setObjectName(QString::fromLatin1(kAlertControlName));
    return control;
}

bool isAlert(QWidget *target)
{
    if (!target)
        return false;
    if (auto *lineEdit = qobject_cast<DLineEdit *>(target))
        return lineEdit->isAlert();
    if (auto *spinBox = qobject_cast<DSpinBox *>(target))
        return spinBox->isAlert();
    if (auto *doubleSpinBox = qobject_cast<DDoubleSpinBox *>(target))
        return doubleSpinBox->isAlert();
    return target->property(kAlertProperty).toBool();
}

void setAlert(QWidget *target, bool on)
{
    if (!target)
        return;
    if (auto *lineEdit = qobject_cast<DLineEdit *>(target)) {
        // DLineEdit owns its alert state through an internal DAlertControl.
        lineEdit->setAlert(on);
        return;
    }
    if (auto *spinBox = qobject_cast<DSpinBox *>(target)) {
        // DSpinBox delegates alert state to its internal DLineEdit.
        spinBox->setAlert(on);
        return;
    }
    if (auto *doubleSpinBox = qobject_cast<DDoubleSpinBox *>(target)) {
        doubleSpinBox->setAlert(on);
        return;
    }
    if (isAlert(target) == on)
        return;
    target->setProperty(kAlertProperty, on);
    if (DAlertControl *control = controlFor(target))
        control->setAlert(on);
    target->update();
}

void showBubble(QWidget *target, const QString &message)
{
    if (!target || message.isEmpty())
        return;
    if (auto *lineEdit = qobject_cast<DLineEdit *>(target)) {
        // duration -1 keeps the bubble until the field is fixed or replaced.
        lineEdit->showAlertMessage(message, -1);
        return;
    }
    if (auto *spinBox = qobject_cast<DSpinBox *>(target)) {
        spinBox->showAlertMessage(message, -1);
        return;
    }
    if (auto *doubleSpinBox = qobject_cast<DDoubleSpinBox *>(target)) {
        doubleSpinBox->showAlertMessage(message, -1);
        return;
    }
    if (DAlertControl *control = controlFor(target))
        control->showAlertMessage(message, -1);
}

void hideBubble(QWidget *target)
{
    if (!target)
        return;
    if (auto *lineEdit = qobject_cast<DLineEdit *>(target)) {
        lineEdit->hideAlertMessage();
        return;
    }
    if (auto *spinBox = qobject_cast<DSpinBox *>(target)) {
        if (DAlertControl *control = controlFor(spinBox))
            control->hideAlertMessage();
        return;
    }
    if (auto *doubleSpinBox = qobject_cast<DDoubleSpinBox *>(target)) {
        if (DAlertControl *control = controlFor(doubleSpinBox))
            control->hideAlertMessage();
        return;
    }
    if (DAlertControl *control = controlFor(target))
        control->hideAlertMessage();
}

void paintAlertTint(QWidget *target, QPainter *painter, int radius)
{
    if (!target || !painter || !isAlert(target))
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(Qt::NoPen);
    painter->setBrush(kAlertTint);
    painter->drawRoundedRect(target->rect().adjusted(0, 0, -1, -1), radius, radius);
    painter->restore();
}

}   // namespace SmartDirFieldAlert
}   // namespace dfmplugin_smartdirectory
