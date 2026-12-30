#include "Controls.h"
#include "Containers.h"
#include "Access.h"
#include "Feedback.h"
#include "FocusKeeper.h"
#include "ui/Glass.h"
#include "ui/Icons.h"
#include "ui/Pacer.h"
#include "ui/Theme.h"

#include <QAbstractScrollArea>
#include <QApplication>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSizePolicy>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QSpinBox>
#include <cmath>
#include <QWheelEvent>

namespace {
class WrapLabel : public QLabel {
public:
    explicit WrapLabel(const QString& text) : QLabel(text) {}
    QSize minimumSizeHint() const override {
        const QSize m = QLabel::minimumSizeHint();
        return {m.width(), std::min(m.height(), fontMetrics().height() + contentsMargins().top() + contentsMargins().bottom())};
    }
};
}

QLabel* makeLabel(const QString& text, int px, QFont::Weight w, const char* tone, bool wrap, bool display, double spacing) {
    auto* l = wrap ? new WrapLabel(text) : new QLabel(text);
    l->setFont(uiFont(px, w, display, spacing));
    l->setProperty("tone", QString::fromLatin1(tone));
    l->setWordWrap(wrap);
    QSizePolicy policy(QSizePolicy::Preferred, wrap ? QSizePolicy::Preferred : QSizePolicy::Fixed);
    policy.setHeightForWidth(wrap);
    l->setSizePolicy(policy);
    return l;
}

void roundRect(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& border) {
    p.setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
    p.setPen(border.isValid() ? QPen(border, 1.0) : QPen(Qt::NoPen));
    const double scaled = radius * Theme::p().radius;
    p.drawRoundedRect(r, scaled, scaled);
}

bool plainControls(const QWidget* w) { return w->window()->property("plainControls").toBool(); }

namespace {
QColor plainFill(const Palette& t, double hover = 0.0) { return withAlpha(t.text, (t.dark ? 0.06 : 0.05) + 0.04 * hover); }

class FocusMark : public QWidget {
public:
    FocusMark(QWidget* on, double radius) : QWidget(on), m_radius(radius) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
        on->installEventFilter(this);
        if (auto* area = qobject_cast<QAbstractScrollArea*>(on)) area->viewport()->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        const bool own = o == parentWidget();
        if (own && e->type() == QEvent::FocusIn) mark(focusedByKeys(static_cast<QFocusEvent*>(e), m_byKeys));
        else if (own && e->type() == QEvent::FocusOut) hide();
        else if (own && e->type() == QEvent::Resize) resize(parentWidget()->size());
        else if (e->type() == QEvent::MouseButtonPress) mark(false);
        return QWidget::eventFilter(o, e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        focusRing(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_radius);
    }
private:
    void mark(bool on) {
        m_byKeys = on;
        if (on) {
            resize(parentWidget()->size());
            raise();
        }
        setVisible(on);
    }
    double m_radius;
    bool m_byKeys = false;
};
}

bool focusedByKeys(const QFocusEvent* e, bool before) {
    switch (e->reason()) {
    case Qt::TabFocusReason: case Qt::BacktabFocusReason: return QGuiApplication::mouseButtons() == Qt::NoButton;
    case Qt::ActiveWindowFocusReason: case Qt::PopupFocusReason: return before;
    default: return false;
    }
}

void focusRing(QPainter& p, const QRectF& r, double radius, const QColor& under) {
    const Palette& t = Theme::p();
    const QColor ground = under.isValid() ? under : t.panel;
    QColor ink;
    for (const QColor& c : {withAlpha(t.accent, 0.6), t.accent, t.onAccent, t.text}) {
        ink = c;
        if (Theme::contrast(mix(ground, withAlpha(c, 1.0), c.alphaF()), ground) >= 3.0) break;
    }
    const double in = under.isValid() ? 2.75 : 0.75;
    const double k = std::max(0.0, radius * t.radius - (in - 0.75));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ink, 1.5));
    p.drawRoundedRect(r.adjusted(in, in, -in, -in), k, k);
}

void showFocus(QWidget* w, double radius) { new FocusMark(w, radius); }

void keyCap(QPainter& p, const QRectF& r, const QColor& face) {
    const Palette& t = Theme::p();
    const QColor top = face.isValid() ? face : t.dark ? mix(t.raised, t.text, 0.07) : t.sheet;
    const QColor skirt = face.isValid() ? mix(face, Qt::black, 0.32) : t.dark ? mix(t.bg, t.borderStrong, 0.55) : t.borderHover;
    roundRect(p, r, Corner::Key, skirt, face.isValid() ? QColor() : t.dark ? t.borderStrong : t.borderHover);
    roundRect(p, r.adjusted(0, 0, 0, -2), Corner::Key, top, face.isValid() ? QColor() : t.dark ? t.borderHover : t.borderStrong);
}

void faderCap(QPainter& p, const QRectF& cap, bool focused) {
    const Palette& t = Theme::p();
    const QColor face = t.dark ? mix(Qt::white, t.accent, 0.12) : QColor(Qt::white);
    roundRect(p, cap.adjusted(0.5, 0.5, -0.5, -0.5), 2.5, face, focused ? t.accent : withAlpha(Qt::black, t.dark ? 0.55 : 0.30));
    p.fillRect(QRectF(cap.center().x() - 0.5, cap.top() + 4, 1, cap.height() - 8), withAlpha(Qt::black, 0.55));
}

QColor controlFill(const QColor& c, const QWidget* w) { return Glass::instance().surface(c, Glass::Layer::Control, w); }

void buttonBody(QPainter& p, const QRectF& r, double radius, const QColor& fill, const QColor& line, double hover, const QColor& ink) {
    const Glass& glass = Glass::instance();
    if (!glass.active()) { roundRect(p, r, radius, fill, line); return; }
    glass.paintPane(p, r, radius, glass.pane(fill, hover, ink), line, hover);
}

void fieldBody(QPainter& p, const QRectF& r, double radius, const QWidget* w, double hover, const QColor& line) {
    const Palette& t = Theme::p();
    const QColor fill = Glass::instance().active() ? controlFill(mix(t.raised, t.hover, hover), w) : mix(fieldColor(t), t.raised, 0.4 * hover);
    roundRect(p, r, radius, fill, line.isValid() ? line : mix(t.borderStrong, t.borderHover, hover));
}

static void checkMark(QPainter& p, const QRectF& box, bool on, double hover, double corner) {
    const Palette& t = Theme::p();
    if (!on) {
        roundRect(p, box, corner, Glass::instance().active() ? withAlpha(t.raised, 0.6) : fieldColor(t), mix(t.borderHover, t.text3, 0.25 + 0.45 * hover));
        return;
    }
    roundRect(p, box, corner, mix(t.accent, t.dark ? Qt::black : Qt::white, 0.10 * hover));
    const double s = box.width() / 16.0;
    QPainterPath tick;
    tick.moveTo(box.left() + 4.2 * s, box.top() + 8.4 * s);
    tick.lineTo(box.left() + 7.0 * s, box.top() + 11.2 * s);
    tick.lineTo(box.left() + 12.0 * s, box.top() + 5.2 * s);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(t.onAccent, 1.9 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(tick);
}

Tween::Tween(QObject* parent, std::function<void(double)> setter, int duration)
    : QObject(parent), m_setter(std::move(setter)), m_duration(duration) {
    m_anim.setEasingCurve(QEasingCurve::OutCubic);
    connect(&m_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) { m_setter(v.toDouble()); });
    connect(&m_anim, &QVariantAnimation::finished, this, &Tween::finished);
}

void Tween::to(double from, double target, int duration) {
    m_anim.stop();
    const int d = Theme::ms(duration < 0 ? m_duration : duration);
    if (d <= 0 || qAbs(from - target) < 1e-4) {
        m_setter(target);
        emit finished();
        return;
    }
    m_anim.setDuration(d);
    m_anim.setStartValue(from);
    m_anim.setEndValue(target);
    m_anim.start();
}

Interactive::Interactive(QWidget* parent) : QAbstractButton(parent) {
    m_hoverTween = new Tween(this, [this](double v) { m_hover = v; update(); }, 140);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setAttribute(Qt::WA_Hover);
}

void Interactive::enterEvent(QEnterEvent* e) {
    if (isEnabled()) m_hoverTween->to(m_hover, 1.0);
    QAbstractButton::enterEvent(e);
}

void Interactive::leaveEvent(QEvent* e) {
    m_hoverTween->to(m_hover, 0.0);
    QAbstractButton::leaveEvent(e);
}

void Interactive::hideEvent(QHideEvent* e) {
    m_hoverTween->to(m_hover, 0.0, 0);
    QAbstractButton::hideEvent(e);
}

void Interactive::begin(QPainter& p) const {
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    if (!isEnabled()) p.setOpacity(0.4);
}

void Interactive::drawFocus(QPainter& p, const QRectF& r, double radius, const QColor& under) const {
    if (hasFocus()) focusRing(p, r, radius, under);
}

Button::Button(const QString& text, const QString& icon, Variant v, bool small, QWidget* parent)
    : Interactive(parent), m_icon(icon), m_variant(v), m_height(small ? 28 : 32),
      m_font(uiFont(small ? 12 : 13, v == Primary ? QFont::DemiBold : QFont::Medium)) {
    setText(text);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QSize Button::sizeHint() const {
    const QFontMetrics fm(m_font);
    const int pad = m_variant == Link ? 0 : m_height == 28 ? 10 : 12;
    int w = pad * 2 + (text().isEmpty() ? 0 : fm.horizontalAdvance(text()));
    if (!m_icon.isEmpty() || m_checkStyle) w = text().isEmpty() ? m_height : w + 16 + 6;
    return {w, m_height};
}

void Button::setCheckStyle(bool on, bool quiet) {
    m_checkStyle = on;
    m_quiet = quiet;
    if (on) setCheckable(true);
    updateGeometry();
    update();
}

void Button::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double h = m_hover;
    QColor fg;
    const bool on = isCheckable() && isChecked();
    if ((on && m_variant != Primary && !m_quiet) || m_variant == Tinted) {
        roundRect(p, r, Corner::Button, withAlpha(t.accent, (t.dark ? 0.16 : 0.12) + 0.06 * h + (isDown() ? 0.06 : 0.0)), withAlpha(t.accent, 0.55 + 0.2 * h));
        fg = t.dark ? mix(t.accent, t.text, 0.25) : mix(t.accent, t.text, 0.35);
    } else
    switch (m_variant) {
    case Primary: {
        QColor bg = mix(t.accent, t.dark ? QColor(Qt::black) : QColor(Qt::white), 0.10 * h);
        if (isDown()) bg = mix(bg, t.dark ? QColor(Qt::black) : QColor(Qt::white), 0.12);
        buttonBody(p, r, Corner::Button, bg, QColor(), h, t.onAccent);
        fg = t.onAccent;
        break;
    }
    case Secondary:
        if (plainControls(this)) roundRect(p, r, Corner::Button, plainFill(t, isDown() ? 1.6 : h));
        else buttonBody(p, r, Corner::Button, mix(t.raised, t.hover, isDown() ? 0.4 : h), mix(t.borderStrong, t.borderHover, h), isDown() ? 0.3 : h);
        fg = t.text;
        break;
    case Ghost:
        if (h > 0.01) {
            p.save();
            p.setOpacity(p.opacity() * h);
            buttonBody(p, r, Corner::Button, withAlpha(t.hover, isDown() ? 0.7 : 1.0), QColor(Qt::transparent), isDown() ? 0.3 : h);
            p.restore();
        }
        fg = mix(t.text2, t.text, m_quiet && on ? 1.0 : h);
        break;
    case Danger:
        roundRect(p, r, Corner::Button, withAlpha(t.danger, 0.10 * h));
        fg = t.danger;
        break;
    case Link:
        fg = mix(t.text2, t.text, h);
        break;
    case Tinted:
        break;
    }
    drawFocus(p, r, Corner::Button, m_variant == Primary ? t.accent : QColor());

    p.setFont(m_font);
    const QFontMetrics fm(m_font);
    const int tw = text().isEmpty() ? 0 : fm.horizontalAdvance(text());
    const int iw = m_icon.isEmpty() && !m_checkStyle ? 0 : 16;
    const int gap = (iw && tw) ? 6 : 0;
    const double x = (width() - (tw + iw + gap)) / 2.0;
    if (m_checkStyle) checkMark(p, QRectF(std::floor(x) + 0.5, (height() - 14) / 2.0 + 0.5, 14, 14), on, h, cornerFor(this, Corner::Check, 4));
    else if (iw) Icons::draw(p, m_icon, fg, x, (height() - 16) / 2.0, 16, 1.8);
    if (tw) {
        p.setPen(fg);
        p.drawText(QRectF(x + iw + gap, 0, tw + 2, height()), Qt::AlignVCenter, text());
        if (m_variant == Link) p.fillRect(QRectF(x + iw + gap, std::round((height() - fm.height()) / 2.0 + fm.ascent()) + 3, tw, 1), withAlpha(fg, 0.6));
    }
}

IconButton::IconButton(const QString& icon, const QString& tooltip, int size, int iconSize, QWidget* parent)
    : Interactive(parent), m_icon(icon), m_iconSize(iconSize) {
    setFixedSize(size, size);
    setToolTip(tooltip);
    setAccessibleName(tooltip);
}

void IconButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool active = isChecked() || isDown();
    const double radius = inCompactWindow(this) ? std::min(7.0, width() * 0.25) : std::min(Corner::Row, width() * 0.2);
    if (const double shown = std::max(m_hover, active ? 1.0 : 0.0); shown > 0.01) {
        p.save();
        p.setOpacity(p.opacity() * shown);
        buttonBody(p, r, radius, t.hover, QColor(Qt::transparent), m_hover);
        p.restore();
    }
    drawFocus(p, r, radius);
    const QColor c = isChecked() ? t.accent : mix(t.text2, t.text, m_hover);
    Icons::draw(p, m_icon, c, (width() - m_iconSize) / 2.0, (height() - m_iconSize) / 2.0, m_iconSize);
    if (m_badge) {
        const double cx = width() / 2.0 + m_iconSize / 2.0 - 1, cy = height() / 2.0 - m_iconSize / 2.0 + 1;
        p.setPen(QPen(t.bg, 2));
        p.setBrush(t.accent);
        p.drawEllipse(QRectF(cx - 3.5, cy - 3.5, 7, 7));
    }
}

Avatar::Avatar(QWidget* parent) : Interactive(parent) {
    setFixedSize(36, 36);
    setToolTip("Control Panel");
    setAccessibleName("Control Panel");
}

void Avatar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const double s = 30, o = 3;
    p.setPen(QPen(withAlpha(t.accent, hasFocus() ? 0.6 : 0.5 * m_hover), 1.5));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(o - 2.5, o - 2.5, s + 5, s + 5));
    p.setBrush(mix(t.raised, t.hover, m_hover));
    p.setPen(QPen(t.borderStrong, 1));
    p.drawEllipse(QRectF(o, o, s, s));
    Icons::draw(p, "control-panel", mix(t.text2, t.accent, m_hover), o + 7, o + 7, 16);
}

Dropdown::Dropdown(const QStringList& options, const QString& current, const QString& icon, QWidget* parent)
    : Interactive(parent), m_options(options), m_current(options.contains(current) ? current : options.value(0)),
      m_icon(icon), m_font(uiFont(13, QFont::Medium)) {
    teachScreenReaders();
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    connect(this, &QAbstractButton::clicked, this, &Dropdown::openMenu);
}

void Dropdown::setCurrent(const QString& value, bool notify) {
    if (!m_options.contains(value) || value == m_current) return;
    m_current = value;
    if (!m_descriptions.isEmpty()) setToolTip(m_descriptions.value(currentIndex()));
    update();
    tellValue(this, value);
    if (notify) emit changed(value);
}

QSize Dropdown::sizeHint() const {
    const QFontMetrics fm(m_font);
    int w = 0;
    for (const auto& o : m_options) w = std::max(w, fm.horizontalAdvance(o));
    w = std::max(w, fm.horizontalAdvance(m_placeholder));
    return {std::min(w, 320) + 12 + 36 + (m_icon.isEmpty() ? 0 : 22), 32};
}

QSize Dropdown::minimumSizeHint() const {
    return {std::min(sizeHint().width(), 110 + (m_icon.isEmpty() ? 0 : 22)), 32};
}

void Dropdown::setOptions(const QStringList& options, const QString& current) {
    m_options = options;
    m_current = options.contains(current) ? current : QString();
    updateGeometry();
    update();
}

void Dropdown::setDescriptions(const QStringList& descriptions) {
    m_descriptions = descriptions;
    const QString d = m_descriptions.value(currentIndex());
    setToolTip(d);
}

void Dropdown::openMenu() {
    emit aboutToOpen();
    Menu menu(this);
    if (m_options.isEmpty()) {
        QAction* a = menu.addAction(m_placeholder.isEmpty() ? QStringLiteral("Nothing to choose") : m_placeholder);
        a->setEnabled(false);
    }
    menu.setMinimumWidth(std::max(width(), !menu.compact() ? 120 : m_descriptions.isEmpty() ? 0 : 300));
    for (int i = 0; i < m_options.size(); ++i) {
        const QString o = m_options[i];
        const QString d = m_descriptions.value(i);
        if (d.isEmpty()) {
            QAction* a = menu.add(o, o == m_current ? "check" : QString(), {}, [this, o] { setCurrent(o); }, false, true);
            QFont chosen = menu.font();
            chosen.setWeight(QFont::DemiBold);
            if (o == m_current) a->setFont(chosen);
        } else menu.addChoice(o, d, o == m_current, [this, o] { setCurrent(o); });
    }
    m_open = true;
    update();
    menu.popupBelow(this);
    m_open = false;
    m_hoverTween->to(m_hover, underMouse() ? 1.0 : 0.0);
}

void Dropdown::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool plain = m_flat || plainControls(this);
    const double corner = cornerFor(this, Corner::Field, 7);
    if (plain) roundRect(p, r, corner, mix(plainFill(t), t.hover, m_hover), m_open ? withAlpha(t.accent, 0.55) : QColor());
    else fieldBody(p, r, corner, this, m_hover, m_open ? withAlpha(t.accent, 0.55) : QColor());
    drawFocus(p, r, corner);
    double x = plain ? 10 : 12;
    if (!m_icon.isEmpty() && !plainControls(this)) {
        Icons::draw(p, m_icon, t.text3, x, (height() - 16) / 2.0, 16);
        x += 22;
    }
    p.setFont(m_font);
    p.setPen(m_current.isEmpty() ? t.text3 : t.text);
    const QString shown = m_current.isEmpty() ? m_placeholder : m_current;
    p.drawText(QRectF(x, 0, width() - x - 28, height()), Qt::AlignVCenter,
               QFontMetrics(m_font).elidedText(shown, Qt::ElideRight, int(width() - x - 28)));
    Icons::draw(p, "chevron-down", mix(t.text3, t.text2, m_hover), width() - 26, (height() - 14) / 2.0, 14, 1.8);
}

Toggle::Toggle(bool checked, QWidget* parent) : Interactive(parent), m_pos(checked ? 1.0 : 0.0) {
    m_tween = new Tween(this, [this](double v) { m_pos = v; update(); }, 180);
    setCheckable(true);
    setChecked(checked);
    setFixedSize(36, 22);
}

void Toggle::setCheckedSilently(bool on) {
    const bool blocked = blockSignals(true);
    setChecked(on);
    blockSignals(blocked);
}

void Toggle::checkStateSet() {
    QAbstractButton::checkStateSet();
    m_tween->to(m_pos, isChecked() ? 1.0 : 0.0);
}

void Toggle::nextCheckState() {
    QAbstractButton::nextCheckState();
    m_tween->to(m_pos, isChecked() ? 1.0 : 0.0);
}

void Toggle::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r(1, 2, 34, 18);
    const QColor track = mix(mix(t.borderStrong, t.borderHover, m_hover), t.accent, m_pos);
    if (t.dark) roundRect(p, r, 9, track);
    else roundRect(p, r.adjusted(0.5, 0.5, -0.5, -0.5), 8.5, track, mix(mix(t.borderHover, t.text3, 0.75), t.accent, m_pos));
    drawFocus(p, QRectF(rect()), 11);
    const double tall = 12 + 2 * m_pos, wide = tall + (isDown() ? 3 : 0), inset = (r.height() - tall) / 2;
    const double x = r.left() + inset + m_pos * (r.width() - wide - 2 * inset);
    p.setBrush(mix(mix(t.text3, t.text2, 0.45 + 0.55 * m_hover), t.onAccent, m_pos));
    p.setPen(Qt::NoPen);
    p.drawRoundedRect(QRectF(x, r.top() + inset, wide, tall), tall / 2, tall / 2);
}

CheckBox::CheckBox(const QString& text, bool checked, QWidget* parent) : Interactive(parent) {
    setText(text);
    setCheckable(true);
    setChecked(checked);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(text);
}

void CheckBox::setCheckedSilently(bool on) {
    const bool blocked = blockSignals(true);
    setChecked(on);
    blockSignals(blocked);
}

void CheckBox::setDetail(const QString& detail) {
    if (detail == m_detail) return;
    m_detail = detail;
    updateGeometry();
    update();
}

QSize CheckBox::sizeHint() const {
    const QFontMetrics fm(uiFont(12, QFont::Medium));
    const int detail = m_detail.isEmpty() ? 0 : 12 + QFontMetrics(uiFont(11)).horizontalAdvance(m_detail);
    return {26 + fm.horizontalAdvance(text()) + detail, 26};
}

QSize CheckBox::minimumSizeHint() const { return {80, 26}; }

void CheckBox::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF box(1.5, (height() - 16) / 2.0 + 0.5, 16, 16);
    const bool on = isChecked();
    const double corner = cornerFor(this, Corner::Check, 4);
    checkMark(p, box, on, m_hover, corner);
    drawFocus(p, box.adjusted(-2, -2, 2, 2), corner + 1);
    QRectF textRect(box.right() + 9, 0, width() - box.right() - 9, height());
    if (!m_detail.isEmpty()) {
        const int label = QFontMetrics(uiFont(12, QFont::Medium)).horizontalAdvance(text());
        p.setFont(uiFont(11));
        const int room = int(textRect.width()) - label - 14;
        if (room >= p.fontMetrics().horizontalAdvance(QStringLiteral("0000"))) {
            const QString shown = p.fontMetrics().elidedText(m_detail, Qt::ElideRight, room);
            const int w = p.fontMetrics().horizontalAdvance(shown);
            p.setPen(t.text3);
            p.drawText(QRectF(width() - w - 2, 0, w + 2, height()), Qt::AlignRight | Qt::AlignVCenter, shown);
            textRect.setRight(width() - w - 14);
        }
    }
    p.setFont(uiFont(12, QFont::Medium));
    p.setPen(on ? t.text : t.text2);
    p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(text(), Qt::ElideRight, int(textRect.width())));
}

SegmentedControl::SegmentedControl(const QStringList& options, int index, QWidget* parent)
    : QWidget(parent), m_options(options), m_index(index), m_pill(index), m_font(uiFont(12, QFont::Medium)) {
    teachScreenReaders();
    m_tween = new Tween(this, [this](double v) { m_pill = v; update(); }, 220);
    resizeToFit();
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
}

void SegmentedControl::resizeToFit() {
    const QFontMetrics fm(m_font);
    int w = 0;
    for (const auto& o : m_options) w = std::max(w, fm.horizontalAdvance(o));
    const int icon = m_icons.isEmpty() ? 0 : 20;
    m_segW = w + icon + (m_compact ? 20 : 26);
    if (m_stacked) {
        setMinimumWidth(stackedWidth());
        setMaximumWidth(QWIDGETSIZE_MAX);
        setFixedHeight(30 * int(m_options.size()) + 6);
    } else {
        const int least = (m_icons.isEmpty() ? 46 : 38) * int(m_options.size()) + 6;
        setMinimumWidth(std::min(besideWidth(), least));
        setMaximumWidth(m_stretch ? QWIDGETSIZE_MAX : besideWidth());
        setFixedHeight(m_compact ? 30 : 32);
    }
    setSizePolicy(m_stacked || m_stretch ? QSizePolicy::Expanding : QSizePolicy::Maximum, QSizePolicy::Fixed);
    updateGeometry();
    update();
}

QSize SegmentedControl::sizeHint() const { return {m_stacked ? stackedWidth() : besideWidth(), height()}; }

QSize SegmentedControl::minimumSizeHint() const { return {minimumWidth(), height()}; }

void SegmentedControl::setStretch(bool on) {
    if (on == m_stretch) return;
    m_stretch = on;
    resizeToFit();
}

double SegmentedControl::segmentWidth() const {
    if (m_options.isEmpty() || width() <= 6) return m_segW;
    const double fit = (width() - 2.0 * pad()) / m_options.size();
    return m_stretch ? fit : std::min<double>(m_segW, fit);
}

void SegmentedControl::setBare(bool on) {
    if (on == m_bare) return;
    m_bare = on;
    resizeToFit();
}

void SegmentedControl::setStacked(bool on) {
    if (on == m_stacked) return;
    m_stacked = on;
    resizeToFit();
}

QRectF SegmentedControl::segment(double i) const {
    return m_stacked ? QRectF(3, 3 + i * 30, width() - 6, 30) : QRectF(pad() + i * segmentWidth(), 3 - m_bare, segmentWidth(), height() - 6 + 2 * m_bare);
}

void SegmentedControl::setIcons(const QStringList& icons, bool compact) {
    m_icons = icons;
    m_compact = compact;
    if (compact) m_font = uiFont(12, QFont::Medium);
    resizeToFit();
}

bool SegmentedControl::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip && (!m_tips.isEmpty() || segmentWidth() + 0.5 < m_segW)) {
        auto* he = static_cast<QHelpEvent*>(e);
        const int i = at(he->pos());
        const QString tip = m_tips.value(i).isEmpty() ? m_options.value(i) : m_tips.value(i);
        showTip(this, he->globalPos(), tip, i >= 0 ? optionRect(i) : QRect());
        return true;
    }
    return QWidget::event(e);
}

void SegmentedControl::setIndex(int i, bool notify) {
    i = std::clamp(i, 0, int(m_options.size()) - 1);
    if (i == m_index) return;
    m_index = i;
    m_tween->to(m_pill, i);
    tellChoice(this, i);
    if (notify) emit changed(i);
}

int SegmentedControl::at(QPointF pos) const {
    return std::clamp(int(m_stacked ? (pos.y() - 3) / 30 : (pos.x() - 3) / segmentWidth()), 0, int(m_options.size()) - 1);
}

void SegmentedControl::mouseMoveEvent(QMouseEvent* e) {
    const int i = at(e->position());
    if (i != m_hoverIdx) { m_hoverIdx = i; update(); }
}

void SegmentedControl::leaveEvent(QEvent*) { m_hoverIdx = -1; update(); }

void SegmentedControl::focusInEvent(QFocusEvent* e) {
    m_byKeys = focusedByKeys(e, m_byKeys);
    QWidget::focusInEvent(e);
    tellChoice(this, m_index);
}

void SegmentedControl::mousePressEvent(QMouseEvent* e) {
    m_byKeys = false;
    if (e->button() == Qt::LeftButton) setIndex(at(e->position()));
}

void SegmentedControl::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Left || (m_stacked && e->key() == Qt::Key_Up)) setIndex(m_index - 1);
    else if (e->key() == Qt::Key_Right || (m_stacked && e->key() == Qt::Key_Down)) setIndex(m_index + 1);
    else QWidget::keyPressEvent(e);
}

void SegmentedControl::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool plain = plainControls(this);
    const double trough = cornerFor(this, Corner::Trough, 8), thumb = cornerFor(this, Corner::Thumb, 5.5);
    if (m_bare) {}
    else if (plain) roundRect(p, r, trough, plainFill(t));
    else roundRect(p, r, trough, Glass::instance().active() ? controlFill(t.panel, this) : t.dark ? fieldColor(t) : t.raised, t.border);
    if (hasFocus() && m_byKeys) roundRect(p, r, trough, QColor(), withAlpha(t.accent, 0.6));
    if (m_bare) roundRect(p, segment(m_pill), thumb, withAlpha(t.text, t.dark ? 0.11 : 0.08));
    else if (plain) roundRect(p, segment(m_pill), thumb, t.dark ? withAlpha(t.text, 0.12) : t.sheet, t.dark ? QColor() : t.border);
    else buttonBody(p, segment(m_pill), thumb, t.dark ? t.hover : t.sheet, t.borderStrong, 0.5);
    p.setFont(m_font);
    const QFontMetrics fm(m_font);
    for (int i = 0; i < m_options.size(); ++i) {
        const double near = std::max(0.0, 1.0 - std::abs(m_pill - i));
        const QColor ink = mix(i == m_hoverIdx ? t.text2 : t.text3, t.text, near);
        p.setPen(ink);
        const QRectF seg = segment(i);
        const double room = seg.width() - 6;
        if (i < m_icons.size() && !m_icons[i].isEmpty()) {
            const int words = int(room) - 21;
            const QString shown = words >= 28 ? fm.elidedText(m_options[i], Qt::ElideRight, words) : QString();
            const double w = shown.isEmpty() ? 16 : 16 + 5 + fm.horizontalAdvance(shown);
            const double x = seg.center().x() - w / 2;
            Icons::draw(p, m_icons[i], ink, x, seg.center().y() - 8, 16, 1.6);
            if (!shown.isEmpty()) p.drawText(QRectF(x + 21, seg.top(), w - 21 + 2, seg.height()), Qt::AlignLeft | Qt::AlignVCenter, shown);
        } else {
            p.drawText(seg, Qt::AlignCenter, fm.elidedText(m_options[i], Qt::ElideRight, std::max(8, int(room))));
        }
    }
}

TabBar::TabBar(const QStringList& tabs, int index, QWidget* parent)
    : QWidget(parent), m_tabs(tabs), m_index(std::clamp(index, 0, int(tabs.size()) - 1)), m_line(m_index),
      m_font(uiFont(13, QFont::Medium)) {
    teachScreenReaders();
    m_tween = new Tween(this, [this](double v) { m_line = v; update(); }, 200);
    place();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setAccessibleName(QStringLiteral("Tabs"));
}

void TabBar::setDense(bool on) {
    m_px = on ? 12 : 13;
    m_pad = on ? 16 : 24;
    m_font = uiFont(m_px, QFont::Medium);
    updateGeometry();
    place();
}

void TabBar::place() {
    const QFontMetrics fm(uiFont(m_px, QFont::DemiBold));
    m_x.clear();
    m_w.clear();
    const int n = int(m_tabs.size());
    const int spare = width() - sizeHint().width();
    const bool fill = m_fill && n > 0 && spare >= 0;
    const int pad = m_fill && n > 0 && spare < 0 ? std::max(8, m_pad - (n - 1 - spare) / n) : m_pad;
    for (int i = 0, x = 0; i < n; ++i) {
        const int w = fill ? width() * (i + 1) / n - width() * i / n : fm.horizontalAdvance(m_tabs[i]) + pad;
        m_x << x;
        m_w << w;
        x += w + (fill ? 0 : 2);
    }
    update();
}

void TabBar::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (m_fill) place();
}

QSize TabBar::sizeHint() const {
    const QFontMetrics fm(uiFont(m_px, QFont::DemiBold));
    int w = 0;
    for (const QString& t : m_tabs) w += fm.horizontalAdvance(t) + m_pad;
    return {w + 2 * std::max(0, int(m_tabs.size()) - 1), 38};
}

QRect TabBar::tabRect(int i) const {
    if (i < 0 || i >= m_x.size()) return {};
    return QRect(m_x[i], 0, m_w[i], height());
}

void TabBar::setIndex(int i, bool notify) {
    i = std::clamp(i, 0, int(m_tabs.size()) - 1);
    if (i == m_index) return;
    m_index = i;
    m_tween->to(m_line, i);
    update();
    tellChoice(this, i);
    if (notify) emit changed(i);
}

int TabBar::at(double x) const {
    for (int i = 0; i < m_x.size(); ++i) if (x >= m_x[i] && x < m_x[i] + m_w[i] + 2) return i;
    return -1;
}

void TabBar::mouseMoveEvent(QMouseEvent* e) {
    const int i = at(e->position().x());
    if (i != m_hover) { m_hover = i; update(); }
}

void TabBar::leaveEvent(QEvent*) { m_hover = -1; update(); }

bool TabBar::event(QEvent* e) {
    if (e->type() != QEvent::ToolTip || m_tips.isEmpty()) return QWidget::event(e);
    auto* he = static_cast<QHelpEvent*>(e);
    const int i = at(he->pos().x());
    showTip(this, he->globalPos(), tip(i), i >= 0 ? tabRect(i) : QRect());
    return true;
}

void TabBar::focusInEvent(QFocusEvent* e) {
    m_byKeys = focusedByKeys(e, m_byKeys);
    QWidget::focusInEvent(e);
    tellChoice(this, m_index);
}

void TabBar::mousePressEvent(QMouseEvent* e) {
    m_byKeys = false;
    update();
    const int i = at(e->position().x());
    if (e->button() == Qt::LeftButton && i >= 0) setIndex(i);
}

void TabBar::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Left) setIndex(m_index - 1);
    else if (e->key() == Qt::Key_Right) setIndex(m_index + 1);
    else QWidget::keyPressEvent(e);
}

void TabBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const double base = height() - 1.0;
    const bool compact = inCompactWindow(this);
    p.fillRect(QRectF(0, base, width(), 1), t.border);
    if (hasFocus() && m_byKeys) focusRing(p, QRectF(m_x[m_index], 0, m_w[m_index], base).adjusted(1.5, 3.5, -1.5, -5.5), compact ? 6 : Corner::Thumb);
    for (int i = 0; i < m_tabs.size(); ++i) {
        const double near = std::max(0.0, 1.0 - std::abs(m_line - i));
        const QRectF r(m_x[i], 0, m_w[i], base);
        if (compact && i == m_hover && i != m_index) roundRect(p, r.adjusted(2, 4, -2, -6), 6, t.hover);
        p.setFont(near > 0.5 ? uiFont(m_px, QFont::DemiBold) : m_font);
        p.setPen(mix(i != m_hover ? t.text3 : compact ? t.text2 : t.text, t.text, near));
        p.drawText(r.adjusted(0, 0, 0, -2), Qt::AlignCenter, m_tabs[i]);
    }
    const int lo = std::clamp(int(std::floor(m_line)), 0, int(m_x.size()) - 1);
    const int hi = std::clamp(lo + 1, 0, int(m_x.size()) - 1);
    const double f = m_line - lo;
    const double x = m_x[lo] + (m_x[hi] - m_x[lo]) * f, w = m_w[lo] + (m_w[hi] - m_w[lo]) * f;
    if (compact) {
        p.setPen(Qt::NoPen);
        p.setBrush(t.accent);
        p.drawRoundedRect(QRectF(x + 8, base - 2.5, w - 16, 3), 1.5, 1.5);
        return;
    }
    const double inset = std::min(m_pad / 2.0, w / 4);
    p.fillRect(QRectF(x + inset, base - 1, w - 2 * inset, 2), t.accent);
}

KeyCap::KeyCap(const QString& text, int height, QWidget* parent) : QWidget(parent), m_height(height) {
    setText(text);
}

void KeyCap::setText(const QString& text) {
    m_text = text;
    const QFontMetrics fm(uiFont(m_height / 2, QFont::Medium));
    setFixedSize(std::max(m_height, fm.horizontalAdvance(text) + int(m_height * 0.66)), m_height);
    update();
}

void KeyCap::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    keyCap(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), m_lit ? t.accent : QColor());
    p.setFont(uiFont(m_height / 2, QFont::Medium));
    p.setPen(m_lit ? t.onAccent : t.text);
    p.drawText(QRectF(rect()).adjusted(0, 0, 0, -2), Qt::AlignCenter, m_text);
}

KeyRecorder::KeyRecorder(bool clearable, QWidget* parent) : Interactive(parent), m_clearable(clearable) {
    teachScreenReaders();
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(this, &QAbstractButton::clicked, this, [this] {
        const bool was = m_recording;
        setRecording(!was);
        if (was) emit cancelled();
    });
}

void KeyRecorder::setRecording(bool on) {
    m_recording = on;
    m_live = {};
    if (on) {
        FocusKeeper::lend(this);
        setFocus(Qt::MouseFocusReason);
        grabKeyboard();
    } else {
        releaseKeyboard();
        FocusKeeper::returned(this);
    }
    update();
    tellName(this);
}

bool KeyRecorder::event(QEvent* e) {
    if (m_recording && e->type() == QEvent::ShortcutOverride) {
        e->accept();
        return true;
    }
    return Interactive::event(e);
}

void KeyRecorder::keyPressEvent(QKeyEvent* e) {
    if (!m_recording) { Interactive::keyPressEvent(e); return; }
    if (e->isAutoRepeat()) return;
    if (e->key() == Qt::Key_Escape) { setRecording(false); emit cancelled(); return; }
    if (m_clearable && (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Delete)) {
        setRecording(false);
        emit cleared();
        return;
    }
    const quint32 vk = e->nativeVirtualKey();
    if (m_combos) {
        const int key = e->key();
        const Qt::KeyboardModifiers mods = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
        if (key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_AltGr) {
            m_live = mods;
            update();
            return;
        }
        const int base = (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') ? int(vk) : key;
        setRecording(false);
        emit recordedKeys(QKeySequence(QKeyCombination(mods, Qt::Key(base))));
        return;
    }
    setRecording(false);
    emit recorded(vk);
}

void KeyRecorder::keyReleaseEvent(QKeyEvent* e) {
    if (m_recording && m_combos) {
        m_live = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
        update();
        return;
    }
    Interactive::keyReleaseEvent(e);
}

void KeyRecorder::focusOutEvent(QFocusEvent* e) {
    if (m_recording) { setRecording(false); emit cancelled(); }
    Interactive::focusOutEvent(e);
}

void KeyRecorder::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool compact = inCompactWindow(this);
    const double corner = compact ? 7 : m_brief ? Corner::Key : Corner::Field;
    if (m_recording) roundRect(p, r, corner, withAlpha(t.accent, 0.08), t.accent);
    else if (compact) roundRect(p, r, corner, plainFill(t, m_hover));
    else if (!m_brief) fieldBody(p, r, corner, this, m_hover);
    const QFont f = uiFont(m_slim ? 12 : 13, QFont::Medium);
    p.setFont(f);
    if (m_recording) {
        p.setPen(t.text);
        QString what = m_brief ? QStringLiteral("Key…") : m_slim ? QStringLiteral("Press a key") : QStringLiteral("Press a key…");
        if (m_combos) {
            QStringList held;
            if (m_live & Qt::ControlModifier) held << QStringLiteral("Ctrl");
            if (m_live & Qt::AltModifier) held << QStringLiteral("Alt");
            if (m_live & Qt::ShiftModifier) held << QStringLiteral("Shift");
            if (m_live & Qt::MetaModifier) held << QStringLiteral("Win");
            what = held.isEmpty() ? QStringLiteral("Press the keys…") : held.join(QStringLiteral(" + ")) + QStringLiteral(" + …");
        }
        p.drawText(r, Qt::AlignCenter, what);
        return;
    }
    const QFontMetrics fm(f);
    if (compact) {
        const double wide = std::max(24, fm.horizontalAdvance(m_name) + 14);
        const QRectF cap(8, (height() - 22) / 2.0, wide, 22);
        p.setPen(t.text);
        if (m_brief) {
            p.setFont(uiFont(12, QFont::Medium));
            p.drawText(r.adjusted(4, 0, -4, 0), Qt::AlignCenter, QFontMetrics(p.font()).elidedText(m_name, Qt::ElideRight, width() - 8));
        } else {
            roundRect(p, cap, 5, withAlpha(t.text, t.dark ? 0.09 : 0.07));
            p.setPen(t.text);
            p.drawText(cap, Qt::AlignCenter, m_name);
            p.setPen(mix(t.text3, t.text2, m_hover));
            p.setFont(uiFont(12, QFont::Medium));
            p.drawText(QRectF(cap.right() + 8, 0, width() - cap.right() - 16, height()), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("Change"));
        }
        drawFocus(p, r, corner);
        return;
    }
    if (m_brief) {
        const QRectF key = r.adjusted(0, 1, 0, -1);
        keyCap(p, key, m_hover > 0.01 && t.dark ? mix(mix(t.raised, t.text, 0.07), t.hover, m_hover) : QColor());
        if (m_hover > 0.01) roundRect(p, key, Corner::Key, QColor(), withAlpha(t.text, 0.18 * m_hover));
        p.setFont(uiFont(12, QFont::Medium));
        p.setPen(t.text);
        p.drawText(key.adjusted(4, 0, -4, -2), Qt::AlignCenter, QFontMetrics(p.font()).elidedText(m_name, Qt::ElideRight, width() - 8));
        drawFocus(p, r, Corner::Key);
        return;
    }
    const double side = m_slim ? (m_held ? 38 : 28) : 16;
    if (m_name.isEmpty()) {
        p.setPen(t.text3);
        p.drawText(QRectF(10, 0, width() - side - 10, height()), Qt::AlignVCenter, QStringLiteral("Not set"));
    } else {
        const double capW = std::clamp<double>(fm.horizontalAdvance(m_name) + 14, 24, width() - side - 8);
        const QRectF cap(6.5, (height() - 21) / 2.0 + (m_held ? 1 : 0), capW, m_held ? 20 : 22);
        keyCap(p, cap, m_held ? t.accent : QColor());
        p.setPen(m_held ? t.onAccent : t.text);
        p.drawText(cap.adjusted(0, 0, 0, -2), Qt::AlignCenter, fm.elidedText(m_name, Qt::ElideRight, int(capW) - 8));
    }
    if (m_slim) {
        if (m_held) {
            p.setFont(uiFont(11, QFont::Medium));
            p.setPen(t.text2);
            p.drawText(QRectF(0, 0, width() - 10, height()), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("Held"));
        } else {
            Icons::draw(p, "pen", mix(t.text3, t.text, m_hover), width() - 22, (height() - 13) / 2.0, 13, 1.8);
        }
        drawFocus(p, r, Corner::Field);
        return;
    }
    const QRectF cap(6.5, 0, m_name.isEmpty() ? 60 : fm.horizontalAdvance(m_name) + 14, height());
    p.setPen(mix(t.text3, t.text2, m_hover));
    p.setFont(uiFont(12, QFont::Medium));
    p.drawText(QRectF(cap.right() + 8, 0, width() - cap.right() - 16, height()), Qt::AlignVCenter | Qt::AlignRight,
               QStringLiteral("Change"));
    drawFocus(p, r, Corner::Field);
}

Slider::Slider(int min, int max, int value, int tickEvery, QWidget* parent)
    : QWidget(parent), m_min(min), m_max(max), m_value(std::clamp(value, min, max)), m_tick(std::max(1, tickEvery)) {
    teachScreenReaders();
    setMinimumWidth(120);
    setFixedHeight(24);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
}

void Slider::setRangeLabels(const QString& low, const QString& high, int px) {
    m_low = low;
    m_high = high;
    m_labelPx = px;
    setFixedHeight(low.isEmpty() && high.isEmpty() ? 24 : 24 + px);
    update();
}

void Slider::setValue(int v, bool notify) {
    v = std::clamp(v, m_min, m_max);
    if (v == m_value) return;
    m_value = v;
    update();
    tellValue(this, v);
    if (notify) emit valueChanged(v);
}

void Slider::pick(int v) {
    const int before = m_value;
    setValue(v);
    if (m_value != before) emit committed(m_value);
}

double Slider::trackY() const { return m_low.isEmpty() && m_high.isEmpty() ? height() / 2.0 : 11.0; }

double Slider::xFor(int v) const {
    const double left = side(), right = width() - side();
    return left + (right - left) * double(v - m_min) / double(std::max(1, m_max - m_min));
}

int Slider::valueAt(double x) const {
    const double left = side(), right = width() - side();
    const double t = std::clamp((x - left) / std::max(1.0, right - left), 0.0, 1.0);
    const int v = m_min + qRound(t * (m_max - m_min));
    return m_snap > 1 ? std::clamp(qRound(double(v) / m_snap) * m_snap, m_min, m_max) : v;
}

void Slider::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    m_drag = true;
    setValue(valueAt(e->position().x()));
    update();
}

void Slider::mouseMoveEvent(QMouseEvent* e) {
    if (e->buttons() & Qt::LeftButton) setValue(valueAt(e->position().x()));
}

void Slider::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !m_drag) return;
    m_drag = false;
    update();
    emit committed(m_value);
}

void Slider::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !m_hasDefault) return;
    m_drag = false;
    setValue(m_default);
    emit committed(m_value);
}

void Slider::wheelEvent(QWheelEvent* e) {
    if (!hasFocus()) { e->ignore(); return; }
    const int before = m_value;
    setValue(m_value + (e->angleDelta().y() > 0 ? 1 : -1) * ((e->modifiers() & Qt::ShiftModifier) ? m_tick : 1));
    if (m_value != before) emit committed(m_value);
}

void Slider::keyPressEvent(QKeyEvent* e) {
    const int before = m_value;
    const int big = std::max(m_tick, (m_max - m_min) / 10);
    switch (e->key()) {
    case Qt::Key_Left: case Qt::Key_Down: setValue(m_value - ((e->modifiers() & Qt::ShiftModifier) ? big : 1)); break;
    case Qt::Key_Right: case Qt::Key_Up: setValue(m_value + ((e->modifiers() & Qt::ShiftModifier) ? big : 1)); break;
    case Qt::Key_PageDown: setValue(m_value - big); break;
    case Qt::Key_PageUp: setValue(m_value + big); break;
    case Qt::Key_Home: setValue(m_min); break;
    case Qt::Key_End: setValue(m_max); break;
    default: QWidget::keyPressEvent(e); return;
    }
    if (m_value != before) emit committed(m_value);
}

void Slider::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.4);
    const Palette& t = Theme::p();
    const double cy = trackY();
    const bool plain = plainControls(this), compact = inCompactWindow(this);
    const double half = compact ? 2 : 1.5, corner = compact ? 2 : 1;
    const double edge = m_flush ? 0 : side();
    const QRectF track(edge, cy - half, width() - 2 * edge, 2 * half);
    roundRect(p, track, corner, withAlpha(t.text, (t.dark ? 0.12 : 0.10) + (compact ? 0.0 : 0.02)));
    if (!plain && (m_max - m_min) / m_tick <= 20) {
        const int first = int(std::ceil(double(m_min) / m_tick)) * m_tick;
        for (int v = first; v <= m_max; v += m_tick)
            p.fillRect(QRectF(xFor(v) - 0.5, cy + 5, 1, v == 0 ? 4 : 3), v == 0 ? t.text3 : t.borderHover);
    }
    const int origin = std::clamp(0, m_min, m_max);
    const double a = !m_flush || (origin != m_min && origin != m_max) ? xFor(origin) : origin == m_min ? 0 : width(), b = xFor(m_value);
    if (m_value != origin) roundRect(p, QRectF(std::min(a, b), cy - half, std::abs(b - a), 2 * half), corner, t.accent);
    if (!plain && m_hasDefault && m_default >= m_min && m_default <= m_max) {
        p.setPen(Qt::NoPen);
        p.setBrush(m_value == m_default ? withAlpha(t.text3, 0.6) : t.text3);
        p.drawRoundedRect(QRectF(xFor(m_default) - 1, cy - 6, 2, 12), 1, 1);
    }
    if (!m_low.isEmpty() || !m_high.isEmpty()) {
        p.setFont(uiFont(m_labelPx));
        p.setPen(t.text3);
        const double tall = m_labelPx + 4, in = m_flush ? 0 : 2;
        p.drawText(QRectF(in, cy + 8, width() / 2.0, tall), Qt::AlignLeft | Qt::AlignVCenter, m_low);
        p.drawText(QRectF(width() / 2.0, cy + 8, width() / 2.0 - in, tall), Qt::AlignRight | Qt::AlignVCenter, m_high);
    }
    if (compact) {
        if (m_hover || m_drag || hasFocus()) {
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.accent, m_drag ? 0.24 : 0.14));
            p.drawEllipse(QPointF(b, cy), m_drag ? 12 : 11, m_drag ? 12 : 11);
        }
        p.setPen(QPen(hasFocus() ? t.accent : withAlpha(Qt::black, t.dark ? 0.5 : 0.22), hasFocus() ? 1.6 : 1));
        QLinearGradient knob(0, cy - 7, 0, cy + 7);
        knob.setColorAt(0, Qt::white);
        knob.setColorAt(1, t.dark ? QColor("#D6D8DD") : QColor("#F1F1F3"));
        p.setBrush(knob);
        p.drawEllipse(QPointF(b, cy), 7, 7);
        return;
    }
    const QRectF cap(b - 5, cy - 8, 10, 16);
    if (m_hover || m_drag || hasFocus()) {
        const QRectF glow = cap.adjusted(-3, -3, 3, 3).intersected(QRectF(rect()));
        roundRect(p, glow, Corner::Row, withAlpha(t.accent, m_drag ? 0.26 : 0.15));
    }
    faderCap(p, cap, hasFocus());
}

namespace {
class NumberSpin : public QSpinBox {
public:
    void setDecimals(int d) { m_decimals = d; setSuffix(suffix()); }
    void setSigned(bool on) { m_signed = on; setSuffix(suffix()); }
protected:
    QString textFromValue(int v) const override { return m_signed && v > 0 ? QStringLiteral("+") + QSpinBox::textFromValue(v) : m_decimals ? locale().toString(v / std::pow(10.0, m_decimals), 'f', m_decimals) : QSpinBox::textFromValue(v); }
    int valueFromText(const QString& text) const override { return m_decimals ? int(std::lround(number(text) * std::pow(10.0, m_decimals))) : QSpinBox::valueFromText(text); }
    QValidator::State validate(QString& text, int& pos) const override {
        if (!m_decimals) return QSpinBox::validate(text, pos);
        bool ok = false;
        const double v = number(text, &ok) * std::pow(10.0, m_decimals);
        if (ok) return v >= minimum() - 0.5 && v <= maximum() + 0.5 ? QValidator::Acceptable : QValidator::Intermediate;
        const QString s = bare(text);
        return s.isEmpty() || s == u"-" || s == u"." || s == u"," || s == u"-." || s == u"-," ? QValidator::Intermediate : QValidator::Invalid;
    }
private:
    bool m_signed = false;
    QString bare(QString s) const {
        if (!suffix().isEmpty() && s.endsWith(suffix())) s.chop(suffix().size());
        return s.trimmed().replace(QChar(0x2212), u'-');
    }
    double number(const QString& text, bool* ok = nullptr) const {
        return bare(text).replace(u',', u'.').toDouble(ok);
    }
    int m_decimals = 0;
};
}

NumberField::NumberField(int min, int max, int value, const QString& suffix, int step, QWidget* parent) : QWidget(parent) {
    setFixedHeight(32);
    setFixedWidth(126);
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(3, 3, 3, 3);
    h->setSpacing(0);
    m_down = new IconButton("minus", QStringLiteral("Less (Shift: ten steps)"), 26, 13);
    m_up = new IconButton("plus", QStringLiteral("More (Shift: ten steps)"), 26, 13);
    m_down->setFocusPolicy(Qt::NoFocus);
    m_up->setFocusPolicy(Qt::NoFocus);
    m_down->setAutoRepeat(true);
    m_up->setAutoRepeat(true);
    m_down->setAutoRepeatDelay(380);
    m_up->setAutoRepeatDelay(380);
    m_spin = new NumberSpin;
    m_spin->setRange(min, max);
    m_spin->setValue(std::clamp(value, min, max));
    m_spin->setSuffix(suffix);
    m_spin->setSingleStep(std::max(1, step));
    m_spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_spin->setAlignment(Qt::AlignCenter);
    m_spin->setFrame(false);
    m_spin->setKeyboardTracking(false);
    m_spin->setCorrectionMode(QAbstractSpinBox::CorrectToNearestValue);
    m_spin->setStyleSheet(QStringLiteral("QSpinBox { border: none; background: transparent; padding: 0 2px; min-height: 0; }"));
    m_spin->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_spin->setFixedHeight(26);
    m_spin->installEventFilter(this);
    h->addWidget(m_down);
    h->addWidget(m_spin, 1);
    h->addWidget(m_up);
    connect(m_down, &QAbstractButton::clicked, this, [this] { stepBy(-1); });
    connect(m_up, &QAbstractButton::clicked, this, [this] { stepBy(1); });
    connect(m_spin, &QSpinBox::valueChanged, this, [this](int v) { syncButtons(); emit valueChanged(v); });
    setToolTip(QStringLiteral("From %1 to %2%3: type a value, or use − and +").arg(min).arg(max).arg(suffix));
    syncButtons();
}

int NumberField::value() const { return m_spin->value(); }

void NumberField::setValue(int v, bool notify) {
    const bool b = m_spin->blockSignals(!notify);
    m_spin->setValue(v);
    m_spin->blockSignals(b);
    syncButtons();
}

void NumberField::setRange(int min, int max) {
    const bool b = m_spin->blockSignals(true);
    m_spin->setRange(min, max);
    m_spin->blockSignals(b);
    syncButtons();
}

void NumberField::setStep(int step) { m_spin->setSingleStep(std::max(1, step)); }
void NumberField::setSpecialValueText(const QString& text) { m_spin->setSpecialValueText(text); }

void NumberField::setDecimals(int decimals) {
    static_cast<NumberSpin*>(m_spin)->setDecimals(decimals);
    const double one = std::pow(10.0, decimals);
    setToolTip(QStringLiteral("From %1 to %2%3: type a value, or use − and +").arg(locale().toString(m_spin->minimum() / one), locale().toString(m_spin->maximum() / one), m_spin->suffix()));
}

void NumberField::setSigned(bool on) { static_cast<NumberSpin*>(m_spin)->setSigned(on); }

void NumberField::setValueOnly() {
    m_valueOnly = true;
    m_down->hide();
    m_up->hide();
    m_spin->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout()->setContentsMargins(6, 0, 0, 0);
    const QFontMetrics fm(uiFont(13, QFont::Medium));
    m_spin->setFont(uiFont(13, QFont::Medium));
    m_spin->setFixedHeight(24);
    const QString sample = m_spin->prefix() + QString::number(m_spin->maximum()) + m_spin->suffix();
    setFixedSize(std::max(fm.horizontalAdvance(sample), fm.horizontalAdvance(m_spin->specialValueText())) + 20, 24);
    setAttribute(Qt::WA_Hover);
    setToolTip(QStringLiteral("Click to type a value, from %1 to %2%3").arg(m_spin->minimum()).arg(m_spin->maximum()).arg(m_spin->suffix()));
}

void NumberField::setFlush() {
    m_flush = true;
    m_spin->setStyleSheet(QStringLiteral("QSpinBox { border: none; background: transparent; padding: 0; min-height: 0; }"));
    if (auto* text = m_spin->findChild<QLineEdit*>()) {
        text->setTextMargins(0, 0, -2, 0);
        connect(text, &QLineEdit::textChanged, this, qOverload<>(&QWidget::update));
    }
}

void NumberField::stepBy(int steps) {
    if (QApplication::keyboardModifiers() & Qt::ShiftModifier) steps *= 10;
    m_spin->stepBy(steps);
}

void NumberField::syncButtons() {
    m_down->setEnabled(isEnabled() && m_spin->value() > m_spin->minimum());
    m_up->setEnabled(isEnabled() && m_spin->value() < m_spin->maximum());
}

bool NumberField::eventFilter(QObject* o, QEvent* e) {
    if (o == m_spin && (e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut)) {
        m_focus = e->type() == QEvent::FocusIn;
        update();
    }
    return QWidget::eventFilter(o, e);
}

void NumberField::changeEvent(QEvent* e) {
    QWidget::changeEvent(e);
    if (e->type() == QEvent::EnabledChange) { syncButtons(); update(); }
}

void NumberField::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.45);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (m_flush) {
        const double wide = std::min<double>(width(), QFontMetricsF(m_spin->font()).horizontalAdvance(m_spin->text()));
        if (m_focus || underMouse()) p.fillRect(QRectF(width() - wide, height() - 2, wide, 1), m_focus ? t.accent : t.text3);
        return;
    }
    if (m_valueOnly) {
        if (m_focus || underMouse()) roundRect(p, r, cornerFor(this, Corner::Field, 6), plainFill(t));
        return;
    }
    const QColor line = m_focus ? withAlpha(t.accent, 0.55) : QColor();
    const double corner = cornerFor(this, Corner::Field, 7);
    if (plainControls(this)) roundRect(p, r, corner, plainFill(t), line);
    else fieldBody(p, r, corner, this, 0, line);
}

ValueControl::ValueControl(int min, int max, int value, int defaultValue, const QString& suffix, int sliderMin, int sliderMax, int step,
                           QWidget* parent)
    : QWidget(parent), m_last(std::clamp(value, min, max)) {
    const int lo = sliderMin == INT_MIN ? min : std::max(min, sliderMin);
    const int hi = sliderMax == INT_MIN ? max : std::min(max, sliderMax);
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(12);
    m_slider = new Slider(lo, hi, std::clamp(value, lo, hi), std::max(1, step));
    m_slider->setDefaultValue(std::clamp(defaultValue, lo, hi));
    m_slider->setRangeLabels(QStringLiteral("%1%2").arg(lo).arg(suffix), QStringLiteral("%1%2%3").arg(hi).arg(suffix).arg(hi < max ? "+" : ""));
    m_slider->setMinimumWidth(100);
    m_slider->setToolTip(QStringLiteral("Drag, or use the arrow keys (Shift: bigger steps). Double-click: back to the default, %1%2").arg(defaultValue).arg(suffix));
    m_field = new NumberField(min, max, m_last, suffix, step);
    h->addWidget(m_slider, 1, Qt::AlignTop);
    h->addWidget(m_field, 0, Qt::AlignTop);
    setMaximumWidth(330);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    connect(m_slider, &Slider::valueChanged, this, [this](int v) { m_field->setValue(v, false); });
    connect(m_slider, &Slider::committed, this, [this](int v) { emitIfNew(v); });
    connect(m_field, &NumberField::valueChanged, this, [this](int v) {
        m_slider->setValue(v, false);
        emitIfNew(v);
    });
}

QSize ValueControl::sizeHint() const { return {330, QWidget::sizeHint().height()}; }

void ValueControl::setHeading(QWidget* heading) {
    delete layout();
    auto* g = new QGridLayout(this);
    g->setContentsMargins(0, 0, 0, 0);
    g->setHorizontalSpacing(10);
    g->setVerticalSpacing(4);
    g->setColumnStretch(0, 1);
    m_field->setValueOnly();
    m_slider->setRangeLabels({}, {});
    m_slider->setMinimumWidth(60);
    g->addWidget(heading, 0, 0);
    g->addWidget(m_field, 0, 1, Qt::AlignTop | Qt::AlignRight);
    g->addWidget(m_slider, 1, 0, 1, 2);
    setMaximumWidth(QWIDGETSIZE_MAX);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
}

void ValueControl::setFlush() {
    m_slider->setFlush();
    m_field->setFlush();
}

int ValueControl::value() const { return m_field->value(); }

void ValueControl::setValue(int v, bool notify) {
    m_field->setValue(v, false);
    m_slider->setValue(v, false);
    if (notify) emitIfNew(m_field->value());
    else m_last = m_field->value();
}

void ValueControl::setSpecialValueText(const QString& text) { m_field->setSpecialValueText(text); }

void ValueControl::emitIfNew(int v) {
    if (v == m_last) return;
    m_last = v;
    emit valueChanged(v);
}

SliderField::SliderField(int min, int max, int value, int defaultValue, const QString& suffix, int tickEvery, QWidget* parent)
    : QWidget(parent), m_last(std::clamp(value, min, max)) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(10);
    m_slider = new Slider(min, max, m_last, tickEvery);
    m_slider->setMinimumWidth(84);
    m_slider->setDefaultValue(std::clamp(defaultValue, min, max));
    m_spin = new NumberSpin;
    m_spin->setRange(min, max);
    m_spin->setValue(m_last);
    m_spin->setSuffix(suffix);
    m_spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_spin->setCorrectionMode(QAbstractSpinBox::CorrectToNearestValue);
    m_spin->setKeyboardTracking(false);
    m_spin->setAlignment(Qt::AlignCenter);
    m_spin->setFont(uiFont(13, QFont::Medium));
    fitSpin();
    h->addWidget(m_slider, 1);
    h->addWidget(m_spin);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_pace = new Pacer(this, [this] { tell(m_slider->value()); }, 60);
    connect(m_slider, &Slider::valueChanged, this, [this](int v) {
        display(v);
        m_pace->ask();
    });
    connect(m_slider, &Slider::committed, m_pace, &Pacer::settle);
    connect(m_spin, &QSpinBox::valueChanged, this, [this](int v) {
        m_slider->setValue(v, false);
        tell(v);
    });
}

int SliderField::value() const { return m_spin->value(); }

void SliderField::setValue(int v, bool notify) {
    v = std::clamp(v, m_spin->minimum(), m_spin->maximum());
    if (!notify && v == m_last) return;
    m_slider->setValue(v, false);
    display(v);
    if (notify) tell(v);
    else m_last = v;
}

void SliderField::setDecimals(int decimals) {
    static_cast<NumberSpin*>(m_spin)->setDecimals(decimals);
    fitSpin();
}

void SliderField::setTip(const QString& tip) {
    for (QWidget* w : {static_cast<QWidget*>(this), static_cast<QWidget*>(m_slider), static_cast<QWidget*>(m_spin)}) w->setToolTip(tip);
}

void SliderField::setStepButtons(int step, const QString& less, const QString& more) {
    auto* row = static_cast<QHBoxLayout*>(layout());
    auto* down = new IconButton("minus", less, 28, 14);
    auto* up = new IconButton("plus", more, 28, 14);
    connect(down, &QAbstractButton::clicked, this, [this, step] { m_spin->setValue(m_spin->value() - step); });
    connect(up, &QAbstractButton::clicked, this, [this, step] { m_spin->setValue(m_spin->value() + step); });
    row->insertWidget(0, down);
    row->insertWidget(2, up);
    row->setSpacing(6);
    m_spin->setSingleStep(step);
}

void SliderField::setPlainValue() {
    m_spin->setStyleSheet(QStringLiteral("QSpinBox { border: none; background: transparent; padding: 0; min-height: 0; }"));
    m_spin->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_spin->setReadOnly(true);
    m_spin->setFocusPolicy(Qt::NoFocus);
    m_spin->setAttribute(Qt::WA_TransparentForMouseEvents);
}

void SliderField::display(int v) {
    const bool b = m_spin->blockSignals(true);
    m_spin->setValue(v);
    m_spin->blockSignals(b);
}

void SliderField::tell(int v) {
    if (v == m_last) return;
    m_last = v;
    emit valueChanged(v);
}

void SliderField::fitSpin() {
    const QFontMetrics fm(m_spin->font());
    const int shown = m_spin->value();
    int wide = 0;
    const bool b = m_spin->blockSignals(true);
    for (int v : {m_spin->minimum(), m_spin->maximum()}) {
        m_spin->setValue(v);
        wide = std::max(wide, fm.horizontalAdvance(m_spin->text()));
    }
    m_spin->setValue(shown);
    m_spin->blockSignals(b);
    m_spin->setFixedWidth(std::max(52, wide + 26));
}

namespace {
class SignedSpinBox : public QSpinBox {
public:
    using QSpinBox::QSpinBox;
protected:
    QString textFromValue(int v) const override { return v > 0 ? QStringLiteral("+%1").arg(v) : QString::number(v); }
    int valueFromText(const QString& text) const override { QString t = text; t.remove('+'); return t.toInt(); }
    QValidator::State validate(QString& input, int& pos) const override {
        QString t = input.trimmed();
        if (t.isEmpty() || t == "+" || t == "-") return QValidator::Intermediate;
        QString digits = t;
        if (digits.startsWith('+')) digits.remove(0, 1);
        bool ok = false;
        const int v = digits.toInt(&ok);
        if (!ok) return QValidator::Invalid;
        if (v < minimum() || v > maximum()) return QValidator::Intermediate;
        Q_UNUSED(pos);
        return QValidator::Acceptable;
    }
};
}

RangeControl::RangeControl(int min, int max, int value, int tickEvery, QWidget* parent) : QWidget(parent) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(12);
    m_slider = new Slider(min, max, value, tickEvery);
    m_slider->setMinimumWidth(60);
    m_field = new SignedSpinBox;
    m_field->setRange(min, max);
    m_field->setValue(value);
    m_field->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_field->setCorrectionMode(QAbstractSpinBox::CorrectToNearestValue);
    m_field->setAlignment(Qt::AlignCenter);
    m_field->setFixedWidth(58);
    m_field->setFont(uiFont(13, QFont::Medium));
    h->addWidget(m_slider, 1);
    h->addWidget(m_field);
    connect(m_slider, &Slider::valueChanged, this, [this](int v) {
        const bool b = m_field->blockSignals(true);
        m_field->setValue(v);
        m_field->blockSignals(b);
        emit valueChanged(v);
    });
    connect(m_field, &QSpinBox::valueChanged, this, [this](int v) {
        m_slider->setValue(v, false);
        emit valueChanged(v);
    });
}

int RangeControl::value() const { return m_slider->value(); }

void RangeControl::setValue(int v) {
    m_slider->setValue(v, false);
    const bool b = m_field->blockSignals(true);
    m_field->setValue(v);
    m_field->blockSignals(b);
}

Chip::Chip(const QString& text, const QString& icon, QWidget* parent) : Interactive(parent), m_icon(icon) {
    setText(text);
    setAccessibleName(text);
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(30);
}

QSize Chip::sizeHint() const {
    return {int(QFontMetrics(uiFont(13, QFont::Medium)).horizontalAdvance(text())) + (m_icon.isEmpty() ? 24 : 42), 30};
}

void Chip::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bool on = isChecked();
    buttonBody(p, r, Corner::Row, on ? t.accent : mix(t.panel, t.hover, m_hover), on ? t.accent : mix(t.border, t.borderStrong, m_hover), m_hover, on ? t.onAccent : QColor());
    drawFocus(p, r, Corner::Row, on ? t.accent : QColor());
    double x = 12;
    if (!m_icon.isEmpty()) {
        Icons::draw(p, m_icon, on ? t.onAccent : mix(t.text3, t.text, m_hover), 10, (height() - 15) / 2.0, 15);
        x = 31;
    }
    p.setFont(uiFont(13, QFont::Medium));
    p.setPen(on ? t.onAccent : t.text);
    p.drawText(r.adjusted(x, 0, -12, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
}

LogoMark::LogoMark(int size, QWidget* parent) : QWidget(parent) { setFixedSize(size, size); }

void LogoMark::paintEvent(QPaintEvent*) {
    QPainter p(this);
    Logo::draw(p, rect(), Theme::p().accent);
}

ChipFlow::ChipFlow(QWidget* parent) : QWidget(parent) {
    QSizePolicy sp(QSizePolicy::Preferred, QSizePolicy::Preferred);
    sp.setHeightForWidth(true);
    setSizePolicy(sp);
}

void ChipFlow::add(QWidget* w) {
    const bool hidden = w->isHidden() && w->testAttribute(Qt::WA_WState_ExplicitShowHide);
    w->setParent(this);
    if (!hidden) w->show();
    w->installEventFilter(this);
    m_items << w;
    updateGeometry();
}

bool ChipFlow::event(QEvent* e) {
    if (e->type() == QEvent::LayoutRequest) {
        arrange(width(), true);
        updateGeometry();
        return true;
    }
    return QWidget::event(e);
}

bool ChipFlow::eventFilter(QObject* o, QEvent* e) {
    if ((e->type() == QEvent::Show || e->type() == QEvent::Hide || e->type() == QEvent::LayoutRequest) && m_items.contains(static_cast<QWidget*>(o))) {
        updateGeometry();
        arrange(width(), true);
    }
    return QWidget::eventFilter(o, e);
}

QSize ChipFlow::sizeHint() const {
    if (!m_oneRow) return {600, arrange(600, false)};
    int wide = 0;
    for (QWidget* w : m_items)
        if (!w->isHidden()) wide += (wide ? m_hSpacing : 0) + w->sizeHint().expandedTo(w->minimumSize()).width();
    return {wide, arrange(wide, false)};
}

QSize ChipFlow::minimumSizeHint() const {
    int widest = 0;
    for (QWidget* w : m_items) if (!w->isHidden()) widest = std::max(widest, w->sizeHint().expandedTo(w->minimumSize()).width());
    return {widest, arrange(m_atWidth ? std::max(widest, width()) : widest, false)};
}

void ChipFlow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    const int tall = arrange(width(), true);
    if (m_atWidth && std::exchange(m_leastTall, tall) != tall) updateGeometry();
}

int ChipFlow::arrange(int width, bool apply) const {
    int x = 0, y = 0, rowH = 0;
    QVector<QPair<QWidget*, QRect>> row;
    auto endRow = [&] {
        if (m_lastRight && !row.isEmpty() && row.last().first == m_items.last()) row.last().second.moveLeft(std::max(row.last().second.left(), width - row.last().second.width()));
        if (apply) for (const auto& i : row) i.first->setGeometry(i.second.translated(0, (rowH - i.second.height()) / 2));
        row.clear();
    };
    for (QWidget* w : m_items) {
        if (w->isHidden()) continue;
        const QSize sz = w->sizeHint().expandedTo(w->minimumSize());
        if (x > 0 && x + sz.width() > width) { endRow(); x = 0; y += rowH + m_vSpacing; rowH = 0; }
        row.append({w, QRect(QPoint(x, y), sz)});
        x += sz.width() + m_hSpacing;
        rowH = std::max(rowH, sz.height());
    }
    endRow();
    return y + rowH;
}
