#include "settingswidgets.h"

#include <chrome.h>

#include <QButtonGroup>
#include <QDir>
#include <QEvent>
#include <QFocusEvent>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>

namespace SettingsUi
{

QLabel *note(const QString &text)
{
    auto *label = new MutedLabel(text);
    label->setWordWrap(true);
    label->setFont(Chrome::scaledFont(label->font(), 0.92));
    label->setContentsMargins(0, 0, 0, 2);
    return label;
}

QLabel *heading(const QString &text, bool first)
{
    auto *label = new QLabel(text);
    label->setFont(Chrome::scaledFont(label->font(), 1.0, QFont::DemiBold));
    label->setContentsMargins(0, first ? 0 : SectionGap, 0, 2);
    return label;
}

QScrollArea *scrolling(QWidget *page)
{
    auto *area = new QScrollArea;
    area->setWidget(page);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->viewport()->setAutoFillBackground(false);
    page->setAutoFillBackground(false);
    return area;
}

QFormLayout *form(QWidget *page)
{
    auto *layout = new QFormLayout(page);
    layout->setContentsMargins(PageMargin, PageMargin - 4, PageMargin, PageMargin);
    layout->setHorizontalSpacing(16);
    layout->setVerticalSpacing(6);
    layout->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // Fields take the full width whatever the platform theme prefers, so
    // wrapped notes get their height instead of being clipped.
    layout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    layout->setRowWrapPolicy(QFormLayout::DontWrapRows);
    return layout;
}

QColor hairline(const QPalette &palette)
{
    return Chrome::withAlpha(palette.color(QPalette::WindowText), Chrome::isDark(palette) ? 34 : 30);
}

QColor rowTint(const QPalette &palette)
{
    return Chrome::withAlpha(palette.color(QPalette::WindowText), Chrome::isDark(palette) ? 12 : 9);
}

QColor tile(const QPalette &palette, bool hovered)
{
    const bool dark = Chrome::isDark(palette);
    return Chrome::withAlpha(palette.color(QPalette::WindowText), hovered ? (dark ? 16 : 12) : (dark ? 32 : 22));
}

QColor faintText(const QPalette &palette)
{
    return Chrome::mix(palette.color(QPalette::WindowText), palette.color(QPalette::Window), 0.58);
}

void drawCheck(QPainter &p, const QRectF &box, Qt::CheckState state, const QPalette &palette)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = box.adjusted(0.5, 0.5, -0.5, -0.5);
    if (state == Qt::Unchecked) {
        p.setPen(QPen(Chrome::mix(palette.color(QPalette::WindowText), palette.color(QPalette::Window), 0.55), 1.2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 4, 4);
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(palette.color(QPalette::Highlight));
        p.drawRoundedRect(r, 4, 4);
        p.setPen(QPen(palette.color(QPalette::HighlightedText), 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal w = r.width();
        const qreal h = r.height();
        if (state == Qt::Checked) {
            QPainterPath tick;
            tick.moveTo(r.left() + w * 0.25, r.top() + h * 0.52);
            tick.lineTo(r.left() + w * 0.43, r.top() + h * 0.70);
            tick.lineTo(r.left() + w * 0.76, r.top() + h * 0.32);
            p.setBrush(Qt::NoBrush);
            p.drawPath(tick);
        } else {
            p.drawLine(QPointF(r.left() + w * 0.28, r.center().y()), QPointF(r.right() - w * 0.28, r.center().y()));
        }
    }
    p.restore();
}

} // namespace SettingsUi

// ------------------------------------------------------------- MutedLabel

MutedLabel::MutedLabel(const QString &text, QWidget *parent)
    : QLabel(text, parent)
{
    tint();
}

void MutedLabel::changeEvent(QEvent *event)
{
    QLabel::changeEvent(event);
    if (event->type() == QEvent::PaletteChange)
        tint();
}

// The label's own palette is the application's with the text muted. Setting
// it announces a palette change in turn, which must not tint again.
void MutedLabel::tint()
{
    if (m_tinting)
        return;
    m_tinting = true;
    QPalette pal = QGuiApplication::palette();
    pal.setColor(QPalette::WindowText, Chrome::mutedText(pal));
    setPalette(pal);
    m_tinting = false;
}

// -------------------------------------------------------------- PathLabel

void PathLabel::setPath(const QString &path)
{
    m_path = path;
    if (m_path.startsWith(QDir::homePath()))
        m_path.replace(0, QDir::homePath().size(), QStringLiteral("~"));
    setToolTip(path);
    update();
}

QSize PathLabel::minimumSizeHint() const
{
    return QSize(80, QLabel::minimumSizeHint().height());
}

void PathLabel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(palette().color(QPalette::WindowText));
    p.drawText(contentsRect(), Qt::AlignVCenter | Qt::AlignLeft, fontMetrics().elidedText(m_path, Qt::ElideMiddle, contentsRect().width()));
}

// --------------------------------------------------------------- Hairline

Hairline::Hairline(Qt::Orientation orientation, QWidget *parent)
    : QWidget(parent)
{
    if (orientation == Qt::Horizontal)
        setFixedHeight(1);
    else
        setFixedWidth(1);
}

void Hairline::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), SettingsUi::hairline(palette()));
}

// ------------------------------------------------------------- RingButton

RingButton::RingButton(QWidget *parent)
    : QAbstractButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setAttribute(Qt::WA_Hover); // repaints when the pointer comes and goes
}

void RingButton::drawFocusRing(QPainter &p, const QRectF &rect, qreal radius) const
{
    if (!showsFocus())
        return;
    p.setPen(QPen(Chrome::withAlpha(palette().color(QPalette::Highlight), 190), 1.4));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
}

void RingButton::focusInEvent(QFocusEvent *event)
{
    m_keyboardFocus = event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason || event->reason() == Qt::ShortcutFocusReason;
    QAbstractButton::focusInEvent(event);
}

void RingButton::focusOutEvent(QFocusEvent *event)
{
    m_keyboardFocus = false;
    QAbstractButton::focusOutEvent(event);
}

// --------------------------------------------------------------- TabStrip

namespace
{
constexpr int TabHeight = 54;
constexpr int TabIcon = 22;
constexpr int TabRadius = 8;
constexpr int ChipPad = 11;

// One tab: the icon over the label, on a tile when it is the current one.
class TabButton : public RingButton
{
public:
    TabButton(const QIcon &icon, const QString &text, QWidget *parent)
        : RingButton(parent)
    {
        setIcon(icon);
        setText(text);
        setCheckable(true);
        // Not in the Tab chain: when a page hides the field that had the
        // focus, Qt hands it to the next widget, and the first tab would
        // wear a ring beside the chosen one. Ctrl+Tab changes pages instead.
        setFocusPolicy(Qt::NoFocus);
        setFont(Chrome::scaledFont(font(), 0.9, QFont::Medium));
    }

    QSize sizeHint() const override { return QSize(qMax(66, fontMetrics().horizontalAdvance(text()) + 24), TabHeight); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPalette pal = palette();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (isChecked() || underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(SettingsUi::tile(pal, !isChecked()));
            p.drawRoundedRect(r, TabRadius, TabRadius);
        }
        const QRect iconRect((width() - TabIcon) / 2, 7, TabIcon, TabIcon);
        p.setOpacity(isChecked() ? 1.0 : 0.78);
        icon().paint(&p, iconRect, Qt::AlignCenter, QIcon::Normal);
        p.setOpacity(1.0);
        p.setPen(isChecked() ? pal.color(QPalette::WindowText) : Chrome::mix(pal.color(QPalette::WindowText), pal.color(QPalette::Window), 0.28));
        p.drawText(QRect(0, iconRect.bottom() + 3, width(), height() - iconRect.bottom() - 6), Qt::AlignHCenter | Qt::AlignVCenter, text());
    }
};

// One filter chip.
class ChipButton : public RingButton
{
public:
    ChipButton(const QString &text, QWidget *parent)
        : RingButton(parent)
    {
        setText(text);
        setCheckable(true);
        setFont(Chrome::scaledFont(font(), 0.94, QFont::Medium));
    }

    QSize sizeHint() const override { return QSize(fontMetrics().horizontalAdvance(text()) + 2 * ChipPad, fontMetrics().height() + 8); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPalette pal = palette();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (isChecked() || underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(SettingsUi::tile(pal, !isChecked()));
            p.drawRoundedRect(r, r.height() / 2, r.height() / 2);
        }
        drawFocusRing(p, r, r.height() / 2);
        p.setPen(isChecked() ? pal.color(QPalette::WindowText) : Chrome::mix(pal.color(QPalette::WindowText), pal.color(QPalette::Window), 0.25));
        p.drawText(rect(), Qt::AlignCenter, text());
    }
};
} // namespace

TabStrip::TabStrip(QWidget *parent)
    : QWidget(parent)
    , m_group(new QButtonGroup(this))
    , m_row(new QHBoxLayout(this))
{
    m_group->setExclusive(true);
    m_row->setContentsMargins(12, 8, 12, 8);
    m_row->setSpacing(6);
    m_row->addStretch();
    m_row->addStretch();
    connect(m_group, &QButtonGroup::idToggled, this, [this](int id, bool on) {
        if (on)
            Q_EMIT currentChanged(id);
    });
}

int TabStrip::addTab(const QIcon &icon, const QString &text)
{
    const int index = count();
    auto *tab = new TabButton(icon, text, this);
    tab->setObjectName(QStringLiteral("tab-%1").arg(index));
    m_group->addButton(tab, index);
    m_row->insertWidget(m_row->count() - 1, tab); // before the closing stretch
    if (index == 0)
        tab->setChecked(true);
    return index;
}

int TabStrip::count() const
{
    return m_group->buttons().size();
}

int TabStrip::currentIndex() const
{
    return m_group->checkedId();
}

void TabStrip::setCurrentIndex(int index)
{
    if (QAbstractButton *tab = m_group->button(index))
        tab->setChecked(true);
}

QAbstractButton *TabStrip::button(int index) const
{
    return m_group->button(index);
}

// The strip is a shade apart from the pages, with a hairline under it.
void TabStrip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(), Chrome::withAlpha(palette().color(QPalette::WindowText), Chrome::isDark(palette()) ? 8 : 6));
    p.fillRect(QRect(0, height() - 1, width(), 1), SettingsUi::hairline(palette()));
}

// ---------------------------------------------------------------- ChipBar

ChipBar::ChipBar(QWidget *parent)
    : QWidget(parent)
    , m_group(new QButtonGroup(this))
    , m_row(new QHBoxLayout(this))
{
    m_group->setExclusive(true);
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->setSpacing(2);
    connect(m_group, &QButtonGroup::idToggled, this, [this](int id, bool on) {
        if (on)
            Q_EMIT currentChanged(id);
    });
}

int ChipBar::addChip(const QString &text)
{
    const int index = count();
    auto *chip = new ChipButton(text, this);
    chip->setObjectName(QStringLiteral("chip-%1").arg(index));
    m_group->addButton(chip, index);
    m_row->addWidget(chip);
    if (index == 0)
        chip->setChecked(true);
    return index;
}

int ChipBar::count() const
{
    return m_group->buttons().size();
}

int ChipBar::currentIndex() const
{
    return m_group->checkedId();
}

void ChipBar::setCurrentIndex(int index)
{
    if (QAbstractButton *chip = m_group->button(index))
        chip->setChecked(true);
}

QAbstractButton *ChipBar::button(int index) const
{
    return m_group->button(index);
}

// ------------------------------------------------------------- PlusButton

PlusButton::PlusButton(QWidget *parent)
    : RingButton(parent)
{
}

QSize PlusButton::sizeHint() const
{
    return QSize(34, fontMetrics().height() + 8);
}

void PlusButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QColor fill = SettingsUi::tile(pal);
    if (isDown() || underMouse())
        fill.setAlpha(fill.alpha() + (isDown() ? 30 : 14));
    p.setPen(Qt::NoPen);
    p.setBrush(fill);
    p.drawRoundedRect(r, 6, 6);
    drawFocusRing(p, r, 6);
    const QPointF c = r.center();
    const qreal arm = 4.5;
    p.setPen(QPen(pal.color(QPalette::WindowText), 1.6, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(c + QPointF(-arm, 0), c + QPointF(arm, 0));
    p.drawLine(c + QPointF(0, -arm), c + QPointF(0, arm));
}
