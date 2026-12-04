#include "wallpapers.h"
#include "wallpapermaps.h"
#include "wallpaperplasma.h"

#include <KConfigGroup>
#include <KGlobalAccel>
#include <KSharedConfig>

#include <QAction>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>

#include <csignal>
#include <sys/prctl.h>

namespace
{

constexpr int HistoryLength = 50;

KConfigGroup config()
{
    return KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Wallpapers"));
}

QStringList strings(const QJsonValue &value)
{
    QStringList list;
    for (const QJsonValue v : value.toArray())
        list << v.toString();
    return list;
}

QString transitionProgram()
{
    // Beside Lumen itself first (a build folder, an install prefix off the PATH).
    const QString beside = QStandardPaths::findExecutable(QStringLiteral("lumen-wallfx"), {QCoreApplication::applicationDirPath()});
    return beside.isEmpty() ? QStandardPaths::findExecutable(QStringLiteral("lumen-wallfx")) : beside;
}

// What tells one login from the next: the compositor lives exactly as long
// as the graphical session, so its process (and when it started) names it.
QString loginToken()
{
    QFile boot(QStringLiteral("/proc/sys/kernel/random/boot_id"));
    QString token = boot.open(QIODevice::ReadOnly) ? QString::fromLatin1(boot.readAll().trimmed()) : QStringLiteral("boot");
    uint pid = 0;
    if (auto *bus = QDBusConnection::sessionBus().interface())
        pid = bus->servicePid(QStringLiteral("org.kde.KWin")).value();
    if (pid) {
        // The 22nd field of /proc/<pid>/stat, counted after the name's ")".
        QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
        if (stat.open(QIODevice::ReadOnly)) {
            const QByteArray text = stat.readAll();
            const QList<QByteArray> fields = text.mid(text.lastIndexOf(')') + 2).split(' ');
            token += QStringLiteral("/%1/%2").arg(pid).arg(QString::fromLatin1(fields.value(19)));
        }
    } else {
        token += u'/' + qEnvironmentVariable("XDG_SESSION_ID");
    }
    return token;
}

} // namespace

// ------------------------------------------------------------- rotation

namespace WallRotation
{

State load(const QString &file)
{
    State state;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        return state;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    state.current = o.value(QLatin1String("current")).toString();
    state.shown = strings(o.value(QLatin1String("shown")));
    state.history = strings(o.value(QLatin1String("history")));
    state.login = o.value(QLatin1String("login")).toString();
    return state;
}

bool save(const QString &file, const State &state)
{
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(QJsonDocument(QJsonObject{
                              {QStringLiteral("current"), state.current},
                              {QStringLiteral("shown"), QJsonArray::fromStringList(state.shown)},
                              {QStringLiteral("history"), QJsonArray::fromStringList(state.history)},
                              {QStringLiteral("login"), state.login},
                          })
                .toJson());
    return f.commit();
}

QStringList list(const QString &folder)
{
    QStringList paths;
    const QDir dir(folder);
    static const QStringList pictures{QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.png"),
                                      QStringLiteral("*.webp"), QStringLiteral("*.avif"), QStringLiteral("*.bmp")};
    for (const QString &name : dir.entryList(pictures, QDir::Files | QDir::Readable, QDir::Name | QDir::IgnoreCase))
        paths << dir.absoluteFilePath(name);
    return paths;
}

void choose(State &state, const QString &path)
{
    if (path == state.current)
        return;
    if (!state.current.isEmpty()) {
        state.history << state.current;
        while (state.history.size() > HistoryLength)
            state.history.removeFirst();
    }
    state.current = path;
    if (!state.shown.contains(path))
        state.shown << path;
}

QString next(State &state, const QStringList &all, QRandomGenerator &random)
{
    if (all.isEmpty())
        return {};
    // Pictures that have left the folder leave the round too; new ones are
    // simply not shown yet, so they come up within this round.
    state.shown.removeIf([&all](const QString &path) { return !all.contains(path); });
    QStringList bag;
    for (const QString &path : all)
        if (!state.shown.contains(path) && path != state.current)
            bag << path;
    if (bag.isEmpty()) {
        // Everything was shown: a new round, which must not open with the
        // picture that closed the last one.
        state.shown.clear();
        for (const QString &path : all)
            if (path != state.current)
                bag << path;
        if (bag.isEmpty())
            bag = all; // a folder of one
    }
    const QString pick = bag.at(random.bounded(int(bag.size())));
    choose(state, pick);
    if (!state.shown.contains(pick))
        state.shown << pick;
    return pick;
}

QString previous(State &state, const QStringList &all)
{
    while (!state.history.isEmpty()) {
        const QString path = state.history.takeLast();
        if (path != state.current && all.contains(path)) {
            state.current = path;
            return path;
        }
    }
    return {};
}

} // namespace WallRotation

// -------------------------------------------------------------- manager

Wallpapers::Wallpapers(QObject *parent)
    : QObject(parent)
    , m_stateFile(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/lumen/wallpapers.json"))
{
}

Wallpapers::~Wallpapers()
{
    if (m_warm) {
        pauseWarm(false);
        m_warm->kill();
        m_warm->waitForFinished(500);
    }
}

Wallpapers *Wallpapers::instance()
{
    static Wallpapers *self = new Wallpapers(qApp);
    return self;
}

QString Wallpapers::defaultFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QStringLiteral("/Wallpapers");
}

Wallpapers::Settings Wallpapers::settings()
{
    const KConfigGroup g = config();
    Settings s;
    s.folder = g.readEntry("Folder", QString());
    if (s.folder.isEmpty())
        s.folder = defaultFolder();
    s.onLogin = g.readEntry("OnLogin", true);
    s.onWake = g.readEntry("OnWake", true);
    s.menuKey = g.readEntry("Shortcut", true);
    s.lockScreen = g.readEntry("LockScreen", true);
    s.transition = g.readEntry("Transition", QStringLiteral("outline"));
    if (s.transition != QLatin1String("contagion") && s.transition != QLatin1String("none"))
        s.transition = QStringLiteral("outline");
    s.noOutline = g.readEntry("NoOutline", QStringList());
    s.skipScreens = g.readEntry("SkipScreens", QStringList());
    return s;
}

void Wallpapers::save(const Settings &s)
{
    KConfigGroup g = config();
    if (s.folder.isEmpty() || s.folder == defaultFolder())
        g.deleteEntry("Folder");
    else
        g.writeEntry("Folder", s.folder);
    g.writeEntry("OnLogin", s.onLogin);
    g.writeEntry("OnWake", s.onWake);
    g.writeEntry("Shortcut", s.menuKey);
    g.writeEntry("LockScreen", s.lockScreen);
    g.writeEntry("Transition", s.transition);
    g.writeEntry("NoOutline", s.noOutline);
    g.writeEntry("SkipScreens", s.skipScreens);
    g.sync();
}

bool Wallpapers::enabled(Trigger trigger, const Settings &s)
{
    switch (trigger) {
    case Trigger::Login:
        return s.onLogin;
    case Trigger::Wake:
        return s.onWake;
    case Trigger::Shortcut:
        return s.menuKey;
    case Trigger::Command:
        return true;
    }
    return false;
}

void Wallpapers::fire(Trigger trigger)
{
    if (enabled(trigger, settings()))
        next();
}

QStringList Wallpapers::wallpapers() const
{
    return WallRotation::list(settings().folder);
}

QString Wallpapers::currentWallpaper() const
{
    return WallRotation::load(m_stateFile).current;
}

void Wallpapers::next()
{
    WallRotation::State state = WallRotation::load(m_stateFile);
    const QString path = WallRotation::next(state, wallpapers(), *QRandomGenerator::global());
    if (path.isEmpty())
        return;
    WallRotation::save(m_stateFile, state);
    show(path);
}

void Wallpapers::previous()
{
    WallRotation::State state = WallRotation::load(m_stateFile);
    const QString path = WallRotation::previous(state, wallpapers());
    if (path.isEmpty())
        return;
    WallRotation::save(m_stateFile, state);
    show(path);
}

bool Wallpapers::set(const QString &path)
{
    const QFileInfo info(path);
    if (!info.isFile() || !info.isReadable())
        return false;
    WallRotation::State state = WallRotation::load(m_stateFile);
    WallRotation::choose(state, info.absoluteFilePath());
    WallRotation::save(m_stateFile, state);
    show(info.absoluteFilePath());
    return true;
}

void Wallpapers::sleepChanged(bool sleeping)
{
    if (sleeping)
        return;
    // The screens take a moment to come back; a change made at once would
    // be over before anything shows.
    QTimer::singleShot(m_wakeDelay, this, [this] { fire(Trigger::Wake); });
}

QStringList Wallpapers::transitionArguments(const QString &image, const Settings &s, qreal animationFactor, const QString &cache)
{
    // Animations turned off system-wide ("instant"): the picture just changes.
    if (s.transition == QLatin1String("none") || animationFactor <= 0)
        return {};
    QStringList arguments{QStringLiteral("--new"), image};
    WallMaps::Outline maps;
    if (s.transition == QLatin1String("outline") && !s.noOutline.contains(QFileInfo(image).fileName())
        && WallMaps::subject(image, &maps, cache) == WallMaps::Subject::Outline)
        arguments << QStringLiteral("--field") << maps.field << QStringLiteral("--line") << maps.line;
    for (const QString &screen : s.skipScreens)
        arguments << QStringLiteral("--skip") << screen;
    return arguments;
}

void Wallpapers::show(const QString &path)
{
    Q_EMIT changed(path);
    if (m_changer) {
        m_changer(path);
        return;
    }
    const Settings s = settings();
    if (s.lockScreen)
        WallPlasma::setLockScreen(path);
    const QStringList arguments = transitionArguments(path, s, WallPlasma::animationFactor(), WallMaps::cacheDir());
    if (arguments.isEmpty() || transitionProgram().isEmpty()) {
        m_pending.clear();
        applyDirectly(path);
        return;
    }
    if (m_fx) {
        // One is on screen: it runs to its end in a moment, and this one
        // starts over its last frame.
        m_pending = path;
        m_fx->write("finish\n");
        return;
    }
    launch(path, arguments);
}

void Wallpapers::launch(const QString &path, const QStringList &arguments)
{
    auto *fx = new QProcess(this);
    fx->setProgram(transitionProgram());
    fx->setArguments(arguments);
    fx->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    m_fx = fx;
    ++m_running;
    pauseWarm(true); // the cut-out would cost the transition frames
    // "final": its last frame is up and Plasma has the picture; from here
    // on another change can start over it.
    auto released = [this, fx] {
        if (m_fx != fx)
            return;
        m_fx = nullptr;
        if (!m_pending.isEmpty()) {
            const QString pending = m_pending;
            m_pending.clear();
            show(pending);
        }
    };
    auto gone = [this, fx, path, released](bool failed) {
        fx->deleteLater();
        --m_running;
        // The wallpaper has to change even when the effect could not run.
        if (failed && m_pending.isEmpty() && currentWallpaper() == path)
            applyDirectly(path);
        released();
        if (m_running == 0) {
            pauseWarm(false);
            prepareOutlines();
        }
    };
    connect(fx, &QProcess::readyReadStandardOutput, this, [fx, released] {
        if (fx->readAllStandardOutput().contains("final"))
            released();
    });
    connect(fx, &QProcess::finished, this, [gone](int code, QProcess::ExitStatus status) { gone(status != QProcess::NormalExit || code != 0); });
    connect(fx, &QProcess::errorOccurred, this, [gone](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            gone(true);
    });
    fx->start();
}

void Wallpapers::applyDirectly(const QString &path)
{
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(WallPlasma::evaluate(WallPlasma::setScript(path)), 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher] {
        if (watcher->isError())
            qWarning("lumen: the wallpaper could not be set: %s", qPrintable(watcher->error().message()));
        watcher->deleteLater();
    });
}

// ------------------------------------------------------------- triggers

void Wallpapers::start()
{
    if (m_started)
        return;
    m_started = true;
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/Wallpapers"), this, QDBusConnection::ExportScriptableSlots);
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                         QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("PrepareForSleep"), this,
                                         SLOT(sleepChanged(bool)));
    setupShortcut(false);
    if (settings().onLogin)
        loginChange();
    // Not while the session is still starting up.
    QTimer::singleShot(60000, this, &Wallpapers::prepareOutlines);
}

void Wallpapers::settingsChanged(bool shortcutToggled)
{
    if (m_started && shortcutToggled)
        setupShortcut(true);
    if (m_started)
        prepareOutlines();
}

void Wallpapers::setupShortcut(bool force)
{
    if (!m_shortcut) {
        m_shortcut = new QAction(tr("Next Wallpaper"), this);
        m_shortcut->setObjectName(QStringLiteral("next-wallpaper"));
        connect(m_shortcut, &QAction::triggered, this, [this] { fire(Trigger::Shortcut); });
    }
    const QKeySequence menu(Qt::Key_Menu);
    // A key another program already uses globally is not taken from it; the
    // action is still listed in System Settings → Shortcuts, without a key.
    m_shortcutTaken = !KGlobalAccel::isGlobalShortcutAvailable(menu, QStringLiteral("lumen"));
    const QList<QKeySequence> defaults = m_shortcutTaken ? QList<QKeySequence>() : QList<QKeySequence>{menu};
    KGlobalAccel::self()->setDefaultShortcut(m_shortcut, defaults);
    if (!settings().menuKey)
        KGlobalAccel::self()->setShortcut(m_shortcut, {}, KGlobalAccel::NoAutoloading);
    else if (force) // switched back on in the settings: the default key again
        KGlobalAccel::self()->setShortcut(m_shortcut, defaults, KGlobalAccel::NoAutoloading);
    else // keeps a key the user chose in System Settings
        KGlobalAccel::self()->setShortcut(m_shortcut, defaults);
}

// Once per login: when Plasma's desktop is there, and has had a moment to
// show itself.
void Wallpapers::loginChange()
{
    if (m_plasmaWait)
        return;
    m_plasmaWait = new QTimer(this);
    m_plasmaWait->setInterval(1000);
    auto tries = std::make_shared<int>(0);
    connect(m_plasmaWait, &QTimer::timeout, this, [this, tries] {
        if (++*tries > 180) { // no Plasma in three minutes: not a Plasma session
            m_plasmaWait->deleteLater();
            m_plasmaWait = nullptr;
            return;
        }
        auto *bus = QDBusConnection::sessionBus().interface();
        if (!bus || !bus->isServiceRegistered(QStringLiteral("org.kde.plasmashell")))
            return;
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(WallPlasma::evaluate(WallPlasma::queryScript()), 900), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            watcher->deleteLater();
            const QDBusPendingReply<QString> reply = *watcher;
            if (!m_plasmaWait || reply.isError() || WallPlasma::parseQuery(reply.value()).isEmpty())
                return;
            m_plasmaWait->deleteLater();
            m_plasmaWait = nullptr;
            const QString token = loginToken();
            WallRotation::State state = WallRotation::load(m_stateFile);
            if (state.login == token)
                return; // Lumen was restarted within the session
            state.login = token;
            WallRotation::save(m_stateFile, state);
            QTimer::singleShot(2500, this, [this] { fire(Trigger::Login); });
        });
    });
    m_plasmaWait->start();
}

// ------------------------------------------------------------- outlines

QString Wallpapers::cutoutScript()
{
    const QString name = QStringLiteral("lumen/wallfx-cutout.py");
    QString path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, name);
    if (path.isEmpty()) {
        const QString beside = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../share/") + name);
        if (QFile::exists(beside))
            path = beside;
    }
#ifdef LUMEN_SOURCE_DIR
    if (path.isEmpty() && QFile::exists(QStringLiteral(LUMEN_SOURCE_DIR "/data/wallfx-cutout.py")))
        path = QStringLiteral(LUMEN_SOURCE_DIR "/data/wallfx-cutout.py"); // run from the build folder
#endif
    return path;
}

bool Wallpapers::outlinesReady()
{
    const QString home = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/lumen/wallfx");
    if (cutoutScript().isEmpty() || !QFile::exists(home + QStringLiteral("/venv/bin/python")))
        return false;
    QDirIterator models(home + QStringLiteral("/models"), {QStringLiteral("*.onnx")}, QDir::Files, QDirIterator::Subdirectories);
    return models.hasNext();
}

void Wallpapers::prepareOutlines()
{
    if (m_warm || m_running > 0 || settings().transition != QLatin1String("outline") || !outlinesReady())
        return;
    // Only when there is a picture nobody has looked at, and only once per
    // picture in a run of Lumen: a file the cut-out fails on is not retried
    // after every change.
    bool work = false;
    for (const QString &path : wallpapers()) {
        if (WallMaps::subject(path) != WallMaps::Subject::Unknown || m_warmTried.contains(path))
            continue;
        m_warmTried << path;
        work = true;
    }
    if (!work)
        return;
    auto *warm = new QProcess(this);
    m_warm = warm;
    warm->setProgram(QStringLiteral("nice"));
    warm->setArguments({QStringLiteral("-n"), QStringLiteral("19"), QStringLiteral("python3"), cutoutScript(), QStringLiteral("warm"), settings().folder});
    warm->setStandardOutputFile(QProcess::nullDevice());
    warm->setStandardErrorFile(QProcess::nullDevice());
    // It must not outlive Lumen, least of all paused.
    warm->setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGKILL); });
    connect(warm, &QProcess::finished, warm, &QObject::deleteLater);
    connect(warm, &QProcess::errorOccurred, warm, [warm](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            warm->deleteLater();
    });
    warm->start();
}

void Wallpapers::pauseWarm(bool pause)
{
    if (m_warm && m_warm->processId() > 0)
        ::kill(pid_t(m_warm->processId()), pause ? SIGSTOP : SIGCONT);
}
