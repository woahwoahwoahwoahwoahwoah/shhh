#pragma once
#include <QScrollArea>
#include <QBoxLayout>
#include <QHash>
#include <QFrame>
#include <QLabel>
#include <QVector>

class Tween;
class QGridLayout;
class ChipFlow;
class SectionLabel;

bool deepBoxes(const QWidget* w);
QColor headFill(const QWidget* w);
void headStrip(QPainter& p, const QWidget* on, const QRectF& r, double corner = 0);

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

class Card : public QFrame {
    Q_OBJECT
public:
    explicit Card(QMargins padding = QMargins(20, 20, 20, 20), bool interactive = false, int spacing = 12, QWidget* parent = nullptr);
    QVBoxLayout* body() const { return m_body; }
    double hover() const { return m_hover; }
    QHBoxLayout* addHead(const QString& title, int inset = 0);
    SectionLabel* headLabel() const { return m_headLabel; }
    int headBottom() const { return m_head ? kHead + 1 : 0; }
    static constexpr int kHead = 36;
    void setClear() { m_clear = true; update(); }
signals:
    void clicked();
    void hoverChanged(double value);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;
    virtual void paintDecoration(QPainter&, const QRectF&) {}
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
private:
    QVBoxLayout* m_body;
    QWidget* m_head = nullptr;
    QHBoxLayout* m_headExtras = nullptr;
    SectionLabel* m_headLabel = nullptr;
    bool m_interactive;
    bool m_pressed = false, m_clear = false;
    double m_hover = 0.0;
    Tween* m_tween = nullptr;
};

class ElidedLabel : public QLabel {
    Q_OBJECT
public:
    explicit ElidedLabel(QWidget* parent = nullptr);
    void setFullText(const QString& text) { setText(text); setToolTip(text); update(); }
    void setElideMode(Qt::TextElideMode mode) { m_mode = mode; update(); }
    bool elided() const;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    Qt::TextElideMode m_mode = Qt::ElideMiddle;
};

class SectionLabel : public QLabel {
    Q_OBJECT
public:
    enum Level { Page, Strip, Caption };
    explicit SectionLabel(const QString& text, Level level = Page, QWidget* parent = nullptr);
};

class Tag : public QWidget {
    Q_OBJECT
public:
    enum Tone { Neutral, Success, Warning, Danger, Info, Accent };
    Tag(const QString& text, Tone tone = Neutral, bool dot = false, QWidget* parent = nullptr);
    void setText(const QString& text);
    QString text() const { return m_text; }
    void setTone(Tone t) { m_tone = t; update(); }
    Tone tone() const { return m_tone; }
    void setBare(bool on) { m_bare = on; setText(m_text); }
    void setDotColor(const QColor& c) { m_dotColor = c; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_text;
    Tone m_tone;
    bool m_dot, m_bare = false;
    QColor m_dotColor;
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
    void add(QWidget* w);
    ElidedLabel* useName();
    void showSide(bool on);
    QSize minimumSizeHint() const override;
protected:
    void resizeEvent(QResizeEvent* e) override;
    bool event(QEvent* e) override;
private:
    void place();
    QBoxLayout* m_row;
    ChipFlow* m_side;
    QVBoxLayout* m_text;
    QWidget* m_crumbs;
    QLabel *m_heading, *m_subtitle;
    bool m_named = false;
};

class ResponsiveGrid : public QWidget {
    Q_OBJECT
public:
    ResponsiveGrid(int minColumn = 240, int maxColumns = 3, int spacing = 16, QWidget* parent = nullptr);
    void add(QWidget* w);
    void clear();
    void setItemAlignment(Qt::Alignment a) { m_align = a; relayout(true); }
    void setGap(int across, int down);
    QSize minimumSizeHint() const override;
protected:
    void resizeEvent(QResizeEvent*) override;
private:
    int columnMin() const;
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
    void setBreakpoint(int px) { m_bp = px; updateDirection(); }
    int breakpoint() const { return m_bp; }
    void setItemStretch(QWidget* w, int stretch);
    void addSide(QWidget* w, int stretch = 0, Qt::Alignment wide = Qt::AlignVCenter, int indent = 0);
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
    QHash<QLayoutItem*, int> m_sideStretch;
    struct Side { QWidget* w; Qt::Alignment wide; int indent; };
    QVector<Side> m_sides;
    void placeSides();
};

class PanelHeader;
class Panel : public QFrame {
    Q_OBJECT
public:
    Panel(const QString& icon, const QString& title, const QString& subtitle = {}, QWidget* parent = nullptr);
    QVBoxLayout* body() const { return m_body; }
    void addHeaderWidget(QWidget* w);
    void setDense(bool on);
    void setAiry();
    void setBare(bool lined);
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
    bool m_dense = false, m_bare = false, m_lined = false;
};

struct Help {
    QString what;
    QString lower;
    QString higher;
    QString example;
    QString tooltip(const QString& title) const;
};

class SteadyScroll : public QScrollArea {
public:
    explicit SteadyScroll(QWidget* parent = nullptr);
protected:
    bool eventFilter(QObject* o, QEvent* e) override;
    bool event(QEvent* e) override;
private:
    int m_depth = 0;
    bool m_held = false;
};

class OverlayScrollBar : public QWidget {
    Q_OBJECT
public:
    explicit OverlayScrollBar(QScrollArea* area, QWidget* host = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
private:
    void place();
    QRectF thumb() const;
    QScrollArea* m_area;
    Tween* m_tween;
    double m_wide = 0.0;
    double m_grab = -1.0;
};

void layOutNow(QWidget* page, const QList<QLayout*>& changed);

bool placeBeside(QBoxLayout* row, QWidget* control, int width, int text, int gap);
QSize narrowestRow(const QBoxLayout* row, const QWidget* control, int title);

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

class ControlRow : public QWidget {
    Q_OBJECT
public:
    ControlRow(const QString& title, const QString& description, QWidget* control, const Help& help = {}, QWidget* parent = nullptr);
    QSize minimumSizeHint() const override;
    bool stacked() const;
    virtual void setBlocked(const QString& reason);
    QWidget* control() const { return m_control; }
protected:
    ControlRow(QWidget* control, QWidget* parent) : QWidget(parent), m_control(control) {}
    void resizeEvent(QResizeEvent* e) override;
private:
    void place();
    QWidget* m_control;
    QLabel* m_description = nullptr;
    QLabel* m_name = nullptr;
    QBoxLayout* m_row = nullptr;
};

class BriefRow : public ControlRow {
    Q_OBJECT
public:
    BriefRow(const QString& title, const QString& description, QWidget* control, const QString& tip = {}, bool under = false, QWidget* parent = nullptr);
    QSize minimumSizeHint() const override;
    void setBlocked(const QString& reason) override;
    void setDescription(const QString& text);
    QLabel* titleLabel() const { return m_title; }
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;
private:
    int narrow() const;
    QLabel* m_title;
    QLabel* m_text;
    QWidget* m_words = nullptr;
    QBoxLayout* m_line = nullptr;
    bool m_slides = false;
};

class RowBox : public Card {
    Q_OBJECT
public:
    explicit RowBox(const QString& title, QWidget* parent = nullptr);
    BriefRow* add(const QString& title, const QString& description, QWidget* control, const QString& tip = {}, bool under = false);
};

class EmptyState : public QWidget {
    Q_OBJECT
public:
    EmptyState(const QString& icon, const QString& title, const QString& description,
               const QList<QWidget*>& actions = {}, QWidget* parent = nullptr);
};

class FieldGroup : public QFrame {
    Q_OBJECT
public:
    explicit FieldGroup(const QString& title, const QString& icon = {}, const QString& subtitle = {}, QWidget* parent = nullptr);
    static constexpr int kSide = 16;
    void addHeaderWidget(QWidget* w);
    void adoptHead(QWidget* w);
    int rowsTop() const;
    BriefRow* addRow(const QString& title, const QString& description, QWidget* control, const QString& tip = {}, bool under = false);
    void addPlain(QWidget* w);
    QLabel* addNote(const QString& text = {});
    void setSubtitle(const QString& text);
    void setPlain(bool first);
    bool plain() const { return m_plain; }
    QLabel* titleLabel() const { return m_title; }
    QLabel* subtitleLabel() const { return m_subtitle; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QWidget* m_strip;
    QHBoxLayout* m_head;
    QVBoxLayout* m_body;
    QLabel* m_title;
    QLabel* m_subtitle;
    bool m_plain = false, m_lined = false;
};
