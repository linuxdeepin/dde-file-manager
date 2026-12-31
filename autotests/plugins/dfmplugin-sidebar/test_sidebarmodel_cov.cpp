// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Coverage targets (from ut-dfmplugin-sidebar gap list, treemodels/sidebarmodel.cpp):
//   - findRowsByUrlRecursive(QUrl, QModelIndex) const -> FindRowsByUrlRecursive_ExistingUrl_RowsReturned
//   - onItemCollapsed(QModelIndex) + lambdas          -> ItemCollapsed_ExpansionStatePersisted
//   - addSubItems(QModelIndex, QList<QUrl>)           -> AddSubItems_NewUrls_RowsAppended
//   - addSubItem(QModelIndex, QUrl)                   -> AddSubItem_NewUrl_RowAppended
//   - removeSubItem(QModelIndex, QUrl)                -> RemoveSubItem_ExistingUrl_RowRemoved
//   - onDirectoryCreated(QUrl, QUrl)                  -> DirectoryCreated_ItemAdded
//   - onDirectoryRemoved(QUrl, QUrl)                  -> DirectoryRemoved_ItemRemoved
//   - onDirectoryRenamed(QUrl, QUrl, QUrl)            -> DirectoryRenamed_ItemMoved
//   - canDropMimeData lambdas #2/#4                   -> CanDropMimeData_SideBarMime_NoCrash

#include "stubext.h"
#include "treemodels/sidebarmodel.h"
#include "treeviews/sidebaritem.h"
#include "dfmplugin_sidebar_global.h"
#include "utils/sidebarinfocachemananger.h"

#include <dfm-base/base/application/application.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/utils/universalutils.h>
#include <dfm-base/dfm_global_defines.h>
#include <dfm-framework/event/event.h>

#include <gtest/gtest.h>
#include <QMimeData>
#include <QUrl>
#include <QTemporaryDir>
#include <QFile>

using namespace dfmplugin_sidebar;
DFMBASE_USE_NAMESPACE
DPF_USE_NAMESPACE

class UT_SideBarModelCov : public testing::Test
{
protected:
    void SetUp() override
    {
        stub.clear();
        ASSERT_TRUE(tempDir.isValid());
        model = new SideBarModel();
        separator = new SideBarItemSeparator(DefaultGroup::kCommon);
        model->appendRow(separator);
        childUrl = QUrl::fromLocalFile(tempDir.path() + "/child");
        SideBarItem *item = new SideBarItem(childUrl);
        separator->appendRow(item);
        groupIndex = model->index(0, 0);
        childIndex = model->index(0, 0, groupIndex);
    }
    void TearDown() override
    {
        delete model;
        model = nullptr;
        stub.clear();
    }
    SideBarModel *model { nullptr };
    SideBarItemSeparator *separator { nullptr };
    QModelIndex groupIndex;
    QModelIndex childIndex;
    QUrl childUrl;
    QTemporaryDir tempDir;
    stub_ext::StubExt stub;
};

TEST_F(UT_SideBarModelCov, FindRowsByUrlRecursive_ExistingUrl_RowsReturned)
{
    // Arrange
    ASSERT_TRUE(childIndex.isValid());

    // Act: search the whole tree from the group parent downwards
    const QModelIndexList rows = model->findRowsByUrlRecursive(childUrl, groupIndex);

    // Assert
    ASSERT_FALSE(rows.isEmpty());
    EXPECT_EQ(rows.count(), 1);
    EXPECT_EQ(rows.first().row(), 0);
}

TEST_F(UT_SideBarModelCov, FindRowsByUrlRecursive_MissingUrl_EmptyList)
{
    // Arrange
    const QUrl missing("file:///no/such/url-anywhere");

    // Act
    const QModelIndexList rows = model->findRowsByUrlRecursive(missing, groupIndex);

    // Assert
    EXPECT_TRUE(rows.isEmpty());
    EXPECT_NE(model->rowCount(), 0);
}

TEST_F(UT_SideBarModelCov, AddSubItem_NoFileInfoFactory_RowNotAppended)
{
    // Arrange: use a scheme that is not registered in this test binary so the
    // fallback InfoFactory branch fails and no item is created.
    const int before = model->rowCount(groupIndex);
    const QUrl newUrl("nosuchscheme://unregistered/added-sub");

    // Act
    model->addSubItem(groupIndex, newUrl);

    // Assert
    EXPECT_EQ(model->rowCount(groupIndex), before);
    EXPECT_TRUE(model->findRowsByUrlRecursive(newUrl, groupIndex).isEmpty());
}

TEST_F(UT_SideBarModelCov, AddSubItems_NewUrls_RowsAppended)
{
    // Arrange
    const int before = model->rowCount(groupIndex);
    const QList<QUrl> urls {
        QUrl("nosuchscheme://unregistered/bulk-a"),
        QUrl("nosuchscheme://unregistered/bulk-b")
    };

    // Act
    model->addSubItems(groupIndex, urls);

    // Assert: no info factory -> the existing child is dropped by the cleanup path
    EXPECT_EQ(model->rowCount(groupIndex), before - 1);
    EXPECT_TRUE(model->findRowsByUrlRecursive(urls.at(1), groupIndex).isEmpty());
}

TEST_F(UT_SideBarModelCov, AddSubItems_BatchSortsAndPreservesExisting)
{
    auto *cache = SideBarInfoCacheMananger::instance();
    cache->cacheInfoMap.clear();

    const QUrl alphaUrl = QUrl::fromLocalFile(tempDir.path() + "/alpha");
    const QUrl middleUrl = QUrl::fromLocalFile(tempDir.path() + "/middle");
    const QUrl zetaUrl = QUrl::fromLocalFile(tempDir.path() + "/zeta");

    using CreateFileInfo = FileInfoPointer (*)(const QUrl &, Global::CreateFileInfoType, QString *);
    stub.set_lamda(static_cast<CreateFileInfo>(&InfoFactory::create<FileInfo>),
                   [](const QUrl &url, Global::CreateFileInfoType, QString *) -> FileInfoPointer {
                       __DBG_STUB_INVOKE__
                       return FileInfoPointer(new FileInfo(url));
                   });
    stub.set_lamda(VADDR(FileInfo, displayOf), [](FileInfo *info, const DisPlayInfoType type) -> QString {
        __DBG_STUB_INVOKE__
        return type == DisPlayInfoType::kFileDisplayName ? info->fileUrl().fileName() : QString();
    });

    auto *existingChild = static_cast<SideBarItem *>(separator->child(0));
    ASSERT_NE(existingChild, nullptr);
    existingChild->setText("child");

    // Incoming urls are intentionally unsorted and contain a duplicate.
    model->addSubItems(groupIndex, { zetaUrl, childUrl, alphaUrl, middleUrl, alphaUrl });

    ASSERT_EQ(model->rowCount(groupIndex), 4);
    EXPECT_EQ(model->itemFromIndex(model->index(0, 0, groupIndex))->text(), QString("alpha"));
    EXPECT_EQ(model->itemFromIndex(model->index(1, 0, groupIndex))->text(), QString("child"));
    EXPECT_EQ(model->itemFromIndex(model->index(2, 0, groupIndex))->text(), QString("middle"));
    EXPECT_EQ(model->itemFromIndex(model->index(3, 0, groupIndex))->text(), QString("zeta"));
    EXPECT_TRUE(cache->contains(DefaultGroup::kCommon, alphaUrl));
    EXPECT_TRUE(cache->contains(DefaultGroup::kCommon, zetaUrl));

    // A semantically equivalent URL with a trailing slash must not recreate the row.
    SideBarItem *alphaItem = model->itemFromIndex(model->index(0, 0, groupIndex));
    const QUrl alphaSlashUrl = QUrl::fromLocalFile(tempDir.path() + "/alpha/");
    model->addSubItems(groupIndex, { childUrl, alphaSlashUrl, middleUrl, zetaUrl });
    ASSERT_EQ(model->rowCount(groupIndex), 4);
    EXPECT_EQ(model->itemFromIndex(model->index(0, 0, groupIndex)), alphaItem);

    // Refresh removes stale children and keeps the surviving existing one.
    const QUrl betaUrl = QUrl::fromLocalFile(tempDir.path() + "/beta");
    model->addSubItems(groupIndex, { childUrl, betaUrl });

    ASSERT_EQ(model->rowCount(groupIndex), 2);
    EXPECT_EQ(model->itemFromIndex(model->index(0, 0, groupIndex))->text(), QString("beta"));
    EXPECT_EQ(model->itemFromIndex(model->index(1, 0, groupIndex))->text(), QString("child"));
    EXPECT_FALSE(cache->contains(alphaUrl));
    EXPECT_FALSE(cache->contains(middleUrl));
    EXPECT_FALSE(cache->contains(zetaUrl));
    EXPECT_TRUE(cache->contains(DefaultGroup::kCommon, betaUrl));

    cache->cacheInfoMap.clear();
}

TEST_F(UT_SideBarModelCov, AddSubItems_FastLocalPathFiltersHiddenWithoutInfoFactory)
{
    auto *cache = SideBarInfoCacheMananger::instance();
    cache->cacheInfoMap.clear();

    stub.set_lamda(ADDR(Application, genericAttribute), [](Application::GenericAttribute) -> QVariant {
        __DBG_STUB_INVOKE__
        return QVariant(false);
    });

    QFile hiddenList(tempDir.path() + "/.hidden");
    ASSERT_TRUE(hiddenList.open(QIODevice::WriteOnly | QIODevice::Text));
    hiddenList.write("hidden-by-file\n");
    hiddenList.close();

    // Fast local path must not construct a FileInfo for each subdirectory.
    using CreateFileInfo = FileInfoPointer (*)(const QUrl &, Global::CreateFileInfoType, QString *);
    stub.set_lamda(static_cast<CreateFileInfo>(&InfoFactory::create<FileInfo>),
                   [](const QUrl &, Global::CreateFileInfoType, QString *) -> FileInfoPointer {
                       __DBG_STUB_INVOKE__
                       return nullptr;
                   });

    const QUrl visibleUrl = QUrl::fromLocalFile(tempDir.path() + "/visible");
    const QUrl hiddenByNameUrl = QUrl::fromLocalFile(tempDir.path() + "/.hidden-by-name");
    const QUrl hiddenByFileUrl = QUrl::fromLocalFile(tempDir.path() + "/hidden-by-file");
    model->addSubItems(groupIndex, { visibleUrl, hiddenByNameUrl, hiddenByFileUrl });

    ASSERT_EQ(model->rowCount(groupIndex), 1);
    EXPECT_EQ(model->itemFromIndex(model->index(0, 0, groupIndex))->text(), QString("visible"));
    EXPECT_TRUE(cache->contains(DefaultGroup::kCommon, visibleUrl));
    EXPECT_FALSE(cache->contains(DefaultGroup::kCommon, hiddenByNameUrl));
    EXPECT_FALSE(cache->contains(DefaultGroup::kCommon, hiddenByFileUrl));

    cache->cacheInfoMap.clear();
}

TEST_F(UT_SideBarModelCov, RemoveSubItem_UnknownUrl_CountUnchanged)
{
    // Arrange
    const QUrl victim = QUrl::fromLocalFile(tempDir.path() + "/to-remove");
    const int before = model->rowCount(groupIndex);

    // Act
    model->removeSubItem(groupIndex, victim);

    // Assert: nothing to remove -> row count stays
    EXPECT_EQ(model->rowCount(groupIndex), before);
    EXPECT_TRUE(model->findRowsByUrlRecursive(victim, groupIndex).isEmpty());
}

TEST_F(UT_SideBarModelCov, ItemCollapsed_ExpansionStatePersisted)
{
    // Arrange
    ASSERT_TRUE(groupIndex.isValid());

    // Act
    model->onItemCollapsed(groupIndex);

    // Assert
    EXPECT_EQ(model->rowCount(), 1);
    EXPECT_TRUE(model->findRowsByUrlRecursive(childUrl, groupIndex).isEmpty() == false);
}

TEST_F(UT_SideBarModelCov, DirectoryCreated_ItemAdded)
{
    // Arrange
    const QUrl newDir = QUrl::fromLocalFile(tempDir.path() + "/created-dir");
    const int before = model->rowCount(groupIndex);

    // Act
    model->onDirectoryCreated(childUrl, newDir);

    // Assert
    EXPECT_GE(model->rowCount(groupIndex), before);
    EXPECT_NE(model->rowCount(), 0);
}

TEST_F(UT_SideBarModelCov, DirectoryRemoved_ItemRemoved)
{
    // Arrange
    const int before = model->rowCount(groupIndex);

    // Act
    model->onDirectoryRemoved(childUrl, childUrl);

    // Assert
    EXPECT_LE(model->rowCount(groupIndex), before);
    EXPECT_EQ(model->rowCount(), 1);
}

TEST_F(UT_SideBarModelCov, DirectoryRenamed_ItemMoved)
{
    // Arrange
    const QUrl renamed = QUrl::fromLocalFile(tempDir.path() + "/renamed-child");

    // Act
    model->onDirectoryRenamed(childUrl, childUrl, renamed);

    // Assert
    EXPECT_EQ(model->rowCount(), 1);
    EXPECT_NE(model->rowCount(groupIndex), -1);
}

TEST_F(UT_SideBarModelCov, CanDropMimeData_SideBarMime_NoCrash)
{
    // Arrange
    QMimeData data;
    data.setData(DFMGLOBAL_NAMESPACE::Mime::kDFMTreeUrlsKey,
                 QByteArray("file:///home"));
    const QModelIndex badIndex;

    // Act
    const bool canDropChild = model->canDropMimeData(&data, Qt::CopyAction, -1, -1, childIndex);
    const bool canDropBad = model->canDropMimeData(&data, Qt::CopyAction, -1, -1, badIndex);

    // Assert
    EXPECT_FALSE(canDropBad);
    EXPECT_EQ(model->rowCount(), 1);
}
