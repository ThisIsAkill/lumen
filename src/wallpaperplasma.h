#pragma once

#include <QColor>
#include <QDBusMessage>
#include <QList>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVector4D>

// Lumen's side of Plasma's wallpaper: reading what each screen shows,
// setting a new picture, and the arithmetic that lets the transition draw
// a picture exactly where Plasma's image wallpaper puts it.
namespace WallPlasma
{
// Plasma's fill modes (QML's Image.fillMode, kept in the wallpaper's FillMode).
enum FillMode { Stretch = 0, Fit = 1, Crop = 2, Tile = 3, TileVertically = 4, TileHorizontally = 5, Pad = 6 };

// A desktop script (org.kde.PlasmaShell.evaluateScript) that shows `image`
// on every desktop of every screen. Only the picture is written: the fill
// mode and background colour stay the user's.
QString setScript(const QString &image);

// A script that prints one line per desktop:
//   screen <TAB> plugin <TAB> x,y,w,h <TAB> fill mode <TAB> colour <TAB> image
QString queryScript();
struct Desktop {
    int screen = -1; // Plasma's number for it; -1 for a desktop of another activity
    QRect geometry; // of that screen, in logical pixels
    QString plugin;
    QString image; // as configured: a file URL, a path, a package, or empty (the default)
    int fillMode = Crop;
    QColor color = Qt::black; // behind a picture that does not cover the screen
};
QList<Desktop> parseQuery(const QString &reply);

// The method call that runs a script in the shell.
QDBusMessage evaluate(const QString &script);

// The file a configured picture stands for: a file URL or path as it is, a
// wallpaper package (a folder with contents/images) as the picture in it
// closest to the screen's shape and size, and nothing at all as the default
// wallpaper of the global theme. Empty when it cannot be told.
QString resolveImage(const QString &configured, QSize screenPixels, bool dark);

// Where a picture lands on a screen.
struct Placement {
    QSize decode; // the size to decode it at (device pixels); Plasma loads it at this size too
    QVector4D crop; // picture uv = xy + screen uv * zw
    int outside = 0; // beyond the picture: 0 nothing shows (it covers), 1 the background colour, 2 it repeats
};
Placement place(QSize image, QSizeF screen, qreal devicePixelRatio, int fillMode);

// How long the last frame of a transition stays up after Plasma was told
// about the new picture: Plasma loads it (about as long as it took us to
// decode it, with a margin) and then cross-fades to it for 1000 ms times
// the animation speed (ImageStackView.qml: veryLongDuration * 2.5).
int handOverMs(int decodeMs, qreal animationFactor);

// The lock screen's picture (kscreenlockerrc); left alone if the lock
// screen uses another kind of wallpaper. `config` is a file name or path.
bool setLockScreen(const QString &image, const QString &config = QStringLiteral("kscreenlockerrc"));

// kdeglobals [KDE] AnimationDurationFactor: 1 by default, 0 for "instant".
qreal animationFactor();
} // namespace WallPlasma
