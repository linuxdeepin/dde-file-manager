// SPDX-FileCopyrightText: 2025 - 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "progressdialog.h"

#include <DWaterProgress>
#include <DLabel>

#include <QVBoxLayout>
#include <QKeyEvent>
#include <QScreen>

#include <dfm-base/utils/iconutils.h>
#include <dfm-base/utils/windowutils.h>
#include <dfm-base/utils/private/ddeshellwindow_p.h>

DFMBASE_USE_NAMESPACE
using namespace dfmplugin_utils;
DWIDGET_USE_NAMESPACE

ProgressWidget::ProgressWidget(QWidget *parent)
    : QWidget(parent)
{
    progress = new DWaterProgress(this);
    infoLable = new DLabel(this);
    infoLable->setAlignment(Qt::AlignCenter);
    infoLable->setElideMode(Qt::ElideMiddle);

    QVBoxLayout *mainLay = new QVBoxLayout(this);
    mainLay->addWidget(progress, 0, Qt::AlignHCenter);
    mainLay->addWidget(infoLable);
    mainLay->addSpacing(10);
    mainLay->setSpacing(30);

    setLayout(mainLay);
}

void ProgressWidget::setValue(int value, const QString &msg)
{
    progress->start();
    if (value > progress->value())
        progress->setValue(value);

    if (value < 100 && !msg.isEmpty())
        infoLable->setText(tr("Shredding file \" %1 \"").arg(msg));
    else if (value == 100)
        infoLable->setText(msg);
}

void ProgressWidget::stopProgress()
{
    progress->stop();
}

ShredFailedWidget::ShredFailedWidget(QWidget *parent)
    : QWidget(parent)
{
    DLabel *failedImage = new DLabel(this);
    failedImage->setPixmap(IconUtils::hiDpiPixmap(QIcon::fromTheme("dialog-error"), QSize(100, 100), this));

    infoLabel = new DLabel(this);
    infoLabel->setMaximumWidth(340);
    infoLabel->setElideMode(Qt::ElideMiddle);

    QVBoxLayout *mainLay = new QVBoxLayout(this);
    mainLay->addWidget(failedImage, 0, Qt::AlignHCenter);
    mainLay->addWidget(infoLabel, 0, Qt::AlignHCenter);

    setLayout(mainLay);
}

void ShredFailedWidget::setMessage(const QString &msg)
{
    infoLabel->setToolTip(msg);

    QString showText = msg;
    if (msg.length() > 50) {
        showText = msg.left(25) + "..." + msg.right(22);
    }
    infoLabel->setText(showText);
}

ProgressDialog::ProgressDialog(QWidget *parent)
    : DDialog(parent)
{
    setFixedSize(380, 310);
    setWindowFlags(windowFlags() & ~Qt::WindowCloseButtonHint);

    initUi();
    initConnect();
}

void ProgressDialog::updateProgressValue(int value, const QString &fileName)
{
    if (!proWidget || !proWidget->isVisible())
        return;

    if (value < 0 || value > 100) {
        fmCritical() << "The progress value error!";
        return;
    }

    if (proWidget && proWidget->isVisible()) {
        proWidget->setValue(value, fileName);
    }
}

void ProgressDialog::handleShredResult(bool result, const QString &reason)
{
    if (!result) {
        proWidget->stopProgress();
        stackedWidget->setCurrentWidget(failedWidget);

        setTitle(tr("File shredder failure"));
        failedWidget->setMessage(reason);
        addButton(tr("Close"));
    }
}

/*!
 * \brief ProgressDialog::showEvent Wayland 下把「屏幕居中」作为位置提示交给合成器
 *
 * X11 上窗口位置由客户端决定，DAbstractDialog::showEvent() 内部就会 moveToCenter()
 * 把对话框摆到屏幕中央，表现是对的，这里不需要干预。
 *
 * Wayland 没有对应协议，客户端的 move() 被静默忽略，treeland 会按级联规则把新窗口
 * 摆在最近一个窗口的右下方，看起来偏离屏幕中心。treeland 实现了 dde-shell 协议的
 * set_position_hint，并在窗口首次摆放时读取该提示，所以这里在 show() 阶段把居中
 * 坐标发过去，使表现与 X11 一致。
 */
void ProgressDialog::showEvent(QShowEvent *event)
{
    DDialog::showEvent(event);

    // 位置提示必须在这里发：treeland 只在窗口首次摆放时读一次，此时窗口尚未 map。
    if (WindowUtils::isWayLand())
        ddeshell::setPositionHint(windowHandle(), screenCenterPosition());
}

/*!
 * \brief ProgressDialog::screenCenterPosition 居中于屏幕可用区域时的窗口左上角坐标
 *
 * 取值与 X11 上 moveToCenter() 的最终结果一致：以鼠标所在屏幕的可用区域（已扣除
 * 任务栏等预留区）为准居中，多屏时跟随鼠标所在的屏幕。
 */
QPoint ProgressDialog::screenCenterPosition() const
{
    QScreen *screen = WindowUtils::cursorScreen();
    if (!screen)
        screen = qApp->primaryScreen();
    if (!screen)
        return QPoint();

    const QRect available = screen->availableGeometry();
    return QPoint(available.x() + (available.width() - width()) / 2,
                  available.y() + (available.height() - height()) / 2);
}

void ProgressDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        event->ignore();
    } else {
        QWidget::keyPressEvent(event);
    }
}

void ProgressDialog::handleButtonClicked(int index, const QString &text)
{
    Q_UNUSED(text);
    Q_UNUSED(index);

    emit rejected();
}

void ProgressDialog::initUi()
{
    setIcon(QIcon::fromTheme("dde-file-manager"));
    setTitle(tr("Shredding file"));

    proWidget = new ProgressWidget(this);
    failedWidget = new ShredFailedWidget(this);

    stackedWidget = new QStackedWidget(this);
    stackedWidget->addWidget(proWidget);
    stackedWidget->addWidget(failedWidget);
    addContent(stackedWidget);
}

void ProgressDialog::initConnect()
{
    connect(this, &ProgressDialog::buttonClicked, this, &ProgressDialog::handleButtonClicked);
}
