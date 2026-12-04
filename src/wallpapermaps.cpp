// The contagion map is based on wallfx (home/.local/bin/wallfx) from
// diegoMalagrida/pocket-dots, GPL-3.0: https://github.com/diegoMalagrida/pocket-dots

#include "wallpapermaps.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <queue>
#include <random>

namespace
{

using Field = std::vector<double>;

// Smooth noise: random values on a coarse lattice, eased between its points.
Field valueNoise(std::mt19937 &rng, int w, int h, double scale)
{
    std::uniform_real_distribution<double> unit(0, 1);
    const int nx = int(w / scale) + 3, ny = int(h / scale) + 3;
    Field lattice(size_t(nx) * ny);
    for (double &v : lattice)
        v = unit(rng);
    Field out(size_t(w) * h);
    for (int y = 0; y < h; ++y) {
        const double ys = y / scale;
        const int iy = int(ys);
        double fy = ys - iy;
        fy = fy * fy * (3 - 2 * fy);
        for (int x = 0; x < w; ++x) {
            const double xs = x / scale;
            const int ix = int(xs);
            double fx = xs - ix;
            fx = fx * fx * (3 - 2 * fx);
            const double top = lattice[size_t(iy) * nx + ix] * (1 - fx) + lattice[size_t(iy) * nx + ix + 1] * fx;
            const double bottom = lattice[size_t(iy + 1) * nx + ix] * (1 - fx) + lattice[size_t(iy + 1) * nx + ix + 1] * fx;
            out[size_t(y) * w + x] = top * (1 - fy) + bottom * fy;
        }
    }
    return out;
}

// A separable Gaussian, the edges repeated outwards.
Field blurred(const Field &in, int w, int h, double sigma)
{
    const int r = int(3 * sigma) + 1;
    std::vector<double> kernel(2 * r + 1);
    double sum = 0;
    for (int i = -r; i <= r; ++i)
        sum += kernel[i + r] = std::exp(-i * i / (2 * sigma * sigma));
    for (double &k : kernel)
        k /= sum;
    Field mid(in.size()), out(in.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double v = 0;
            for (int i = -r; i <= r; ++i)
                v += kernel[i + r] * in[size_t(y) * w + std::clamp(x + i, 0, w - 1)];
            mid[size_t(y) * w + x] = v;
        }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double v = 0;
            for (int i = -r; i <= r; ++i)
                v += kernel[i + r] * mid[size_t(std::clamp(y + i, 0, h - 1)) * w + x];
            out[size_t(y) * w + x] = v;
        }
    return out;
}

} // namespace

namespace WallMaps
{

QString cacheDir()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/lumen/wallfx");
}

QString keyFor(const QString &realPath, qint64 size, qint64 mtimeSecs)
{
    const QByteArray text = realPath.toUtf8() + '|' + QByteArray::number(size) + '|' + QByteArray::number(mtimeSecs);
    return QString::fromLatin1(QCryptographicHash::hash(text, QCryptographicHash::Sha1).toHex().left(16));
}

QString key(const QString &imagePath)
{
    const QFileInfo info(imagePath);
    if (!info.isFile())
        return {};
    return keyFor(info.canonicalFilePath(), info.size(), info.lastModified().toSecsSinceEpoch());
}

Subject subject(const QString &imagePath, Outline *maps, const QString &cache)
{
    const QString k = key(imagePath);
    if (k.isEmpty())
        return Subject::Unknown;
    const QString base = cache + u'/' + k;
    QFile meta(base + QStringLiteral(".json"));
    if (!meta.open(QIODevice::ReadOnly))
        return Subject::Unknown;
    const QJsonObject o = QJsonDocument::fromJson(meta.readAll()).object();
    if (o.isEmpty())
        return Subject::Unknown;
    if (!o.value(QLatin1String("ok")).toBool())
        return Subject::None;
    const Outline found{base + QStringLiteral("-field.png"), base + QStringLiteral("-line.png")};
    if (!QFile::exists(found.field) || !QFile::exists(found.line))
        return Subject::Unknown;
    if (maps)
        *maps = found;
    return Subject::Outline;
}

std::vector<quint16> contagionRanks(quint32 seed, int w, int h)
{
    std::mt19937 rng(seed);
    auto uniform = [&rng](double from, double to) { return std::uniform_real_distribution<double>(from, to)(rng); };
    const size_t count = size_t(w) * h;
    if (count == 0)
        return {};
    // The scales were tuned on a 480-cell-wide grid.
    const double k = w / 480.0;
    const Field broad = valueNoise(rng, w, h, uniform(18, 65) * k);
    const Field middle = valueNoise(rng, w, h, uniform(7, 20) * k);
    const Field fine = valueNoise(rng, w, h, std::max(1.0, uniform(2, 6) * k));
    // What a cell costs to cross: cheap valleys the colonies run along,
    // dear ridges they creep over, and per-cell grain, which is what makes
    // the fronts ragged and full of tendrils instead of round stains.
    const double contrast = uniform(5, 9), grain = uniform(0.15, 0.65);
    Field cost(count);
    for (size_t i = 0; i < count; ++i) {
        const double n = 0.52 * broad[i] + 0.30 * middle[i] + 0.18 * fine[i];
        cost[i] = 0.12 + std::exp(contrast * (n - 0.5)) + grain * uniform(0, 1);
    }

    // Dijkstra from the colonies, each with its own starting moment.
    const double inf = std::numeric_limits<double>::infinity();
    Field arrival(count, inf);
    using Entry = std::pair<double, quint32>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> heap;
    const int colonies = std::uniform_int_distribution<int>(6, 12)(rng);
    for (int c = 0; c < colonies; ++c) {
        const int x = std::min(w - 1, int(uniform(0.06, 0.94) * w)), y = std::min(h - 1, int(uniform(0.08, 0.92) * h));
        const double start = uniform(0, std::sqrt(double(count)) * 0.12);
        const quint32 i = quint32(y) * w + x;
        if (start < arrival[i]) {
            arrival[i] = start;
            heap.emplace(start, i);
        }
    }
    static const struct {
        int dx, dy;
        double length;
    } steps[] = {{-1, 0, 1}, {1, 0, 1}, {0, -1, 1}, {0, 1, 1}, {-1, -1, M_SQRT2}, {1, -1, M_SQRT2}, {-1, 1, M_SQRT2}, {1, 1, M_SQRT2}};
    while (!heap.empty()) {
        const auto [t, i] = heap.top();
        heap.pop();
        if (t != arrival[i])
            continue;
        const int x = int(i % w), y = int(i / w);
        for (const auto &s : steps) {
            const int nx = x + s.dx, ny = y + s.dy;
            if (nx < 0 || ny < 0 || nx >= w || ny >= h)
                continue;
            const quint32 j = quint32(ny) * w + nx;
            const double candidate = t + (cost[i] + cost[j]) * 0.5 * s.length;
            if (candidate < arrival[j]) {
                arrival[j] = candidate;
                heap.emplace(candidate, j);
            }
        }
    }

    // Ranked: the n-th cell to arrive gets n / count of the time.
    std::vector<quint32> order(count);
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&arrival](quint32 a, quint32 b) { return arrival[a] < arrival[b]; });
    std::vector<quint16> ranks(count);
    for (size_t n = 0; n < count; ++n)
        ranks[order[n]] = quint16(count > 1 ? double(n) / double(count - 1) * 65535.0 : 0);
    return ranks;
}

QSize contagionCells(QSize screen)
{
    if (screen.isEmpty())
        return {480, 270};
    // 480 cells along the long side; square cells on any shape of screen.
    if (screen.width() >= screen.height())
        return {480, std::max(1, int(std::lround(480.0 * screen.height() / screen.width())))};
    return {std::max(1, int(std::lround(480.0 * screen.width() / screen.height()))), 480};
}

Contagion contagion(quint32 seed, QSize cells)
{
    const int w = cells.width(), h = cells.height();
    const std::vector<quint16> ranks = contagionRanks(seed, w, h);
    Field unit(ranks.size());
    for (size_t i = 0; i < ranks.size(); ++i)
        unit[i] = ranks[i] / 65535.0;
    const Field smooth = blurred(unit, w, h, 2.5);
    // No alpha channel: these are numbers, and a renderer would premultiply them.
    Contagion maps{QImage(w, h, QImage::Format_RGB888), QImage(w, h, QImage::Format_RGB888)};
    for (int y = 0; y < h; ++y) {
        uchar *field = maps.field.scanLine(y), *line = maps.line.scanLine(y);
        for (int x = 0; x < w; ++x) {
            const quint16 a = ranks[size_t(y) * w + x];
            field[3 * x] = uchar(a >> 8);
            field[3 * x + 1] = uchar(a & 255);
            field[3 * x + 2] = 0;
            const quint16 s = quint16(std::clamp(smooth[size_t(y) * w + x] * 65535.0 + 0.5, 0.0, 65535.0));
            line[3 * x] = 0;
            line[3 * x + 1] = uchar(s >> 8);
            line[3 * x + 2] = uchar(s & 255);
        }
    }
    return maps;
}

Tones tones(const QImage &image)
{
    Tones result{QColor(Qt::white), QColor(255, 170, 60)};
    if (image.isNull())
        return result;
    // The picture's palette, roughly: its colours in 4096 bins, and the
    // eight fullest of them (what a palette generator would also find).
    const QImage small = image.scaled(96, 96, Qt::IgnoreAspectRatio, Qt::FastTransformation).convertToFormat(QImage::Format_RGB32);
    struct Bin {
        quint64 r = 0, g = 0, b = 0, n = 0;
    };
    QHash<int, Bin> bins;
    for (int y = 0; y < small.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(small.constScanLine(y));
        for (int x = 0; x < small.width(); ++x) {
            Bin &bin = bins[(qRed(row[x]) >> 4) << 8 | (qGreen(row[x]) >> 4) << 4 | (qBlue(row[x]) >> 4)];
            bin.r += qRed(row[x]);
            bin.g += qGreen(row[x]);
            bin.b += qBlue(row[x]);
            ++bin.n;
        }
    }
    QList<Bin> palette = bins.values();
    std::sort(palette.begin(), palette.end(), [](const Bin &a, const Bin &b) {
        return a.n != b.n ? a.n > b.n : std::tie(a.r, a.g, a.b) > std::tie(b.r, b.g, b.b);
    });
    palette.resize(std::min<qsizetype>(palette.size(), 8));
    double bestLight = -1, bestChroma = -1;
    QColor vivid;
    for (const Bin &bin : palette) {
        const QColor c(int(bin.r / bin.n), int(bin.g / bin.n), int(bin.b / bin.n));
        const double light = 0.299 * c.redF() + 0.587 * c.greenF() + 0.114 * c.blueF();
        const double chroma = c.hslSaturationF() * (1 - std::abs(2 * c.lightnessF() - 1));
        if (light > bestLight) {
            bestLight = light;
            result.ink = c;
        }
        if (chroma > bestChroma) {
            bestChroma = chroma;
            vivid = c;
        }
    }
    // A line has to read on the stage it is drawn on (the old wallpaper,
    // stepped back): a dark picture's lightest tone is lifted to a pale one.
    if (result.ink.lightnessF() < 0.72)
        result.ink = QColor::fromHslF(std::max(0.0f, result.ink.hslHueF()), std::min(result.ink.hslSaturationF(), 0.35f), 0.82f);
    // And the burning edge has to light up, whatever the palette.
    if (vivid.isValid())
        result.ember = QColor::fromHslF(std::max(0.0f, vivid.hslHueF()), std::max(vivid.hslSaturationF(), 0.55f),
                                        std::clamp(vivid.lightnessF(), 0.62f, 0.82f));
    return result;
}

} // namespace WallMaps
