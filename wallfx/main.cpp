// lumen-wallfx: changes Plasma's wallpaper with an animated transition.
//
//   lumen-wallfx --new IMAGE [--field MAP --line MAP]
//
// Lumen starts it for one change and it exits when the change is over, so
// nothing of it (the graphics driver, the QML engine, the pictures) stays in
// memory between changes. With the two outline maps of IMAGE it draws the
// "outline" transition, without them the "contagion" one (see wallfx.frag).
//
// Plasma keeps being the wallpaper; this only lives for the length of the
// change, on a layer above Plasma's desktop and below the windows. The order
// is what makes the hand-over invisible:
//   1. ask Plasma what every screen shows and how it fills the screen, and
//      decode the old and the new picture the way Plasma does, off the main
//      thread;
//   2. start the transition and, at the same time, fade in over the desktop.
//      At t≈0 the transition IS the old wallpaper, so the fade is between
//      two renders of the same picture;
//   3. once the desktop is fully covered, tell Plasma about the new picture:
//      it loads and cross-fades to it underneath, unseen, while the
//      transition runs;
//   4. the transition ends on the new picture; the last frame stays until
//      Plasma has surely finished (WallPlasma::handOverMs);
//   5. fade out over the same picture, and exit.
// If anything fails on the way, Plasma is simply told to change: the
// wallpaper must change even when the effect cannot be shown.
//
// Lumen can write "finish" to stdin when the next change is already wanted:
// a transition on screen then runs to its end in a moment, and one that has
// not started yet leaves without changing anything (exit code 3). "final" is
// printed once the last frame is up and Plasma has the new picture; a
// following transition can start over it from then on.
//
// The hand-over follows WallpaperFx.qml from diegoMalagrida/pocket-dots,
// GPL-3.0 (https://github.com/diegoMalagrida/pocket-dots).

#include "wallpapermaps.h"
#include "wallpaperplasma.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QMutex>
#include <QPainter>
#include <QPalette>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QRandomGenerator>
#include <QScreen>
#include <QSocketNotifier>
#include <QTimer>
#include <QtConcurrent>

#include <LayerShellQt/Window>

#include <cstdio>
#include <unistd.h>

namespace
{

constexpr int OutlineMs = 2000;
constexpr int ContagionMs = 1800;
constexpr int FadeMs = 130; // the fade over (and later off) the desktop
constexpr int HurryMs = 220; // the rest of a transition that was asked to finish
constexpr int LoadTimeoutMs = 8000; // past this the wallpaper changes without the effect

// The decoded pictures and maps, by the names the QML asks for.
class Pictures : public QQuickImageProvider
{
public:
    Pictures()
        : QQuickImageProvider(QQuickImageProvider::Image)
    {
    }
    void insert(const QString &id, const QImage &image)
    {
        QMutexLocker lock(&m_mutex);
        m_images.insert(id, image);
    }
    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        QMutexLocker lock(&m_mutex);
        const QImage image = m_images.value(id);
        if (size)
            *size = image.size();
        return image;
    }

private:
    QMutex m_mutex;
    QHash<QString, QImage> m_images;
};

// A picture's size as it will be shown (turned as its EXIF data says).
QSize pictureSize(const QString &path)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    QSize size = reader.size();
    if (reader.transformation() & QImageIOHandler::TransformationRotate90)
        size.transpose();
    return size;
}

// Decoded at `size`: scaled while decoding where the format can (a JPEG at
// an eighth of its size is read in a fraction of the time).
QImage decode(const QString &path, QSize size, const QColor &behind)
{
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const bool turned = reader.transformation() & QImageIOHandler::TransformationRotate90;
    if (size.isValid() && size != pictureSize(path))
        reader.setScaledSize(turned ? size.transposed() : size);
    QImage image = reader.read();
    if (image.isNull())
        return image;
    if (image.hasAlphaChannel()) {
        // Plasma draws a see-through picture over the background colour.
        QImage flat(image.size(), QImage::Format_RGB32);
        flat.fill(behind);
        QPainter(&flat).drawImage(0, 0, image);
        return flat;
    }
    return image.convertToFormat(QImage::Format_RGB32);
}

struct Stage {
    QScreen *screen = nullptr;
    WallPlasma::Desktop desktop;
    QString oldPath;
    WallPlasma::Placement oldPlace, newPlace;
    QQuickView *view = nullptr;
    QObject *root = nullptr;
    bool drawn = false;
    // A frame is on its way to this screen. Screens refresh at their own
    // rates (a 30 Hz TV beside 165 Hz monitors): each gets new values only
    // once its last frame is out, so a slow one never holds the others up.
    bool busy = false;
    // Frame pacing while the transition runs, logged when it leaves.
    qint64 lastSwap = -1;
    int frames = 0;
    qint64 worstGap = 0;
    QStringList hitches; // "at+gap" in ms since the start, the first few
};

struct Loaded {
    QHash<QString, QImage> images; // by provider id
    WallMaps::Tones tones;
    int decodeMs = 0; // the new picture, the slowest screen
    bool ok = false;
};

} // namespace

class Transition : public QObject
{
    Q_OBJECT
    Q_PROPERTY(qreal t READ t NOTIFY stepped)
    Q_PROPERTY(qreal fade READ fade NOTIFY stepped)
    Q_PROPERTY(int mode READ mode NOTIFY prepared)
    Q_PROPERTY(QColor ember READ ember NOTIFY prepared)
    Q_PROPERTY(QColor ink READ ink NOTIFY prepared)
    Q_PROPERTY(bool animating READ animating NOTIFY animatingChanged)
public:
    struct Options {
        QString newPath, field, line;
        QString oldPath; // with `dry`: the picture to start from
        int fillMode = WallPlasma::Crop;
        bool dry = false; // no Plasma: nothing is asked and nothing is set
        QString framesDir; // draw `frameCount` evenly spaced frames into it, then leave
        int frameCount = 48;
        int duration = 0; // 0: the transition's own
        bool keep = false; // with `dry`: stay on the last frame until "finish"
        QStringList skip; // screens left out, by connector name, maker or model
    };

    explicit Transition(const Options &options)
        : m_options(options)
    {
        m_backstop.setInterval(250);
        connect(&m_backstop, &QTimer::timeout, this, &Transition::tick);
        m_watchdog.setSingleShot(true);
        connect(&m_watchdog, &QTimer::timeout, this, [this] {
            if (m_phase == Loading || m_phase == Asking)
                giveUp("timed out preparing the pictures");
            else if (m_phase == Showing)
                begin(); // a screen that is off draws no frame: do not wait for it
        });
    }

    qreal t() const { return m_t; }
    qreal fade() const { return m_fade; }
    int mode() const { return m_outline ? 1 : 0; }
    QColor ember() const { return m_tones.ember; }
    QColor ink() const { return m_tones.ink; }
    bool animating() const { return m_animating; }

    void start()
    {
        m_phase = Asking;
        m_watchdog.start(LoadTimeoutMs);
        if (m_options.dry) {
            QList<WallPlasma::Desktop> desktops;
            int n = 0;
            for (QScreen *screen : QGuiApplication::screens()) {
                WallPlasma::Desktop d;
                d.screen = n++;
                d.geometry = screen->geometry();
                d.plugin = QStringLiteral("org.kde.image");
                d.image = m_options.oldPath;
                d.fillMode = m_options.fillMode;
                desktops << d;
            }
            load(desktops);
            return;
        }
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(WallPlasma::evaluate(WallPlasma::queryScript()), 3000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            watcher->deleteLater();
            const QDBusPendingReply<QString> reply = *watcher;
            if (reply.isError()) {
                qWarning("lumen-wallfx: Plasma does not answer: %s", qPrintable(reply.error().message()));
                leave(1);
                return;
            }
            load(WallPlasma::parseQuery(reply.value()));
        });
    }

    // Lumen wants the next change: get this one over with.
    void hurry()
    {
        if (m_hurried)
            return;
        m_hurried = true;
        if (m_phase == Asking || m_phase == Loading || m_phase == Showing) {
            // Nothing is on screen yet and Plasma has not been told: the
            // next change simply takes this one's place (exit code 3).
            m_watchdog.stop();
            leave(3);
        } else if (m_phase == Running) {
            m_hurryAt = m_clock.elapsed();
            m_hurryFrom = m_t;
        } else if (m_phase == Holding && m_options.keep) {
            fadeOut();
        }
    }

    Q_INVOKABLE void tick()
    {
        if (m_phase != Running && m_phase != FadingOut)
            return;
        const qint64 now = m_clock.elapsed();
        if (m_phase == FadingOut) {
            const qreal x = qBound(0.0, qreal(now - m_fadeOutAt) / FadeMs, 1.0);
            m_fade = (1 - x) * (1 - x);
            Q_EMIT stepped();
            if (x >= 1) {
                // One more frame, so that the fully transparent one is the
                // last the compositor has (it animates that one away).
                m_phase = Leaving;
                QTimer::singleShot(60, this, [this] { leave(0); });
            }
            return;
        }
        const qreal x = qBound(0.0, qreal(now) / FadeMs, 1.0);
        m_fade = 1 - (1 - x) * (1 - x);
        m_t = m_hurryAt >= 0 ? m_hurryFrom + (1 - m_hurryFrom) * qBound(0.0, qreal(now - m_hurryAt) / HurryMs, 1.0)
                             : qBound(0.0, qreal(now) / m_duration, 1.0);
        Q_EMIT stepped();
        // Plasma is told once the picture stands still: loading and
        // crossfading its wallpaper stalls the compositor for a frame or
        // two, which nobody sees behind a still frame but everybody sees in
        // the middle of the movement.
        if (m_t >= 1 && m_fade >= 1 && !m_applyAsked)
            apply();
        if (m_t >= 1 && m_fade >= 1 && m_applied)
            hold();
    }

Q_SIGNALS:
    void stepped();
    void prepared();
    void animatingChanged();

private:
    enum Phase { Idle, Asking, Loading, Showing, Running, Holding, FadingOut, Leaving };

    void load(const QList<WallPlasma::Desktop> &desktops)
    {
        if (m_phase != Asking)
            return;
        m_phase = Loading;
        const QSize newSize = pictureSize(m_options.newPath);
        if (newSize.isEmpty()) {
            giveUp("the new picture cannot be read");
            return;
        }
        const bool dark = QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
        for (QScreen *screen : QGuiApplication::screens()) {
            if (skipped(screen))
                continue;
            Stage stage;
            stage.screen = screen;
            bool found = false;
            for (const WallPlasma::Desktop &d : desktops) {
                if (d.screen >= 0 && d.geometry == screen->geometry()) {
                    stage.desktop = d;
                    found = true;
                    break;
                }
            }
            if (!found) {
                giveUp("a screen has no desktop");
                return;
            }
            if (stage.desktop.plugin != QLatin1String("org.kde.image")) {
                giveUp("a screen shows another kind of wallpaper");
                return;
            }
            const QSize pixels = (QSizeF(screen->size()) * screen->devicePixelRatio()).toSize();
            stage.oldPath = WallPlasma::resolveImage(stage.desktop.image, pixels, dark);
            const QSize oldSize = pictureSize(stage.oldPath);
            if (oldSize.isEmpty()) {
                giveUp("the current picture cannot be read");
                return;
            }
            stage.oldPlace = WallPlasma::place(oldSize, screen->size(), screen->devicePixelRatio(), stage.desktop.fillMode);
            stage.newPlace = WallPlasma::place(newSize, screen->size(), screen->devicePixelRatio(), stage.desktop.fillMode);
            m_stages << stage;
        }
        if (m_stages.isEmpty()) {
            giveUp("no screen");
            return;
        }
        m_outline = !m_options.field.isEmpty() && !m_options.line.isEmpty();
        m_duration = m_options.duration > 0 ? m_options.duration : m_outline ? OutlineMs : ContagionMs;

        // Everything slow happens in the pool: decoding (each distinct
        // picture and size once), and the contagion maps.
        struct Job {
            QString path;
            QSize size;
            QColor behind;
            QStringList ids;
            bool isNew = false;
            QImage image;
            int ms = 0;
        };
        QList<Job> jobs;
        auto want = [&jobs](const QString &path, QSize size, const QColor &behind, const QString &id, bool isNew) {
            for (Job &job : jobs) {
                if (job.path == path && job.size == size && job.behind == behind) {
                    job.ids << id;
                    return;
                }
            }
            jobs << Job{path, size, behind, {id}, isNew, {}, 0};
        };
        struct MapJob {
            int index;
            QSize cells;
            quint32 seed;
        };
        QList<MapJob> mapJobs;
        for (int i = 0; i < m_stages.size(); ++i) {
            const Stage &s = m_stages.at(i);
            want(s.oldPath, s.oldPlace.decode, s.desktop.color, QStringLiteral("old/%1").arg(i), false);
            want(m_options.newPath, s.newPlace.decode, s.desktop.color, QStringLiteral("new/%1").arg(i), true);
            if (!m_outline)
                mapJobs << MapJob{i, WallMaps::contagionCells(s.screen->size()), QRandomGenerator::global()->generate()};
        }
        const QString field = m_options.field, line = m_options.line;
        const bool outline = m_outline;
        const int stages = int(m_stages.size());
        auto *watcher = new QFutureWatcher<Loaded>(this);
        connect(watcher, &QFutureWatcher<Loaded>::finished, this, [this, watcher] {
            watcher->deleteLater();
            loaded(watcher->result());
        });
        watcher->setFuture(QtConcurrent::run([jobs, mapJobs, field, line, outline, stages]() mutable {
            Loaded out;
            QImageReader::setAllocationLimit(2048); // a 10 000 px upscale is a fine wallpaper
            QtConcurrent::blockingMap(jobs, [](Job &job) {
                QElapsedTimer timer;
                timer.start();
                job.image = decode(job.path, job.size, job.behind);
                job.ms = int(timer.elapsed());
            });
            for (const Job &job : std::as_const(jobs)) {
                if (job.image.isNull())
                    return out;
                for (const QString &id : job.ids)
                    out.images.insert(id, job.image);
                if (job.isNew) {
                    out.decodeMs = std::max(out.decodeMs, job.ms);
                    if (!out.tones.ink.isValid() || job.ids.contains(QStringLiteral("new/0")))
                        out.tones = WallMaps::tones(job.image);
                }
            }
            if (outline) {
                const QImage f(field), l(line);
                if (f.isNull() || l.isNull())
                    return out;
                for (int i = 0; i < stages; ++i) {
                    out.images.insert(QStringLiteral("field/%1").arg(i), f);
                    out.images.insert(QStringLiteral("line/%1").arg(i), l);
                }
            } else {
                QList<std::pair<int, WallMaps::Contagion>> maps = QtConcurrent::blockingMapped(mapJobs, [](const MapJob &job) {
                    return std::pair<int, WallMaps::Contagion>(job.index, WallMaps::contagion(job.seed, job.cells));
                });
                for (const auto &[index, map] : std::as_const(maps)) {
                    out.images.insert(QStringLiteral("field/%1").arg(index), map.field);
                    out.images.insert(QStringLiteral("line/%1").arg(index), map.line);
                }
            }
            out.ok = true;
            return out;
        }));
    }

    void loaded(const Loaded &result)
    {
        if (m_phase != Loading)
            return;
        if (!result.ok) {
            giveUp("a picture or a map cannot be read");
            return;
        }
        m_tones = result.tones;
        m_decodeMs = result.decodeMs;
        Q_EMIT prepared();

        m_engine = new QQmlEngine(this);
        auto *pictures = new Pictures; // the engine's from here on
        for (auto it = result.images.constBegin(); it != result.images.constEnd(); ++it)
            pictures->insert(it.key(), it.value());
        m_engine->addImageProvider(QStringLiteral("wallfx"), pictures);
        m_engine->rootContext()->setContextProperty(QStringLiteral("fx"), this);

        m_phase = Showing;
        connect(this, &Transition::stepped, this, [this] {
            for (int i = 0; i < m_stages.size(); ++i)
                push(i);
        });
        for (int i = 0; i < m_stages.size(); ++i) {
            Stage &s = m_stages[i];
            auto *view = new QQuickView(m_engine, nullptr);
            s.view = view;
            view->setFlags(Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
            view->setColor(Qt::transparent);
            view->setResizeMode(QQuickView::SizeRootObjectToView);
            view->setScreen(s.screen);
            view->setGeometry(s.screen->geometry());
            // Above Plasma's desktop, below every window; no keyboard, no
            // pointer (the flag above empties the input region), and no
            // room reserved or respected: it covers the panels' area too,
            // as the wallpaper does.
            auto *layer = LayerShellQt::Window::get(view);
            layer->setLayer(LayerShellQt::Window::LayerBottom);
            layer->setScope(QStringLiteral("lumen-wallfx"));
            layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom
                                                            | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight));
            layer->setExclusiveZone(-1);
            layer->setScreen(s.screen);
            const QColor bg = s.desktop.color;
            view->setInitialProperties({
                {QStringLiteral("index"), i},
                {QStringLiteral("cropOld"), s.oldPlace.crop},
                {QStringLiteral("cropNew"), s.newPlace.crop},
                {QStringLiteral("outOld"), s.oldPlace.outside},
                {QStringLiteral("outNew"), s.newPlace.outside},
                {QStringLiteral("bgOld"), bg},
                {QStringLiteral("bgNew"), bg},
                {QStringLiteral("seed"), QRandomGenerator::global()->bounded(100.0)},
            });
            view->setSource(QUrl(QStringLiteral("qrc:/wallfx/WallFx.qml")));
            if (view->status() != QQuickView::Ready) {
                giveUp("the transition cannot be drawn");
                return;
            }
            s.root = view->rootObject();
            connect(view, &QQuickWindow::sceneGraphError, this, [this] { giveUp("the graphics cannot be set up"); });
            connect(view, &QQuickWindow::frameSwapped, this, [this, i] {
                m_stages[i].busy = false;
                note(i);
                if (m_phase != Showing || m_stages.at(i).drawn) {
                    // Paced by this screen's own refresh.
                    tick();
                    push(i);
                    return;
                }
                m_stages[i].drawn = true;
                for (const Stage &stage : std::as_const(m_stages))
                    if (!stage.drawn)
                        return;
                begin();
            });
            view->show();
        }
        m_watchdog.start(1500);
    }

    void note(int i)
    {
        if (!m_clock.isValid() || (m_phase != Running && m_phase != Holding && m_phase != FadingOut))
            return;
        Stage &s = m_stages[i];
        const qint64 now = m_clock.elapsed();
        if (s.lastSwap >= 0) {
            const qint64 gap = now - s.lastSwap;
            s.worstGap = std::max(s.worstGap, gap);
            const qreal period = 1000.0 / std::max(1.0, s.screen->refreshRate());
            if (gap > period * 1.6 && s.hitches.size() < 12)
                s.hitches << QStringLiteral("%1+%2").arg(s.lastSwap).arg(gap);
        }
        s.lastSwap = now;
        ++s.frames;
    }

    void logPacing() const
    {
        for (const Stage &s : m_stages) {
            if (s.frames < 2)
                continue;
            qInfo().noquote() << QStringLiteral("pacing %1 @%2Hz: %3 frames, worst gap %4 ms, applied at %5 ms, hitches [%6]")
                                     .arg(s.screen->name())
                                     .arg(qRound(s.screen->refreshRate()))
                                     .arg(s.frames)
                                     .arg(s.worstGap)
                                     .arg(m_appliedAt)
                                     .arg(s.hitches.join(QLatin1Char(' ')));
        }
    }

    bool skipped(const QScreen *screen) const
    {
        for (const QString &name : m_options.skip)
            if (!name.isEmpty()
                && (screen->name().compare(name, Qt::CaseInsensitive) == 0 || screen->manufacturer().compare(name, Qt::CaseInsensitive) == 0
                    || screen->model().compare(name, Qt::CaseInsensitive) == 0))
                return true;
        return false;
    }

    // Hands the current time and fade to one screen, unless a frame is
    // still on its way there (frames for pictures are always handed over).
    void push(int i)
    {
        Stage &s = m_stages[i];
        if (!s.root || (s.busy && m_options.framesDir.isEmpty()))
            return;
        if (s.root->property("localT").toReal() == m_t && s.root->property("localFade").toReal() == m_fade)
            return;
        s.busy = true;
        s.root->setProperty("localT", m_t);
        s.root->setProperty("localFade", m_fade);
    }

    // Every screen has drawn its first (still invisible) frame.
    void begin()
    {
        if (m_phase != Showing || m_begun)
            return;
        m_watchdog.stop();
        // Without a graphics card behind it the shader cannot run.
        for (const Stage &s : std::as_const(m_stages)) {
            if (s.view->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
                giveUp("no hardware rendering");
                return;
            }
        }
        if (!m_options.framesDir.isEmpty()) {
            drawFrames();
            return;
        }
        // KWin animates a window that appears (it scales and fades it in,
        // for 200 ms times the animation speed). Ours are still fully
        // transparent, so that plays unseen; fading in during it would show
        // a shrunken ghost of the wallpaper.
        m_begun = true;
        QTimer::singleShot(int(250 * WallPlasma::animationFactor()) + 20, this, [this] {
            if (m_phase != Showing)
                return;
            m_phase = Running;
            m_clock.start();
            m_animating = true;
            Q_EMIT animatingChanged();
            m_backstop.start();
        });
    }

    void apply()
    {
        m_applyAsked = true;
        if (m_options.dry) {
            m_applied = true;
            m_appliedAt = m_clock.isValid() ? m_clock.elapsed() : 0;
            return;
        }
        auto *watcher = new QDBusPendingCallWatcher(
            QDBusConnection::sessionBus().asyncCall(WallPlasma::evaluate(WallPlasma::setScript(m_options.newPath)), 5000), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher] {
            watcher->deleteLater();
            m_applyFailed = watcher->isError();
            if (m_applyFailed)
                qWarning("lumen-wallfx: Plasma did not take the picture: %s", qPrintable(watcher->error().message()));
            m_applied = true;
            m_appliedAt = m_clock.isValid() ? m_clock.elapsed() : 0;
            if (m_phase == Leaving)
                finishLeaving();
            else
                tick();
        });
    }

    // The last frame is up and Plasma knows: wait for it underneath.
    void hold()
    {
        if (m_phase != Running)
            return;
        m_phase = Holding;
        m_animating = false;
        Q_EMIT animatingChanged();
        m_backstop.stop();
        std::fputs("final\n", stdout);
        std::fflush(stdout);
        if (m_applyFailed) {
            // Plasma still shows the old picture: uncovering it now is all
            // that is left to do.
            fadeOut();
            return;
        }
        if (m_options.keep && !m_hurried)
            return;
        const int wait = m_options.dry ? 0 : WallPlasma::handOverMs(m_decodeMs, WallPlasma::animationFactor());
        QTimer::singleShot(std::max<qint64>(0, m_appliedAt + wait - m_clock.elapsed()), this, &Transition::fadeOut);
    }

    void fadeOut()
    {
        if (m_phase != Holding)
            return;
        m_phase = FadingOut;
        m_fadeOutAt = m_clock.elapsed();
        m_animating = true;
        Q_EMIT animatingChanged();
        m_backstop.start();
    }

    // Evenly spaced frames of the whole transition, for looking at it.
    void drawFrames()
    {
        QDir().mkpath(m_options.framesDir);
        m_fade = 1;
        const int n = std::max(2, m_options.frameCount);
        for (int i = 0; i < n; ++i) {
            m_t = qreal(i) / (n - 1);
            Q_EMIT stepped();
            for (int s = 0; s < m_stages.size(); ++s)
                m_stages.at(s).view->grabWindow().save(
                    QStringLiteral("%1/s%2_%3.png").arg(m_options.framesDir).arg(s).arg(i, 3, 10, QLatin1Char('0')));
        }
        leave(0);
    }

    // No effect: the wallpaper changes anyway.
    void giveUp(const char *why)
    {
        if (m_phase == Leaving)
            return;
        if (why)
            qWarning("lumen-wallfx: %s; changing the wallpaper without the transition", why);
        m_watchdog.stop();
        m_backstop.stop();
        m_phase = Leaving;
        for (Stage &s : m_stages) {
            if (s.view)
                s.view->hide();
        }
        if (!m_applyAsked)
            apply();
        if (m_applied)
            finishLeaving();
    }

    void finishLeaving()
    {
        std::fputs("final\n", stdout);
        std::fflush(stdout);
        leave(m_applyFailed ? 1 : 0);
    }

    void leave(int code)
    {
        if (!m_paceLogged) {
            m_paceLogged = true;
            logPacing();
        }
        m_phase = Leaving;
        m_backstop.stop();
        m_watchdog.stop();
        if (m_animating) {
            m_animating = false;
            Q_EMIT animatingChanged();
        }
        // Not from inside a frame of the very windows that are going away.
        QMetaObject::invokeMethod(this, [this, code] {
            for (Stage &s : m_stages) {
                delete s.view;
                s.view = nullptr;
            }
            delete m_engine;
            m_engine = nullptr;
            QCoreApplication::exit(code);
        }, Qt::QueuedConnection);
    }

    Options m_options;
    Phase m_phase = Idle;
    QList<Stage> m_stages;
    QQmlEngine *m_engine = nullptr;
    WallMaps::Tones m_tones;
    bool m_outline = false;
    int m_duration = ContagionMs;
    int m_decodeMs = 0;
    QElapsedTimer m_clock;
    QTimer m_backstop; // keeps time moving when no screen draws (they are off)
    QTimer m_watchdog;
    qreal m_t = 0;
    qreal m_fade = 0;
    bool m_animating = false;
    bool m_begun = false;
    bool m_applyAsked = false;
    bool m_applied = false;
    bool m_applyFailed = false;
    qint64 m_appliedAt = 0;
    bool m_paceLogged = false;
    qint64 m_fadeOutAt = 0;
    bool m_hurried = false;
    qint64 m_hurryAt = -1;
    qreal m_hurryFrom = 0;
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("lumen-wallfx"));
    app.setDesktopFileName(QStringLiteral("io.github.lumen"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Changes Plasma's wallpaper with an animated transition (started by Lumen)."));
    parser.addHelpOption();
    const QCommandLineOption newImage(QStringLiteral("new"), QStringLiteral("The wallpaper to change to."), QStringLiteral("image"));
    const QCommandLineOption field(QStringLiteral("field"), QStringLiteral("Its outline map (…-field.png)."), QStringLiteral("map"));
    const QCommandLineOption line(QStringLiteral("line"), QStringLiteral("Its outline map (…-line.png)."), QStringLiteral("map"));
    const QCommandLineOption dry(QStringLiteral("dry"), QStringLiteral("For tests: leave Plasma alone; start from --old."));
    const QCommandLineOption oldImage(QStringLiteral("old"), QStringLiteral("With --dry: the picture to start from."), QStringLiteral("image"));
    const QCommandLineOption fill(QStringLiteral("fill"), QStringLiteral("With --dry: Plasma's fill mode (0–6, 2 crops)."), QStringLiteral("mode"),
                                  QStringLiteral("2"));
    const QCommandLineOption keep(QStringLiteral("keep"), QStringLiteral("With --dry: stay on the last frame until \"finish\" arrives on stdin."));
    const QCommandLineOption frames(QStringLiteral("frames"), QStringLiteral("For tests: draw evenly spaced frames into FOLDER and leave."),
                                    QStringLiteral("folder"));
    const QCommandLineOption frameCount(QStringLiteral("frame-count"), QStringLiteral("With --frames: how many."), QStringLiteral("n"), QStringLiteral("48"));
    const QCommandLineOption duration(QStringLiteral("duration"), QStringLiteral("For tests: the transition's length in ms."), QStringLiteral("ms"));
    const QCommandLineOption skip(QStringLiteral("skip"), QStringLiteral("Leave this screen out (connector name, maker or model); repeatable."),
                                  QStringLiteral("screen"));
    parser.addOptions({newImage, field, line, dry, oldImage, fill, keep, frames, frameCount, duration, skip});
    parser.process(app);
    if (!parser.isSet(newImage) || (parser.isSet(dry) && !parser.isSet(oldImage))) {
        std::fputs(qPrintable(parser.helpText()), stderr);
        return 2;
    }

    Transition::Options options;
    options.newPath = parser.value(newImage);
    options.field = parser.value(field);
    options.line = parser.value(line);
    options.dry = parser.isSet(dry);
    options.oldPath = parser.value(oldImage);
    options.fillMode = parser.value(fill).toInt();
    options.keep = options.dry && parser.isSet(keep);
    options.framesDir = parser.value(frames);
    options.frameCount = parser.value(frameCount).toInt();
    options.duration = parser.value(duration).toInt();
    options.skip = parser.values(skip);
    Transition transition(options);

    // "finish" from Lumen. A closed stdin just stops the listening.
    QSocketNotifier input(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&input, &QSocketNotifier::activated, &app, [&input, &transition] {
        char buffer[64];
        const ssize_t n = ::read(STDIN_FILENO, buffer, sizeof buffer);
        if (n <= 0) {
            input.setEnabled(false);
            return;
        }
        if (QByteArray(buffer, int(n)).contains("finish"))
            transition.hurry();
    });

    QTimer::singleShot(0, &transition, &Transition::start);
    return app.exec();
}

#include "main.moc"
