#pragma once
#include <QKeySequence>
#include <QAbstractButton>
#include <QFont>
#include <QLabel>
#include <QStringList>
#include <QVariantAnimation>
#include <climits>
#include <QVector>
#include <functional>

class QPainter;
class QSpinBox;

// Animates a double from its current value to a target, honouring reduced motion.
class Tween : public QObject {
    Q_OBJECT
public:
    Tween(QObject* parent, std::function<void(double)> setter, int duration = 160);
    void to(double from, double target, int duration = -1);
    bool isRunning() const { return m_anim.state() == QAbstractAnimation::Running; }
signals:
    void finished();
private:
    QVariantAnimation m_anim;
    std::function<void(double)> m_setter;
    int m_duration;
};

// Base for custom-painted buttons: animated hover value and a focus ring.
class Interactive : public QAbstractButton {
    Q_OBJECT
public:
    explicit Interactive(QWidget* parent = nullptr);
protected:
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void begin(QPainter& p) const;
    void drawFocus(QPainter& p, const QRectF& r, double radius) const;
    double m_hover = 0.0;
    Tween* m_hoverTween;
};

class Button : public Interactive {
    Q_OBJECT
public:
    enum Variant { Primary, Secondary, Ghost, Danger };
    Button(const QString& text, const QString& icon = {}, Variant v = Secondary, bool small = false, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
    void setIconName(const QString& icon) { m_icon = icon; updateGeometry(); update(); }
    // A check box inside the button (checkable): ticked and lit in the accent color when on,
    // an empty box when off — for an option that stays on, like Hold to play.
    void setCheckStyle(bool on);
    bool checkStyle() const { return m_checkStyle; }
protected:
    void paintEvent(QPaintEvent*) override;
    QString m_icon;
    Variant m_variant;
    int m_height;
    QFont m_font;
    bool m_checkStyle = false;
};

class IconButton : public Interactive {
    Q_OBJECT
public:
    IconButton(const QString& icon, const QString& tooltip, int size = 32, int iconSize = 18, QWidget* parent = nullptr);
    void setBadge(bool on) { m_badge = on; update(); }
    void setIconName(const QString& icon) { m_icon = icon; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_icon;
    int m_iconSize;
    bool m_badge = false;
};

class Avatar : public Interactive {
    Q_OBJECT
public:
    explicit Avatar(QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
};

class Dropdown : public Interactive {
    Q_OBJECT
public:
    Dropdown(const QStringList& options, const QString& current = {}, const QString& icon = {}, QWidget* parent = nullptr);
    QString current() const { return m_current; }
    int currentIndex() const { return int(m_options.indexOf(m_current)); }
    void setCurrent(const QString& value, bool notify = true);
    void setOptions(const QStringList& options, const QString& current);
    void setPlaceholder(const QString& text) { m_placeholder = text; update(); }
    // A line under each option in the menu saying what it does (and the tooltip of the choice).
    void setDescriptions(const QStringList& descriptions);
    // Flat: no outline — a soft fill that deepens under the pointer, for compact rows of controls.
    void setFlat(bool on) { m_flat = on; update(); }
    QSize sizeHint() const override;
signals:
    void changed(const QString& value);
    void aboutToOpen(); // refresh options here; the menu is built afterwards
protected:
    void paintEvent(QPaintEvent*) override;
private:
    void openMenu();
    QStringList m_options;
    QStringList m_descriptions;
    QString m_current;
    QString m_icon;
    QString m_placeholder;
    QFont m_font;
    bool m_flat = false;
};

class Toggle : public Interactive {
    Q_OBJECT
public:
    explicit Toggle(bool checked = false, QWidget* parent = nullptr);
    void setCheckedSilently(bool on);
protected:
    void paintEvent(QPaintEvent*) override;
    void checkStateSet() override;
    void nextCheckState() override;
private:
    double m_pos;
    Tween* m_tween;
};

class SegmentedControl : public QWidget {
    Q_OBJECT
public:
    explicit SegmentedControl(const QStringList& options, int index = 0, QWidget* parent = nullptr);
    int index() const { return m_index; }
    const QStringList& options() const { return m_options; }
    void setIndex(int i, bool notify = true);
    // An icon before each option's text (Icons names), and a smaller pill: for compact switches.
    void setIcons(const QStringList& icons, bool compact = true);
    // A line of its own for each option's tooltip (shown for the option pointed at).
    void setOptionTips(const QStringList& tips) { m_tips = tips; }
    // One option under another, as wide as there's room: for long names in a narrow column.
    void setStacked(bool on);
    bool stacked() const { return m_stacked; }
    int besideWidth() const { return m_segW * int(m_options.size()) + 6; }   // what the options need side by side
    int stackedWidth() const { return m_segW + 6; }
signals:
    void changed(int index);
protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    bool event(QEvent* e) override;
private:
    int at(QPointF pos) const;
    QRectF segment(double i) const;
    void resizeToFit();
    QStringList m_options, m_icons, m_tips;
    bool m_compact = false, m_stacked = false;
    int m_index;
    double m_pill;
    int m_hoverIdx = -1;
    int m_segW;
    QFont m_font;
    Tween* m_tween;
};

// Horizontal integer slider — keyboard, wheel and drag friendly. The fill runs from zero
// (or the minimum); an optional mark shows the default value (double-click goes back to it)
// and the ends can be labelled. valueChanged follows every move; committed comes once the
// value is chosen (the drag ends, a key or the wheel steps it), for changes worth saving.
class Slider : public QWidget {
    Q_OBJECT
public:
    Slider(int min, int max, int value, int tickEvery = 1, QWidget* parent = nullptr);
    int value() const { return m_value; }
    int minimum() const { return m_min; }
    int maximum() const { return m_max; }
    void setValue(int v, bool notify = true);
    void setDefaultValue(int v) { m_default = v; m_hasDefault = true; update(); }
    void setRangeLabels(const QString& low, const QString& high);
    QSize sizeHint() const override { return {200, height()}; }
signals:
    void valueChanged(int value);
    void committed(int value);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void enterEvent(QEnterEvent*) override { m_hover = true; update(); }
    void leaveEvent(QEvent*) override { m_hover = false; update(); }
private:
    int valueAt(double x) const;
    double xFor(int v) const;
    double trackY() const;
    int m_min, m_max, m_value, m_tick;
    int m_default = 0;
    bool m_hasDefault = false;
    bool m_hover = false, m_drag = false;
    QString m_low, m_high;
};

// A number typed or stepped: − and + either side (held, they repeat; Shift steps ten at a
// time), arrow keys and the wheel while focused. Values outside the range can't be entered.
// valueChanged comes when a value is confirmed (Enter, leaving the field, a step).
class NumberField : public QWidget {
    Q_OBJECT
public:
    NumberField(int min, int max, int value, const QString& suffix = {}, int step = 1, QWidget* parent = nullptr);
    int value() const;
    void setValue(int v, bool notify = true);
    void setRange(int min, int max);
    void setStep(int step);
    void setSpecialValueText(const QString& text);   // shown at the minimum, e.g. "None"
    // The value counts tenths (1), hundredths (2)…: 15 is shown and typed as 1.5.
    void setDecimals(int decimals);
    QSpinBox* spin() const { return m_spin; }
signals:
    void valueChanged(int value);
protected:
    void paintEvent(QPaintEvent*) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void changeEvent(QEvent* e) override;
private:
    void stepBy(int steps);
    void syncButtons();
    QSpinBox* m_spin;
    IconButton* m_down;
    IconButton* m_up;
    bool m_focus = false;
};

// A slider with its number beside it: drag for a feel of it, type or step for precision.
// The slider covers the usual range, the number the whole range; a mark on the track is
// the default (double-click the slider to go back to it). valueChanged is emitted once a
// value is chosen.
class ValueControl : public QWidget {
    Q_OBJECT
public:
    ValueControl(int min, int max, int value, int defaultValue, const QString& suffix = {}, int sliderMin = INT_MIN,
                 int sliderMax = INT_MIN, int step = 1, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    int value() const;
    void setValue(int v, bool notify = false);
    void setSpecialValueText(const QString& text);
    Slider* slider() const { return m_slider; }
    NumberField* field() const { return m_field; }
signals:
    void valueChanged(int value);
private:
    void emitIfNew(int v);
    Slider* m_slider;
    NumberField* m_field;
    int m_last;
};

// Slider + numeric field kept in sync, with a signed "+2" display.
class RangeControl : public QWidget {
    Q_OBJECT
public:
    RangeControl(int min, int max, int value, int tickEvery = 1, QWidget* parent = nullptr);
    int value() const;
    void setValue(int v); // does not emit
    Slider* slider() const { return m_slider; }
    QSpinBox* field() const { return m_field; }
signals:
    void valueChanged(int value);
private:
    Slider* m_slider;
    QSpinBox* m_field;
};

// A pill-shaped choice (categories in the Sheet Library and Settings), filled when chosen.
class Chip : public Interactive {
    Q_OBJECT
public:
    Chip(const QString& text, const QString& icon, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_icon;
};

// Widgets left to right, wrapping onto more rows when the space is narrow.
class ChipFlow : public QWidget {
    Q_OBJECT
public:
    explicit ChipFlow(QWidget* parent = nullptr);
    void add(QWidget* w);
    void setSpacing(int horizontal, int vertical = 8) { m_hSpacing = horizontal; m_vSpacing = vertical; updateGeometry(); arrange(width(), true); }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return arrange(w, false); }
    QSize sizeHint() const override { return {600, arrange(600, false)}; }
    QSize minimumSizeHint() const override;
protected:
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    bool event(QEvent* e) override;
private:
    int arrange(int width, bool apply) const;
    QVector<QWidget*> m_items;
    int m_hSpacing = 8, m_vSpacing = 8;
};

// The shhh mark in the theme's accent.
class LogoMark : public QWidget {
    Q_OBJECT
public:
    explicit LogoMark(int size = 24, QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
};

// Tabs over a box's content: each option a tab, the one open marked by a line under it (it
// glides to the next), the rest quieter; a hairline under them all joins them to the box.
class TabBar : public QWidget {
    Q_OBJECT
public:
    explicit TabBar(const QStringList& tabs, int index = 0, QWidget* parent = nullptr);
    int index() const { return m_index; }
    int count() const { return int(m_tabs.size()); }
    QString tabText(int i) const { return m_tabs.value(i); }
    void setIndex(int i, bool notify = true);
    QRect tabRect(int i) const;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
    // The tabs share the whole width evenly (else each is as wide as its name, from the left).
    void setFill(bool on) { m_fill = on; place(); }
signals:
    void changed(int index);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
private:
    int at(double x) const;
    void place();
    bool m_fill = false;
    QStringList m_tabs;
    QVector<int> m_x, m_w;      // each tab's left and width
    int m_index;
    double m_line;              // where the line under the open tab is (eases between tabs)
    int m_hover = -1;
    QFont m_font;
    Tween* m_tween;
};

// Large key-cap that shows a key binding, e.g. "=".
class KeyCap : public QWidget {
    Q_OBJECT
public:
    explicit KeyCap(const QString& text = {}, int height = 44, QWidget* parent = nullptr);
    void setText(const QString& text);
    QString text() const { return m_text; }
    void setLit(bool lit) { m_lit = lit; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_text;
    int m_height;
    bool m_lit = false;
};

// Button that records the next key pressed. Esc cancels; Backspace/Delete clears
// when clearing is allowed. Emits the Windows virtual-key code — or, recording combinations
// (setCombos), the key with its modifiers as a QKeySequence (recordedKeys); modifiers held on
// their own show as they're pressed and wait for a key.
class KeyRecorder : public Interactive {
    Q_OBJECT
public:
    explicit KeyRecorder(bool clearable = false, QWidget* parent = nullptr);
    void setKeyName(const QString& name) { m_name = name; updateGeometry(); update(); }
    void setCombos(bool on) { m_combos = on; }
    bool recording() const { return m_recording; }
    void startRecording() { setRecording(true); }
    QSize sizeHint() const override { return {150, 32}; }
signals:
    void recorded(quint32 vk);
    void recordedKeys(const QKeySequence& keys);   // combinations
    void cleared();
    void cancelled();   // recording ended without a key (Esc or focus lost)
protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void keyReleaseEvent(QKeyEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;
private:
    void setRecording(bool on);
    QString m_name;
    bool m_clearable;
    bool m_combos = false;
    bool m_recording = false;
    Qt::KeyboardModifiers m_live;   // modifiers held while recording a combination
};

// Label colored by tone ("1", "2", "3"), which the global stylesheet maps to
// palette tokens, so labels follow theme changes automatically.
QLabel* makeLabel(const QString& text, int px = 13, QFont::Weight w = QFont::Normal, const char* tone = "1",
                  bool wrap = false, bool display = false, double spacing = 0.0);

void roundRect(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& border = QColor());
// What a button, field or chip is filled with: `c` — as glass, where `w` stands on a backdrop.
QColor controlFill(const QColor& c, const QWidget* w);
// A button's body, the one way they're all drawn: as the theme has it — or, while glass is on, a pane of
// glass. `ink`: the label's color, for a button filled with a color of its own (it stays readable).
void buttonBody(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& line, double hover, const QColor& ink = QColor());
