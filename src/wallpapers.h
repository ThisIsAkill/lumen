#pragma once

#include "source.h"

#include <QHash>
#include <QPointer>
#include <QProcess>
#include <QSet>

#include <functional>

class QAction;
class QFormLayout;
class QRandomGenerator;
class QTimer;

// Which wallpaper comes next. A shuffle bag: every picture of the folder is
// shown once, in a random order, before any is shown again, and the one on
// screen is never drawn next. Kept in ~/.local/state/lumen/wallpapers.json.
namespace WallRotation
{
struct State {
    QString current;
    QStringList shown; // this round's pictures so far
    QStringList history; // what was current before, oldest first
    QString login; // the session the login change was made in
};
State load(const QString &file);
bool save(const QString &file, const State &state);
// The pictures of a folder (not of its subfolders), sorted.
QStringList list(const QString &folder);
// Draws the next picture and makes it current; empty when there is none.
QString next(State &state, const QStringList &all, QRandomGenerator &random);
// Goes back to the one before; empty when there is none (left).
QString previous(State &state, const QStringList &all);
// Makes a chosen picture current.
void choose(State &state, const QString &path);
} // namespace WallRotation

// Wallpaper rotation: a new picture from a folder at login, after waking
// from sleep, on a global shortcut (the Menu key), and on command, each
// with an animated transition (drawn by lumen-wallfx; see wallfx/main.cpp).
// Nothing runs between changes: no timer, no window, no watcher.
class Wallpapers : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.lumen.Wallpapers")
public:
    explicit Wallpapers(QObject *parent = nullptr);
    ~Wallpapers() override;
    // The one the running Lumen uses (made on first use).
    static Wallpapers *instance();

    // lumenrc [Wallpapers]
    struct Settings {
        QString folder;
        bool onLogin = true;
        bool onWake = true;
        bool menuKey = true;
        bool lockScreen = true;
        QString transition = QStringLiteral("outline"); // "outline" (where there is a subject), "contagion", "none"
        QStringList noOutline; // file names that get the contagion although a subject was found
        // Screens the transition leaves out (connector name, maker or model,
        // e.g. a dummy plug): their wallpaper just changes.
        QStringList skipScreens;
    };
    static QString defaultFolder();
    static Settings settings();
    static void save(const Settings &settings);

    enum class Trigger { Login, Wake, Shortcut, Command };
    static bool enabled(Trigger trigger, const Settings &settings);
    // A trigger fired: changes the wallpaper if that trigger is switched on.
    void fire(Trigger trigger);

    // Arms the triggers and the D-Bus object (/Wallpapers), and prepares
    // outlines in the background. Called once, by the real Lumen only.
    void start();
    // After the settings changed.
    void settingsChanged(bool shortcutToggled = false);
    // The Menu key belongs to another program's shortcut: ours has no key.
    bool shortcutTaken() const { return m_shortcutTaken; }

    QStringList wallpapers() const;
    QString currentWallpaper() const;

    // The transition a picture gets: the arguments for lumen-wallfx, or
    // none when the change is to be made without one.
    static QStringList transitionArguments(const QString &image, const Settings &settings, qreal animationFactor, const QString &cache);

    // Outlines (see share/lumen/wallfx-cutout.py).
    static QString cutoutScript();
    static bool outlinesReady();
    // Starts cutting out the pictures that have not been looked at yet;
    // one at a time, at the lowest priority, paused during a transition.
    void prepareOutlines();
    bool preparing() const { return m_warm != nullptr; }

    // For tests: where the state is kept, what a change does instead of
    // touching the desktop, and how long after waking the change is made.
    void setStateFile(const QString &file) { m_stateFile = file; }
    void setChanger(std::function<void(const QString &)> changer) { m_changer = std::move(changer); }
    void setWakeDelay(int ms) { m_wakeDelay = ms; }

public Q_SLOTS:
    Q_SCRIPTABLE void next();
    Q_SCRIPTABLE void previous();
    Q_SCRIPTABLE bool set(const QString &path);
    Q_SCRIPTABLE QString current() const { return currentWallpaper(); }
    // logind's PrepareForSleep: true before sleeping, false after waking.
    void sleepChanged(bool sleeping);

Q_SIGNALS:
    void changed(const QString &path);

private:
    void show(const QString &path);
    void launch(const QString &path, const QStringList &arguments);
    void applyDirectly(const QString &path);
    void loginChange();
    void setupShortcut(bool force);
    void pauseWarm(bool pause);

    QString m_stateFile;
    std::function<void(const QString &)> m_changer;
    int m_wakeDelay = 3000;
    bool m_started = false;
    QAction *m_shortcut = nullptr;
    bool m_shortcutTaken = false;
    QPointer<QProcess> m_fx; // the transition on screen
    int m_running = 0; // transitions not yet gone (one may linger under the next)
    QString m_pending; // asked for while one was running
    QPointer<QProcess> m_warm;
    QSet<QString> m_warmTried; // pictures a preparation already ran over
    QTimer *m_plasmaWait = nullptr;
};

// "Next Wallpaper", "Previous Wallpaper", "Wallpapers" (the browser) and
// "Set Up Wallpaper Outlines"; "wallpaper <name>" finds a picture directly.
class WallpaperSource : public Source
{
    Q_OBJECT
public:
    explicit WallpaperSource(Launcher *launcher, bool browser = false);
    void query(const QString &text) override;
    void sessionStarted() override;
    QString viewTitle() const override { return tr("Wallpapers"); }
    QString viewPlaceholder() const override { return tr("Search wallpapers…"); }
    bool hasPreviewPane() const override { return m_browser; }

    // "Wallpaper: <name>" rows for the pictures matching `text` (all of
    // them when it is empty).
    QList<Item> pictureItems(const QString &text, qreal baseScore) const;
    // Smaller copies for the list and the preview (a wallpaper can be a
    // 90 MB file): <cache>/thumbs/<key>.jpg, made in the background.
    static QString thumbnail(const QString &image);

private:
    void setUpOutlines();
    void makeThumbnails();

    bool m_browser;
    QString m_query;
    bool m_thumbing = false;
};

namespace WallpaperSettings
{
// The "Wallpapers" section of the settings' Advanced page.
void addTo(QFormLayout *form, QWidget *page);
}
