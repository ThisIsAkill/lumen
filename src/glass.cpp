// Based on refract.frag, droplet.frag and chromeedge.frag from
// sudarshanmg/liquid-glass, Copyright (c) 2026 sudarshanmg, MIT licence
// (see LICENSES/liquid-glass-MIT.txt).

#include "glass.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace
{

constexpr float Pi = 3.14159265f;

inline float clamp01(float v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

inline float smoothstep(float a, float b, float x)
{
    const float t = clamp01((x - a) / (b - a));
    return t * t * (3 - 2 * t);
}

inline float mixf(float a, float b, float t)
{
    return a + (b - a) * t;
}

inline float sq(float v)
{
    return v * v;
}

// atan2 to about 1e-4 rad: plenty for where a highlight sits.
inline float fastAtan2(float y, float x)
{
    const float ax = std::fabs(x), ay = std::fabs(y);
    const float a = std::min(ax, ay) / (std::max(ax, ay) + 1e-12f);
    const float s = a * a;
    float r = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
    if (ay > ax)
        r = Pi / 2 - r;
    if (x < 0)
        r = Pi - r;
    return y < 0 ? -r : r;
}

// The difference of two angles, in [0, pi].
inline float wrapDelta(float a, float b)
{
    const float d = a - b + Pi;
    return std::fabs(d - 2 * Pi * std::floor(d / (2 * Pi)) - Pi);
}

inline float lobe(float a, float centre, float width)
{
    return std::exp(-sq(wrapDelta(a, centre) / width));
}

inline float ring(float depth, float at, float width)
{
    return std::exp(-sq((depth - at) / width));
}

struct Rgb {
    float r = 0, g = 0, b = 0;
};

struct Stop {
    float r, g, b, a;
};

// Between two stops of the edge's conic gradient, premultiplied.
inline Rgb lerpStop(float t, float a, float b, const Stop &ca, const Stop &cb)
{
    const float k = clamp01((t - a) / (b - a));
    const float alpha = mixf(ca.a, cb.a, k);
    return {mixf(ca.r, cb.r, k) * alpha, mixf(ca.g, cb.g, k) * alpha, mixf(ca.b, cb.b, k) * alpha};
}

// The streak of light on the rim by angle from the light (degrees, within
// ±180): blue, a white core, warm.
inline Rgb streak(float t)
{
    constexpr Stop B0{0.27f, 0.47f, 1.0f, 0.0f};
    constexpr Stop B1{0.27f, 0.47f, 1.0f, 0.95f};
    constexpr Stop B2{0.63f, 0.78f, 1.0f, 1.0f};
    constexpr Stop W{1.0f, 1.0f, 1.0f, 1.0f};
    constexpr Stop Y{1.0f, 0.93f, 0.78f, 1.0f};
    constexpr Stop O1{1.0f, 0.63f, 0.31f, 0.95f};
    constexpr Stop O0{1.0f, 0.47f, 0.24f, 0.0f};
    if (t < -16)
        return {};
    if (t < -9)
        return lerpStop(t, -16, -9, B0, B1);
    if (t < -5)
        return lerpStop(t, -9, -5, B1, B2);
    if (t < -2)
        return lerpStop(t, -5, -2, B2, W);
    if (t < 1)
        return {1, 1, 1};
    if (t < 4)
        return lerpStop(t, 1, 4, W, Y);
    if (t < 8)
        return lerpStop(t, 4, 8, Y, O1);
    if (t < 16)
        return lerpStop(t, 8, 16, O1, O0);
    return {};
}

// The light inside the glass at relative depth u: white at the rim, cooling
// through blue and violet, then warming out.
inline Rgb spectrum(float u)
{
    const float a = smoothstep(0.0f, 0.35f, u);
    Rgb c{mixf(1, 0.49f, a), mixf(1, 0.65f, a), 1};
    const float b = smoothstep(0.3f, 0.65f, u);
    c = {mixf(c.r, 0.62f, b), mixf(c.g, 0.5f, b), mixf(c.b, 1, b)};
    const float w = smoothstep(0.6f, 1.0f, u);
    return {mixf(c.r, 1, w), mixf(c.g, 0.68f, w), mixf(c.b, 0.42f, w)};
}

// One channel of the source at a point (source pixels), bilinear, clamped
// to its edges.
struct Source {
    const QRgb *bits = nullptr;
    qsizetype stride = 0; // in pixels
    int width = 0;
    int height = 0;

    inline float tap(float x, float y, int shift) const
    {
        x = std::clamp(x - 0.5f, 0.0f, float(width - 1));
        y = std::clamp(y - 0.5f, 0.0f, float(height - 1));
        const int x0 = int(x), y0 = int(y);
        const int x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
        const float fx = x - x0, fy = y - y0;
        const QRgb *top = bits + y0 * stride;
        const QRgb *bottom = bits + y1 * stride;
        const float a = mixf(float((top[x0] >> shift) & 0xff), float((top[x1] >> shift) & 0xff), fx);
        const float b = mixf(float((bottom[x0] >> shift) & 0xff), float((bottom[x1] >> shift) & 0xff), fx);
        return mixf(a, b, fy) * (1.0f / 255.0f);
    }
};

} // namespace

QImage Glass::render(const Rim &rim)
{
    const float width = float(rim.size.width()), height = float(rim.size.height());
    const float scale = float(rim.scale);
    const float offX = float(rim.offset.x()), offY = float(rim.offset.y());
    const int iw = int(std::ceil((width + offX + 2 * Margin) * scale));
    const int ih = int(std::ceil((height + offY + 2 * Margin) * scale));
    if (width < 1 || height < 1 || iw <= 0 || ih <= 0)
        return {};
    QImage out(iw, ih, QImage::Format_ARGB32_Premultiplied);
    out.fill(0);
    out.setDevicePixelRatio(rim.scale);

    const float hx = width / 2, hy = height / 2;
    const float r = std::min(float(rim.radius), std::min(hx, hy));
    const float angle = float(rim.angle);

    // Refraction.
    Source src;
    const bool bends = rim.source && !rim.source->isNull() && rim.source->format() == QImage::Format_RGB32 && rim.refraction > 0.01;
    if (bends) {
        src.bits = reinterpret_cast<const QRgb *>(rim.source->constBits());
        src.stride = rim.source->bytesPerLine() / 4;
        src.width = rim.source->width();
        src.height = rim.source->height();
    }
    const float bendRim = std::min(18.0f, std::min(width, height) * 0.4f); // depth of the bending band
    const float bendStrength = float(rim.refraction);
    const float srcScale = float(rim.sourceScale);
    const float srcX = float(rim.sourcePos.x()), srcY = float(rim.sourcePos.y());

    // The droplet.
    const float drop = float(rim.droplet);
    const float dropScale = std::min(hy, 24.0f) / 24.0f; // 1 at capsule height, less if thinner

    // The chrome edge.
    const float chrome = float(rim.chrome);
    const float k = float(rim.bandScale);
    const float glowDepth = 5 * k + 1; // how far the corner glow reaches in
    const float bloomOut = rim.bloomOut ? 1.0f : 0.0f;
    const float angleDeg = angle * 180 / Pi;
    // How squarely the light faces each corner (top-left, top-right,
    // bottom-right, bottom-left).
    float facing[4], cornerX[4], cornerY[4];
    for (int i = 0; i < 4; ++i) {
        const float sx = (i == 1 || i == 2) ? 1.0f : -1.0f, sy = i < 2 ? -1.0f : 1.0f;
        facing[i] = std::pow(std::max(0.0f, std::cos(std::atan2(sx, -sy) - angle)), 8.0f);
        cornerX[i] = sx * hx;
        cornerY[i] = sy * hy;
    }

    const int band = int(std::ceil((Margin + Inside + 1) * scale));
    for (int y = 0; y < ih; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        const bool whole = y < band || y >= ih - band || iw <= 2 * band;
        const float py = (y + 0.5f) / scale - Margin - offY;
        const float vy = py - hy;
        for (int x = 0; x < iw; ++x) {
            if (!whole && x == band)
                x = iw - band; // the middle of the shape: nothing there
            const float px = (x + 0.5f) / scale - Margin - offX;
            const float vx = px - hx;

            // Signed distance to the rounded edge (< 0 inside) and the
            // outward normal.
            const float qx = std::fabs(vx) - (hx - r), qy = std::fabs(vy) - (hy - r);
            float d, nx, ny;
            if (qx > 0 && qy > 0) {
                const float len = std::sqrt(qx * qx + qy * qy);
                d = len - r;
                nx = std::copysign(qx / len, vx);
                ny = std::copysign(qy / len, vy);
            } else if (qx > qy) {
                d = qx - r;
                nx = std::copysign(1.0f, vx);
                ny = 0;
            } else {
                d = qy - r;
                nx = 0;
                ny = std::copysign(1.0f, vy);
            }
            if (d > 8 || d < -float(Inside))
                continue;

            float cr = 0, cg = 0, cb = 0, ca = 0; // premultiplied

            if (bends && d <= 0.5f && d >= -bendRim) {
                const float t = clamp01(1 + d / bendRim); // 1 at the edge, 0 deeper than the band
                const float bend = t * t * t;
                const float a = 0.85f * bend * bendStrength * clamp01(0.5f - d);
                if (a > 0.003f) {
                    // Always outside the shape.
                    const float reach = -d + 2 + bend * bendRim * 1.3f;
                    const float sx = (srcX + px + nx * reach) * srcScale, sy = (srcY + py + ny * reach) * srcScale;
                    const float fan = bend * 3 * bendStrength * srcScale;
                    cr = src.tap(sx + nx * fan, sy + ny * fan, 16) * a;
                    cg = src.tap(sx, sy, 8) * a;
                    cb = src.tap(sx - nx * fan, sy - ny * fan, 0) * a;
                    ca = a;
                }
            }

            const float depth = -d;
            // The angle around the shape, normalised by its half-size so the
            // light lands on the corner it points at whatever the aspect.
            float ang = 0;
            bool haveAngle = false;
            auto around = [&] {
                if (!haveAngle) {
                    ang = fastAtan2(vx / hx, -vy / hy);
                    haveAngle = true;
                }
                return ang;
            };

            if (drop > 0.005f && d <= 0.5f) {
                const float inside = 1 - smoothstep(-0.5f, 0.5f, d);
                float lr = 0, lg = 0, lb = 0;
                if (depth < 12 * dropScale) {
                    // Entry highlight, prism-split; exit caustic on the far
                    // side, warm with a blue fringe further in.
                    const float near = depth < 5 * dropScale ? lobe(around(), angle, 0.55f) * 0.5f : 0;
                    const float far = lobe(around(), angle + Pi, 0.7f);
                    if (near > 0.002f) {
                        lr = ring(depth, 1.4f * dropScale, 0.8f * dropScale) * near;
                        lg = ring(depth, 1.8f * dropScale, 0.8f * dropScale) * near;
                        lb = ring(depth, 2.2f * dropScale, 0.8f * dropScale) * near;
                    }
                    if (far > 0.002f) {
                        const float warm = ring(depth, 3.2f * dropScale, 1.5f * dropScale) * 0.32f * far;
                        const float cool = ring(depth, 5.6f * dropScale, 1.6f * dropScale) * 0.18f * far;
                        lr += 1.0f * warm + 0.5f * cool;
                        lg += 0.82f * warm + 0.66f * cool;
                        lb += 0.58f * warm + 1.0f * cool;
                    }
                }
                const float la = clamp01(std::max(lr, std::max(lg, lb)));
                // The lens: a wide darkening towards the edge (let go of
                // before the band ends, where the shader ran on).
                const float dark = 0.12f * std::exp(-depth / (14 * dropScale)) * (1 - la) * (1 - smoothstep(16.0f, float(Inside), depth));
                const float amount = inside * drop;
                const float a = clamp01((la + dark) * amount);
                cr = lr * amount + cr * (1 - a);
                cg = lg * amount + cg * (1 - a);
                cb = lb * amount + cb * (1 - a);
                ca = a + ca * (1 - a);
            }

            if (chrome > 0.005f && d >= -(glowDepth + 1)) {
                float er = 0, eg = 0, eb = 0;
                float t = around() * 180 / Pi - angleDeg + 180;
                t = t - 360 * std::floor(t / 360) - 180;
                if (t > -16 && t < 16) {
                    // The 1.5 px rim just inside the edge, and its bloom.
                    const Rgb light = streak(t);
                    const float dr = d + 0.75f;
                    const float line = 1 - smoothstep(0.75f, 1.35f, std::fabs(dr));
                    const float bloom = std::exp(-sq((dr + 0.75f) / 3.2f)) * 0.32f * (d > 0 ? bloomOut : 1.0f);
                    er = light.r * (line + bloom);
                    eg = light.g * (line + bloom);
                    eb = light.b * (line + bloom);
                }
                if (depth > 0) {
                    // Corner glow: every corner adds, by how squarely the
                    // light faces it and how near the pixel is to its point.
                    float w = 0;
                    for (int i = 0; i < 4; ++i) {
                        if (facing[i] < 0.001f)
                            continue;
                        const float dist = std::hypot(vx - cornerX[i], vy - cornerY[i]);
                        const float mask = dist < 26 * k ? mixf(1.0f, 0.75f, dist / (26 * k))
                                                         : mixf(0.75f, 0.0f, clamp01((dist - 26 * k) / (64 * k)));
                        w += facing[i] * mask;
                    }
                    w = std::min(w, 1.0f);
                    if (w > 0.001f) {
                        const float u = clamp01(depth / glowDepth);
                        const float fall = std::exp(-3 * u) * (1 - smoothstep(0.75f, 1.0f, u)) * 0.8f * w;
                        const Rgb glow = spectrum(u);
                        // Screened over the rim.
                        er = 1 - (1 - er) * (1 - glow.r * fall);
                        eg = 1 - (1 - eg) * (1 - glow.g * fall);
                        eb = 1 - (1 - eb) * (1 - glow.b * fall);
                    }
                }
                er = clamp01(er) * chrome;
                eg = clamp01(eg) * chrome;
                eb = clamp01(eb) * chrome;
                const float a = std::max(er, std::max(eg, eb));
                if (a > 0) {
                    cr = er + cr * (1 - a);
                    cg = eg + cg * (1 - a);
                    cb = eb + cb * (1 - a);
                    ca = a + ca * (1 - a);
                }
            }

            if (ca <= 0.002f)
                continue;
            ca = clamp01(ca);
            const int a8 = int(ca * 255 + 0.5f);
            const auto channel = [&](float c) { return std::min(a8, int(clamp01(c) * 255 + 0.5f)); };
            line[x] = qRgba(channel(cr), channel(cg), channel(cb), a8);
        }
    }
    return out;
}

void Glass::draw(QPainter &p, const QPointF &topLeft, const QImage &band)
{
    if (band.isNull())
        return;
    const qreal scale = band.devicePixelRatio();
    const QSizeF size = QSizeF(band.size()) / scale;
    const QPointF origin = QPointF(std::floor(topLeft.x()), std::floor(topLeft.y())) - QPointF(Margin, Margin);
    const qreal edge = Margin + Inside + 1;
    auto strip = [&](const QRectF &part) {
        if (part.width() > 0 && part.height() > 0)
            p.drawImage(part.translated(origin), band, QRectF(part.topLeft() * scale, part.size() * scale));
    };
    if (size.width() <= 2 * edge || size.height() <= 2 * edge) {
        strip(QRectF(QPointF(0, 0), size));
        return;
    }
    strip(QRectF(0, 0, size.width(), edge));
    strip(QRectF(0, size.height() - edge, size.width(), edge));
    strip(QRectF(0, edge, edge, size.height() - 2 * edge));
    strip(QRectF(size.width() - edge, edge, edge, size.height() - 2 * edge));
}
