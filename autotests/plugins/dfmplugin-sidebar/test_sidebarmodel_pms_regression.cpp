// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// PMS sev-2 regression tests for SideBarModel::updateRow expandable sync.
// PMS:384677 — updateRow() updated icon, text, url, flags, group, and
// editable but omitted setExpandable, so after USB hot-plug the sidebar
// item's expand button was not shown until restart.  The fix adds
// subItem->setExpandable(newInfo.isExpandable) after setFlags.

#include <gtest/gtest.h>

#include "stubext.h"
#include "treemodels/sidebarmodel.h"
#include "treeviews/sidebaritem.h"
#include "dfmplugin_sidebar_global.h"

#include <dfm-base/utils/universalutils.h>
#include <dfm-framework/event/event.h>

#include <QUrl>
#include <QIcon>

using namespace dfmplugin_sidebar;
DFMBASE_USE_NAMESPACE
DPF_USE_NAMESPACE

class SideBarModelPmsRegressionTest : public testing::Test
{
protected:
    void SetUp() override
    {
        model = new SideBarModel();
        ASSERT_NE(model, nullptr);

        separator = new SideBarItemSeparator(DefaultGroup::kDevice);
        model->appendRow(separator);

        itemUrl = QUrl::fromLocalFile("/media/usb/test");
        item = new SideBarItem(itemUrl);
        item->setGroup(DefaultGroup::kDevice);
        separator->appendRow(item);
    }

    void TearDown() override
    {
        delete model;
        model = nullptr;
        stub.clear();
    }

    SideBarModel *model { nullptr };
    SideBarItemSeparator *separator { nullptr };
    SideBarItem *item { nullptr };
    QUrl itemUrl;
    stub_ext::StubExt stub;
};

// PMS:384677 — updateRow must sync the expandable property.  After calling
// updateRow with isExpandable=true, the item's isExpandable() must return true.
TEST_F(SideBarModelPmsRegressionTest, BUG384677_UpdateRow_SyncsExpandableTrue)
{
    // Arrange
    EXPECT_FALSE(item->isExpandable());

    ItemInfo newInfo;
    newInfo.url = itemUrl;
    newInfo.displayName = "USB Drive";
    newInfo.icon = QIcon::fromTheme("drive-removable-media");
    newInfo.flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    newInfo.group = DefaultGroup::kDevice;
    newInfo.isEditable = false;
    newInfo.isExpandable = true;

    // Stub urlEquals to match our item
    stub.set_lamda(&UniversalUtils::urlEquals, [](const QUrl &, const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    // Act
    model->updateRow(itemUrl, newInfo);

    // Assert: expandable must be synced to true
    EXPECT_TRUE(item->isExpandable());
}

// PMS:384677 — updateRow with isExpandable=false must also sync.
TEST_F(SideBarModelPmsRegressionTest, BUG384677_UpdateRow_SyncsExpandableFalse)
{
    // Arrange: first set expandable to true
    item->setExpandable(true);
    ASSERT_TRUE(item->isExpandable());

    ItemInfo newInfo;
    newInfo.url = itemUrl;
    newInfo.displayName = "USB Drive";
    newInfo.icon = QIcon::fromTheme("drive-removable-media");
    newInfo.flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    newInfo.group = DefaultGroup::kDevice;
    newInfo.isEditable = false;
    newInfo.isExpandable = false;

    stub.set_lamda(&UniversalUtils::urlEquals, [](const QUrl &, const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    // Act
    model->updateRow(itemUrl, newInfo);

    // Assert: expandable must be synced to false
    EXPECT_FALSE(item->isExpandable());
}

// PMS:384677 — updateRow must sync ALL properties including expandable.
// Verify that other properties are still updated alongside expandable.
TEST_F(SideBarModelPmsRegressionTest, BUG384677_UpdateRow_AllPropertiesSynced)
{
    // Arrange
    ItemInfo newInfo;
    newInfo.url = QUrl::fromLocalFile("/media/usb/updated");
    newInfo.displayName = "Updated USB";
    newInfo.icon = QIcon::fromTheme("drive-removable-media");
    newInfo.flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    newInfo.group = DefaultGroup::kDevice;
    newInfo.isEditable = true;
    newInfo.isExpandable = true;

    stub.set_lamda(&UniversalUtils::urlEquals, [](const QUrl &, const QUrl &) -> bool {
        __DBG_STUB_INVOKE__
        return true;
    });

    // Act
    model->updateRow(itemUrl, newInfo);

    // Assert: all properties including expandable must be synced
    EXPECT_EQ(item->text().toStdString(), "Updated USB");
    EXPECT_TRUE(item->isExpandable());
    EXPECT_TRUE(item->flags() & Qt::ItemIsEditable);
}

// PMS:384677 — updateRow with invalid URL must return early without
// modifying any item (including expandable).
TEST_F(SideBarModelPmsRegressionTest, BUG384677_UpdateRow_InvalidUrl_NoChange)
{
    // Arrange
    item->setExpandable(true);
    ASSERT_TRUE(item->isExpandable());

    ItemInfo newInfo;
    newInfo.isExpandable = false;

    QUrl invalidUrl;

    // Act
    model->updateRow(invalidUrl, newInfo);

    // Assert: nothing changed (expandable stays true)
    EXPECT_TRUE(item->isExpandable());
}
