#include "fuzzy.h"
#include "launcher.h"
#include "outputview.h"
#include "settingswidgets.h"
#include "wallpapermaps.h"
#include "wallpapers.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QImageReader>
#include <QProcess>
#include <QPushButton>
#include <QThreadPool>
#include <QtConcurrent>

namespace
{

constexpr int ThumbnailWidth = 720;

// "wallhaven-13gpo3_2560x1440" → "wallhaven 13gpo3 2560x1440"
QString displayName(const QString &path)
{
    QString name = QFileInfo(path).completeBaseName();
    name.replace(u'_', u' ').replace(u'-', u' ');
    return name.simplified();
}

struct OutlineCount {
    int outline = 0, none = 0, unknown = 0;
};
OutlineCount countOutlines(const QStringList &paths)
{
    OutlineCount count;
    for (const QString &path : paths) {
        switch (WallMaps::subject(path)) {
        case WallMaps::Subject::Outline:
            ++count.outline;
            break;
        case WallMaps::Subject::None:
            ++count.none;
            break;
        case WallMaps::Subject::Unknown:
            ++count.unknown;
            break;
        }
    }
    return count;
}

QString outlineStatus()
{
    if (!Wallpapers::outlinesReady())
        return QObject::tr("Cuts the subject out of each wallpaper, for the outline transition (downloads about 1 GB)");
    const OutlineCount c = countOutlines(Wallpapers::instance()->wallpapers());
    QString text = QObject::tr("Ready: %1 with an outline, %2 without a clear subject").arg(c.outline).arg(c.none);
    if (c.unknown > 0)
        text += QObject::tr(", %1 still to prepare").arg(c.unknown);
    return text;
}

} // namespace

WallpaperSource::WallpaperSource(Launcher *launcher, bool browser)
    : Source(launcher)
    , m_browser(browser)
{
}

QString WallpaperSource::thumbnail(const QString &image)
{
    const QString key = WallMaps::key(image);
    return key.isEmpty() ? QString() : WallMaps::cacheDir() + QStringLiteral("/thumbs/") + key + QStringLiteral(".jpg");
}

void WallpaperSource::sessionStarted()
{
    if (m_browser)
        makeThumbnails();
}

void WallpaperSource::makeThumbnails()
{
    if (m_thumbing)
        return;
    QList<std::pair<QString, QString>> missing;
    for (const QString &path : Wallpapers::instance()->wallpapers()) {
        const QString thumb = thumbnail(path);
        if (!thumb.isEmpty() && !QFile::exists(thumb))
            missing << std::pair(path, thumb);
    }
    if (missing.isEmpty())
        return;
    m_thumbing = true;
    QDir().mkpath(WallMaps::cacheDir() + QStringLiteral("/thumbs"));
    auto *watcher = new QFutureWatcher<void>(this);
    connect(watcher, &QFutureWatcher<void>::finished, this, [this, watcher] {
        watcher->deleteLater();
        m_thumbing = false;
        if (launcher()->currentSource() == this)
            query(m_query);
    });
    // A few at a time, on threads of their own: the largest pictures take
    // seconds each, and the search must stay quick meanwhile.
    watcher->setFuture(QtConcurrent::run([missing] {
        QThreadPool pool;
        pool.setMaxThreadCount(4);
        QImageReader::setAllocationLimit(2048);
        for (const auto &[path, thumb] : missing) {
            pool.start([path, thumb] {
                QImageReader reader(path);
                reader.setAutoTransform(true);
                const QSize size = reader.size();
                if (size.width() > ThumbnailWidth)
                    reader.setScaledSize(size.scaled(ThumbnailWidth, 10000, Qt::KeepAspectRatio));
                const QImage image = reader.read();
                if (!image.isNull() && image.save(thumb + QStringLiteral(".part"), "JPG", 86))
                    QFile::rename(thumb + QStringLiteral(".part"), thumb);
            });
        }
        pool.waitForDone();
    }));
}

QList<Item> WallpaperSource::pictureItems(const QString &text, qreal baseScore) const
{
    QList<Item> items;
    Wallpapers *wallpapers = Wallpapers::instance();
    const QString current = wallpapers->currentWallpaper();
    const Wallpapers::Settings settings = Wallpapers::settings();
    int order = 0;
    for (const QString &path : wallpapers->wallpapers()) {
        const QString name = displayName(path);
        const qreal match = text.isEmpty() ? 1 : std::max(fuzzyScore(text, name), fuzzyScore(text, QFileInfo(path).fileName()));
        if (match <= 0)
            continue;
        const QString file = QFileInfo(path).fileName();
        const bool excluded = settings.noOutline.contains(file);
        Item item;
        item.id = QStringLiteral("wallpaper:") + file;
        item.title = tr("Wallpaper: %1").arg(name);
        const WallMaps::Subject subject = WallMaps::subject(path);
        item.subtitle = settings.transition == QLatin1String("none") ? tr("Changes without a transition")
            : subject == WallMaps::Subject::Outline && !excluded && settings.transition == QLatin1String("outline") ? tr("Comes in outline first")
            : subject == WallMaps::Subject::Unknown && settings.transition == QLatin1String("outline") && Wallpapers::outlinesReady()
                ? tr("Comes in as pixel colonies (its outline is not prepared yet)")
                : tr("Comes in as pixel colonies");
        item.kind = path == current ? tr("Current") : tr("Wallpaper");
        const QString thumb = thumbnail(path);
        if (QFile::exists(thumb)) {
            item.icon = QIcon(thumb);
            item.previewImage = thumb;
        } else {
            item.icon = QIcon::fromTheme(QStringLiteral("image-x-generic"));
        }
        item.filePath = path;
        item.score = baseScore + (text.isEmpty() ? 0 : match / 100) - order++ * 0.001;
        Launcher *l = launcher();
        item.actions << Action{tr("Set as Wallpaper"), {}, {}, [wallpapers, path] { wallpapers->set(path); }};
        if (subject == WallMaps::Subject::Outline) {
            auto self = const_cast<WallpaperSource *>(this);
            item.actions << Action{excluded ? tr("Draw Its Outline Again") : tr("Never Draw Its Outline"), {}, {}, [self, l, file, excluded] {
                Wallpapers::Settings s = Wallpapers::settings();
                if (excluded)
                    s.noOutline.removeAll(file);
                else
                    s.noOutline << file;
                Wallpapers::save(s);
                if (l->currentSource() == self)
                    self->query(self->m_query);
            }, true};
        }
        items << item;
    }
    return items;
}

void WallpaperSource::query(const QString &text)
{
    m_query = text;
    const QString q = text.trimmed();
    if (m_browser) {
        Q_EMIT resultsReady(pictureItems(q, 1000));
        return;
    }
    QList<Item> items;
    if (q.isEmpty()) {
        Q_EMIT resultsReady(items);
        return;
    }
    Launcher *l = launcher();
    Wallpapers *wallpapers = Wallpapers::instance();
    auto command = [&items, &q](const QString &id, const QString &title, const QString &subtitle, const QString &icon,
                                const QStringList &words, const Action &action) {
        qreal score = fuzzyScore(q, title);
        for (const QString &word : words)
            score = std::max(score, fuzzyScore(q, word) - 5);
        if (score < 40)
            return;
        Item item;
        item.id = QStringLiteral("lumen:") + id;
        item.title = title;
        item.subtitle = subtitle;
        item.kind = QObject::tr("Command");
        item.icon = QIcon::fromTheme(icon);
        item.score = score;
        item.actions << action;
        items << item;
    };
    const QStringList words{QStringLiteral("wallpaper"), QStringLiteral("background"), QStringLiteral("desktop picture")};
    command(QStringLiteral("wallpaper-next"), tr("Next Wallpaper"), tr("Another picture from %1").arg(QDir(Wallpapers::settings().folder).dirName()),
            QStringLiteral("go-next"), words, {tr("Change"), {}, {}, [wallpapers] { wallpapers->next(); }});
    command(QStringLiteral("wallpaper-previous"), tr("Previous Wallpaper"), tr("Back to the picture before this one"), QStringLiteral("go-previous"),
            words, {tr("Change"), {}, {}, [wallpapers] { wallpapers->previous(); }});
    command(QStringLiteral("wallpapers"), tr("Wallpapers"), tr("Choose a picture, with previews"), QStringLiteral("preferences-desktop-wallpaper"), words,
            {tr("Open"), {}, {}, [l] { l->pushView(new WallpaperSource(l, true)); }, true});
    auto self = this;
    command(QStringLiteral("wallpaper-outlines"), tr("Set Up Wallpaper Outlines"), outlineStatus(), QStringLiteral("draw-path"),
            {QStringLiteral("wallpaper outline"), QStringLiteral("wallpaper transition")},
            {tr("Set Up"), {}, {}, [self] { self->setUpOutlines(); }, true});
    // "wallpaper <name>" goes straight to a picture.
    for (const QString &prefix : {QStringLiteral("wallpaper "), QStringLiteral("wallpaper: ")}) {
        if (q.startsWith(prefix, Qt::CaseInsensitive) && q.size() > prefix.size()) {
            items << pictureItems(q.mid(prefix.size()).trimmed(), 50);
            break;
        }
    }
    Q_EMIT resultsReady(items);
}

void WallpaperSource::setUpOutlines()
{
    Launcher *l = launcher();
    auto *view = new OutputView(l, tr("Wallpaper Outlines"), QStringLiteral("draw-path"));
    const QString script = Wallpapers::cutoutScript();
    if (script.isEmpty()) {
        view->setText(tr("The helper share/lumen/wallfx-cutout.py is not installed."));
        l->pushView(view);
        return;
    }
    // Leaving the view stops it; what was installed stays, so running it
    // again carries on.
    auto *setup = new QProcess(Wallpapers::instance());
    view->follow(setup);
    l->pushView(view);
    connect(setup, &QProcess::finished, Wallpapers::instance(), [setup] {
        setup->deleteLater();
        Wallpapers::instance()->settingsChanged();
    });
    setup->start(QStringLiteral("python3"), {script, QStringLiteral("setup")});
}

// ------------------------------------------------------------- settings

void WallpaperSettings::addTo(QFormLayout *form, QWidget *page)
{
    using SettingsUi::heading;
    using SettingsUi::note;
    form->addRow(heading(QObject::tr("Wallpapers")));

    auto *folder = new PathLabel(page);
    folder->setObjectName(QStringLiteral("wallpaper-folder"));
    folder->setPath(Wallpapers::settings().folder);
    auto *choose = new QPushButton(QIcon::fromTheme(QStringLiteral("folder-pictures")), QObject::tr("Choose Folder…"), page);
    QObject::connect(choose, &QPushButton::clicked, page, [page, folder] {
        Wallpapers::Settings s = Wallpapers::settings();
        const QString chosen = QFileDialog::getExistingDirectory(page, QObject::tr("Folder of wallpapers"), s.folder);
        if (chosen.isEmpty())
            return;
        s.folder = chosen;
        Wallpapers::save(s);
        folder->setPath(chosen);
        Wallpapers::instance()->settingsChanged();
    });
    auto *folderRow = new QHBoxLayout;
    folderRow->setSpacing(8);
    folderRow->addWidget(folder, 1);
    folderRow->addWidget(choose);
    form->addRow(QObject::tr("Folder:"), folderRow);

    auto check = [page](const QString &name, const QString &text, bool on, std::function<void(Wallpapers::Settings &, bool)> store) {
        auto *box = new QCheckBox(text, page);
        box->setObjectName(name);
        box->setChecked(on);
        QObject::connect(box, &QCheckBox::toggled, page, [store, name](bool checked) {
            Wallpapers::Settings s = Wallpapers::settings();
            store(s, checked);
            Wallpapers::save(s);
            Wallpapers::instance()->settingsChanged(name == QLatin1String("wallpaper-shortcut"));
        });
        return box;
    };
    const Wallpapers::Settings s = Wallpapers::settings();
    form->addRow(QObject::tr("Change it:"), check(QStringLiteral("wallpaper-login"), QObject::tr("When I log in"), s.onLogin,
                                                  [](Wallpapers::Settings &v, bool on) { v.onLogin = on; }));
    form->addRow(QString(), check(QStringLiteral("wallpaper-wake"), QObject::tr("When the computer wakes from sleep"), s.onWake,
                                  [](Wallpapers::Settings &v, bool on) { v.onWake = on; }));
    form->addRow(QString(), check(QStringLiteral("wallpaper-shortcut"), QObject::tr("With the Menu key"), s.menuKey,
                                  [](Wallpapers::Settings &v, bool on) { v.menuKey = on; }));
    form->addRow(QString(), note(Wallpapers::instance()->shortcutTaken()
                                     ? QObject::tr("The Menu key is used by another global shortcut, so “Next Wallpaper” has no key yet: "
                                                   "give it one in System Settings → Keyboard → Shortcuts → Lumen.")
                                     : QObject::tr("The key can be changed in System Settings → Keyboard → Shortcuts → Lumen → Next Wallpaper.")));
    form->addRow(QObject::tr("Lock screen:"), check(QStringLiteral("wallpaper-lock"), QObject::tr("Show the same picture"), s.lockScreen,
                                                    [](Wallpapers::Settings &v, bool on) { v.lockScreen = on; }));

    auto *transition = new QComboBox(page);
    transition->setObjectName(QStringLiteral("wallpaper-transition"));
    transition->addItem(QObject::tr("The subject’s outline first, where there is one"), QStringLiteral("outline"));
    transition->addItem(QObject::tr("Pixel colonies"), QStringLiteral("contagion"));
    transition->addItem(QObject::tr("None"), QStringLiteral("none"));
    transition->setCurrentIndex(std::max(0, transition->findData(s.transition)));
    QObject::connect(transition, &QComboBox::currentIndexChanged, page, [transition] {
        Wallpapers::Settings v = Wallpapers::settings();
        v.transition = transition->currentData().toString();
        Wallpapers::save(v);
        Wallpapers::instance()->settingsChanged();
    });
    form->addRow(QObject::tr("Transition:"), transition);
    form->addRow(QString(), note(QObject::tr("A wallpaper with a clear subject has its outline drawn first, and the rest of the picture grows out "
                                             "of it; the others spread in as pixel colonies. The outlines are prepared in the background once "
                                             "“Set Up Wallpaper Outlines” has been run from Lumen (it downloads about 1 GB).")));
}
