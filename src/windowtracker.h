#pragma once

#include <QString>

#include <optional>

// Which window was in use last, other than Lumen's own: asked by "Search
// Menu Items" (whose menu to list) and by the clipboard history (which app
// something was copied from).
//
// The windows come from Plasma's window-management protocol, which KWin
// offers only on Wayland and only to programs whose desktop entry asks for
// it (install.sh sets that up). Elsewhere nothing is known.
namespace WindowTracker
{

struct Window {
    QString title;
    QString appId; // the app's desktop file name: "org.kde.kate"
    QString menuService; // where its menu bar is on D-Bus, when it has one
    QString menuPath;
};

// Starts following the windows (on Wayland; a no-op elsewhere and when
// already started). Windows are reported from then on, so call it early.
void start();

// Whether the windows can be followed here: on Wayland, with KWin offering
// the protocol to Lumen.
bool available();

// The window that was active last, or nothing when that is unknown: not on
// Wayland, no permission, no window yet, or the window has closed.
std::optional<Window> lastActive();

} // namespace WindowTracker
