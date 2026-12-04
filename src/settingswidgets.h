#pragma once

#include <QAbstractButton>
#include <QLabel>
#include <QList>
#include <QWidget>

class QButtonGroup;
class QFormLayout;
class QPainter;
class QScrollArea;

// The small parts the settings window is built from: the toolbar of tabs,
// the filter chips, and the labels and layouts its pages share. Everything
// is painted from the palette, so it follows Lumen's themes as they change.
namespace SettingsUi
{
constexpr int PageMargin = 20; // page edge to its controls
constexpr int SectionGap = 10; // above a section heading

// Explanatory text under a setting: smaller, in the muted text colour.
QLabel *note(const QString &text);
// A section heading spanning the form, with air above it.
QLabel *heading(const QString &text, bool first = false);
// A page that scrolls when the window is shorter than its sections: the
// area is frameless and transparent, so it is not seen as a widget.
QScrollArea *scrolling(QWidget *page);
// A form with the window's spacing: labels right-aligned beside their
// controls, rows breathing a little more than the style's default.
QFormLayout *form(QWidget *page);

// The line between two areas, the faint band of every other table row, and
// the tile behind what is chosen (a tab, a chip).
QColor hairline(const QPalette &palette);
QColor rowTint(const QPalette &palette);
QColor tile(const QPalette &palette, bool hovered = false);
// Text fainter than the muted one, for what is not set ("Add Alias").
QColor faintText(const QPalette &palette);

// A check box as the table draws it: a rounded box filled with the accent
// when checked (a tick) or partly checked (a dash), an outline otherwise.
void drawCheck(QPainter &p, const QRectF &box, Qt::CheckState state, const QPalette &palette);
} // namespace SettingsUi

// A label in the muted text colour that stays muted when the theme changes.
class MutedLabel : public QLabel
{
    Q_OBJECT
public:
    explicit MutedLabel(const QString &text = {}, QWidget *parent = nullptr);

protected:
    void changeEvent(QEvent *event) override;

private:
    void tint();
    bool m_tinting = false;
};

// A label that elides a long path in the middle instead of widening the
// window, with the home folder shortened to "~".
class PathLabel : public QLabel
{
    Q_OBJECT
public:
    using QLabel::QLabel;

    void setPath(const QString &path);
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_path;
};

// A one-pixel line between two areas.
class Hairline : public QWidget
{
    Q_OBJECT
public:
    explicit Hairline(Qt::Orientation orientation, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
};

// A button that is painted by hand and shows a focus ring only when the
// focus came from the keyboard (Tab), not when it was clicked or when its
// window opened with it first in line.
class RingButton : public QAbstractButton
{
    Q_OBJECT
public:
    explicit RingButton(QWidget *parent = nullptr);

protected:
    bool showsFocus() const { return m_keyboardFocus && hasFocus(); }
    // The ring, around a shape of this radius.
    void drawFocusRing(QPainter &p, const QRectF &rect, qreal radius) const;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    bool m_keyboardFocus = false;
};

// The tabs along the top of the settings window, centred: each an icon
// over its label, the current one on a rounded tile. They take no keyboard
// focus; the window changes pages with Ctrl+Tab.
class TabStrip : public QWidget
{
    Q_OBJECT
public:
    explicit TabStrip(QWidget *parent = nullptr);

    // Returns the tab's index; its button is named "tab-<index>".
    int addTab(const QIcon &icon, const QString &text);
    int count() const;
    int currentIndex() const;
    void setCurrentIndex(int index);
    QAbstractButton *button(int index) const;

Q_SIGNALS:
    void currentChanged(int index);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QButtonGroup *m_group;
    class QHBoxLayout *m_row;
};

// A row of pill chips of which one is chosen ("All", "Commands", "Apps"…):
// the chosen one is filled, the others are plain text until hovered.
class ChipBar : public QWidget
{
    Q_OBJECT
public:
    explicit ChipBar(QWidget *parent = nullptr);

    // Returns the chip's index; its button is named "chip-<index>".
    int addChip(const QString &text);
    int count() const;
    int currentIndex() const;
    void setCurrentIndex(int index);
    QAbstractButton *button(int index) const;

Q_SIGNALS:
    void currentChanged(int index);

private:
    QButtonGroup *m_group;
    class QHBoxLayout *m_row;
};

// The small "+" button beside the chips: a rounded tile with a plus drawn
// by hand, so it looks the same in every icon theme.
class PlusButton : public RingButton
{
    Q_OBJECT
public:
    explicit PlusButton(QWidget *parent = nullptr);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};
