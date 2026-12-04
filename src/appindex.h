#pragma once

#include <KService>

// The installed applications, indexed once, for lookups that happen while
// typing (which app a result is, whether a package has an app). Scanning
// every desktop entry takes tens of milliseconds; doing it per result per
// keystroke froze the launcher. The index is rebuilt when the system's
// application database changes (an app installed or removed).
namespace AppIndex
{

// Every visible app, by name.
const QList<KService::Ptr> &all();
// Counts the times the index was built: what was made from all() is stale
// once this has moved on.
int generation();
// The visible app with this name ("Firefox"), or null.
KService::Ptr byName(const QString &name);
// The app whose desktop file is called this ("firefox"), or whose command
// is this program, or null.
KService::Ptr byPackage(const QString &packageName);

} // namespace AppIndex
