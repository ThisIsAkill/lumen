#pragma once

#include <KService>

#include <QHash>
#include <QKeySequence>
#include <QObject>

class QAction;

// Global shortcuts for apps and for Lumen's commands.
//
// An app's shortcut brings it up: its window comes to the front, or the app
// starts if it is not running; pressed while the app is in front, the
// shortcut minimizes it. Kept in lumenrc [AppHotkeys].
//
// A command's shortcut runs that command (a built-in one, a quick link, a
// snippet, a script…), by the id its result has in the search. Kept in
// lumenrc [CommandHotkeys] (the keys) and [CommandHotkeyTitles] (what the
// command is called, to find it again).
//
// All of them are registered with KDE's shortcut service, so they also show
// in System Settings → Shortcuts → Lumen.
class AppHotkeys : public QObject
{
    Q_OBJECT
public:
    explicit AppHotkeys(QObject *parent = nullptr);

    // Returns false (and sets *conflict to what uses it) when taken.
    bool set(const KService::Ptr &app, const QKeySequence &keys, QString *conflict);
    void remove(const QString &storageId);
    QKeySequence keysFor(const QString &storageId) const;
    QStringList apps() const { return m_actions.keys(); }

    // The same for a command, by its result id; `title` is its name.
    bool setCommand(const QString &id, const QString &title, const QKeySequence &keys, QString *conflict);
    void removeCommand(const QString &id);
    QKeySequence commandKeys(const QString &id) const;
    QStringList commands() const { return m_commandActions.keys(); }

    // Brings up (or starts, or minimizes) the app with this desktop entry.
    static void activate(const QString &storageId);

Q_SIGNALS:
    // A command's shortcut was pressed.
    void commandTriggered(const QString &id, const QString &title);

private:
    QAction *actionFor(const KService::Ptr &app);
    QAction *commandAction(const QString &id, const QString &title);

    QHash<QString, QAction *> m_actions;        // by storage id
    QHash<QString, QAction *> m_commandActions; // by result id
    QHash<QString, QKeySequence> m_commandKeys; // asked for every result while typing: kept in memory
};
