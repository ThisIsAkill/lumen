#pragma once

// The light on Lumen's glass: the rim that bends what is behind the panel,
// the droplet highlight inside it and the prismatic edge.
//
// Based on refract.frag, droplet.frag and chromeedge.frag from
// sudarshanmg/liquid-glass, Copyright (c) 2026 sudarshanmg, MIT licence
// (see LICENSES/liquid-glass-MIT.txt). The shaders' maths is carried over to
// the CPU and evaluated only where it shows: a band along the shape's edge.

#include <QImage>
#include <QPointF>
#include <QSizeF>

namespace Glass
{

constexpr int Margin = 10; // the picture reaches this far outside the shape (the edge's bloom)
constexpr int Inside = 26; // and this far into it: nothing is drawn deeper

struct Rim {
    QSizeF size;      // the rounded shape, logical px
    qreal radius = 0;
    qreal scale = 1;  // picture pixels per logical pixel
    QPointF offset;   // the shape's top-left within its pixel (0–1), so a moving shape stays on the pixel grid

    // Refraction: every sample is taken from outside the shape, pulled in
    // and compressed towards the rim, the colours fanned out a little.
    const QImage *source = nullptr; // what is behind (Format_RGB32), or none
    QPointF sourcePos;              // the shape's top-left in the source, logical px
    qreal sourceScale = 1;          // source pixels per logical pixel
    qreal refraction = 0;           // 0..1

    // The droplet: a thin highlight inside the rim facing the light, its
    // caustic on the far side, a gentle darkening towards the edge.
    qreal droplet = 0;

    // The chrome edge: a rim lit from one direction and coloured along the
    // edge like a prism, its bloom, and soft bands in the corner it faces.
    qreal chrome = 0;      // intensity
    qreal bandScale = 1;   // depth of the corner bands
    bool bloomOut = true;  // the bloom may spill outside (not on light glass)

    qreal angle = -0.78539816339744831; // the light: radians, 0 = up, clockwise
};

// The band, premultiplied, about (size + 2 * Margin) * scale pixels with
// the shape's top-left at (Margin, Margin) + offset logical. Transparent in
// the middle.
QImage render(const Rim &rim);

// Draws a rendered band with its shape's top-left at `topLeft` (the
// fraction of a pixel belongs in Rim::offset): only the four strips that
// can hold anything.
void draw(class QPainter &p, const QPointF &topLeft, const QImage &band);

} // namespace Glass
