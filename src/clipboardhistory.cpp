#include "clipboardhistory.h"
#include "launcher.h"
#include "pastestack.h"
#include "screentools.h"
#include "windowtracker.h"

#include <chrome.h>

#include <KConfigGroup>
#include <KService>
#include <KSharedConfig>

#include <QBuffer>
#include <QClipboard>
#include <QCryptographicHash>
#include <QDir>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace
{

constexpr int MaxTextLength = 200000; // longer copies are not kept
constexpr int MaxBacklog = 100;        // older images read at start-up
constexpr int RecognizeTimeout = 60000;
const QString PasswordHint = QStringLiteral("x-kde-passwordManagerHint");

bool onWayland()
{
    return QGuiApplication::platformName() == QLatin1String("wayland")
        && !QStandardPaths::findExecutable(QStringLiteral("wl-paste")).isEmpty();
}

// Runs wl-paste with args and hands its output to done (not called on failure).
void wlPaste(QObject *context, const QStringList &args, std::function<void(const QByteArray &)> done)
{
    auto *proc = new QProcess(context);
    QObject::connect(proc, &QProcess::finished, context, [proc, done](int code) {
        if (code == 0)
            done(proc->readAllStandardOutput());
        proc->deleteLater();
    });
    proc->start(QStringLiteral("wl-paste"), args);
    QTimer::singleShot(2000, proc, [proc] { proc->kill(); }); // an unresponsive clipboard owner
}

// Copying is the secondary action (Ctrl+Return) when Enter pastes.
QKeySequence copyKey(const Launcher *launcher)
{
    return launcher->canPaste() ? QKeySequence(Qt::CTRL | Qt::Key_Return) : QKeySequence();
}

// The day an entry was copied on, as the label of its section.
QString dayLabel(const QDateTime &time)
{
    const QDate day = time.date(), today = QDate::currentDate();
    if (day == today)
        return QObject::tr("Today");
    if (day == today.addDays(-1))
        return QObject::tr("Yesterday");
    if (day > today.addDays(-7) && day < today)
        return QLocale().dayName(day.dayOfWeek(), QLocale::LongFormat);
    return QLocale().toString(day, day.year() == today.year() ? QStringLiteral("d MMMM") : QStringLiteral("d MMMM yyyy"));
}

// "Today at 10:22:14": when exactly, for the information panel.
QString copiedAt(const QDateTime &time)
{
    const bool twelveHour = QLocale().timeFormat(QLocale::ShortFormat).contains(QLatin1String("ap"), Qt::CaseInsensitive);
    const QString clock = QLocale().toString(time.time(), twelveHour ? QStringLiteral("h:mm:ss AP") : QStringLiteral("HH:mm:ss"));
    return QObject::tr("%1 at %2").arg(dayLabel(time), clock);
}

// A colour as people copy them: #rgb, #rrggbb, #rrggbbaa, rgb()/rgba(),
// hsl()/hsla(). Invalid when the text is anything else.
QColor parseColour(const QString &text)
{
    const QString t = text.trimmed();
    static const QRegularExpression hex(QStringLiteral("^#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6}|[0-9a-fA-F]{8})$"));
    if (hex.match(t).hasMatch()) {
        if (t.size() == 9) // CSS puts the alpha last, Qt first
            return QColor(QStringLiteral("#") + t.mid(7, 2) + t.mid(1, 6));
        return QColor(t);
    }
    static const QRegularExpression func(
        QStringLiteral("^(rgb|hsl)a?\\(\\s*([\\d.]+)(?:deg)?[\\s,]+([\\d.]+)%?[\\s,]+([\\d.]+)%?(?:[\\s,/]+([\\d.]+%?))?\\s*\\)$"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = func.match(t);
    if (!m.hasMatch())
        return {};
    qreal alpha = 1;
    if (QString a = m.captured(5); !a.isEmpty()) {
        const bool percent = a.endsWith(u'%');
        if (percent)
            a.chop(1);
        alpha = std::clamp(a.toDouble() / (percent ? 100 : 1), 0.0, 1.0);
    }
    if (m.captured(1).compare(QLatin1String("rgb"), Qt::CaseInsensitive) == 0) {
        const int r = m.captured(2).toInt(), g = m.captured(3).toInt(), b = m.captured(4).toInt();
        if (r > 255 || g > 255 || b > 255)
            return {};
        QColor c(r, g, b);
        c.setAlphaF(alpha);
        return c;
    }
    const qreal h = m.captured(2).toDouble(), sat = m.captured(3).toDouble(), l = m.captured(4).toDouble();
    if (h > 360 || sat > 100 || l > 100)
        return {};
    return QColor::fromHslF(float(h / 360.0), float(sat / 100.0), float(l / 100.0), float(alpha));
}

// The paths a copied text names, when it is nothing but the paths of things
// that exist (one per line, or file:// addresses as file managers copy).
QStringList copiedFiles(const QString &text)
{
    const QString t = text.trimmed();
    if (t.size() > 4096 || !(t.startsWith(u'/') || t.startsWith(QLatin1String("~/")) || t.startsWith(QLatin1String("file://"))))
        return {};
    QStringList paths;
    for (const QString &line : t.split(u'\n', Qt::SkipEmptyParts)) {
        QString path = line.trimmed();
        if (path.startsWith(QLatin1String("file://")))
            path = QUrl(path).toLocalFile();
        else if (path.startsWith(QLatin1String("~/")))
            path = QDir::homePath() + path.mid(1);
        if (path.isEmpty() || !QFileInfo::exists(path))
            return {};
        paths << path;
    }
    return paths;
}

// The glyph of a row: drawn here, in the text colour, so every type reads
// the same in any icon theme — two chain links, a sheet with a folded
// corner, a folder. Kept per colour, as rows are rebuilt with every key.
QIcon typeGlyph(ClipboardHistory::Type type, const QPalette &palette)
{
    const QColor ink = Chrome::mix(palette.color(QPalette::Text), palette.color(QPalette::Base), 0.18);
    static QHash<quint64, QIcon> cache;
    const quint64 key = (quint64(ink.rgba()) << 8) | quint64(type);
    if (const auto it = cache.constFind(key); it != cache.constEnd())
        return *it;
    QIcon icon;
    for (const int scale : {1, 2}) {
        QPixmap pixmap(24 * scale, 24 * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        if (type == ClipboardHistory::Link) {
            // Two links of a chain, on the diagonal.
            p.translate(12, 12);
            p.rotate(-45);
            QPainterPath left, right;
            left.moveTo(-1.5, -3.6);
            left.lineTo(-5.4, -3.6);
            left.arcTo(QRectF(-9.0, -3.6, 7.2, 7.2), 90, 180);
            left.lineTo(-1.5, 3.6);
            right.moveTo(1.5, -3.6);
            right.lineTo(5.4, -3.6);
            right.arcTo(QRectF(1.8, -3.6, 7.2, 7.2), 90, -180);
            right.lineTo(1.5, 3.6);
            p.drawPath(left);
            p.drawPath(right);
            p.drawLine(QPointF(-3.2, 0), QPointF(3.2, 0));
        } else if (type == ClipboardHistory::File) {
            // A folder: a tab on a rounded box.
            QPainterPath folder;
            folder.moveTo(3.5, 7.5);
            folder.quadTo(3.5, 5.5, 5.5, 5.5);
            folder.lineTo(9.5, 5.5);
            folder.lineTo(11.5, 8.0);
            folder.lineTo(18.5, 8.0);
            folder.quadTo(20.5, 8.0, 20.5, 10.0);
            folder.lineTo(20.5, 17.0);
            folder.quadTo(20.5, 19.0, 18.5, 19.0);
            folder.lineTo(5.5, 19.0);
            folder.quadTo(3.5, 19.0, 3.5, 17.0);
            folder.closeSubpath();
            p.drawPath(folder);
        } else {
            // A sheet of paper with its corner folded.
            QPainterPath sheet;
            sheet.moveTo(13.5, 3.5);
            sheet.lineTo(7.5, 3.5);
            sheet.quadTo(5.5, 3.5, 5.5, 5.5);
            sheet.lineTo(5.5, 18.5);
            sheet.quadTo(5.5, 20.5, 7.5, 20.5);
            sheet.lineTo(16.5, 20.5);
            sheet.quadTo(18.5, 20.5, 18.5, 18.5);
            sheet.lineTo(18.5, 8.5);
            sheet.closeSubpath();
            sheet.moveTo(13.5, 3.5);
            sheet.lineTo(13.5, 8.5);
            sheet.lineTo(18.5, 8.5);
            p.drawPath(sheet);
        }
        p.end();
        icon.addPixmap(pixmap);
    }
    cache.insert(key, icon);
    return icon;
}

// A copied colour as its own glyph: a rounded swatch with a hairline, so
// white and black show on any theme.
QIcon colourSwatch(const QColor &colour, const QPalette &palette)
{
    QIcon icon;
    for (const int scale : {1, 2}) {
        QPixmap pixmap(24 * scale, 24 * scale);
        pixmap.setDevicePixelRatio(scale);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Chrome::withAlpha(palette.color(QPalette::Text), 90), 1.0));
        p.setBrush(colour);
        p.drawRoundedRect(QRectF(3.5, 3.5, 17, 17), 5, 5);
        p.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

} // namespace

ClipboardHistory::ClipboardHistory(QObject *parent)
    : QObject(parent)
    , m_dir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/lumen/clipboard"))
{
    QDir().mkpath(m_dir);
    load();
    // Images copied before (newest first) are read once Lumen is idle.
    for (const Entry &e : std::as_const(m_entries))
        if (!e.imageFile.isEmpty() && !e.recognized && m_toRecognize.size() < MaxBacklog)
            m_toRecognize << e.imageFile;
    QTimer::singleShot(5000, this, [this] {
        if (m_recognizer.isEmpty() && !m_recognizerSet)
            setRecognizer(defaultRecognizer());
    });
    m_fetchDelay.setSingleShot(true);
    m_fetchDelay.setInterval(60); // copies often change the selection several times in a row
    connect(&m_fetchDelay, &QTimer::timeout, this, &ClipboardHistory::fetchWayland);
    // Which app a copy comes from: the window in use when it arrives.
    WindowTracker::start();
    m_appProvider = [] {
        const std::optional<WindowTracker::Window> window = WindowTracker::lastActive();
        return window ? appFor(window->appId) : App();
    };
    startWatching();
}

ClipboardHistory::App ClipboardHistory::appFor(const QString &desktopName)
{
    if (desktopName.isEmpty())
        return {};
    if (const KService::Ptr service = KService::serviceByDesktopName(desktopName))
        return {desktopName, service->name(), service->icon()};
    // No desktop entry of that name: "org.example.Editor" reads as "Editor".
    QString name = desktopName.section(u'.', -1);
    if (!name.isEmpty())
        name[0] = name.at(0).toUpper();
    return {desktopName, name, desktopName};
}

ClipboardHistory::Type ClipboardHistory::classify(const QString &text)
{
    const QString t = text.trimmed();
    if (t.contains(u'\n') && !copiedFiles(t).isEmpty())
        return File;
    if (!t.contains(u'\n') && t.size() < 2048) {
        static const QRegularExpression link(QStringLiteral("^(?:https?://|ftp://|mailto:|www\\.)\\S+$"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression mail(QStringLiteral("^[^\\s@]+@[^\\s@]+\\.[^\\s@.]{2,}$"));
        if (link.match(t).hasMatch() || mail.match(t).hasMatch())
            return Link;
        if (parseColour(t).isValid())
            return Colour;
        if (!copiedFiles(t).isEmpty())
            return File;
    }
    return Text;
}

QString ClipboardHistory::typeName(Type type)
{
    switch (type) {
    case Link:
        return tr("Link");
    case Image:
        return tr("Image");
    case File:
        return tr("File");
    case Colour:
        return tr("Colour");
    case Text:
        break;
    }
    return tr("Text");
}

ClipboardHistory::~ClipboardHistory()
{
    stopWatching();
}

void ClipboardHistory::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    enabled ? startWatching() : stopWatching();
}

void ClipboardHistory::setLimit(int limit)
{
    m_limit = qMax(10, limit);
    trim();
}

void ClipboardHistory::startWatching()
{
    if (!m_enabled)
        return;
    if (onWayland()) {
        m_watcher = new QProcess(this);
        // wl-paste runs the command (here a harmless printf) on every change.
        m_watcher->start(QStringLiteral("wl-paste"), {QStringLiteral("--watch"), QStringLiteral("printf"), QStringLiteral("x")});
        connect(m_watcher, &QProcess::readyReadStandardOutput, this, [this] {
            m_watcher->readAllStandardOutput();
            m_fetchDelay.start();
        });
    } else {
        connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ClipboardHistory::readQtClipboard);
    }
}

void ClipboardHistory::stopWatching()
{
    if (m_watcher) {
        m_watcher->kill();
        m_watcher->waitForFinished(500);
        delete m_watcher;
        m_watcher = nullptr;
    }
    disconnect(QGuiApplication::clipboard(), nullptr, this, nullptr);
}

void ClipboardHistory::fetchWayland()
{
    wlPaste(this, {QStringLiteral("--list-types")}, [this](const QByteArray &out) {
        const QStringList types = QString::fromUtf8(out).split(u'\n', Qt::SkipEmptyParts);
        if (types.contains(PasswordHint))
            return;
        if (types.contains(QLatin1String("image/png")) && !types.contains(QLatin1String("text/uri-list"))) {
            wlPaste(this, {QStringLiteral("--type"), QStringLiteral("image/png")},
                    [this](const QByteArray &png) { addImage(QImage::fromData(png, "PNG")); });
            return;
        }
        for (const char *t : {"text/plain;charset=utf-8", "UTF8_STRING", "text/plain", "TEXT", "STRING"}) {
            if (types.contains(QLatin1String(t))) {
                wlPaste(this, {QStringLiteral("--no-newline"), QStringLiteral("--type"), QLatin1String(t)},
                        [this](const QByteArray &text) { addText(QString::fromUtf8(text)); });
                return;
            }
        }
    });
}

void ClipboardHistory::readQtClipboard()
{
    const QMimeData *data = QGuiApplication::clipboard()->mimeData();
    if (!data || data->hasFormat(PasswordHint))
        return;
    if (data->hasImage() && !data->hasUrls())
        addImage(qvariant_cast<QImage>(data->imageData()));
    else if (data->hasText())
        addText(data->text());
}

void ClipboardHistory::addText(const QString &text)
{
    if (text.trimmed().isEmpty() || text.size() > MaxTextLength)
        return;
    addEntry({text, {}, {}, QDateTime::currentDateTime(), false});
}

void ClipboardHistory::addImage(const QImage &image)
{
    if (image.isNull())
        return;
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    const QString name = QString::fromLatin1(QCryptographicHash::hash(png, QCryptographicHash::Sha1).toHex()) + QStringLiteral(".png");
    QSaveFile f(QDir(m_dir).filePath(name));
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(png);
    if (!f.commit())
        return;
    addEntry({{}, name, image.size(), QDateTime::currentDateTime(), false});
}

void ClipboardHistory::addEntry(const Entry &entry)
{
    // Copying something again moves it to the top and keeps its pin (and
    // the text found in it).
    Entry fresh = entry;
    fresh.type = fresh.imageFile.isEmpty() ? classify(fresh.text) : Image;
    if (m_appProvider)
        fresh.app = m_appProvider();
    for (qsizetype i = 0; i < m_entries.size(); ++i) {
        const Entry &e = m_entries.at(i);
        if (e.text == entry.text && e.imageFile == entry.imageFile) {
            fresh.pinned = e.pinned;
            fresh.imageText = e.imageText;
            fresh.recognized = e.recognized;
            m_entries.removeAt(i);
            break;
        }
    }
    m_entries.prepend(fresh);
    trim();
    save();
    Q_EMIT added(fresh);
    Q_EMIT changed();
    if (!fresh.imageFile.isEmpty() && !fresh.recognized) {
        m_toRecognize.prepend(fresh.imageFile);
        recognizeNext();
    }
}

void ClipboardHistory::trim()
{
    int unpinned = 0;
    for (qsizetype i = 0; i < m_entries.size();) {
        const Entry &e = m_entries.at(i);
        if (!e.pinned && ++unpinned > m_limit) {
            if (!e.imageFile.isEmpty())
                QFile::remove(imagePath(e));
            m_entries.removeAt(i);
        } else {
            ++i;
        }
    }
}

QString ClipboardHistory::imagePath(const Entry &entry) const
{
    return QDir(m_dir).filePath(entry.imageFile);
}

void ClipboardHistory::remove(int index)
{
    if (index < 0 || index >= m_entries.size())
        return;
    const Entry e = m_entries.takeAt(index);
    if (!e.imageFile.isEmpty())
        QFile::remove(imagePath(e));
    save();
    Q_EMIT changed();
}

void ClipboardHistory::setPinned(int index, bool pinned)
{
    if (index < 0 || index >= m_entries.size())
        return;
    m_entries[index].pinned = pinned;
    save();
    Q_EMIT changed();
}

void ClipboardHistory::clearUnpinned()
{
    for (qsizetype i = m_entries.size() - 1; i >= 0; --i)
        if (!m_entries.at(i).pinned)
            remove(int(i));
}

void ClipboardHistory::load()
{
    QFile f(QDir(m_dir).filePath(QStringLiteral("history.json")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const QJsonObject o = v.toObject();
        Entry e;
        e.text = o.value(QStringLiteral("text")).toString();
        e.imageFile = o.value(QStringLiteral("image")).toString();
        e.imageSize = QSize(o.value(QStringLiteral("width")).toInt(), o.value(QStringLiteral("height")).toInt());
        e.time = QDateTime::fromSecsSinceEpoch(o.value(QStringLiteral("time")).toInteger());
        e.pinned = o.value(QStringLiteral("pinned")).toBool();
        e.imageText = o.value(QStringLiteral("imageText")).toString();
        e.recognized = o.value(QStringLiteral("recognized")).toBool();
        e.app = {o.value(QStringLiteral("app")).toString(), o.value(QStringLiteral("appName")).toString(),
                 o.value(QStringLiteral("appIcon")).toString()};
        if (!e.imageFile.isEmpty() && !QFile::exists(imagePath(e)))
            continue;
        e.type = e.imageFile.isEmpty() ? classify(e.text) : Image;
        m_entries << e;
    }
}

void ClipboardHistory::save() const
{
    QJsonArray list;
    for (const Entry &e : m_entries) {
        QJsonObject o{{QStringLiteral("time"), e.time.toSecsSinceEpoch()}, {QStringLiteral("pinned"), e.pinned}};
        if (e.imageFile.isEmpty()) {
            o.insert(QStringLiteral("text"), e.text);
        } else {
            o.insert(QStringLiteral("image"), e.imageFile);
            o.insert(QStringLiteral("width"), e.imageSize.width());
            o.insert(QStringLiteral("height"), e.imageSize.height());
            if (e.recognized) {
                o.insert(QStringLiteral("recognized"), true);
                o.insert(QStringLiteral("imageText"), e.imageText);
            }
        }
        if (!e.app.id.isEmpty()) {
            o.insert(QStringLiteral("app"), e.app.id);
            o.insert(QStringLiteral("appName"), e.app.name);
            o.insert(QStringLiteral("appIcon"), e.app.icon);
        }
        list << o;
    }
    // The history may hold private text: readable by the user only.
    QSaveFile f(QDir(m_dir).filePath(QStringLiteral("history.json")));
    if (f.open(QIODevice::WriteOnly)) {
        f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        f.write(QJsonDocument(list).toJson(QJsonDocument::Compact));
        f.commit();
    }
}

// --------------------------------------------------------- recognition

QStringList ClipboardHistory::defaultRecognizer()
{
    const KConfigGroup config = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("Clipboard"));
    if (!config.readEntry("RecognizeText", true) || QStandardPaths::findExecutable(QStringLiteral("tesseract")).isEmpty())
        return {};
    // Only with the language data installed; otherwise every image would fail.
    const QString languages = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("OCR")).readEntry("Languages", QStringLiteral("eng"));
    const QStringList installed = ScreenTools::ocrLanguages();
    for (const QString &lang : languages.split(u'+'))
        if (!installed.contains(lang))
            return {};
    QStringList command{QStringLiteral("tesseract"), QStringLiteral("{image}"), QStringLiteral("-"), QStringLiteral("-l"), languages};
    if (!QStandardPaths::findExecutable(QStringLiteral("nice")).isEmpty())
        command = QStringList{QStringLiteral("nice"), QStringLiteral("-n"), QStringLiteral("19")} + command;
    return command;
}

void ClipboardHistory::setRecognizer(const QStringList &command)
{
    m_recognizerSet = true;
    m_recognizer = command;
    recognizeNext();
}

void ClipboardHistory::recognizeNext()
{
    if (m_recognizing || m_recognizer.isEmpty())
        return;
    while (!m_toRecognize.isEmpty()) {
        const QString file = m_toRecognize.takeFirst();
        const auto it = std::find_if(m_entries.cbegin(), m_entries.cend(), [&](const Entry &e) { return e.imageFile == file; });
        if (it == m_entries.cend() || it->recognized)
            continue; // deleted meanwhile, or done
        QStringList command = m_recognizer;
        command.replaceInStrings(QStringLiteral("{image}"), QDir(m_dir).filePath(file));
        m_recognizing = new QProcess(this);
        connect(m_recognizing, &QProcess::finished, this, [this, file](int code, QProcess::ExitStatus status) {
            const QString text = QString::fromUtf8(m_recognizing->readAllStandardOutput()).trimmed();
            m_recognizing->deleteLater();
            m_recognizing = nullptr;
            for (Entry &e : m_entries) {
                if (e.imageFile == file) {
                    e.recognized = true;
                    e.imageText = status == QProcess::NormalExit && code == 0 ? text : QString();
                    save();
                    Q_EMIT changed();
                    break;
                }
            }
            recognizeNext();
        });
        QTimer::singleShot(RecognizeTimeout, m_recognizing, [proc = m_recognizing] { proc->kill(); });
        m_recognizing->start(command.first(), command.mid(1));
        return;
    }
}

// ---------------------------------------------------------------- view

ClipboardSource::ClipboardSource(Launcher *launcher, ClipboardHistory *history)
    : Source(launcher)
    , m_history(history)
{
    // Refresh the open view when something is copied, pinned or deleted.
    connect(history, &ClipboardHistory::changed, this, [this] {
        if (this->launcher()->currentSource() == this)
            query(m_lastQuery);
    });
}

QStringList ClipboardSource::filterNames() const
{
    return {tr("All Types"), tr("Text"), tr("Links"), tr("Images"), tr("Files"), tr("Colours")};
}

void ClipboardSource::query(const QString &text)
{
    m_lastQuery = text;
    const QString q = text.trimmed();
    QList<Item> pinned, recent;
    const QList<ClipboardHistory::Entry> entries = m_history->entries();
    Launcher *l = launcher();
    ClipboardHistory *history = m_history;
    const QPalette palette = QGuiApplication::palette();

    for (int i = 0; i < entries.size(); ++i) {
        const ClipboardHistory::Entry &e = entries.at(i);
        const bool image = e.type == ClipboardHistory::Image;
        if (m_filter > 0 && int(e.type) != m_filter - 1)
            continue;
        if (!q.isEmpty() && !(image ? e.imageText : e.text).contains(q, Qt::CaseInsensitive))
            continue;
        Item item;
        item.id = QStringLiteral("clip:%1").arg(i);
        item.section = e.pinned ? tr("Pinned") : dayLabel(e.time);
        // The information panel: where from, what, how much, when.
        item.facts << Fact{tr("Application"), e.app.name.isEmpty() ? tr("Unknown") : e.app.name,
                           e.app.icon.isEmpty() ? QIcon() : QIcon::fromTheme(e.app.icon)};
        item.facts << Fact{tr("Content type"), ClipboardHistory::typeName(e.type), {}};
        if (image) {
            const QString path = m_history->imagePath(e);
            // Named by the text in it, when it has any.
            const QString firstWords = e.imageText.simplified().left(120);
            item.title = firstWords.isEmpty() ? tr("Image (%1 × %2)").arg(e.imageSize.width()).arg(e.imageSize.height()) : firstWords;
            item.icon = QIcon(path);
            item.filePath = path;
            item.facts << Fact{tr("Dimensions"), tr("%1 × %2").arg(e.imageSize.width()).arg(e.imageSize.height()), {}};
            if (l->canPaste())
                item.actions << Action{tr("Paste"), {}, {}, [l, path] { l->pasteImage(path); }};
            item.actions << Action{tr("Copy to Clipboard"), QStringLiteral("edit-copy"), copyKey(l), [l, path] { l->copyImage(path); }};
            if (!e.imageText.isEmpty()) {
                const QString text = e.imageText;
                item.actions << Action{tr("Copy Text in Image"), QStringLiteral("edit-select-text"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_C),
                                       [l, text] { l->copyText(text); }};
            }
        } else {
            item.title = e.text.simplified().left(200);
            item.bareIcon = true;
            if (e.type == ClipboardHistory::Colour)
                item.icon = colourSwatch(parseColour(e.text), palette);
            else
                item.icon = typeGlyph(e.type, palette);
            const QString content = e.text;
            item.previewText = e.text;
            item.facts << Fact{tr("Characters"), QLocale().toString(e.text.size()), {}};
            if (const auto lines = e.text.count(u'\n') + 1; lines > 1)
                item.facts << Fact{tr("Lines"), QLocale().toString(lines), {}};
            if (l->canPaste())
                item.actions << Action{tr("Paste"), {}, {}, [l, content] { l->pasteText(content); }};
            item.actions << Action{tr("Copy to Clipboard"), QStringLiteral("edit-copy"), copyKey(l), [l, content] { l->copyText(content); }};
            if (e.type == ClipboardHistory::Link) {
                const QString address = e.text.trimmed();
                const QUrl url = address.contains(QLatin1String("://")) || address.startsWith(QLatin1String("mailto:"), Qt::CaseInsensitive)
                    ? QUrl(address)
                    : QUrl((address.contains(u'@') ? QStringLiteral("mailto:") : QStringLiteral("https://")) + address);
                item.actions << Action{tr("Open Link"), QStringLiteral("internet-web-browser"), QKeySequence(Qt::CTRL | Qt::Key_O),
                                       [l, url] { l->openUrl(url); }};
            }
        }
        item.facts << Fact{tr("Copied"), copiedAt(e.time), {}};
        item.actions << Action{tr("Add to Paste Stack"), QStringLiteral("view-list-text"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S), [l, e] {
            if (!l->pasteStack()->isActive())
                l->pasteStack()->start();
            l->pasteStack()->add(e);
            l->notify(tr("Added to the paste stack"));
        }, true};
        const bool pin = !e.pinned;
        item.actions << Action{pin ? tr("Pin") : tr("Unpin"), QStringLiteral("pin"), QKeySequence(Qt::CTRL | Qt::Key_P),
                               [history, i, pin] { history->setPinned(i, pin); }, true};
        item.actions << Action{tr("Delete"), QStringLiteral("edit-delete"), QKeySequence(Qt::CTRL | Qt::Key_Backspace),
                               [history, i] { history->remove(i); }, true};
        item.actions << Action{tr("Delete All Unpinned"), QStringLiteral("edit-clear-history"),
                               QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Backspace), [history] { history->clearUnpinned(); }, true};
        (e.pinned ? pinned : recent) << item;
    }
    // Keep history order (newest first) rather than sorting by score.
    QList<Item> items = pinned + recent;
    for (int i = 0; i < items.size(); ++i)
        items[i].score = 1000 - i;
    Q_EMIT resultsReady(items);
}
