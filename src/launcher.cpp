#include "launcher.h"
#include "aichat.h"
#include "backdrop.h"
#include "answersource.h"
#include "appindex.h"
#include "apphotkeys.h"
#include "appquit.h"
#include "appsource.h"
#include "browserhistory.h"
#include "builtinsource.h"
#include "calchistory.h"
#include "calendarsource.h"
#include "devsource.h"
#include "downloadsource.h"
#include "emojisource.h"
#include "expansion.h"
#include "scriptcommands.h"
#include "scriptsource.h"
#include "systemsource.h"
#include "timekeeper.h"
#include "theme.h"
#include "timesource.h"
#include "weathersource.h"
#include "wallpapers.h"
#include "windowlayouts.h"
#include "windowsource.h"
#include "clipboardhistory.h"
#include "desktopsource.h"
#include "devices.h"
#include "keepawake.h"
#include "language.h"
#include "network.h"
#include "filesource.h"
#include "focusmode.h"
#include "krunnersource.h"
#include "library.h"
#include "menusearch.h"
#include "monitorsource.h"
#include "resultview.h"
#include "screentools.h"
#include "stallwatch.h"
#include "noteswindow.h"
#include "paster.h"
#include "packages.h"
#include "pastestack.h"
#include "projectsource.h"
#include "previewpane.h"
#include "settingsdialog.h"
#include "style.h"
#include "fuzzy.h"
#include "plural.h"

#include <chrome.h>
#include <panel.h>
#include <viewers.h>

#include <KConfigGroup>
#include <KApplicationTrader>
#include <KGlobalAccel>
#include <KIO/ApplicationLauncherJob>
#include <KSharedConfig>
#include <KIO/OpenUrlJob>
#include <LayerShellQt/Window>

#include <QAction>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QApplication>
#include <QSet>
#include <QDir>
#include <QCryptographicHash>
#include <QClipboard>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QProxyStyle>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace
{

// The panel is a drop of glass: a tinted, frosted body whose rim bends what
// is behind it, a soft shadow under it and a prismatic edge (see Glass).
constexpr int Radius = 26;        // the panel's corner radius
constexpr int Shadow = 30;        // transparent margin around the panel in a window of its own (X11)
constexpr int PanelWidth = 640;
constexpr int PaneCardWidth = 1080; // the panel with the preview pane beside the list
constexpr int ScreenGutter = 32;  // the panel keeps this far from the screen's sides
constexpr int SearchRow = 62;
constexpr int ListGap = 7;        // the hairline under the search row and the air below it
constexpr int FooterRow = 40;
constexpr int SideInset = 24;     // the search row's and the footer's side margins
constexpr int RuleInset = 20;     // the hairline's
constexpr int VisibleRows = 6;
constexpr int PaneRows = 8;       // a view with the preview pane keeps this many rows of height
constexpr int EmptyHeight = 56;   // the line that stands in for an empty list
constexpr int MaxResults = 60;
constexpr int TokenHeight = 32; // an argument field
constexpr int TokenRadius = 9;
constexpr int TokenPad = 10;    // text inset in a token
constexpr int FilterWidth = 176;    // a view's filter beside the search field
// The capsule the panel rises from and returns to, at the bottom of the screen.
constexpr int CapsuleWidth = 180;
constexpr int CapsuleHeight = 36;
constexpr int CapsuleMargin = 14;
constexpr qreal OpenAt = 0.2;       // the panel's top, as a share of the screen's height
constexpr qreal ContentFrom = 0.55; // the content waits until the shape is mostly open,
constexpr qreal ContentOver = 0.4;  // then fades in over this much of the way
constexpr int CloseMs = 360;        // the way back down, on a fixed time
constexpr qreal RimLight = 0.35;    // the chrome edge at rest

// The hairline of light along the card's top edge: Lumen's mark.
void drawBeam(QPainter &p, const QRectF &body, qreal radius, const QColor &accent, int alpha)
{
    QLinearGradient beam(body.topLeft(), body.topRight());
    beam.setColorAt(0.0, Qt::transparent);
    beam.setColorAt(0.5, Chrome::withAlpha(accent, alpha));
    beam.setColorAt(1.0, Qt::transparent);
    p.save();
    p.setClipRect(QRectF(body.left(), body.top() - 1, body.width(), radius + 2));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QBrush(beam), 1.5));
    p.drawPath(Chrome::roundedPath(body.adjusted(1, 1, -1, -1), radius - 1));
    p.restore();
}

// The diffuse shadow under the panel: a core well inside it with a wide
// blur, so what shows below is a fade with no boundary.
void drawGlow(QPainter &p, const QRectF &body, qreal open, bool dark)
{
    const qreal blur = 18 + 26 * open;
    const QRectF core(body.left() + body.width() * 0.14, body.top() + body.height() * 0.55, body.width() * 0.72,
                      qMax(1.0, body.height() * 0.45 - 30 * open));
    const qreal radius = qMin(blur, qMin(core.width(), core.height()) / 2);
    const qreal reach = radius + blur; // from the core's centre lines to where the shadow ends
    const qreal strength = dark ? 0.32 : 0.12;
    // Full a blur's width inside the core's edge, gone a blur's width outside.
    QGradientStops stops;
    for (int i = 0; i <= 8; ++i) {
        const qreal at = i / 8.0;
        const qreal t = std::clamp((blur - (at * reach - radius)) / (2 * blur), 0.0, 1.0);
        const qreal s = t * t * (3 - 2 * t);
        stops << QGradientStop(at, QColor::fromRgbF(0, 0, 0, float(strength * s * s)));
    }
    const QRectF inner = core.adjusted(radius, radius, -radius, -radius);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(Qt::NoPen);
    if (inner.width() > 0 && inner.height() > 0)
        p.fillRect(inner, stops.first().second);
    auto side = [&](const QRectF &rect, const QPointF &from, const QPointF &to) {
        if (rect.width() <= 0 || rect.height() <= 0)
            return;
        QLinearGradient gradient(from, to);
        gradient.setStops(stops);
        p.fillRect(rect, gradient);
    };
    side(QRectF(inner.left(), inner.top() - reach, inner.width(), reach), inner.topLeft(), inner.topLeft() - QPointF(0, reach));
    side(QRectF(inner.left(), inner.bottom(), inner.width(), reach), inner.bottomLeft(), inner.bottomLeft() + QPointF(0, reach));
    side(QRectF(inner.left() - reach, inner.top(), reach, inner.height()), inner.topLeft(), inner.topLeft() - QPointF(reach, 0));
    side(QRectF(inner.right(), inner.top(), reach, inner.height()), inner.topRight(), inner.topRight() + QPointF(reach, 0));
    auto corner = [&](const QPointF &centre, qreal dx, qreal dy) {
        QRadialGradient gradient(centre, reach);
        gradient.setStops(stops);
        p.fillRect(QRectF(centre, centre + QPointF(dx * reach, dy * reach)).normalized(), gradient);
    };
    corner(inner.topLeft(), -1, -1);
    corner(inner.topRight(), 1, -1);
    corner(inner.bottomLeft(), -1, 1);
    corner(inner.bottomRight(), 1, 1);
    p.restore();
}

// The colour of the glass body: light and thin as the capsule, denser as
// the panel. With nothing frosting what is behind (`frost` 0: no picture of
// the screen) it is nearly solid, so the desktop's text never reads through.
// A true-black theme (OLED) keeps its pixels off: solid black.
QColor glassTint(const QPalette &pal, qreal open, qreal frost)
{
    if (pal.color(QPalette::Window) == QColor(Qt::black))
        return Qt::black;
    const bool dark = Chrome::isDark(pal);
    const qreal o = std::clamp(open, 0.0, 1.0);
    QColor tint = dark ? pal.color(QPalette::Window)
                       : Chrome::mix(Chrome::mix(pal.color(QPalette::Window), pal.color(QPalette::Base), 0.3), Qt::white, 0.6);
    const qreal glass = dark ? 0.5 + 0.3 * o : 0.6 + 0.26 * o;
    tint.setAlphaF(float(Motion::lerp(0.95, glass, frost)));
    return tint;
}

// The quiet tone of the panel's secondary text and glyphs.
QColor quietText(const QPalette &pal, qreal alpha = 1.0)
{
    QColor c = Chrome::mutedText(pal);
    c.setAlphaF(float(c.alphaF() * alpha));
    return c;
}

QFont pixelFont(const QFont &base, int pixels, QFont::Weight weight = QFont::Normal)
{
    QFont font = base;
    font.setPixelSize(pixels);
    font.setWeight(weight);
    return font;
}

// The "$" that stands where a shell line's icon would.
QIcon shellGlyph(const QPalette &pal)
{
    QPixmap glyph(56, 56);
    glyph.setDevicePixelRatio(2);
    glyph.fill(Qt::transparent);
    QPainter p(&glyph);
    p.setFont(pixelFont(QFontDatabase::systemFont(QFontDatabase::FixedFont), 17));
    p.setPen(quietText(pal));
    p.drawText(QRect(0, 0, 28, 28), Qt::AlignCenter, QStringLiteral("$"));
    return QIcon(glyph);
}

// What a search starting with ">" offers: the rest of the line, run by the
// shell. Enter runs it out of sight, Ctrl+Enter in a terminal that stays.
Item shellItem(const QString &command, const QPalette &pal)
{
    Item item;
    item.id = QStringLiteral("run:shell");
    item.title = QObject::tr("Run “%1”").arg(command);
    item.subtitle = QObject::tr("Run as a shell command");
    item.icon = shellGlyph(pal);
    item.bareIcon = true;
    auto start = [](const QString &program, const QStringList &arguments) {
        QProcess process;
        process.setProgram(program);
        process.setArguments(arguments);
        process.setWorkingDirectory(QDir::homePath());
        process.startDetached();
    };
    item.actions << Action{QObject::tr("Run"), QStringLiteral("system-run"), {},
                           [start, command] { start(QStringLiteral("sh"), {QStringLiteral("-c"), command}); }};
    item.actions << Action{QObject::tr("Run in Konsole"), QStringLiteral("utilities-terminal"), QKeySequence(Qt::CTRL | Qt::Key_Return), [start, command] {
        start(QStringLiteral("konsole"), {QStringLiteral("--hold"), QStringLiteral("-e"), QStringLiteral("sh"), QStringLiteral("-c"), command});
    }};
    return item;
}

bool onWayland()
{
    return QGuiApplication::platformName() == QLatin1String("wayland");
}

// Pipes data into wl-copy, which keeps serving it after Lumen hides.
void wlCopy(const QByteArray &data, const QString &type)
{
    auto *proc = new QProcess;
    QObject::connect(proc, &QProcess::finished, proc, &QObject::deleteLater);
    QStringList args;
    if (!type.isEmpty())
        args << QStringLiteral("--type") << type;
    proc->start(QStringLiteral("wl-copy"), args);
    proc->write(data);
    proc->closeWriteChannel();
}

QString keyText(const QKeySequence &key)
{
    return key.toString(QKeySequence::NativeText);
}

QString rootPlaceholder()
{
    return QObject::tr("Search apps, or type > to run a command");
}

// The well keeps the height the panel gives it, whatever its list would like.
class WellBox : public QWidget
{
public:
    using QWidget::QWidget;
    QSize minimumSizeHint() const override { return QSize(0, 0); }
};

// The search field draws its own caret: Qt's is given no width.
class CaretStyle : public QProxyStyle
{
public:
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override
    {
        return metric == PM_TextCursorWidth ? 0 : QProxyStyle::pixelMetric(metric, option, widget);
    }
};

// The search field: light 19 px text straight on the glass, a 2 px caret
// that breathes rather than blinks, and a slightly smaller placeholder.
class SearchField : public QLineEdit
{
public:
    explicit SearchField(QWidget *parent)
        : QLineEdit(parent)
    {
        auto *caret = new CaretStyle;
        caret->setParent(this);
        setStyle(caret);
        setFrame(false);
        setAttribute(Qt::WA_MacShowFocusRect, false);
        setFont(pixelFont(font(), 19, QFont::Light));
        m_breath.setStartValue(0.0);
        m_breath.setEndValue(1.0);
        m_breath.setDuration(1120);
        m_breath.setLoopCount(-1);
        connect(&m_breath, &QVariantAnimation::valueChanged, this, [this] {
            // Repainted only when the caret is seen to change.
            if (std::abs(caretOpacity() - m_painted) > 0.04)
                update(caretRect().toAlignedRect().adjusted(-1, -1, 1, 1));
        });
        // A caret that has just moved is fully lit.
        connect(this, &QLineEdit::cursorPositionChanged, this, [this] { breathe(); });
        connect(this, &QLineEdit::textChanged, this, [this] { breathe(); });
    }

    void restyle(const QPalette &pal)
    {
        QPalette own = pal;
        const QColor ink = pal.color(QPalette::WindowText);
        own.setColor(QPalette::Base, Qt::transparent);
        own.setColor(QPalette::Text, ink);
        own.setColor(QPalette::PlaceholderText, Qt::transparent); // drawn here, in its own size
        own.setColor(QPalette::Highlight, Chrome::withAlpha(ink, 51));
        own.setColor(QPalette::HighlightedText, ink);
        setPalette(own);
        m_quiet = quietText(pal, 0.7);
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QLineEdit::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF caret = caretRect();
        if (text().isEmpty()) {
            p.setFont(pixelFont(font(), 17, QFont::Light));
            p.setPen(m_quiet);
            const QRectF area(caret.left(), 0, width() - caret.left(), height());
            p.drawText(area, Qt::AlignVCenter | Qt::AlignLeft,
                       p.fontMetrics().elidedText(placeholderText(), Qt::ElideRight, int(area.width())));
        }
        if (hasFocus() && !isReadOnly()) {
            m_painted = caretOpacity();
            p.setOpacity(m_painted);
            p.setPen(Qt::NoPen);
            p.setBrush(palette().color(QPalette::Text));
            p.drawRoundedRect(caret, 1, 1);
        }
    }
    void focusInEvent(QFocusEvent *event) override
    {
        QLineEdit::focusInEvent(event);
        breathe();
    }
    void focusOutEvent(QFocusEvent *event) override
    {
        QLineEdit::focusOutEvent(event);
        m_breath.stop();
    }
    void showEvent(QShowEvent *event) override
    {
        QLineEdit::showEvent(event);
        breathe();
    }
    void hideEvent(QHideEvent *event) override
    {
        QLineEdit::hideEvent(event);
        m_breath.stop(); // nothing ticks while the launcher is away
    }

private:
    QRectF caretRect() const
    {
        const QRect at = cursorRect();
        const qreal h = fontMetrics().height();
        return QRectF(at.center().x(), at.center().y() + 0.5 - h / 2, 2, h);
    }
    // 1 → 0.2 → 1 on a sine, 560 ms each way.
    qreal caretOpacity() const
    {
        if (m_breath.state() != QAbstractAnimation::Running)
            return 1;
        return 0.6 + 0.4 * std::cos(2 * M_PI * m_breath.currentValue().toReal());
    }
    void breathe()
    {
        m_breath.stop();
        if (isVisible() && hasFocus() && Motion::enabled())
            m_breath.start();
        update();
    }

    QVariantAnimation m_breath;
    qreal m_painted = 1;
    QColor m_quiet;
};

// Shows the panel's content through the opening: faded, and cut to the
// glass, so it never squeezes through the capsule. Installed only for the
// duration of that motion.
class RevealEffect : public QGraphicsEffect
{
public:
    using QGraphicsEffect::QGraphicsEffect;

    void setReveal(qreal opacity, const QPainterPath &glass)
    {
        m_opacity = opacity;
        m_glass = glass;
        update();
    }

protected:
    void draw(QPainter *painter) override
    {
        if (m_opacity <= 0.004)
            return;
        QPoint offset;
        const QPixmap source = sourcePixmap(Qt::LogicalCoordinates, &offset, QGraphicsEffect::NoPad);
        if (source.isNull())
            return;
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setClipPath(m_glass, Qt::IntersectClip);
        painter->setOpacity(painter->opacity() * m_opacity);
        painter->drawPixmap(offset, source);
        painter->restore();
    }

private:
    qreal m_opacity = 0;
    QPainterPath m_glass;
};

} // namespace

// A small glass pill near the bottom of the screen ("Copied"), used when
// the launcher itself has already closed. It rises into place and sinks
// away again; its margins leave room for the shadow and that movement.
class Hud : public QLabel
{
public:
    Hud()
        : m_reveal(this)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setAlignment(Qt::AlignCenter);
        setFont(Chrome::scaledFont(font(), 1.0, QFont::DemiBold));
        setContentsMargins(HudShadow + 22, HudShadow + 9, HudShadow + 22, HudShadow + 9);
        if (onWayland()) {
            create();
            auto *layer = LayerShellQt::Window::get(windowHandle());
            layer->setLayer(LayerShellQt::Window::LayerOverlay);
            layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
            layer->setAnchors(LayerShellQt::Window::AnchorBottom);
            layer->setMargins({0, 0, 0, 90 - HudShadow});
            layer->setWantsToBeOnActiveScreen(true);
            layer->setScope(QStringLiteral("lumen-hud"));
        }
        m_timer.setSingleShot(true);
        m_timer.setInterval(1400);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this] { m_reveal.to(0, Motion::Toast, Motion::exit()); });
        m_reveal.onStep = [this](qreal) { update(); };
        m_reveal.onDone = [this] {
            if (m_reveal.value() <= 0)
                hide();
        };
    }

    void flash(const QString &message)
    {
        setText(message);
        adjustSize();
        if (!onWayland()) {
            const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
            move(screen.center().x() - width() / 2, screen.bottom() - 90 + HudShadow - height());
        }
        if (!isVisible()) {
            show();
            m_reveal.start(0, 1, Motion::Toast, Motion::spring());
        } else if (m_reveal.value() < 1) {
            m_reveal.to(1, Motion::Toast, Motion::spring()); // caught while sinking away
        }
        m_timer.start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        // Rising from a little below while it fades in; the reverse going.
        const qreal reveal = m_reveal.value();
        p.setOpacity(reveal);
        p.translate(0, (1 - reveal) * Rise);
        const QPalette pal = palette();
        const bool dark = Chrome::isDark(pal);
        const QRectF body = QRectF(rect()).adjusted(HudShadow + 0.5, HudShadow + 0.5, -HudShadow - 0.5, -HudShadow - 0.5);
        const qreal radius = body.height() / 2;
        Chrome::drawShadow(p, body, radius, HudShadow - 2, dark ? 120 : 80, 2);
        const QColor base = Chrome::withAlpha(Chrome::mix(pal.color(QPalette::Window), pal.color(QPalette::Base), dark ? 0.0 : 0.3), 246);
        p.setPen(Chrome::withAlpha(dark ? Qt::white : Qt::black, dark ? 36 : 40));
        p.setBrush(Chrome::mix(base, Qt::white, dark ? 0.05 : 0.2));
        p.drawRoundedRect(body, radius, radius);
        // Never the active window, so the accent comes from the active
        // group: Breeze fades the inactive highlight.
        drawBeam(p, body, radius, pal.color(QPalette::Active, QPalette::Highlight), dark ? 200 : 170);
        p.setPen(pal.color(QPalette::WindowText));
        p.drawText(body, Qt::AlignCenter, text());
    }

private:
    static constexpr int HudShadow = 16;
    static constexpr int Rise = 8; // how far below its place the pill starts
    QTimer m_timer;
    Tween m_reveal; // 0 hidden → 1 in place
};

// The pill in the search row naming the open view ("Files", "Actions"):
// filled with the accent colour, like Quick Look's main button. While the
// field asks a question ("Alias", "Password") it is outlined instead, so
// the prompt reads as a different state from a view.
//
// It pops in whenever it appears or says something new, so the eye is drawn
// to the row's change of state.
class ViewChip : public QLabel
{
public:
    explicit ViewChip(QWidget *parent)
        : QLabel(parent)
        , m_pop(this)
    {
        setFont(Chrome::scaledFont(font(), 0.92, QFont::DemiBold));
        setContentsMargins(11, 4, 11, 4);
        setAlignment(Qt::AlignCenter);
        m_pop.jump(1);
        m_pop.onStep = [this](qreal) { update(); };
    }

    // Shows the chip with `text`, popping in when that is a change.
    void present(const QString &text, bool outlined)
    {
        const bool changed = !isVisibleTo(parentWidget()) || text != this->text() || outlined != m_outlined;
        setText(text);
        m_outlined = outlined;
        show();
        if (changed && parentWidget()->isVisible())
            m_pop.start(0, 1, Motion::Fade, Motion::spring());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const qreal pop = m_pop.value();
        p.setOpacity(pop);
        const QPointF c = QRectF(rect()).center();
        p.translate(c);
        p.scale(Motion::lerp(0.8, 1.0, pop), Motion::lerp(0.8, 1.0, pop));
        p.translate(-c);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QPalette pal = palette();
        const bool dark = Chrome::isDark(pal);
        const QColor accent = pal.color(QPalette::Highlight);
        if (m_outlined) {
            p.setPen(QPen(Chrome::withAlpha(accent, dark ? 200 : 170), 1.2));
            p.setBrush(Chrome::withAlpha(accent, dark ? 46 : 30));
            p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
            p.setPen(dark ? accent.lighter(135) : accent.darker(125));
        } else {
            p.setPen(Chrome::withAlpha(Qt::white, dark ? 50 : 90));
            p.setBrush(accent);
            p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
            p.setPen(pal.color(QPalette::HighlightedText));
        }
        p.drawText(r, Qt::AlignCenter, text());
    }

private:
    bool m_outlined = false;
    Tween m_pop;
};

// The glyph at the left of the search row, drawn by hand so it matches in
// every icon theme. The main search shows a lens. In a view it is a back arrow on a small tile: click it to go
// back. While the field asks for text it becomes a speech bubble, while it
// waits for a key combination a key cap, and while a command's fields are
// filled in a small form, so the row says what it is doing. One glyph
// morphs into the next: the old shrinks away as the new grows into place.
class SearchGlyph : public QWidget
{
public:
    enum Mode { Search, Back, Ask, Listen, Fill };

    std::function<void()> onBack; // the back arrow was clicked

    explicit SearchGlyph(QWidget *parent)
        : QWidget(parent)
        , m_morph(this)
    {
        setFixedSize(26, 26);
        m_morph.jump(1);
        m_morph.onStep = [this](qreal) { update(); };
    }

    void setMode(Mode mode)
    {
        if (mode == m_mode)
            return;
        m_previous = m_mode;
        m_mode = mode;
        if (isVisible())
            m_morph.start(0, 1, Motion::Fade, Motion::spring());
        setCursor(mode == Back ? Qt::PointingHandCursor : Qt::ArrowCursor);
        setToolTip(mode == Back ? QObject::tr("Back") : QString());
        update();
    }
    Mode mode() const { return m_mode; }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_mode == Back && event->button() == Qt::LeftButton && onBack)
            onBack();
    }
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const qreal t = m_morph.value();
        if (t < 1) {
            // The glyph before, on its way out.
            p.save();
            drawGlyph(p, m_previous, 1 - t, Motion::lerp(1.0, 0.6, t));
            p.restore();
        }
        drawGlyph(p, m_mode, t, Motion::lerp(0.6, 1.0, t));
    }

private:
    // One glyph at `opacity`, scaled about the centre.
    void drawGlyph(QPainter &p, Mode mode, qreal opacity, qreal scale)
    {
        p.setOpacity(opacity);
        const QPointF c(13.0, 13.0);
        p.translate(c);
        p.scale(scale, scale);
        p.translate(-c);
        const QColor accent = palette().color(QPalette::Highlight);
        if (mode == Back) {
            // An arrow on a faint tile, a touch stronger under the pointer.
            const QPalette pal = QGuiApplication::palette();
            const bool dark = Chrome::isDark(pal);
            p.setPen(Qt::NoPen);
            p.setBrush(Chrome::withAlpha(pal.color(QPalette::WindowText), underMouse() ? (dark ? 46 : 34) : (dark ? 28 : 20)));
            p.drawRoundedRect(QRectF(1, 1, 24, 24), 7, 7);
            p.setPen(QPen(Chrome::mix(pal.color(QPalette::WindowText), pal.color(QPalette::Window), 0.12), 1.8, Qt::SolidLine, Qt::RoundCap,
                          Qt::RoundJoin));
            p.drawLine(QPointF(8.0, 13.0), QPointF(18.0, 13.0));
            p.drawPolyline(QPolygonF{QPointF(12.0, 9.0), QPointF(8.0, 13.0), QPointF(12.0, 17.0)});
            return;
        }
        p.setPen(QPen(accent, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        if (mode == Ask) {
            // A speech bubble with a dot of text in it.
            QPainterPath bubble;
            bubble.addRoundedRect(QRectF(3.5, 4.5, 17, 13), 4.5, 4.5);
            bubble.moveTo(7.5, 17.5);
            bubble.lineTo(6.0, 22.0);
            bubble.lineTo(11.5, 17.5);
            p.drawPath(bubble);
            p.setPen(Qt::NoPen);
            p.setBrush(Chrome::withAlpha(accent, 150));
            p.drawEllipse(QPointF(12.0, 11.0), 1.6, 1.6);
            return;
        }
        if (mode == Listen) {
            // A key cap with its dot: "press a key".
            p.drawRoundedRect(QRectF(3.5, 6.5, 19, 14), 4, 4);
            p.setPen(Qt::NoPen);
            p.setBrush(Chrome::withAlpha(accent, 150));
            p.drawRoundedRect(QRectF(8.5, 11.5, 9, 2.6), 1.3, 1.3);
            return;
        }
        if (mode == Fill) {
            // Two fields of a form, the first with a cursor in it.
            p.drawRoundedRect(QRectF(3.5, 4.5, 19, 7), 3, 3);
            p.drawRoundedRect(QRectF(3.5, 14.5, 19, 7), 3, 3);
            p.setPen(Qt::NoPen);
            p.setBrush(Chrome::withAlpha(accent, 150));
            p.drawRoundedRect(QRectF(7.0, 6.5, 2.0, 3.0), 1.0, 1.0);
            return;
        }
        // The lens of the main search: quiet, like the text around it.
        const QPointF lens(12.0, 12.0);
        const qreal radius = 5.6;
        p.setPen(QPen(quietText(QGuiApplication::palette()), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawEllipse(lens, radius, radius);
        const QPointF dir(0.7071, 0.7071);
        p.drawLine(lens + dir * (radius + 0.6), lens + dir * (radius + 5.2));
    }

    Mode m_mode = Search;
    Mode m_previous = Search;
    Tween m_morph; // 0 → 1 from the previous glyph to the current
};

// The footer's hints: "↑↓ select   ↵ open   > command   esc close", each
// shortcut drawn as key caps before what it does. When one of the shortcuts
// is used, its caps are pressed and released: the footer answers the hand.
// A hint can be clicked instead of pressing its keys.
class KeyHints : public QWidget
{
public:
    struct Hint {
        QString label;
        QString keys;
    };

    explicit KeyHints(QWidget *parent)
        : QWidget(parent)
        , m_press(this)
    {
        setFont(pixelFont(font(), 12));
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed); // a message beside them may take their room
        m_press.onStep = [this](qreal) { update(); };
    }

    std::function<void(const QString &)> onClick; // a hint was clicked: its keys

    // The caps for `keys` go down and come back up.
    void press(const QString &keys)
    {
        if (!isVisible())
            return;
        for (const Hint &h : std::as_const(m_hints)) {
            if (h.keys == keys) {
                m_pressed = keys;
                m_press.start(1, 0, Motion::Press, Motion::exit());
                return;
            }
        }
    }

    void setHints(const QList<Hint> &hints)
    {
        m_hints = hints;
        int width = 0;
        for (const Hint &h : m_hints)
            width += (width ? Gap : 0) + hintWidth(h);
        m_width = width;
        updateGeometry();
        update();
    }
    const QList<Hint> &hints() const { return m_hints; }

    QSize sizeHint() const override { return QSize(m_width, KeyCaps::height(font()) + 4); }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        // Each hint owns the stretch from its caps to its label.
        int x = 0;
        for (const Hint &h : std::as_const(m_hints)) {
            const int w = hintWidth(h);
            if (event->button() == Qt::LeftButton && event->position().x() >= x - Gap / 2 && event->position().x() < x + w + Gap / 2) {
                press(h.keys);
                if (onClick)
                    onClick(h.keys);
                return;
            }
            x += w + Gap;
        }
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setFont(font());
        const QFontMetrics fm(font());
        const QPalette pal = QGuiApplication::palette(); // the panel's tones, whatever the style sheets around
        int x = 0;
        for (const Hint &h : std::as_const(m_hints)) {
            const qreal pressed = h.keys == m_pressed && m_press.isRunning() ? m_press.value() : 0;
            x += KeyCaps::draw(p, QRect(x, 0, width() - x, height()), h.keys, pal, Qt::AlignLeft, pressed) + LabelGap;
            const int labelWidth = fm.horizontalAdvance(h.label);
            p.setFont(font());
            p.setPen(quietText(pal, 0.75));
            p.drawText(QRect(x, 0, labelWidth, height()), Qt::AlignVCenter | Qt::AlignLeft, h.label);
            x += labelWidth + Gap;
        }
    }

private:
    static constexpr int Gap = 18;     // between hints
    static constexpr int LabelGap = 6; // between the caps and their label
    int hintWidth(const Hint &h) const { return KeyCaps::width(font(), h.keys) + LabelGap + QFontMetrics(font()).horizontalAdvance(h.label); }
    QList<Hint> m_hints;
    int m_width = 0;
    QString m_pressed; // the hint whose caps are down
    Tween m_press;     // 1 fully pressed → 0 released
};

// A field's token: a rounded, slightly inset tint on the glass, ringed
// and washed with the accent while it has the focus, so the fields of a
// command read as parts of the search row rather than stock widgets.
void drawToken(QPainter &p, const QRect &rect, const QPalette &pal, bool focused)
{
    p.setRenderHint(QPainter::Antialiasing);
    const bool dark = Chrome::isDark(pal);
    const QColor accent = pal.color(QPalette::Highlight);
    const QRectF r = QRectF(rect).adjusted(0.5, 0.5, -0.5, -0.5);
    if (focused) {
        p.setPen(QPen(Chrome::withAlpha(accent, dark ? 210 : 180), 1.4));
        p.setBrush(Chrome::withAlpha(accent, dark ? 44 : 26));
    } else {
        p.setPen(QPen(Chrome::withAlpha(pal.color(QPalette::WindowText), dark ? 60 : 44), 1.0));
        p.setBrush(Chrome::withAlpha(pal.color(QPalette::Base), dark ? 70 : 150));
    }
    p.drawRoundedRect(r, TokenRadius, TokenRadius);
}

// A text argument: a line edit painted as a token, its label as the
// placeholder; a secret one shows dots.
class ArgumentField : public QLineEdit
{
public:
    explicit ArgumentField(QWidget *parent)
        : QLineEdit(parent)
    {
        setFrame(false);
        setAttribute(Qt::WA_MacShowFocusRect, false);
        setFixedHeight(TokenHeight);
        setMinimumWidth(120);
        setMaximumWidth(280);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void restyle()
    {
        // The bar's palette: the style sheet below rewrites this field's own.
        const QPalette pal = parentWidget()->palette();
        setStyleSheet(QStringLiteral("QLineEdit { background: transparent; border: none; color: %1; placeholder-text-color: %2; "
                                     "padding: 0 %3px; selection-background-color: %4; selection-color: %5; }")
                          .arg(pal.color(QPalette::WindowText).name(QColor::HexArgb), Chrome::mutedText(pal).name(QColor::HexArgb))
                          .arg(TokenPad)
                          .arg(pal.color(QPalette::Highlight).name(QColor::HexArgb), pal.color(QPalette::HighlightedText).name(QColor::HexArgb)));
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        {
            QPainter p(this);
            drawToken(p, rect(), parentWidget()->palette(), hasFocus()); // the style sheet blanks this field's Base
        }
        QLineEdit::paintEvent(event); // the text, over the token
    }
    void focusInEvent(QFocusEvent *event) override
    {
        QLineEdit::focusInEvent(event);
        update();
    }
    void focusOutEvent(QFocusEvent *event) override
    {
        QLineEdit::focusOutEvent(event);
        update();
    }
};

// A choice argument: a combo box painted as a token with its label in
// muted text before the chosen option and a chevron after it. The list
// that drops down is the platform's. Without a label it is a view's
// filter ("All Types") at the right of the search row.
class ArgumentChoice : public QComboBox
{
public:
    explicit ArgumentChoice(const QString &label, QWidget *parent)
        : QComboBox(parent)
        , m_label(label)
    {
        setFrame(false);
        setFixedHeight(TokenHeight);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    QSize sizeHint() const override
    {
        const QFontMetrics fm(font());
        int longest = 0;
        for (int i = 0; i < count(); ++i)
            longest = qMax(longest, fm.horizontalAdvance(itemText(i)));
        return QSize(2 * TokenPad + labelRoom(fm) + longest + ChevronRoom, TokenHeight);
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QPalette pal = palette();
        drawToken(p, rect(), pal, hasFocus());
        p.setFont(font());
        const QFontMetrics fm(font());
        QRect text = rect().adjusted(TokenPad, 0, -TokenPad - ChevronRoom, 0);
        p.setPen(Chrome::mutedText(pal));
        p.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, m_label);
        text.setLeft(text.left() + labelRoom(fm));
        p.setPen(pal.color(QPalette::WindowText));
        p.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, fm.elidedText(currentText(), Qt::ElideRight, text.width()));
        // The chevron, in the accent while focused.
        const QPointF c(rect().right() - TokenPad - 4.5, rect().center().y() + 0.5);
        p.setPen(QPen(hasFocus() ? pal.color(QPalette::Highlight) : Chrome::mutedText(pal), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPolyline(QPolygonF{c + QPointF(-4, -2), c + QPointF(0, 2), c + QPointF(4, -2)});
    }
    void focusInEvent(QFocusEvent *event) override
    {
        QComboBox::focusInEvent(event);
        update();
    }
    void focusOutEvent(QFocusEvent *event) override
    {
        QComboBox::focusOutEvent(event);
        update();
    }

private:
    static constexpr int LabelGap = 7;
    static constexpr int ChevronRoom = 18;
    // The label and its gap; a choice without a label (a view's filter) has neither.
    int labelRoom(const QFontMetrics &fm) const { return m_label.isEmpty() ? 0 : fm.horizontalAdvance(m_label) + LabelGap; }
    QString m_label;
};

// The fields a command's arguments are typed into, beside the search
// field: a line for text (dotted for secrets) or a list for a choice.
class ArgumentBar : public QWidget
{
public:
    explicit ArgumentBar(QWidget *parent)
        : QWidget(parent)
        , m_layout(new QHBoxLayout(this))
        , m_reveal(this)
    {
        m_layout->setContentsMargins(0, 0, 0, 0);
        m_layout->setSpacing(8);
        hide();
        // The fields drop into the row together, through a pose effect
        // that goes once they have landed.
        m_reveal.onStep = [this](qreal t) {
            if (auto *effect = dynamic_cast<PoseEffect *>(graphicsEffect()))
                effect->setPose(Motion::appearing(t, 0.96, -6));
        };
        m_reveal.onDone = [this] { setGraphicsEffect(nullptr); };
    }

    void setArguments(const QList<Argument> &arguments, const QStringList &initial, QObject *keyFilter)
    {
        clear();
        m_arguments = arguments;
        for (int i = 0; i < arguments.size(); ++i) {
            const Argument &a = arguments.at(i);
            QWidget *field;
            if (!a.options.isEmpty()) {
                auto *box = new ArgumentChoice(a.label(), this);
                box->addItems(a.options);
                const int chosen = std::max(a.options.indexOf(initial.value(i)), a.options.indexOf(a.defaultValue));
                box->setCurrentIndex(std::max(chosen, 0));
                field = box;
            } else {
                auto *line = new ArgumentField(this);
                line->setPlaceholderText(a.optional ? tr("%1 (optional)").arg(a.label()) : a.label());
                line->setEchoMode(a.secret ? QLineEdit::Password : QLineEdit::Normal);
                line->setText(initial.value(i));
                field = line;
            }
            field->setObjectName(QStringLiteral("argument"));
            field->setFont(Chrome::scaledFont(font(), 1.15));
            field->installEventFilter(keyFilter);
            m_layout->addWidget(field, a.options.isEmpty() ? 1 : 0);
            m_fields << field;
        }
        m_layout->addStretch(0);
        restyle();
        show();
        if (Motion::enabled() && parentWidget()->isVisible()) {
            setGraphicsEffect(new PoseEffect(this));
            m_reveal.start(0, 1, Motion::Open, QEasingCurve::Linear); // the pose shapes the curve
        }
        // Start in the first field still empty.
        int first = 0;
        while (first < m_fields.size() - 1 && !value(first).isEmpty() && arguments.at(first).options.isEmpty())
            ++first;
        focusField(first);
    }

    // The fields' colours follow the palette (a theme change).
    void restyle()
    {
        for (QWidget *field : std::as_const(m_fields)) {
            if (auto *line = dynamic_cast<ArgumentField *>(field)) // no Q_OBJECT: a plain cast
                line->restyle();
            field->update();
        }
    }

    void clear()
    {
        m_reveal.stop();
        setGraphicsEffect(nullptr);
        qDeleteAll(m_fields);
        m_fields.clear();
        while (QLayoutItem *item = m_layout->takeAt(0))
            delete item;
        m_arguments.clear();
        hide();
    }

    bool owns(QObject *object) const { return m_fields.contains(object); }
    int current() const
    {
        for (int i = 0; i < m_fields.size(); ++i)
            if (m_fields.at(i)->hasFocus())
                return i;
        return 0;
    }
    void focusField(int index)
    {
        if (QWidget *field = m_fields.value(std::clamp(index, 0, int(m_fields.size()) - 1)))
            field->setFocus();
    }
    int count() const { return int(m_fields.size()); }

    // What was typed (or chosen) in field `index`.
    QString value(int index) const
    {
        if (auto *box = qobject_cast<QComboBox *>(m_fields.value(index)))
            return m_arguments.at(index).valueAt(box->currentIndex());
        if (auto *line = qobject_cast<QLineEdit *>(m_fields.value(index)))
            return line->text();
        return {};
    }
    QStringList values() const
    {
        QStringList out;
        for (int i = 0; i < m_fields.size(); ++i)
            out << (value(i).isEmpty() ? m_arguments.at(i).defaultValue : value(i));
        return out;
    }
    // The first required argument left empty, or -1.
    int missing() const
    {
        for (int i = 0; i < m_fields.size(); ++i)
            if (!m_arguments.at(i).optional && value(i).trimmed().isEmpty())
                return i;
        return -1;
    }
    QString label(int index) const { return m_arguments.value(index).label(); }

private:
    QHBoxLayout *m_layout;
    QList<QWidget *> m_fields;
    QList<Argument> m_arguments;
    Tween m_reveal;
};

// The footer's right side: the name of what is open ("Files", the result
// whose actions are listed), or for a moment a message ("Copied to
// Clipboard"). A message rises in over the name and the name comes back
// the same way, so the footer is seen to answer.
class StatusLine : public QWidget
{
public:
    explicit StatusLine(QWidget *parent)
        : QWidget(parent)
        , m_flip(this)
    {
        setFont(pixelFont(font(), 12));
        setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        m_flip.jump(1);
        m_flip.onStep = [this](qreal) { update(); };
    }

    // As wide as what it says: the hints keep the rest of the footer.
    QSize sizeHint() const override { return QSize(QFontMetrics(font()).horizontalAdvance(m_text) + 2, QFontMetrics(font()).height() + 4); }
    QSize minimumSizeHint() const override { return sizeHint(); }

    // The name of what is open; replaces a message only once it is over.
    void setName(const QString &name)
    {
        m_name = name;
        if (!m_toast)
            flipTo(name);
    }

    // A message for a moment, then the name again.
    void toast(const QString &message)
    {
        m_toast = true;
        flipTo(message);
        QTimer::singleShot(1800, this, [this] {
            m_toast = false;
            flipTo(m_name);
        });
    }
    bool isToasting() const { return m_toast; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setFont(font());
        const QPalette pal = QGuiApplication::palette(); // the card's tones, whatever the style sheets around
        p.setPen(quietText(pal, 0.75));
        const QFontMetrics fm(font());
        const qreal t = m_flip.value();
        if (t < 1) {
            p.setOpacity(1 - t);
            p.drawText(QRectF(0, -t * Rise, width(), height()), Qt::AlignVCenter | Qt::AlignRight, fm.elidedText(m_previous, Qt::ElideLeft, width()));
        }
        p.setOpacity(t);
        p.drawText(QRectF(0, (1 - t) * Rise, width(), height()), Qt::AlignVCenter | Qt::AlignRight, fm.elidedText(m_text, Qt::ElideRight, width()));
    }

private:
    static constexpr int Rise = 6; // the new line rises this far, the old one moves on by as much

    void flipTo(const QString &text)
    {
        if (text == m_text)
            return;
        m_previous = m_text;
        m_text = text;
        updateGeometry();
        if (isVisible())
            m_flip.start(0, 1, Motion::Toast, Motion::entrance());
        else
            m_flip.jump(1);
        update();
    }

    QString m_name;
    QString m_text;     // what is shown (or arriving)
    QString m_previous; // what is on its way out
    bool m_toast = false;
    Tween m_flip; // 0 → 1 from the previous line to the current
};

Launcher::Launcher()
    : m_library(new Library(this))
    , m_clipboard(new ClipboardHistory(this))
    , m_card(new QWidget(this))
    , m_glyph(new SearchGlyph(m_card))
    , m_chip(new ViewChip(m_card))
    , m_args(new ArgumentBar(m_card))
    , m_search(new SearchField(m_card))
    , m_wellBox(new WellBox(m_card))
    , m_count(new QLabel(m_card))
    , m_list(new ResultList(m_wellBox))
    , m_filter(new ArgumentChoice(QString(), m_card))
    , m_model(new ResultModel(this))
    , m_status(new StatusLine(m_card))
    , m_hints(new KeyHints(m_card))
    , m_toggleAction(new QAction(tr("Show Lumen"), this))
    , m_hud(new Hud)
    , m_morph(3.0, 0.3, 0.002, this)
    , m_closeMorph(this)
    , m_bodyHeight(4.0, 0.42, 0.3, this)
    , m_cardWidth(this)
    , m_glow(this)
    , m_frost(this)
    , m_backdrop(new Backdrop(this))
{
    // KSharedConfig keeps a file parsed only while someone holds it. Lumen's
    // code opens "lumenrc" (and reads kdeglobals) briefly in many places, so
    // without a lasting reference each read searched every config folder and
    // parsed the file again: dozens of times per keystroke, which froze the
    // search for up to a second. Held here for the life of the process.
    static const KSharedConfig::Ptr settings = KSharedConfig::openConfig(QStringLiteral("lumenrc"));
    static const KSharedConfig::Ptr kdeGlobals = KSharedConfig::openConfig(QStringLiteral("kdeglobals"));
    Q_UNUSED(settings);
    Q_UNUSED(kdeGlobals);
    setWindowTitle(QStringLiteral("Lumen"));
    Theme::applySaved();
    m_builtin = new BuiltinSource(this, m_library);
    m_system = new SystemSource(this);
    m_timekeeper = new Timekeeper(this);
    m_time = new TimeSource(this, m_timekeeper);
    m_calendar = new CalendarSource(this);
    m_focus = new FocusMode(this, m_timekeeper);
    m_awake = new KeepAwake(this);
    m_ai = new AiChat(this);
    m_rootSources = {new KRunnerSource(this), m_builtin, new AnswerSource(this), m_system, new ScriptSource(this, m_library), new ScriptCommandSource(this), new WindowLayoutSource(this, m_library), m_focus, new BrowserHistory(this, false), new PackageRootSource(this), new AppQuitSource(this, false), m_awake, new AiRootSource(this, m_ai), new LanguageSource(this), new NetworkSource(this), new DisplaySource(this), new PhoneSource(this), new AppSource(this), m_time, m_calendar, new WeatherSource(this), new DevSource(this), new ProjectSource(this), new DesktopSource(this), new ScreenTools(this), new MonitorSource(this)};
    m_pasteStack = new PasteStack(this, m_clipboard);
    m_views = {
        {PasteStackView, new PasteStackSource(this, m_pasteStack)},
        {MenusView, new MenuSource(this)},
        {TabsView, new BrowserTabsSource(this)},
        {HistoryView, new BrowserHistory(this, true)},
        {CalculationsView, new CalcHistory(this)},
        {ThemeView, new ThemeSource(this)},
        {PackagesView, new PackageSource(this, new PackageManager(this))},
        {AppsView, new AppQuitSource(this, true)},
        {AiChatView, new AiChatSource(this, m_ai)},
        {ClipboardView, new ClipboardSource(this, m_clipboard)},
        {FilesView, new FileSource(this)},
        {SnippetsView, new SnippetsSource(this, m_builtin)},
        {EmojiView, new EmojiSource(this)},
        {WindowsView, new WindowSource(this)},
        {TransformView, new TransformSource(this)},
        {ProcessesView, new ProcessSource(this)},
        {DownloadsView, new DownloadSource(this)},
    };
    m_rootSources << new DownloadRootSource(this, static_cast<DownloadSource *>(m_views.value(DownloadsView)));
    m_rootSources << new WallpaperSource(this);
    for (Source *s : m_rootSources + m_views.values())
        connectSource(s);
    for (Source *s : m_rootSources + m_views.values())
        s->setParent(this);
    connect(m_library, &Library::changed, this, [this] {
        if (isOpen())
            textChanged(m_search->text());
    });

    // Layout: [glyph][chip][search field][count] / results / [hints .. status]
    m_search->setPlaceholderText(rootPlaceholder());
    m_search->installEventFilter(this);
    m_search->setMinimumHeight(TokenHeight);
    m_count->setFont(pixelFont(m_count->font(), 12));
    m_count->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_chip->hide();
    m_glyph->onBack = [this] {
        if (m_actionsShown)
            showActions(false);
        else if (!m_prompt)
            goBack();
        m_search->setFocus();
    };
    // The open view's filter: choosing asks the view again.
    m_filter->setObjectName(QStringLiteral("filter"));
    m_filter->setFocusPolicy(Qt::NoFocus);
    m_filter->setFixedWidth(FilterWidth);
    m_filter->hide();
    connect(m_filter, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (!m_view || index < 0 || index == m_view->filter())
            return;
        m_view->setFilter(index);
        m_userMoved = false;
        m_view->query(m_search->text());
        m_search->setFocus();
    });
    m_hints->onClick = [this](const QString &keys) {
        if (keys == QStringLiteral("Escape")) {
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            handleKey(&escape);
            return;
        }
        if (keys == QStringLiteral("↵") && !m_prompt)
            runSelected(0);
        else if (keys == keyText(QKeySequence(Qt::CTRL | Qt::Key_K)))
            showActions(!m_actionsShown);
        m_search->setFocus();
    };
    connect(m_search, &QLineEdit::textEdited, this, [this] { m_reselectId.clear(); });
    connect(m_search, &QLineEdit::textChanged, this, &Launcher::textChanged);

    m_list->setModel(m_model);
    m_list->setItemDelegate(new ResultDelegate(m_list));
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setDragEnabled(true); // file results can be dragged into other apps
    m_list->setDragDropMode(QAbstractItemView::DragOnly);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setUniformItemSizes(false); // the first fallback row carries its caption band
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff); // the list scrolls under the keys and the wheel; the glass keeps its edge clear
    m_list->viewport()->setAutoFillBackground(false);
    m_list->setAttribute(Qt::WA_TranslucentBackground);
    connect(m_list, &QListView::clicked, this, [this] { runSelected(0); });
    connect(m_list->selectionModel(), &QItemSelectionModel::currentChanged, this, &Launcher::selectionChanged);
    // The empty state is painted on the card behind the (empty) list.
    connect(m_model, &QAbstractItemModel::modelReset, this, qOverload<>(&QWidget::update));

    // The panel's motion. One spring carries it from the capsule to its
    // place; while it does, the content is drawn through an effect that
    // fades it in and cuts it to the glass. The effect goes once the panel
    // has settled (effects make every repaint go through a pixmap).
    m_morph.jump(1);
    m_morph.onStep = [this](qreal) { morphStep(); };
    m_morph.onDone = [this] {
        m_card->setGraphicsEffect(nullptr);
        morphStep();
    };
    m_closeMorph.onStep = [this](qreal) { morphStep(); };
    m_closeMorph.onDone = [this] {
        if (m_closing)
            finishClose();
    };
    m_bodyHeight.onStep = [this](qreal) { morphStep(); };
    m_bodyHeight.onDone = [this] { morphStep(); };
    m_cardWidth.jump(PanelWidth);
    m_cardWidth.onStep = [this](qreal) {
        layoutCard();
        morphStep();
    };
    m_cardWidth.onDone = [this] { morphStep(); };
    m_glow.onStep = [this](qreal) { update(m_paintedArea); };
    // The picture of the screen fades into the glass when it arrives.
    m_frost.onStep = [this](qreal) { update(m_paintedArea); };
    connect(m_backdrop, &Backdrop::ready, this, [this] {
        // It must be this screen's, whole: the window covers it exactly.
        const QSize picture = m_backdrop->sharp().size();
        const qreal scale = picture.width() / qreal(qMax(1, width()));
        if (!isVisible() || !m_overlay || std::abs(picture.height() - height() * scale) > 2) {
            m_backdrop->clear();
            return;
        }
        m_frost.start(0, 1, Motion::Fade, Motion::exit());
    });

    auto *searchRow = m_searchRow = new QHBoxLayout;
    searchRow->setContentsMargins(SideInset - 4, 0, SideInset, 0); // the glyph is drawn 4 px inside its box
    searchRow->setSpacing(10);
    searchRow->addStrut(SearchRow);
    searchRow->addWidget(m_glyph);
    searchRow->addWidget(m_chip);
    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(m_args, 1);
    searchRow->addWidget(m_filter);
    searchRow->addWidget(m_count);
    auto *footer = m_footerRow = new QHBoxLayout;
    footer->setContentsMargins(SideInset, 0, SideInset, 0);
    footer->setSpacing(12);
    footer->addStrut(FooterRow);
    footer->addWidget(m_hints, 1);
    footer->addWidget(m_status);
    auto *column = new QVBoxLayout(m_card);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addLayout(searchRow);
    column->addSpacing(ListGap);
    auto *well = new QHBoxLayout(m_wellBox);
    well->setContentsMargins(0, 0, 0, 0);
    well->setSpacing(0);
    well->addWidget(m_list, 10);
    m_pane = new PreviewPane(m_wellBox);
    m_pane->hide();
    well->addWidget(m_pane, 13);
    column->addWidget(m_wellBox);
    column->addLayout(footer);
    column->addStretch(1); // nothing: the panel is as tall as its rows
    m_wellBox->setFixedHeight(EmptyHeight);
    m_cardTarget = QSize(PanelWidth, SearchRow + ListGap + EmptyHeight + FooterRow);
    m_bodyHeight.jump(m_cardTarget.height());
    syncGlyph();

    restyle();
    // Have the list's styling worked out before it is first shown.
    m_list->ensurePolished();
    for (QWidget *part : m_list->findChildren<QWidget *>())
        part->ensurePolished();
    setupWindow();
    setupShortcut();
    m_paster = new Paster(this);
    m_expansion = new Expansion(this);
    m_hotkeys = new AppHotkeys(this);
    connect(m_hotkeys, &AppHotkeys::commandTriggered, this, &Launcher::runCommand);
    m_pendingTimeout = new QTimer(this);
    m_pendingTimeout->setSingleShot(true);
    m_pendingTimeout->setInterval(3000);
    connect(m_pendingTimeout, &QTimer::timeout, this, [this] {
        m_pendingRunId.clear();
        notify(tr("That favourite is not available right now"));
    });

    // On Wayland the preview is drawn inside the launcher's full-screen
    // surface, so it reliably appears above the card; on X11 it is a
    // separate window that stays on top.
    m_preview = m_overlay ? new Panel(Panel::Embedded, this) : new Panel(Panel::Overlay);
    m_preview->hide();
    connect(m_preview, &Panel::visibilityChanged, this, &Launcher::updateFooter);
    // Load the media backend and image plugins once Lumen is idle, so the
    // first preview opens instantly.
    QTimer::singleShot(2000, this, &prewarmViewers);
    // The same for the index of installed apps: built here, not by the
    // first results that ask which app they are.
    // And the start screen's app rows with their icons.
    QTimer::singleShot(1200, this, [this] { appItems(); });
    QTimer::singleShot(1500, this, &Launcher::queryPanelInset);
}

Launcher::~Launcher()
{
    // The sources are deleted with the launcher's children, after its own
    // members: they must not report back to it any more.
    for (Source *source : std::as_const(m_connected))
        source->disconnect(this);
    if (!m_preview->parent())
        delete m_preview;
    delete m_notes;
    delete m_hud;
}

void Launcher::setupWindow()
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlag(Qt::FramelessWindowHint);
    m_overlay = onWayland();
    if (m_overlay) {
        // A transparent surface over the whole screen: a click outside the
        // panel closes the launcher, the panel has the room to rise from
        // the bottom, and a point of the window is that point of the screen
        // (the glass bends a picture of it).
        create();
        auto *layer = LayerShellQt::Window::get(windowHandle());
        layer->setLayer(LayerShellQt::Window::LayerOverlay);
        layer->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityExclusive);
        layer->setAnchors(LayerShellQt::Window::Anchors(LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom
                                                        | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight));
        layer->setExclusiveZone(-1);
        layer->setWantsToBeOnActiveScreen(true);
        layer->setScope(QStringLiteral("lumen"));
    } else {
        setWindowFlags(windowFlags() | Qt::Tool | Qt::WindowStaysOnTopHint);
        resize(m_cardTarget.grownBy(QMargins(Shadow, Shadow, Shadow, Shadow)));
    }
}

void Launcher::restyle()
{
    const QPalette pal = palette();
    static_cast<SearchField *>(m_search)->restyle(pal);
    QPalette quiet = pal;
    quiet.setColor(QPalette::WindowText, quietText(pal, 0.75));
    m_count->setPalette(quiet);
    m_rim = QImage(); // the light on the glass follows the scheme
    m_status->update();
    m_args->restyle();
    m_pane->restyle();
    // A thin pill scrollbar without buttons, hugging the well's right edge.
    m_list->setStyleSheet(QStringLiteral("QListView { background: transparent; }") + Style::scrollBars(pal));
    update();
}

void Launcher::setupShortcut()
{
    m_toggleAction->setObjectName(QStringLiteral("toggle"));
    connect(m_toggleAction, &QAction::triggered, this, &Launcher::toggle);
    const QList<QKeySequence> defaultKeys{QKeySequence(Qt::META | Qt::Key_Space)};
    KGlobalAccel::self()->setDefaultShortcut(m_toggleAction, defaultKeys);
    KGlobalAccel::self()->setShortcut(m_toggleAction, defaultKeys); // keeps a shortcut the user has changed

    // Direct shortcuts for the views; no keys by default, assignable in
    // System Settings → Keyboard → Shortcuts → Lumen.
    const QList<std::pair<QString, QString>> views{
        {QStringLiteral("clipboard"), tr("Clipboard History")},
        {QStringLiteral("files"), tr("Search Files")},
        {QStringLiteral("snippets"), tr("Search Snippets")},
        {QStringLiteral("emoji"), tr("Search Emoji")},
        {QStringLiteral("windows"), tr("Switch Window")},
        {QStringLiteral("menu"), tr("Search Menu Items")},
        {QStringLiteral("tabs"), tr("Search Browser Tabs")},
        {QStringLiteral("ai"), tr("AI Chat")},
        {QStringLiteral("notes"), tr("Notes")},
    };
    for (const auto &[name, text] : views) {
        auto *action = new QAction(text, this);
        action->setObjectName(QStringLiteral("view-") + name);
        connect(action, &QAction::triggered, this, [this, name] { showView(name, {}); });
        KGlobalAccel::self()->setShortcut(action, {});
    }
    // Paste the clipboard without its formatting, from any app.
    auto *plain = new QAction(tr("Paste as Plain Text"), this);
    plain->setObjectName(QStringLiteral("paste-plain"));
    connect(plain, &QAction::triggered, this, &Launcher::pastePlainText);
    KGlobalAccel::self()->setShortcut(plain, {});
}

bool Launcher::showView(const QString &name, const QString &query)
{
    if (name == QLatin1String("notes")) {
        openNotes();
        return true;
    }
    static const QHash<QString, View> names{
        {QStringLiteral("clipboard"), ClipboardView},
        {QStringLiteral("files"), FilesView},
        {QStringLiteral("snippets"), SnippetsView},
        {QStringLiteral("emoji"), EmojiView},
        {QStringLiteral("windows"), WindowsView},
        {QStringLiteral("transform"), TransformView},
        {QStringLiteral("processes"), ProcessesView},
        {QStringLiteral("downloads"), DownloadsView},
        {QStringLiteral("paste-stack"), PasteStackView},
        {QStringLiteral("menu"), MenusView},
        {QStringLiteral("tabs"), TabsView},
        {QStringLiteral("history"), HistoryView},
        {QStringLiteral("calculations"), CalculationsView},
        {QStringLiteral("theme"), ThemeView},
        {QStringLiteral("packages"), PackagesView},
        {QStringLiteral("apps"), AppsView},
        {QStringLiteral("ai"), AiChatView},
    };
    if (!names.contains(name))
        return false;
    if (!isOpen())
        showWithQuery({});
    openView(names.value(name), query);
    return true;
}

// ------------------------------------------------------------- showing

void Launcher::toggle()
{
    if (isOpen()) {
        hideLauncher();
        return;
    }
    // Reopened soon after closing: back where it was, the text selected so
    // typing replaces it.
    const int resume = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("General")).readEntry("ResumeSeconds", 90);
    const bool recent = m_closedAt.isValid() && m_closedAt.secsTo(QDateTime::currentDateTime()) < resume;
    const View view = m_views.key(m_closedView, RootView);
    if (recent && (view != RootView || !m_closedQuery.isEmpty())) {
        const QString query = m_closedQuery;
        showWithQuery(view == RootView ? query : QString());
        if (view != RootView)
            openView(view, query);
        m_search->selectAll();
        return;
    }
    showWithQuery({});
}

void Launcher::showWithQuery(const QString &query)
{
    const bool opening = !isOpen();
    if (m_closing) {
        cancelClose(); // caught on its way down: it rises again from where it is
    } else if (opening) {
        m_morph.jump(0);
        m_dim = 0;
        m_frost.jump(0);
        m_backdrop->clear();
        // Just before showing, so the picture holds no trace of the panel.
        // (A true-black theme keeps its glass solid: nothing to bend.)
        if (m_overlay && palette().color(QPalette::Window) != QColor(Qt::black))
            m_backdrop->capture();
    }
    // Settings edited outside Lumen take effect from the next opening (the
    // file is held open, see the constructor): one read per opening.
    KSharedConfig::openConfig(QStringLiteral("lumenrc"))->reparseConfiguration();
    for (Source *s : m_rootSources + m_views.values())
        s->sessionStarted();
    if (m_view || m_actionsShown || m_prompt) {
        // Already open somewhere else: back to the main search.
        m_actionsShown = false;
        if (m_prompt)
            endPrompt();
        openView(RootView);
    }
    m_search->setText(query);
    textChanged(query);
    show();
    raise();
    activateWindow();
    m_search->setFocus();
    if (opening)
        animateIn();
}

// The panel rises: a small capsule at the bottom of the screen is lifted
// and grown into the panel by one spring, a touch past its place, and
// settles; the content fades in once the shape is mostly open. The field
// takes keys from the first frame. KDE's animation speed setting scales it,
// and "instant" turns it off. (A window of its own, on X11, cannot travel:
// the panel is simply there.)
void Launcher::animateIn()
{
    if (!m_overlay || !Motion::enabled()) {
        m_morph.jump(1);
        m_dim = 1;
        m_card->setGraphicsEffect(nullptr);
        layoutCard();
        morphStep();
        return;
    }
    m_card->setGraphicsEffect(new RevealEffect(m_card));
    morphStep();
    m_morph.animateTo(1);
}

// The launcher is done with at once: its state is reset, the keys and the
// pointer go back to the desktop. On Wayland the glass, with a picture of
// its content, then runs back down into the capsule before the window goes.
void Launcher::hideLauncher()
{
    m_preview->hide();
    if (!isOpen())
        return;
    m_closedAt = QDateTime::currentDateTime();
    m_closedView = m_views.key(m_view, RootView) == RootView ? nullptr : m_view;
    m_closedQuery = m_prompt || m_actionsShown ? m_savedQuery : m_search->text();
    if (m_overlay && Motion::enabled()) {
        const Shape from = shape();
        const qreal open = m_morph.value();
        m_morph.stop();
        m_bodyHeight.jump(m_bodyHeight.value());
        m_cardWidth.jump(m_cardWidth.value());
        m_card->setGraphicsEffect(nullptr);
        m_card->clearMask();
        m_closingContent = m_card->grab();
        {
            // The hairline is the window's: it belongs in the picture too.
            QPainter p(&m_closingContent);
            p.setPen(Chrome::withAlpha(palette().color(QPalette::WindowText), 20));
            p.drawLine(QPointF(RuleInset, SearchRow + 0.5), QPointF(from.card.width() - RuleInset, SearchRow + 0.5));
        }
        m_closingSize = QSize(from.card.width(), qRound(m_bodyHeight.value()));
        m_closing = true;
        m_card->hide();
        setInteractive(false);
        StallWatch::setArmed(false);
        m_closeMorph.start(open, 0, CloseMs, Motion::exit());
    } else {
        m_morph.jump(1);
        m_card->setGraphicsEffect(nullptr);
        if (!m_overlay) // the window goes at once; a picture of the panel shrinks away in its place
            Ghost::dismiss(this, m_card->geometry().marginsAdded(QMargins(Shadow, Shadow, Shadow, Shadow)) & rect());
        hide();
        m_backdrop->clear();
    }
    for (Source *s : m_rootSources + m_views.values())
        s->sessionEnded();
    m_actionsShown = false;
    if (m_prompt)
        endPrompt();
    m_view = nullptr;
    dropViews();
    updatePane();
    m_chip->hide();
    m_runMode = false;
    syncGlyph();
    syncFilter();
    m_search->setPlaceholderText(rootPlaceholder());
    const QSignalBlocker block(m_search);
    m_search->clear();
    m_rootResults.clear();
    m_model->setItems({});
}

void Launcher::finishClose()
{
    m_closing = false;
    hide();
    setInteractive(true); // for the next opening
    m_card->show();
    m_cardTarget = QSize(); // sized afresh by the next results
    m_closingContent = QPixmap();
    m_backdrop->clear();
    m_rim = QImage();
    m_frost.jump(0);
    m_dim = 0;
    queryPanelInset(); // while idle, for the next opening
}

void Launcher::cancelClose()
{
    const qreal open = m_closeMorph.value();
    m_closeMorph.stop();
    m_closing = false;
    m_morph.jump(open);
    setInteractive(true);
    m_card->show();
    m_cardTarget = QSize(); // sized afresh by the results about to come
    m_closingContent = QPixmap();
    StallWatch::setArmed(true);
}

// Keys and clicks belong to the launcher while it is open; on its way out
// it takes neither, so the app behind has them back at once.
void Launcher::setInteractive(bool interactive)
{
    if (!m_overlay)
        return;
    LayerShellQt::Window::get(windowHandle())
        ->setKeyboardInteractivity(interactive ? LayerShellQt::Window::KeyboardInteractivityExclusive : LayerShellQt::Window::KeyboardInteractivityNone);
    windowHandle()->setFlag(Qt::WindowTransparentForInput, !interactive);
}

// Plasma's bottom panel, when it keeps room for itself: the capsule starts
// above it. Asked of the shell while Lumen is idle; without an answer (no
// Plasma, scripting locked down) the capsule sits at the screen's edge.
void Launcher::queryPanelInset()
{
    if (!m_overlay)
        return;
    auto msg = QDBusMessage::createMethodCall(QStringLiteral("org.kde.plasmashell"), QStringLiteral("/PlasmaShell"),
                                              QStringLiteral("org.kde.PlasmaShell"), QStringLiteral("evaluateScript"));
    msg.setArguments({QStringLiteral("var room = 0; panels().forEach(function (p) { if (p.location == 'bottom' && p.hiding == 'none') "
                                     "room = Math.max(room, p.height + (p.floating ? 8 : 0)); }); print(room);")});
    auto *reply = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg, 1500), this);
    connect(reply, &QDBusPendingCallWatcher::finished, this, [this, reply] {
        reply->deleteLater();
        const QDBusPendingReply<QString> answer = *reply;
        bool ok = false;
        const int room = answer.isError() ? 0 : answer.value().trimmed().toInt(&ok);
        m_panelInset = ok ? std::clamp(room, 0, 200) : 0;
    });
}

void Launcher::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    StallWatch::setArmed(true);
    if (!m_overlay) {
        // The panel's top a fifth of the way down the screen; it grows downwards.
        const QRect screen = QGuiApplication::primaryScreen()->availableGeometry();
        move(screen.center().x() - width() / 2, screen.top() + qRound(screen.height() * OpenAt) - Shadow);
    }
    layoutCard();
}

void Launcher::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    StallWatch::setArmed(false);
}

void Launcher::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layoutCard(); // on Wayland the compositor sends the screen size after showing
    morphStep();
}

// Where the glass is right now, and where its content sits. One value
// (`open`) carries the position, the width and the height from the capsule
// to the panel; the content keeps its size and hangs from the glass's top.
Launcher::Shape Launcher::shape() const
{
    Shape s;
    if (!m_overlay) {
        s.card = rect().marginsRemoved(QMargins(Shadow, Shadow, Shadow, Shadow));
        s.body = QRectF(s.card);
        s.radius = Radius;
        return s;
    }
    const QSize content = m_closing ? m_closingSize : QSize(qMin(qRound(m_cardWidth.value()), width() - 2 * ScreenGutter), m_cardTarget.height());
    const qreal bodyHeight = m_closing ? content.height() : m_bodyHeight.value();
    s.open = m_closing ? m_closeMorph.value() : m_morph.value();
    const qreal fromY = height() - m_panelInset - CapsuleMargin - CapsuleHeight;
    const qreal openY = qRound(height() * OpenAt);
    const qreal w = Motion::lerp(CapsuleWidth, content.width(), s.open);
    const qreal h = Motion::lerp(CapsuleHeight, bodyHeight, s.open);
    const qreal y = Motion::lerp(fromY, openY, s.open);
    s.body = QRectF(qRound((width() - w) / 2), y, w, h);
    s.radius = qMin(h / 2, qreal(Radius));
    s.card = QRect(qRound((width() - content.width()) / 2.0), qRound(y), content.width(), content.height());
    return s;
}

// The glass with the bloom of its edge and the shadow below it.
QRect Launcher::shapeArea(const Shape &shape) const
{
    return shape.body.adjusted(-Glass::Margin - 2, -Glass::Margin - 2, Glass::Margin + 2, 26).toAlignedRect();
}

qreal Launcher::contentOpacity(qreal open) const
{
    return m_overlay ? std::clamp((open - ContentFrom) / ContentOver, 0.0, 1.0) : 1.0;
}

// The glass moved: the content follows its top, cut to it while it is the
// smaller of the two, and what it covered and covers is repainted.
void Launcher::morphStep()
{
    if (!m_overlay) {
        update();
        return;
    }
    const Shape s = shape();
    if (!m_closing) {
        if (m_card->geometry() != s.card)
            m_card->setGeometry(s.card);
        auto *reveal = dynamic_cast<RevealEffect *>(m_card->graphicsEffect());
        if (reveal && s.open >= 1) {
            // Open: from here the spring only settles, and the content is itself again.
            m_card->setGraphicsEffect(nullptr);
            reveal = nullptr;
        }
        if (reveal) {
            m_card->clearMask();
            reveal->setReveal(contentOpacity(s.open), Chrome::roundedPath(s.body.translated(-s.card.topLeft()), s.radius));
        } else if (s.body.bottom() < s.card.bottom() + 0.5) {
            // Growing to hold more rows: they wait behind the glass's lower edge.
            m_card->setMask(QRegion(0, 0, s.card.width(), qMax(1, int(std::ceil(s.body.bottom())) - s.card.top())));
        } else {
            m_card->clearMask();
        }
    }
    // The desktop dims with the opening, and stays dimmed while the spring
    // settles around its place.
    const qreal dim = m_closing ? std::clamp(s.open, 0.0, 1.0) : qMax(m_dim, qMin(1.0, s.open));
    const QRect area = shapeArea(s);
    if (std::abs(dim - m_dim) > 0.001) {
        m_dim = dim;
        update();
    } else {
        update(area | m_paintedArea);
    }
    m_paintedArea = area;
}

void Launcher::layoutCard()
{
    if (m_closing)
        return; // the content is a picture until the window has gone
    m_card->setGeometry(shape().card);
}

// What the rows ask for, up to six of them.
int Launcher::listHeight() const
{
    const int most = VisibleRows * ResultDelegate::RowHeight;
    int height = 0;
    for (int row = 0; row < m_model->rowCount() && height < most; ++row)
        height += m_list->sizeHintForRow(row);
    return qMin(height, most);
}

// The panel is as tall as what it lists (a line of text when that is
// nothing), and wider with the preview pane. On Wayland the glass follows on
// a spring inside the full-screen surface; elsewhere the window takes the
// size at once.
void Launcher::syncCardSize()
{
    if (m_closing)
        return;
    const bool pane = m_pane->isVisibleTo(m_wellBox);
    int well = pane ? PaneRows * ResultDelegate::RowHeight : m_model->rowCount() ? listHeight() : EmptyHeight;
    const int around = SearchRow + ListGap + FooterRow;
    well = qMin(well, qMax(EmptyHeight, qRound(screen()->size().height() * 0.7) - around));
    const QSize target(pane ? PaneCardWidth : PanelWidth, around + well);
    if (target == m_cardTarget)
        return;
    const bool animate = m_overlay && isOpen() && Motion::enabled();
    if (target.width() != m_cardTarget.width()) {
        if (animate)
            m_cardWidth.to(target.width(), Motion::Resize, Motion::entrance());
        else
            m_cardWidth.jump(target.width());
    }
    if (target.height() != m_cardTarget.height()) {
        m_wellBox->setFixedHeight(well);
        // Until the panel is open its height is simply where the opening is going.
        if (animate && m_morph.value() > 0.98)
            m_bodyHeight.animateTo(target.height());
        else
            m_bodyHeight.jump(target.height());
    }
    m_cardTarget = target;
    if (!m_overlay)
        resize(target.grownBy(QMargins(Shadow, Shadow, Shadow, Shadow))); // a window of its own
    layoutCard();
    morphStep();
}

void Launcher::updatePane()
{
    const bool show = m_view && m_view->hasPreviewPane() && !m_actionsShown;
    if (show != m_pane->isVisibleTo(m_wellBox)) {
        m_pane->setVisible(show);
        syncCardSize();
    }
    if (show)
        m_pane->showItem(selectedItem());
}

// The glyph of the search row: a back arrow wherever Esc goes back (a view,
// the actions list), the lens in the main search. A prompt sets its own.
void Launcher::syncGlyph()
{
    if (m_prompt)
        return;
    m_glyph->setMode(m_view || m_actionsShown ? SearchGlyph::Back : SearchGlyph::Search);
    m_glyph->show();
}

// The count at the right of the search row: how many apps there are to
// search on the start screen, how many results otherwise, "command" for a
// shell line. A question in the field has none.
void Launcher::syncCount()
{
    QString text;
    const int rows = m_model->rowCount();
    if (m_prompt)
        text.clear();
    else if (m_actionsShown)
        text = plural(rows, tr("%1 action"), tr("%1 actions"));
    else if (!m_view && m_runMode)
        text = tr("command");
    else if (!m_view && m_search->text().trimmed().isEmpty())
        text = plural(AppIndex::all().size(), tr("%1 app"), tr("%1 apps"));
    else
        text = plural(rows, tr("%1 result"), tr("%1 results"));
    m_count->setText(text);
    m_count->setVisible(!text.isEmpty());
}

void Launcher::syncFilter()
{
    const QStringList names = m_view && !m_actionsShown && !m_prompt ? m_view->filterNames() : QStringList();
    const QSignalBlocker block(m_filter);
    QStringList shown;
    for (int i = 0; i < m_filter->count(); ++i)
        shown << m_filter->itemText(i);
    if (shown != names) {
        m_filter->clear();
        m_filter->addItems(names);
    }
    if (!names.isEmpty())
        m_filter->setCurrentIndex(m_view->filter());
    m_filter->setVisible(!names.isEmpty());
    m_filter->update();
}

void Launcher::mousePressEvent(QMouseEvent *event)
{
    if (m_closing)
        return;
    if (m_overlay && !shape().body.contains(event->position()))
        hideLauncher();
    else
        QWidget::mousePressEvent(event);
}

void Launcher::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ApplicationPaletteChange)
        Theme::applySaved(); // the system scheme changed under a chosen theme
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange)
        restyle();
    // On X11 the launcher is a normal window: close it when it loses focus.
    if (!m_overlay && event->type() == QEvent::ActivationChange && isOpen() && !isActiveWindow()) {
        // Lumen's own badge and messages are not meant to take focus; some
        // platforms give it to them anyway. Take it back rather than close.
        if (const QWidget *active = QApplication::activeWindow(); active && active->testAttribute(Qt::WA_ShowWithoutActivating)) {
            activateWindow();
            return;
        }
        hideLauncher();
    }
}

// The light on the glass: the rim bending the picture of the screen, the
// droplet highlight and the chrome edge, as one picture of the band along
// the edge. Kept until the shape or what is behind it changes; while the
// shape moves it is made at one sample per logical pixel, and once more at
// the screen's own resolution when it comes to rest.
QImage Launcher::rimPicture(const Shape &s)
{
    const QPalette pal = palette();
    const bool dark = Chrome::isDark(pal);
    const bool oled = pal.color(QPalette::Window) == QColor(Qt::black);
    const qreal frost = m_backdrop->isReady() && !oled ? m_frost.value() : 0;
    const bool moving = m_morph.isRunning() || m_closeMorph.isRunning() || m_bodyHeight.isRunning() || m_cardWidth.isRunning();
    const qreal scale = moving ? 1.0 : devicePixelRatioF();
    if (!m_rim.isNull() && m_rimBody == s.body && m_rimOpen == s.open && m_rimFrost == frost && m_rimPalette == pal.cacheKey()
        && m_rim.devicePixelRatio() == scale)
        return m_rim;
    Glass::Rim rim;
    rim.size = s.body.size();
    rim.radius = s.radius;
    rim.scale = scale;
    rim.offset = QPointF(s.body.x() - std::floor(s.body.x()), s.body.y() - std::floor(s.body.y()));
    const qreal open = std::clamp(s.open, 0.0, 1.0);
    const qreal tone = dark ? 1.0 : 0.6; // the same light, gentler on light glass
    if (frost > 0) {
        rim.source = &m_backdrop->sharp();
        rim.sourcePos = s.body.topLeft();
        rim.sourceScale = m_backdrop->sharp().width() / qreal(qMax(1, width()));
        rim.refraction = open * tone * frost;
    }
    rim.droplet = oled ? 0 : (1.0 - 0.4 * open) * tone;
    rim.chrome = RimLight * tone;
    rim.bandScale = 0.6 + 0.4 * open;
    rim.bloomOut = dark;
    m_rim = Glass::render(rim);
    m_rimBody = s.body;
    m_rimOpen = s.open;
    m_rimFrost = frost;
    m_rimPalette = pal.cacheKey();
    return m_rim;
}

void Launcher::paintEvent(QPaintEvent *event)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    const bool dark = Chrome::isDark(pal);
    const bool oled = pal.color(QPalette::Window) == QColor(Qt::black);
    const Shape s = shape();

    // The desktop, dimmed a little so the panel reads.
    if (m_overlay && m_dim > 0)
        p.fillRect(event->rect(), QColor::fromRgbF(0, 0, 0, float((dark ? 0.15 : 0.08) * m_dim)));
    drawGlow(p, s.body, qMax(0.0, s.open), dark);

    // The glass: what is behind it, frosted, under the tint; then its light.
    const QPainterPath glass = Chrome::roundedPath(s.body, s.radius);
    const qreal frost = m_backdrop->isReady() && !oled ? m_frost.value() : 0;
    if (frost > 0) {
        const QImage &picture = m_backdrop->frost();
        const qreal scale = picture.width() / qreal(qMax(1, width()));
        const QRectF part = s.body.adjusted(-1, -1, 1, 1);
        p.save();
        p.setClipPath(glass);
        p.setOpacity(frost);
        p.drawImage(part, picture, QRectF(part.topLeft() * scale, part.size() * scale));
        p.restore();
    }
    p.fillPath(glass, glassTint(pal, s.open, frost));
    Glass::draw(p, s.body.topLeft(), rimPicture(s));

    const qreal content = contentOpacity(s.open);
    if (content <= 0)
        return;
    p.setOpacity(content);
    if (m_closing) {
        // The content as it was, going with the glass.
        p.setClipPath(glass);
        p.drawPixmap(s.card.topLeft(), m_closingContent);
        return;
    }
    if (content < 1 || s.body.bottom() < s.card.bottom() || s.body.width() < s.card.width())
        p.setClipPath(glass);
    const QRect cardRect = s.card;
    const QColor ink = pal.color(QPalette::WindowText);

    if (m_prompt && !m_args->isVisibleTo(m_card)) {
        // The field is asking something: an accent-tinted outline around
        // the search row marks it as the place to answer, glowing up as the
        // question is put. (Argument fields are tokens that ring themselves.)
        const qreal glow = m_glow.value();
        const QRect row = (m_glyph->geometry() | m_search->geometry()).translated(cardRect.topLeft()).adjusted(-9, 9, 9, -9);
        const QColor accent = pal.color(QPalette::Highlight);
        p.setPen(QPen(Chrome::withAlpha(accent, qRound((dark ? 150 : 120) * glow)), 1.0));
        p.setBrush(Chrome::withAlpha(accent, qRound((dark ? 30 : 18) * glow)));
        const qreal spread = (1 - glow) * 3; // closes in on the row as it brightens
        p.drawRoundedRect(QRectF(row).adjusted(0.5 - spread, 0.5 - spread, -0.5 + spread, -0.5 + spread), 13 + spread, 13 + spread);
    }

    // A hairline under the search row.
    p.setPen(Chrome::withAlpha(ink, 20));
    const qreal ruleY = cardRect.top() + SearchRow + 0.5;
    p.drawLine(QPointF(cardRect.left() + RuleInset, ruleY), QPointF(cardRect.right() + 1 - RuleInset, ruleY));

    const QRect listRect = m_wellBox->geometry().translated(cardRect.topLeft());
    if (m_pane->isVisibleTo(m_wellBox)) {
        // And one between the results and the preview.
        const int x = listRect.left() + m_pane->geometry().left();
        p.setPen(Chrome::withAlpha(ink, 20));
        p.drawLine(QPointF(x - 0.5, listRect.top() + 12), QPointF(x - 0.5, listRect.bottom() - 12));
    }

    if (m_model->rowCount() == 0) {
        // The empty state: one quiet line where the list would be.
        const QString typed = m_search->text().trimmed();
        QString text;
        if (m_actionsShown)
            text = tr("No action matches");
        else if (!m_view && m_runMode)
            text = tr("Type a shell command to run");
        else if (typed.isEmpty())
            text = m_view ? tr("Nothing here yet") : tr("No applications found");
        else
            text = tr("Nothing matches “%1”").arg(typed);
        QRect area = listRect;
        if (m_pane->isVisibleTo(m_wellBox))
            area.setWidth(m_pane->geometry().left());
        p.setFont(pixelFont(font(), 13));
        p.setPen(Chrome::mutedText(pal));
        p.drawText(area.adjusted(SideInset, 0, -SideInset, 0), Qt::AlignCenter,
                   p.fontMetrics().elidedText(text, Qt::ElideMiddle, area.width() - 2 * SideInset));
    }
}

// -------------------------------------------------------------- search

void Launcher::setQuery(const QString &query)
{
    if (m_search->text() == query)
        textChanged(query); // nothing to announce, but what is listed may be stale (a prompt just ended)
    m_search->setText(query);
    m_search->setCursorPosition(int(query.size()));
}

void Launcher::openView(View view, const QString &query)
{
    dropViews();
    m_forward.clear(); // somewhere new: nothing ahead any more
    revealList(view == RootView ? ResultList::FromLeft : ResultList::FromRight);
    setView(m_views.value(view), query);
}

void Launcher::pushView(Source *source, const QString &query)
{
    if (!source->parent()) {
        source->setParent(this);
        m_ownedViews.insert(source);
    }
    connectSource(source);
    m_forward.clear();
    revealList(ResultList::FromRight);
    if (m_view)
        m_viewStack.append({m_view, m_search->text()});
    else
        m_viewStack.append({nullptr, m_search->text()}); // the main search
    source->sessionStarted();
    setView(source, query);
}

void Launcher::connectSource(Source *source)
{
    if (m_connected.contains(source))
        return;
    m_connected.insert(source);
    connect(source, &Source::resultsReady, this, [this, source](const QList<Item> &items) { sourceResults(source, items); });
    connect(source, &QObject::destroyed, this, [this, source] {
        m_connected.remove(source);
        m_ownedViews.remove(source);
    });
}

void Launcher::dropViews()
{
    for (const auto &[source, query] : std::as_const(m_viewStack))
        if (source && m_ownedViews.contains(source) && source != m_view)
            source->deleteLater();
    if (m_view && m_ownedViews.contains(m_view)) {
        m_view->deleteLater();
        m_view = nullptr;
    }
    m_viewStack.clear();
}

bool Launcher::goBack()
{
    if (!m_view)
        return false;
    Source *left = m_view;
    const QString leftQuery = m_search->text();
    if (m_viewStack.isEmpty()) {
        openView(RootView);
    } else {
        const auto [below, query] = m_viewStack.takeLast();
        revealList(ResultList::FromLeft);
        setView(below, query);
    }
    // Pushed views are deleted on leaving; the others can be returned to.
    if (m_ownedViews.contains(left))
        left->deleteLater();
    else
        m_forward.append({left, leftQuery});
    return true;
}

void Launcher::goForward()
{
    if (m_forward.isEmpty())
        return;
    const auto [view, query] = m_forward.takeLast();
    if (m_view)
        m_viewStack.append({m_view, m_search->text()});
    revealList(ResultList::FromRight);
    setView(view, query);
}

// The next results slide in from the side the navigation went, unless the
// card is still opening (one motion at a time).
void Launcher::revealList(int how)
{
    if (isOpen() && !m_morph.isRunning())
        m_list->revealNext(ResultList::Reveal(how));
}

void Launcher::setView(Source *source, const QString &query)
{
    m_view = source;
    m_actionsShown = false;
    m_chip->hide(); // the footer names the view; the row shows the way back
    syncGlyph();
    syncFilter();
    m_search->setPlaceholderText(m_view ? m_view->viewPlaceholder() : rootPlaceholder());
    const QSignalBlocker block(m_search);
    m_search->setText(query);
    textChanged(query);
    updatePane();
}

void Launcher::textChanged(const QString &text)
{
    m_userMoved = !m_reselectId.isEmpty();
    if (m_actionsShown) {
        QList<Item> rows;
        for (const Action &a : m_actionsItem.actions) {
            if (!text.isEmpty() && fuzzyScore(text, a.text) <= 0)
                continue;
            Item row;
            row.title = a.text;
            row.kind = keyText(a.shortcut);
            row.keyKind = true;
            row.icon = QIcon::fromTheme(a.iconName.isEmpty() ? QStringLiteral("go-next") : a.iconName);
            row.actions << a;
            rows << row;
        }
        if (rows.size() == m_actionsItem.actions.size() && !rows.isEmpty())
            rows.first().kind = QStringLiteral("↵");
        showItems(rows);
        return;
    }
    if (m_prompt)
        return; // the field holds an answer being typed
    if (m_view) {
        m_view->query(text);
        return;
    }
    // A line that starts with ">" is for the shell: nothing is searched.
    m_runMode = text.trimmed().startsWith(u'>');
    if (m_runMode) {
        showRootResults();
        return;
    }
    // An alias searches for its result's title and puts that result first.
    QString search = text;
    m_aliasId.clear();
    for (const Library::Alias &a : m_library->aliases()) {
        if (text.trimmed().compare(a.alias, Qt::CaseInsensitive) == 0) {
            search = a.title;
            m_aliasId = a.id;
        }
    }
    // Sources that answer at once are listed together, not one by one.
    m_querying = true;
    for (Source *s : m_rootSources)
        s->query(search);
    m_querying = false;
    showRootResults();
}

void Launcher::sourceResults(Source *source, const QList<Item> &items)
{
    if (!m_pendingRunId.isEmpty() && m_rootSources.contains(source)) {
        for (const Item &item : items) {
            if (item.id == m_pendingRunId && !item.actions.isEmpty()) {
                const Item found = item;
                m_pendingRunId.clear();
                m_pendingTimeout->stop();
                // Asked for by a global shortcut while Lumen is closed: what
                // stays open (a view, a command's fields) needs it on screen.
                if (found.actions.first().keepOpen && !isOpen())
                    showWithQuery({});
                runAction(found, found.actions.first());
                return;
            }
        }
    }
    if (m_actionsShown || m_prompt)
        return;
    if (source == m_view) {
        showItems(items);
    } else if (!m_view && m_rootSources.contains(source)) {
        m_rootResults.insert(source, items);
        if (!m_querying)
            showRootResults();
    }
}

void Launcher::showRootResults()
{
    const QString searched = m_search->text().trimmed();
    if (m_runMode) {
        // One row: the line, to run. No results, no fallbacks.
        const QString command = searched.mid(1).trimmed();
        m_model->setSearchText({});
        showItems(command.isEmpty() ? QList<Item>() : QList<Item>{shellItem(command, palette())});
        return;
    }
    QList<Item> all;
    if (searched.isEmpty()) {
        // Start screen: Lumen's commands and the installed apps, most used first.
        all = m_builtin->allCommands();
        all << appItems();
        for (Item &item : all)
            item.score = m_usage.boost(item.id);
        // Timers, the next meeting, what is playing, favourites, then the rest.
        all = m_focus->startItems() + m_awake->startItems() + m_time->startItems() + m_calendar->startItems()
            + static_cast<PasteStackSource *>(m_views.value(PasteStackView))->startItems() + m_system->startItems() + favouriteItems() + all;
    } else {
        for (auto it = m_rootResults.cbegin(); it != m_rootResults.cend(); ++it)
            all << it.value();
        for (Item &item : all)
            item.score += m_usage.boost(item.id);
    }
    // Computed first: it also tells personalActions() what can be a fallback.
    const QList<Item> fallbacks = searched.isEmpty() ? QList<Item>() : fallbackItems(searched);

    // Aliases: the result an alias brings up goes first; every result with
    // an alias shows it. Results that can be kept get the personal actions.
    // Results turned off in the settings are left out. An app is known to
    // the settings as "app:" and its desktop entry, whichever plugin found it.
    QHash<QString, QString> aliasOf;
    for (const Library::Alias &a : m_library->aliases())
        aliasOf.insert(a.id, a.alias);
    const QSet<QString> disabled = m_library->disabled();
    QList<Item> kept;
    kept.reserve(all.size());
    for (Item &item : all) {
        QString appKey;
        if (item.id.startsWith(QLatin1String("app:")) || item.kind.startsWith(QLatin1String("Applications"))) {
            if (const KService::Ptr app = serviceFor(item)) {
                appKey = QStringLiteral("app:") + app->storageId();
                if (const QKeySequence keys = m_hotkeys->keysFor(app->storageId()); !keys.isEmpty())
                    item.kind += QStringLiteral(" · ") + keys.toString(QKeySequence::NativeText);
            }
        }
        if (!disabled.isEmpty()) {
            const QString own = item.id.startsWith(QLatin1String("favourite:")) ? item.id.mid(10) : item.id;
            if (disabled.contains(own) || (!appKey.isEmpty() && disabled.contains(appKey)))
                continue;
        }
        const bool aliased = !m_aliasId.isEmpty() && (item.id == m_aliasId || appKey == m_aliasId);
        if (aliased)
            item.score = 500;
        auto alias = aliasOf.constFind(item.id);
        if (alias == aliasOf.constEnd() && !appKey.isEmpty())
            alias = aliasOf.constFind(appKey);
        if (alias != aliasOf.constEnd())
            item.kind = item.kind.isEmpty() ? *alias : item.kind + QStringLiteral(" · ") + *alias;
        if (const QKeySequence keys = m_hotkeys->commandKeys(item.id); !keys.isEmpty())
            item.kind += (item.kind.isEmpty() ? QString() : QStringLiteral(" · ")) + keys.toString(QKeySequence::NativeText);
        if (!item.id.startsWith(QLatin1String("favourite:")))
            item.actions << personalActions(item);
        kept << item;
    }
    all = kept;

    // A typo match for an app that KRunner found anyway is a duplicate.
    QSet<QString> titles;
    for (const Item &item : std::as_const(all))
        if (!item.id.startsWith(QLatin1String("app:")))
            titles.insert(item.title.toLower());
    all.removeIf([&](const Item &item) { return item.id.startsWith(QLatin1String("app:")) && titles.contains(item.title.toLower()); });

    // Lumen's own answers replace KRunner's simpler versions of them.
    static const QHash<QString, QString> replaces{
        {QStringLiteral("answer:colour"), QStringLiteral("Colors")},
        {QStringLiteral("answer:time"), QStringLiteral("Date and Time")},
    };
    QStringList hiddenKinds;
    for (const Item &item : std::as_const(all))
        if (replaces.contains(item.id))
            hiddenKinds << replaces.value(item.id);
    // Lumen reads browser history itself, from every browser.
    if (std::any_of(all.cbegin(), all.cend(), [](const Item &item) { return item.id.startsWith(QLatin1String("history:")); }))
        hiddenKinds << QStringLiteral("Browser History");
    all.removeIf([&](const Item &item) { return hiddenKinds.contains(item.kind); });

    std::stable_sort(all.begin(), all.end(), [](const Item &a, const Item &b) { return a.score > b.score; });
    // What was typed is a calculation: its answer leads the list as the
    // calculator card (the best of them, should several plugins answer).
    for (qsizetype i = 0; i < all.size(); ++i) {
        if (CalcHistory::isCalculation(all.at(i).id, all.at(i).kind) && all.at(i).title != searched) {
            Item answer = all.takeAt(i);
            answer.expression = searched;
            all.prepend(answer);
            break;
        }
    }
    if (all.size() > MaxResults && !searched.isEmpty()) // the start screen lists everything
        all.resize(MaxResults);
    // The fallback commands close the list, in the user's order.
    all << fallbacks;
    m_model->setSearchText(searched);
    showItems(all);
}

// The installed apps as rows. Looking up an icon takes a moment, so the
// rows are made once (while Lumen is idle, see the constructor) and again
// only when an app was installed or removed.
const QList<Item> &Launcher::appItems()
{
    const QList<KService::Ptr> &apps = AppIndex::all();
    if (m_appItemsGeneration == AppIndex::generation())
        return m_appItems;
    m_appItemsGeneration = AppIndex::generation();
    m_appItems.clear();
    m_appItems.reserve(apps.size());
    for (const KService::Ptr &app : apps) {
        Item item;
        item.id = QStringLiteral("app:") + app->storageId();
        item.title = app->name();
        item.subtitle = app->genericName().isEmpty() ? app->comment() : app->genericName();
        item.kind = tr("Applications");
        item.icon = QIcon::fromTheme(app->icon());
        if (item.icon.isNull()) {
            static const QIcon plain = QIcon::fromTheme(QStringLiteral("application-x-executable"));
            item.icon = plain;
        }
        item.actions << Action{tr("Open Application"), {}, {}, [app] { (new KIO::ApplicationLauncherJob(app))->start(); }};
        m_appItems << item;
    }
    return m_appItems;
}

QList<Item> Launcher::fallbackChoices() const
{
    QList<Item> items;
    for (const Source *s : m_rootSources)
        items << s->fallbackItems(QStringLiteral("…"));
    return items;
}

QList<Item> Launcher::fallbackItems(const QString &text)
{
    QHash<QString, Item> available;
    for (const Source *s : std::as_const(m_rootSources))
        for (const Item &item : s->fallbackItems(text))
            available.insert(item.id, item);
    m_fallbackIds = QSet<QString>(available.keyBegin(), available.keyEnd());
    QList<Item> items;
    for (const QString &id : m_library->fallbacks()) {
        if (!available.contains(id) || m_library->isDisabled(id))
            continue;
        Item item = available.value(id);
        item.id = QStringLiteral("fallback:") + id;
        item.kind = tr("Fallback");
        item.score = 0;
        items << item;
    }
    return items;
}

void Launcher::showItems(const QList<Item> &items)
{
    // Keep a selection the user made on the same result when results are
    // refined; otherwise the best result is selected.
    const Item *current = selectedItem();
    const QString selectedId = !m_reselectId.isEmpty() ? m_reselectId : current && m_userMoved ? current->id : QString();
    m_model->setItems(items);
    syncCardSize(); // as tall as what is listed
    syncCount();
    int row = 0;
    for (int i = 0; i < items.size() && !selectedId.isEmpty(); ++i) {
        if (items.at(i).id == selectedId) {
            row = i;
            m_reselectId.clear();
        }
    }
    if (!items.isEmpty())
        m_list->setCurrentIndex(m_model->index(row));
    updateFooter();
}

// ------------------------------------------------------------- actions

const Item *Launcher::selectedItem() const
{
    return m_model->itemAt(m_list->currentIndex().row());
}

void Launcher::showActions(bool show)
{
    if (show) {
        const Item *item = selectedItem();
        if (!item || item->actions.isEmpty())
            return;
        m_actionsItem = *item;
        m_savedQuery = m_search->text();
        m_actionsShown = true;
        syncGlyph();
        syncFilter();
        m_chip->present(tr("Actions"), false);
        m_search->setPlaceholderText(tr("Search actions for “%1”…").arg(item->title));
        const QSignalBlocker block(m_search);
        m_search->clear();
        revealList(ResultList::FromBelow); // the actions pop up over the results
        textChanged({});
    } else {
        m_actionsShown = false;
        m_chip->hide();
        syncGlyph();
        syncFilter();
        m_search->setPlaceholderText(m_view ? m_view->viewPlaceholder() : rootPlaceholder());
        // Return to the result whose actions were shown, once the (possibly
        // asynchronous) results are back.
        m_reselectId = m_actionsItem.id;
        const QSignalBlocker block(m_search);
        m_search->setText(m_savedQuery);
        revealList(ResultList::FadeIn);
        textChanged(m_savedQuery);
    }
    updatePane();
}

void Launcher::runAction(const Item &item, const Action &action)
{
    if (!action.run)
        return;
    m_usage.record(item.id);
    // An app found by a search is the app of the start screen.
    if (!item.id.startsWith(QLatin1String("app:"))) {
        if (const KService::Ptr app = serviceFor(item))
            m_usage.record(QStringLiteral("app:") + app->storageId());
    }
    if (!m_view && !m_actionsShown && CalcHistory::isCalculation(item.id, item.kind))
        CalcHistory::record(m_search->text(), item.title);
    const auto run = action.run; // the item may be replaced while it runs
    if (action.keepOpen) {
        if (m_actionsShown)
            showActions(false);
        run();
    } else {
        run(); // while focused, so launched apps may take focus
        hideLauncher();
        m_closedAt = {}; // done: the next opening starts afresh
    }
}

void Launcher::runSelected(int actionIndex)
{
    const Item *item = selectedItem();
    if (!item || actionIndex >= item->actions.size())
        return;
    if (m_actionsShown)
        runAction(m_actionsItem, item->actions.first());
    else
        runAction(*item, item->actions.at(actionIndex));
}

// While a preview is open it follows the selection, like Quick Look in a
// file manager; it closes on a result that is not a local file.
void Launcher::selectionChanged()
{
    updatePane();
    if (m_preview->isVisible()) {
        const Item *item = selectedItem();
        if (item && !item->filePath.isEmpty())
            m_preview->showFile(item->filePath);
        else
            m_preview->dismiss();
    }
    updateFooter();
}

void Launcher::moveSelection(int delta)
{
    const int count = m_model->rowCount();
    if (count == 0)
        return;
    const int row = std::clamp(m_list->currentIndex().row() + delta, 0, count - 1);
    m_list->setCurrentIndex(m_model->index(row));
    m_userMoved = true;
}

void Launcher::updateFooter()
{
    const Item *item = selectedItem();
    // The mark alone stands for the main search; a view or a result's
    // actions are named beside it.
    m_status->setName(m_actionsShown ? m_actionsItem.title : m_view ? m_view->viewTitle() : QString());
    if (m_status->isToasting())
        return;

    QList<KeyHints::Hint> hints;
    if (m_prompt) {
        // Answering a question: Enter answers (a key combination answers
        // by itself), Esc goes back to the search.
        if (m_prompt->onKeys)
            m_status->setName(tr("Waiting for a key combination…"));
        else if (m_prompt->onArguments && m_args->count() > 1)
            hints << KeyHints::Hint{tr("next"), QStringLiteral("Tab")} << KeyHints::Hint{tr("run"), QStringLiteral("↵")};
        else
            hints << KeyHints::Hint{m_prompt->onArguments ? tr("run") : tr("done"), QStringLiteral("↵")};
        hints << KeyHints::Hint{tr("cancel"), QStringLiteral("Escape")};
        m_hints->setHints(hints);
        return;
    }
    hints << KeyHints::Hint{tr("select"), QStringLiteral("↑↓")};
    if (item && !item->filePath.isEmpty() && !m_actionsShown)
        hints << KeyHints::Hint{m_preview->isVisible() ? tr("close preview") : tr("preview"),
                                m_userMoved || m_preview->isVisible() ? tr("Space") : keyText(QKeySequence(Qt::CTRL | Qt::Key_Y))};
    if (item && !item->actions.isEmpty()) {
        // What Enter does, in the footer's lower case; an app simply opens.
        const QString first = m_actionsShown ? item->title : item->actions.first().text;
        hints << KeyHints::Hint{!m_actionsShown && first == tr("Open Application") ? tr("open") : QLocale().toLower(first), QStringLiteral("↵")};
        if (!m_actionsShown && item->actions.size() > 1)
            hints << KeyHints::Hint{tr("actions"), keyText(QKeySequence(Qt::CTRL | Qt::Key_K))};
    }
    if (!m_view && !m_actionsShown && !m_runMode)
        hints << KeyHints::Hint{tr("command"), QStringLiteral(">")};
    hints << KeyHints::Hint{m_view || m_actionsShown ? tr("back") : tr("close"), QStringLiteral("Escape")};
    m_hints->setHints(hints);
}

void Launcher::notify(const QString &message)
{
    if (!isOpen()) {
        m_hud->flash(message);
        return;
    }
    m_status->toast(message);
}

// The footer's key cap for a shortcut just used goes down and comes up.
void Launcher::pressHint(const QString &keys)
{
    m_hints->press(keys);
}

// ---------------------------------------------------------------- keys

bool Launcher::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched == m_search || m_args->owns(watched)) && event->type() == QEvent::KeyPress)
        return handleKey(static_cast<QKeyEvent *>(event));
    return QWidget::eventFilter(watched, event);
}

bool Launcher::handleKey(QKeyEvent *event)
{
    // Ctrl+, opens the settings from anywhere (but not while a key
    // combination is being recorded: it could be the one).
    if (event->key() == Qt::Key_Comma && event->modifiers() == Qt::ControlModifier && !(m_prompt && m_prompt->onKeys)) {
        openSettings(GeneralTab, false);
        return true;
    }
    if (m_prompt && m_prompt->onArguments)
        return handleArgumentKey(event);
    const QKeySequence pressed(event->keyCombination());

    // A result's own shortcuts (Ctrl+P Pin, Ctrl+Return Show in Folder, ...).
    if (const Item *item = selectedItem(); item && !m_actionsShown) {
        for (const Action &a : item->actions) {
            if (!a.shortcut.isEmpty() && a.shortcut == pressed) {
                runAction(*item, a);
                return true;
            }
        }
    }

    // Ctrl+Y previews any local file, also while typing.
    if (pressed == QKeySequence(Qt::CTRL | Qt::Key_Y)) {
        if (const Item *item = selectedItem(); item && !item->filePath.isEmpty() && !m_actionsShown) {
            pressHint(keyText(pressed));
            quickLook(item->filePath);
        }
        return true;
    }

    // Space previews the selected file once the user has moved to it with the
    // arrow keys (before that it types a space), and closes an open preview.
    if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier) {
        if (m_preview->isVisible()) {
            pressHint(tr("Space"));
            m_preview->dismiss();
            return true;
        }
        const Item *item = selectedItem();
        if (m_userMoved && !m_actionsShown && item && !item->filePath.isEmpty()) {
            pressHint(tr("Space"));
            quickLook(item->filePath);
            return true;
        }
        return false;
    }

    if (m_prompt) {
        if (event->key() == Qt::Key_Escape) {
            pressHint(QStringLiteral("Escape"));
            endPrompt();
            setQuery(m_savedQuery);
            return true;
        }
        if (m_prompt->onKeys) {
            // Wait for a real key; modifiers alone only start the combination.
            if (event->key() == Qt::Key_Shift || event->key() == Qt::Key_Control || event->key() == Qt::Key_Alt
                || event->key() == Qt::Key_Meta || event->key() == Qt::Key_Super_L || event->key() == Qt::Key_Super_R)
                return true;
            const auto done = m_prompt->onKeys;
            endPrompt();
            setQuery(m_savedQuery);
            done(pressed);
            return true;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            pressHint(QStringLiteral("↵"));
            const QString answer = m_search->text();
            const auto done = m_prompt->onText;
            endPrompt();
            setQuery(m_savedQuery);
            done(answer);
            return true;
        }
        return false;
    }

    switch (event->key()) {
    case Qt::Key_Down:
        moveSelection(1);
        return true;
    case Qt::Key_Up:
        moveSelection(-1);
        return true;
    case Qt::Key_PageDown:
        moveSelection(8);
        return true;
    case Qt::Key_PageUp:
        moveSelection(-8);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        pressHint(QStringLiteral("↵"));
        runSelected(0);
        return true;
    case Qt::Key_Tab:
        // A command with arguments asks for them; otherwise complete the
        // search to the selected result's name.
        if (const Item *item = selectedItem(); item && !m_actionsShown && !item->actions.isEmpty() && item->actions.first().asksArguments)
            runSelected(0);
        else if (item && !m_actionsShown && !item->title.isEmpty())
            setQuery(item->title);
        return true;
    case Qt::Key_K:
        if (event->modifiers() == Qt::ControlModifier) {
            pressHint(keyText(pressed));
            showActions(!m_actionsShown);
            return true;
        }
        break;
    case Qt::Key_BracketLeft: // Ctrl+[ back, Ctrl+] forward, as in Raycast
        if (event->modifiers() == Qt::ControlModifier && !m_actionsShown) {
            goBack();
            return true;
        }
        break;
    case Qt::Key_BracketRight:
        if (event->modifiers() == Qt::ControlModifier && !m_actionsShown) {
            goForward();
            return true;
        }
        break;
    case Qt::Key_Escape:
        if (m_preview->isVisible())
            m_preview->dismiss();
        else if (m_actionsShown)
            showActions(false);
        else if (m_view)
            goBack();
        else
            hideLauncher();
        pressHint(QStringLiteral("Escape"));
        return true;
    case Qt::Key_F:
        // Ctrl+F opens the view's filter.
        if (event->modifiers() == Qt::ControlModifier && m_filter->isVisibleTo(m_card)) {
            m_filter->showPopup();
            return true;
        }
        break;
    case Qt::Key_Backspace:
        if (m_search->text().isEmpty() && (m_actionsShown || m_view)) {
            if (m_actionsShown)
                showActions(false);
            else
                goBack();
            return true;
        }
        break;
    default:
        break;
    }
    return false;
}

// ------------------------------------------------------------- helpers

void Launcher::setClipboardText(const QString &text)
{
    if (onWayland() && !QStandardPaths::findExecutable(QStringLiteral("wl-copy")).isEmpty())
        wlCopy(text.toUtf8(), {});
    else
        QGuiApplication::clipboard()->setText(text);
}

void Launcher::setClipboardImage(const QString &pngPath)
{
    QFile f(pngPath);
    if (!f.open(QIODevice::ReadOnly))
        return;
    if (onWayland() && !QStandardPaths::findExecutable(QStringLiteral("wl-copy")).isEmpty())
        wlCopy(f.readAll(), QStringLiteral("image/png"));
    else
        QGuiApplication::clipboard()->setImage(QImage(pngPath));
}

void Launcher::copyText(const QString &text)
{
    setClipboardText(text);
    m_list->pulse();
    notify(tr("Copied to Clipboard"));
}

void Launcher::copyImage(const QString &pngPath)
{
    setClipboardImage(pngPath);
    notify(tr("Copied Image"));
}

bool Launcher::canPaste() const
{
    const KConfigGroup general = KSharedConfig::openConfig(QStringLiteral("lumenrc"))->group(QStringLiteral("General"));
    return general.readEntry("PasteDirectly", true) && m_paster->isAvailable();
}

void Launcher::pasteText(const QString &text, int cursorBack)
{
    setClipboardText(text);
    // Once Lumen is gone and focus is back in the previous window.
    runAfterHide([this, cursorBack] {
        m_paster->paste();
        if (cursorBack > 0)
            QTimer::singleShot(80, this, [this, cursorBack] { m_paster->left(cursorBack); });
    });
}

void Launcher::pasteNow(const QString &text)
{
    setClipboardText(text);
    QTimer::singleShot(60, this, [this] { m_paster->paste(); }); // once the clipboard is served
}

void Launcher::pasteImageNow(const QString &pngPath)
{
    setClipboardImage(pngPath);
    QTimer::singleShot(60, this, [this] { m_paster->paste(); });
}

void Launcher::pastePlainText()
{
    // Taking the text alone and copying it back drops the formatting.
    auto use = [this](const QString &text) {
        if (text.isEmpty()) {
            notify(tr("Nothing to paste"));
            return;
        }
        if (isOpen())
            pasteText(text);
        else
            pasteNow(text);
    };
    if (onWayland() && !QStandardPaths::findExecutable(QStringLiteral("wl-paste")).isEmpty()) {
        auto *proc = new QProcess(this);
        connect(proc, &QProcess::finished, this, [proc, use] {
            proc->deleteLater();
            use(QString::fromUtf8(proc->readAllStandardOutput()));
        });
        proc->start(QStringLiteral("wl-paste"), {QStringLiteral("--no-newline"), QStringLiteral("--type"), QStringLiteral("text/plain")});
        QTimer::singleShot(2000, proc, [proc] { proc->kill(); });
    } else {
        use(QGuiApplication::clipboard()->text());
    }
}

QString Launcher::recentClipboardText(int n) const
{
    for (const ClipboardHistory::Entry &e : m_clipboard->entries())
        if (!e.text.isEmpty() && n-- == 0)
            return e.text;
    return n == 0 ? QGuiApplication::clipboard()->text() : QString();
}

void Launcher::useSnippet(const QString &name, const QString &body, SnippetUse use, int typed)
{
    auto finish = [this, body, use, typed](const QHash<QString, QString> &values) {
        const Library::Expanded snippet = Library::expandSnippet(body, values, [this](int n) { return recentClipboardText(n); });
        switch (use) {
        case SnippetUse::Paste:
            pasteText(snippet.text, snippet.cursorBack);
            break;
        case SnippetUse::Copy:
            copyText(snippet.text);
            hideLauncher();
            break;
        case SnippetUse::ReplaceTyped:
            if (isOpen()) {
                // Asked for its arguments: back to the app first.
                runAfterHide([this, typed, snippet] { replaceTypedText(typed, snippet.text, snippet.cursorBack); });
            } else {
                replaceTypedText(typed, snippet.text, snippet.cursorBack);
            }
            break;
        }
    };
    const QList<Argument> arguments = Arguments::fromTemplate(body);
    if (arguments.isEmpty()) {
        finish({});
        return;
    }
    Item shown;
    shown.title = name;
    shown.subtitle = body.section(u'\n', 0, 0).left(80);
    shown.icon = QIcon::fromTheme(QStringLiteral("insert-text"));
    if (!isOpen())
        showWithQuery({}); // typed in another app: ask in Lumen
    askArguments(shown, arguments, {}, [arguments, finish](const QStringList &values) { finish(Arguments::byName(arguments, values)); });
}

void Launcher::replaceTypedText(int count, const QString &text, int cursorBack)
{
    if (!m_paster->isAvailable()) {
        copyText(text); // cannot type here: at least have it ready to paste
        return;
    }
    // What was on the clipboard before, to put back once the snippet is in.
    QString previous;
    for (const ClipboardHistory::Entry &e : m_clipboard->entries()) {
        if (!e.text.isEmpty()) {
            previous = e.text;
            break;
        }
    }
    m_paster->backspace(count);
    setClipboardText(text);
    QTimer::singleShot(80, this, [this, cursorBack] {
        m_paster->paste();
        if (cursorBack > 0)
            QTimer::singleShot(80, this, [this, cursorBack] { m_paster->left(cursorBack); });
    });
    if (!previous.isEmpty())
        QTimer::singleShot(700, this, [this, previous] { setClipboardText(previous); });
}

void Launcher::pasteImage(const QString &pngPath)
{
    setClipboardImage(pngPath);
    runAfterHide([this] { m_paster->paste(); });
}

void Launcher::copyUrls(const QList<QUrl> &urls)
{
    if (onWayland() && !QStandardPaths::findExecutable(QStringLiteral("wl-copy")).isEmpty()) {
        QByteArray list;
        for (const QUrl &u : urls)
            list += u.toEncoded() + "\r\n";
        wlCopy(list, QStringLiteral("text/uri-list"));
    } else {
        auto *data = new QMimeData;
        data->setUrls(urls);
        QGuiApplication::clipboard()->setMimeData(data);
    }
    notify(tr("Copied File"));
}

void Launcher::quickLook(const QString &path)
{
    if (m_preview->isVisible() && m_preview->currentFile() == path) {
        m_preview->dismiss();
    } else {
        m_preview->showFile(path);
        m_preview->raise();
    }
}

void Launcher::runAfterHide(std::function<void()> work)
{
    hideLauncher();
    m_closedAt = {}; // something ran: start afresh next time
    // Give the compositor a moment to hand focus back to the previous window.
    QTimer::singleShot(150, this, std::move(work));
}

void Launcher::openSettings(SettingsTab tab, bool addNew)
{
    if (!m_settings)
        m_settings = new SettingsDialog(this);
    m_settings->showTab(tab, addNew);
    hideLauncher();
}

SettingsDialog *Launcher::settingsDialog() const
{
    return m_settings;
}

QList<Item> Launcher::commandItems() const
{
    return m_builtin->allCommands();
}

void Launcher::runCommand(const QString &id, const QString &title)
{
    if (m_library->isDisabled(id))
        return;
    for (const Item &item : m_builtin->allCommands()) {
        if (item.id != id || item.actions.isEmpty())
            continue;
        // A command that opens a view needs the launcher on screen.
        if (item.actions.first().keepOpen && !isOpen())
            showWithQuery({});
        runAction(item, item.actions.first());
        return;
    }
    runFavourite(id, title);
}

// ----------------------------------------------------- favourites, aliases

QList<Action> Launcher::personalActions(const Item &item) const
{
    // Answers, file search shortcuts and lines of command output change with
    // every query; they cannot be kept.
    for (const char *prefix : {"answer:", "lumen:files-for", "cmd-line:", "ext-result:", "clip:", "file:", "fallback:", "run:"})
        if (item.id.isEmpty() || item.id.startsWith(QLatin1String(prefix)))
            return {};
    auto self = const_cast<Launcher *>(this);
    const bool favourite = std::any_of(m_library->favourites().cbegin(), m_library->favourites().cend(),
                                       [&](const Library::Favourite &f) { return f.id == item.id; });
    QList<Action> actions{
        {favourite ? tr("Remove from Favourites") : tr("Add to Favourites"), QStringLiteral("starred-symbolic"),
         QKeySequence(Qt::CTRL | Qt::Key_D), [self, item] { self->toggleFavourite(item); }, true},
        {tr("Set Alias…"), QStringLiteral("tag"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_A),
         [self, item] { self->startAliasInput(item); }, true},
    };
    // Commands that take text can be offered for any search.
    if (m_fallbackIds.contains(item.id)) {
        const bool fallback = m_library->fallbacks().contains(item.id);
        actions << Action{fallback ? tr("Remove from Fallbacks") : tr("Use as Fallback"), QStringLiteral("go-bottom"), {}, [self, item, fallback] {
            QStringList ids = self->m_library->fallbacks();
            if (fallback)
                ids.removeAll(item.id);
            else
                ids << item.id;
            self->m_library->setFallbacks(ids);
            self->notify(fallback ? tr("Removed from Fallbacks") : tr("Offered for every search"));
        }, true};
    }
    // Apps can get a global hotkey.
    if (const KService::Ptr app = serviceFor(item)) {
        actions << Action{tr("Set Hotkey…"), QStringLiteral("input-keyboard"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H), [self, item, app] {
            self->askForKeys(tr("Hotkey"), tr("Press the keys that should bring up %1 (Esc to cancel)").arg(app->name()), item,
                             [self, app](const QKeySequence &keys) {
                                 QString conflict;
                                 if (self->m_hotkeys->set(app, keys, &conflict))
                                     self->notify(tr("%1 opens %2").arg(keys.toString(QKeySequence::NativeText), app->name()));
                                 else
                                     self->notify(tr("%1 is already used by “%2”").arg(keys.toString(QKeySequence::NativeText), conflict));
                             });
        }, true};
        if (!m_hotkeys->keysFor(app->storageId()).isEmpty())
            actions << Action{tr("Remove Hotkey"), QStringLiteral("edit-delete"), {}, [self, app] {
                self->m_hotkeys->remove(app->storageId());
                self->notify(tr("Hotkey removed"));
            }, true};
    } else {
        // Anything else that can be found again runs from its hotkey.
        actions << Action{tr("Set Hotkey…"), QStringLiteral("input-keyboard"), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_H), [self, item] {
            self->askForKeys(tr("Hotkey"), tr("Press the keys that should run %1 (Esc to cancel)").arg(item.title), item,
                             [self, item](const QKeySequence &keys) {
                                 QString conflict;
                                 if (self->m_hotkeys->setCommand(item.id, item.title, keys, &conflict))
                                     self->notify(tr("%1 runs %2").arg(keys.toString(QKeySequence::NativeText), item.title));
                                 else
                                     self->notify(tr("%1 is already used by “%2”").arg(keys.toString(QKeySequence::NativeText), conflict));
                             });
        }, true};
        if (!m_hotkeys->commandKeys(item.id).isEmpty())
            actions << Action{tr("Remove Hotkey"), QStringLiteral("edit-delete"), {}, [self, item] {
                self->m_hotkeys->removeCommand(item.id);
                self->notify(tr("Hotkey removed"));
            }, true};
    }
    return actions;
}

// The desktop entry behind an app result (Lumen's own or KRunner's).
KService::Ptr Launcher::serviceFor(const Item &item) const
{
    if (item.id.startsWith(QLatin1String("app:")))
        return KService::serviceByStorageId(item.id.mid(4));
    if (item.kind.section(QStringLiteral(" · "), 0, 0) != QLatin1String("Applications"))
        return {};
    return AppIndex::byName(item.title); // indexed: this runs for every result while typing
}

void Launcher::openUrl(const QUrl &url)
{
    (new KIO::OpenUrlJob(url))->start();
}

void Launcher::launchApp(const QString &storageId)
{
    if (const KService::Ptr app = KService::serviceByStorageId(storageId))
        (new KIO::ApplicationLauncherJob(app))->start();
}

void Launcher::toggleFavourite(const Item &item)
{
    QList<Library::Favourite> favourites = m_library->favourites();
    const auto it = std::find_if(favourites.begin(), favourites.end(), [&](const Library::Favourite &f) { return f.id == item.id; });
    m_list->pulse(); // the row answers either way
    if (it != favourites.end()) {
        QFile::remove(QDir(m_library->folder() + QStringLiteral("/icons")).filePath(it->iconFile));
        favourites.erase(it);
        m_library->setFavourites(favourites);
        notify(tr("Removed from Favourites"));
        return;
    }
    // Keep the icon as an image: KRunner's icons cannot be looked up later.
    // Stored by name in the library folder, so they sync with it.
    const QString dir = m_library->folder() + QStringLiteral("/icons");
    QDir().mkpath(dir);
    const QString iconFile = QString::fromLatin1(QCryptographicHash::hash(item.id.toUtf8(), QCryptographicHash::Sha1).toHex()) + QStringLiteral(".png");
    item.icon.pixmap(64).save(dir + u'/' + iconFile);
    QString kind = item.kind.section(QStringLiteral(" · "), 0, 0);
    favourites << Library::Favourite{item.id, item.title, item.subtitle, kind, iconFile};
    m_library->setFavourites(favourites);
    notify(tr("Added to Favourites"));
}

QList<Item> Launcher::favouriteItems()
{
    QList<Item> items;
    const QList<Library::Favourite> favourites = m_library->favourites();
    for (int i = 0; i < favourites.size(); ++i) {
        const Library::Favourite f = favourites.at(i);
        Item item;
        item.id = QStringLiteral("favourite:") + f.id;
        item.title = f.title;
        item.subtitle = f.subtitle;
        item.kind = f.kind.isEmpty() ? tr("Favourite") : tr("Favourite · %1").arg(f.kind);
        item.icon = QIcon(QDir(m_library->folder() + QStringLiteral("/icons")).filePath(f.iconFile));
        item.score = 90 - i * 0.01; // the order they were added in
        Item original;
        original.id = f.id;
        item.actions << Action{tr("Open"), {}, {}, [this, f] { runFavourite(f.id, f.title); }, true};
        item.actions << Action{tr("Remove from Favourites"), QStringLiteral("starred-symbolic"), QKeySequence(Qt::CTRL | Qt::Key_D),
                               [this, original] { toggleFavourite(original); }, true};
        items << item;
    }
    return items;
}

void Launcher::runFavourite(const QString &id, const QString &title)
{
    // Search for the favourite's title in the background and run the result
    // with its id as soon as a source returns it (see sourceResults).
    m_pendingRunId = id;
    m_pendingTimeout->start();
    for (Source *s : m_rootSources)
        s->query(title);
}

void Launcher::startAliasInput(const Item &item)
{
    ask(tr("Alias"), tr("Type an alias for “%1”, then press Enter").arg(item.title), item, false, [this, item](const QString &typed) {
        const QString alias = typed.trimmed();
        if (alias.isEmpty())
            return;
        QList<Library::Alias> aliases = m_library->aliases();
        aliases.removeIf([&](const Library::Alias &a) { return a.id == item.id || a.alias.compare(alias, Qt::CaseInsensitive) == 0; });
        aliases << Library::Alias{alias, item.id, item.title};
        m_library->setAliases(aliases);
        notify(tr("Type “%1” for %2").arg(alias, item.title));
        setQuery(alias); // show it working
    });
}

void Launcher::ask(const QString &chip, const QString &placeholder, const Item &shown, bool secret, std::function<void(const QString &)> done)
{
    startPrompt(chip, placeholder, shown, secret, Prompt{std::move(done), {}});
}

void Launcher::askArguments(const Item &shown, const QList<Argument> &arguments, const QStringList &initial,
                            std::function<void(const QStringList &)> done)
{
    if (arguments.isEmpty()) {
        done({});
        return;
    }
    startPrompt(shown.title, {}, shown, false, Prompt{{}, {}, std::move(done)});
    m_search->hide();
    m_args->setArguments(arguments, initial, this);
    m_glyph->setMode(SearchGlyph::Fill);
    updateFooter();
}

bool Launcher::handleArgumentKey(QKeyEvent *event)
{
    const int field = m_args->current();
    auto cancel = [this] {
        endPrompt();
        setQuery(m_savedQuery);
    };
    switch (event->key()) {
    case Qt::Key_Escape:
        cancel();
        return true;
    case Qt::Key_Tab:
        m_args->focusField(field + 1 == m_args->count() ? 0 : field + 1);
        return true;
    case Qt::Key_Backtab:
        m_args->focusField(field == 0 ? m_args->count() - 1 : field - 1);
        return true;
    case Qt::Key_Backspace:
        // In an empty field: back to the one before, or out of the command.
        if (m_args->value(field).isEmpty()) {
            if (field == 0)
                cancel();
            else
                m_args->focusField(field - 1);
            return true;
        }
        return false;
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        if (const int missing = m_args->missing(); missing >= 0) {
            m_args->focusField(missing);
            notify(tr("Fill in “%1”").arg(m_args->label(missing)));
            return true;
        }
        const QStringList values = m_args->values();
        const auto done = m_prompt->onArguments;
        endPrompt();
        const QSignalBlocker block(m_search);
        m_search->setText(m_savedQuery);
        done(values);
        return true;
    }
    default:
        return false;
    }
}

void Launcher::askForKeys(const QString &chip, const QString &placeholder, const Item &shown, std::function<void(const QKeySequence &)> done)
{
    startPrompt(chip, placeholder, shown, false, Prompt{{}, std::move(done)});
}

void Launcher::startPrompt(const QString &chip, const QString &placeholder, const Item &shown, bool secret, const Prompt &prompt)
{
    if (m_actionsShown)
        showActions(false);
    m_prompt = prompt;
    m_savedQuery = m_search->text();
    m_chip->present(chip, true);
    m_glyph->setMode(prompt.onKeys ? SearchGlyph::Listen : SearchGlyph::Ask);
    m_glyph->show();
    syncFilter();
    if (isOpen())
        m_glow.start(0, 1, Motion::Fade, Motion::exit());
    else
        m_glow.jump(1);
    m_search->setPlaceholderText(placeholder);
    m_search->setEchoMode(secret ? QLineEdit::Password : QLineEdit::Normal);
    const QSignalBlocker block(m_search);
    m_search->clear();
    Item item = shown;
    item.actions.clear();
    showItems({item});
    update(); // the outline around the field
}

void Launcher::endPrompt()
{
    m_prompt.reset();
    if (m_args->isVisible()) {
        m_args->clear();
        m_search->show();
        m_search->setFocus();
    }
    m_search->setEchoMode(QLineEdit::Normal);
    const QSignalBlocker block(m_search);
    m_search->clear(); // never leave a typed password in the field
    m_chip->hide();
    syncGlyph();
    syncFilter();
    m_glow.jump(0);
    m_search->setPlaceholderText(m_view ? m_view->viewPlaceholder() : rootPlaceholder());
    update();
}

NotesWindow *Launcher::notes()
{
    if (!m_notes)
        m_notes = new NotesWindow; // its own window: a Wayland overlay cannot parent one
    return m_notes;
}

void Launcher::openNotes()
{
    notes()->showAndFocus();
    hideLauncher();
}
