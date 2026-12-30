// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_utils.h"

#include "common/smartdirfileinfo.h"
#include "common/smartdirhelper.h"
#include "common/smartdiriterator.h"
#include "menus/smartdirmenuscene.h"
#include "query/smartdirpreviewregistry.h"
#include "query/smartdirquerycontroller.h"
#include "views/smartdirrulebar.h"

#include <dfm-base/dfm_menu_defines.h>

#include <dfm-framework/dpf.h>

#include <DDciIcon>
#include <DToolButton>
#include <QAction>
#include <QFile>
#include <QFontInfo>
#include <QIcon>
#include <QLabel>
#include <QDir>
#include <QMenu>
#include <QScopedPointer>
#include <QTemporaryDir>

#include <gtest/gtest.h>

DFMBASE_USE_NAMESPACE
DPSMARTDIR_USE_NAMESPACE

namespace {

class PreviewFakeBackend : public SmartDirSearchBackend
{
public:
    SmartDirSearchResult search(const SmartDirSearchRequest &request) override
    {
        requests.append(request);
        SmartDirSearchResult result;
        QStringList paths = hitPaths;
        if (paths.isEmpty() && !hitPath.isEmpty())
            paths.append(hitPath);
        for (const QString &path : paths) {
            SmartDirSearchHit hit;
            hit.path = path;
            hit.size = 1;
            hit.readable = true;
            result.hits.append(hit);
        }
        return result;
    }

    void cancel() override {}

    QString hitPath;
    QStringList hitPaths;
    QList<SmartDirSearchRequest> requests;
};

SmartDirQueryContext previewQueryContext(const QString &root)
{
    SmartDirQueryContext context;
    context.homePath = root;
    context.useDefaultBlacklist = false;
    context.index.fileNameIndexReady = true;
    context.index.contentIndexAvailable = true;
    context.index.ocrIndexAvailable = true;
    context.index.isInFileNameIndex = [](const QString &) { return true; };
    context.index.isHiddenPathOrInHiddenDir = [](const QString &) { return false; };
    context.index.isInContentIndex = [](const QString &) { return true; };
    context.index.isInOcrTextIndex = [](const QString &) { return true; };
    return context;
}

// The menu scene attributes actions to their owning scene; production scenes
// own the actions they create. The fake stands in for any scene (whitelisted
// or not) so both filters can be exercised in isolation. When it plays the
// WorkspaceMenu role it also builds the actions a real page would get, so the
// whole initialize -> create -> updateState pipeline can be exercised.
class TestOwnedMenuScene : public AbstractMenuScene
{
public:
    explicit TestOwnedMenuScene(const QString &ownerName = QStringLiteral("WorkspaceMenu"))
        : ownerName(ownerName)
    {
    }

    QString name() const override
    {
        return ownerName;
    }

    bool initialize(const QVariantHash &params) override
    {
        isEmptyArea = params.value(MenuParamKey::kIsEmptyArea).toBool();
        return AbstractMenuScene::initialize(params);
    }

    bool create(QMenu *menu) override
    {
        if (menu && ownerName == QStringLiteral("WorkspaceMenu")) {
            if (isEmptyArea) {
                addOwned(menu, QStringLiteral("refresh"));
                addOwned(menu, QStringLiteral("paste"));
                addOwned(menu, QStringLiteral("new-folder"));
            } else {
                addOwned(menu, QStringLiteral("open"));
                addOwned(menu, QStringLiteral("copy"));
                addOwned(menu, QStringLiteral("rename"));
                addOwned(menu, QStringLiteral("delete"));
            }
        }
        return AbstractMenuScene::create(menu);
    }

    AbstractMenuScene *scene(QAction *action) const override
    {
        if (owned.contains(action))
            return const_cast<TestOwnedMenuScene *>(this);
        return AbstractMenuScene::scene(action);
    }

    bool triggered(QAction *action) override
    {
        if (action && action->property(ActionPropertyKey::kActionID).toString()
                    == QStringLiteral("open"))
            return true;
        return AbstractMenuScene::triggered(action);
    }

    QAction *addOwned(QMenu *menu, const QString &id)
    {
        QAction *action = menu->addAction(id);
        action->setProperty(ActionPropertyKey::kActionID, id);
        owned.append(action);
        return action;
    }

    QList<QAction *> owned;

    void setCreateEmptyArea(bool on) { isEmptyArea = on; }

private:
    QString ownerName;
    bool isEmptyArea { false };
};

}   // namespace

namespace smartdir_menu_test {

// Stands in for dfmplugin-menu's scene factory so the smart directory scene
// can pull in the WorkspaceMenu and DConfigMenuFilter subscenes exactly like
// it does in production. Q_OBJECT requires a named namespace for AUTOMOC.
class FakeMenuHandle final : public QObject
{
    Q_OBJECT

public:
    static FakeMenuHandle *instance()
    {
        static FakeMenuHandle ins;
        return &ins;
    }

    void install()
    {
        static const bool installed = [this]() {
            dpfEvent->registerEventType(DPF_NAMESPACE::EventStratege::kSlot,
                                        QStringLiteral("dfmplugin_menu"),
                                        QStringLiteral("slot_MenuScene_CreateScene"));
            dpfSlotChannel->connect(QStringLiteral("dfmplugin_menu"),
                                    QStringLiteral("slot_MenuScene_CreateScene"),
                                    this, &FakeMenuHandle::handleCreateScene);
            return true;
        }();
        Q_UNUSED(installed)
    }

    bool isEmptyArea { false };

public slots:
    AbstractMenuScene *handleCreateScene(const QString &name)
    {
        if (name == QStringLiteral("WorkspaceMenu")) {
            auto *workspace = new TestOwnedMenuScene(QStringLiteral("WorkspaceMenu"));
            workspace->setCreateEmptyArea(isEmptyArea);
            return workspace;
        }
        if (name == QStringLiteral("DConfigMenuFilter"))
            return new TestOwnedMenuScene(QStringLiteral("DConfigMenuFilter"));
        return nullptr;
    }
};

}   // namespace smartdir_menu_test

TEST(SmartDirPreviewTest, RegistryAndHelperResolvePreviewUrl)
{
    SmartDirPreviewRegistry *registry = SmartDirPreviewRegistry::instance();
    const QUrl url = SmartDirHelper::previewUrl(QStringLiteral("preview-unit-test"));

    EXPECT_TRUE(SmartDirHelper::isPreviewUrl(url));
    EXPECT_EQ(SmartDirHelper::previewId(url), QStringLiteral("preview-unit-test"));
    EXPECT_FALSE(registry->contains(url));

    SmartDirDefinition definition;
    definition.id = QStringLiteral("preview-unit-test");
    definition.name = QStringLiteral("Preview name");
    definition.targets = { QStringLiteral("fileName") };
    registry->set(url, definition);

    EXPECT_TRUE(registry->contains(url));
    SmartDirDefinition readBack;
    ASSERT_TRUE(registry->definition(url, &readBack));
    EXPECT_EQ(readBack.name, definition.name);
    EXPECT_EQ(SmartDirHelper::ruleName(url), QStringLiteral("Preview name"));

    SmartDirFileInfo info(url);
    EXPECT_TRUE(info.exists());
    EXPECT_EQ(info.displayOf(FileInfo::DisplayInfoType::kFileDisplayName),
              QStringLiteral("Preview name"));

    registry->remove(url);
    EXPECT_FALSE(registry->contains(url));
    SmartDirFileInfo missingInfo(url);
    EXPECT_FALSE(missingInfo.exists());
}

TEST(SmartDirPreviewTest, IteratorQueriesDraftDefinitionFromRegistry)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    const QString filePath = root.path() + QStringLiteral("/draft-hit.pdf");
    ASSERT_TRUE(smartdir_test::writeRaw(filePath, "x"));

    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-iterator");
    draft.name = QStringLiteral("Draft");
    draft.keywords = { QStringLiteral("draft") };
    draft.targets = { QStringLiteral("fileName") };
    draft.roots = { SmartDirRoot { QUrl::fromLocalFile(root.path()), true } };

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    PreviewFakeBackend backend;
    backend.hitPath = filePath;
    SmartDirQueryContext context = previewQueryContext(root.path());
    SmartDirIterator iterator(url, {}, QDir::NoFilter, QDirIterator::NoIteratorFlags,
                              &backend, &context, nullptr);

    const QList<QSharedPointer<SortFileInfo>> hits = iterator.sortFileInfoList();
    ASSERT_EQ(hits.size(), 1);
    EXPECT_EQ(hits.first()->fileUrl(), QUrl::fromLocalFile(filePath));
    EXPECT_EQ(backend.requests.size(), 1);

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, IteratorAppliesPreviewExclusions)
{
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());

    const QString keepPath = root.path() + QStringLiteral("/keep.pdf");
    const QString excludedPath = root.path() + QStringLiteral("/excluded.pdf");
    ASSERT_TRUE(smartdir_test::writeRaw(keepPath, "x"));
    ASSERT_TRUE(smartdir_test::writeRaw(excludedPath, "x"));

    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-iterator-exclusions");
    draft.name = QStringLiteral("Draft");
    draft.keywords = { QStringLiteral("pdf") };
    draft.targets = { QStringLiteral("fileName") };
    draft.roots = { SmartDirRoot { QUrl::fromLocalFile(root.path()), true } };

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft, { excludedPath });
    EXPECT_EQ(SmartDirPreviewRegistry::instance()->exclusions(url),
              QStringList { excludedPath });

    PreviewFakeBackend backend;
    backend.hitPaths = { keepPath, excludedPath };
    SmartDirQueryContext context = previewQueryContext(root.path());
    SmartDirIterator iterator(url, {}, QDir::NoFilter, QDirIterator::NoIteratorFlags,
                              &backend, &context, nullptr);

    const QList<QSharedPointer<SortFileInfo>> hits = iterator.sortFileInfoList();
    ASSERT_EQ(hits.size(), 1);
    EXPECT_EQ(hits.first()->fileUrl(), QUrl::fromLocalFile(keepPath));

    SmartDirPreviewRegistry::instance()->remove(url);
    EXPECT_TRUE(SmartDirPreviewRegistry::instance()->exclusions(url).isEmpty());
}

TEST(SmartDirPreviewTest, RuleBarHidesPreviewControls)
{
    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-rulebar");
    draft.name = QStringLiteral("Draft");
    draft.keywords = { QStringLiteral("invoice") };
    draft.targets = { QStringLiteral("fileName") };
    draft.roots = { SmartDirRoot { QUrl::fromLocalFile(QDir::homePath()), true } };

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    SmartDirRuleBar bar;
    bar.setUrl(url);
    auto *refresh = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarRefresh"));
    auto *edit = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarEdit"));
    ASSERT_NE(refresh, nullptr);
    ASSERT_NE(edit, nullptr);
    EXPECT_TRUE(refresh->isHidden());
    EXPECT_TRUE(edit->isHidden());

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, RuleBarUsesDesignChipLayoutAndFont)
{
    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-chip-layout");
    draft.name = QStringLiteral("Draft");
    draft.fileTypes = { QStringLiteral("pdf") };
    draft.targets = { QStringLiteral("fileName") };

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    SmartDirRuleBar bar;
    bar.resize(900, 40);
    bar.setUrl(url);
    bar.show();
    QCoreApplication::processEvents();

    auto *title = bar.findChild<QLabel *>(QStringLiteral("smartDirRuleBarTitle"));
    ASSERT_NE(title, nullptr);
    EXPECT_TRUE(title->text().startsWith(QStringLiteral("Classification conditions")));
    EXPECT_EQ(QFontInfo(title->font()).pixelSize(), 14);

    const QList<QLabel *> tags = bar.findChildren<QLabel *>(QStringLiteral("smartDirRuleBarTag"));
    ASSERT_EQ(tags.size(), 1);
    QLabel *pdfTag = tags.first();
    EXPECT_EQ(pdfTag->accessibleName(), QStringLiteral("PDF"));
    const int expectedMinWidth = 4 + 16 + 4
            + pdfTag->fontMetrics().horizontalAdvance(QStringLiteral("PDF")) + 6;
    EXPECT_GE(pdfTag->sizeHint().width(), expectedMinWidth);
    EXPECT_GE(pdfTag->width(), expectedMinWidth);

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, RuleBarOverflowUsesEllipsisAndShowsHiddenTags)
{
    SmartDirDefinition draft;
    draft.id = QStringLiteral("preview-overflow");
    draft.name = QStringLiteral("Draft");
    draft.keywords = { QStringLiteral("invoice"), QStringLiteral("receipt"),
                       QStringLiteral("tax"), QStringLiteral("finance") };
    draft.fileTypes = { QStringLiteral("word"), QStringLiteral("image"),
                        QStringLiteral("excel"), QStringLiteral("pdf") };
    draft.targets = { QStringLiteral("fileName") };
    draft.roots = { SmartDirRoot { QUrl::fromLocalFile(QDir::homePath()), true } };
    draft.size.min = 10LL * 1024 * 1024;

    const QUrl url = SmartDirHelper::previewUrl(draft.id);
    SmartDirPreviewRegistry::instance()->set(url, draft);

    SmartDirRuleBar bar;
    bar.resize(520, 40);
    bar.setUrl(url);
    bar.show();
    QCoreApplication::processEvents();

    auto *more = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarMore"));
    ASSERT_NE(more, nullptr);
    EXPECT_FALSE(more->isHidden());
    EXPECT_EQ(more->text(), QStringLiteral("…"));
    EXPECT_FALSE(more->toolTip().isEmpty());
    EXPECT_LE(more->width(), 32);

    SmartDirPreviewRegistry::instance()->remove(url);
}

TEST(SmartDirPreviewTest, RuleBarPlacesEditLeftOfRefresh)
{
    EXPECT_TRUE(QFile::exists(QStringLiteral(":/dsg/built-in-icons/smartdir-edit.dci")));
    EXPECT_TRUE(QFile::exists(QStringLiteral(":/dsg/built-in-icons/smartdir-refresh.dci")));
    EXPECT_TRUE(QFile::exists(QStringLiteral(":/dsg/built-in-icons/smartdir-warning.dci")));
    EXPECT_FALSE(DTK_GUI_NAMESPACE::DDciIcon::fromTheme(QStringLiteral("smartdir-edit")).isNull());
    EXPECT_FALSE(DTK_GUI_NAMESPACE::DDciIcon::fromTheme(QStringLiteral("smartdir-refresh")).isNull());
    EXPECT_FALSE(DTK_GUI_NAMESPACE::DDciIcon::fromTheme(QStringLiteral("smartdir-warning")).isNull());
    EXPECT_FALSE(QFile::exists(
            QStringLiteral(":/icons/deepin/builtin/texts/dfm_smartdir_edit_16px.svg")));
    EXPECT_FALSE(QFile::exists(
            QStringLiteral(":/icons/deepin/builtin/texts/dfm_smartdir_refresh_16px.svg")));

    SmartDirRuleBar bar;
    bar.resize(1040, 40);
    bar.setUrl(SmartDirHelper::resultUrl(QStringLiteral("sd-controls-order")));
    auto *alert = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarAlert"));
    auto *edit = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarEdit"));
    auto *refresh = bar.findChild<DTK_WIDGET_NAMESPACE::DToolButton *>(
            QStringLiteral("smartDirRuleBarRefresh"));
    ASSERT_NE(alert, nullptr);
    ASSERT_NE(edit, nullptr);
    ASSERT_NE(refresh, nullptr);

    edit->show();
    bar.show();
    QCoreApplication::processEvents();
    EXPECT_FALSE(alert->icon().isNull());
    EXPECT_FALSE(edit->icon().isNull());
    EXPECT_FALSE(refresh->icon().isNull());
    EXPECT_EQ(refresh->width(), 24);
    EXPECT_EQ(edit->width(), 24);
    EXPECT_EQ(refresh->iconSize(), QSize(16, 16));
    EXPECT_EQ(edit->iconSize(), QSize(16, 16));
    EXPECT_LT(edit->x(), refresh->x());
    EXPECT_LE(refresh->geometry().right(), bar.width() - 12);
    EXPECT_GE(refresh->x() - edit->geometry().right() - 1, 12);
}

TEST(SmartDirPreviewTest, MenuSceneHidesPreviewWriteActions)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);
    EXPECT_EQ(scene->name(), QStringLiteral("SmartDirMenu"));

    const QUrl preview = SmartDirHelper::previewUrl(QStringLiteral("preview-menu-hide"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, preview);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9301));
    ASSERT_TRUE(scene->initialize(params));

    // Heap-owned: addSubscene parents it to the scene, which deletes it.
    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    QAction *rename = owner->addOwned(&menu, QStringLiteral("rename"));
    QAction *remove = owner->addOwned(&menu, QStringLiteral("delete"));
    QAction *cut = owner->addOwned(&menu, QStringLiteral("cut"));
    QAction *paste = owner->addOwned(&menu, QStringLiteral("paste"));
    QAction *compress = owner->addOwned(&menu, QStringLiteral("compress"));
    // An action no scene owns: the whitelist hides it, mirroring how
    // third-party extension actions are dropped.
    QAction *thirdParty = menu.addAction(QStringLiteral("third-party-action"));
    thirdParty->setProperty(ActionPropertyKey::kActionID, QStringLiteral("third-party-action"));
    QAction *copy = owner->addOwned(&menu, QStringLiteral("copy"));
    QAction *open = owner->addOwned(&menu, QStringLiteral("open"));
    QAction *openWith = owner->addOwned(&menu, QStringLiteral("open-with"));
    QAction *property = owner->addOwned(&menu, QStringLiteral("property"));

    scene->updateState(&menu);
    EXPECT_FALSE(rename->isVisible());
    EXPECT_FALSE(remove->isVisible());
    EXPECT_FALSE(cut->isVisible());
    EXPECT_FALSE(paste->isVisible());
    // Unknown ids and actions without a whitelisted owner scene stay hidden.
    EXPECT_FALSE(compress->isVisible());
    EXPECT_FALSE(thirdParty->isVisible());
    EXPECT_TRUE(copy->isVisible());
    EXPECT_TRUE(open->isVisible());
    EXPECT_TRUE(openWith->isVisible());
    EXPECT_TRUE(property->isVisible());
    EXPECT_TRUE(scene->triggered(rename));
    EXPECT_FALSE(scene->triggered(copy));

}


TEST(SmartDirPreviewTest, MenuSceneBlocksNewAndPasteAtResultRoot)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    const QUrl resultRoot = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-root"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultRoot);
    params.insert(MenuParamKey::kIsEmptyArea, true);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9302));
    ASSERT_TRUE(scene->initialize(params));

    // Heap-owned: addSubscene parents it to the scene, which deletes it.
    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    QAction *newFolder = owner->addOwned(&menu, QStringLiteral("new-folder"));
    QAction *newDocument = owner->addOwned(&menu, QStringLiteral("new-document"));
    QAction *paste = owner->addOwned(&menu, QStringLiteral("paste"));
    QAction *refresh = owner->addOwned(&menu, QStringLiteral("refresh"));
    QAction *selectAll = owner->addOwned(&menu, QStringLiteral("select-all"));
    QAction *sortBy = owner->addOwned(&menu, QStringLiteral("sort-by"));

    scene->updateState(&menu);
    EXPECT_FALSE(newFolder->isVisible());
    EXPECT_FALSE(newDocument->isVisible());
    EXPECT_FALSE(paste->isVisible());
    EXPECT_TRUE(refresh->isVisible());
    EXPECT_TRUE(selectAll->isVisible());
    EXPECT_TRUE(sortBy->isVisible());
    EXPECT_TRUE(scene->triggered(newFolder));
    EXPECT_FALSE(scene->triggered(refresh));

}


TEST(SmartDirPreviewTest, MenuSceneHidesWriteActionsInFormalResult)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-formal"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9303));
    ASSERT_TRUE(scene->initialize(params));

    // Heap-owned: addSubscene parents it to the scene, which deletes it.
    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    QAction *rename = owner->addOwned(&menu, QStringLiteral("rename"));
    QAction *remove = owner->addOwned(&menu, QStringLiteral("delete"));
    QAction *cut = owner->addOwned(&menu, QStringLiteral("cut"));
    QAction *copy = owner->addOwned(&menu, QStringLiteral("copy"));
    QAction *open = owner->addOwned(&menu, QStringLiteral("open"));

    scene->updateState(&menu);
    EXPECT_FALSE(rename->isVisible());
    EXPECT_FALSE(remove->isVisible());
    EXPECT_FALSE(cut->isVisible());
    EXPECT_TRUE(copy->isVisible());
    EXPECT_TRUE(open->isVisible());
    EXPECT_TRUE(scene->triggered(rename));
    EXPECT_FALSE(scene->triggered(copy));

}


TEST(SmartDirPreviewTest, MenuSceneKeepsRefreshOnlyOnFormalPages)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    // Heap-owned: addSubscene parents it to the scene, which deletes it.
    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    const QUrl preview = SmartDirHelper::previewUrl(QStringLiteral("preview-menu-refresh"));
    QVariantHash previewParams;
    previewParams.insert(MenuParamKey::kCurrentDir, preview);
    previewParams.insert(MenuParamKey::kIsEmptyArea, true);
    previewParams.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9304));
    ASSERT_TRUE(scene->initialize(previewParams));

    QMenu previewMenu;
    QAction *previewRefresh = owner->addOwned(&previewMenu, QStringLiteral("refresh"));
    scene->updateState(&previewMenu);
    EXPECT_FALSE(previewRefresh->isVisible());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-refresh"));
    QVariantHash resultParams;
    resultParams.insert(MenuParamKey::kCurrentDir, resultUrl);
    resultParams.insert(MenuParamKey::kIsEmptyArea, true);
    resultParams.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9305));
    ASSERT_TRUE(scene->initialize(resultParams));

    QMenu resultMenu;
    QAction *resultRefresh = owner->addOwned(&resultMenu, QStringLiteral("refresh"));
    scene->updateState(&resultMenu);
    EXPECT_TRUE(resultRefresh->isVisible());

}


TEST(SmartDirPreviewTest, MenuSceneRejectsInvalidMenuParams)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    // Without a current dir the scene cannot build a menu and declines.
    QVariantHash emptyParams;
    EXPECT_FALSE(scene->initialize(emptyParams));

    // An empty string yields an invalid QUrl and is rejected as well.
    QVariantHash bogusParams;
    bogusParams.insert(MenuParamKey::kCurrentDir, QString());
    EXPECT_FALSE(scene->initialize(bogusParams));
}

TEST(SmartDirPreviewTest, MenuSceneCreatePopulatesParentMenu)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-create"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9306));
    ASSERT_TRUE(scene->initialize(params));

    QMenu menu;
    EXPECT_TRUE(scene->create(&menu));
    scene->updateState(&menu);
}

TEST(SmartDirPreviewTest, MenuSceneKeepsSeparatorsVisible)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-separator"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9307));
    ASSERT_TRUE(scene->initialize(params));

    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    QAction *separator = menu.addSeparator();
    QAction *rename = owner->addOwned(&menu, QStringLiteral("rename"));
    QAction *copy = owner->addOwned(&menu, QStringLiteral("copy"));
    menu.addSeparator();

    scene->updateState(&menu);
    // Hiding neighbours must not strand orphan separators.
    EXPECT_TRUE(separator->isVisible());
    EXPECT_FALSE(rename->isVisible());
    EXPECT_TRUE(copy->isVisible());
}

TEST(SmartDirPreviewTest, MenuSceneFiltersActionsByOwningScene)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-scenes"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9308));
    ASSERT_TRUE(scene->initialize(params));

    // A whitelisted owner scene keeps its actions; the third-party extension
    // scene (ExtendMenu) and every unknown scene lose theirs wholesale.
    TestOwnedMenuScene *workspace = new TestOwnedMenuScene(QStringLiteral("WorkspaceMenu"));
    scene->addSubscene(workspace);
    TestOwnedMenuScene *opendir = new TestOwnedMenuScene(QStringLiteral("OpenDirMenu"));
    scene->addSubscene(opendir);
    TestOwnedMenuScene *extend = new TestOwnedMenuScene(QStringLiteral("ExtendMenu"));
    scene->addSubscene(extend);
    TestOwnedMenuScene *unknown = new TestOwnedMenuScene(QStringLiteral("SomeThirdPartyMenu"));
    scene->addSubscene(unknown);

    QMenu menu;
    QAction *copy = workspace->addOwned(&menu, QStringLiteral("copy"));
    QAction *reverseSelect = opendir->addOwned(&menu, QStringLiteral("reverse-select"));
    QAction *compress = extend->addOwned(&menu, QStringLiteral("compress"));
    QAction *mystery = unknown->addOwned(&menu, QStringLiteral("mystery-action"));

    scene->updateState(&menu);
    EXPECT_TRUE(copy->isVisible());
    EXPECT_TRUE(reverseSelect->isVisible());
    EXPECT_FALSE(compress->isVisible());
    EXPECT_FALSE(mystery->isVisible());
}

TEST(SmartDirPreviewTest, MenuSceneDispatchesTriggeredToSubscenes)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());
    ASSERT_NE(scene, nullptr);

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-triggered"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9309));
    ASSERT_TRUE(scene->initialize(params));

    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    QAction *open = owner->addOwned(&menu, QStringLiteral("open"));
    QAction *copy = owner->addOwned(&menu, QStringLiteral("copy"));

    // "open" is handled by the owning subscene, "copy" falls through to no
    // handler and returns false.
    EXPECT_TRUE(scene->triggered(open));
    EXPECT_FALSE(scene->triggered(copy));
}


TEST(SmartDirPreviewTest, MenuSceneChainsWorkspaceAndFilterScenes)
{
    auto *fakeMenu = smartdir_menu_test::FakeMenuHandle::instance();
    fakeMenu->install();
    fakeMenu->isEmptyArea = false;

    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-chain"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kSelectFiles,
                  QVariant::fromValue(QList<QUrl> { QUrl::fromLocalFile(
                          QStringLiteral("/home/ut-open-location.txt")) }));
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9310));
    ASSERT_TRUE(scene->initialize(params));

    // The scene pulls in the two scenes it creates by name.
    QStringList subNames;
    for (AbstractMenuScene *sub : scene->subscene())
        subNames << sub->name();
    EXPECT_TRUE(subNames.contains(QStringLiteral("WorkspaceMenu")));
    EXPECT_TRUE(subNames.contains(QStringLiteral("DConfigMenuFilter")));

    // create() builds the menu through the chained scenes...
    QMenu menu;
    EXPECT_TRUE(scene->create(&menu));
    const QList<QAction *> actions = menu.actions();
    ASSERT_EQ(actions.size(), 5);

    // ... and updateState filters exactly like it does for hand-built menus.
    scene->updateState(&menu);
    QHash<QString, bool> visible;
    for (QAction *action : actions)
        visible[action->property(ActionPropertyKey::kActionID).toString()] = action->isVisible();
    EXPECT_TRUE(visible.value(QStringLiteral("open")));
    EXPECT_TRUE(visible.value(QStringLiteral("copy")));
    EXPECT_TRUE(visible.value(QStringLiteral("open-file-location")));
    EXPECT_FALSE(visible.value(QStringLiteral("rename")));
    EXPECT_FALSE(visible.value(QStringLiteral("delete")));

    QStringList orderedIds;
    for (QAction *action : menu.actions())
        orderedIds << action->property(ActionPropertyKey::kActionID).toString();
    ASSERT_GE(orderedIds.size(), 2);
    EXPECT_EQ(orderedIds.at(0), QStringLiteral("open"));
    EXPECT_EQ(orderedIds.at(1), QStringLiteral("open-file-location"));
}

TEST(SmartDirPreviewTest, MenuSceneChainsBuildEmptyAreaMenu)
{
    auto *fakeMenu = smartdir_menu_test::FakeMenuHandle::instance();
    fakeMenu->install();
    fakeMenu->isEmptyArea = true;

    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-chain-empty"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, true);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9311));
    ASSERT_TRUE(scene->initialize(params));

    QMenu menu;
    ASSERT_TRUE(scene->create(&menu));
    const QList<QAction *> actions = menu.actions();
    ASSERT_EQ(actions.size(), 3);

    scene->updateState(&menu);
    QHash<QString, bool> visible;
    for (QAction *action : actions)
        visible[action->property(ActionPropertyKey::kActionID).toString()] = action->isVisible();
    EXPECT_TRUE(visible.value(QStringLiteral("refresh")));
    EXPECT_FALSE(visible.value(QStringLiteral("paste")));
    EXPECT_FALSE(visible.value(QStringLiteral("new-folder")));
}

TEST(SmartDirPreviewTest, MenuSceneDropsFailingSubscenes)
{
    class FailingScene : public AbstractMenuScene
    {
    public:
        QString name() const override { return QStringLiteral("FailingMenu"); }
        bool initialize(const QVariantHash &) override { return false; }
        bool create(QMenu *menu) override
        {
            menu->addAction(QStringLiteral("should-not-appear"));
            return true;
        }
    };

    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-failing"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9312));
    ASSERT_TRUE(scene->initialize(params));

    // A subscene added before a second initialize that fails is removed and
    // deleted by the framework, so it can never contribute actions.
    auto *failing = new FailingScene;
    scene->addSubscene(failing);
    ASSERT_TRUE(scene->initialize(params));

    bool stillThere = false;
    for (AbstractMenuScene *sub : scene->subscene())
        if (sub == failing)
            stillThere = true;
    EXPECT_FALSE(stillThere);

    QMenu menu;
    scene->create(&menu);
    for (QAction *action : menu.actions())
        EXPECT_NE(action->text(), QStringLiteral("should-not-appear"));
}

TEST(SmartDirPreviewTest, MenuSceneUpdateStateToleratesNullMenu)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-null"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9313));
    ASSERT_TRUE(scene->initialize(params));

    // Must not crash.
    scene->updateState(nullptr);
}

TEST(SmartDirPreviewTest, MenuSceneTriggeredSwallowsEveryWriteAction)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-denylist"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9314));
    ASSERT_TRUE(scene->initialize(params));

    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    const QStringList writeIds {
        QStringLiteral("rename"), QStringLiteral("delete"),
        QStringLiteral("cut"), QStringLiteral("paste"),
        QStringLiteral("new-folder"), QStringLiteral("new-document"),
        QStringLiteral("new-office-text"), QStringLiteral("new-spreadsheets"),
        QStringLiteral("new-presentation"), QStringLiteral("new-plain-text"),
        QStringLiteral("create-system-link"), QStringLiteral("share"),
        QStringLiteral("send-to"), QStringLiteral("send-to-desktop"),
        QStringLiteral("send-to-bluetooth"), QStringLiteral("set-as-wallpaper"),
        QStringLiteral("empty-trash"), QStringLiteral("move-to-trash"),
        QStringLiteral("undo"), QStringLiteral("redo")
    };
    for (const QString &id : writeIds) {
        QAction *action = owner->addOwned(&menu, id);
        EXPECT_TRUE(scene->triggered(action)) << id.toStdString();
    }

    // A null action falls through without crashing.
    EXPECT_FALSE(scene->triggered(nullptr));
}

TEST(SmartDirPreviewTest, MenuScenePreviewSwallowsRefresh)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl preview = SmartDirHelper::previewUrl(QStringLiteral("preview-menu-triggered"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, preview);
    params.insert(MenuParamKey::kIsEmptyArea, true);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9315));
    ASSERT_TRUE(scene->initialize(params));

    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    QAction *refresh = owner->addOwned(&menu, QStringLiteral("refresh"));

    scene->updateState(&menu);
    EXPECT_FALSE(refresh->isVisible());
    // Even if the hidden action somehow fired, the preview swallows it.
    EXPECT_TRUE(scene->triggered(refresh));
}

TEST(SmartDirPreviewTest, MenuSceneEmptyAreaWhitelistMatrix)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-matrix-empty"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, true);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9316));
    ASSERT_TRUE(scene->initialize(params));

    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    const QStringList allowedIds {
        QStringLiteral("refresh"), QStringLiteral("select-all"),
        QStringLiteral("display-as"), QStringLiteral("sort-by"),
        QStringLiteral("group-by")
    };
    const QStringList blockedIds {
        QStringLiteral("property"),
        QStringLiteral("open"), QStringLiteral("copy"), QStringLiteral("paste"),
        QStringLiteral("cut"), QStringLiteral("rename"), QStringLiteral("delete"),
        QStringLiteral("new-folder"), QStringLiteral("reverse-select"),
        QStringLiteral("open-in-new-window"), QStringLiteral("undo")
    };
    for (const QString &id : allowedIds + blockedIds)
        owner->addOwned(&menu, id);

    scene->updateState(&menu);
    for (const QString &id : allowedIds) {
        QAction *action = menu.actions().at(static_cast<int>(allowedIds.indexOf(id)));
        EXPECT_TRUE(action->isVisible()) << id.toStdString();
    }
    for (const QString &id : blockedIds) {
        QAction *action = menu.actions().at(static_cast<int>(allowedIds.size() + blockedIds.indexOf(id)));
        EXPECT_FALSE(action->isVisible()) << id.toStdString();
    }
}

TEST(SmartDirPreviewTest, MenuSceneFileAreaWhitelistMatrix)
{
    SmartDirMenuCreator creator;
    QScopedPointer<AbstractMenuScene> scene(creator.create());

    const QUrl resultUrl = SmartDirHelper::resultUrl(QStringLiteral("sd-menu-matrix-file"));
    QVariantHash params;
    params.insert(MenuParamKey::kCurrentDir, resultUrl);
    params.insert(MenuParamKey::kIsEmptyArea, false);
    params.insert(MenuParamKey::kWindowId, QVariant::fromValue<qulonglong>(9317));
    ASSERT_TRUE(scene->initialize(params));

    TestOwnedMenuScene *owner = new TestOwnedMenuScene;
    scene->addSubscene(owner);

    QMenu menu;
    const QStringList allowedIds {
        QStringLiteral("open"), QStringLiteral("open-with"), QStringLiteral("copy"),
        QStringLiteral("copy-file-path"), QStringLiteral("copy-folder-path"),
        QStringLiteral("reverse-select"), QStringLiteral("property")
    };
    const QStringList blockedIds {
        QStringLiteral("select-all"), QStringLiteral("refresh"),
        QStringLiteral("display-as"), QStringLiteral("sort-by"),
        QStringLiteral("group-by"), QStringLiteral("paste"),
        QStringLiteral("cut"), QStringLiteral("rename"), QStringLiteral("delete"),
        QStringLiteral("new-folder"), QStringLiteral("undo"), QStringLiteral("redo")
    };
    for (const QString &id : allowedIds + blockedIds)
        owner->addOwned(&menu, id);

    scene->updateState(&menu);
    for (const QString &id : allowedIds) {
        QAction *action = menu.actions().at(static_cast<int>(allowedIds.indexOf(id)));
        EXPECT_TRUE(action->isVisible()) << id.toStdString();
    }
    for (const QString &id : blockedIds) {
        QAction *action = menu.actions().at(static_cast<int>(allowedIds.size() + blockedIds.indexOf(id)));
        EXPECT_FALSE(action->isVisible()) << id.toStdString();
    }
}

#include "test_smartdirpreview.moc"
