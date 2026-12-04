#include "wallpaperplasma.h"

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <cmath>

namespace
{

// A string as a JavaScript literal.
QString quoted(const QString &text)
{
    QString out = QStringLiteral("\"");
    for (const QChar c : text) {
        if (c == u'"' || c == u'\\')
            out += u'\\' + QString(c);
        else if (c.unicode() < 0x20 || c.unicode() == 0x2028 || c.unicode() == 0x2029)
            out += QStringLiteral("\\u%1").arg(int(c.unicode()), 4, 16, QLatin1Char('0'));
        else
            out += c;
    }
    return out + u'"';
}

// The picture of a wallpaper package that suits a screen: the closest
// shape first, then the smallest one that is large enough.
QString packageImage(const QString &folder, QSize screen, bool dark)
{
    QDir images(folder + QStringLiteral("/contents/images_dark"));
    if (!dark || !images.exists())
        images.setPath(folder + QStringLiteral("/contents/images"));
    QString best;
    double bestScore = 0;
    static const QRegularExpression sized(QStringLiteral("^(\\d+)x(\\d+)\\."));
    const double wanted = screen.isEmpty() ? 16.0 / 9 : double(screen.width()) / screen.height();
    for (const QFileInfo &file : images.entryInfoList(QDir::Files, QDir::Name)) {
        const auto m = sized.match(file.fileName());
        if (!m.hasMatch())
            continue;
        const double w = m.captured(1).toDouble(), h = m.captured(2).toDouble();
        if (w <= 0 || h <= 0)
            continue;
        double score = std::abs(w / h - wanted) * 1000;
        score += w >= screen.width() ? (w - screen.width()) / 100000.0 : 1 + (screen.width() - w) / 100000.0;
        if (best.isEmpty() || score < bestScore) {
            best = file.absoluteFilePath();
            bestScore = score;
        }
    }
    return best;
}

} // namespace

namespace WallPlasma
{

QString setScript(const QString &image)
{
    return QStringLiteral("var all = desktops();\n"
                          "for (var i = 0; i < all.length; i++) {\n"
                          "    var d = all[i];\n"
                          "    if (d.wallpaperPlugin != \"org.kde.image\")\n"
                          "        d.wallpaperPlugin = \"org.kde.image\";\n"
                          "    d.currentConfigGroup = [\"Wallpaper\", \"org.kde.image\", \"General\"];\n"
                          "    d.writeConfig(\"Image\", %1);\n"
                          "}\n")
        .arg(quoted(QUrl::fromLocalFile(image).toString(QUrl::FullyEncoded)));
}

QString queryScript()
{
    return QStringLiteral("var all = desktops();\n"
                          "for (var i = 0; i < all.length; i++) {\n"
                          "    var d = all[i];\n"
                          "    d.currentConfigGroup = [\"Wallpaper\", d.wallpaperPlugin, \"General\"];\n"
                          "    var g = d.screen >= 0 ? screenGeometry(d.screen) : {x: 0, y: 0, width: 0, height: 0};\n"
                          "    print([d.screen, d.wallpaperPlugin, g.x + \",\" + g.y + \",\" + g.width + \",\" + g.height,\n"
                          "           d.readConfig(\"FillMode\"), d.readConfig(\"Color\"), d.readConfig(\"Image\")].join(\"\\t\") + \"\\n\");\n"
                          "}\n");
}

QList<Desktop> parseQuery(const QString &reply)
{
    QList<Desktop> list;
    for (const QString &line : reply.split(u'\n', Qt::SkipEmptyParts)) {
        const QStringList f = line.split(u'\t');
        if (f.size() < 6)
            continue;
        Desktop d;
        bool ok = false;
        d.screen = f.at(0).toInt(&ok);
        if (!ok)
            continue;
        d.plugin = f.at(1);
        const QStringList g = f.at(2).split(u',');
        if (g.size() == 4)
            d.geometry = QRect(g.at(0).toInt(), g.at(1).toInt(), g.at(2).toInt(), g.at(3).toInt());
        const int mode = f.at(3).toInt(&ok);
        d.fillMode = ok && mode >= Stretch && mode <= Pad ? mode : int(Crop);
        // A colour is kept as "r,g,b" (or "#rrggbb").
        const QStringList rgb = f.at(4).split(u',');
        if (rgb.size() >= 3)
            d.color = QColor(rgb.at(0).toInt(), rgb.at(1).toInt(), rgb.at(2).toInt());
        else if (QColor::isValidColorName(f.at(4)))
            d.color = QColor::fromString(f.at(4));
        d.image = QStringList(f.mid(5)).join(u'\t').trimmed();
        list << d;
    }
    return list;
}

QDBusMessage evaluate(const QString &script)
{
    QDBusMessage call = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"),
                                                       QStringLiteral("org.kde.PlasmaShell"), QStringLiteral("evaluateScript"));
    call.setArguments({script});
    return call;
}

QString resolveImage(const QString &configured, QSize screenPixels, bool dark)
{
    QString path = configured;
    if (path.startsWith(QLatin1String("file:")))
        path = QUrl(path).toLocalFile();
    if (path.isEmpty()) {
        // Nothing chosen: the global theme's default, or Plasma's own.
        const QString theme = KConfigGroup(KSharedConfig::openConfig(QStringLiteral("kdeglobals")), QStringLiteral("KDE"))
                                  .readEntry("LookAndFeelPackage", QStringLiteral("org.kde.breeze.desktop"));
        const QString defaults = QStandardPaths::locate(QStandardPaths::GenericDataLocation,
                                                        QStringLiteral("plasma/look-and-feel/%1/contents/defaults").arg(theme));
        if (!defaults.isEmpty())
            path = KConfigGroup(KSharedConfig::openConfig(defaults, KConfig::SimpleConfig), QStringLiteral("Wallpaper")).readEntry("Image", QString());
        if (path.isEmpty())
            path = QStringLiteral("Next");
    }
    if (!path.startsWith(u'/'))
        path = QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("wallpapers/") + path, QStandardPaths::LocateDirectory);
    const QFileInfo info(path);
    if (info.isDir())
        return packageImage(info.absoluteFilePath(), screenPixels, dark);
    return info.isFile() ? info.absoluteFilePath() : QString();
}

Placement place(QSize image, QSizeF screen, qreal dpr, int fillMode)
{
    Placement p;
    p.decode = image;
    p.crop = QVector4D(0, 0, 1, 1);
    if (image.isEmpty() || screen.isEmpty() || dpr <= 0)
        return p;
    const double sw = screen.width() * dpr, sh = screen.height() * dpr; // device pixels
    const double iw = image.width(), ih = image.height();
    // The screen, measured in pictures, centred on the picture.
    auto centred = [&p](double w, double h) { p.crop = QVector4D(float((1 - w) / 2), float((1 - h) / 2), float(w), float(h)); };
    // A picture is loaded scaled down to what the screen needs, never up.
    auto decodeScaled = [&p, image, iw, ih](double scale) {
        if (scale < 1)
            p.decode = QSize(std::max(1, int(std::lround(iw * scale))), std::max(1, int(std::lround(ih * scale))));
        else
            p.decode = image;
    };
    switch (fillMode) {
    case Stretch:
        p.decode = QSize(int(std::lround(sw)), int(std::lround(sh))).boundedTo(image);
        break;
    case Fit: {
        const double s = std::min(sw / iw, sh / ih);
        decodeScaled(s);
        centred(sw / (iw * s), sh / (ih * s));
        p.outside = 1;
        break;
    }
    case Tile:
    case TileVertically:
    case TileHorizontally:
        // One picture pixel per logical pixel, from the top left corner.
        p.crop = QVector4D(0, 0, float(screen.width() / iw), float(screen.height() / ih));
        p.outside = 2;
        break;
    case Pad:
        // Unscaled (one picture pixel per logical pixel), centred.
        centred(screen.width() / iw, screen.height() / ih);
        p.outside = 1;
        break;
    case Crop:
    default: {
        const double s = std::max(sw / iw, sh / ih);
        decodeScaled(s);
        centred(sw / (iw * s), sh / (ih * s));
        break;
    }
    }
    return p;
}

int handOverMs(int decodeMs, qreal animationFactor)
{
    const int crossFade = int(std::lround(1000 * std::max<qreal>(0, animationFactor)));
    return std::max(0, decodeMs) * 3 / 2 + crossFade + 250;
}

bool setLockScreen(const QString &image, const QString &config)
{
    KConfig file(config, KConfig::SimpleConfig);
    KConfigGroup greeter = file.group(QStringLiteral("Greeter"));
    const QString plugin = greeter.readEntry("WallpaperPlugin", QStringLiteral("org.kde.image"));
    if (plugin != QLatin1String("org.kde.image"))
        return false;
    KConfigGroup general = greeter.group(QStringLiteral("Wallpaper")).group(QStringLiteral("org.kde.image")).group(QStringLiteral("General"));
    const QString url = QUrl::fromLocalFile(image).toString(QUrl::FullyEncoded);
    general.writeEntry("Image", url);
    general.writeEntry("PreviewImage", url);
    return file.sync();
}

qreal animationFactor()
{
    KConfig globals(QStringLiteral("kdeglobals"));
    return std::max<qreal>(0, globals.group(QStringLiteral("KDE")).readEntry("AnimationDurationFactor", 1.0));
}

} // namespace WallPlasma
