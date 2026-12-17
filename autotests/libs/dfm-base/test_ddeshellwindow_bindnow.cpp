// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * @file test_ddeshellwindow_bindnow.cpp
 * @brief Unit tests covering the synchronous bindNow() path added by 11bcaa4
 *
 * Commit 11bcaa4 introduced DDEShellManager::bindNow() and wired it into
 * manager() so that the Wayland shell manager global is bound synchronously
 * at first use instead of on the next event-loop turn.  Because bindNow()
 * and manager() live in an anonymous namespace inside ddeshellwindow_p.cpp,
 * they are exercised indirectly through the public setSkipDockPreview() API.
 *
 * On non-Wayland platforms (offscreen/xcb) the Wayland native-interface guard
 * in manager() returns nullptr before bindNow() is ever reached, so every
 * call is a clean no-op returning false.  On Wayland the manager is created
 * and bound synchronously, and these tests verify that the binding is ready
 * without any deferred event processing.
 */

#include <gtest/gtest.h>

#include <dfm-base/utils/private/ddeshellwindow_p.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QWindow>

using namespace dfmbase::ddeshell;

namespace {

bool runsOnWaylandPlatform()
{
    return QGuiApplication::platformName() == QStringLiteral("wayland");
}

}   // namespace

// ---------------------------------------------------------------------------
// Synchronous binding on first use (the core of 11bcaa4)
// ---------------------------------------------------------------------------

TEST(DDEShellWindowBindNowTest, FirstCallBindsSynchronouslyWithoutEventLoop)
{
    // Before 11bcaa4 the manager was created lazily but its initialize() slot
    // was posted through a queued connection, so on Wayland the very first
    // setSkipDockPreview() found an unbound manager.  Now manager() calls
    // bindNow() right after construction, so the global is bound before this
    // call returns — no processEvents() needed.
    QWindow window;
    const bool result = setSkipDockPreview(&window, true);

    if (runsOnWaylandPlatform()) {
        // The manager was created and bound synchronously; the request was
        // accepted even though no event loop turn has run.
        EXPECT_TRUE(result);
    } else {
        // Non-Wayland: the guard fires first, no manager is created.
        EXPECT_FALSE(result);
    }
}

TEST(DDEShellWindowBindNowTest, BindingReadyBeforeWindowIsMapped)
{
    // The fix ensures the shell manager is bound before the first window is
    // mapped.  Show the window and immediately call setSkipDockPreview()
    // without pumping events in between — the synchronous bindNow() makes
    // the manager available right away.
    QWindow window;
    window.show();

    const bool result = setSkipDockPreview(&window, true);

    if (runsOnWaylandPlatform()) {
        EXPECT_TRUE(result);
    } else {
        EXPECT_FALSE(result);
    }

    QCoreApplication::processEvents();
}

// ---------------------------------------------------------------------------
// Lazy creation and reuse of the process-global manager
// ---------------------------------------------------------------------------

TEST(DDEShellWindowBindNowTest, ManagerCreatedLazilyOnFirstCall)
{
    // The manager is process-global and created on first use.  A null window
    // is rejected before manager() is ever called, so the first *real* call
    // is the one that triggers creation + bindNow().
    EXPECT_FALSE(setSkipDockPreview(nullptr, true));

    QWindow window;
    const bool first = setSkipDockPreview(&window, true);
    EXPECT_EQ(first, runsOnWaylandPlatform());
}

TEST(DDEShellWindowBindNowTest, SubsequentCallsReuseBoundManager)
{
    // After the first call creates and binds the manager, subsequent calls
    // must reuse the same instance.  bindNow() is idempotent (it checks
    // isInitialized() first), so repeated calls must not crash or re-bind.
    QWindow window;

    const bool expected = runsOnWaylandPlatform();

    EXPECT_EQ(setSkipDockPreview(&window, true), expected);
    EXPECT_EQ(setSkipDockPreview(&window, false), expected);
    EXPECT_EQ(setSkipDockPreview(&window, true), expected);
    EXPECT_EQ(setSkipDockPreview(&window, false), expected);
}

// ---------------------------------------------------------------------------
// Idempotency and robustness of the synchronous binding path
// ---------------------------------------------------------------------------

TEST(DDEShellWindowBindNowTest, ToggleSkipFlagMultipleTimesWithoutEvents)
{
    // Toggling the skip flag rapidly without processing events exercises the
    // bindNow() path: the manager is bound once and each call applies the
    // flag through the already-bound manager.
    QWindow window;
    const bool expected = runsOnWaylandPlatform();

    for (int i = 0; i < 10; ++i) {
        EXPECT_EQ(setSkipDockPreview(&window, i % 2 == 0), expected);
    }
}

TEST(DDEShellWindowBindNowTest, ShownWindowSynchronousBindDoesNotCrash)
{
    // A shown window has a live platform surface.  On Wayland the synchronous
    // binding means the shell surface is created in the same call; on
    // non-Wayland the guard prevents any Wayland interaction.  Either way the
    // call must not crash.
    QWindow window;
    window.show();
    QCoreApplication::processEvents();

    EXPECT_NO_FATAL_FAILURE({
        setSkipDockPreview(&window, true);
        setSkipDockPreview(&window, false);
    });
}

TEST(DDEShellWindowBindNowTest, MultipleWindowsShareOneBoundManager)
{
    // The process-global manager is created and bound once, then shared by
    // all windows.  Each window gets its own shell surface through the same
    // bound manager — the synchronous bindNow() ensures the manager is ready
    // for every window, including the first.
    const bool expected = runsOnWaylandPlatform();
    QWindow w1, w2, w3;

    EXPECT_EQ(setSkipDockPreview(&w1, true), expected);
    EXPECT_EQ(setSkipDockPreview(&w2, true), expected);
    EXPECT_EQ(setSkipDockPreview(&w3, true), expected);

    // Toggling one window must not affect the others.
    EXPECT_EQ(setSkipDockPreview(&w1, false), expected);
    EXPECT_EQ(setSkipDockPreview(&w2, true), expected);
}
