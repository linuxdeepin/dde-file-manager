// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_fileoperatorhelper_paste_remote.cpp
 * @brief PMS:386181 regression tests for pasteTraditionalFiles remote-action
 *        early-return fix (commit 11d30c55).
 *
 * The fix restricts the empty-sourceUrls early return to non-remote actions
 * so that kRemoteAction and kRemoteCopiedAction proceed even when
 * clipboardFileUrlList() is empty.
 *
 * Access to the private method pasteTraditionalFiles is enabled by the
 * -fno-access-control flag applied to all test executables via
 * dfm_create_test_executable in DFMTestUtils.cmake.
 */

#include <gtest/gtest.h>
#include <stubext.h>

#include "dfmplugin_workspace_global.h"
#include <dfm-base/dfm_global_defines.h>
#include <dfm-base/dfm_event_defines.h>
#include <dfm-base/interfaces/abstractjobhandler.h>
#include <dfm-base/utils/clipboard.h>
#include <dfm-base/base/application/application.h>
#include <dfm-base/base/application/settings.h>
#include <dfm-base/base/urlroute.h>
#include <dfm-base/base/schemefactory.h>
#include <dfm-base/file/local/syncfileinfo.h>
#include <dfm-base/file/local/localfilewatcher.h>
#include <dfm-base/file/local/localdiriterator.h>

#include <dfm-framework/event/event.h>

#include <QObject>
#include <QUrl>
#include <QList>
#include <QTemporaryDir>
#include <QVariant>
#include <QWidget>
#include <QClipboard>
#include <QMimeData>
#include <QApplication>

#include "utils/fileoperatorhelper.h"
#include "utils/workspacehelper.h"
#include "views/fileview.h"

DFMBASE_USE_NAMESPACE
DFMGLOBAL_USE_NAMESPACE
using namespace dfmplugin_workspace;

class UT_PasteRemote : public ::testing::Test
{
protected:
    static void registerSchemes()
    {
        static bool registered = false;
        if (registered)
            return;
        registered = true;
        UrlRoute::regScheme(Global::Scheme::kFile, "/");
        InfoFactory::regClass<SyncFileInfo>(Global::Scheme::kFile);
        WatcherFactory::regClass<LocalFileWatcher>(Global::Scheme::kFile);
        DirIteratorFactory::regClass<LocalDirIterator>(Global::Scheme::kFile);
    }

    void SetUp() override
    {
        registerSchemes();

        stub.set_lamda(&WorkspaceHelper::instance, []() {
            static WorkspaceHelper helper;
            return &helper;
        });
        stub.set_lamda(&WorkspaceHelper::windowId, [](WorkspaceHelper *, const QWidget *) {
            return quint64(12345);
        });
        stub.set_lamda(&dfmbase::ClipBoard::instance, []() {
            static dfmbase::ClipBoard clipboard;
            return &clipboard;
        });
        stub.set_lamda(&DFMBASE_NAMESPACE::Application::genericObtuselySetting, []() {
            static DFMBASE_NAMESPACE::Settings settings("ut-paste-remote",
                                                         DFMBASE_NAMESPACE::Settings::kGenericConfig);
            return &settings;
        });

        tempDir = std::make_unique<QTemporaryDir>();
        ASSERT_TRUE(tempDir->isValid());
        view = new FileView(QUrl::fromLocalFile(tempDir->path()));
    }

    void TearDown() override
    {
        delete view;
        stub.clear();
        tempDir.reset();
        qApp->clipboard()->clear();
    }

    void setClipboardAction(dfmbase::ClipBoard::ClipboardAction action)
    {
        stub.set_lamda(&dfmbase::ClipBoard::clipboardAction,
                       [action]() {
                           return action;
                       });
    }

    void setClipboardUrls(const QList<QUrl> &urls)
    {
        stub.set_lamda(&dfmbase::ClipBoard::clipboardFileUrlList,
                       [urls]() {
                           return urls;
                       });
    }

    std::unique_ptr<QTemporaryDir> tempDir;
    FileView *view = nullptr;
    stub_ext::StubExt stub;
};

// PMS:386181 — kRemoteAction with empty sourceUrls must NOT early-return.
// Before fix: returned false (sourceUrls.isEmpty() caused early return).
// After fix: proceeds to the remote-copy publish branch and returns true.
TEST_F(UT_PasteRemote, RemoteAction_EmptyUrls_ReturnsTrue_NotEarlyReturn)
{
    setClipboardAction(dfmbase::ClipBoard::ClipboardAction::kRemoteAction);
    setClipboardUrls({});

    bool result = false;
    EXPECT_NO_FATAL_FAILURE({
        result = FileOperatorHelper::instance()->pasteTraditionalFiles(view);
    });

    EXPECT_TRUE(result);
}

// PMS:386181 — kRemoteCopiedAction with empty sourceUrls must NOT early-return.
// Before fix: returned false (sourceUrls.isEmpty() caused early return).
// After fix: proceeds to setCurUrlToClipboardForRemote and returns true.
TEST_F(UT_PasteRemote, RemoteCopiedAction_EmptyUrls_ReturnsTrue_NotEarlyReturn)
{
    setClipboardAction(dfmbase::ClipBoard::ClipboardAction::kRemoteCopiedAction);
    setClipboardUrls({});

    // Stub setCurUrlToClipboardForRemote to capture the call without
    // touching the real clipboard (offscreen platform may not retain data).
    bool remoteAssistCalled = false;
    QUrl capturedUrl;
    stub.set_lamda(&dfmbase::ClipBoard::setCurUrlToClipboardForRemote,
                   [&remoteAssistCalled, &capturedUrl](const QUrl &url) {
                       remoteAssistCalled = true;
                       capturedUrl = url;
                   });

    bool result = false;
    EXPECT_NO_FATAL_FAILURE({
        result = FileOperatorHelper::instance()->pasteTraditionalFiles(view);
    });

    EXPECT_TRUE(result);
    EXPECT_TRUE(remoteAssistCalled);
    EXPECT_EQ(capturedUrl, view->rootUrl());
}

// Regression: kUnknownAction must still early-return false regardless of
// sourceUrls content.
TEST_F(UT_PasteRemote, UnknownAction_ReturnsFalse_EarlyReturn)
{
    setClipboardAction(dfmbase::ClipBoard::ClipboardAction::kUnknownAction);
    setClipboardUrls({ QUrl::fromLocalFile("/tmp/test_unknown.txt") });

    bool result = true;
    EXPECT_NO_FATAL_FAILURE({
        result = FileOperatorHelper::instance()->pasteTraditionalFiles(view);
    });

    EXPECT_FALSE(result);
}

// Regression: kCopyAction with empty sourceUrls must still early-return false.
// The fix only relaxes the early return for remote actions, not local copy.
TEST_F(UT_PasteRemote, CopyAction_EmptyUrls_ReturnsFalse_EarlyReturn)
{
    setClipboardAction(dfmbase::ClipBoard::ClipboardAction::kCopyAction);
    setClipboardUrls({});

    bool result = true;
    EXPECT_NO_FATAL_FAILURE({
        result = FileOperatorHelper::instance()->pasteTraditionalFiles(view);
    });

    EXPECT_FALSE(result);
}

// Regression: kCutAction with empty sourceUrls must still early-return false.
// The fix only relaxes the early return for remote actions, not local cut.
TEST_F(UT_PasteRemote, CutAction_EmptyUrls_ReturnsFalse_EarlyReturn)
{
    setClipboardAction(dfmbase::ClipBoard::ClipboardAction::kCutAction);
    setClipboardUrls({});

    bool result = true;
    EXPECT_NO_FATAL_FAILURE({
        result = FileOperatorHelper::instance()->pasteTraditionalFiles(view);
    });

    EXPECT_FALSE(result);
}
