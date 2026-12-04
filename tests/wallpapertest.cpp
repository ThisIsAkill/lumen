// Wallpaper rotation: the shuffle bag, the triggers, what Plasma is told,
// where a picture lands on a screen, and the transition's maps.

#include "wallpapermaps.h"
#include "wallpaperplasma.h"
#include "wallpapers.h"

#include <KConfig>
#include <KConfigGroup>

#include <QApplication>
#include <QCryptographicHash>
#include <QProcess>
#include <QRandomGenerator>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace
{

void touch(const QString &path, const QByteArray &content = "x")
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(content);
}

QStringList pictures(const QString &folder, int count)
{
    QStringList paths;
    QDir().mkpath(folder);
    for (int i = 0; i < count; ++i) {
        paths << QStringLiteral("%1/p%2.png").arg(folder).arg(i);
        touch(paths.last());
    }
    return paths;
}

bool close(float a, double b)
{
    return std::abs(a - b) < 1e-4;
}

} // namespace

class WallpaperTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // ------------------------------------------------------ the bag

    void everyPictureOncePerRound()
    {
        const QStringList all{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d"), QStringLiteral("e")};
        QRandomGenerator random(7);
        WallRotation::State state;
        QString last;
        for (int round = 0; round < 40; ++round) {
            QSet<QString> seen;
            for (int i = 0; i < all.size(); ++i) {
                const QString pick = WallRotation::next(state, all, random);
                QVERIFY(all.contains(pick));
                QVERIFY2(pick != last, "the picture on screen came up again");
                QVERIFY2(!seen.contains(pick), "a picture came up twice in one round");
                seen << pick;
                last = pick;
                QCOMPARE(state.current, pick);
            }
        }
    }

    void bagFollowsTheFolder()
    {
        QRandomGenerator random(3);
        WallRotation::State state;
        QStringList all{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")};
        const QString first = WallRotation::next(state, all, random);
        // A new picture comes up within the round it arrived in…
        all << QStringLiteral("new");
        QSet<QString> rest;
        for (int i = 0; i < 3; ++i)
            rest << WallRotation::next(state, all, random);
        QVERIFY(rest.contains(QStringLiteral("new")));
        QVERIFY(!rest.contains(first));
        // …and one that left the folder never does again.
        all.removeAll(QStringLiteral("a"));
        for (int i = 0; i < 30; ++i)
            QVERIFY(WallRotation::next(state, all, random) != QLatin1String("a"));
        // One picture: that one. None: nothing.
        QCOMPARE(WallRotation::next(state, {QStringLiteral("only")}, random), QStringLiteral("only"));
        QCOMPARE(WallRotation::next(state, {QStringLiteral("only")}, random), QStringLiteral("only"));
        QCOMPARE(WallRotation::next(state, {}, random), QString());
    }

    void previousGoesBack()
    {
        QRandomGenerator random(11);
        WallRotation::State state;
        const QStringList all{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"), QStringLiteral("d")};
        const QString one = WallRotation::next(state, all, random);
        const QString two = WallRotation::next(state, all, random);
        const QString three = WallRotation::next(state, all, random);
        QCOMPARE(WallRotation::previous(state, all), two);
        QCOMPARE(state.current, two);
        // A picture that is gone is skipped.
        Q_UNUSED(three);
        QStringList fewer = all;
        fewer.removeAll(one);
        QCOMPARE(WallRotation::previous(state, fewer), QString());
        QCOMPARE(state.current, two);
    }

    void stateIsKept()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("state/lumen/wallpapers.json"));
        WallRotation::State state;
        state.current = QStringLiteral("/p/b.png");
        state.shown = {QStringLiteral("/p/a.png"), QStringLiteral("/p/b.png")};
        state.history = {QStringLiteral("/p/a.png")};
        state.login = QStringLiteral("boot/1/2");
        QVERIFY(WallRotation::save(file, state));
        const WallRotation::State read = WallRotation::load(file);
        QCOMPARE(read.current, state.current);
        QCOMPARE(read.shown, state.shown);
        QCOMPARE(read.history, state.history);
        QCOMPARE(read.login, state.login);
        QCOMPARE(WallRotation::load(dir.filePath(QStringLiteral("missing.json"))).current, QString());
    }

    void folderListsPictures()
    {
        QTemporaryDir dir;
        touch(dir.filePath(QStringLiteral("b.JPG")));
        touch(dir.filePath(QStringLiteral("a.png")));
        touch(dir.filePath(QStringLiteral("notes.txt")));
        QDir(dir.path()).mkpath(QStringLiteral("sub.png"));
        touch(dir.filePath(QStringLiteral("sub.png/inner.png")));
        QCOMPARE(WallRotation::list(dir.path()), (QStringList{dir.filePath(QStringLiteral("a.png")), dir.filePath(QStringLiteral("b.JPG"))}));
        QCOMPARE(WallRotation::list(dir.filePath(QStringLiteral("nowhere"))), QStringList());
    }

    // ----------------------------------------------------- triggers

    void triggersFollowTheSettings()
    {
        QTemporaryDir dir;
        const QStringList all = pictures(dir.filePath(QStringLiteral("walls")), 4);
        Wallpapers::Settings settings = Wallpapers::settings();
        QCOMPARE(settings.folder, Wallpapers::defaultFolder());
        QVERIFY(settings.onLogin && settings.onWake && settings.menuKey && settings.lockScreen);
        QCOMPARE(settings.transition, QStringLiteral("outline"));
        settings.folder = dir.filePath(QStringLiteral("walls"));
        Wallpapers::save(settings);

        Wallpapers wallpapers;
        wallpapers.setStateFile(dir.filePath(QStringLiteral("state.json")));
        wallpapers.setWakeDelay(0);
        QStringList changes;
        wallpapers.setChanger([&changes](const QString &path) { changes << path; });
        QCOMPARE(wallpapers.wallpapers(), all);

        using Trigger = Wallpapers::Trigger;
        for (Trigger trigger : {Trigger::Login, Trigger::Wake, Trigger::Shortcut, Trigger::Command}) {
            changes.clear();
            wallpapers.fire(trigger);
            QCOMPARE(changes.size(), 1);
            QVERIFY(all.contains(changes.first()));
            QCOMPARE(wallpapers.currentWallpaper(), changes.first());
        }

        // Each can be switched off; a command always works.
        settings.onLogin = settings.onWake = settings.menuKey = false;
        Wallpapers::save(settings);
        QVERIFY(!Wallpapers::enabled(Trigger::Login, settings));
        QVERIFY(!Wallpapers::enabled(Trigger::Wake, settings));
        QVERIFY(!Wallpapers::enabled(Trigger::Shortcut, settings));
        QVERIFY(Wallpapers::enabled(Trigger::Command, settings));
        changes.clear();
        wallpapers.fire(Trigger::Login);
        wallpapers.fire(Trigger::Wake);
        wallpapers.fire(Trigger::Shortcut);
        wallpapers.sleepChanged(false);
        QTest::qWait(30);
        QCOMPARE(changes.size(), 0);
        wallpapers.fire(Trigger::Command);
        QCOMPARE(changes.size(), 1);

        // logind: nothing on the way into sleep, a change on the way out.
        settings.onWake = true;
        Wallpapers::save(settings);
        changes.clear();
        wallpapers.sleepChanged(true);
        QTest::qWait(30);
        QCOMPARE(changes.size(), 0);
        wallpapers.sleepChanged(false);
        QTRY_COMPARE(changes.size(), 1);

        // Next, previous, and a chosen picture.
        const QString before = wallpapers.currentWallpaper();
        wallpapers.next();
        QVERIFY(wallpapers.currentWallpaper() != before);
        wallpapers.previous();
        QCOMPARE(wallpapers.currentWallpaper(), before);
        QCOMPARE(changes.last(), before);
        QVERIFY(wallpapers.set(all.at(2)));
        QCOMPARE(wallpapers.currentWallpaper(), all.at(2));
        QVERIFY(!wallpapers.set(dir.filePath(QStringLiteral("walls/missing.png"))));
        QCOMPARE(wallpapers.currentWallpaper(), all.at(2));

        // The settings survive a round trip.
        settings.transition = QStringLiteral("contagion");
        settings.lockScreen = false;
        settings.noOutline = {QStringLiteral("p1.png")};
        Wallpapers::save(settings);
        const Wallpapers::Settings read = Wallpapers::settings();
        QCOMPARE(read.folder, settings.folder);
        QCOMPARE(read.transition, QStringLiteral("contagion"));
        QVERIFY(!read.lockScreen && !read.onLogin && read.onWake && !read.menuKey);
        QCOMPARE(read.noOutline, settings.noOutline);
    }

    void commandsAreOffered()
    {
        QTemporaryDir dir;
        pictures(dir.filePath(QStringLiteral("walls")), 3);
        Wallpapers::Settings settings = Wallpapers::settings();
        settings.folder = dir.filePath(QStringLiteral("walls"));
        Wallpapers::save(settings);

        WallpaperSource source(nullptr);
        QList<Item> items;
        connect(&source, &Source::resultsReady, this, [&items](const QList<Item> &found) { items = found; });
        auto titles = [&items] {
            QStringList list;
            for (const Item &item : items)
                list << item.title;
            return list;
        };
        source.query(QStringLiteral("next wallpaper"));
        QVERIFY(titles().contains(QStringLiteral("Next Wallpaper")));
        source.query(QStringLiteral("wallpaper"));
        for (const QString &title : {QStringLiteral("Next Wallpaper"), QStringLiteral("Previous Wallpaper"), QStringLiteral("Wallpapers"),
                                     QStringLiteral("Set Up Wallpaper Outlines")})
            QVERIFY2(titles().contains(title), qPrintable(title));
        source.query(QStringLiteral("wallpaper p1"));
        QVERIFY(titles().contains(QStringLiteral("Wallpaper: p1")));
        QVERIFY(!titles().contains(QStringLiteral("Wallpaper: p2")));
        source.query(QStringLiteral("firefox"));
        QVERIFY(items.isEmpty());
        source.query(QString());
        QVERIFY(items.isEmpty());

        // The browser lists every picture, and filters by name.
        WallpaperSource browser(nullptr, true);
        connect(&browser, &Source::resultsReady, this, [&items](const QList<Item> &found) { items = found; });
        browser.query(QString());
        QCOMPARE(titles(), (QStringList{QStringLiteral("Wallpaper: p0"), QStringLiteral("Wallpaper: p1"), QStringLiteral("Wallpaper: p2")}));
        QCOMPARE(items.first().filePath, dir.filePath(QStringLiteral("walls/p0.png")));
        browser.query(QStringLiteral("p2"));
        QCOMPARE(titles(), QStringList{QStringLiteral("Wallpaper: p2")});
    }

    // ------------------------------------------------------- Plasma

    void scriptSetsOnlyThePicture()
    {
        const QString script = WallPlasma::setScript(QStringLiteral("/home/me/Pictures/Wall papers/a \"b\".png"));
        QVERIFY(script.contains(QStringLiteral("desktops()")));
        QVERIFY(script.contains(QStringLiteral("d.currentConfigGroup = [\"Wallpaper\", \"org.kde.image\", \"General\"];")));
        QVERIFY(script.contains(QStringLiteral("d.writeConfig(\"Image\", \"file:///home/me/Pictures/Wall%20papers/a%20%22b%22.png\");")));
        QVERIFY(script.contains(QStringLiteral("d.wallpaperPlugin = \"org.kde.image\"")));
        // The fill mode and the background colour stay the user's.
        QVERIFY(!script.contains(QStringLiteral("FillMode")));
        QVERIFY(!script.contains(QStringLiteral("Color")));
        QCOMPARE(script.count(QStringLiteral("writeConfig")), 1);

        const QDBusMessage call = WallPlasma::evaluate(script);
        QCOMPARE(call.service(), QStringLiteral("org.kde.plasmashell"));
        QCOMPARE(call.path(), QStringLiteral("/PlasmaShell"));
        QCOMPARE(call.interface(), QStringLiteral("org.kde.PlasmaShell"));
        QCOMPARE(call.member(), QStringLiteral("evaluateScript"));
        QCOMPARE(call.arguments(), QVariantList{script});
    }

    void queryIsUnderstood()
    {
        const QString script = WallPlasma::queryScript();
        for (const QString &part : {QStringLiteral("screenGeometry(d.screen)"), QStringLiteral("readConfig(\"FillMode\")"),
                                    QStringLiteral("readConfig(\"Image\")"), QStringLiteral("readConfig(\"Color\")")})
            QVERIFY2(script.contains(part), qPrintable(part));
        QVERIFY(!script.contains(QStringLiteral("writeConfig")));

        const QList<WallPlasma::Desktop> desktops = WallPlasma::parseQuery(
            QStringLiteral("0\torg.kde.image\t0,0,2560,1440\t\t\t\n"
                           "1\torg.kde.image\t2560,0,1920,1080\t1\t10,20,30\tfile:///home/me/a b.png\n"
                           "-1\torg.kde.slideshow\t0,0,0,0\t6\t#ff8000\t/usr/share/wallpapers/Next/\n"
                           "nonsense\n"));
        QCOMPARE(desktops.size(), 3);
        QCOMPARE(desktops.at(0).screen, 0);
        QCOMPARE(desktops.at(0).geometry, QRect(0, 0, 2560, 1440));
        QCOMPARE(desktops.at(0).fillMode, int(WallPlasma::Crop)); // Plasma's default
        QCOMPARE(desktops.at(0).color, QColor(Qt::black));
        QCOMPARE(desktops.at(0).image, QString());
        QCOMPARE(desktops.at(1).geometry, QRect(2560, 0, 1920, 1080));
        QCOMPARE(desktops.at(1).fillMode, int(WallPlasma::Fit));
        QCOMPARE(desktops.at(1).color, QColor(10, 20, 30));
        QCOMPARE(desktops.at(1).image, QStringLiteral("file:///home/me/a b.png"));
        QCOMPARE(desktops.at(2).screen, -1);
        QCOMPARE(desktops.at(2).plugin, QStringLiteral("org.kde.slideshow"));
        QCOMPARE(desktops.at(2).fillMode, int(WallPlasma::Pad));
        QCOMPARE(desktops.at(2).color, QColor(255, 128, 0));
    }

    void picturesAreResolved()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("a b.png"));
        touch(file);
        QCOMPARE(WallPlasma::resolveImage(QUrl::fromLocalFile(file).toString(), {1920, 1080}, false), file);
        QCOMPARE(WallPlasma::resolveImage(file, {1920, 1080}, false), file);
        QCOMPARE(WallPlasma::resolveImage(dir.filePath(QStringLiteral("gone.png")), {1920, 1080}, false), QString());
        // A package: the picture closest to the screen's shape, then size.
        const QString package = dir.filePath(QStringLiteral("Pack"));
        QDir().mkpath(package + QStringLiteral("/contents/images"));
        QDir().mkpath(package + QStringLiteral("/contents/images_dark"));
        for (const char *name : {"1024x768.png", "1920x1080.png", "5120x2880.png", "1080x1920.png"})
            touch(package + QStringLiteral("/contents/images/") + QLatin1String(name));
        touch(package + QStringLiteral("/contents/images_dark/5120x2880.png"));
        QCOMPARE(WallPlasma::resolveImage(package, {1920, 1080}, false), package + QStringLiteral("/contents/images/1920x1080.png"));
        QCOMPARE(WallPlasma::resolveImage(package, {3840, 2160}, false), package + QStringLiteral("/contents/images/5120x2880.png"));
        QCOMPARE(WallPlasma::resolveImage(package, {1080, 1920}, false), package + QStringLiteral("/contents/images/1080x1920.png"));
        QCOMPARE(WallPlasma::resolveImage(package, {1920, 1080}, true), package + QStringLiteral("/contents/images_dark/5120x2880.png"));
    }

    void fillModeGeometry()
    {
        using namespace WallPlasma;
        // The same shape as the screen: all of it, decoded at the screen's size.
        Placement p = place({2560, 1440}, {1920, 1080}, 1, Crop);
        QCOMPARE(p.decode, QSize(1920, 1080));
        QCOMPARE(p.crop, QVector4D(0, 0, 1, 1));
        QCOMPARE(p.outside, 0);
        // Wider than the screen: full height, the sides cut off evenly.
        p = place({3840, 1600}, {1920, 1080}, 1, Crop);
        QCOMPARE(p.decode, QSize(2592, 1080));
        QVERIFY(close(p.crop.z(), 1920.0 / 2592) && close(p.crop.w(), 1));
        QVERIFY(close(p.crop.x(), (1 - 1920.0 / 2592) / 2) && close(p.crop.y(), 0));
        // Taller: full width, top and bottom cut off.
        p = place({2000, 2000}, {1920, 1080}, 1, Crop);
        QCOMPARE(p.decode, QSize(1920, 1920));
        QVERIFY(close(p.crop.x(), 0) && close(p.crop.z(), 1));
        QVERIFY(close(p.crop.w(), 1080.0 / 1920) && close(p.crop.y(), (1 - 1080.0 / 1920) / 2));
        // Fractional scaling: 1536 x 864 logical at 1.25 is 1920 x 1080 pixels.
        p = place({2560, 1440}, {1536, 864}, 1.25, Crop);
        QCOMPARE(p.decode, QSize(1920, 1080));
        QCOMPARE(p.crop, QVector4D(0, 0, 1, 1));
        p = place({2560, 1440}, {2560, 1440}, 1.5, Crop); // 3840 x 2160 pixels
        QCOMPARE(p.decode, QSize(2560, 1440)); // never decoded larger than the file
        QCOMPARE(p.crop, QVector4D(0, 0, 1, 1));
        // The crop does not depend on the scale, only on the shapes.
        QCOMPARE(place({3840, 1600}, {960, 540}, 2, Crop).crop, place({3840, 1600}, {1920, 1080}, 1, Crop).crop);

        // Stretched: all of the picture, whatever its shape.
        p = place({1000, 1000}, {1920, 1080}, 1, Stretch);
        QCOMPARE(p.crop, QVector4D(0, 0, 1, 1));
        QCOMPARE(p.outside, 0);
        // Fitted: the whole picture, bars of the background colour beside it.
        p = place({2000, 2000}, {1920, 1080}, 1, Fit);
        QCOMPARE(p.decode, QSize(1080, 1080));
        QCOMPARE(p.outside, 1);
        QVERIFY(close(p.crop.z(), 1920.0 / 1080) && close(p.crop.w(), 1));
        QVERIFY(close(p.crop.x(), (1 - 1920.0 / 1080) / 2) && close(p.crop.y(), 0));
        // Centred: one picture pixel per logical pixel.
        p = place({960, 540}, {1920, 1080}, 1, Pad);
        QCOMPARE(p.decode, QSize(960, 540));
        QCOMPARE(p.outside, 1);
        QVERIFY(close(p.crop.z(), 2) && close(p.crop.w(), 2) && close(p.crop.x(), -0.5) && close(p.crop.y(), -0.5));
        // Tiled: from the top left corner, repeating.
        p = place({960, 540}, {1920, 1080}, 1, Tile);
        QCOMPARE(p.outside, 2);
        QCOMPARE(p.crop, QVector4D(0, 0, 2, 2));
        // Nothing to place: nothing breaks.
        QCOMPARE(place({}, {1920, 1080}, 1, Crop).crop, QVector4D(0, 0, 1, 1));
    }

    void handOverWaitsForPlasma()
    {
        // Plasma's own cross-fade is 1000 ms at the default speed.
        QCOMPARE(WallPlasma::handOverMs(0, 1), 1250);
        QCOMPARE(WallPlasma::handOverMs(100, 1), 1400);
        QCOMPARE(WallPlasma::handOverMs(2000, 0.25), 3500);
        QCOMPARE(WallPlasma::handOverMs(0, 0), 250);
    }

    void lockScreenFollows()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("kscreenlockerrc"));
        QVERIFY(WallPlasma::setLockScreen(QStringLiteral("/p/a b.png"), file));
        {
            KConfig config(file, KConfig::SimpleConfig);
            const KConfigGroup general = config.group(QStringLiteral("Greeter")).group(QStringLiteral("Wallpaper"))
                                             .group(QStringLiteral("org.kde.image")).group(QStringLiteral("General"));
            QCOMPARE(general.readEntry("Image", QString()), QStringLiteral("file:///p/a%20b.png"));
            QCOMPARE(general.readEntry("PreviewImage", QString()), QStringLiteral("file:///p/a%20b.png"));
            config.group(QStringLiteral("Greeter")).writeEntry("WallpaperPlugin", "org.kde.color");
            config.sync();
        }
        // Another kind of lock screen wallpaper is left alone.
        QVERIFY(!WallPlasma::setLockScreen(QStringLiteral("/p/c.png"), file));
        KConfig config(file, KConfig::SimpleConfig);
        QCOMPARE(config.group(QStringLiteral("Greeter")).group(QStringLiteral("Wallpaper")).group(QStringLiteral("org.kde.image"))
                     .group(QStringLiteral("General")).readEntry("Image", QString()),
                 QStringLiteral("file:///p/a%20b.png"));
    }

    // --------------------------------------------------------- maps

    void cacheKeys()
    {
        // sha1("/pictures/a b.png|12345|1700000000"), its first 16 digits.
        QCOMPARE(WallMaps::keyFor(QStringLiteral("/pictures/a b.png"), 12345, 1700000000), QStringLiteral("29c02dce9bc88446"));
        QVERIFY(WallMaps::keyFor(QStringLiteral("/pictures/a b.png"), 12346, 1700000000) != QLatin1String("29c02dce9bc88446"));
        QVERIFY(WallMaps::keyFor(QStringLiteral("/pictures/a b.png"), 12345, 1700000001) != QLatin1String("29c02dce9bc88446"));

        QTemporaryDir dir;
        const QString image = dir.filePath(QStringLiteral("wäll paper.png"));
        touch(image, "picture");
        const QString key = WallMaps::key(image);
        QCOMPARE(key.size(), 16);
        QCOMPARE(WallMaps::key(dir.filePath(QStringLiteral("missing.png"))), QString());
        // Through a link: the same picture, the same key.
        QVERIFY(QFile::link(image, dir.filePath(QStringLiteral("link.png"))));
        QCOMPARE(WallMaps::key(dir.filePath(QStringLiteral("link.png"))), key);
        // A changed file is another picture.
        touch(image, "another picture");
        QVERIFY(WallMaps::key(image) != key);

        // The helper that writes the maps computes the same key.
        QProcess python;
        python.start(QStringLiteral("python3"), {QStringLiteral(CUTOUT_SCRIPT), QStringLiteral("key"), image});
        if (!python.waitForFinished(10000) || python.exitCode() != 0)
            QSKIP("python3 is not available");
        QCOMPARE(QString::fromUtf8(python.readAllStandardOutput()).trimmed(), WallMaps::key(image));
    }

    void outlineMapsAreFound()
    {
        QTemporaryDir dir;
        const QString image = dir.filePath(QStringLiteral("a.png")), cache = dir.filePath(QStringLiteral("cache"));
        touch(image);
        QDir().mkpath(cache);
        const QString base = cache + u'/' + WallMaps::key(image);
        WallMaps::Outline maps;
        QCOMPARE(WallMaps::subject(image, &maps, cache), WallMaps::Subject::Unknown);
        touch(base + QStringLiteral(".json"), "{\"ok\": false, \"cover\": 0.9}");
        QCOMPARE(WallMaps::subject(image, &maps, cache), WallMaps::Subject::None);
        touch(base + QStringLiteral(".json"), "{\"ok\": true}");
        QCOMPARE(WallMaps::subject(image, &maps, cache), WallMaps::Subject::Unknown); // the maps themselves are missing
        touch(base + QStringLiteral("-field.png"));
        touch(base + QStringLiteral("-line.png"));
        QCOMPARE(WallMaps::subject(image, &maps, cache), WallMaps::Subject::Outline);
        QCOMPARE(maps.field, base + QStringLiteral("-field.png"));
        QCOMPARE(maps.line, base + QStringLiteral("-line.png"));

        // Which transition the picture gets.
        Wallpapers::Settings settings;
        const QStringList outline{QStringLiteral("--new"), image, QStringLiteral("--field"), maps.field, QStringLiteral("--line"), maps.line};
        QCOMPARE(Wallpapers::transitionArguments(image, settings, 1, cache), outline);
        QCOMPARE(Wallpapers::transitionArguments(image, settings, 0.25, cache), outline);
        const QStringList contagion{QStringLiteral("--new"), image};
        settings.noOutline = {QStringLiteral("a.png")};
        QCOMPARE(Wallpapers::transitionArguments(image, settings, 1, cache), contagion);
        settings.noOutline.clear();
        settings.transition = QStringLiteral("contagion");
        QCOMPARE(Wallpapers::transitionArguments(image, settings, 1, cache), contagion);
        const QString other = dir.filePath(QStringLiteral("b.png"));
        touch(other);
        settings.transition = QStringLiteral("outline");
        QCOMPARE(Wallpapers::transitionArguments(other, settings, 1, cache), (QStringList{QStringLiteral("--new"), other}));
        // Switched off, or animations off system-wide: no transition at all.
        QCOMPARE(Wallpapers::transitionArguments(image, settings, 0, cache), QStringList());
        settings.transition = QStringLiteral("none");
        QCOMPARE(Wallpapers::transitionArguments(image, settings, 1, cache), QStringList());
    }

    void contagionCoversEvenly()
    {
        const int w = 240, h = 135;
        const std::vector<quint16> ranks = WallMaps::contagionRanks(42, w, h);
        QCOMPARE(ranks.size(), size_t(w * h));
        QCOMPARE(*std::min_element(ranks.begin(), ranks.end()), quint16(0));
        QCOMPARE(*std::max_element(ranks.begin(), ranks.end()), quint16(65535));
        // Ranked by area: at 30 % of the time, 30 % of the screen is new.
        for (double part : {0.1, 0.3, 0.5, 0.9}) {
            const auto covered = std::count_if(ranks.begin(), ranks.end(), [part](quint16 r) { return r <= part * 65535; });
            QVERIFY(std::abs(double(covered) / double(ranks.size()) - part) < 0.002);
        }
        // It spreads: nearly every cell has a neighbour that arrived before it.
        int orphans = 0;
        for (int y = 1; y < h - 1; ++y)
            for (int x = 1; x < w - 1; ++x) {
                const quint16 me = ranks[size_t(y) * w + x];
                bool earlier = false;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        earlier |= ranks[size_t(y + dy) * w + x + dx] < me;
                orphans += !earlier;
            }
        QVERIFY2(orphans <= 12, qPrintable(QString::number(orphans))); // only the colonies' own seeds
        QVERIFY(orphans >= 1);
        // The same seed, the same map; another seed, another.
        QVERIFY(WallMaps::contagionRanks(42, w, h) == ranks);
        QVERIFY(WallMaps::contagionRanks(43, w, h) != ranks);

        QCOMPARE(WallMaps::contagionCells({1920, 1080}), QSize(480, 270));
        QCOMPARE(WallMaps::contagionCells({3840, 2160}), QSize(480, 270));
        QCOMPARE(WallMaps::contagionCells({2560, 1080}), QSize(480, 203));
        QCOMPARE(WallMaps::contagionCells({1080, 1920}), QSize(270, 480));
        const WallMaps::Contagion maps = WallMaps::contagion(42, {w, h});
        QCOMPARE(maps.field.size(), QSize(w, h));
        QCOMPARE(maps.line.size(), QSize(w, h));
        QVERIFY(!maps.field.hasAlphaChannel() && !maps.line.hasAlphaChannel());
        // The moment is in red (high byte) and green (low byte).
        const QRgb cell = maps.field.pixel(17, 33);
        QCOMPARE(qRed(cell) * 256 + qGreen(cell), int(ranks[size_t(33) * w + 17]));
    }

    void tonesComeFromThePicture()
    {
        QImage image(200, 100, QImage::Format_RGB32);
        image.fill(QColor(20, 24, 40));
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 60; ++x)
                image.setPixelColor(x, y, QColor(200, 40, 30));
        for (int y = 0; y < 100; ++y)
            for (int x = 150; x < 200; ++x)
                image.setPixelColor(x, y, QColor(235, 230, 215));
        const WallMaps::Tones tones = WallMaps::tones(image);
        // The line takes the lightest tone, the burning edge the most vivid.
        QCOMPARE(tones.ink, QColor(235, 230, 215));
        QVERIFY(tones.ember.red() > 200 && tones.ember.red() > tones.ember.blue() + 60);
        QVERIFY(tones.ember.lightnessF() >= 0.6);
        // A dark picture still gets a line that can be seen.
        image.fill(QColor(10, 10, 30));
        QVERIFY(WallMaps::tones(image).ink.lightnessF() > 0.7);
        QVERIFY(WallMaps::tones(QImage()).ink.isValid());
    }
};

int main(int argc, char **argv)
{
    // A throw-away home folder: the real settings and wallpaper are never touched.
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", (home.path() + QStringLiteral("/.config")).toUtf8());
    qputenv("XDG_DATA_HOME", (home.path() + QStringLiteral("/.local/share")).toUtf8());
    qputenv("XDG_STATE_HOME", (home.path() + QStringLiteral("/.local/state")).toUtf8());
    qputenv("XDG_CACHE_HOME", (home.path() + QStringLiteral("/.cache")).toUtf8());
    QApplication app(argc, argv);
    WallpaperTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "wallpapertest.moc"
