// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// PMS sev-2 regression tests for RenameBar::setVisible signal-connection fix.
// PMS:384683 — old code cast parentWidget() to WorkspaceWidget* which always
// returned nullptr when the real parent was WorkspacePage, so the
// selectUrlChanged signal-slot connection was never established and clearing
// the file selection failed to hide the rename bar.  The fix reuses findPage()
// (which walks the parent hierarchy) to obtain WorkspacePage, then
// currentViewPtr() to obtain FileView for the connection.

#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include "stubext.h"

#include "views/renamebar.h"
#include "views/private/renamebar_p.h"
#include "views/workspacepage.h"
#include "views/fileview.h"
#include "utils/workspacehelper.h"

#include <dfm-base/base/application/application.h>

#include <QSignalSpy>
#include <QUrl>
#include <QList>

using namespace dfmplugin_workspace;
DFMBASE_USE_NAMESPACE

class RenameBarPmsRegressionTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        stub.set_lamda(&dfmbase::Application::appAttribute, []() {
            return QVariant(false);
        });
        stub.set_lamda(&WorkspaceHelper::instance, []() {
            static WorkspaceHelper helper;
            return &helper;
        });
    }

    void TearDown() override
    {
        stub.clear();
    }

    stub_ext::StubExt stub;
};

// PMS:384683 — RenameBar parented under WorkspacePage (not WorkspaceWidget):
// setVisible(true) must find the page via findPage() and establish the
// selectUrlChanged → onSelectUrlChanged connection.  The old code's
// qobject_cast<WorkspaceWidget*>(parentWidget()) returned nullptr here.
TEST_F(RenameBarPmsRegressionTest, BUG384683_SetVisible_ConnectsSignalViaFindPage)
{
    // Arrange: WorkspacePage is the actual parent type (the bug scenario)
    WorkspacePage page;
    RenameBar bar(&page);

    // Create a FileView and stub currentViewPtr to return it
    FileView *view = new FileView(QUrl::fromLocalFile("/tmp/ut_rename"));
    stub.set_lamda(ADDR(WorkspacePage, currentViewPtr),
                   [view](WorkspacePage *self) {
                       return static_cast<WorkspacePage::ViewPtr>(view);
                   });

    // Access private d-pointer to inspect connectInitOnce
    auto *d = bar.d.data();
    ASSERT_NE(d, nullptr);
    EXPECT_FALSE(d->connectInitOnce);

    // Act: setVisible(true) should call findPage() → currentViewPtr() → connect
    bar.setVisible(true);

    // Assert: connectInitOnce must be true (connection established)
    EXPECT_TRUE(d->connectInitOnce);

    // Calling setVisible again must not re-attempt the connection
    bar.setVisible(false);
    bar.setVisible(true);
    EXPECT_TRUE(d->connectInitOnce);

    // Cleanup
    delete view;
}

// PMS:384683 — When RenameBar is NOT under any WorkspacePage, setVisible(true)
// must not crash and connectInitOnce must remain false (graceful failure).
TEST_F(RenameBarPmsRegressionTest, BUG384683_SetVisible_NoPage_ConnectInitOnceStaysFalse)
{
    // Arrange: plain QWidget parent — no WorkspacePage in hierarchy
    QWidget plainParent;
    RenameBar bar(&plainParent);

    auto *d = bar.d.data();
    ASSERT_NE(d, nullptr);
    EXPECT_FALSE(d->connectInitOnce);

    // Act
    bar.setVisible(true);

    // Assert: no page found, connectInitOnce must stay false
    EXPECT_FALSE(d->connectInitOnce);
}

// PMS:384683 — RenameBar parented through an intermediate widget under
// WorkspacePage (simulates real layout where RenameBar is not a direct child).
// findPage() must walk the parent chain to find WorkspacePage.
TEST_F(RenameBarPmsRegressionTest, BUG384683_SetVisible_DeepParent_FindsPage)
{
    // Arrange: WorkspacePage → intermediate → RenameBar
    WorkspacePage page;
    QWidget intermediate(&page);
    RenameBar bar(&intermediate);

    FileView *view = new FileView(QUrl::fromLocalFile("/tmp/ut_rename_deep"));
    stub.set_lamda(ADDR(WorkspacePage, currentViewPtr),
                   [view](WorkspacePage *self) {
                       return static_cast<WorkspacePage::ViewPtr>(view);
                   });

    auto *d = bar.d.data();
    ASSERT_NE(d, nullptr);

    // Act
    bar.setVisible(true);

    // Assert: findPage walked up through intermediate to find WorkspacePage
    EXPECT_TRUE(d->connectInitOnce);

    delete view;
}

// PMS:384683 — After connection, clearing the selection (empty URL list) must
// emit clickCancelButton so the rename bar is hidden.
TEST_F(RenameBarPmsRegressionTest, BUG384683_EmptySelection_EmitsCancelButton)
{
    // Arrange
    WorkspacePage page;
    page.show();
    RenameBar bar(&page);

    FileView *view = new FileView(QUrl::fromLocalFile("/tmp/ut_rename_signal"));
    stub.set_lamda(ADDR(WorkspacePage, currentViewPtr),
                   [view](WorkspacePage *self) {
                       return static_cast<WorkspacePage::ViewPtr>(view);
                   });

    bar.setVisible(true);
    QApplication::processEvents();
    QSignalSpy spy(&bar, &RenameBar::clickCancelButton);

    // Act: emit selectUrlChanged with empty list (selection cleared)
    emit view->selectUrlChanged({});
    QApplication::processEvents();

    // Assert: clickCancelButton must be emitted (rename bar should hide)
    EXPECT_EQ(spy.count(), 1);

    page.hide();
    delete view;
}
