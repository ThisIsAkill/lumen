#include "resultview.h"
#include "glass.h"
#include "numberwords.h"

#include <chrome.h>

#include <QFontDatabase>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>

void ResultModel::setItems(const QList<Item> &items)
{
    beginResetModel();
    m_items = items;
    endResetModel();
}

const Item *ResultModel::itemAt(int row) const
{
    return row >= 0 && row < m_items.size() ? &m_items.at(row) : nullptr;
}

int ResultModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

Qt::ItemFlags ResultModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractListModel::flags(index);
    if (const Item *item = itemAt(index.row()); item && !item->filePath.isEmpty())
        f |= Qt::ItemIsDragEnabled;
    return f;
}

QStringList ResultModel::mimeTypes() const
{
    return {QStringLiteral("text/uri-list")};
}

QMimeData *ResultModel::mimeData(const QModelIndexList &indexes) const
{
    QList<QUrl> urls;
    for (const QModelIndex &index : indexes)
        if (const Item *item = itemAt(index.row()); item && !item->filePath.isEmpty())
            urls << QUrl::fromLocalFile(item->filePath);
    if (urls.isEmpty())
        return nullptr;
    auto *data = new QMimeData;
    data->setUrls(urls);
    return data;
}

QVariant ResultModel::data(const QModelIndex &index, int role) const
{
    const Item *item = itemAt(index.row());
    if (!item)
        return {};
    switch (role) {
    case Qt::DisplayRole:
        return item->title;
    case Qt::DecorationRole:
        return item->icon;
    case SubtitleRole:
        return item->subtitle;
    case KindRole:
        return item->kind;
    case KeyKindRole:
        return item->keyKind;
    case GroupRole:
        return int(groupOf(*item));
    case FractionRole:
        return item->fraction;
    case IdRole:
        return item->id;
    case BareIconRole:
        return item->bareIcon;
    case ExpressionRole:
        return item->expression;
    case CaptionRole: {
        const Item *above = itemAt(index.row() - 1);
        // The first row of a section carries its label.
        if (!item->section.isEmpty())
            return !above || above->section != item->section ? item->section : QString();
        if (groupOf(*item) == Calculator)
            return tr("Calculator");
        // The first fallback row carries the caption for all of them.
        if (groupOf(*item) == Fallback && (!above || groupOf(*above) != Fallback))
            return tr("Use “%1” with…").arg(m_searchText);
        return {};
    }
    default:
        return {};
    }
}

ResultModel::Group ResultModel::groupOf(const Item &item)
{
    if (!item.expression.isEmpty())
        return Calculator;
    if (item.id.startsWith(QLatin1String("answer:")))
        return Answer;
    if (item.id.startsWith(QLatin1String("weather-day:")))
        return Forecast;
    if (item.id.startsWith(QLatin1String("timer:")))
        return Timer;
    if (item.id.startsWith(QLatin1String("event:")))
        return Event;
    if (item.id == QLatin1String("media:now-playing"))
        return NowPlaying;
    if (item.id.startsWith(QLatin1String("favourite:")))
        return Favourite;
    if (item.id == QLatin1String("lumen:focus"))
        return Focus;
    if (item.id == QLatin1String("lumen:paste-stack"))
        return Stack;
    if (item.id.startsWith(QLatin1String("stack:")))
        return StackEntry;
    if (item.id.startsWith(QLatin1String("output-line:")))
        return OutputLine;
    if (item.id == QLatin1String("output:running"))
        return Running;
    if (item.id.startsWith(QLatin1String("calculation:")))
        return Calculation;
    if (item.id.startsWith(QLatin1String("theme:")) || item.id.startsWith(QLatin1String("accent:")))
        return Choice;
    if (item.id.startsWith(QLatin1String("fallback:")))
        return Fallback;
    return Plain;
}

int ResultModel::sectionOf(Group group)
{
    switch (group) {
    case Answer:
    case Forecast: // the forecast belongs to the weather card above it
        return 1;
    case Timer:
    case Event: // what is happening right now
    case Focus:
    case Stack:
        return 2;
    case NowPlaying:
        return 3;
    case Favourite:
        return 4;
    case Fallback:
        return 5;
    case Plain:
    case StackEntry:
    case OutputLine:
    case Running:
    case Calculation:
    case Choice:
    case Calculator:
        break;
    }
    return 0;
}

// ---------------------------------------------------------------- key caps

namespace KeyCaps
{
namespace
{
constexpr int CapPad = 5;   // horizontal padding inside a cap
constexpr int CapGap = 3;   // between the caps of one shortcut
constexpr int CapHeight = 18;
constexpr qreal CapRadius = 6;

QFont capFont(const QFont &base)
{
    QFont font = base;
    font.setPixelSize(11);
    font.setWeight(QFont::Normal);
    return font;
}

// "Ctrl+Return" → "Ctrl", "↵". A trailing "+" is the plus key itself. Of
// several combinations ("Ctrl+S, Ctrl+Shift+S") only the first is shown.
QStringList tokens(const QString &allKeys)
{
    const QString keys = allKeys.section(QStringLiteral(", "), 0, 0);
    QStringList out = keys.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (keys.endsWith(QLatin1Char('+')))
        out << QStringLiteral("+");
    for (QString &key : out) {
        if (key == QLatin1String("Return") || key == QLatin1String("Enter"))
            key = QStringLiteral("↵");
        else if (key == QLatin1String("Backspace"))
            key = QStringLiteral("⌫");
        else if (key == QLatin1String("Escape"))
            key = QStringLiteral("esc");
    }
    return out;
}

int capWidth(const QFontMetrics &fm, const QString &key, int height)
{
    return qMax(height, fm.horizontalAdvance(key) + 2 * CapPad);
}
} // namespace

int height(const QFont &)
{
    return CapHeight;
}

int width(const QFont &base, const QString &keys)
{
    const QFontMetrics fm(capFont(base));
    const int h = height(base);
    int total = 0;
    const QStringList keyList = tokens(keys);
    for (const QString &key : keyList)
        total += capWidth(fm, key, h) + (total ? CapGap : 0);
    return total;
}

int draw(QPainter &p, const QRect &rect, const QString &keys, const QPalette &palette, Qt::Alignment align, qreal pressed)
{
    const QFont font = capFont(p.font());
    const QFontMetrics fm(font);
    const int h = height(p.font());
    const int total = width(p.font(), keys);
    const bool dark = Chrome::isDark(palette);
    const QColor accent = palette.color(QPalette::Highlight);

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font);
    // A cap is a faint rounded tile with a hairline around it. Pressed, it
    // sinks a little and takes a wash of the accent.
    const QColor ink = palette.color(QPalette::WindowText);
    const QColor face = Chrome::mix(Chrome::withAlpha(ink, 15), Chrome::withAlpha(accent, dark ? 120 : 70), pressed);
    const QColor edge = Chrome::mix(Chrome::withAlpha(ink, 20), Chrome::withAlpha(accent, dark ? 160 : 120), pressed);
    const QColor text = Chrome::mix(Chrome::mutedText(palette), dark ? accent.lighter(135) : accent.darker(130), pressed);
    const qreal sink = 1.0 * pressed; // how far the cap has gone down
    qreal x = align & Qt::AlignRight ? rect.right() + 1 - total : rect.left();
    const qreal y = rect.top() + (rect.height() - h) / 2.0;
    const QStringList keyList = tokens(keys);
    for (const QString &key : keyList) {
        const int w = capWidth(fm, key, h);
        const QRectF cap(x + 0.5, y + 0.5 + sink, w - 1, h - 1);
        p.setPen(QPen(edge, 1.0));
        p.setBrush(face);
        p.drawRoundedRect(cap, CapRadius, CapRadius);
        p.setPen(text);
        p.drawText(cap, Qt::AlignCenter, key);
        x += w + CapGap;
    }
    p.restore();
    return total;
}
} // namespace KeyCaps

// ---------------------------------------------------------------- delegate

namespace
{
constexpr int RowInset = 8;      // row highlight to list edge
constexpr int RowRadius = 14;
constexpr int IconTile = 34;     // the accent tile behind a card's icon
constexpr int IconSize = 28;
constexpr int IconInset = 12;    // row highlight to the icon
constexpr int TextGap = 14;      // the icon to the text
constexpr int EdgeInset = 14;    // the row highlight to the "↵" at its right
constexpr int EnterRoom = 24;    // kept for that "↵", so the kind does not shift when a row is selected
constexpr qreal EdgeLight = 0.35; // the highlight's chrome edge
constexpr qreal BadgeRadius = 7; // the star or playing badge on a tile's corner
constexpr int BarHeight = 3;     // the fraction bar under a card's text
constexpr int BarWidth = 140;
constexpr int ForecastIcon = 22; // a forecast row's bare icon
constexpr int CaptionInset = 14; // caption and divider inset from the row highlight
constexpr int SettleRise = 7;    // how far below its place a new row starts
constexpr int SlideDistance = 28; // how far aside a view's content starts
constexpr int SettleRows = 7;    // rows staggered one after the other; the rest arrive with the last

// A five-pointed star centred on c.
QPainterPath starPath(const QPointF &c, qreal outer)
{
    QPainterPath star;
    const qreal inner = outer * 0.45;
    for (int i = 0; i < 10; ++i) {
        const qreal angle = -M_PI / 2 + i * M_PI / 5;
        const qreal radius = i % 2 ? inner : outer;
        const QPointF point = c + QPointF(std::cos(angle) * radius, std::sin(angle) * radius);
        i ? star.lineTo(point) : star.moveTo(point);
    }
    star.closeSubpath();
    return star;
}

// A small accent disc on the tile's top-right corner, rimmed with the
// well's tone so it stands clear of the icon, with a white glyph inside: a
// star (a favourite), three bars (something playing), a clock face (a
// running timer) or a calendar leaf (the next event).
void drawBadge(QPainter *p, const QRect &tile, ResultModel::Group group, const QPalette &pal)
{
    const QPointF c(tile.right() - 3, tile.top() + 4);
    const QColor ink = pal.color(QPalette::HighlightedText);
    p->setPen(QPen(pal.color(QPalette::Base), 2.0));
    p->setBrush(pal.color(QPalette::Highlight));
    p->drawEllipse(c, BadgeRadius, BadgeRadius);
    p->setPen(Qt::NoPen);
    p->setBrush(ink);
    switch (group) {
    case ResultModel::Favourite:
        p->drawPath(starPath(c + QPointF(0, 0.4), 4.2));
        break;
    case ResultModel::Timer:
        // A clock face with its hands at ten past ten.
        p->setPen(QPen(ink, 1.2, Qt::SolidLine, Qt::RoundCap));
        p->setBrush(Qt::NoBrush);
        p->drawEllipse(c, 3.8, 3.8);
        p->drawLine(c, c + QPointF(0, -2.6));
        p->drawLine(c, c + QPointF(1.9, 0.8));
        break;
    case ResultModel::Event:
        // A calendar leaf: a page with a heavier top edge.
        p->drawRoundedRect(QRectF(c.x() - 3.6, c.y() - 3.4, 7.2, 7.0), 1.2, 1.2);
        p->setBrush(pal.color(QPalette::Highlight));
        p->drawRect(QRectF(c.x() - 2.6, c.y() - 0.6, 5.2, 3.2));
        break;
    case ResultModel::Focus:
        // A target: a ring around a dot.
        p->setPen(QPen(ink, 1.3));
        p->setBrush(Qt::NoBrush);
        p->drawEllipse(c, 3.8, 3.8);
        p->setPen(Qt::NoPen);
        p->setBrush(ink);
        p->drawEllipse(c, 1.5, 1.5);
        break;
    case ResultModel::Stack:
        // Two sheets, one behind the other.
        p->drawRoundedRect(QRectF(c.x() - 2.2, c.y() - 3.8, 6.0, 6.0), 1.0, 1.0);
        p->setPen(QPen(pal.color(QPalette::Highlight), 1.0));
        p->drawRoundedRect(QRectF(c.x() - 4.0, c.y() - 2.0, 6.0, 6.0), 1.0, 1.0);
        break;
    default:
        // Three bars of different heights: a still of an equaliser.
        for (int i = 0; i < 3; ++i) {
            const qreal h = i == 1 ? 7 : 4.5;
            p->drawRoundedRect(QRectF(c.x() - 3.6 + i * 2.6, c.y() + 3.5 - h, 1.6, h), 0.8, 0.8);
        }
        break;
    }
}

// A hairline along the last pixel row of the item, below the highlight.
void drawGroupDivider(QPainter *p, const QRect &row, const QPalette &pal)
{
    p->setPen(Chrome::withAlpha(pal.color(QPalette::WindowText), Chrome::isDark(pal) ? 48 : 34));
    const qreal y = row.bottom() + 0.5;
    p->drawLine(QPointF(row.left() + RowInset + CaptionInset, y), QPointF(row.right() - RowInset - CaptionInset + 1, y));
}

// The band over the first row of a group: the caption in small muted text,
// so the rows below read as "Use “text” with …" or "Today" without a header
// row in the model. The fallbacks' band is ruled off from the results above
// with a hairline, like a section divider.
void drawCaptionBand(QPainter *p, const QRect &band, const QString &caption, const QStyleOptionViewItem &option, bool ruled)
{
    const QPalette &pal = option.palette;
    if (ruled) {
        p->setPen(Chrome::withAlpha(pal.color(QPalette::WindowText), Chrome::isDark(pal) ? 48 : 34));
        const qreal y = band.top() + 1.5;
        p->drawLine(QPointF(band.left() + RowInset + CaptionInset, y), QPointF(band.right() - RowInset - CaptionInset + 1, y));
    }
    const QFont font = Chrome::scaledFont(option.font, 0.84, QFont::DemiBold);
    p->setFont(font);
    p->setPen(Chrome::mutedText(pal));
    const QRect text(band.left() + RowInset + CaptionInset, band.top() + 3, band.width() - 2 * (RowInset + CaptionInset), band.height() - 3);
    p->drawText(text, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(font).elidedText(caption, Qt::ElideMiddle, text.width()));
}

// The paste stack's order on a tile's corner: an accent disc (a pill for
// two digits) for the item that is pasted next, a muted one for the rest.
void drawNumberBadge(QPainter *p, const QRect &tile, int number, const QPalette &pal)
{
    const QFont font = Chrome::scaledFont(p->font(), 0.72, QFont::Bold);
    const QFontMetrics fm(font);
    const QString text = QString::number(number);
    const qreal w = qMax(2 * BadgeRadius, fm.horizontalAdvance(text) + 7.0);
    const QRectF badge(tile.right() + 4 - w, tile.top() - 3, w, 2 * BadgeRadius);
    const bool next = number == 1;
    p->setPen(QPen(pal.color(QPalette::Base), 2.0));
    p->setBrush(next ? pal.color(QPalette::Highlight) : Chrome::mix(pal.color(QPalette::WindowText), pal.color(QPalette::Base), 0.45));
    p->drawRoundedRect(badge, BadgeRadius, BadgeRadius);
    p->setFont(font);
    p->setPen(next ? pal.color(QPalette::HighlightedText) : pal.color(QPalette::Base));
    p->drawText(badge, Qt::AlignCenter, text);
}

// An open arc in the accent colour: a still of a spinner, for the row of a
// program that is still running.
void drawSpinner(QPainter *p, const QRect &tile, const QPalette &pal)
{
    const QRectF ring(tile.center().x() - 7.5, tile.center().y() - 6.5, 16, 16);
    p->setPen(QPen(Chrome::withAlpha(pal.color(QPalette::Highlight), 70), 2.4, Qt::SolidLine, Qt::RoundCap));
    p->setBrush(Qt::NoBrush);
    p->drawEllipse(ring);
    p->setPen(QPen(pal.color(QPalette::Highlight), 2.4, Qt::SolidLine, Qt::RoundCap));
    p->drawArc(ring, 90 * 16, -250 * 16);
}

// The number of an output line where the icon tile would be, so the lines
// read as what a program printed.
void drawLineNumber(QPainter *p, const QRect &gutter, int number, const QPalette &pal)
{
    QFont font = Chrome::scaledFont(p->font(), 0.8);
    font.setFeature(QFont::Tag("tnum"), 1);
    p->setFont(font);
    p->setPen(Chrome::mix(pal.color(QPalette::Text), pal.color(QPalette::Base), 0.55));
    p->drawText(gutter, Qt::AlignVCenter | Qt::AlignRight, QString::number(number));
}

// A thin rounded bar, `fraction` of it filled with the accent colour.
void drawFractionBar(QPainter *p, const QRect &bar, qreal fraction, const QPalette &pal)
{
    const bool dark = Chrome::isDark(pal);
    p->setPen(Qt::NoPen);
    p->setBrush(Chrome::withAlpha(pal.color(QPalette::WindowText), dark ? 40 : 26));
    p->drawRoundedRect(QRectF(bar), bar.height() / 2.0, bar.height() / 2.0);
    const qreal filled = std::clamp(fraction, 0.0, 1.0) * bar.width();
    if (filled >= 1) {
        p->setBrush(pal.color(QPalette::Highlight));
        p->drawRoundedRect(QRectF(bar.left(), bar.top(), qMax<qreal>(filled, bar.height()), bar.height()), bar.height() / 2.0,
                           bar.height() / 2.0);
    }
}

// The kind of an event row ("In 5 min", "Now") as an accent-tinted chip,
// so the imminent stands out from the plain grey kinds; on the selected
// row's tint it is filled more strongly. Returns its width.
int drawAccentChip(QPainter *p, const QRect &area, const QString &text, const QPalette &pal, bool selected)
{
    const QFont font = Chrome::scaledFont(p->font(), 0.86, QFont::DemiBold);
    const QFontMetrics fm(font);
    const int h = Chrome::chipHeight(p->font());
    const int w = fm.horizontalAdvance(text) + 14;
    const QRectF chip(area.right() + 1 - w, area.center().y() - h / 2.0 + 1, w, h);
    const QColor accent = pal.color(QPalette::Highlight);
    p->setPen(Qt::NoPen);
    p->setBrush(Chrome::withAlpha(accent, selected ? (Chrome::isDark(pal) ? 120 : 80) : (Chrome::isDark(pal) ? 70 : 40)));
    p->drawRoundedRect(chip, h / 2.0, h / 2.0);
    p->setFont(font);
    p->setPen(Chrome::isDark(pal) ? accent.lighter(135) : accent.darker(selected ? 150 : 125));
    p->drawText(chip, Qt::AlignCenter, text);
    return w;
}
QFont pixelFont(const QFont &base, int pixels, QFont::Weight weight = QFont::Normal)
{
    QFont font = base;
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

QColor faded(QColor colour, qreal alpha)
{
    colour.setAlphaF(float(colour.alphaF() * alpha));
    return colour;
}
} // namespace

QSize ResultDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const bool captioned = !index.data(ResultModel::CaptionRole).toString().isEmpty();
    const bool calculator = index.data(ResultModel::GroupRole).toInt() == ResultModel::Calculator;
    return {option.rect.width(), (calculator ? CalculatorCard : RowHeight) + (captioned ? CaptionBand : 0)};
}

void ResultDelegate::paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    // The list's style sheet makes its background transparent, which blanks
    // its palette's Window and Base; the rows draw from the application's
    // palette (the theme), as the card around them does.
    const QPalette pal = QGuiApplication::palette();
    const bool dark = Chrome::isDark(pal);
    const bool selected = option.state & QStyle::State_Selected;
    const QColor accent = pal.color(QPalette::Highlight);
    const auto group = ResultModel::Group(index.data(ResultModel::GroupRole).toInt());
    const QString id = index.data(ResultModel::IdRole).toString();

    // A captioned row keeps its band above the highlight.
    QRect itemRect = option.rect;
    if (const QString caption = index.data(ResultModel::CaptionRole).toString(); !caption.isEmpty()) {
        p->setFont(option.font);
        QStyleOptionViewItem band = option;
        band.palette = pal; // the list's own palette is blanked by its style sheet
        // The fallbacks are ruled off from the results above them, but not
        // from the calculator's card, which is border enough.
        const QModelIndex above = index.sibling(index.row() - 1, 0);
        const bool ruled = group == ResultModel::Fallback && above.isValid()
            && above.data(ResultModel::GroupRole).toInt() != ResultModel::Calculator;
        drawCaptionBand(p, QRect(itemRect.left(), itemRect.top(), itemRect.width(), CaptionBand), caption, band, ruled);
        itemRect.setTop(itemRect.top() + CaptionBand);
    }
    const QRect r = itemRect.adjusted(RowInset, 1, -RowInset, -1);

    // A row that has just arrived rises into place as it fades in; the list
    // says how far it has come. (The selected row's highlight is the list's
    // too, painted under this.)
    if (const auto *list = qobject_cast<const ResultList *>(option.widget)) {
        if (const qreal settled = list->settled(index); settled < 1) {
            p->setOpacity(settled);
            p->translate(0, (1 - settled) * SettleRise);
        }
    }

    if (group == ResultModel::Calculator) {
        QStyleOptionViewItem card = option;
        card.palette = pal;
        paintCalculator(p, card, r, index.data(ResultModel::ExpressionRole).toString(), index.data(Qt::DisplayRole).toString(),
                        index.data(ResultModel::KindRole).toString(), selected);
        p->restore();
        return;
    }

    if (!selected && option.state & QStyle::State_MouseOver) {
        p->setPen(Qt::NoPen);
        p->setBrush(Chrome::withAlpha(pal.color(QPalette::WindowText), 10));
        p->drawRoundedRect(r, RowRadius, RowRadius);
    }

    // The last row of a section gets a hairline under it, so the start
    // screen's timers, now-playing and favourites read as sections of
    // their own (and a weather card keeps its forecast rows).
    const QModelIndex below = index.sibling(index.row() + 1, 0);
    const int section = ResultModel::sectionOf(group);
    if (section && below.isValid() && ResultModel::sectionOf(ResultModel::Group(below.data(ResultModel::GroupRole).toInt())) != section)
        drawGroupDivider(p, option.rect, pal);

    // The icon stands by itself. Cards (answers, timers, events, now
    // playing, the focus session, the paste stack) put it on an
    // accent-tinted tile, as does the spinner of a running program; a
    // forecast row shows its weather icon smaller, so the days sit quietly
    // under the weather card, and an output line has its number there
    // instead.
    const bool card = group == ResultModel::Answer || group == ResultModel::Timer || group == ResultModel::Event
        || group == ResultModel::Focus || group == ResultModel::Stack;
    const bool featured = card || group == ResultModel::NowPlaying || group == ResultModel::Running;
    const QRect slot(r.left() + IconInset, r.center().y() - IconSize / 2 + 1, IconSize, IconSize);
    const QRect tile = slot.adjusted(-(IconTile - IconSize) / 2, -(IconTile - IconSize) / 2, (IconTile - IconSize) / 2, (IconTile - IconSize) / 2);
    p->setFont(option.font);
    if (group == ResultModel::Forecast) {
        const QRect iconRect(tile.center().x() - ForecastIcon / 2 + 1, tile.center().y() - ForecastIcon / 2 + 1, ForecastIcon, ForecastIcon);
        index.data(Qt::DecorationRole).value<QIcon>().paint(p, iconRect);
    } else if (group == ResultModel::OutputLine) {
        drawLineNumber(p, tile, id.section(u':', 1).toInt() + 1, pal);
    } else {
        if (featured) {
            p->setPen(QPen(Chrome::withAlpha(accent, dark ? 90 : 70), 1.0));
            p->setBrush(Chrome::withAlpha(accent, dark ? 50 : 32));
            p->drawRoundedRect(QRectF(tile).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
        }
        if (group == ResultModel::Running)
            drawSpinner(p, tile, pal);
        else
            index.data(Qt::DecorationRole).value<QIcon>().paint(p, featured ? slot.adjusted(3, 3, -3, -3) : slot);
    }
    if (group == ResultModel::Favourite || group == ResultModel::NowPlaying || group == ResultModel::Timer || group == ResultModel::Event
        || group == ResultModel::Focus || group == ResultModel::Stack)
        drawBadge(p, tile, group, pal);
    else if (group == ResultModel::StackEntry)
        drawNumberBadge(p, tile, id.section(u':', 1).toInt() + 1, pal);

    // Kind on the right: key caps for a shortcut, otherwise quiet text; an
    // accent chip for the imminent ("In 5 min") and the current theme. That
    // something is an app or one of Lumen's commands goes unsaid. A forecast row's
    // kind is its high and low, drawn with the row itself; a fallback row's
    // is said by the caption above the group. The selected row shows what
    // Enter is for at its right edge.
    const QString kind = index.data(ResultModel::KindRole).toString();
    const bool keyKind = index.data(ResultModel::KeyKindRole).toBool();
    int kindWidth = 0;
    const int kindRight = r.right() - EdgeInset - (keyKind ? 0 : EnterRoom);
    if (selected && !keyKind) {
        p->setFont(pixelFont(option.font, 14));
        p->setPen(faded(Chrome::mutedText(pal), 0.8));
        p->drawText(QRect(r.right() - EdgeInset - EnterRoom, r.top(), EnterRoom, r.height()), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("↵"));
        p->setFont(option.font);
    }
    if (group == ResultModel::Forecast || group == ResultModel::Fallback || kind == tr("Applications") || kind == tr("Command")) {
        // drawn below, or not at all
    } else if (!kind.isEmpty() && keyKind) {
        kindWidth = KeyCaps::draw(*p, QRect(r.left(), r.top(), kindRight - r.left() + 1, r.height()), kind, pal, Qt::AlignRight);
    } else if (!kind.isEmpty() && (group == ResultModel::Event || group == ResultModel::Choice)) {
        kindWidth = drawAccentChip(p, QRect(r.left(), r.top(), kindRight - r.left() + 1, r.height()), kind, pal, selected);
    } else if (!kind.isEmpty()) {
        const QFont kindFont = pixelFont(option.font, 12);
        const QFontMetrics kindFm(kindFont);
        const QString shown = kindFm.elidedText(kind, Qt::ElideRight, r.width() / 3);
        kindWidth = kindFm.horizontalAdvance(shown);
        p->setFont(kindFont);
        p->setPen(faded(Chrome::mutedText(pal), 0.75));
        p->drawText(QRect(kindRight + 1 - kindWidth, r.top(), kindWidth, r.height()), Qt::AlignVCenter | Qt::AlignRight, shown);
        p->setFont(option.font);
    }

    const int x = slot.right() + 1 + TextGap;
    const int textRight = kindRight - kindWidth - 12;
    const QString title = index.data(Qt::DisplayRole).toString();
    const QString subtitle = index.data(ResultModel::SubtitleRole).toString();
    const QRect textArea(x, r.top(), textRight - x, r.height());
    QStyleOptionViewItem text = option;
    text.palette = pal;
    if (card || group == ResultModel::Calculation)
        paintAnswer(p, text, textArea, title, subtitle, index.data(ResultModel::FractionRole).toReal());
    else if (group == ResultModel::Forecast)
        paintForecast(p, text, textArea, title, subtitle, kind);
    else if (group == ResultModel::OutputLine)
        paintLine(p, text, textArea, title);
    else
        paintTitle(p, text, textArea, title, subtitle, group == ResultModel::Fallback);
    p->restore();
}

// The title over its detail: 15 px over 12 px, the title a little heavier
// and at full strength on the selected row. Without a detail the title
// stands alone in the middle. A quiet row (a fallback) keeps its title
// muted, so the results proper stay in front.
void ResultDelegate::paintTitle(QPainter *p, const QStyleOptionViewItem &option, const QRect &area, const QString &title,
                                const QString &subtitle, bool quiet)
{
    const bool selected = option.state & QStyle::State_Selected;
    const QFont titleFont = pixelFont(option.font, 15, selected && !quiet ? QFont::Medium : QFont::Normal);
    const QFont subFont = pixelFont(option.font, 12);
    const QFontMetrics titleFm(titleFont);
    const QFontMetrics subFm(subFont);
    const int titleH = titleFm.height();
    const int subH = subtitle.isEmpty() ? 0 : subFm.height() + 1;
    int y = area.top() + (area.height() - titleH - subH) / 2;
    const QColor ink = option.palette.color(QPalette::WindowText);
    p->setFont(titleFont);
    p->setPen(faded(ink, quiet ? 0.7 : selected ? 1.0 : 0.86));
    p->drawText(QRect(area.left(), y, area.width(), titleH), Qt::AlignVCenter | Qt::AlignLeft,
                titleFm.elidedText(title, Qt::ElideRight, qMax(0, area.width())));
    if (subH) {
        y += titleH + 1;
        p->setFont(subFont);
        p->setPen(faded(Chrome::mutedText(option.palette), 0.8));
        p->drawText(QRect(area.left(), y, area.width(), subFm.height()), Qt::AlignVCenter | Qt::AlignLeft,
                    subFm.elidedText(subtitle, Qt::ElideRight, qMax(0, area.width())));
    }
}

// One line a program printed, in the system's monospace font; leading
// spaces stay, so columns line up from row to row.
void ResultDelegate::paintLine(QPainter *p, const QStyleOptionViewItem &option, const QRect &area, const QString &line)
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPointSizeF(option.font.pointSizeF() * 0.95);
    const QFontMetrics fm(font);
    p->setFont(font);
    p->setPen(option.palette.color(QPalette::Text));
    p->drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextForceLeftToRight, fm.elidedText(line, Qt::ElideRight, area.width()));
}

// An answer: the result large on top, its detail ("Tokyo · 15 h ahead of
// you") in a smaller muted line under it, and a thin bar beneath when the
// result is a fraction of something (memory in use, a timer's progress).
// All of it fits the standard row.
void ResultDelegate::paintAnswer(QPainter *p, const QStyleOptionViewItem &option, const QRect &area, const QString &title,
                                 const QString &subtitle, qreal fraction)
{
    QFont titleFont = pixelFont(option.font, 16, QFont::DemiBold);
    titleFont.setFeature(QFont::Tag("tnum"), 1); // a countdown keeps its width from second to second
    const QFont subFont = pixelFont(option.font, 12);
    const QFontMetrics titleFm(titleFont);
    const QFontMetrics subFm(subFont);
    const bool bar = fraction >= 0;
    const int titleH = titleFm.height();
    const int subH = subtitle.isEmpty() ? 0 : subFm.height();
    const int barH = bar ? BarHeight + 3 : 0; // with its gap above
    int y = area.top() + (area.height() - titleH - subH - barH) / 2;
    p->setFont(titleFont);
    p->setPen(option.palette.color(QPalette::WindowText));
    p->drawText(QRect(area.left(), y, area.width(), titleH), Qt::AlignVCenter | Qt::AlignLeft,
                titleFm.elidedText(title, Qt::ElideRight, area.width()));
    y += titleH;
    if (subH) {
        p->setFont(subFont);
        p->setPen(Chrome::mutedText(option.palette));
        p->drawText(QRect(area.left(), y, area.width(), subH), Qt::AlignVCenter | Qt::AlignLeft,
                    subFm.elidedText(subtitle, Qt::ElideRight, area.width()));
        y += subH;
    }
    if (bar)
        drawFractionBar(p, QRect(area.left(), y + 3, qMin(BarWidth, area.width()), BarHeight), fraction, option.palette);
}

// A day of the forecast: the day and its weather on one line, the high
// and low ("7° / −1°") right-aligned in equal-width digits, the low muted.
void ResultDelegate::paintForecast(QPainter *p, const QStyleOptionViewItem &option, const QRect &area, const QString &title,
                                   const QString &subtitle, const QString &temperatures)
{
    QFont tempFont = Chrome::scaledFont(option.font, 1.0, QFont::Medium);
    tempFont.setFeature(QFont::Tag("tnum"), 1);
    const QFontMetrics fm(tempFont);
    const QString high = temperatures.section(QStringLiteral(" / "), 0, 0);
    const QString low = temperatures.section(QStringLiteral(" / "), 1);
    const int lowW = low.isEmpty() ? 0 : fm.horizontalAdvance(QStringLiteral(" / ") + low);
    const int highW = fm.horizontalAdvance(high);
    int x = area.right() + 1 - lowW;
    p->setFont(tempFont);
    if (!low.isEmpty()) {
        p->setPen(Chrome::mutedText(option.palette));
        p->drawText(QRect(x, area.top(), lowW, area.height()), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral(" / ") + low);
    }
    x -= highW;
    p->setPen(option.palette.color(QPalette::Text));
    p->drawText(QRect(x, area.top(), highW, area.height()), Qt::AlignVCenter | Qt::AlignLeft, high);
    paintTitle(p, option, QRect(area.left(), area.top(), x - 14 - area.left(), area.height()), title, subtitle);
}

// The calculator: one card in two halves. The expression as typed sits on
// the left over a chip naming what it works out ("Product"), an arrow
// crosses the seam, and the result sits on the right, its digits grouped,
// over a chip that spells it out in words (or names the unit of a
// conversion). The selected card is tinted by the list's highlight; left
// alone it rests on a faint tile.
void ResultDelegate::paintCalculator(QPainter *p, const QStyleOptionViewItem &option, const QRect &card, const QString &expression,
                                     const QString &result, const QString &kind, bool selected)
{
    const QPalette &pal = option.palette;
    const bool dark = Chrome::isDark(pal);
    const QColor ink = pal.color(QPalette::Text);
    if (!selected) {
        p->setPen(QPen(Chrome::withAlpha(pal.color(QPalette::WindowText), dark ? 22 : 16), 1.0));
        p->setBrush(Chrome::withAlpha(pal.color(QPalette::WindowText), dark ? 16 : 9));
        p->drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), RowRadius, RowRadius);
    }

    // The seam, broken where the arrow crosses it.
    const QPointF centre = QRectF(card).center();
    const qreal arrowHalf = 9;
    p->setPen(QPen(Chrome::withAlpha(pal.color(QPalette::WindowText), dark ? 34 : 26), 1.0));
    p->drawLine(QPointF(centre.x(), card.top() + 1), QPointF(centre.x(), centre.y() - arrowHalf - 8));
    p->drawLine(QPointF(centre.x(), centre.y() + arrowHalf + 8), QPointF(centre.x(), card.bottom()));
    p->setPen(QPen(Chrome::mix(ink, pal.color(QPalette::Base), 0.2), 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->drawLine(centre + QPointF(-arrowHalf, 0), centre + QPointF(arrowHalf, 0));
    p->drawPolyline(QPolygonF{centre + QPointF(arrowHalf - 5, -5), centre + QPointF(arrowHalf, 0), centre + QPointF(arrowHalf - 5, 5)});

    // What each half says.
    const NumberWords::Parts parts = NumberWords::split(result);
    const bool conversion = kind.startsWith(QLatin1String("Unit"));
    const QString operation = conversion ? tr("Conversion") : NumberWords::operationName(expression);
    QString figure = result, spelled;
    if (!parts.number.isEmpty()) {
        figure = NumberWords::grouped(parts.number);
        if (parts.rest.isEmpty()) {
            spelled = NumberWords::numberToWords(parts.number);
        } else {
            // A quantity: the unit goes on the chip.
            spelled = parts.rest;
            spelled[0] = spelled.at(0).toUpper();
        }
    }

    QFont large = Chrome::scaledFont(option.font, 1.7, QFont::DemiBold);
    large.setFeature(QFont::Tag("tnum"), 1);
    const QFontMetrics largeFm(large);
    const QFont chipFont = Chrome::scaledFont(option.font, 0.86);
    const QFontMetrics chipFm(chipFont);
    const int chipH = Chrome::chipHeight(option.font);
    const int gutter = int(arrowHalf) + 18; // each half keeps clear of the arrow
    const int textH = largeFm.height();
    const int blockH = textH + 10 + chipH;
    const int top = card.top() + (card.height() - blockH) / 2;
    auto half = [&](const QRect &area, const QString &text, const QString &chip, Qt::TextElideMode elide) {
        p->setFont(large);
        p->setPen(ink);
        p->drawText(QRect(area.left(), chip.isEmpty() ? area.top() + (area.height() - textH) / 2 : top, area.width(), textH),
                    Qt::AlignCenter, largeFm.elidedText(text, elide, area.width()));
        if (!chip.isEmpty()) {
            p->setFont(option.font);
            const QString shown = chipFm.elidedText(chip, Qt::ElideRight, area.width() - 16);
            Chrome::drawChips(*p, QRect(area.left(), top + textH + 10, area.width(), chipH), {shown}, pal, Qt::AlignHCenter);
        }
    };
    const int pad = 14;
    half(QRect(card.left() + pad, card.top(), int(centre.x()) - gutter - card.left() - pad, card.height()), expression.simplified(), operation,
         Qt::ElideMiddle);
    half(QRect(int(centre.x()) + gutter, card.top(), card.right() - pad - int(centre.x()) - gutter, card.height()), figure, spelled,
         Qt::ElideRight);
}

// -------------------------------------------------------------------- list

ResultList::ResultList(QWidget *parent)
    : QListView(parent)
    , m_glide(this)
    , m_pulse(this)
    , m_settleTicker(this)
    , m_slide(this)
{
    m_clock.start();
    m_glide.onStep = [this](qreal) { viewport()->update(); };
    m_pulse.onStep = [this](qreal) { viewport()->update(); };
    m_settleTicker.onStep = [this](qreal) { viewport()->update(); };
    m_settleTicker.onDone = [this] {
        m_settleStart.clear();
        viewport()->update();
    };
    m_slide.onStep = [this](qreal) { viewport()->update(); };
    m_slide.onDone = [this] {
        m_slidePicture = QPixmap();
        viewport()->update();
    };
}

void ResultList::setModel(QAbstractItemModel *model)
{
    if (this->model())
        this->model()->disconnect(this);
    QListView::setModel(model);
    if (model) {
        connect(model, &QAbstractItemModel::modelAboutToBeReset, this, &ResultList::aboutToReset);
        connect(model, &QAbstractItemModel::modelReset, this, &ResultList::wasReset);
    }
}

void ResultList::revealNext(Reveal how)
{
    if (!isVisible() || !Motion::enabled())
        return;
    m_reveal = how;
    m_revealAsked = m_clock.elapsed();
}

void ResultList::pulse()
{
    if (isVisible() && currentIndex().isValid())
        m_pulse.start(1, 0, Motion::Pulse, Motion::exit());
}

qreal ResultList::settled(const QModelIndex &index) const
{
    if (m_settleStart.isEmpty())
        return 1;
    const auto it = m_settleStart.constFind(index.data(ResultModel::IdRole).toString());
    if (it == m_settleStart.constEnd())
        return 1;
    const qint64 duration = Motion::ms(Motion::Settle);
    if (duration <= 0)
        return 1;
    const qreal t = std::clamp(qreal(m_clock.elapsed() - *it) / duration, 0.0, 1.0);
    return Motion::entrance().valueForProgress(t);
}

// The ids present now, so the rows of the next results that are new can be
// told from those that merely moved.
void ResultList::aboutToReset()
{
    m_idsBefore.clear();
    if (const auto *results = qobject_cast<const ResultModel *>(model()))
        for (const Item &item : results->items())
            m_idsBefore.insert(item.id);
}

void ResultList::wasReset()
{
    const auto *results = qobject_cast<const ResultModel *>(model());
    const qint64 now = m_clock.elapsed();
    if (!results || results->items().isEmpty()) {
        m_highlightShown = false; // nothing to glide from next time
        m_settleStart.clear();
        m_settleTicker.stop();
        return;
    }
    // A reveal asked for just before these results: slide them in as a
    // whole. (A reveal nobody's results followed is forgotten, so typing
    // later does not slide.)
    const bool reveal = m_revealAsked >= 0 && now - m_revealAsked < 400;
    m_revealAsked = -1;
    if (reveal) {
        m_settleStart.clear();
        m_settleTicker.stop();
        m_highlightShown = false; // the highlight comes in with the content
        m_slide.start(0, 1, Motion::Slide, Motion::entrance());
        scheduleCapture();
        return;
    }
    if (!isVisible() || !Motion::enabled() || m_slide.isRunning())
        return;
    // Rows that were not here before settle in, one shortly after the
    // other. A row that was already settling keeps its timing, so a new
    // set of results arriving mid-way never restarts what is on screen.
    QHash<QString, qint64> starts;
    int fresh = 0;
    for (const Item &item : results->items()) {
        if (const auto kept = m_settleStart.constFind(item.id); kept != m_settleStart.constEnd()) {
            starts.insert(item.id, *kept);
        } else if (!m_idsBefore.contains(item.id)) {
            starts.insert(item.id, now + Motion::ms(Motion::SettleStagger) * qMin(fresh, SettleRows));
            ++fresh;
        }
    }
    m_settleStart = starts;
    if (!m_settleStart.isEmpty()) // repaint until the last of them has settled
        m_settleTicker.start(0, 1, Motion::SettleStagger * SettleRows + Motion::Settle, QEasingCurve::Linear);
}

QRectF ResultList::highlightRect(const QModelIndex &index) const
{
    QRect row = visualRect(index);
    if (!index.data(ResultModel::CaptionRole).toString().isEmpty())
        row.setTop(row.top() + ResultDelegate::CaptionBand);
    return QRectF(row.adjusted(RowInset, 1, -RowInset, -1));
}

QRectF ResultList::currentHighlight() const
{
    const QRectF target = highlightRect(currentIndex());
    if (!m_glide.isRunning())
        return target;
    // The target is read live: the rows may have moved during the glide.
    const qreal t = m_glide.value();
    return QRectF(Motion::lerp(m_glideFrom.left(), target.left(), t), Motion::lerp(m_glideFrom.top(), target.top(), t),
                  Motion::lerp(m_glideFrom.width(), target.width(), t), Motion::lerp(m_glideFrom.height(), target.height(), t));
}

void ResultList::currentChanged(const QModelIndex &current, const QModelIndex &previous)
{
    QListView::currentChanged(current, previous); // scrolls the row into view first
    if (m_slide.isRunning())
        scheduleCapture(); // the highlight is part of the sliding picture
    if (!current.isValid())
        return;
    if (m_highlightShown && isVisible() && Motion::enabled()) {
        // From where the highlight was last drawn (mid-glide included).
        m_glideFrom = m_drawn;
        if (m_glideFrom != highlightRect(current))
            m_glide.start(0, 1, Motion::Glide, Motion::glide());
    } else {
        m_glide.stop();
    }
    viewport()->update();
}

void ResultList::scrollContentsBy(int dx, int dy)
{
    // Keeps a glide in step with the content.
    m_glideFrom.translate(dx, dy);
    m_drawn.translate(dx, dy);
    QListView::scrollContentsBy(dx, dy);
    if (m_slide.isRunning())
        scheduleCapture();
}

void ResultList::scheduleCapture()
{
    if (m_captureQueued)
        return;
    m_captureQueued = true;
    QTimer::singleShot(0, this, &ResultList::captureSlide);
}

void ResultList::captureSlide()
{
    m_captureQueued = false;
    if (!m_slide.isRunning())
        return;
    const qreal dpr = viewport()->devicePixelRatioF();
    m_slidePicture = QPixmap(viewport()->size() * dpr);
    m_slidePicture.setDevicePixelRatio(dpr);
    m_slidePicture.fill(Qt::transparent);
    m_capturing = true;
    viewport()->render(&m_slidePicture, QPoint(), QRegion(), QWidget::DrawChildren);
    m_capturing = false;
    viewport()->update();
}

void ResultList::hideEvent(QHideEvent *event)
{
    QListView::hideEvent(event);
    m_glide.stop();
    m_pulse.stop();
    m_slide.stop();
    m_settleTicker.stop();
    m_settleStart.clear();
    m_highlightShown = false;
}

// The chrome edge of a highlight of this size, at this place within its
// pixel: the glass's prismatic rim, small.
QImage ResultList::edgeLight(const QRectF &r) const
{
    const QPalette pal = QGuiApplication::palette();
    const QPointF offset(r.x() - std::floor(r.x()), r.y() - std::floor(r.y()));
    if (m_edge.isNull() || m_edgeSize != r.size() || m_edgeOffset != offset || m_edgePalette != pal.cacheKey()
        || m_edge.devicePixelRatio() != devicePixelRatioF()) {
        const bool dark = Chrome::isDark(pal);
        Glass::Rim rim;
        rim.size = r.size();
        rim.radius = RowRadius;
        rim.scale = devicePixelRatioF();
        rim.offset = offset;
        rim.chrome = EdgeLight * (dark ? 1.0 : 0.6);
        rim.bandScale = 0.5;
        rim.bloomOut = dark;
        m_edge = Glass::render(rim);
        m_edgeSize = r.size();
        m_edgeOffset = offset;
        m_edgePalette = pal.cacheKey();
    }
    return m_edge;
}

// The selected row's highlight: a faint tint of the text colour with a
// hairline of the same around it, and the chrome edge on its rim. A pulse
// washes it with the accent for a moment.
void ResultList::paintHighlight(QPainter &p, const QRectF &r) const
{
    const QPalette pal = QGuiApplication::palette();
    const bool dark = Chrome::isDark(pal);
    const QColor accent = pal.color(QPalette::Highlight);
    const QColor ink = pal.color(QPalette::WindowText);
    const qreal pulse = m_pulse.isRunning() ? m_pulse.value() : 0;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(Chrome::mix(Chrome::withAlpha(ink, 18), Chrome::withAlpha(accent, 220), pulse), 1.0));
    p.setBrush(Chrome::mix(Chrome::withAlpha(ink, dark ? 18 : 15), Chrome::withAlpha(accent, dark ? 150 : 110), pulse));
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), RowRadius, RowRadius);
    Glass::draw(p, r.topLeft(), edgeLight(r));
    p.restore();
}

void ResultList::paintEvent(QPaintEvent *event)
{
    if (m_slide.isRunning() && !m_capturing) {
        // The content slides in as one picture, drawn offset and faded.
        // Until the picture is taken (right after this event) there is
        // nothing to draw: the content is still transparent at this point.
        if (m_slidePicture.isNull()) {
            scheduleCapture();
            return;
        }
        const qreal t = m_slide.value();
        QPointF offset;
        switch (m_reveal) {
        case FromRight:
            offset.setX((1 - t) * SlideDistance);
            break;
        case FromLeft:
            offset.setX(-(1 - t) * SlideDistance);
            break;
        case FromBelow:
            offset.setY((1 - t) * SlideDistance * 0.6);
            break;
        case FadeIn:
            break;
        }
        QPainter p(viewport());
        p.setOpacity(t);
        p.drawPixmap(offset, m_slidePicture);
        return;
    }
    if (!m_capturing)
        m_slidePicture = QPixmap(); // the slide is over
    m_highlightShown = currentIndex().isValid();
    if (m_highlightShown) {
        m_drawn = currentHighlight();
        QPainter p(viewport());
        paintHighlight(p, m_drawn);
    }
    QListView::paintEvent(event);
}
