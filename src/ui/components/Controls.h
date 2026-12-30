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

class Pacer;
class QFocusEvent;
class QPainter;
class QSpinBox;

class Tween : public QObject {
    Q_OBJECT
public:
    Tween(QObject* parent, std::function<void(double)> setter, int duration = 160);
    void to(double from, double target, int duration = -1);
    bool isRunning() const { return m_anim.state() == QAbstractAnimation::Running; }
    void stop() { m_anim.stop(); }
signals:
    void finished();
private:
    QVariantAnimation m_anim;
    std::function<void(double)> m_setter;
    int m_duration;
};

class Interactive : public QAbstractButton {
    Q_OBJECT
public:
    explicit Interactive(QWidget* parent = nullptr);
protected:
    void enterEvent(QEnterEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void begin(QPainter& p) const;
    void drawFocus(QPainter& p, const QRectF& r, double radius, const QColor& under = QColor()) const;
    double m_hover = 0.0;
    Tween* m_hoverTween;
};

class Button : public Interactive {
    Q_OBJECT
public:
    enum Variant { Primary, Secondary, Ghost, Danger, Tinted, Link };
    Button(const QString& text, const QString& icon = {}, Variant v = Secondary, bool small = false, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }
    void setIconName(const QString& icon) { m_icon = icon; updateGeometry(); update(); }
    void setCheckStyle(bool on, bool quiet = false);
    bool checkStyle() const { return m_checkStyle; }
protected:
    void paintEvent(QPaintEvent*) override;
    QString m_icon;
    Variant m_variant;
    int m_height;
    QFont m_font;
    bool m_checkStyle = false, m_quiet = false;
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
    QSize minimumSizeHint() const override;
    QString current() const { return m_current; }
    int currentIndex() const { return int(m_options.indexOf(m_current)); }
    QStringList options() const { return m_options; }
    void setCurrent(const QString& value, bool notify = true);
    void setOptions(const QStringList& options, const QString& current);
    void setPlaceholder(const QString& text) { m_placeholder = text; update(); }
    void setDescriptions(const QStringList& descriptions);
    void setFlat(bool on) { m_flat = on; update(); }
    bool isOpen() const { return m_open; }
    QSize sizeHint() const override;
signals:
    void changed(const QString& value);
    void aboutToOpen();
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
    bool m_open = false;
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

class CheckBox : public Interactive {
    Q_OBJECT
public:
    explicit CheckBox(const QString& text, bool checked = false, QWidget* parent = nullptr);
    void setCheckedSilently(bool on);
    void setDetail(const QString& detail);
    QString detail() const { return m_detail; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    QString m_detail;
};

class SegmentedControl : public QWidget {
    Q_OBJECT
public:
    explicit SegmentedControl(const QStringList& options, int index = 0, QWidget* parent = nullptr);
    int index() const { return m_index; }
    const QStringList& options() const { return m_options; }
    void setIndex(int i, bool notify = true);
    void setIcons(const QStringList& icons, bool compact = true);
    void setOptionTips(const QStringList& tips) { m_tips = tips; }
    QString optionTip(int i) const { return m_tips.value(i); }
    QRect optionRect(int i) const { return segment(i).toAlignedRect(); }
    void setStacked(bool on);
    bool stacked() const { return m_stacked; }
    void setStretch(bool on);
    void setBare(bool on);
    int besideWidth() const { return m_segW * int(m_options.size()) + 2 * pad(); }
    int stackedWidth() const { return m_segW + 6; }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
signals:
    void changed(int index);
protected:
    void paintEvent(QPaintEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void focusInEvent(QFocusEvent* e) override;
    bool event(QEvent* e) override;
private:
    bool m_byKeys = false;
    int at(QPointF pos) const;
    QRectF segment(double i) const;
    double segmentWidth() const;
    int pad() const { return m_bare && !m_stacked ? 0 : 3; }
    void resizeToFit();
    QStringList m_options, m_icons, m_tips;
    bool m_compact = false, m_stacked = false, m_stretch = false, m_bare = false;
    int m_index;
    double m_pill;
    int m_hoverIdx = -1;
    int m_segW;
    QFont m_font;
    Tween* m_tween;
};

class Slider : public QWidget {
    Q_OBJECT
public:
    Slider(int min, int max, int value, int tickEvery = 1, QWidget* parent = nullptr);
    int value() const { return m_value; }
    int minimum() const { return m_min; }
    int maximum() const { return m_max; }
    void setValue(int v, bool notify = true);
    void pick(int v);
    void setDefaultValue(int v) { m_default = v; m_hasDefault = true; update(); }
    void setRangeLabels(const QString& low, const QString& high, int px = 10);
    void setSnap(int every) { m_snap = std::max(1, every); }
    int snap() const { return m_snap; }
    void setFlush() { m_flush = true; update(); }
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
    int side() const { return m_flush ? 5 : 9; }
    int m_min, m_max, m_value, m_tick;
    int m_default = 0;
    int m_snap = 1;
    bool m_hasDefault = false, m_flush = false;
    bool m_hover = false, m_drag = false;
    QString m_low, m_high;
    int m_labelPx = 10;
};

class NumberField : public QWidget {
    Q_OBJECT
public:
    NumberField(int min, int max, int value, const QString& suffix = {}, int step = 1, QWidget* parent = nullptr);
    int value() const;
    void setValue(int v, bool notify = true);
    void setRange(int min, int max);
    void setStep(int step);
    void setSpecialValueText(const QString& text);
    void setDecimals(int decimals);
    void setSigned(bool on);
    void setValueOnly();
    void setFlush();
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
    bool m_valueOnly = false, m_flush = false;
};

class ValueControl : public QWidget {
    Q_OBJECT
public:
    ValueControl(int min, int max, int value, int defaultValue, const QString& suffix = {}, int sliderMin = INT_MIN,
                 int sliderMax = INT_MIN, int step = 1, QWidget* parent = nullptr);
    QSize sizeHint() const override;
    int value() const;
    void setValue(int v, bool notify = false);
    void setSpecialValueText(const QString& text);
    void setHeading(QWidget* heading);
    void setFlush();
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

class SliderField : public QWidget {
    Q_OBJECT
public:
    SliderField(int min, int max, int value, int defaultValue, const QString& suffix = {}, int tickEvery = 1, QWidget* parent = nullptr);
    int value() const;
    void setValue(int v, bool notify = false);
    void setDecimals(int decimals);
    void setTip(const QString& tip);
    void setStepButtons(int step, const QString& less, const QString& more);
    void setPlainValue();
    Slider* slider() const { return m_slider; }
    QSpinBox* spin() const { return m_spin; }
signals:
    void valueChanged(int value);
private:
    void display(int v);
    void tell(int v);
    void fitSpin();
    Slider* m_slider;
    QSpinBox* m_spin;
    Pacer* m_pace;
    int m_last;
};

class RangeControl : public QWidget {
    Q_OBJECT
public:
    RangeControl(int min, int max, int value, int tickEvery = 1, QWidget* parent = nullptr);
    int value() const;
    void setValue(int v);
    Slider* slider() const { return m_slider; }
    QSpinBox* field() const { return m_field; }
signals:
    void valueChanged(int value);
private:
    Slider* m_slider;
    QSpinBox* m_field;
};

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

class ChipFlow : public QWidget {
    Q_OBJECT
public:
    explicit ChipFlow(QWidget* parent = nullptr);
    void add(QWidget* w);
    void setSpacing(int horizontal, int vertical = 8) { m_hSpacing = horizontal; m_vSpacing = vertical; updateGeometry(); arrange(width(), true); }
    void setOneRowHint(bool on) { m_oneRow = on; updateGeometry(); }
    void setLastAtRight(bool on) { m_lastRight = on; arrange(width(), true); }
    void setLeastAtWidth(bool on) { m_atWidth = on; updateGeometry(); }
    int count() const { return int(m_items.size()); }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return arrange(w, false); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
protected:
    void resizeEvent(QResizeEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    bool event(QEvent* e) override;
private:
    int arrange(int width, bool apply) const;
    QVector<QWidget*> m_items;
    int m_hSpacing = 8, m_vSpacing = 8;
    bool m_oneRow = false;
    bool m_lastRight = false;
    bool m_atWidth = false;
    int m_leastTall = -1;
};

class LogoMark : public QWidget {
    Q_OBJECT
public:
    explicit LogoMark(int size = 24, QWidget* parent = nullptr);
protected:
    void paintEvent(QPaintEvent*) override;
};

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
    void setFill(bool on) { m_fill = on; place(); }
    void setDense(bool on);
    void setTips(const QStringList& tips) { m_tips = tips; }
    QString tip(int i) const { return m_tips.value(i); }
signals:
    void changed(int index);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void focusInEvent(QFocusEvent* e) override;
    bool event(QEvent* e) override;
private:
    bool m_byKeys = false;
    int at(double x) const;
    void place();
    int m_px = 13, m_pad = 24;
    bool m_fill = false;
    QStringList m_tabs, m_tips;
    QVector<int> m_x, m_w;
    int m_index;
    double m_line;
    int m_hover = -1;
    QFont m_font;
    Tween* m_tween;
};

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

class KeyRecorder : public Interactive {
    Q_OBJECT
public:
    explicit KeyRecorder(bool clearable = false, QWidget* parent = nullptr);
    void setKeyName(const QString& name) { m_name = name; updateGeometry(); update(); }
    QString keyName() const { return m_name; }
    void setCombos(bool on) { m_combos = on; }
    void setBrief(bool on) { m_brief = on; update(); }
    void setSlim(bool on) { m_slim = on; updateGeometry(); update(); }
    void setHeld(bool on) { if (on != m_held) { m_held = on; update(); } }
    bool held() const { return m_held; }
    bool recording() const { return m_recording; }
    void startRecording() { setRecording(true); }
    QSize sizeHint() const override { return {m_slim ? 126 : 150, 32}; }
signals:
    void recorded(quint32 vk);
    void recordedKeys(const QKeySequence& keys);
    void cleared();
    void cancelled();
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
    bool m_brief = false;
    bool m_slim = false;
    bool m_held = false;
    bool m_combos = false;
    bool m_recording = false;
    Qt::KeyboardModifiers m_live;
};

bool plainControls(const QWidget* w);

bool focusedByKeys(const QFocusEvent* e, bool before);
void focusRing(QPainter& p, const QRectF& r, double radius, const QColor& under = QColor());
void showFocus(QWidget* w, double radius = 8);

QLabel* makeLabel(const QString& text, int px = 13, QFont::Weight w = QFont::Normal, const char* tone = "1",
                  bool wrap = false, bool display = false, double spacing = 0.0);

void roundRect(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& border = QColor());
void faderCap(QPainter& p, const QRectF& cap, bool focused);
void keyCap(QPainter& p, const QRectF& r, const QColor& face = QColor());
QColor controlFill(const QColor& c, const QWidget* w);
void buttonBody(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& line, double hover, const QColor& ink = QColor());
void fieldBody(QPainter& p, const QRectF& r, double radius, const QWidget* w, double hover, const QColor& line = QColor());
