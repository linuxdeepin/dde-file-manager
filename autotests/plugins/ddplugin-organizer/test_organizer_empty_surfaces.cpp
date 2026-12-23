// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 显示器全部关闭（xrandr --off，或 NVIDIA X11 残留 0x0 虚拟屏）时屏幕列表为空，
// organizer 拿不到任何 surface。本文件覆盖该场景下的回归点：
// 1. NormalizedModePrivate::createCollection() 不得对空 surfaces 取 first()
// 2. NormalizedMode/CustomMode 的 rebuild()、switchCollection() 在无 surface 时
//    不得创建集合（修复前 surfaces.first() 空指针解引用）
// 3. 屏幕恢复后 setSurfaces() 必须补建集合（此时 model 已加载，不会再有 modelReset）
// 4. 已有集合时再次 setSurfaces() 不应重复 rebuild

#include "stubext.h"

#include <gtest/gtest.h>

#include <dfm-framework/dpf.h>

#define private public
#define protected public
#include "mode/normalizedmode.h"
#include "mode/normalized/normalizedmode_p.h"
#include "mode/normalized/fileclassifier.h"
#include "mode/custommode.h"
#include "mode/custom/custommode_p.h"
#undef protected
#undef private

#include "mode/canvasorganizer.h"
#include "models/collectionmodel.h"
#include "interface/fileinfomodelshell.h"
#include "interface/canvasmodelshell.h"
#include "interface/canvasviewshell.h"
#include "interface/canvasgridshell.h"
#include "interface/canvasmanagershell.h"
#include "interface/canvasselectionshell.h"
#include "config/configpresenter.h"
#include "utils/fileoperator.h"
#include "private/surface.h"
#include "collection/collectionholder.h"

#include <dfm-base/base/configs/dconfig/dconfigmanager.h>

#include <QSignalSpy>
#include <QUrl>

using namespace ddplugin_organizer;
DFMBASE_USE_NAMESPACE

namespace {

constexpr char kNoScreenKey[] = "Type_Apps";

class MockFileInfoModelShell : public FileInfoModelShell
{
public:
    MockFileInfoModelShell() : FileInfoModelShell(nullptr) {}
};

// 与现有 organizer UT 一致：keys()/items() 读取本地 base，便于在 rebuild() 的
// classifier->reset() 之后仍能提供条目，触发集合创建路径。
class NoScreenClassifier : public FileClassifier
{
public:
    explicit NoScreenClassifier(QObject *parent = nullptr)
        : FileClassifier(parent)
    {
        base = CollectionBaseDataPtr(new CollectionBaseData);
        base->key = kNoScreenKey;
        base->name = "Applications";
        collections.insert(kNoScreenKey, base);
    }

    Classifier mode() const override { return Classifier::kType; }
    ModelDataHandler *dataHandler() const override { return const_cast<NoScreenClassifier *>(this); }
    QStringList classes() const override { return { kNoScreenKey }; }
    QString classify(const QUrl &) const override { return kNoScreenKey; }
    QString className(const QString &) const override { return "Applications"; }
    bool updateClassifier() override { return false; }

    QString key(const QUrl &) const override { return kNoScreenKey; }
    QList<QString> keys() const override
    {
        return base->items.isEmpty() ? QList<QString> {} : QList<QString> { kNoScreenKey };
    }
    QList<QUrl> items(const QString &key) const override
    {
        return key == kNoScreenKey ? base->items : QList<QUrl> {};
    }
    bool contains(const QString &key, const QUrl &) const override { return key == kNoScreenKey; }
    QString replace(const QUrl &, const QUrl &) override { return kNoScreenKey; }
    QString append(const QUrl &) override { return kNoScreenKey; }
    QString prepend(const QUrl &) override { return kNoScreenKey; }
    QString remove(const QUrl &) override { return kNoScreenKey; }
    QString change(const QUrl &) override { return kNoScreenKey; }
    bool acceptInsert(const QUrl &) override { return true; }
    bool acceptRename(const QUrl &, const QUrl &) override { return true; }

    void fillItems(const QUrl &url) { base->items.append(url); }

    CollectionBaseDataPtr base;
};

SurfacePointer makeSurface()
{
    SurfacePointer surface(new Surface);
    surface->setGeometry(0, 0, 1366, 768);
    return surface;
}

}   // namespace

class UT_NormalizedModeEmptySurfaces : public testing::Test
{
protected:
    void SetUp() override
    {
        presenter = ConfigPresenter::instance();
        presenter->initialize();

        model = new CollectionModel();
        shell = new MockFileInfoModelShell();
        model->setModelShell(shell);

        mode = new NormalizedMode();
        mode->setCanvasModelShell(new CanvasModelShell(mode));
        mode->setCanvasViewShell(new CanvasViewShell(mode));
        mode->setCanvasGridShell(new CanvasGridShell(mode));
        mode->setCanvasManagerShell(new CanvasManagerShell(mode));
        mode->setCanvasSelectionShell(new CanvasSelectionShell(mode));

        stub.set_lamda(&QWidget::show, [](QWidget *) { __DBG_STUB_INVOKE__ });
        stub.set_lamda(&QWidget::hide, [](QWidget *) { __DBG_STUB_INVOKE__ });

        stub.set_lamda(static_cast<QVariant (DConfigManager::*)(const QString &, const QString &, const QVariant &) const>(&DConfigManager::value),
                       [](DConfigManager *, const QString &, const QString &, const QVariant &) -> QVariant {
                           __DBG_STUB_INVOKE__
                           return QVariant();
                       });
        stub.set_lamda(&DConfigManager::setValue,
                       [](DConfigManager *, const QString &, const QString &, const QVariant &) {
                           __DBG_STUB_INVOKE__
                       });

        stub.set_lamda(&ConfigPresenter::classification, []() -> Classifier {
            __DBG_STUB_INVOKE__
            return Classifier::kType;
        });
        stub.set_lamda(&ConfigPresenter::organizeOnTriggered, []() -> bool {
            __DBG_STUB_INVOKE__
            return false;
        });
        stub.set_lamda(&ConfigPresenter::normalProfile, []() -> QList<CollectionBaseDataPtr> {
            __DBG_STUB_INVOKE__
            return {};
        });
        stub.set_lamda(&ConfigPresenter::lastStyleConfigId, []() -> QString {
            __DBG_STUB_INVOKE__
            return QString();
        });
        stub.set_lamda(&ConfigPresenter::hasConfigId, [](const ConfigPresenter *, const QString &) -> bool {
            __DBG_STUB_INVOKE__
            return false;
        });
        // 返回有效 screenIndex 但 key 为空：layout() 首个循环跳过样式迁移，
        // 第二个循环再补全 key 并落到 surface 0，避免走到 findValidPos 分支。
        stub.set_lamda(&ConfigPresenter::normalStyle,
                       [](const ConfigPresenter *, const QString &, const QString &) -> CollectionStyle {
                           __DBG_STUB_INVOKE__
                           CollectionStyle style;
                           style.screenIndex = 1;
                           style.rect = QRect(0, 0, 200, 300);
                           style.sizeMode = CollectionFrameSize::kMiddle;
                           return style;
                       });
        stub.set_lamda(&ConfigPresenter::writeNormalStyle,
                       [](const ConfigPresenter *, const QString &, const QList<CollectionStyle> &) {
                           __DBG_STUB_INVOKE__
                       });
        stub.set_lamda(&ConfigPresenter::setSurfaceInfo,
                       [](ConfigPresenter *, const QList<QWidget *> &) {
                           __DBG_STUB_INVOKE__
                       });
        stub.set_lamda(&ConfigPresenter::setLastStyleConfigId,
                       [](ConfigPresenter *, const QString &) {
                           __DBG_STUB_INVOKE__
                       });

        stub.set_lamda(static_cast<FileClassifier *(*)(Classifier)>(&ClassifierCreator::createClassifier),
                       [this](Classifier) -> FileClassifier * {
                           __DBG_STUB_INVOKE__
                           classifier = new NoScreenClassifier();
                           return classifier;
                       });
        stub.set_lamda(&FileOperator::setDataProvider,
                       [](FileOperator *, CollectionDataProvider *) {
                           __DBG_STUB_INVOKE__
                       });

        ASSERT_TRUE(mode->initialize(model));
        ASSERT_NE(classifier, nullptr);
        classifier->fillItems(QUrl::fromLocalFile("/tmp/ut-no-screen.txt"));
    }

    void TearDown() override
    {
        delete mode;
        delete model;
        delete shell;
        stub.clear();
    }

public:
    stub_ext::StubExt stub;
    NormalizedMode *mode = nullptr;
    CollectionModel *model = nullptr;
    MockFileInfoModelShell *shell = nullptr;
    ConfigPresenter *presenter = nullptr;
    NoScreenClassifier *classifier = nullptr;
};

// 直接覆盖崩溃点：空 surfaces 时 createCollection() 必须返回空 holder，
// 而不是对 QList::first() 解引用空 data 指针。
TEST_F(UT_NormalizedModeEmptySurfaces, CreateCollection_NoSurface_ReturnsNullHolder)
{
    mode->setSurfaces({});
    ASSERT_TRUE(mode->surfaces.isEmpty());

    CollectionHolderPointer holder = mode->d->createCollection(kNoScreenKey);

    EXPECT_TRUE(holder.isNull());
}

// 修复前：无屏幕时 rebuild() 会走到 createCollection() → surfaces.first() 崩溃。
TEST_F(UT_NormalizedModeEmptySurfaces, Rebuild_NoSurface_DoesNotCreateCollections)
{
    mode->d->holders.clear();
    mode->setSurfaces({});
    ASSERT_FALSE(classifier->base->items.isEmpty());

    EXPECT_NO_THROW(mode->rebuild());

    EXPECT_TRUE(mode->d->holders.isEmpty());
}

// 灭屏期间桌面文件增删会走 switchCollection()，同样不能创建集合。
TEST_F(UT_NormalizedModeEmptySurfaces, SwitchCollection_NoSurface_DoesNotCreateCollection)
{
    mode->d->holders.clear();
    mode->setSurfaces({});

    EXPECT_NO_THROW(mode->d->switchCollection());

    EXPECT_TRUE(mode->d->holders.isEmpty());
}

// 新增接口核心行为：屏幕恢复后 setSurfaces() 必须补建集合。
TEST_F(UT_NormalizedModeEmptySurfaces, SetSurfaces_SurfaceReturns_RebuildsCollections)
{
    mode->d->holders.clear();
    mode->setSurfaces({});
    ASSERT_TRUE(mode->d->holders.isEmpty());

    mode->setSurfaces({ makeSurface() });

    EXPECT_TRUE(mode->d->holders.contains(kNoScreenKey));
}

// 已有集合时再次 setSurfaces()（例如热插拔/几何变化）不应重复 rebuild。
TEST_F(UT_NormalizedModeEmptySurfaces, SetSurfaces_WithExistingHolders_DoesNotRebuild)
{
    mode->d->holders.clear();
    mode->setSurfaces({ makeSurface() });
    ASSERT_TRUE(mode->d->holders.contains(kNoScreenKey));

    QSignalSpy spy(mode, SIGNAL(collectionChanged()));
    mode->setSurfaces({ makeSurface() });

    EXPECT_EQ(spy.count(), 0);
}

class UT_CustomModeEmptySurfaces : public testing::Test
{
protected:
    void SetUp() override
    {
        presenter = ConfigPresenter::instance();
        presenter->initialize();

        model = new CollectionModel();
        shell = new MockFileInfoModelShell();
        model->setModelShell(shell);

        profile = CollectionBaseDataPtr(new CollectionBaseData);
        profile->key = kNoScreenKey;
        profile->name = "Applications";
        profile->items << QUrl::fromLocalFile("/tmp/ut-no-screen.desktop");

        // CustomMode::rebuild() 会用 model->files() 校验 dataHandler，返回同一条目避免被清理。
        stub.set_lamda(&CollectionModel::files, [this]() -> QList<QUrl> {
            __DBG_STUB_INVOKE__
            return profile->items;
        });
        stub.set_lamda(&ConfigPresenter::customProfile, [this]() -> QList<CollectionBaseDataPtr> {
            __DBG_STUB_INVOKE__
            return { profile };
        });
        stub.set_lamda(&ConfigPresenter::saveCustomProfile,
                       [](const ConfigPresenter *, const QList<CollectionBaseDataPtr> &) {
                           __DBG_STUB_INVOKE__
                       });
        stub.set_lamda(&ConfigPresenter::customStyle,
                       [](const ConfigPresenter *, const QString &) -> CollectionStyle {
                           __DBG_STUB_INVOKE__
                           return CollectionStyle();
                       });
        stub.set_lamda(&ConfigPresenter::writeCustomStyle,
                       [](const ConfigPresenter *, const QList<CollectionStyle> &) {
                           __DBG_STUB_INVOKE__
                       });
        stub.set_lamda(&FileOperator::setDataProvider,
                       [](FileOperator *, CollectionDataProvider *) {
                           __DBG_STUB_INVOKE__
                       });
        stub.set_lamda(&QWidget::show, [](QWidget *) { __DBG_STUB_INVOKE__ });
        stub.set_lamda(&QWidget::hide, [](QWidget *) { __DBG_STUB_INVOKE__ });

        mode = new CustomMode();
        mode->setCanvasModelShell(new CanvasModelShell(mode));
        mode->setCanvasViewShell(new CanvasViewShell(mode));
        mode->setCanvasGridShell(new CanvasGridShell(mode));
        mode->setCanvasManagerShell(new CanvasManagerShell(mode));
        mode->setCanvasSelectionShell(new CanvasSelectionShell(mode));

        ASSERT_TRUE(mode->initialize(model));
        ASSERT_FALSE(mode->d->dataHandler->keys().isEmpty());
    }

    void TearDown() override
    {
        delete mode;
        delete model;
        delete shell;
        stub.clear();
    }

public:
    stub_ext::StubExt stub;
    CustomMode *mode = nullptr;
    CollectionModel *model = nullptr;
    MockFileInfoModelShell *shell = nullptr;
    ConfigPresenter *presenter = nullptr;
    CollectionBaseDataPtr profile;
};

// 修复前：自定义模式下无屏幕时 rebuild() 同样在 createFrame(surfaces.first()) 崩溃。
TEST_F(UT_CustomModeEmptySurfaces, Rebuild_NoSurface_DoesNotCreateCollections)
{
    mode->setSurfaces({});
    ASSERT_FALSE(mode->d->dataHandler->keys().isEmpty());

    EXPECT_NO_THROW(mode->rebuild());

    EXPECT_TRUE(mode->d->holders.isEmpty());
}

// 新增接口核心行为：屏幕恢复后 setSurfaces() 必须补建自定义集合。
TEST_F(UT_CustomModeEmptySurfaces, SetSurfaces_SurfaceReturns_RebuildsCollections)
{
    mode->setSurfaces({});
    ASSERT_TRUE(mode->d->holders.isEmpty());

    mode->setSurfaces({ makeSurface() });

    EXPECT_TRUE(mode->d->holders.contains(kNoScreenKey));
}

// 已有集合时再次 setSurfaces() 不应重复 rebuild。
TEST_F(UT_CustomModeEmptySurfaces, SetSurfaces_WithExistingHolders_DoesNotRebuild)
{
    mode->setSurfaces({ makeSurface() });
    ASSERT_TRUE(mode->d->holders.contains(kNoScreenKey));

    QSignalSpy spy(mode, SIGNAL(collectionChanged()));
    mode->setSurfaces({ makeSurface() });

    EXPECT_EQ(spy.count(), 0);
}

// 构造顺序保护：initialize() 之前 dataHandler 为空，setSurfaces() 不能触发 rebuild。
TEST(UT_CustomModeEmptySurfacesGuard, SetSurfaces_BeforeInitialize_DoesNotRebuild)
{
    CustomMode mode;

    EXPECT_NO_THROW(mode.setSurfaces({ makeSurface() }));
    EXPECT_EQ(mode.getSurfaces().size(), 1);
}
