// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ddeshellwindow_p.h"

#if defined(DFM_WITH_DDE_SHELL)

#    include <QDebug>
#    include <QGuiApplication>
#    include <QHash>
#    include <QPointer>
#    include <QWindow>

#    include <QtGui/qevent.h>
#    include <QtGui/qguiapplication_platform.h>
#    include <QtWaylandClient/QWaylandClientExtension>
#    include <private/qwaylanddisplay_p.h>
#    include <private/qwaylandwindow_p.h>

#    include "qwayland-treeland-dde-shell-unstable-v2.h"

#    include <wayland-client.h>

DFMBASE_BEGIN_NAMESPACE
namespace ddeshell {
namespace {

// treeland_dde_shell_surface_v2 enum values. The generated header exposes
// the requests as plain uint32_t, so the constants are spelled out here.
constexpr uint32_t kRoleNormal = 0;   // role.normal
constexpr uint32_t kRoleAlwaysOnTop = 2;   // role.always_on_top (since version 2)
constexpr uint32_t kSkipFlagDockPreview = 0x2;   // skip_flag.dock_preview
constexpr int kRoleVersionAlwaysOnTop = 2;   // surface version that added the role

/*!
 * \brief Binds treeland_dde_shell_manager_v2 (shell surface creation)
 *
 * The compositor registers the global at version 1 or 2. Version 2 is what
 * carries the always-on-top role; Qt caps the bound version at the one the
 * compositor advertises, so binding at 2 stays valid on older compositors and
 * the caller checks the effective version before asking for that role.
 */
class DDEShellManager : public QWaylandClientExtensionTemplate<DDEShellManager>,
                        public QtWayland::treeland_dde_shell_manager_v2
{
    Q_OBJECT
public:
    explicit DDEShellManager()
        : QWaylandClientExtensionTemplate<DDEShellManager>(2)
    {
    }

    /*!
     * \brief Binds the global now instead of on the next event loop turn
     *
     * QWaylandClientExtension posts its initialize() slot through a queued
     * connection, so a freshly created manager is still unbound when
     * showEvent() runs and the shell surface used to be created only after
     * the window had already been mapped. Treeland associates a dde shell
     * surface with a window when the window is created and ignores surfaces
     * created later, so the skip flags never reached the window and the
     * first window of a fresh process kept its dock entry.
     *
     * The registry has been read by the time the application runs, so the
     * global - when exposed - is already cached and initialize() binds
     * synchronously; without the global it stays inactive and the caller
     * keeps waiting for the global to appear, as before.
     */
    void bindNow()
    {
        if (!isInitialized())
            initialize();
    }

    ~DDEShellManager() override
    {
        // Never runs: the instance is process-global and intentionally not
        // deleted, mirroring the other protocol managers in dfm-base.
        if (isInitialized())
            destroy();
    }
};

/*!
 * \brief A shell surface carrying the skip flags and stacking role
 */
class DDEShellSurface : public QObject, public QtWayland::treeland_dde_shell_surface_v2
{
    Q_OBJECT
public:
    DDEShellSurface(::treeland_dde_shell_surface_v2 *object, uint32_t role)
        : QtWayland::treeland_dde_shell_surface_v2(object)
    {
        // Unlike v1, a v2 shell surface defaults to the overlay role, which
        // would stack the window above ordinary toplevels. Send the wanted
        // role right away; it goes out in the same flush as the creation
        // request, so the compositor never renders the transient overlay
        // state.
        set_role(role);
    }

    ~DDEShellSurface() override
    {
        // The protocol requires the shell surface to be destroyed before the
        // wl_surface it belongs to. The controller deletes this object from
        // the window's destroyed() handler, where the platform window is
        // still alive; when the surface was recreated underneath a live
        // window, the compositor destroyed the shell surface together with
        // it and the object was marked detached, so it is dropped silently.
        if (!m_detached)
            destroy();
    }

    void detach() { m_detached = true; }

private:
    bool m_detached { false };
};

/*!
 * \brief Process-wide manager, created on first use and never destroyed
 *
 * Like the transition and activation managers, it binds to the Qt Wayland
 * display and only exists when the Wayland platform plugin is in use. The
 * bind is completed synchronously by bindNow(): the first window of a fresh
 * process calls in from showEvent(), where the deferred initialize() has not
 * run yet and the shell surface would otherwise be created after the window
 * was mapped, which Treeland does not associate with the window anymore.
 */
DDEShellManager *manager()
{
    static DDEShellManager *instance = nullptr;
    if (!instance && qGuiApp && qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>()) {
        instance = new DDEShellManager;
        instance->bindNow();
    }
    return instance;
}

/*! \brief The wl_surface backing \a window, valid on the Wayland platform only */
::wl_surface *windowSurface(QWindow *window)
{
    if (!window || !window->handle())
        return nullptr;
    auto *waylandWindow = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle());
    return waylandWindow ? waylandWindow->surface() : nullptr;
}

/*! \brief The display behind \a window, valid on the Wayland platform only */
QtWaylandClient::QWaylandDisplay *windowDisplay(QWindow *window)
{
    if (!window || !window->handle())
        return nullptr;
    auto *waylandWindow = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle());
    return waylandWindow ? waylandWindow->display() : nullptr;
}

/*! \brief Sends buffered requests to the compositor now, see windowtransition_p */
void flushRequests(QtWaylandClient::QWaylandDisplay *display)
{
    if (display) {
        display->flushRequests();
        return;
    }
    auto *waylandApp = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    if (waylandApp && waylandApp->display())
        wl_display_flush(waylandApp->display());
}

/*!
 * \brief The version the manager bound, capped at the compositor's version
 *
 * The generated protocol class carries its own version() as well, so the
 * extension base - which holds the version Qt has bound with - is named
 * explicitly to keep the lookup unambiguous.
 */
int boundVersion(DDEShellManager *mgr)
{
    return static_cast<QWaylandClientExtension *>(mgr)->version();
}

/*!
 * \brief Applies the shell surface role and skip flags to windows, following
 * the wl_surface as it is recreated across hide/show
 */
class WindowShellController : public QObject
{
    Q_OBJECT
public:
    static WindowShellController *instance()
    {
        static WindowShellController controller;
        return &controller;
    }

    void setSkipDockPreview(QWindow *window, bool skip)
    {
        entryFor(window).skipDockPreview = skip;
        apply(window);
    }

    void setAlwaysOnTop(QWindow *window, bool alwaysOnTop)
    {
        entryFor(window).alwaysOnTop = alwaysOnTop;
        apply(window);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::PlatformSurface) {
            auto *surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
            if (surfaceEvent->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
                if (auto *window = qobject_cast<QWindow *>(watched)) {
                    if (m_entries.contains(window))
                        apply(window);
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    struct Entry
    {
        bool skipDockPreview { false };
        bool alwaysOnTop { false };
        bool cleanupConnected { false };
        bool watchingSurface { false };
        bool loggedPending { false };
        QPointer<QtWaylandClient::QWaylandWindow> watchedSurfaceWindow;
        ::wl_surface *surface { nullptr };
        DDEShellSurface *shellSurface { nullptr };
    };

    Entry &entryFor(QWindow *window)
    {
        Entry &entry = m_entries[window];

        if (!entry.cleanupConnected) {
            entry.cleanupConnected = true;
            // Runs while the platform window is still alive, so the shell
            // surface goes in the order the protocol requires.
            connect(window, &QObject::destroyed, this, [this, window] {
                Entry entry = m_entries.take(window);
                delete entry.shellSurface;
            });

            // Hiding the window destroys its wl_surface, and the compositor
            // destroys the dde shell surface together with it. Drop the stale
            // proxy on wlSurfaceDestroyed so the next wlSurfaceCreated can
            // create a fresh one before the new xdg-toplevel; a reused dialog
            // window (the file chooser is hidden on accept and shown again
            // later) would otherwise come back without its role and flags.
            watchSurfaceLifecycle(window, entry);
        }

        return entry;
    }

    /*!
     * \brief Watches the wl_surface lifetime of the window's platform window
     *
     * \c QWaylandWindow::setVisible(false) destroys the wl_surface, and
     * \c setVisible(true) creates a new one. The compositor drops the dde
     * shell surface along with the old wl_surface and only associates a
     * surface created before the next xdg-toplevel, so the new wl_surface
     * must be watched for and the shell surface recreated when it appears.
     */
    void watchSurfaceLifecycle(QWindow *window, Entry &entry)
    {
        if (!window->handle())
            return;

        auto *waylandWindow = static_cast<QtWaylandClient::QWaylandWindow *>(window->handle());
        if (entry.watchedSurfaceWindow == waylandWindow)
            return;

        entry.watchedSurfaceWindow = waylandWindow;
        connect(waylandWindow, &QtWaylandClient::QWaylandWindow::wlSurfaceDestroyed,
                this, [this, window] { dropShellSurface(window); });
        connect(waylandWindow, &QtWaylandClient::QWaylandWindow::wlSurfaceCreated,
                this, [this, window] {
                    if (m_entries.contains(window))
                        apply(window);
                });
    }

    /*!
     * \brief Drops the shell surface of a window whose wl_surface is gone
     *
     * The wl_surface is destroyed before a hidden window is shown again, and
     * the compositor removes the dde shell surface together with it. The
     * proxy is detached so no request goes to an object the compositor is
     * destroying; the next apply() sees no shell surface and creates a new
     * one on the recreated wl_surface.
     */
    void dropShellSurface(QWindow *window)
    {
        const auto it = m_entries.find(window);
        if (it == m_entries.end() || !it->shellSurface)
            return;

        it->shellSurface->detach();
        delete it->shellSurface;
        it->shellSurface = nullptr;
        it->surface = nullptr;
    }

    void apply(QWindow *window)
    {
        const auto it = m_entries.find(window);
        if (it == m_entries.end())
            return;
        Entry &entry = *it;

        watchSurfaceLifecycle(window, entry);

        DDEShellManager *mgr = manager();
        if (!mgr)
            return;   // no Wayland platform; the window keeps its defaults

        // The manager is created lazily and may still need one event loop
        // turn to bind its global; retry all pending windows once it arrives.
        connect(mgr, &DDEShellManager::activeChanged, this, &WindowShellController::retryAll, Qt::UniqueConnection);

        if (!mgr->isInitialized()) {
            if (!entry.loggedPending) {
                entry.loggedPending = true;
                qCDebug(logDFMBase) << "dde shell manager not bound yet, shell surface request pending for" << window;
            }
            return;
        }

        ::wl_surface *surface = windowSurface(window);
        if (!surface) {
            // No platform surface yet (window never shown or being recreated);
            // watch for its creation.
            if (!entry.watchingSurface) {
                entry.watchingSurface = true;
                window->installEventFilter(this);
            }
            return;
        }

        if (entry.surface && entry.surface != surface) {
            // The wl_surface was recreated underneath the live window; the
            // compositor destroyed the shell surface together with it.
            if (entry.shellSurface) {
                entry.shellSurface->detach();
                delete entry.shellSurface;
                entry.shellSurface = nullptr;
            }
        }
        entry.surface = surface;

        // The always-on-top role was added in version 2; asking a version 1
        // surface for it would be a protocol error, so the window keeps the
        // normal layer in that case.
        const bool supportsAlwaysOnTop = boundVersion(mgr) >= kRoleVersionAlwaysOnTop;
        const uint32_t wantedRole = entry.alwaysOnTop && supportsAlwaysOnTop
                ? kRoleAlwaysOnTop
                : kRoleNormal;

        if (!entry.shellSurface) {
            entry.shellSurface = new DDEShellSurface(mgr->get_shell_surface(surface), wantedRole);
            qCInfo(logDFMBase) << "Created dde shell surface for window:" << window
                               << "role:" << wantedRole
                               << "skip-dock-preview:" << entry.skipDockPreview;
            if (entry.alwaysOnTop && !supportsAlwaysOnTop)
                qCInfo(logDFMBase) << "dde shell protocol version" << boundVersion(mgr)
                                   << "cannot express always-on-top for" << window;
        }
        // set_skip_flags replaces the whole bitfield; this surface only ever
        // carries the dock-preview bit.
        entry.shellSurface->set_skip_flags(entry.skipDockPreview ? kSkipFlagDockPreview : 0);
        if (supportsAlwaysOnTop)
            entry.shellSurface->set_role(wantedRole);
        flushRequests(windowDisplay(window));
    }

    void retryAll()
    {
        if (!manager() || !manager()->isInitialized())
            return;
        const auto windows = m_entries.keys();
        for (QWindow *window : windows)
            apply(window);
    }

    QHash<QWindow *, Entry> m_entries;
};

}   // namespace

bool setSkipDockPreview(QWindow *window, bool skip)
{
    if (!window)
        return false;
    if (!manager())
        return false;   // no Wayland platform: nothing to hide with

    WindowShellController::instance()->setSkipDockPreview(window, skip);
    return true;
}

bool setAlwaysOnTop(QWindow *window, bool alwaysOnTop)
{
    if (!window)
        return false;
    if (!manager())
        return false;   // no Wayland platform: nothing to lift the window with

    WindowShellController::instance()->setAlwaysOnTop(window, alwaysOnTop);
    return true;
}

}   // namespace ddeshell
DFMBASE_END_NAMESPACE

#    include "ddeshellwindow_p.moc"

#else

DFMBASE_BEGIN_NAMESPACE
namespace ddeshell {

// Minimal definitions so callers can link without the Wayland code (which
// lives in the branch above).
bool setSkipDockPreview(QWindow *, bool)
{
    return false;
}

bool setAlwaysOnTop(QWindow *, bool)
{
    return false;
}

}   // namespace ddeshell
DFMBASE_END_NAMESPACE

#endif   // DFM_WITH_DDE_SHELL
