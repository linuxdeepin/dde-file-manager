// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "stubext.h"
#include "utils/partitionitemresolver.h"
#include "treeviews/sidebaritem.h"
#include "dfmplugin_sidebar_global.h"

#include <dfm-base/base/schemefactory.h>
#include <dfm-base/utils/fileutils.h>

#include <gtest/gtest.h>

#include <QFile>
#include <QIcon>
#include <QTemporaryDir>
#include <QUrl>

using namespace dfmplugin_sidebar;
DFMBASE_USE_NAMESPACE

class UT_PartitionSubItemResolver : public testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(tempDir.isValid());
        stub.set_lamda(&FileUtils::isDefaultHiddenFile, [](const QUrl &) -> bool {
            __DBG_STUB_INVOKE__
            return false;
        });
    }

    void TearDown() override
    {
        stub.clear();
    }

    QUrl localUrl(const QString &name) const
    {
        return QUrl::fromLocalFile(tempDir.path() + "/" + name);
    }

protected:
    QTemporaryDir tempDir;
    stub_ext::StubExt stub;
};

TEST_F(UT_PartitionSubItemResolver, FastLocalPath_CreatesItemWithoutInfoFactory)
{
    using CreateFileInfo = FileInfoPointer (*)(const QUrl &, Global::CreateFileInfoType, QString *);
    stub.set_lamda(static_cast<CreateFileInfo>(&InfoFactory::create<FileInfo>),
                   [](const QUrl &, Global::CreateFileInfoType, QString *) -> FileInfoPointer {
                       __DBG_STUB_INVOKE__
                       return nullptr;
                   });

    PartitionSubItemResolver resolver(DefaultGroup::kDevice, false, QIcon());
    const QUrl url = localUrl("visible");
    ItemInfo info;
    SideBarItem *item = resolver.createSubItem(url, &info);

    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->text(), QString("visible"));
    EXPECT_EQ(item->group(), DefaultGroup::kDevice);
    EXPECT_EQ(item->url(), url);
    EXPECT_TRUE(item->isExpandable());
    EXPECT_EQ(info.url, url);
    EXPECT_EQ(info.group, DefaultGroup::kDevice);
    EXPECT_EQ(info.finalUrl, url);
    EXPECT_EQ(info.displayName, QString("visible"));

    delete item;
}

TEST_F(UT_PartitionSubItemResolver, FastLocalPath_FiltersHiddenByNameAndHideFile)
{
    QFile hiddenList(tempDir.path() + "/.hidden");
    ASSERT_TRUE(hiddenList.open(QIODevice::WriteOnly | QIODevice::Text));
    hiddenList.write("hidden-by-file\n");
    hiddenList.close();

    PartitionSubItemResolver resolver(DefaultGroup::kDevice, false, QIcon());

    EXPECT_EQ(resolver.createSubItem(localUrl(".hidden-by-name")), nullptr);
    EXPECT_EQ(resolver.createSubItem(localUrl("hidden-by-file")), nullptr);

    SideBarItem *visible = resolver.createSubItem(localUrl("visible"));
    ASSERT_NE(visible, nullptr);
    EXPECT_EQ(visible->text(), QString("visible"));
    delete visible;
}

TEST_F(UT_PartitionSubItemResolver, ShowHidden_AllowsDotName)
{
    PartitionSubItemResolver resolver(DefaultGroup::kDevice, true, QIcon());
    SideBarItem *item = resolver.createSubItem(localUrl(".hidden-by-name"));

    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->text(), QString(".hidden-by-name"));
    delete item;
}

TEST_F(UT_PartitionSubItemResolver, DefaultHiddenDirectory_FilterOnlyWhenHiddenDemandOff)
{
    const QUrl url = localUrl("lost+found");
    stub.set_lamda(&FileUtils::isDefaultHiddenFile, [url](const QUrl &candidate) -> bool {
        __DBG_STUB_INVOKE__
        return candidate == url;
    });

    PartitionSubItemResolver hiddenResolver(DefaultGroup::kDevice, false, QIcon());
    EXPECT_EQ(hiddenResolver.createSubItem(url), nullptr);

    PartitionSubItemResolver showHiddenResolver(DefaultGroup::kDevice, true, QIcon());
    SideBarItem *item = showHiddenResolver.createSubItem(url);
    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->text(), QString("lost+found"));
    delete item;
}

TEST_F(UT_PartitionSubItemResolver, NonLocalUrl_UsesInfoFactoryFallback)
{
    using CreateFileInfo = FileInfoPointer (*)(const QUrl &, Global::CreateFileInfoType, QString *);
    stub.set_lamda(static_cast<CreateFileInfo>(&InfoFactory::create<FileInfo>),
                   [](const QUrl &url, Global::CreateFileInfoType, QString *) -> FileInfoPointer {
                       __DBG_STUB_INVOKE__
                       return FileInfoPointer(new FileInfo(url));
                   });
    stub.set_lamda(VADDR(FileInfo, displayOf), [](FileInfo *, const DisPlayInfoType type) -> QString {
        __DBG_STUB_INVOKE__
        return type == DisPlayInfoType::kFileDisplayName ? QString("remote-display") : QString();
    });

    const QUrl url("smb://server/share/dir");
    PartitionSubItemResolver resolver(DefaultGroup::kDevice, false, QIcon());
    ItemInfo info;
    SideBarItem *item = resolver.createSubItem(url, &info);

    ASSERT_NE(item, nullptr);
    EXPECT_EQ(item->text(), QString("remote-display"));
    EXPECT_EQ(item->url(), url);
    EXPECT_EQ(info.group, DefaultGroup::kDevice);
    delete item;
}

TEST_F(UT_PartitionSubItemResolver, FallbackInfoFactoryFailure_ReturnsNull)
{
    stub.set_lamda(static_cast<FileInfoPointer (*)(const QUrl &, Global::CreateFileInfoType, QString *)>(&InfoFactory::create<FileInfo>),
                   [](const QUrl &, Global::CreateFileInfoType, QString *) -> FileInfoPointer {
                       __DBG_STUB_INVOKE__
                       return nullptr;
                   });

    PartitionSubItemResolver resolver(DefaultGroup::kDevice, false, QIcon());
    EXPECT_EQ(resolver.createSubItem(QUrl("smb://server/share/missing")), nullptr);
}
