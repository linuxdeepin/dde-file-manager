// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_modelgraveyard.cpp
 * @brief Unit tests for ModelGraveyard (modelgraveyard.cpp)
 *
 * 退出期孤儿持久索引防御的停泊语义验证。真正的"孤儿 + 死 model 必崩 / 活 model
 * 必不崩"已在最小复现件（/tmp/qpi-harness/final.cpp）以 MALLOC_PERTURB_=253
 * 完成确定性验证（crash 10/10 SEGV、graveyard 10/10 干净），进程内 UT 无法在
 * 不引入 SEGV 的前提下复现缺陷本体，这里只验证停泊行为契约。
 */

#include <gtest/gtest.h>
#include <dfm-base/utils/modelgraveyard.h>

#include <QCoreApplication>
#include <QEvent>
#include <QListView>
#include <QPointer>
#include <QStandardItemModel>
#include <QTreeView>

DFMBASE_USE_NAMESPACE

namespace {
constexpr int kRowCount = 64;
}

TEST(ModelGraveyardTest, AnchorStableAndNeverNull)
{
    EXPECT_NE(ModelGraveyard::anchor(), nullptr);
    EXPECT_EQ(ModelGraveyard::anchor(), ModelGraveyard::anchor());
}

TEST(ModelGraveyardTest, ParkModelReparentsToAnchor)
{
    QStandardItemModel model;
    ModelGraveyard::parkModel(&model);
    EXPECT_EQ(model.parent(), ModelGraveyard::anchor());
}

TEST(ModelGraveyardTest, ParkModelIsIdempotent)
{
    QStandardItemModel model;
    ModelGraveyard::parkModel(&model);
    ModelGraveyard::parkModel(&model);
    EXPECT_EQ(model.parent(), ModelGraveyard::anchor());
}

TEST(ModelGraveyardTest, ParkNullModelNoOp)
{
    ModelGraveyard::parkModel(nullptr);
    SUCCEED();
}

TEST(ModelGraveyardTest, ParkModelCancelsPendingDeferredDelete)
{
    auto *model = new QStandardItemModel;
    QPointer<QStandardItemModel> guard(model);

    model->deleteLater();
    ModelGraveyard::parkModel(model);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();

    EXPECT_TRUE(guard);
    EXPECT_EQ(model->parent(), ModelGraveyard::anchor());

    delete model;   // 析构时自动从锚点注销
}

TEST(ModelGraveyardTest, ParkedModelSurvivesViewDestruction)
{
    // view 析构时其私有持久索引（root/pressedIndex 等）与无障碍 cell 会访问 model：
    // 模型已停泊 → 命中的是活 model。
    QTreeView *view = new QTreeView;
    auto *model = new QStandardItemModel(view);
    model->insertRows(0, kRowCount);
    view->setModel(model);

    ModelGraveyard::parkModel(model);
    QPointer<QStandardItemModel> guard(model);

    delete view;

    EXPECT_TRUE(guard);
    EXPECT_EQ(model->parent(), ModelGraveyard::anchor());
}

TEST(ModelGraveyardTest, ParkAllViewModelsParksViewModel)
{
    QListView *view = new QListView;
    auto *model = new QStandardItemModel(view);
    model->insertRows(0, kRowCount);
    view->setModel(model);

    ModelGraveyard::parkAllViewModels();

    EXPECT_EQ(model->parent(), ModelGraveyard::anchor());

    delete view;
    EXPECT_EQ(model->parent(), ModelGraveyard::anchor());
}

TEST(ModelGraveyardTest, OrphanPersistentIndexOnParkedModelIsBenign)
{
    // 复刻 Qt 缺陷配方：changePersistentIndex 使两条 data 共享同一 key，销毁
    // victim 后 survivor 被 remove(key) 连坐注销成孤儿。模型已停泊 → 孤儿析构
    // 命中活 model → 无害空操作（若模型已死，此处即 coredump 一族的 SEGV 点）。
    auto *model = new QStandardItemModel;
    model->insertRows(0, kRowCount);
    ModelGraveyard::parkModel(model);

    const QModelIndex from = model->index(1, 0);
    const QModelIndex to = model->index(2, 0);

    QPersistentModelIndex victim(from);
    QPersistentModelIndex survivor(to);
    model->changePersistentIndex(from, to);   // victim 的 data 重新登记到 key(to)
    victim = QPersistentModelIndex();          // remove(key) 连坐：survivor 成为孤儿

    survivor = QPersistentModelIndex();        // 孤儿析构命中活 model

    EXPECT_EQ(model->parent(), ModelGraveyard::anchor());
    EXPECT_EQ(model->rowCount(), kRowCount);
    delete model;
}
