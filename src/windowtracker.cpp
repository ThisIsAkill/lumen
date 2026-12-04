#include "windowtracker.h"

#include "qwayland-plasma-window-management.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QWaylandClientExtensionTemplate>

#include <memory>
#include <vector>

namespace
{

class Tracker;

// A window as Plasma's window-management protocol reports it: whether it is
// active, its title and where its menu is.
class PlasmaWindow : public QtWayland::org_kde_plasma_window
{
public:
    PlasmaWindow(struct ::org_kde_plasma_window *window, Tracker *tracker)
        : QtWayland::org_kde_plasma_window(window)
        , m_tracker(tracker)
    {
    }
    ~PlasmaWindow() override { destroy(); }

    WindowTracker::Window info;

protected:
    void org_kde_plasma_window_title_changed(const QString &title) override { info.title = title; }
    void org_kde_plasma_window_app_id_changed(const QString &id) override { info.appId = id; }
    void org_kde_plasma_window_application_menu(const QString &service, const QString &path) override
    {
        info.menuService = service;
        info.menuPath = path;
    }
    void org_kde_plasma_window_state_changed(uint32_t flags) override;
    void org_kde_plasma_window_unmapped() override;

private:
    Tracker *m_tracker;
};

// Follows the windows to know the last active one that is not Lumen's.
class Tracker : public QWaylandClientExtensionTemplate<Tracker>, public QtWayland::org_kde_plasma_window_management
{
public:
    Tracker()
        : QWaylandClientExtensionTemplate<Tracker>(16) // window_with_uuid since 13
    {
        initialize();
    }

    const PlasmaWindow *lastActive() const { return m_lastActive; }
    void activated(PlasmaWindow *w)
    {
        if (w->info.appId != QLatin1String("io.github.lumen") && w->info.appId != QLatin1String("lumen"))
            m_lastActive = w;
    }
    void gone(PlasmaWindow *w)
    {
        if (m_lastActive == w)
            m_lastActive = nullptr;
        m_windows.erase(std::remove_if(m_windows.begin(), m_windows.end(), [w](const auto &p) { return p.get() == w; }), m_windows.end());
    }

protected:
    void org_kde_plasma_window_management_window_with_uuid(uint32_t, const QString &uuid) override
    {
        m_windows.push_back(std::make_unique<PlasmaWindow>(get_window_by_uuid(uuid), this));
    }

private:
    std::vector<std::unique_ptr<PlasmaWindow>> m_windows;
    PlasmaWindow *m_lastActive = nullptr;
};

void PlasmaWindow::org_kde_plasma_window_state_changed(uint32_t flags)
{
    if (flags & QtWayland::org_kde_plasma_window_management::state_active)
        m_tracker->activated(this);
}

void PlasmaWindow::org_kde_plasma_window_unmapped()
{
    // Deleted once this event has been handled.
    QMetaObject::invokeMethod(qApp, [tracker = m_tracker, self = this] { tracker->gone(self); }, Qt::QueuedConnection);
}

// One for the process, never deleted: Lumen leaves without a teardown, and
// the Wayland connection it belongs to goes with the application.
Tracker *tracker = nullptr;

} // namespace

namespace WindowTracker
{

void start()
{
    if (!tracker && QGuiApplication::platformName() == QLatin1String("wayland"))
        tracker = new Tracker;
}

bool available()
{
    return tracker && tracker->isActive();
}

std::optional<Window> lastActive()
{
    if (!available() || !tracker->lastActive())
        return std::nullopt;
    return tracker->lastActive()->info;
}

} // namespace WindowTracker
