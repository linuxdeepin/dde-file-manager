// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
// Real-events test: run SideBar::initialize() with REAL
// SideBarEventReceiver::bindEvents() (NOT stubbed) so production connect
// templates (EventChannelManager::connect<M>) execute.
#include <gtest/gtest.h>
#include "stubext.h"
#include "dfm_hookreg.h"
#include "sidebar.h"
#include "events/sidebareventreceiver.h"
#include <dfm-framework/dpf.h>

DPF_USE_NAMESPACE
using namespace dfmplugin_sidebar;

class SideBarRealEventsTest : public testing::Test
{
protected:
    void SetUp() override
    {
        dfmtest_hooks::registerAllHookEvents();
        // Deliberately no stub for QThread::start: initialize() creates the DTK
        // DConfig objects, i.e. the first D-Bus use of the process on a CI node,
        // and QtDBus starts its connection-manager thread on first use, blocking
        // until that thread runs. With start() stubbed out the wait never ends.
        // (On a desktop an input-method plugin usually connects to the bus while
        // QApplication starts up, which hides the deadlock.)
        plugin = new SideBar();
    }
    void TearDown() override { stub.clear(); delete plugin; }
    stub_ext::StubExt stub;
    SideBar *plugin { nullptr };
};

TEST_F(SideBarRealEventsTest, Initialize_RunsRealBindEvents_NoCrash)
{
    EXPECT_NO_FATAL_FAILURE(plugin->initialize());
}
