#pragma once

// The contagion map is based on wallfx (home/.local/bin/wallfx) from
// diegoMalagrida/pocket-dots, GPL-3.0: https://github.com/diegoMalagrida/pocket-dots

#include <QColor>
#include <QImage>
#include <QSize>
#include <QString>

#include <vector>

// The maps the wallpaper transition's shader reads. A transition decides,
// pixel by pixel, WHEN the new wallpaper arrives; that "when" is a map.
//
// OUTLINE maps belong to one wallpaper (its subject's silhouette) and are
// made ahead of time by share/lumen/wallfx-cutout.py, which needs a neural
// network; here they are only found in the cache. CONTAGION maps do not
// depend on the picture, so they are made here, fresh for every change.
namespace WallMaps
{
// ~/.cache/lumen/wallfx
QString cacheDir();

// The cache key of a wallpaper: the first 16 hex digits of
// sha1("<real path>|<size>|<mtime in seconds>"), as the helper computes it.
// A changed file gets a new key, and so new maps.
QString keyFor(const QString &realPath, qint64 size, qint64 mtimeSecs);
QString key(const QString &imagePath); // empty when the file is missing

enum class Subject {
    Unknown, // not looked at yet
    Outline, // has a clear subject, and its maps are there
    None, // looked at: nothing to outline
};
struct Outline {
    QString field; // <key>-field.png
    QString line; // <key>-line.png
};
Subject subject(const QString &imagePath, Outline *maps = nullptr, const QString &cache = cacheDir());

// A contagion: 6–12 colonies land at random places and moments and eat
// through the old wallpaper along a noise field (Dijkstra over its cost).
// The result is each cell's moment, ranked so that the covered area grows
// evenly: at 30 % of the transition, 30 % of the screen is new.
std::vector<quint16> contagionRanks(quint32 seed, int width, int height);

struct Contagion {
    QImage field; // each cell's moment: R high byte, G low byte
    QImage line; // the same, blurred, for the glow on the front: G high, B low
};
// `cells` is 480 x 270 on a 16:9 screen: 4 px cells at 1080p.
Contagion contagion(quint32 seed, QSize cells);
QSize contagionCells(QSize screen);

// The two colours the transition borrows from the new wallpaper: `ink`, its
// lightest common tone (the outline's line), and `ember`, its most vivid
// one, lifted so that it lights up (the contagion's burning edge).
struct Tones {
    QColor ink;
    QColor ember;
};
Tones tones(const QImage &image);
} // namespace WallMaps
