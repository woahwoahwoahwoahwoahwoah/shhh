#pragma once
#include <QScrollArea>
#include <QBoxLayout>
#include <QHash>
#include <QFrame>
#include <QLabel>
#include <QVector>

class Tween;
class QGridLayout;

// Paints a themed icon; follows theme changes because it paints on demand.
class IconView : public QWidget {
    Q_OBJECT
public:
    IconView(const QString& icon, int size = 16, const char* tone = "3", QWidget* parent = nullptr);
    void setIcon(const QString& icon) { m_icon = icon; update(); }
    void setTone(const char* tone) { m_tone = tone; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_icon;
    int m_size;
    const char* m_tone;
};

// Surface with a hairline border and a faint top-edge highlight.
class Card : public QFrame {
    Q_OBJECT
public:
    explicit Card(QMargins padding = QMargins(20, 20, 20, 20), bool interactive = false, int spacing = 12, QWidget* parent = nullptr);
    QVBoxLayout* body() const { return m_body; }
    double hover() const { return m_hover; }
signals:
    void clicked();
    void hoverChanged(double value);
protected:
    void paintEvent(QPaintEvent*) override;
    virtual void paintDecoration(QPainter&, const QRectF&) {}
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
private:
    QVBoxLayout* m_body;
    bool m_interactive;
    bool m_pressed = false;
    double m_hover = 0.0;
    Tween* m_tween = nullptr;
};

// Single-line label that elides in the middle (for paths); full text in the tooltip.
class ElidedLabel : public QLabel {
    Q_OBJECT
public:
    explicit ElidedLabel(QWidget* parent = nullptr);
    void setFullText(const QString& text) { setText(text); setToolTip(text); update(); }
    void setElideMode(Qt::TextElideMode mode) { m_mode = mode; update(); }
    bool elided() const;   // the text doesn't fit: "…" shows
protected:
    void paintEvent(QPaintEvent*) override;
private:
    Qt::TextElideMode m_mode = Qt::ElideMiddle;
};

class SectionLabel : public QLabel {
    Q_OBJECT
public:
    explicit SectionLabel(const QString& text, QWidget* parent = nullptr);
};

class Tag : public QWidget {
    Q_OBJECT
public:
    enum Tone { Neutral, Success, Warning, Danger, Info, Accent };
    Tag(const QString& text, Tone tone = Neutral, bool dot = false, QWidget* parent = nullptr);
    void setText(const QString& text);
    void setTone(Tone t) { m_tone = t; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_text;
    Tone m_tone;
    bool m_dot;
};

class Kbd : public QWidget {
    Q_OBJECT
public:
    explicit Kbd(const QString& keys, QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QStringList m_keys;
    QVector<int> m_widths;
};

class Divider : public QWidget {
    Q_OBJECT
public:
    explicit Divider(bool vertical = false, int inset = 0, QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    bool m_vertical;
    int m_inset;
};

class IconTile : public QWidget {
    Q_OBJECT
public:
    IconTile(const QString& icon, int size = 32, int iconSize = 16, QWidget* parent = nullptr);
    void setEmphasis(double v) { m_emphasis = v; update(); }
    void setIcon(const QString& icon) { m_icon = icon; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_icon;
    int m_iconSize;
    double m_emphasis = 0.0;
};

class PageHeader : public QWidget {
    Q_OBJECT
public:
    PageHeader(const QString& crumb, const QString& title, const QString& subtitle, QWidget* parent = nullptr);
    void add(QWidget* w) { m_controls->addWidget(w); }
    QLabel* subtitle() const { return m_subtitle; }
    QSize minimumSizeHint() const override;
protected:
    void resizeEvent(QResizeEvent* e) override;
    bool event(QEvent* e) override;
private:
    void place();                                // the controls beside the text, or below it where there isn't room
    QBoxLayout* m_row;
    QWidget* m_side;
    QHBoxLayout* m_controls;
    QLabel *m_heading, *m_subtitle;
};

class ResponsiveGrid : public QWidget {
    Q_OBJECT
public:
    ResponsiveGrid(int minColumn = 240, int maxColumns = 3, int spacing = 16, QWidget* parent = nullptr);
    void add(QWidget* w);
    void clear();
    // How items sit in their cells (none: each fills its cell, the default; AlignTop: each keeps its
    // own height at the top of a taller row).
    void setItemAlignment(Qt::Alignment a) { m_align = a; relayout(true); }
    // One column is enough to fit: the grid can get as narrow as its widest item, and goes to
    // fewer columns rather than squeezing items below their own minimum width.
    QSize minimumSizeHint() const override;
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    int columnMin() const;   // the narrowest a column can be: the minimum, or the widest item's own
    void relayout(bool force = false);
    int m_min, m_max, m_cols = 0;
    Qt::Alignment m_align;
    QVector<QWidget*> m_items;
    QGridLayout* m_grid;
};

class ResponsiveRow : public QWidget {
    Q_OBJECT
public:
    explicit ResponsiveRow(int breakpoint = 800, int spacing = 16, QWidget* parent = nullptr);
    QBoxLayout* box() const { return m_box; }
    void setForceVertical(bool on) { m_forceVertical = on; updateDirection(); }
    // Side by side from this width up (stacked below it).
    void setBreakpoint(int px) { m_bp = px; updateDirection(); }
    int breakpoint() const { return m_bp; }
    // An item's share of the width side by side (kept for then while stacked).
    void setItemStretch(QWidget* w, int stretch);
    bool horizontal() const { return m_box->direction() == QBoxLayout::LeftToRight; }
    QSize minimumSizeHint() const override;
signals:
    void directionChanged(bool horizontal);
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    void updateDirection();
    int m_bp;
    bool m_forceVertical = false;
    QBoxLayout* m_box;
    // Stretch factors share out the width side by side. Stacked they'd share out the height
    // too — a column taller than it is and the one under it squeezed — so while stacked every
    // item keeps its own height, and its factor comes back when the row is side by side again.
    QHash<QLayoutItem*, int> m_sideStretch;
};

// A titled card that folds away: a header (icon, title, a line about it, optional tags and
// buttons) over its contents, which open and close smoothly. Click the header (or press
// Space/Enter on it) to fold or unfold.
class PanelHeader;
class Panel : public QFrame {
    Q_OBJECT
public:
    Panel(const QString& icon, const QString& title, const QString& subtitle = {}, QWidget* parent = nullptr);
    QVBoxLayout* body() const { return m_body; }
    void addHeaderWidget(QWidget* w);            // a tag or a button, before the fold arrow
    void setCollapsible(bool on);
    bool expanded() const { return m_expanded; }
    void setExpanded(bool on, bool animate = true);
    QString title() const { return m_title; }
signals:
    void toggled(bool expanded);
protected:
    void paintEvent(QPaintEvent*) override;
private:
    PanelHeader* m_header;
    QWidget* m_content;
    QVBoxLayout* m_body;
    Tween* m_tween;
    QString m_title;
    bool m_expanded = true;
    bool m_collapsible = true;
};

// What a setting does, said plainly: shown as the tooltip of the ⓘ beside its name.
struct Help {
    QString what;      // what it changes
    QString lower;     // what a lower value (or off) does
    QString higher;    // what a higher value (or on) does
    QString example;   // optional
    QString tooltip(const QString& title) const;
};

// A scroll area for content that lays itself out by its width (rows that stack, text that wraps).
// Its scroll bar coming and going changes that width: where the content is only just as high as the
// view, each would undo the other without end. After a few turns the bar simply stays.
class SteadyScroll : public QScrollArea {
public:
    using QScrollArea::QScrollArea;
protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    bool event(QEvent* e) override;
private:
    int m_depth = 0;
    bool m_held = false;
};

// After the contents of these layouts (inside `page`) were exchanged: shows what's new and puts
// everything in its place now, in one go. By itself Qt shows new widgets one by one over several rounds
// of events, painting in between: squeezed, then taller, then right — and the page back at its top.
void layOutNow(QWidget* page, const QList<QLayout*>& changed);

// A row of words and a control: side by side, or the control under the words where `width` is too
// small for both (the words keep at least `text`). True when that changed.
bool placeBeside(QBoxLayout* row, QWidget* control, int width, int text, int gap);
// How narrow such a row can get.
QSize narrowestRow(const QBoxLayout* row, const QWidget* control, int title);

// Controls at both ends of a row, the right ones under the left ones where there isn't the width.
class EndsRow : public QWidget {
    Q_OBJECT
public:
    explicit EndsRow(int spacing = 8, QWidget* parent = nullptr);
    QHBoxLayout* left() const { return m_left; }
    QHBoxLayout* right() const { return m_right; }
    QSize minimumSizeHint() const override;
protected:
    void resizeEvent(QResizeEvent* e) override;
    bool event(QEvent* e) override;
private:
    void place();
    QBoxLayout* m_row;
    QWidget* m_rightSide;
    QHBoxLayout *m_left, *m_right;
    int m_spacing;
};

// A setting inside a panel: its name (with ⓘ when there's more to say), a short line under
// it, and the control on the right — or under them, where the row is too narrow for both.
// Disabled with a reason when it can't be changed here.
class ControlRow : public QWidget {
    Q_OBJECT
public:
    ControlRow(const QString& title, const QString& description, QWidget* control, const Help& help = {}, QWidget* parent = nullptr);
    QSize minimumSizeHint() const override;
    bool stacked() const;
    void setBlocked(const QString& reason);       // disables the control, says why
    QWidget* control() const { return m_control; }
protected:
    void resizeEvent(QResizeEvent* e) override;
private:
    void place();
    QWidget* m_control;
    QLabel* m_description;
    QLabel* m_name;
    QBoxLayout* m_row;
};

class EmptyState : public QWidget {
    Q_OBJECT
public:
    EmptyState(const QString& icon, const QString& title, const QString& description,
               const QList<QWidget*>& actions = {}, QWidget* parent = nullptr);
};
