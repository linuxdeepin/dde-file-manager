// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "modelgraveyard.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCoreApplication>
#include <QEvent>

namespace dfmbase {
namespace ModelGraveyard {

/*!
 * \brief ModelGraveyard::anchor 进程级锚点，故意泄漏，永不析构。
 *
 * 围堵 Qt QPersistentModelIndexData 共享 key 连坐注销缺陷：孤儿持久索引随无障碍
 * cell 存活到 ~QAccessibleCache（~QApplication 内的 post routine），此时 widget 树
 * 早已析构。只要孤儿析构时 model 仍然活着，~QPersistentModelIndex 里调用的
 * QAbstractItemModelPrivate::removePersistentIndexData 就是无害空操作，崩溃链条
 * 被切断（复现与防御验证见 /tmp/qpi-harness 与分析包 qt-upstream-qpersistent-index；
 * 根治在 Qt 侧，按 key 连坐 remove 是 Qt 缺陷本体）。
 *
 * 锚点必须是 new 出来且永不 delete 的对象：
 * 1. 不能是静态对象 —— 静态析构本身晚于 post routines 无害，但其 ~QObject 会删除
 *    子对象；被停泊的模型可能来自插件 .so，届时其代码段已被 shutdownPlugins 的
 *    QPluginLoader::unload() 卸载，析构调用将跳进未映射内存；
 * 2. 不能是 qApp —— 同理，~QObject(qApp) 删除子对象时同样触发子类析构。
 */
QObject *anchor()
{
    static QObject *kAnchor = new QObject;   // never deleted, by design
    return kAnchor;
}

/*!
 * \brief parkModel 把单个模型停泊到进程级锚点，此后它不再被任何析构链删除。
 *
 * 同时摘除该模型挂起的 DeferredDelete 事件：退出序列里的
 * QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete) 会按事件
 * 删除对象，绕过父子所有权，若不撤销将把刚停泊的模型删掉。
 */
void parkModel(QAbstractItemModel *model)
{
    if (!model)
        return;

    if (model->parent() == anchor())
        return;

    QCoreApplication::removePostedEvents(model, QEvent::DeferredDelete);
    model->setParent(anchor());
}

/*!
 * \brief parkAllViewModels 停泊当前所有 item view 的模型。
 *
 * 必须在 widget 树析构（DeferredDelete flush、~QApplication）之前调用：此时
 * allWidgets() 仍然完整，所有 view->model() 都还活着。QHeaderView 也是
 * QAbstractItemView，其 model() 与所属 view 共享同一模型，重复停泊无副作用。
 *
 * 开头无条件实例化锚点：core 取证时 kAnchor 是否非零即可判断防御是否生效
 * （为 0 = park 从未执行或全部扑空）。
 */
void parkAllViewModels()
{
    anchor();

    const auto widgets = QApplication::allWidgets();
    for (QWidget *widget : widgets) {
        if (auto *view = qobject_cast<QAbstractItemView *>(widget))
            parkModel(view->model());
    }
}

}  // namespace ModelGraveyard
}  // namespace dfmbase
