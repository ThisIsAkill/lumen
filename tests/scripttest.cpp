// The argument format shared by commands, quick links and snippets, and
// reading Raycast script commands' metadata.

#include "arguments.h"
#include "library.h"
#include "outputview.h"
#include "browserhistory.h"
#include "focusmode.h"
#include "aichat.h"
#include "appquit.h"
#include "devices.h"
#include "language.h"
#include "network.h"
#include "packages.h"
#include "theme.h"
#include "scriptcommands.h"
#include "windowlayouts.h"
#include "windowtiling.h"

#include <QGuiApplication>
#include <QJsonArray>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QJsonObject>

#include <QTemporaryDir>
#include <QTest>

class ScriptTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void argumentsFromTemplate()
    {
        const QList<Argument> args = Arguments::fromTemplate(
            QStringLiteral(R"(translate {argument name="text" placeholder="Text"} to {argument name='to' default="en" options="en, de,fr"} {argument name="text"} {query})"));
        QCOMPARE(args.size(), 3); // "text" is asked once
        QCOMPARE(args.at(0).name, QStringLiteral("text"));
        QCOMPARE(args.at(0).label(), QStringLiteral("Text"));
        QVERIFY(!args.at(0).optional);
        QCOMPARE(args.at(1).name, QStringLiteral("to"));
        QVERIFY(args.at(1).optional); // it has a default
        QCOMPARE(args.at(1).options, (QStringList{QStringLiteral("en"), QStringLiteral("de"), QStringLiteral("fr")}));
        QCOMPARE(args.at(2).name, QStringLiteral("query"));
        QCOMPARE(Arguments::fromTemplate(QStringLiteral("{argument}")).first().name, QStringLiteral("argument"));
        QVERIFY(Arguments::fromTemplate(QStringLiteral("no {arguments} here {argument nme}")).isEmpty());
    }

    void fillingArguments()
    {
        const QString tpl = QStringLiteral(R"(echo {argument name="a"} {argument name="b" default="B"} {query})");
        const QString filled = Arguments::fill(tpl, {{QStringLiteral("a"), QStringLiteral("it's")}, {QStringLiteral("query"), QStringLiteral("q")}},
                                               [](const QString &v) { return u'[' + v + u']'; });
        QCOMPARE(filled, QStringLiteral("echo [it's] [B] [q]"));
        const auto byName = Arguments::byName(Arguments::fromTemplate(tpl), {QStringLiteral("1"), QStringLiteral("2")});
        QCOMPARE(byName.value(QStringLiteral("b")), QStringLiteral("2"));
    }

    void raycastMetadata()
    {
        const QString script = QStringLiteral(R"(#!/bin/bash

# Required parameters:
# @raycast.schemaVersion 1
# @raycast.title Open Session
# @raycast.mode inline
# @raycast.refreshTime 5s

# Optional parameters:
# @raycast.icon 🤖
# @raycast.packageName Developer Utils
# @raycast.needsConfirmation true
# @raycast.currentDirectoryPath ~/Projects
# @raycast.argument1 { "type": "text", "placeholder": "Query", "percentEncoded": true }
# @raycast.argument2 { "type": "dropdown", "placeholder": "Where", "data": [{"title": "Here", "value": "h"}, {"title": "There", "value": "t"}] }
# @raycast.argument3 { "type": "password", "placeholder": "Secret", "optional": true }
echo hi
)");
        const auto c = ScriptCommand::parse(QStringLiteral("/tmp/s.sh"), script);
        QVERIFY(c);
        QCOMPARE(c->title, QStringLiteral("Open Session"));
        QCOMPARE(c->mode, ScriptCommand::Inline);
        QCOMPARE(c->refreshSeconds, 10); // Raycast's minimum
        QCOMPARE(c->packageName, QStringLiteral("Developer Utils"));
        QCOMPARE(c->icon, QStringLiteral("🤖"));
        QVERIFY(c->needsConfirmation);
        QCOMPARE(c->directory, QDir::homePath() + QStringLiteral("/Projects"));
        QCOMPARE(c->arguments.size(), 3);
        QCOMPARE(c->arguments.at(1).options, (QStringList{QStringLiteral("Here"), QStringLiteral("There")}));
        QCOMPARE(c->arguments.at(1).valueAt(1), QStringLiteral("t"));
        QVERIFY(c->arguments.at(2).secret);
        QVERIFY(c->arguments.at(2).optional);
        QCOMPARE(c->percentEncoded, (QList<bool>{true, false, false}));

        // Not a script command: no schema version, or no title.
        QVERIFY(!ScriptCommand::parse(QStringLiteral("/x"), QStringLiteral("# @raycast.title X\n")));
        QVERIFY(!ScriptCommand::parse(QStringLiteral("/x"), QStringLiteral("# @raycast.schemaVersion 1\n")));
        // Other comment styles.
        const auto js = ScriptCommand::parse(QStringLiteral("/x.js"), QStringLiteral("// @raycast.schemaVersion 1\n// @raycast.title JS\n// @raycast.mode silent\n"));
        QVERIFY(js);
        QCOMPARE(js->mode, ScriptCommand::Silent);
        QCOMPARE(js->directory, QStringLiteral("/"));
    }

    void durations()
    {
        QCOMPARE(ScriptCommand::parseDuration(QStringLiteral("30s")), 30);
        QCOMPARE(ScriptCommand::parseDuration(QStringLiteral("10m")), 600);
        QCOMPARE(ScriptCommand::parseDuration(QStringLiteral("1h")), 3600);
        QCOMPARE(ScriptCommand::parseDuration(QStringLiteral("2d")), 172800);
        QCOMPARE(ScriptCommand::parseDuration(QStringLiteral("soon")), 0);
    }

    void commandLines()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("s.py"));
        const QByteArray content = "#!/usr/bin/env python3\n# @raycast.schemaVersion 1\n# @raycast.title T\n"
                                   "# @raycast.argument1 { \"type\": \"text\", \"placeholder\": \"Q\", \"percentEncoded\": true }\n";
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(content);
        f.close();
        const auto c = ScriptCommand::parse(path, QString::fromUtf8(content));
        QVERIFY(c);
        // Not executable: through the interpreter its first line names.
        QCOMPARE(c->commandLine({QStringLiteral("a b")}),
                 (QStringList{QStringLiteral("/usr/bin/env"), QStringLiteral("python3"), path, QStringLiteral("a%20b")}));
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        QCOMPARE(c->commandLine({QStringLiteral("x")}), (QStringList{path, QStringLiteral("x")}));
    }

    void snippetPlaceholders()
    {
        const QDateTime now(QDate(2026, 11, 4), QTime(10, 0));
        auto expand = [&](const QString &text) { return Library::expandSnippet(text, {}, [](int n) { return QStringLiteral("clip%1").arg(n); }, now); };
        QCOMPARE(expand(QStringLiteral(R"({date +3d format="yyyy-MM-dd"})")).text, QStringLiteral("2026-11-07"));
        QCOMPARE(expand(QStringLiteral(R"({date offset="-1M" format="yyyy-MM"})")).text, QStringLiteral("2026-10"));
        QCOMPARE(expand(QStringLiteral(R"({time +90m format="HH:mm"})")).text, QStringLiteral("11:30"));
        QCOMPARE(expand(QStringLiteral(R"({date +1w-1d format='d'})")).text, QStringLiteral("10"));
        QCOMPARE(expand(QStringLiteral("{day +1d}")).text, QLocale().dayName(4)); // a Thursday
        QCOMPARE(expand(QStringLiteral("{clipboard} / {clipboard offset=2}")).text, QStringLiteral("clip0 / clip2"));
        QCOMPARE(expand(QStringLiteral("{uuid}")).text.size(), 36);
        QCOMPARE(expand(QStringLiteral("{nothing} {date")).text, QStringLiteral("{nothing} {date")); // left alone

        const auto cursor = Library::expandSnippet(QStringLiteral(R"(Dear {argument name="who"},{cursor}

Best, me 👋)"), {{QStringLiteral("who"), QStringLiteral("Ann")}});
        QCOMPARE(cursor.text, QStringLiteral("Dear Ann,\n\nBest, me 👋"));
        QCOMPARE(cursor.cursorBack, 12); // "\n\nBest, me 👋": the emoji is one character
        QCOMPARE(Library::expandSnippet(QStringLiteral("no cursor")).cursorBack, 0);
    }

    void windowScripts()
    {
        QTemporaryDir runtime;
        qputenv("XDG_RUNTIME_DIR", runtime.path().toUtf8());
        // Every window command has a script; those that move or resize the
        // window remember where it was first.
        for (const WindowTiling::Layout &l : WindowTiling::layouts()) {
            const QString script = WindowTiling::scriptFor(l.id);
            QVERIFY2(script.contains(QLatin1String("workspace.activeWindow")), qPrintable(l.id));
            const bool keepsPlace = QStringList{QStringLiteral("restore"), QStringLiteral("fullscreen"), QStringLiteral("keep-above"),
                                                QStringLiteral("next-desktop"), QStringLiteral("previous-desktop")}
                                        .contains(l.id);
            QCOMPARE(script.contains(QLatin1String("\"remember\"")), !keepsPlace);
        }
        QVERIFY(WindowTiling::scriptFor(QStringLiteral("next-screen")).contains(QLatin1String("sendClientToScreen")));
        // Restoring puts back what was remembered.
        WindowTiling::remember(QStringLiteral("{abc}"), QStringLiteral(R"({"x": 10, "y": 20, "width": 300, "height": 200})"));
        WindowTiling::remember(QStringLiteral("{def}"), QStringLiteral(R"({"x": 1, "y": 2, "width": 3, "height": 4})"));
        const QString restore = WindowTiling::scriptFor(QStringLiteral("restore"));
        QVERIFY(restore.contains(QLatin1String(R"("{abc}":{"height":200,"t":)")));
        QVERIFY(restore.contains(QLatin1String("{def}")));

        const QJsonArray saved{QJsonObject{{QStringLiteral("app"), QStringLiteral("org.kde.kate")}, {QStringLiteral("x"), 0}}};
        const QString layout = WindowLayoutSource::restoreScript(saved, true);
        QVERIFY(layout.contains(QLatin1String(R"([{"app":"org.kde.kate","x":0}])")));
        QVERIFY(layout.contains(QLatin1String("if (true && missing.length)")));
        QVERIFY(WindowLayoutSource::restoreScript(saved, false).contains(QLatin1String("if (false && missing.length)")));
        QVERIFY(WindowLayoutSource::captureScript(QStringLiteral("Co\"ding")).contains(QLatin1String("\"captured\", \"Co\\\"ding\"")));
    }

    void focusScript()
    {
        const QString script = FocusMode::script({QStringLiteral("Discord.desktop")},
                                                 {QStringLiteral("https://www.YouTube.com/feed"), QStringLiteral("x.com"), QStringLiteral(" ")});
        QVERIFY(script.contains(QLatin1String(R"(const apps = ["discord"], sites = ["youtube","x.com"])"))); // short names by domain
        QVERIFY(script.contains(QLatin1String("\"firefox\"")));
        QVERIFY(script.contains(QLatin1String("w.minimized = true")));
    }

    void browserHistories()
    {
        QTemporaryDir dir;
        auto make = [&](const QString &file, const QStringList &statements) {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), file);
            db.setDatabaseName(dir.filePath(file));
            QVERIFY(db.open());
            QSqlQuery q(db);
            for (const QString &s : statements)
                QVERIFY2(q.exec(s), qPrintable(s));
            db.close();
        };
        // 2026-11-04 10:00 UTC in each browser's own time format.
        const qint64 unixUs = QDateTime(QDate(2026, 11, 4), QTime(10, 0), QTimeZone::UTC).toMSecsSinceEpoch() * 1000;
        make(QStringLiteral("places.sqlite"),
             {QStringLiteral("CREATE TABLE moz_places (url TEXT, title TEXT, visit_count INT, last_visit_date INT, hidden INT, frecency INT)"),
              QStringLiteral("INSERT INTO moz_places VALUES ('https://kde.org/', 'KDE', 3, %1, 0, 100)").arg(unixUs),
              QStringLiteral("INSERT INTO moz_places VALUES ('https://hidden.example/', 'Hidden', 1, %1, 1, 50)").arg(unixUs),
              QStringLiteral("INSERT INTO moz_places VALUES ('place:sort=8', 'Most visited', 0, %1, 0, 10)").arg(unixUs)});
        make(QStringLiteral("History"),
             {QStringLiteral("CREATE TABLE urls (url TEXT, title TEXT, visit_count INT, last_visit_time INT, hidden INT)"),
              QStringLiteral("INSERT INTO urls VALUES ('https://qt.io/', 'Qt', 7, %1, 0)").arg(unixUs + 11644473600000000LL)});
        const auto firefox = BrowserHistory::readFirefox(dir.filePath(QStringLiteral("places.sqlite")), QStringLiteral("Firefox"));
        QCOMPARE(firefox.size(), 1); // not hidden, web pages only
        QCOMPARE(firefox.first().title, QStringLiteral("KDE"));
        QCOMPARE(firefox.first().visits, 3);
        QCOMPARE(firefox.first().last.toUTC(), QDateTime(QDate(2026, 11, 4), QTime(10, 0), QTimeZone::UTC));
        const auto chrome = BrowserHistory::readChromium(dir.filePath(QStringLiteral("History")), QStringLiteral("Brave"));
        QCOMPARE(chrome.size(), 1);
        QCOMPARE(chrome.first().url, QStringLiteral("https://qt.io/"));
        QCOMPARE(chrome.first().last.toUTC(), QDateTime(QDate(2026, 11, 4), QTime(10, 0), QTimeZone::UTC));
    }

    void themePalettes()
    {
        const QPalette system = QGuiApplication::palette();
        QCOMPARE(Theme::palette(QStringLiteral("system"), QStringLiteral("system"), system), system);
        const QPalette midnight = Theme::palette(QStringLiteral("midnight"), QStringLiteral("system"), system);
        QCOMPARE(midnight.color(QPalette::Window), QColor(0x12, 0x18, 0x28));
        QCOMPARE(midnight.color(QPalette::Highlight), QColor(0x5a, 0xc8, 0xfa));
        // An accent over a theme; dark text on a light accent.
        const QPalette yellow = Theme::palette(QStringLiteral("paper"), QStringLiteral("yellow"), system);
        QCOMPARE(yellow.color(QPalette::Window), QColor(0xf3, 0xee, 0xe4));
        QCOMPARE(yellow.color(QPalette::Highlight), QColor(0xe8, 0xb5, 0x00));
        QCOMPARE(Theme::palette(QStringLiteral("dark"), QStringLiteral("blue"), system).color(QPalette::HighlightedText), QColor(Qt::white));
        const QPalette oled = Theme::palette(QStringLiteral("oled"), QStringLiteral("system"), system);
        QCOMPARE(oled.color(QPalette::Window), QColor(Qt::black));
        QCOMPARE(oled.color(QPalette::Base), QColor(Qt::black));
    }

    void packageOutput()
    {
        const auto repo = PackageManager::parsePacmanSearch(QStringLiteral(
            "extra/firefox 157.0-1 [installed: 156.0-1]\n    Fast, Private & Safe Web Browser\n"
            "cachyos-v3/firefox-pure 157.0-1 (browsers)\n    Another one\n"
            "core/firefox 150.0-1\n    The same name further down: hidden\n"));
        QCOMPARE(repo.size(), 2);
        QCOMPARE(repo.at(0).repo, QStringLiteral("extra"));
        QCOMPARE(repo.at(0).name, QStringLiteral("firefox"));
        QCOMPARE(repo.at(0).version, QStringLiteral("157.0-1"));
        QCOMPARE(repo.at(1).description, QStringLiteral("Another one"));

        const auto aur = PackageManager::parseAurSearch(QByteArrayLiteral(
            R"({"results": [{"Name": "a-tool", "Version": "1-1", "Description": "few", "NumVotes": 3},
                            {"Name": "b-tool", "Version": "2-1", "Description": "many", "NumVotes": 900}]})"));
        QCOMPARE(aur.size(), 2);
        QCOMPARE(aur.first().name, QStringLiteral("b-tool")); // most voted first
        QCOMPARE(aur.first().votes, 900);

        const auto flat = PackageManager::parseFlatpakSearch(
            QStringLiteral("Firefox\torg.mozilla.firefox\t156.0.1\tflathub\tFast, Private & Safe Web Browser\nNo matches found\n"));
        QCOMPARE(flat.size(), 1);
        QCOMPARE(flat.first().title, QStringLiteral("Firefox"));
        QCOMPARE(flat.first().name, QStringLiteral("org.mozilla.firefox"));
        QCOMPARE(flat.first().repo, QStringLiteral("flathub"));
    }

    void packageCommands()
    {
        using PM = PackageManager;
        const Distro arch = Distro::fromOsRelease(QStringLiteral("ID=cachyos\nID_LIKE=arch\n"));
        PM::Package repo;
        repo.name = QStringLiteral("firefox");
        QCOMPARE(PM::commandFor(PM::Task::Install, repo, {}, arch).join(u' '), QStringLiteral("pkexec pacman -S --noconfirm --needed firefox"));
        QCOMPARE(PM::commandFor(PM::Task::Remove, repo, {}, arch).join(u' '), QStringLiteral("pkexec pacman -Rns --noconfirm firefox"));
        PM::Package aur;
        aur.origin = PM::Aur;
        aur.name = QStringLiteral("b-tool");
        QCOMPARE(PM::commandFor(PM::Task::Install, aur, QStringLiteral("yay"), arch).join(u' '),
                 QStringLiteral("yay -S --noconfirm --needed --sudo pkexec --answerdiff None --answerclean None --removemake b-tool"));
        QVERIFY(PM::commandFor(PM::Task::Install, aur, QStringLiteral("paru"), arch).contains(QStringLiteral("--skipreview")));
        PM::Package flat;
        flat.origin = PM::Flatpak;
        flat.name = QStringLiteral("org.mozilla.firefox");
        flat.repo = QStringLiteral("flathub");
        QCOMPARE(PM::commandFor(PM::Task::Install, flat, {}, arch).join(u' '), QStringLiteral("flatpak install -y --noninteractive flathub org.mozilla.firefox"));
        QCOMPARE(PM::commandFor(PM::Task::Update, flat, {}, arch).join(u' '), QStringLiteral("flatpak update -y --noninteractive org.mozilla.firefox"));
        // Upgrading everything starts with a full system upgrade.
        QVERIFY(PM::commandFor(PM::Task::UpgradeAll, {}, QStringLiteral("yay"), arch).last().startsWith(QStringLiteral("pkexec pacman -Syu --noconfirm && yay -Sua")));

        // The other distributions' own package managers.
        const Distro debian = Distro::fromOsRelease(QStringLiteral("ID=neon\nID_LIKE=\"ubuntu debian\"\n"));
        QCOMPARE(PM::commandFor(PM::Task::Install, repo, {}, debian).join(u' '),
                 QStringLiteral("pkexec env DEBIAN_FRONTEND=noninteractive apt-get install -y -o Dpkg::Options::=--force-confold firefox"));
        QVERIFY(PM::commandFor(PM::Task::UpgradeAll, {}, {}, debian).last().contains(QStringLiteral("apt-get update && apt-get -y")));
        const Distro fedora = Distro::fromOsRelease(QStringLiteral("ID=fedora\n"));
        QCOMPARE(PM::commandFor(PM::Task::Remove, repo, {}, fedora).join(u' '), QStringLiteral("pkexec dnf remove -y firefox"));
        const Distro tumbleweed = Distro::fromOsRelease(QStringLiteral("ID=\"opensuse-tumbleweed\"\nID_LIKE=\"opensuse suse\"\n"));
        QCOMPARE(PM::commandFor(PM::Task::Install, repo, {}, tumbleweed).join(u' '),
                 QStringLiteral("pkexec zypper --non-interactive install --auto-agree-with-licenses firefox"));
        QVERIFY(PM::commandFor(PM::Task::UpgradeAll, {}, {}, tumbleweed).last().startsWith(QStringLiteral("pkexec zypper --non-interactive dup")));
        const Distro leap = Distro::fromOsRelease(QStringLiteral("ID=\"opensuse-leap\"\nID_LIKE=\"suse opensuse\"\n"));
        QVERIFY(PM::commandFor(PM::Task::UpgradeAll, {}, {}, leap).last().startsWith(QStringLiteral("pkexec zypper --non-interactive update")));
        // An image-based system can't install into itself.
        const Distro kinoite = Distro::fromOsRelease(QStringLiteral("ID=fedora\nVARIANT_ID=kinoite\n"), true);
        QVERIFY(PM::commandFor(PM::Task::Install, repo, {}, kinoite).isEmpty());
    }

    void distroDetection()
    {
        const Distro cachy = Distro::fromOsRelease(QStringLiteral("NAME=\"CachyOS Linux\"\nID=cachyos\nID_LIKE=arch\n"));
        QCOMPARE(cachy.family, Distro::Arch);
        QCOMPARE(cachy.name, QStringLiteral("CachyOS Linux"));
        QCOMPARE(cachy.packageTool(), QStringLiteral("pacman"));
        QCOMPARE(cachy.installHint(cachy.ocrPackages(QStringLiteral("eng"))), QStringLiteral("sudo pacman -S tesseract tesseract-data-eng"));

        const Distro ubuntu = Distro::fromOsRelease(QStringLiteral("NAME=\"Ubuntu\"\nID=ubuntu\nID_LIKE=debian\n"));
        QCOMPARE(ubuntu.family, Distro::Debian);
        QVERIFY(ubuntu.ubuntu);
        QCOMPARE(ubuntu.installHint(ubuntu.ocrPackages(QStringLiteral("chi_sim"))), QStringLiteral("sudo apt install tesseract-ocr tesseract-ocr-chi-sim"));
        QCOMPARE(ubuntu.packagePage(QStringLiteral("vlc")).host(), QStringLiteral("packages.ubuntu.com"));
        QCOMPARE(ubuntu.links().first().name, QStringLiteral("Ubuntu Packages"));

        const Distro debian = Distro::fromOsRelease(QStringLiteral("ID=debian\n"));
        QVERIFY(!debian.ubuntu);
        QCOMPARE(debian.packagePage(QStringLiteral("vlc")).host(), QStringLiteral("packages.debian.org"));

        const Distro fedora = Distro::fromOsRelease(QStringLiteral("ID=fedora\n"));
        QCOMPARE(fedora.installHint(fedora.ocrPackages(QStringLiteral("deu"), false)), QStringLiteral("sudo dnf install tesseract-langpack-deu"));

        const Distro suse = Distro::fromOsRelease(QStringLiteral("ID=\"opensuse-tumbleweed\"\nID_LIKE=\"opensuse suse\"\n"));
        QCOMPARE(suse.family, Distro::Suse);
        QVERIFY(suse.rolling);
        QCOMPARE(suse.ocrPackages(QStringLiteral("eng")), (QStringList{QStringLiteral("tesseract-ocr"), QStringLiteral("tesseract-ocr-traineddata-english")}));
        QVERIFY(suse.ocrPackages(QStringLiteral("xyz"), false).isEmpty()); // unknown naming: no guess

        const Distro steam = Distro::fromOsRelease(QStringLiteral("ID=steamos\nID_LIKE=arch\n"));
        QVERIFY(steam.immutable);
        QVERIFY(steam.packageTool().isEmpty());
        QCOMPARE(Distro::fromOsRelease(QStringLiteral("ID=gentoo\n")).family, Distro::Unknown);
    }

    void nativePackageOutput()
    {
        using PM = PackageManager;
        const auto apt = PM::parseSearch(Distro::Debian, QStringLiteral("vlc - multimedia player and streamer\nvlc-bin - binaries from VLC\n"));
        QCOMPARE(apt.size(), 2);
        QCOMPARE(apt.first().name, QStringLiteral("vlc"));
        QCOMPARE(apt.first().description, QStringLiteral("multimedia player and streamer"));

        const auto dnf4 = PM::parseSearch(Distro::Fedora, QStringLiteral(
            "======== Name Exactly Matched: vlc ========\nvlc.x86_64 : The cross-platform open-source multimedia framework\n"
            "vlc.i686 : The cross-platform open-source multimedia framework\nvlc-core.x86_64 : VLC core\n"));
        QCOMPARE(dnf4.size(), 2); // one per name
        QCOMPARE(dnf4.at(1).name, QStringLiteral("vlc-core"));
        const auto dnf5 = PM::parseSearch(Distro::Fedora, QStringLiteral("Matched fields: name (exact)\n vlc.x86_64\tThe cross-platform framework\n"));
        QCOMPARE(dnf5.size(), 1);
        QCOMPARE(dnf5.first().description, QStringLiteral("The cross-platform framework"));

        const auto zypper = PM::parseSearch(Distro::Suse, QStringLiteral(
            "<?xml version='1.0'?><stream><search-result version=\"0.0\"><solvable-list>"
            "<solvable status=\"installed\" name=\"vlc\" summary=\"Graphical media player\" kind=\"package\"/>"
            "<solvable status=\"not-installed\" name=\"vlc-pattern\" summary=\"A pattern\" kind=\"pattern\"/>"
            "</solvable-list></search-result></stream>"));
        QCOMPARE(zypper.size(), 1);
        QCOMPARE(zypper.first().description, QStringLiteral("Graphical media player"));

        const auto dpkg = PM::parseInstalled(Distro::Debian, QStringLiteral("ii \tvlc\t3.0.21-1\nrc \told\t1.0\n"));
        QCOMPARE(dpkg.size(), 1);
        QCOMPARE(dpkg.value(QStringLiteral("vlc")), QStringLiteral("3.0.21-1"));
        QCOMPARE(PM::parseInstalled(Distro::Fedora, QStringLiteral("vlc\t3.0.21-1.fc41\n")).value(QStringLiteral("vlc")), QStringLiteral("3.0.21-1.fc41"));

        const auto aptUp = PM::parseUpdates(Distro::Debian, QStringLiteral(
            "Listing...\nfirefox-esr/stable-security 128.5.0esr-1 amd64 [upgradable from: 128.4.0esr-1]\n"));
        QCOMPARE(aptUp.size(), 1);
        QCOMPARE(aptUp.first().name, QStringLiteral("firefox-esr"));
        QCOMPARE(aptUp.first().installedVersion, QStringLiteral("128.4.0esr-1"));
        QCOMPARE(aptUp.first().version, QStringLiteral("128.5.0esr-1"));

        const auto dnfUp = PM::parseUpdates(Distro::Fedora, QStringLiteral(
            "\nfirefox.x86_64            133.0-1.fc41            updates\nObsoleting Packages\n"));
        QCOMPARE(dnfUp.size(), 1);
        QCOMPARE(dnfUp.first().name, QStringLiteral("firefox"));
        QCOMPARE(dnfUp.first().version, QStringLiteral("133.0-1.fc41"));

        const auto zyUp = PM::parseUpdates(Distro::Suse, QStringLiteral(
            "S | Repository | Name    | Current Version | Available Version | Arch\n--+------------+---------+---\n"
            "v | Main       | firefox | 132.0-1.1       | 133.0-1.1         | x86_64\n"));
        QCOMPARE(zyUp.size(), 1);
        QCOMPARE(zyUp.first().installedVersion, QStringLiteral("132.0-1.1"));

        const auto pacUp = PM::parseUpdates(Distro::Arch, QStringLiteral("firefox 132.0-1 -> 133.0-1\n"));
        QCOMPARE(pacUp.first().version, QStringLiteral("133.0-1"));
    }

    void runningApps()
    {
        const auto apps = AppQuitSource::appsFrom(QStringLiteral(R"([
            {"app": "org.kde.kate", "cls": "kate", "caption": "a.cpp", "pid": 10},
            {"app": "org.kde.kate", "cls": "kate", "caption": "b.cpp", "pid": 10},
            {"app": "", "cls": "steam", "caption": "Steam", "pid": 20},
            {"app": "org.kde.plasmashell", "cls": "plasmashell", "caption": "Desktop", "pid": 30},
            {"app": "", "cls": "lumen", "caption": "Copied", "pid": 40}])"));
        QCOMPARE(apps.size(), 2); // grouped by app; never the desktop or Lumen
        const auto kate = std::find_if(apps.cbegin(), apps.cend(), [](const AppQuitSource::App &a) { return a.id == QLatin1String("org.kde.kate"); });
        QVERIFY(kate != apps.cend());
        QCOMPARE(kate->pids, QList<qint64>{10});
        QCOMPARE(kate->captions.size(), 2);
        const auto steam = std::find_if(apps.cbegin(), apps.cend(), [](const AppQuitSource::App &a) { return a.id == QLatin1String("steam"); });
        QCOMPARE(steam->name, QStringLiteral("Steam")); // no desktop entry: the window class, capitalised
    }

    void languageRequests()
    {
        using R = LanguageSource::Request;
        auto parse = [](const char *q) { return LanguageSource::parse(QString::fromUtf8(q)); };
        auto t = parse("translate bonjour le monde");
        QVERIFY(t && t->kind == R::Translate && t->explicitly);
        QCOMPARE(t->text, QStringLiteral("bonjour le monde"));
        QVERIFY(t->target.isEmpty());
        t = parse("tr good night to Japanese");
        QCOMPARE(t->text, QStringLiteral("good night"));
        QCOMPARE(t->target, QStringLiteral("ja"));
        t = parse("translate I want to go to school"); // "school" is no language: all of it is the text
        QCOMPARE(t->text, QStringLiteral("I want to go to school"));
        t = parse("good morning in spanish");
        QVERIFY(t && !t->explicitly);
        QCOMPARE(t->target, QStringLiteral("es"));
        QVERIFY(!parse("5 km in miles"));    // a conversion
        QVERIFY(!parse("time in tokyo"));    // a place
        QVERIFY(!parse("notes in kate"));
        QCOMPARE(parse("define serendipity")->kind, R::Define);
        QCOMPARE(parse("what does ephemeral mean")->text, QStringLiteral("ephemeral"));
        QCOMPARE(parse("synonyms for happy")->kind, R::Synonyms);
        QCOMPARE(parse("rhymes with orange")->text, QStringLiteral("orange"));
        QCOMPARE(LanguageSource::languageCode(QStringLiteral("Deutsch")), QStringLiteral("de"));
        QCOMPARE(LanguageSource::languageCode(QStringLiteral("chinese")), QStringLiteral("zh-CN"));
        QVERIFY(LanguageSource::languageCode(QStringLiteral("in")).isEmpty());
        const auto [text, source] = LanguageSource::parseTranslation(
            QByteArrayLiteral(R"([[["Hallo ","Hello ",null,null,10],["Welt","world",null,null,10]],null,"en"])"));
        QCOMPARE(text, QStringLiteral("Hallo Welt"));
        QCOMPARE(source, QStringLiteral("en"));
    }

    void networkBits()
    {
        QCOMPARE(NetworkSource::speedText(412.4e6), QStringLiteral("412 Mbps"));
        QCOMPARE(NetworkSource::speedText(12.34e6), QStringLiteral("12.3 Mbps"));
        QCOMPARE(NetworkSource::speedText(1.5e9), QStringLiteral("1.50 Gbps"));
        const QJsonObject status = QJsonDocument::fromJson(R"({"Peer": {
            "a": {"HostName": "laptop", "DNSName": "laptop.tail1.ts.net.", "TailscaleIPs": ["100.1.1.1"], "OS": "linux", "Online": false},
            "b": {"HostName": "phone", "DNSName": "phone.tail1.ts.net.", "TailscaleIPs": ["100.1.1.2"], "OS": "android", "Online": true,
                  "ExitNodeOption": true}}})").object();
        const auto peers = NetworkSource::parseTailscale(status);
        QCOMPARE(peers.size(), 2);
        QCOMPARE(peers.first().name, QStringLiteral("phone")); // online first
        QCOMPARE(peers.first().dnsName, QStringLiteral("phone.tail1.ts.net"));
        QVERIFY(peers.first().exitNodeOption);
    }

    void displayProfiles()
    {
        const QJsonArray outputs = QJsonDocument::fromJson(R"([
            {"name": "DP-1", "connected": true, "enabled": true, "currentModeId": "2",
             "modes": [{"id": "1", "name": "1920x1080@60"}, {"id": "2", "name": "2560x1440@165"}],
             "pos": {"x": 0, "y": 0}, "scale": 1.25, "rotation": 1, "priority": 1},
            {"name": "HDMI-A-1", "connected": true, "enabled": false},
            {"name": "DP-2", "connected": false, "enabled": false}])").array();
        QCOMPARE(DisplaySource::profileArguments(outputs),
                 (QStringList{QStringLiteral("output.DP-1.enable"), QStringLiteral("output.DP-1.mode.2560x1440@165"), QStringLiteral("output.DP-1.position.0,0"),
                              QStringLiteral("output.DP-1.scale.1.25"), QStringLiteral("output.DP-1.rotation.none"), QStringLiteral("output.DP-1.priority.1"),
                              QStringLiteral("output.HDMI-A-1.disable")}));
    }

    void aiText()
    {
        QCOMPARE(AiChat::visible(QStringLiteral("<think>hmm, let me see</think>\n\nThe answer.")), QStringLiteral("The answer."));
        QCOMPARE(AiChat::visible(QStringLiteral("<think>still thinking")), QString()); // nothing to show yet
        QCOMPARE(AiChat::firstCode(QStringLiteral("Run:\n\n```bash\nls -lhS\n```\n\nand then ```x``` too")), QStringLiteral("ls -lhS"));
        QVERIFY(AiChat::firstCode(QStringLiteral("no code here")).isEmpty());
        QCOMPARE(AiChat::plainLine(QStringLiteral("Use `lsof`.\n**Quick:**\n```bash\nsudo lsof -i :80\n```")), QStringLiteral("Use lsof. Quick: sudo lsof -i :80"));
    }

    void readyMadeLinks()
    {
        QTemporaryDir dir;
        qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
        Library library;
        library.setQuickLinks({{QStringLiteral("My Tube"), QStringLiteral("yt"), QStringLiteral("https://example.com/{query}"), QStringLiteral("firefox.desktop")}});
        const int added = library.addReadyMadeLinks();
        // Every ready-made link but YouTube, whose keyword is taken.
        QCOMPARE(added, int(Library::readyMadeLinks().size()) - 1);
        QCOMPARE(library.addReadyMadeLinks(), 0);
        Library again; // the app a link opens with is kept
        QCOMPARE(again.quickLinks().first().app, QStringLiteral("firefox.desktop"));
    }

    void plainOutput()
    {
        QCOMPARE(OutputView::plain(QStringLiteral("\x1B[1;32mok\x1B[0m done\r\n")), QStringLiteral("ok done\n"));
    }
};

QTEST_MAIN(ScriptTest)
#include "scripttest.moc"
