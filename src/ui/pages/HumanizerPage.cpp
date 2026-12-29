#include "Pages.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Humanizer.h"
#include "core/Paths.h"
#include "core/PlaybackHistory.h"
#include "core/SheetDocument.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Access.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/VelocityPanel.h"
#include "core/Velocity.h"
#include "ui/library/LibraryWidgets.h"

#include <QFileDialog>
#include <QHash>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPainter>
#include <QPointer>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <cmath>
#include <algorithm>

namespace {
using Rule = HumanizerRule;
const QString kSample = QStringLiteral("t y u [tu] i o | {tuo} p [sf] - a s d");

class ModeTab : public Interactive {
public:
    ModeTab(const QString& icon, const QString& title, const QString& text, const QString& tip) : m_icon(icon), m_text(text) {
        setText(title);
        setAccessibleName(title);
        setAccessibleDescription(tip);
        setToolTip(tip);
        setCheckable(true);
        setAutoExclusive(true);
        setFixedHeight(58);
        setMinimumWidth(92);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        connect(this, &QAbstractButton::toggled, this, qOverload<>(&QWidget::update));
    }
    QSize sizeHint() const override { return {280, 58}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const bool on = isChecked();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -1.0);
        QPainterPath surface;
        surface.moveTo(r.left(), r.bottom());
        surface.lineTo(r.left(), r.top() + 10);
        surface.quadTo(r.left(), r.top(), r.left() + 10, r.top());
        surface.lineTo(r.right() - 10, r.top());
        surface.quadTo(r.right(), r.top(), r.right(), r.top() + 10);
        surface.lineTo(r.right(), r.bottom());
        const QColor fill = on ? withAlpha(t.accent, 0.07) : withAlpha(t.hover, 0.85 * m_hover);
        if (fill.alpha() > 0) p.fillPath(surface, fill);
        drawFocus(p, r.adjusted(2, 2, -2, -4), 8);
        const double iconSize = 18;
        const QColor iconInk = on ? t.accent : mix(t.text3, t.text, m_hover);
        const QColor ink = on ? t.text : mix(t.text2, t.text, m_hover);
        if (width() < 150) {
            Icons::draw(p, m_icon, iconInk, (width() - iconSize) / 2, 9, iconSize, 1.7);
            p.setFont(uiFont(13, QFont::DemiBold));
            p.setPen(ink);
            p.drawText(QRectF(6, 30, width() - 12, 20), Qt::AlignCenter, QFontMetrics(p.font()).elidedText(text(), Qt::ElideRight, width() - 12));
            const QRectF line(6, height() - 3, width() - 12, 3);
            if (on) roundRect(p, line, 1.5, t.accent);
            else if (m_hover > 0.01) roundRect(p, line, 1.5, withAlpha(t.borderStrong, m_hover));
            return;
        }
        Icons::draw(p, m_icon, iconInk, 16, (height() - iconSize) / 2 - 1, iconSize, 1.7);
        const double x = 16 + iconSize + 14, w = width() - x - 14;
        p.setFont(uiFont(14, QFont::DemiBold));
        p.setPen(ink);
        p.drawText(QRectF(x, 9, w, 20), Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(text(), Qt::ElideRight, int(w)));
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(x, 29, w, 18), Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(m_text, Qt::ElideRight, int(w)));
        const QRectF line(6, height() - 3, width() - 12, 3);
        if (on) roundRect(p, line, 1.5, t.accent);
        else if (m_hover > 0.01) roundRect(p, line, 1.5, withAlpha(t.borderStrong, m_hover));
    }
private:
    QString m_icon, m_text;
};

class TabStrip : public QWidget {
public:
    TabStrip() {
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(4);
    }
    void add(QWidget* tab) { static_cast<QHBoxLayout*>(layout())->addWidget(tab, 1); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(QRectF(0, height() - 1, width(), 1), Theme::p().border);
    }
};

class PatternField : public QWidget {
public:
    std::function<void(const DelayPattern&)> changed;
    PatternField(const DelayPattern& value, const QString& placeholder) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(3);
        m_edit = new QLineEdit(value.toString());
        m_edit->setPlaceholderText(placeholder);
        m_edit->setFixedWidth(kWidth);
        m_error = makeLabel("", 11, QFont::Normal, "1", true);
        m_error->setObjectName("patternError");
        m_error->setFixedWidth(kWidth);
        v->addWidget(m_edit);
        v->addWidget(m_error);
        m_error->hide();
        connect(m_edit, &QLineEdit::textEdited, this, [this](const QString& text) {
            DelayPattern p;
            QString err;
            int pos = 0;
            const bool ok = DelayPattern::parse(text, &p, &err, &pos);
            m_edit->setProperty("invalid", !ok);
            m_edit->style()->unpolish(m_edit);
            m_edit->style()->polish(m_edit);
            if (!ok) {
                m_error->setText(err);
                m_error->setFixedHeight(m_error->heightForWidth(kWidth));
                m_error->show();
                updateGeometry();
                return;
            }
            m_error->hide();
            updateGeometry();
            if (changed) changed(p);
        });
    }
    QLineEdit* edit() const { return m_edit; }
private:
    static constexpr int kWidth = 220;
    QLineEdit* m_edit;
    QLabel* m_error;
};

class RulesEditor : public QWidget {
public:
    std::function<void(const QVector<Rule>&)> changed;
    RulesEditor(const QVector<Rule>& rules, QVector<Rule::Target> targets) : m_rules(rules), m_targets(std::move(targets)) {
        m_box = new QVBoxLayout(this);
        m_box->setContentsMargins(0, 0, 0, 0);
        m_box->setSpacing(6);
        rebuild();
    }
private:
    void emitChange() { if (changed) changed(m_rules); }
    void rebuild() {
        Library::clearLayout(m_box);
        if (m_rules.isEmpty()) m_box->addWidget(makeLabel("No rules. Rules adjust timing only where their condition is met.", 12, QFont::Normal, "3", true));
        for (int i = 0; i < m_rules.size(); ++i) {
            const Rule r = m_rules[i];
            auto* line = new QHBoxLayout;
            line->setSpacing(6);
            auto* on = new Toggle(r.enabled);
            on->setToolTip("Use this rule");
            on->setAccessibleName(QStringLiteral("Use rule %1").arg(i + 1));
            connect(on, &QAbstractButton::toggled, this, [this, i](bool v) { m_rules[i].enabled = v; emitChange(); });
            line->addWidget(on);
            line->addWidget(makeLabel("When it's", 12, QFont::Normal, "3"));
            auto* when = new Dropdown(Rule::whenNames(), Rule::whenNames().value(int(r.when)));
            when->setAccessibleName(QStringLiteral("Rule %1: when it's").arg(i + 1));
            connect(when, &Dropdown::changed, this, [this, i, when] { m_rules[i].when = Rule::When(when->currentIndex()); emitChange(); rebuildLater(); });
            line->addWidget(when);
            if (Rule::needsParam(r.when)) {
                const bool pitch = r.when == Rule::When::Above || r.when == Rule::When::Below;
                auto* param = new NumberField(pitch ? 0 : r.when == Rule::When::EveryNth ? 1 : 0, pitch ? Notation::keyCount() - 1 : 100000,
                                              r.param, r.when == Rule::When::LongGap ? " ms" : "", r.when == Rule::When::LongGap ? 50 : 1);
                if (pitch) param->setToolTip(QStringLiteral("Pitch: 0 = C2, 24 = C4, 60 = C7 (now %1)").arg(Notation::noteName(r.param)));
                nameControl(param, QStringLiteral("Rule %1: how many").arg(i + 1));
                connect(param, &NumberField::valueChanged, this, [this, i](int v) { m_rules[i].param = v; emitChange(); });
                line->addWidget(param);
            }
            auto* act = new Dropdown(Rule::doNames(), Rule::doNames().value(int(r.action)));
            act->setAccessibleName(QStringLiteral("Rule %1: what to do").arg(i + 1));
            connect(act, &Dropdown::changed, this, [this, i, act] { m_rules[i].action = Rule::Do(act->currentIndex()); emitChange(); rebuildLater(); });
            line->addWidget(act);
            auto* value = new NumberField(-10000, 10000, r.value, r.action == Rule::Do::Scale ? "%" : " ms", 5);
            nameControl(value, QStringLiteral("Rule %1: how much").arg(i + 1));
            connect(value, &NumberField::valueChanged, this, [this, i](int v) { m_rules[i].value = v; emitChange(); });
            line->addWidget(value);
            QStringList targetNames;
            for (auto tg : m_targets) targetNames << Rule::targetNames().value(int(tg));
            auto* target = new Dropdown(targetNames, Rule::targetNames().value(int(r.target)));
            target->setAccessibleName(QStringLiteral("Rule %1: what it changes").arg(i + 1));
            connect(target, &Dropdown::changed, this, [this, i, target] { m_rules[i].target = m_targets.value(target->currentIndex()); emitChange(); });
            line->addWidget(target, 1);
            auto* del = new IconButton("x", "Remove rule", 28, 14);
            connect(del, &QAbstractButton::clicked, this, [this, i] { m_rules.removeAt(i); emitChange(); rebuildLater(); });
            line->addWidget(del);
            m_box->addLayout(line);
        }
        auto* add = new Button("Add rule", "plus", Button::Ghost, true);
        connect(add, &QAbstractButton::clicked, this, [this] {
            Rule r;
            r.target = m_targets.first();
            r.value = 20;
            m_rules << r;
            emitChange();
            rebuildLater();
        });
        m_box->addWidget(add, 0, Qt::AlignLeft);
    }
    void rebuildLater() { QTimer::singleShot(0, this, [this] { rebuild(); }); }
    QVector<Rule> m_rules;
    QVector<Rule::Target> m_targets;
    QVBoxLayout* m_box;
};

class PressPreview : public QWidget {
public:
    PressPreview() { setMinimumHeight(150); }
    void setPlan(const Timing::Plan& plan, const Notation::Sheet& sheet) {
        m_rows.clear();
        int single = -1, chord = -1, run = -1;
        for (int i = 0; i < sheet.events.size() && i < plan.notes.size(); ++i) {
            const auto& e = sheet.events[i];
            if (e.run && run < 0) run = i;
            else if (!e.run && e.steps.value(0).keys.size() > 1 && chord < 0) chord = i;
            else if (!e.run && e.steps.value(0).keys.size() == 1 && single < 0) single = i;
        }
        for (int i : {single, chord, run}) {
            if (i < 0) continue;
            Row r;
            r.label = QStringLiteral("%1  (note %2)").arg(plan.notes[i].display).arg(i + 1);
            const auto& perf = plan.notes[i].manual;
            for (int s = 0; s < sheet.events[i].steps.size(); ++s)
                for (int k = 0; k < sheet.events[i].steps[s].keys.size(); ++k)
                    r.hits << QPair<int, QChar>(perf.pressMs + perf.stepOffsetMs.value(s) + perf.keyOffsetMs.value(s).value(k), sheet.events[i].steps[s].keys[k]);
            m_rows << r;
        }
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        int maxMs = 100;
        for (const auto& r : m_rows) for (const auto& h : r.hits) maxMs = std::max(maxMs, h.first);
        maxMs = int(std::ceil(maxMs * 1.15 / 50.0) * 50);
        const double left = width() < 420 ? 116 : 150, right = width() - 16;
        auto x = [&](int ms) { return left + (right - left) * ms / maxMs; };
        p.setFont(uiFont(11));
        int step = std::max(50, maxMs / 6 / 50 * 50);
        while (x(step) - x(0) < 46 && step < maxMs) step += 50;
        for (int ms = 0; ms <= maxMs; ms += step) {
            p.setPen(t.border);
            p.drawLine(QPointF(x(ms), 6), QPointF(x(ms), height() - 18));
            p.setPen(t.text3);
            p.drawText(QRectF(x(ms) - 30, height() - 16, 60, 14), Qt::AlignCenter, QStringLiteral("%1 ms").arg(ms));
        }
        const double rowH = std::min(40.0, double(height() - 28) / double(std::max<qsizetype>(1, m_rows.size())));
        for (int i = 0; i < m_rows.size(); ++i) {
            const double y = 8 + i * rowH + rowH / 2;
            p.setPen(t.text2);
            p.setFont(uiFont(12, QFont::Medium));
            p.drawText(QRectF(0, y - 10, left - 10, 20), Qt::AlignVCenter | Qt::AlignLeft, m_rows[i].label);
            p.setPen(QPen(t.text3, 1.2, Qt::DashLine));
            p.drawLine(QPointF(x(0), y - 9), QPointF(x(0), y + 9));
            for (const auto& [ms, key] : m_rows[i].hits) {
                const QRectF chip(x(ms) - 9, y - 9, 18, 18);
                roundRect(p, chip, Corner::Tag, withAlpha(t.accent, 0.14), t.accent);
                p.setPen(t.text);
                p.setFont(uiFont(11, QFont::DemiBold));
                p.drawText(chip, Qt::AlignCenter, QString(key));
            }
        }
        if (m_rows.isEmpty()) {
            p.setPen(t.text3);
            p.drawText(rect(), Qt::AlignCenter, "Nothing to preview");
        }
    }
private:
    struct Row { QString label; QVector<QPair<int, QChar>> hits; };
    QVector<Row> m_rows;
};

class CurveEditor : public QWidget {
public:
    std::function<void(const QVector<QPoint>&)> changed;
    CurveEditor() { setMinimumHeight(150); setMouseTracking(true); setCursor(Qt::CrossCursor); }
    void setCurve(const QVector<QPoint>& c) { m_points = c; update(); }
    QVector<QPoint> curve() const { return m_points; }
protected:
    QRectF plot() const { return QRectF(44, 10, width() - 56, height() - 34); }
    double yFor(double v) const { const QRectF r = plot(); return r.bottom() - (std::clamp(v, kLo, kHi) - kLo) / (kHi - kLo) * r.height(); }
    double vFor(double y) const { const QRectF r = plot(); return kLo + (r.bottom() - y) / r.height() * (kHi - kLo); }
    double xFor(int x) const { return plot().left() + plot().width() * x / 100.0; }
    int pointAt(const QPointF& p) const {
        for (int i = 0; i < m_points.size(); ++i)
            if (QLineF(p, QPointF(xFor(m_points[i].x()), yFor(m_points[i].y()))).length() <= 8) return i;
        return -1;
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF r = plot();
        p.setFont(uiFont(10));
        for (int v : {50, 75, 100, 125, 150, 200}) {
            const double y = yFor(v);
            p.setPen(QPen(v == 100 ? t.borderStrong : withAlpha(t.border, 0.8), 1, v == 100 ? Qt::SolidLine : Qt::DotLine));
            p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            p.setPen(t.text3);
            p.drawText(QRectF(0, y - 8, r.left() - 6, 16), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1%").arg(v));
        }
        p.drawText(QRectF(r.left(), r.bottom() + 4, r.width(), 16), Qt::AlignLeft, "Start");
        p.drawText(QRectF(r.left(), r.bottom() + 4, r.width(), 16), Qt::AlignRight, "End");
        p.drawText(QRectF(r.left(), r.bottom() + 4, r.width(), 16), Qt::AlignHCenter, "Faster above 100%, slower below");
        QVector<QPoint> pts = m_points.isEmpty() ? QVector<QPoint>{{0, 100}, {100, 100}} : m_points;
        QPainterPath line, area;
        auto at = [&](double x) {
            if (x <= pts.first().x()) return double(pts.first().y());
            if (x >= pts.last().x()) return double(pts.last().y());
            for (int i = 1; i < pts.size(); ++i)
                if (x <= pts[i].x()) return pts[i - 1].y() + (pts[i].y() - pts[i - 1].y()) * (x - pts[i - 1].x()) / std::max(1, pts[i].x() - pts[i - 1].x());
            return double(pts.last().y());
        };
        for (int x = 0; x <= 100; ++x) {
            const QPointF q(xFor(x), yFor(at(x)));
            if (x == 0) { line.moveTo(q); area.moveTo(xFor(0), yFor(100)); }
            else line.lineTo(q);
            area.lineTo(q);
        }
        area.lineTo(xFor(100), yFor(100));
        area.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(t.accent, 0.12));
        p.drawPath(area);
        p.setPen(QPen(t.accent, 2));
        p.setBrush(Qt::NoBrush);
        p.drawPath(line);
        for (int i = 0; i < m_points.size(); ++i) {
            p.setPen(QPen(t.panel, 2));
            p.setBrush(i == m_drag || i == m_hover ? t.text : t.accent);
            p.drawEllipse(QPointF(xFor(m_points[i].x()), yFor(m_points[i].y())), 5, 5);
        }
        if (m_points.isEmpty()) {
            p.setPen(t.text3);
            p.setFont(uiFont(11));
            p.drawText(r.adjusted(0, 4, 0, 0), Qt::AlignTop | Qt::AlignHCenter,
                       r.width() < 330 ? QStringLiteral("Double-click to add a point") : QStringLiteral("Flat: the same speed throughout. Double-click to add a point."));
        }
    }
    void mousePressEvent(QMouseEvent* e) override {
        const int i = pointAt(e->position());
        if (e->button() == Qt::RightButton && i >= 0) {
            m_points.removeAt(i);
            emitChanged();
            return;
        }
        if (e->button() == Qt::LeftButton) m_drag = i;
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (pointAt(e->position()) >= 0) return;
        if (m_points.isEmpty()) m_points = {{0, 100}, {100, 100}};
        const int x = std::clamp(qRound((e->position().x() - plot().left()) / plot().width() * 100), 0, 100);
        m_points << QPoint(x, std::clamp(qRound(vFor(e->position().y())), 25, 400));
        emitChanged();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_drag >= 0 && (e->buttons() & Qt::LeftButton)) {
            const int lo = m_drag > 0 ? m_points[m_drag - 1].x() + 1 : 0;
            const int hi = m_drag + 1 < m_points.size() ? m_points[m_drag + 1].x() - 1 : 100;
            const int x = std::clamp(qRound((e->position().x() - plot().left()) / plot().width() * 100), lo, std::max(lo, hi));
            m_points[m_drag] = QPoint(x, std::clamp(qRound(vFor(e->position().y()) / 5.0) * 5, 25, 400));
            setToolTip(QStringLiteral("%1% through the sheet · speed %2%").arg(x).arg(m_points[m_drag].y()));
            update();
            return;
        }
        const int h = pointAt(e->position());
        if (h != m_hover) { m_hover = h; update(); }
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        if (m_drag >= 0) { m_drag = -1; emitChanged(); }
    }
private:
    void emitChanged() {
        m_points = AutoProfile::cleanCurve(m_points);
        update();
        if (changed) changed(m_points);
    }
    static constexpr double kLo = 40, kHi = 210;
    QVector<QPoint> m_points;
    int m_drag = -1, m_hover = -1;
};

class TimingPreview : public QWidget {
public:
    TimingPreview() { setMinimumHeight(118); setMouseTracking(true); }
    void setPlan(const Timing::Plan& plan) { m_plan = plan; update(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const int n = int(std::min<qsizetype>(m_plan.notes.size(), 40));
        if (!n) { p.setPen(t.text3); p.drawText(rect(), Qt::AlignCenter, "Nothing to preview"); return; }
        qint64 span = 1;
        for (int i = 0; i < n; ++i) span = std::max({span, m_plan.notes[i].startMs, m_plan.notes[i].originalStartMs});
        const double left = 96, right = width() - 12;
        auto x = [&](qint64 ms) { return left + (right - left) * double(ms) / double(span); };
        const double y0 = 30, y1 = 72;
        p.setFont(uiFont(12, QFont::Medium));
        p.setPen(t.text3);
        p.drawText(QRectF(0, y0 - 10, left - 12, 20), Qt::AlignVCenter, "Original");
        p.setPen(t.text);
        p.drawText(QRectF(0, y1 - 10, left - 12, 20), Qt::AlignVCenter, "Configured");
        p.setPen(QPen(t.border, 1));
        p.drawLine(QPointF(left, y0), QPointF(right, y0));
        p.drawLine(QPointF(left, y1), QPointF(right, y1));
        for (int i = 0; i < n; ++i) {
            const double a = x(m_plan.notes[i].originalStartMs), b = x(m_plan.notes[i].startMs);
            const int change = std::abs(m_plan.notes[i].gapMs - m_plan.notes[i].baseGapMs);
            p.setPen(QPen(change >= 40 ? withAlpha(t.warning, 0.8) : withAlpha(t.text3, 0.35), change >= 40 ? 1.4 : 1));
            p.drawLine(QPointF(a, y0 + 4), QPointF(b, y1 - 4));
            p.setPen(QPen(t.panel, 2));
            p.setBrush(t.text3);
            p.drawEllipse(QPointF(a, y0), 4, 4);
            p.setBrush(t.accent);
            p.drawEllipse(QPointF(b, y1), 4, 4);
        }
        p.setFont(uiFont(11));
        p.setPen(t.text3);
        p.drawText(QRectF(left, y1 + 12, right - left, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("First %1 notes · %2 s shown").arg(n).arg(span / 1000.0, 0, 'f', 1));
    }
private:
    Timing::Plan m_plan;
};
class PresetRow : public Interactive {
public:
    PresetRow(const QString& title, const QString& text, bool current) : m_text(text) {
        setText(title);
        setAccessibleName(title);
        setAccessibleDescription(text);
        setCheckable(true);
        setChecked(current);
        setCursor(Qt::PointingHandCursor);
        setToolTip(text);
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override {
        const QFontMetrics fm(uiFont(12));
        return 42 + fm.boundingRect(QRect(0, 0, std::max(60, w - 52), 1000), Qt::TextWordWrap, m_text).height();
    }
    QSize sizeHint() const override { return {300, heightForWidth(300)}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = isChecked();
        roundRect(p, r, Corner::Row, on ? withAlpha(t.accent, 0.08) : withAlpha(t.hover, 0.8 * m_hover), on ? withAlpha(t.accent, 0.55) : QColor());
        drawFocus(p, r, Corner::Row);
        const QPointF c(20, 21);
        p.setPen(QPen(on ? t.accent : t.borderHover, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, 7, 7);
        if (on) {
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawEllipse(c, 3.5, 3.5);
        }
        p.setFont(uiFont(13, QFont::DemiBold));
        p.setPen(t.text);
        p.drawText(QRectF(38, 10, width() - 48, 22), Qt::AlignLeft | Qt::AlignVCenter, text());
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(38, 31, width() - 48, height() - 31), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, m_text);
    }
private:
    QString m_text;
};

QString presetText(const QString& id) {
    static const QHash<QString, QString> texts = {
        {"manual-default", "The note sounds the moment you press: chords together, runs 100 ms apart."},
        {"manual-brackets", "A light human touch: a small random wait after each press, slightly rolled chords, runs a little uneven."},
        {"manual-precision", "Exact, like the default, with a quicker repeat key for fast passages."},
        {"manual-sequence", "A fuller feel: varied waits, rolled chords, runs that start slow, and rules for chords and repeated notes."},
        {"auto-default", "300 ms between notes, rests for dashes and line breaks, no randomness."},
        {"auto-precision", "Like the default, but gaps can be as short as 10 ms, for fast passages."},
        {"auto-custom", "Gaps cycle through 300, 250 and 350 ms, and every chord waits 50 ms longer."},
        {"auto-random", "Loose and lively: ± 40 ms on every gap, rolled chords and uneven runs."},
        {"auto-experimental", "Faster (130%), variation in proportion to each gap, a breath after bar lines, long gaps shortened."},
    };
    return texts.value(id);
}

QString briefText(const QString& panel, const QString& title, const QString& otherwise) {
    static const QHash<QString, QString> texts = {
        {"pace", "How fast a sheet plays"},
        {"Time between notes", "The gap from one note to the next"},
        {"Speed", "200% plays every gap twice as fast"},
        {"Follow MIDI timing", "MIDI sheets keep the file's own rhythm"},
        {"pauses", "Pauses written into the sheet"},
        {"Each dash", "Extra time for every dash in the sheet"},
        {"Each line break", "Extra time where a new line starts"},
        {"length", "How long each key stays down"},
        {"Length", "What decides how long a note lasts"},
        {"Fixed length", "How long every note is held"},
        {"Last note's length", "How long the very last note is held"},
        {"Length variation", "Makes note lengths a little uneven"},
        {"Gap before a key plays again", "How early a key lifts before it repeats"},
        {"variation", "Small random changes, like a person"},
        {"Variation", "Random time added to or taken from notes"},
        {"Chord key variation", "Loosens the keys inside a chord"},
        {"Intensity", "How much of the randomness is used"},
        {"natural", "Small mistakes, like a real player"},
        {"Play like a person", "Turns on the slips below"},
        {"Missed notes", "The chance that a note is missed"},
        {"What a miss does", "Skips the note, or hits a key beside it"},
        {"Hesitations", "The chance of a short pause before a note"},
        {"Longest hesitation", "How long that pause can be"},
        {"Tempo drift", "How far the tempo slowly wanders"},
        {"Accidental double strikes", "The chance that a key is struck twice"},
        {"presses", "What happens when you press a trigger key"},
        {"Delay after the press", "How long until the note sounds"},
        {"chords", "How chords and runs spread out"},
        {"Chord spread", "Time between the keys of a chord"},
        {"Run spacing", "Time between the notes of a run"},
        {"holding", "What a key you keep holding does"},
        {"naturalPlayback", "What counts as right while you play"},
        {"Force correct case", "The sheet's upper or lower case always plays"},
        {"Both cases in a chord", "One key plays both in chords like [oO]"},
        {"Ignore wrong notes", "Wrong keys don't play and don't count"},
        {"Keys pressed together", "Keys this close together count as a chord"},
        {"Wrong notes", "What happens after a wrong note"},
        {"Extra keys make a chord wrong", "Keys that aren't in the chord count as a mistake"},
        {"Allow skipping", "The trigger key passes over a note"},
        {"Keep up when you play ahead", "How many notes ahead shhh looks for you"},
        {"Either case counts", "e and E count as the same note"},
        {"noteAssist", "Puts wrong keys right as you play"},
        {"Note Assist", "Helps when you press a wrong key"},
        {"Always play the right note", "Any wrong key plays the right one instead"},
        {"Strength", "How much of a note it plays for you"},
        {"Any wrong key", "Helps however far off your key is"},
        {"Tolerance", "How many semitones off still gets help"},
        {"Helps with", "Which notes get help"},
        {"Partial chords", "Adds the chord keys you didn't press"},
        {"noteAssist/Missed notes", "Plays the right key in place of a wrong one"},
        {"noteAssist/Intensity", "How much of what's missing it plays"},
        {"Right keys play as you press them", "Off: Note Assist plays every note for you"},
        {"naturalFeedback", "What you see while you play"},
        {"Wrong notes in red", "A note you got wrong turns red"},
        {"Mark notes you've played", "Notes you got right turn green"},
        {"Mark assisted notes", "Notes it helped with use the accent color"},
        {"Show what you play", "The keys shhh heard, under the notes"},
    };
    const QString key = title.isEmpty() ? panel : title;
    return texts.value(panel + QLatin1Char('/') + key, texts.value(key, otherwise));
}
}

struct HumanizerPage::Impl {
    inline static const QString kCompactOpen = QStringLiteral("compact/configBoxes");
    static QStringList compactOpen() { return {QStringLiteral("natural"), QStringLiteral("naturalManual"), QStringLiteral("pace"), QStringLiteral("presses"), QStringLiteral("naturalPlayback")}; }
    HumanizerPage* q;
    bool compact = false;
    bool stale = false;
    int followed = -1;
    static QPointer<HumanizerPage> shown;
    SegmentedControl* quickTiming = nullptr;
    QLabel* quickText = nullptr;
    QWidget* quickProfile = nullptr;
    QLabel* quickMode = nullptr;
    IconView* quickIcon = nullptr;
    void buildQuick();
    void refreshQuick();
    void block(ControlRow* r, const QString& reason) const {
        if (compact) r->hide();
        else r->setBlocked(reason);
    }
    Preferences::DetailLevel detail() const { return compact ? Preferences::DetailLevel::Basic : Preferences::instance().detailLevel(); }
    static QString patternText(bool compact, const DelayPattern& p) {
        return compact ? QStringLiteral("Set by a delay pattern in the full window")
                       : QStringLiteral("Uses the pattern %1. Change it under Delay patterns (Advanced).").arg(p.toString());
    }
    bool folded(const QString& key) const;
    void remember(const QString& key, bool open) const;
    bool waits() {
        if (q->isVisible() || (!compact && (!shown || shown == q))) return false;
        return stale = true;
    }
    ModeTab* manualCard = nullptr;
    ModeTab* autoCard = nullptr;
    ModeTab* naturalCard = nullptr;
    QWidget* profileBar = nullptr;
    QWidget* buildNatural(bool automaticMode);
    QWidget* inactiveNote = nullptr;
    QWidget* scope = nullptr;
    IconView* scopeIcon = nullptr;
    QLabel* scopeText = nullptr;
    QLabel* inactiveText = nullptr;
    bool inactiveDismissed = false;
    bool inactiveWas = false;
    void refreshInactive();
    SegmentedControl* level = nullptr;
    Dropdown* profiles = nullptr;
    Tag* profileTag = nullptr;
    QLabel* activeNote = nullptr;
    IconButton* menu = nullptr;
    QVBoxLayout* content = nullptr;
    QVBoxLayout* side = nullptr;
    QWidget* modeHint = nullptr;
    QLabel* modeHintText = nullptr;
    PressPreview* pressPreview = nullptr;
    TimingPreview* timingPreview = nullptr;
    QLabel* bracketText = nullptr;
    QLabel* totals = nullptr;
    QLabel* hiddenNote = nullptr;
    QLabel* comparison = nullptr;
    SegmentedControl* playTiming = nullptr;
    QStringList profileIds;
    bool automatic = false;
    bool natural = false;
    NaturalMode builtNatural;
    bool saving = false;
    ManualProfile manual;
    AutoProfile autoProfile;
    QString builtFor;
    int builtLevel = -1;
    int builtHold = -1;

    void rebuild();
    void build();
    void refreshBar();
    void refreshPreview();
    void saveManual(const QString& what);
    void saveAuto(const QString& what);
    Timing::Plan previewPlan(const Notation::Sheet** sheetOut) const;
    QString sheetKey() const {
        const SheetDocument& doc = SheetDocument::live();
        int sections = 0;
        for (const NoteLabel& l : doc.state().state.labels) sections += l.section();
        return QStringLiteral("%1|%2|%3").arg(doc.sheetId()).arg(doc.plan().notes.size()).arg(sections);
    }
    ::Panel* panel(const QString& key, const QString& icon, const QString& title, const QString& subtitle, Preferences::DetailLevel min,
                 std::function<bool()> isDefault = {}, std::function<void()> reset = {});
    QVBoxLayout* box(::Panel* p) const { return p->body(); }
    ControlRow* row(::Panel* p, const QString& title, const QString& description, QWidget* control, const Help& help = {});
    ValueControl* value(int min, int max, int current, int def, const QString& suffix, int sliderMin, int sliderMax, int step,
                        const char* name, std::function<void(int)> apply, const QString& special = {});
    void phrasesPanel(bool automaticMode);
    void sectionsPanel(bool automaticMode);
    void rulesPanel(bool automaticMode);
    void previewPanel();
    void presetsPanel();
    void velocityPanel();
    void naturalModePanels();
    void setTab(int tab);
};

QPointer<HumanizerPage> HumanizerPage::Impl::shown;

HumanizerPage::HumanizerPage(bool compact)
    : Page("humanizer", "Note Configuration", "How notes are played: by your key presses, by shhh on its own, or by you with shhh following.", 1240),
      d(std::make_unique<Impl>()) {
    d->q = this;
    d->compact = compact;
    setProperty("deepBoxes", true);
    if (compact) setCompact();
    if (!compact) setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    d->level = new SegmentedControl({"Basic", "Advanced", "Expert"}, int(Preferences::instance().detailLevel()));
    d->level->setObjectName("detailLevel");
    d->level->setAccessibleName("How many settings to show");
    d->level->setToolTip("How many settings to show: Basic for the essentials, Advanced and Expert for patterns, curves and rules. "
                         "Switching never changes a setting.");
    connect(d->level, &SegmentedControl::changed, this, [](int i) { Preferences::instance().setDetailLevel(Preferences::DetailLevel(i)); });
    if (!compact) header()->add(d->level);

    auto* tabs = new TabStrip;
    tabs->setObjectName("configurationTabs");
    d->manualCard = new ModeTab("keyboard", "Manual", "The trigger key plays each note",
                                "Playing with the trigger key: the wait after each press, how chords spread, how runs flow.");
    d->autoCard = new ModeTab("play", "Automatic", "shhh plays on its own",
                              "Automatic playback: when every note starts, with its pace, rests, variation, curves and rules.");
    d->naturalCard = new ModeTab("piano", "Natural", "You play, shhh follows",
                                 "Playing the sheet yourself: what counts as right, wrong notes and skips, Note Assist and feedback.");
    d->manualCard->setObjectName("manualHumanizer");
    d->autoCard->setObjectName("automaticHumanizer");
    d->naturalCard->setObjectName("naturalConfiguration");
    tabs->add(d->manualCard);
    tabs->add(d->autoCard);
    tabs->add(d->naturalCard);
    body()->addWidget(tabs);
    if (compact) tabs->hide();
    {
        auto* scope = new QWidget;
        d->scope = scope;
        scope->setObjectName("configurationScope");
        auto* sh = new QHBoxLayout(scope);
        sh->setContentsMargins(4, 0, 4, 0);
        sh->setSpacing(8);
        d->scopeIcon = new IconView("keyboard", 14, "2");
        sh->addWidget(d->scopeIcon);
        d->scopeText = makeLabel("", 12, QFont::Medium, "2", true);
        d->scopeText->setObjectName("configurationScopeText");
        sh->addWidget(d->scopeText, 1);
        body()->addWidget(scope);
    }
    connect(d->manualCard, &QAbstractButton::clicked, this, [this] { showAutomatic(false); });
    connect(d->autoCard, &QAbstractButton::clicked, this, [this] { showAutomatic(true); });
    connect(d->naturalCard, &QAbstractButton::clicked, this, [this] { showNaturalMode(); });

    auto* inactive = new Card(QMargins(16, 12, 10, 12), false, 0);
    inactive->setObjectName("configurationInactive");
    {
        auto* ih = new QHBoxLayout;
        ih->setSpacing(10);
        ih->addWidget(new IconView("info", 16, "1"), 0, Qt::AlignTop);
        auto* texts = new QVBoxLayout;
        texts->setSpacing(2);
        texts->addWidget(makeLabel("Note Configuration is inactive", 13, QFont::DemiBold, "1"));
        d->inactiveText = makeLabel("", 12, QFont::Normal, "2", true);
        texts->addWidget(d->inactiveText);
        ih->addLayout(texts, 1);
        auto* enable = new Button("Turn it on", "power", Button::Primary, true);
        enable->setObjectName("enableConfiguration");
        enable->setToolTip("Play with Note Configuration again (the Session box's Configuration: Configured)");
        connect(enable, &QAbstractButton::clicked, this, [] {
            Preferences::instance().setOriginalTiming(false);
            toast("Note Configuration is on", "settings");
        });
        ih->addWidget(enable, 0, Qt::AlignVCenter);
        auto* dismiss = new IconButton("x", "Hide this until Configuration changes again", 28, 14);
        dismiss->setObjectName("dismissInactive");
        connect(dismiss, &QAbstractButton::clicked, this, [this] { d->inactiveDismissed = true; d->refreshInactive(); });
        ih->addWidget(dismiss, 0, Qt::AlignTop);
        inactive->body()->addLayout(ih);
    }
    d->inactiveNote = inactive;
    body()->addWidget(inactive);

    auto* bar = new Card(QMargins(16, 10, 10, 10), false, 0);
    bar->setObjectName("profileBar");
    auto* barRow = new ResponsiveRow(600, 10);
    auto* barLead = new QWidget;
    auto* bh = new QHBoxLayout(barLead);
    bh->setContentsMargins(0, 0, 0, 0);
    bh->setSpacing(10);
    bh->addWidget(new IconView("activity", 16, "2"));
    bh->addWidget(makeLabel("Profile", 13, QFont::DemiBold, "1"));
    d->profiles = new Dropdown({}, {}, {});
    d->profiles->setObjectName("humanizerProfile");
    d->profiles->setAccessibleName("Profile");
    d->profiles->setMinimumWidth(compact ? 0 : 170);
    d->profiles->setToolTip("The profile this configuration uses. Each profile keeps a whole set of the settings below.");
    connect(d->profiles, &Dropdown::changed, this, [this] {
        const QString id = d->profileIds.value(d->profiles->currentIndex());
        if (d->automatic) HumanizerStore::instance().setActiveAuto(id);
        else HumanizerStore::instance().setActiveManual(id);
        toast(QStringLiteral("Using “%1”").arg(d->profiles->current()), "activity");
    });
    bh->addWidget(d->profiles);
    d->profileTag = new Tag("Built in", Tag::Neutral);
    bh->addWidget(d->profileTag);
    barRow->addSide(barLead, 0, {});
    auto* barTail = new QWidget;
    auto* tail = new QHBoxLayout(barTail);
    tail->setContentsMargins(0, 0, 0, 0);
    tail->setSpacing(10);
    d->activeNote = makeLabel("", 12, QFont::Normal, "3", true);
    tail->addWidget(d->activeNote, 1);
    d->menu = new IconButton("more", "Profile actions: new, duplicate, rename, import, export, delete", 32, 16);
    connect(d->menu, &QAbstractButton::clicked, this, [this] {
        auto& hs = HumanizerStore::instance();
        const bool a = d->automatic;
        const QString id = a ? hs.activeAutoId() : hs.activeManualId();
        const bool builtin = a ? hs.findAuto(id)->builtin : hs.findManual(id)->builtin;
        const QString base = a ? hs.findAuto(id)->basedOn : hs.findManual(id)->basedOn;
        Menu m(this);
        m.add("New profile", "plus", {}, [this, a] {
            auto& s = HumanizerStore::instance();
            const auto name = Library::askText(this, "New profile", "Name", a ? s.uniqueAutoName("My automatic") : s.uniqueManualName("My manual"), "Create");
            if (!name || name->isEmpty()) return;
            const QString nid = a ? s.duplicateAuto("auto-default", *name) : s.duplicateManual("manual-default", *name);
            if (a) s.setActiveAuto(nid); else s.setActiveManual(nid);
            toast("Profile created", "plus");
        });
        m.add("Duplicate", "copy", {}, [a, id] {
            auto& s = HumanizerStore::instance();
            const QString nid = a ? s.duplicateAuto(id) : s.duplicateManual(id);
            if (a) s.setActiveAuto(nid); else s.setActiveManual(nid);
            toast("Profile duplicated", "copy");
        });
        QAction* ren = m.add("Rename…", "pen", {}, [this, a, id] {
            auto& s = HumanizerStore::instance();
            const auto name = Library::askText(this, "Rename profile", "Name", a ? s.findAuto(id)->name : s.findManual(id)->name, "Rename");
            QString err;
            if (name && !(a ? s.renameAuto(id, *name, &err) : s.renameManual(id, *name, &err))) notifyError(err);
        });
        ren->setEnabled(!builtin);
        if (!builtin && !base.isEmpty()) m.add("Reset to its defaults", "undo", {}, [a, id] {
            auto& s = HumanizerStore::instance();
            if (a ? s.resetAuto(id) : s.resetManual(id)) toast("Profile reset", "undo");
        });
        m.addSeparator();
        m.add("Import…", "upload", {}, [this, a] {
            const QString path = QFileDialog::getOpenFileName(window(), "Import configuration profile",
                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), "shhh configuration profiles (*.json)");
            if (path.isEmpty()) return;
            auto& s = HumanizerStore::instance();
            QString err;
            const QString nid = a ? s.importAuto(path, &err) : s.importManual(path, &err);
            if (nid.isEmpty()) { notifyError(err); return; }
            if (a) s.setActiveAuto(nid); else s.setActiveManual(nid);
            toast("Profile imported", "upload");
        });
        m.add("Export…", "download", {}, [this, a, id] {
            auto& s = HumanizerStore::instance();
            const QString name = a ? s.findAuto(id)->name : s.findManual(id)->name;
            const QString path = QFileDialog::getSaveFileName(window(), "Export configuration profile",
                QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/" + name + ".json", "shhh configuration profiles (*.json)");
            if (path.isEmpty()) return;
            QString err;
            if (a ? s.exportAuto(id, path, &err) : s.exportManual(id, path, &err)) toast("Profile exported", "download");
            else notifyError(err);
        });
        m.addSeparator();
        m.add("Use the default profiles", "undo", {}, [] {
            HumanizerStore::instance().restoreDefaults();
            toast("Default Manual and Default Automatic are in use. Your profiles are kept", "undo");
        });
        QAction* del = m.add("Delete…", "trash", {}, [this, a, id] {
            auto& s = HumanizerStore::instance();
            const QString name = a ? s.findAuto(id)->name : s.findManual(id)->name;
            if (!Library::confirm(this, "Delete profile", QStringLiteral("Delete “%1”?").arg(name), "The default profile takes its place.", "Delete")) return;
            if (a) s.removeAuto(id); else s.removeManual(id);
            toast(QStringLiteral("Deleted “%1”").arg(name), "trash");
        }, true);
        del->setEnabled(!builtin);
        m.popupBelow(d->menu, true);
    });
    tail->addWidget(d->menu);
    barRow->box()->addWidget(barTail, 1);
    bar->body()->addWidget(barRow);
    body()->addWidget(bar);
    d->profileBar = bar;

    auto* hint = new Card(QMargins(16, 10, 10, 10), false, 0);
    auto* hh = new QHBoxLayout;
    hh->setSpacing(10);
    hh->addWidget(new IconView("info", 15, "2"));
    d->modeHintText = makeLabel("", 12, QFont::Normal, "2", true);
    hh->addWidget(d->modeHintText, 1);
    auto* useMode = new Button("Switch playback", "repeat", Button::Ghost, true);
    useMode->setObjectName("switchPlayback");
    connect(useMode, &QAbstractButton::clicked, this, [this] {
        const auto mode = d->natural ? Autoplayer::Mode::Natural : d->automatic ? Autoplayer::Mode::Automatic : Autoplayer::Mode::Manual;
        Autoplayer::instance().setMode(mode);
        toast(QStringLiteral("Playback is now %1").arg(Preferences::modeName(mode)), "repeat");
    });
    hh->addWidget(useMode);
    hint->body()->addLayout(hh);
    d->modeHint = hint;
    body()->addWidget(hint);
    if (compact) d->buildQuick();
    d->hiddenNote = makeLabel("", 12, QFont::Normal, "3", true);
    body()->addWidget(d->hiddenNote);

    auto* work = new ResponsiveRow(560, 20);
    work->setObjectName("configurationColumns");
    auto* left = new QWidget;
    d->content = new QVBoxLayout(left);
    d->content->setContentsMargins(0, 0, 0, 0);
    d->content->setSpacing(compact ? 10 : 14);
    auto* right = new QWidget;
    if (compact) right->hide();
    right->setMinimumWidth(compact ? 0 : 220);
    right->setObjectName("configurationSide");
    left->setObjectName("configurationSettings");
    d->side = new QVBoxLayout(right);
    d->side->setContentsMargins(0, 0, 0, 0);
    d->side->setSpacing(14);
    work->box()->addWidget(left, 3);
    work->box()->addWidget(right, 2);
    body()->addWidget(work);
    if (compact) {
        auto* all = new Button("All note settings", "settings", Button::Ghost, true);
        all->setObjectName("compactAllConfiguration");
        all->setToolTip("Opens Note Configuration in the full window, with delay patterns, curves, rules and presets");
        connect(all, &QAbstractButton::clicked, this, [] { navigateTo("humanizer"); });
        body()->addWidget(all, 0, Qt::AlignLeft);
    }
    finish();

    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, [this] {
        if (d->saving) { d->refreshBar(); return; }
        if (!d->waits()) d->rebuild();
    });
    connect(&Autoplayer::instance(), &Autoplayer::planChanged, this, [this] { d->refreshPreview(); });
    connect(&SheetDocument::live(), &SheetDocument::reloaded, this, [this] { if (isVisible()) d->rebuild(); });
    connect(&Autoplayer::instance(), &Autoplayer::modeChanged, this, [this] {
        if (!d->compact) d->refreshBar();
        else if (isVisible()) activated();
    });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] {
        const int lv = int(d->detail());
        d->level->setIndex(lv, false);
        const int hold = int(Preferences::instance().holdNote()) | int(Preferences::instance().holdNoteKeepsLength()) << 1
                         | int(Preferences::instance().autoScheduling()) << 2 | Preferences::instance().autoCountdownSec() << 3;
        if ((lv != d->builtLevel || hold != d->builtHold || (d->natural && !(Preferences::instance().naturalMode() == d->builtNatural))) && !d->waits()) d->rebuild();
        if (d->playTiming) d->playTiming->setIndex(Preferences::instance().originalTiming() ? 1 : 0, false);
        if (d->compact) d->refreshQuick();
        d->refreshInactive();
    });
    if (compact) {
        d->followed = Preferences::modeIndex(Autoplayer::instance().mode());
        d->automatic = d->followed == 0;
        d->natural = d->followed == 2;
    } else {
        const QString view = Paths::settings().value("humanizer/view").toString();
        d->automatic = view == "automatic";
        d->natural = view == "natural" && Paths::settings().value("humanizer/viewVersion").toInt() >= 2;
    }
    (d->natural ? d->naturalCard : d->automatic ? d->autoCard : d->manualCard)->setChecked(true);
    d->inactiveWas = Preferences::instance().originalTiming();
    d->refreshInactive();
    d->rebuild();
}

HumanizerPage::~HumanizerPage() = default;

void HumanizerPage::showEvent(QShowEvent* e) {
    Page::showEvent(e);
    d->shown = this;
    if (d->stale) d->rebuild();
}

void HumanizerPage::activated() {
    const int mode = Preferences::modeIndex(Autoplayer::instance().mode());
    if (d->compact && mode != d->followed) {
        d->followed = mode;
        d->setTab(mode == 0 ? 1 : mode == 1 ? 0 : 2);
    } else if (d->stale || d->sheetKey() != d->builtFor) {
        d->rebuild();
    } else {
        d->refreshBar();
        d->refreshPreview();
    }
}
bool HumanizerPage::showingAutomatic() const { return d->automatic; }
bool HumanizerPage::showingNaturalMode() const { return d->natural; }

void HumanizerPage::showAutomatic(bool automatic) { d->setTab(automatic ? 1 : 0); }
void HumanizerPage::showNaturalMode() { d->setTab(2); }

void HumanizerPage::Impl::setTab(int tab) {
    automatic = tab == 1;
    natural = tab == 2;
    ModeTab* cards[] = {manualCard, autoCard, naturalCard};
    for (int i = 0; i < 3; ++i) cards[i]->setChecked(i == tab);
    if (!compact) {
        Paths::settings().setValue("humanizer/view", natural ? "natural" : automatic ? "automatic" : "manual");
        Paths::settings().setValue("humanizer/viewVersion", 2);
    }
    refreshInactive();
    rebuild();
}

void HumanizerPage::showNatural() {
    if (auto* panel = findChild<::Panel*>("panel-natural")) {
        panel->setExpanded(true, false);
        QTimer::singleShot(0, this, [this, panel] { ensureWidgetVisible(panel, 0, 40); });
    }
}

void HumanizerPage::Impl::refreshInactive() {
    const bool original = Preferences::instance().originalTiming();
    if (original != inactiveWas) { inactiveWas = original; inactiveDismissed = false; }
    inactiveText->setText(QStringLiteral("Configuration is set to Original: notes play exactly as the sheet writes them, so the "
                                         "settings below (delays, variation, note length and Humanization) have no effect until it's "
                                         "Configured again."));
    inactiveNote->setVisible(original && !inactiveDismissed && !natural && !compact);
}

bool HumanizerPage::Impl::folded(const QString& key) const {
    if (compact) return !Paths::settings().value(kCompactOpen, compactOpen()).toStringList().contains(key);
    return Paths::settings().value(QStringLiteral("humanizer/folded")).toStringList().contains(key);
}

void HumanizerPage::Impl::remember(const QString& key, bool open) const {
    const QString where = compact ? kCompactOpen : QStringLiteral("humanizer/folded");
    QStringList keys = Paths::settings().value(where, compact ? compactOpen() : QStringList()).toStringList();
    keys.removeAll(key);
    if (open == compact) keys << key;
    Paths::settings().setValue(where, keys);
}

void HumanizerPage::Impl::buildQuick() {
    auto* head = new QWidget;
    head->setObjectName("compactConfigMode");
    head->setToolTip("The settings here follow the mode you choose in the Play tab");
    auto* line = new QHBoxLayout(head);
    line->setContentsMargins(2, 0, 2, 0);
    line->setSpacing(8);
    quickIcon = new IconView("play", 15, "1");
    line->addWidget(quickIcon);
    quickMode = makeLabel({}, 15, QFont::DemiBold, "1");
    quickMode->setObjectName("compactConfigModeName");
    line->addWidget(quickMode);
    line->addStretch(1);
    line->addWidget(makeLabel("Follows the Play tab", 11, QFont::Normal, "3"));
    q->body()->addWidget(head);

    auto* box = new Card(QMargins(14, 12, 14, 3), false, 0);
    box->setObjectName("compactConfigTop");
    box->body()->addWidget(makeLabel("Configuration", 13, QFont::Medium, "1"));
    quickText = makeLabel({}, 11, QFont::Normal, "3", true);
    quickText->setObjectName("quickTimingText");
    box->body()->addSpacing(1);
    box->body()->addWidget(quickText);
    box->body()->addSpacing(8);
    quickTiming = new SegmentedControl({"Configured", "Original"}, Preferences::instance().originalTiming() ? 1 : 0);
    quickTiming->setObjectName("quickTiming");
    quickTiming->setAccessibleName("Configuration");
    quickTiming->setStretch(true);
    QObject::connect(quickTiming, &SegmentedControl::changed, q, [](int i) { Preferences::instance().setOriginalTiming(i == 1); });
    box->body()->addWidget(quickTiming);
    box->body()->addSpacing(12);
    auto* pick = new QWidget;
    auto* ph = new QHBoxLayout(pick);
    ph->setContentsMargins(0, 0, 0, 0);
    ph->setSpacing(4);
    profiles->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    ph->addWidget(profiles, 1);
    ph->addWidget(menu);
    quickProfile = new BriefRow("Profile", "A saved set of the settings below", pick, {}, true);
    box->body()->addWidget(quickProfile);
    q->body()->addWidget(box);
    profileBar->hide();
    profileBar = box;
}

void HumanizerPage::Impl::refreshQuick() {
    const bool original = Preferences::instance().originalTiming();
    quickTiming->setIndex(original ? 1 : 0, false);
    quickText->setText(original ? QStringLiteral("Plays the sheet exactly as it's written. Your settings are kept, and come back with Configured.")
                                : QStringLiteral("Plays with your profile and the settings below."));
    quickProfile->setVisible(!original);
    if (QWidget* columns = q->findChild<QWidget*>("configurationColumns")) columns->setVisible(!original || natural);
    quickIcon->setIcon(natural ? "piano" : automatic ? "play" : "keyboard");
    quickMode->setText(natural ? QStringLiteral("Natural playback") : automatic ? QStringLiteral("Automatic playback") : QStringLiteral("Manual playback"));
}

::Panel* HumanizerPage::Impl::panel(const QString& key, const QString& icon, const QString& title, const QString& subtitle,
                                  Preferences::DetailLevel min, std::function<bool()> isDefault, std::function<void()> reset) {
    if (int(detail()) < int(min)) return nullptr;
    auto* p = new ::Panel(icon, title, compact ? briefText(key == QLatin1String("naturalManual") ? QStringLiteral("natural") : key, {}, subtitle) : subtitle);
    p->setObjectName("panel-" + key);
    p->setProperty("key", key);
    if (compact) p->setDense(true);
    if (min != Preferences::DetailLevel::Basic && !compact)
        p->addHeaderWidget(new Tag(min == Preferences::DetailLevel::Advanced ? "Advanced" : "Expert", Tag::Neutral));
    if (reset) {
        const QString tip = QStringLiteral("Put the settings of “%1” back to their defaults").arg(title);
        QAbstractButton* r = compact ? static_cast<QAbstractButton*>(new IconButton("undo", tip, 20, 13)) : new Button("Reset", "undo", Button::Ghost, true);
        r->setObjectName("reset-" + key);
        r->setToolTip(tip);
        auto offer = [r, isDefault, small = compact] {
            const bool on = !isDefault || !isDefault();
            r->setEnabled(on);
            if (small) r->setVisible(on);
        };
        if (isDefault) {
            QObject::connect(&HumanizerStore::instance(), &HumanizerStore::changed, r, offer);
            QObject::connect(&Preferences::instance(), &Preferences::changed, r, offer);
        }
        QObject::connect(r, &QAbstractButton::clicked, q, [this, reset, title] {
            reset();
            toast(QStringLiteral("%1: back to the defaults").arg(title), "undo");
        });
        p->addHeaderWidget(r);
        offer();
    }
    p->setExpanded(!folded(key), false);
    QObject::connect(p, &::Panel::toggled, q, [this, key](bool open) { remember(key, open); });
    content->addWidget(p);
    return p;
}

ControlRow* HumanizerPage::Impl::row(::Panel* p, const QString& title, const QString& description, QWidget* control, const Help& help) {
    if (compact) {
        const bool under = qobject_cast<Dropdown*>(control);
        const QString tip = help.tooltip(title);
        auto* brief = new BriefRow(title, briefText(p->property("key").toString(), title, description), control, tip.isEmpty() ? description : tip, under);
        p->body()->addWidget(brief);
        return brief;
    }
    if (p->body()->count() > 0) p->body()->addWidget(new Divider(false, 0));
    auto* r = new ControlRow(title, description, control, help);
    p->body()->addWidget(r);
    return r;
}

ValueControl* HumanizerPage::Impl::value(int min, int max, int current, int def, const QString& suffix, int sliderMin, int sliderMax, int step,
                                         const char* name, std::function<void(int)> apply, const QString& special) {
    auto* c = new ValueControl(min, max, current, def, suffix, sliderMin, sliderMax, step);
    if (!special.isEmpty()) c->setSpecialValueText(special);
    if (name) {
        c->field()->spin()->setObjectName(QString::fromLatin1(name));
        c->slider()->setObjectName(QString::fromLatin1(name) + QStringLiteral("Slider"));
    }
    QObject::connect(c, &ValueControl::valueChanged, q, [apply](int v) { apply(v); });
    return c;
}

void HumanizerPage::Impl::saveManual(const QString& what) {
    auto& hs = HumanizerStore::instance();
    const bool wasBuiltin = hs.findManual(manual.id) && hs.findManual(manual.id)->builtin;
    saving = true;
    const QString id = hs.saveManual(manual);
    saving = false;
    manual = *hs.findManual(id);
    refreshBar();
    if (wasBuiltin) notifyInfo(QStringLiteral("Saved in “%1”. Built-in profiles stay as they are").arg(manual.name), "save");
    Q_UNUSED(what);
}

void HumanizerPage::Impl::saveAuto(const QString& what) {
    auto& hs = HumanizerStore::instance();
    const bool wasBuiltin = hs.findAuto(autoProfile.id) && hs.findAuto(autoProfile.id)->builtin;
    saving = true;
    const QString id = hs.saveAuto(autoProfile);
    saving = false;
    autoProfile = *hs.findAuto(id);
    refreshBar();
    if (wasBuiltin) notifyInfo(QStringLiteral("Saved in “%1”. Built-in profiles stay as they are").arg(autoProfile.name), "save");
    Q_UNUSED(what);
}

void HumanizerPage::Impl::refreshBar() {
    const Autoplayer::Mode tabMode = natural ? Autoplayer::Mode::Natural : automatic ? Autoplayer::Mode::Automatic : Autoplayer::Mode::Manual;
    const Autoplayer::Mode playing = Autoplayer::instance().mode();
    modeHint->setVisible(playing != tabMode && !compact);
    if (compact) refreshQuick();
    scope->setVisible(playing == tabMode && !compact);
    modeHintText->setText(QStringLiteral("These settings apply only to %1 playback. shhh is in %2 mode now.")
                              .arg(Preferences::modeName(tabMode), Preferences::modeName(playing)));
    if (natural) {
        scopeIcon->setIcon("piano");
        scopeText->setText(QStringLiteral("These settings apply only to Natural playback, where you play the sheet yourself and shhh follows along."));
        profileBar->hide();
        hiddenNote->hide();
        return;
    }
    profileBar->show();
    scopeIcon->setIcon(automatic ? "play" : "keyboard");
    scopeText->setText(automatic ? QStringLiteral("These settings apply only to Automatic playback, where shhh plays the sheet on its own.")
                                 : QStringLiteral("These settings apply only to Manual playback, where each press of the trigger key plays the next note."));
    auto& hs = HumanizerStore::instance();
    QStringList names;
    profileIds.clear();
    const QString active = automatic ? hs.activeAutoId() : hs.activeManualId();
    QString current;
    if (automatic) for (const auto& p : hs.autoProfiles()) { profileIds << p.id; names << p.name; if (p.id == active) current = p.name; }
    else for (const auto& p : hs.manualProfiles()) { profileIds << p.id; names << p.name; if (p.id == active) current = p.name; }
    profiles->setOptions(names, current);
    const bool builtin = automatic ? hs.findAuto(active)->builtin : hs.findManual(active)->builtin;
    profileTag->setText(builtin ? QStringLiteral("Built in") : QStringLiteral("Your profile"));
    profileTag->setTone(builtin ? Tag::Neutral : Tag::Accent);
    activeNote->setText(builtin ? QStringLiteral("Changing a setting saves your own copy. The built-in one stays as it is.")
                                : QStringLiteral("Changes save into this profile as you make them."));
    const int hidden = automatic ? autoProfile.advancedCount() : manual.advancedCount();
    const bool basic = detail() == Preferences::DetailLevel::Basic && !compact;
    hiddenNote->setVisible(basic && hidden > 0);
    hiddenNote->setText(QStringLiteral("%1 setting%2 beyond Basic %3 in effect: switch to Advanced or Expert (top right) to see %4.")
                            .arg(hidden).arg(hidden == 1 ? "" : "s", hidden == 1 ? "is" : "are", hidden == 1 ? "it" : "them"));
}

Timing::Plan HumanizerPage::Impl::previewPlan(const Notation::Sheet** sheetOut) const {
    auto& ap = Autoplayer::instance();
    if (ap.total() > 0) {
        static SheetPlan::Prepared prep;
        const DocState& st = SheetDocument::live().state();
        prep = SheetPlan::prepare(st.text, st.timing, Preferences::instance().pitchShift());
        Timing::Input in = SheetPlan::input(prep, st.text, st.manual, st.automatic, st.state.labels, ap.seed());
        in.manual = manual;
        in.automatic = autoProfile;
        in.original = false;
        *sheetOut = &prep.played;
        return Timing::resolve(in);
    }
    static Notation::Sheet sample;
    sample = Notation::parse(kSample);
    Timing::Input in;
    in.text = kSample;
    in.sheet = &sample;
    in.manual = manual;
    in.automatic = autoProfile;
    in.seed = ap.seed();
    in.holdMs = Preferences::instance().holdMs();
    *sheetOut = &sample;
    return Timing::resolve(in);
}

void HumanizerPage::Impl::phrasesPanel(bool automaticMode) {
    ::Panel* p = panel("phrases", "reprise", "Repeated phrases",
                     "Phrases that come back get the same timing every time, so repeats sound consistent.", Preferences::DetailLevel::Advanced);
    if (!p) return;
    auto* same = new Toggle(automaticMode ? autoProfile.consistentPatterns : manual.consistentPatterns);
    same->setObjectName(automaticMode ? "autoConsistent" : "manualConsistent");
    QObject::connect(same, &QAbstractButton::toggled, q, [this, automaticMode](bool on) {
        if (automaticMode) { autoProfile.consistentPatterns = on; saveAuto("phrases"); }
        else { manual.consistentPatterns = on; saveManual("phrases"); }
        refreshPreview();
        toast(on ? "Repeated phrases keep their timing" : "Repeated phrases are timed afresh each time", "layers");
    });
    row(p, "Same timing for repeats", "Found in the loaded sheet: runs of 3 to 8 notes that come back.", same,
        Help{"Every time a phrase returns, it reuses the random values it had the first time.", "Off: each repeat gets new random timing.",
             "On: repeats sound identical, like a rehearsed passage.", "Useful for choruses and riffs that should feel the same each time."});
    QStringList displays;
    for (const auto& n : SheetDocument::live().plan().notes) displays << n.display;
    const QVector<Timing::Pattern> patterns = Timing::findPatterns(displays);
    if (patterns.isEmpty()) {
        p->body()->addWidget(makeLabel(displays.isEmpty() ? "Load a sheet to see its repeated phrases." : "No phrase of three or more notes repeats in this sheet.",
                                       12, QFont::Normal, "3", true));
        return;
    }
    for (int k = 0; k < std::min<qsizetype>(5, patterns.size()); ++k) {
        const Timing::Pattern& pt = patterns[k];
        QStringList at;
        for (int i = 0; i < std::min<qsizetype>(4, pt.starts.size()); ++i) at << QString::number(pt.starts[i] + 1);
        if (pt.starts.size() > 4) at << "…";
        auto* line = new QHBoxLayout;
        line->setContentsMargins(0, 4, 0, 4);
        auto* text = makeLabel(QStringLiteral("“%1” ×%2 · from notes %3").arg(pt.notes.join(' ')).arg(pt.starts.size()).arg(at.join(", ")),
                               12, QFont::Normal, "2", true);
        line->addWidget(text, 1);
        auto* show = new Button("Show", "eye", Button::Ghost, true);
        show->setToolTip("Select every occurrence in the Visual Viewer. Then settings you give them apply to all");
        QList<int> notes;
        for (int st : pt.starts) for (int j = 0; j < pt.notes.size(); ++j) notes << st + j;
        QObject::connect(show, &QAbstractButton::clicked, q, [notes] { emit Bus::instance().showNotes(notes); });
        line->addWidget(show);
        p->body()->addLayout(line);
    }
}

void HumanizerPage::Impl::sectionsPanel(bool automaticMode) {
    ::Panel* p = panel("sections", "segments", "Sections", "Give parts of the sheet a profile of their own: a calmer intro, a looser chorus.",
                     Preferences::DetailLevel::Advanced);
    if (!p) return;
    SheetDocument& doc = SheetDocument::live();
    QVector<int> rows;
    const auto& labels = doc.state().state.labels;
    for (int k = 0; k < labels.size(); ++k) if (labels[k].section()) rows << k;
    if (rows.isEmpty()) {
        p->body()->addWidget(makeLabel(doc.state().text.isEmpty() ? "Load a sheet to give its sections their own timing."
                                                                  : "This sheet has no sections yet. Mark them in the Visual Viewer: Edit → select notes → Section.",
                                       12, QFont::Normal, "3", true));
        auto* open = new Button("Open the Visual Viewer", "eye", Button::Ghost, true);
        QObject::connect(open, &QAbstractButton::clicked, q, [] { navigateTo("viewer"); });
        p->body()->addWidget(open, 0, Qt::AlignLeft);
        return;
    }
    QString why;
    const bool editable = doc.editable(&why);
    auto& hs = HumanizerStore::instance();
    QStringList names = {"The sheet's profile"}, ids = {QString()};
    if (automaticMode) for (const auto& pr : hs.autoProfiles()) { names << pr.name; ids << pr.id; }
    else for (const auto& pr : hs.manualProfiles()) { names << pr.name; ids << pr.id; }
    for (int k : rows) {
        const NoteLabel& l = labels[k];
        const QString currentId = automaticMode ? l.autoHumanizer : l.manualHumanizer;
        const int cur = std::max(0, int(ids.indexOf(currentId)));
        auto* pick = new Dropdown(names, names[cur], "faders");
        pick->setObjectName(QStringLiteral("sectionHumanizer-%1").arg(k));
        QObject::connect(pick, &Dropdown::changed, q, [pick, ids, k, automaticMode] {
            SheetDocument& d = SheetDocument::live();
            DocState s = d.state();
            if (k >= s.state.labels.size()) return;
            (automaticMode ? s.state.labels[k].autoHumanizer : s.state.labels[k].manualHumanizer) = ids.value(pick->currentIndex());
            QString err;
            if (!d.commit(s, &err)) notifyError(err);
            else toast(QStringLiteral("“%1” uses %2").arg(s.state.labels[k].text, pick->current()), "sparkle");
        });
        ControlRow* r = row(p, l.text, QStringLiteral("Notes %1 to %2%3").arg(l.index + 1).arg(l.endIndex + 1).arg(l.kind.isEmpty() || l.kind == l.text ? QString()
                                                                                                    : QStringLiteral(" · %1").arg(l.kind)), pick);
        if (!editable) r->setBlocked(why);
    }
}

void HumanizerPage::Impl::rulesPanel(bool automaticMode) {
    ::Panel* p = panel("rules", "split", "Rules", "Change timing only where a condition is met: after bar lines, on chords, every 4th note…",
                     Preferences::DetailLevel::Expert,
                     [this, automaticMode] { return automaticMode ? autoProfile.rules.isEmpty() : manual.rules.isEmpty(); },
                     [this, automaticMode] {
                         if (automaticMode) { autoProfile.rules.clear(); saveAuto("rules"); }
                         else { manual.rules.clear(); saveManual("rules"); }
                         rebuild();
                     });
    if (!p) return;
    auto* rules = automaticMode ? new RulesEditor(autoProfile.rules, {Rule::Target::Gap, Rule::Target::Roll, Rule::Target::Run})
                                : new RulesEditor(manual.rules, {Rule::Target::Press, Rule::Target::Roll, Rule::Target::Run});
    rules->changed = [this, automaticMode](const QVector<Rule>& r) {
        if (automaticMode) { autoProfile.rules = r; saveAuto("rules"); }
        else { manual.rules = r; saveManual("rules"); }
        refreshPreview();
    };
    p->body()->addWidget(rules);
    p->body()->addSpacing(6);
    p->body()->addWidget(makeLabel(automaticMode
        ? "Rules apply in the order listed. The whole order: original timing → speed → timing curve → chord/run extras → rules → a note's "
          "group → the note's own settings (Visual Viewer) → variation (× intensity) → shortest/longest gap → playback speed (Autoplayer)."
        : "Rules apply in the order listed, after the patterns and before a note's own settings and the variation.",
        12, QFont::Normal, "3", true));
}

void HumanizerPage::Impl::previewPanel() {
    auto* p = new ::Panel("playhead", automatic ? "Original and configured" : "Preview",
                        automatic ? "When the first notes start, as written and as they'll play. Lines that move a lot are highlighted."
                                  : "How one press plays, for a single note, a chord and a run of the loaded sheet. The dashed line is the press.");
    p->setObjectName("panel-preview");
    p->setAiry();
    p->setCollapsible(false);
    if (automatic) {
        timingPreview = new TimingPreview;
        p->body()->addWidget(timingPreview);
        comparison = makeLabel("", 12, QFont::Normal, "2", true);
        comparison->setObjectName("comparisonSummary");
        p->body()->addWidget(comparison);
        totals = makeLabel("", 12, QFont::Medium, "2", true);
        p->body()->addWidget(totals);
    } else {
        bracketText = makeLabel("", 13, QFont::Medium, "2");
        bracketText->setFont(sheetFont(13));
        bracketText->setTextInteractionFlags(Qt::TextSelectableByMouse);
        bracketText->setToolTip("All three delays in one line: <press delay> [chord spread] {run spacing}");
        p->body()->addWidget(bracketText);
        pressPreview = new PressPreview;
        p->body()->addWidget(pressPreview);
    }
    p->body()->addSpacing(6);
    auto* actions = new ChipFlow;
    auto* timingLabel = makeLabel("Configuration", 12, QFont::Medium, "2");
    timingLabel->setToolTip("Shared by both tabs: the same switch as in the Session box");
    actions->add(timingLabel);
    playTiming = new SegmentedControl({"Configured", "Original"}, Preferences::instance().originalTiming() ? 1 : 0);
    playTiming->setObjectName("playTiming");
    playTiming->setAccessibleName("Configuration");
    playTiming->setToolTip("Shared by Manual and Automatic. Original: play the sheet's own timing, with no Note Configuration at all, "
                           "to hear the difference. Configured: as set in each tab.");
    QObject::connect(playTiming, &SegmentedControl::changed, q, [](int i) {
        Preferences::instance().setOriginalTiming(i == 1);
        toast(i == 1 ? "Original: Note Configuration is off" : "Configured: Note Configuration is on", "sparkle");
    });
    actions->add(playTiming);
    auto* reroll = new Button("New variation", "refresh", Button::Ghost, true);
    reroll->setToolTip("Shared by both tabs: new random values for ranges, variation and Humanization in Manual and Automatic. "
                       "The preview always shows what playback will use.");
    QObject::connect(reroll, &QAbstractButton::clicked, q, [] { Autoplayer::instance().newVariation(); toast("New variation", "refresh"); });
    actions->add(reroll);
    p->body()->addWidget(actions);
    auto* shared = makeLabel("Configuration and New variation are shared by both tabs.", 11, QFont::Normal, "3", true);
    shared->setObjectName("sharedNote");
    p->body()->addWidget(shared);
    side->addWidget(p);
}

void HumanizerPage::Impl::velocityPanel() {
    ::Panel* p = panel("velocity", "hairpin", "Velocity", "How hard notes play on a MIDI output: the same settings as the Session box's MIDI tab.",
                       Preferences::DetailLevel::Advanced, [] { return Velocity::current() == Velocity::Settings{}; },
                       [] { Preferences::instance().setVelocity(Velocity::Settings{}.toJson()); });
    if (!p) return;
    p->body()->addWidget(new VelocityPanel(VelocityPanel::Part::Full));
    p->body()->addWidget(makeLabel("A note's own velocity, and curves across several notes, are set in the Visual Viewer: select the notes, "
                                   "then Velocity in their settings or right-click menu.", 11, QFont::Normal, "3", true));
}

void HumanizerPage::Impl::presetsPanel() {
    auto* p = new ::Panel("faders", "Presets", "Built-in starting points. Pick one. Change any setting afterwards and it becomes your own copy.");
    p->setObjectName("panel-presets");
    p->setAiry();
    p->setExpanded(!folded("presets"), false);
    QObject::connect(p, &::Panel::toggled, q, [this](bool open) { remember("presets", open); });
    auto& hs = HumanizerStore::instance();
    const QString active = automatic ? hs.activeAutoId() : hs.activeManualId();
    p->body()->setSpacing(4);
    auto addRow = [&](const QString& id, const QString& name) {
        auto* r = new PresetRow(name, presetText(id), id == active);
        r->setObjectName("preset-" + id);
        QObject::connect(r, &QAbstractButton::clicked, q, [this, id, name] {
            auto& s = HumanizerStore::instance();
            if (automatic) s.setActiveAuto(id); else s.setActiveManual(id);
            toast(QStringLiteral("Using “%1”").arg(name), "check");
        });
        p->body()->addWidget(r);
    };
    if (automatic) for (const AutoProfile& a : HumanizerStore::builtinAuto()) addRow(a.id, a.name);
    else for (const ManualProfile& m : HumanizerStore::builtinManual()) addRow(m.id, m.name);
    side->addWidget(p);
}

void HumanizerPage::Impl::refreshPreview() {
    if (compact) return;
    const Notation::Sheet* sheet = nullptr;
    const Timing::Plan plan = previewPlan(&sheet);
    if (pressPreview) pressPreview->setPlan(plan, *sheet);
    if (bracketText) bracketText->setText(manual.bracketConfig());
    if (timingPreview) timingPreview->setPlan(plan);
    if (comparison) {
        double sum = 0;
        int count = 0, most = -1, mostChange = 0;
        for (const auto& n : plan.notes) {
            if (n.index == 0) continue;
            const int change = n.gapMs - n.baseGapMs;
            sum += std::abs(change);
            ++count;
            if (std::abs(change) > std::abs(mostChange)) { mostChange = change; most = n.index; }
        }
        comparison->setText(count == 0 ? QStringLiteral("Nothing to compare")
                            : most < 0 ? QStringLiteral("Configured timing is the same as the original.")
                                       : QStringLiteral("Gaps change by %1 ms on average. The most, %2%3 ms, before note %4.")
                                             .arg(qRound(sum / count)).arg(mostChange > 0 ? "+" : "").arg(mostChange).arg(most + 1));
    }
    if (totals) {
        const double a = plan.originalTotalMs / 1000.0, b = plan.totalMs / 1000.0;
        totals->setText(QStringLiteral("Whole sheet: %1 before configuration → %2 as played%3%4")
                            .arg(PlaybackHistory::formatDuration(plan.originalTotalMs), PlaybackHistory::formatDuration(plan.totalMs))
                            .arg(a > 0 ? QStringLiteral(" (%1%2%)").arg(b >= a ? "+" : "").arg(qRound((b - a) * 100 / a)) : QString())
                            .arg(Autoplayer::instance().total() ? QString() : QStringLiteral(" · a sample, as no sheet is loaded")));
    }
}

QWidget* HumanizerPage::Impl::buildNatural(bool automaticMode) {
    const NaturalPlaying n = Preferences::instance().natural();
    auto change = [](const std::function<void(NaturalPlaying&)>& fn) {
        NaturalPlaying x = Preferences::instance().natural();
        fn(x);
        Preferences::instance().setNatural(x);
    };
    const QString mode = automaticMode ? QStringLiteral("Automatic") : QStringLiteral("Manual");
    const NaturalPlaying defaults;
    auto isDefault = [automaticMode] {
        const NaturalPlaying cur = Preferences::instance().natural();
        NaturalPlaying d;
        if (automaticMode) { d.manual = cur.manual; return cur == d; }
        d = cur;
        d.manual = NaturalPlaying::ManualSlips{};
        return cur == d;
    };
    auto reset = [this, automaticMode, change] {
        change([automaticMode](NaturalPlaying& x) {
            if (automaticMode) { const auto keep = x.manual; x = NaturalPlaying{}; x.manual = keep; }
            else x.manual = NaturalPlaying::ManualSlips{};
        });
        rebuild();
    };
    ::Panel* p = panel(automaticMode ? "natural" : "naturalManual", "finger", "Humanization",
                       automaticMode ? QStringLiteral("A real player's small mistakes and wavering in Automatic playback, on top of the settings below.")
                                     : QStringLiteral("A real player's small mistakes when you play with the trigger key, on top of the settings below."),
                       Preferences::DetailLevel::Basic, isDefault, reset);
    if (!p) return nullptr;
    p->setObjectName("panel-natural");
    const bool on = automaticMode ? n.enabled : n.manual.enabled;
    auto* toggle = new Toggle(on);
    toggle->setObjectName("naturalEnabled");
    QObject::connect(toggle, &QAbstractButton::toggled, q, [this, change, automaticMode, mode](bool v) {
        change([v, automaticMode](NaturalPlaying& x) { (automaticMode ? x.enabled : x.manual.enabled) = v; });
        toast(QStringLiteral("Humanization in %1 playback is %2").arg(mode, v ? "on" : "off"), "sparkle");
        rebuild();
    });
    row(p, "Play like a person", automaticMode ? "Off (the default): every note exactly as planned. On: the slips below, now and then."
                                               : "Off (the default): every press plays its note exactly. On: the slips below, now and then.", toggle,
        Help{"Adds what makes playing sound human-made: the odd missed or wrong key, a hesitation" +
                 QString(automaticMode ? ", a tempo that isn't perfectly even." : "."),
             {}, {}, "A miss chance of 2% misses about one note in fifty."});
    auto set = [change, automaticMode](int NaturalPlaying::* autoField, int NaturalPlaying::ManualSlips::* manualField) {
        return [change, automaticMode, autoField, manualField](int v) {
            change([=](NaturalPlaying& x) { if (automaticMode) x.*autoField = v; else x.manual.*manualField = v; });
        };
    };
    const int miss = automaticMode ? n.missPercent : n.manual.missPercent;
    const NaturalPlaying::Miss kindNow = automaticMode ? n.miss : n.manual.miss;
    const int hes = automaticMode ? n.hesitatePercent : n.manual.hesitatePercent;
    const int hesMs = automaticMode ? n.hesitateMs : n.manual.hesitateMs;
    const int dbl = automaticMode ? n.doublePercent : n.manual.doublePercent;
    const bool hard = automaticMode ? n.difficultyMisses : n.manual.difficultyMisses;
    const int hardStrength = automaticMode ? n.difficultyStrength : n.manual.difficultyStrength;
    QVector<ControlRow*> rows;
    rows << row(p, "Missed notes", "The chance a note is missed.",
                value(0, 20, miss, defaults.missPercent, "%", 0, 20, 1, "naturalMiss", set(&NaturalPlaying::missPercent, &NaturalPlaying::ManualSlips::missPercent), "Never"),
                Help{"How often a note doesn't come out as written.", "Clean playing.", "Clearly sloppy playing.", "1 to 3% sounds human."});
    auto* kind = new Dropdown(NaturalPlaying::missNames(), NaturalPlaying::missNames().value(int(kindNow)), "die");
    kind->setObjectName("naturalMissKind");
    kind->setDescriptions({"The note is skipped: nothing plays.", "A key right next to one of its keys plays instead: a slip of the finger.",
                           "Sometimes one, sometimes the other."});
    QObject::connect(kind, &Dropdown::changed, q, [kind, change, automaticMode] {
        const auto k = NaturalPlaying::Miss(std::max(0, kind->currentIndex()));
        change([k, automaticMode](NaturalPlaying& x) { (automaticMode ? x.miss : x.manual.miss) = k; });
    });
    rows << row(p, "What a miss does", "Skip the note, or hit a key next to it.", kind);
    rows << row(p, "Hesitations", automaticMode ? "The chance of a short hesitation before a note." : "The chance the note comes a little late after your press.",
                value(0, 30, hes, defaults.hesitatePercent, "%", 0, 30, 1, "naturalHesitate",
                      set(&NaturalPlaying::hesitatePercent, &NaturalPlaying::ManualSlips::hesitatePercent), "Never"),
                Help{automaticMode ? "Now and then a note comes a little late, as if the player had to think."
                                   : "Now and then the note sounds a moment after you press, as if your finger hesitated.",
                     "Never.", "Often.", {}});
    rows << row(p, "Longest hesitation", "How long a hesitation can be.",
                value(20, 3000, hesMs, defaults.hesitateMs, " ms", 50, 1000, 10, "naturalHesitateMs",
                      set(&NaturalPlaying::hesitateMs, &NaturalPlaying::ManualSlips::hesitateMs)),
                Help{"Each hesitation is between a third of this and this.", "Barely noticeable.", "Clear pauses.", {}});
    if (automaticMode)
        rows << row(p, "Tempo drift", "The tempo wanders slowly, up to this much faster or slower.",
                    value(0, 20, n.driftPercent, defaults.driftPercent, "%", 0, 20, 1, "naturalDrift",
                          [change](int v) { change([v](NaturalPlaying& x) { x.driftPercent = v; }); }, "None"),
                    Help{"Over several notes the tempo eases a little faster, then a little slower, never a metronome.", "Steady.", "Loose.", "3 to 5% feels human."});
    rows << row(p, "Accidental double strikes", "The chance a key is struck twice.",
                value(0, 10, dbl, defaults.doublePercent, "%", 0, 10, 1, "naturalDouble",
                      set(&NaturalPlaying::doublePercent, &NaturalPlaying::ManualSlips::doublePercent), "Never"),
                Help{"A key bounced by accident: the note sounds twice.", "Never.", "Often.", {}});
    if (detail() != Preferences::DetailLevel::Basic) {
        auto* harder = new Toggle(hard);
        harder->setObjectName("naturalDifficulty");
        QObject::connect(harder, &QAbstractButton::toggled, q, [this, change, automaticMode](bool v) {
            change([v, automaticMode](NaturalPlaying& x) { (automaticMode ? x.difficultyMisses : x.manual.difficultyMisses) = v; });
            toast(v ? "Harder passages miss more" : "Every passage misses alike", "sparkle");
            rebuild();
        });
        ControlRow* hr = row(p, "Harder passages miss more", "The miss chance rises where the sheet is demanding: many notes in a short time, "
                             "big chords, uneven rhythm.", harder,
                             Help{"Each note's miss chance is multiplied by how hard the notes around it are, up to three times the "
                                  "chance above at full strength, never more than 25%. Easy passages keep the chance as it is.",
                                  {}, {}, "With a 2% miss chance, a fast run of chords can reach about 6%."});
        hr->setObjectName("naturalDifficultyRow");
        rows << hr;
        auto* strength = value(0, 100, hardStrength, defaults.difficultyStrength, "%", 0, 100, 5, "naturalDifficultyStrength",
                               set(&NaturalPlaying::difficultyStrength, &NaturalPlaying::ManualSlips::difficultyStrength), "Off");
        ControlRow* sr = row(p, "How much more", "How strongly difficulty raises the miss chance.", strength,
                             Help{"0% leaves every passage alike. 100% lets the hardest passages miss three times as often as the chance above.",
                                  "Hard passages barely differ.", "Hard passages miss clearly more.", "50% is noticeable without being messy."});
        sr->setObjectName("naturalDifficultyStrengthRow");
        rows << sr;
        if (!hard) sr->setBlocked(QStringLiteral("Used when Harder passages miss more is on."));
    }
    for (ControlRow* r : rows) {
        r->setEnabled(on);
        if (compact) r->setVisible(on);
    }
    if (on && !compact && Preferences::instance().originalTiming()) {
        auto* note = makeLabel("Configuration is set to Original, so nothing is changed now: Humanization joins in when it's Configured.",
                               12, QFont::Normal, "3", true);
        note->setObjectName("naturalOriginalNote");
        p->body()->addWidget(note);
    }
    auto* about = new ::Panel("book", "How Humanization works", "The same slips every time for a variation. New variation picks others.");
    about->setObjectName("panel-natural-about");
    about->setAiry();
    about->body()->addWidget(makeLabel(automaticMode
        ? QStringLiteral("Humanization comes last, on top of every setting in this tab and every note's own settings. It never changes the "
                         "sheet: the Visual Viewer explains each slip on its note (“missed”, “slip”, “hesitation”). Original timing plays without it.")
        : QStringLiteral("Humanization comes last, on top of every setting in this tab and every note's own settings: a slip happens on the "
                         "press that plays the note. It never changes the sheet, and Original timing plays without it."),
        12, QFont::Normal, "2", true));
    return about;
}

void HumanizerPage::Impl::naturalModePanels() {
    using L = Preferences::DetailLevel;
    const NaturalMode n = Preferences::instance().naturalMode();
    builtNatural = n;
    const NaturalMode def;
    auto change = [this](const std::function<void(NaturalMode&)>& fn) {
        NaturalMode x = Preferences::instance().naturalMode();
        fn(x);
        builtNatural = NaturalMode::fromJson(x.toJson());
        Preferences::instance().setNaturalMode(x);
    };
    auto toggle = [this, change](bool on, const char* name, std::function<void(NaturalMode&, bool)> set, std::function<QString(bool)> said,
                                 bool rebuildAfter = false) {
        auto* t = new Toggle(on);
        t->setObjectName(QString::fromLatin1(name));
        QObject::connect(t, &QAbstractButton::toggled, q, [this, change, set, said, rebuildAfter](bool v) {
            change([set, v](NaturalMode& x) { set(x, v); });
            if (said) toast(said(v), "piano");
            if (rebuildAfter) QTimer::singleShot(0, q, [this] { rebuild(); });
        });
        return t;
    };
    const QString skipKeys = Preferences::instance().keyNames(Preferences::Action::Trigger);

    auto playbackDefault = [] {
        const NaturalMode c = Preferences::instance().naturalMode();
        const NaturalMode d;
        return c.ignoreCase == d.ignoreCase && c.chordWindowMs == d.chordWindowMs && c.wrong == d.wrong && c.extraWrong == d.extraWrong
               && c.allowSkip == d.allowSkip && c.followAhead == d.followAhead && c.forceCase == d.forceCase && c.chordCase == d.chordCase
               && c.ignoreWrong == d.ignoreWrong;
    };
    auto playbackReset = [this, change] {
        change([](NaturalMode& x) {
            const NaturalMode d;
            x.ignoreCase = d.ignoreCase; x.chordWindowMs = d.chordWindowMs; x.wrong = d.wrong;
            x.extraWrong = d.extraWrong; x.allowSkip = d.allowSkip; x.followAhead = d.followAhead;
            x.forceCase = d.forceCase; x.chordCase = d.chordCase; x.ignoreWrong = d.ignoreWrong;
        });
        rebuild();
    };
    if (::Panel* p = panel("naturalPlayback", "piano", compact ? "How notes count" : "Natural Playback",
                           "How your own playing is recognized: which keys count, chords, wrong notes, skipping and keeping your place.",
                           L::Basic, playbackDefault, playbackReset)) {
        row(p, "Force correct case", "On: the sheet's case is what plays. A key in the other case is kept from the game and the sheet's own key "
            "plays in its place. Off (the default): what you press is what plays.",
            toggle(n.forceCase, "naturalForceCase", [](NaturalMode& x, bool v) { x.forceCase = v; },
                   [](bool v) { return v ? QStringLiteral("The sheet's case always plays") : QStringLiteral("Keys play in the case you press them"); }, true),
            Help{"For a sheet that expects E (Shift) when you press e (or e when you hold Shift), shhh plays E. The other case isn't taken as the "
                 "same note: the note counts as assisted, not right. Works with or without Note Assist, in chords too.",
                 "Off: the case you press reaches the game.", "On: the sheet's case reaches the game, always.",
                 "Either case counts (below) is the other way to handle Shift: it accepts both cases and plays what you pressed."});
        row(p, "Both cases in a chord", "A chord with both cases of a key ([oO]) plays both when you press either one.",
            toggle(n.chordCase, "naturalChordCase", [](NaturalMode& x, bool v) { x.chordCase = v; },
                   [](bool v) { return v ? QStringLiteral("One key plays both cases in a chord like [oO]") : QStringLiteral("Chords like [oO] need both keys"); }),
            Help{"Shift can't be both down and up at once, so a chord like [oO] or [tT] can't be pressed as written. On: pressing o or O plays "
                 "o and O together, for every such pair in a chord.",
                 "Off (the default): each case is its own key to press.", "On: one press of either case plays both.", {}});
        row(p, "Ignore wrong notes", "On: a key that isn't the note's never reaches the game and doesn't count: no red note, no mistake.",
            toggle(n.ignoreWrong, "naturalIgnoreWrong", [](NaturalMode& x, bool v) { x.ignoreWrong = v; },
                   [](bool v) { return v ? QStringLiteral("Wrong notes are ignored: never played, never counted") : QStringLiteral("Wrong notes play and count"); }),
            Help{"Only right keys play: a wrong key is kept from the game, and the keys of a chord you got right play as usual without it. A key "
                 "of the next notes still counts when you play one of them in full (Keep up when you play ahead).",
                 "Off (the default): a wrong key reaches the game and the note counts as wrong.",
                 "On: wrong keys are silent and don't count against you.",
                 "Note Assist, when on, puts a wrong key right instead. Ignoring is for the keys it doesn't."});
        row(p, "Keys pressed together", "Keys pressed within this long of the first one are one chord. Later keys are the next note.",
            value(20, 400, n.chordWindowMs, def.chordWindowMs, " ms", 20, 200, 5, "naturalChordWindow",
                  [change](int v) { change([v](NaturalMode& x) { x.chordWindowMs = v; }); }),
            Help{"How close together the keys of a chord have to be pressed. A chord you complete sooner counts at once, without waiting.",
                 "Tighter: quick notes are never taken for a chord.", "Looser: slowly rolled chords still count as one.",
                 "60 ms suits most players. Raise it if your chords come out as separate notes."});
        auto* wrong = new Dropdown({"Wait for the right note", "Mark it and move on"}, n.wrong == NaturalMode::Wrong::MoveOn ? "Mark it and move on" : "Wait for the right note", "piano");
        wrong->setObjectName("naturalWrong");
        wrong->setDescriptions({"The note turns red and stays the one to play until you get it right (or skip it). A chord keeps the keys you got.",
                                "The note is marked wrong and the next one is up, like a performance that doesn't stop."});
        QObject::connect(wrong, &Dropdown::changed, q, [wrong, change] {
            const auto w = wrong->currentIndex() == 1 ? NaturalMode::Wrong::MoveOn : NaturalMode::Wrong::Wait;
            change([w](NaturalMode& x) { x.wrong = w; });
            toast(w == NaturalMode::Wrong::MoveOn ? QStringLiteral("Wrong notes are marked, then the next note is up")
                                                  : QStringLiteral("Wrong notes wait until you play them right"), "piano");
        });
        row(p, "Wrong notes", "What happens when you play something else, or only part of a chord.", wrong);
        row(p, "Extra keys make a chord wrong", "Off: keys pressed with a chord that aren't in it are ignored. On: they make it wrong.",
            toggle(n.extraWrong, "naturalExtraWrong", [](NaturalMode& x, bool v) { x.extraWrong = v; },
                   [](bool v) { return v ? QStringLiteral("A chord with extra keys is wrong") : QStringLiteral("Extra keys with a chord are ignored"); }));
        row(p, "Allow skipping", skipKeys.isEmpty() ? QStringLiteral("Skip (in the Autoplayer) passes over the note you're on, marking it skipped.")
                                                    : QStringLiteral("The trigger key (%1) and Skip in the Autoplayer pass over the note you're on, marking it skipped.").arg(skipKeys),
            toggle(n.allowSkip, "naturalAllowSkip", [](NaturalMode& x, bool v) { x.allowSkip = v; },
                   [](bool v) { return v ? QStringLiteral("Skipping is on: the trigger key passes over a note") : QStringLiteral("Skipping is off"); }),
            Help{"A reliable way past a note you can't get: in Natural playback the trigger key doesn't play anything, it skips.",
                 "Off: only playing a note moves you on.", "On: a skipped note is marked and the next one is up.", {}});
        row(p, "Keep up when you play ahead", "Playing one of the next notes in full moves your place there. The notes before it count as missed.",
            value(0, 3, n.followAhead, def.followAhead, " ahead", 0, 3, 1, "naturalFollowAhead",
                  [change](int v) { change([v](NaturalMode& x) { x.followAhead = v; }); }, "Never"),
            Help{"Keeps your place when you skip a note without meaning to: shhh looks this many notes ahead for what you played.",
                 "Never: only the note you're on counts.", "Further: bigger slips are followed, but a wrong note is likelier to be taken for a later one.",
                 "1 note catches the usual slip."});
        ControlRow* eitherCase = row(p, "Either case counts", "On: e and E count as the same note, Shift or not, and what you pressed plays. "
            "Off: Shift has to match: E is the black key above e.",
            toggle(n.ignoreCase, "naturalIgnoreCase", [](NaturalMode& x, bool v) { x.ignoreCase = v; },
                   [](bool v) { return v ? QStringLiteral("Upper and lowercase count as the same note") : QStringLiteral("Shift has to match the sheet"); }),
            Help{"Whether Shift matters when shhh compares your keys with the sheet. Each key still counts once: pressing e and E together is one note.",
                 "Off (the default): the sheet's case is the note you have to play.", "On: either case is right, so a forgotten Shift isn't a mistake. "
                 "With Note Assist on, the key in the wrong case is kept from the game and the sheet's own key plays instead.",
                 "Useful while learning a sheet, or on a game that ignores Shift."});
        eitherCase->setObjectName("naturalIgnoreCaseRow");
        if (n.forceCase) block(eitherCase, QStringLiteral("Force correct case is on: the sheet's case always plays, so the other case isn't accepted as it is."));
    }

    auto assistDefault = [] { return Preferences::instance().naturalMode().assist.enabled == NaturalMode::Assist{}.enabled
                                     && Preferences::instance().naturalMode().toJson().value("assist") == NaturalMode{}.toJson().value("assist"); };
    auto assistReset = [this, change] { change([](NaturalMode& x) { x.assist = NaturalMode::Assist{}; }); rebuild(); };
    if (::Panel* p = panel("noteAssist", "lifebuoy", "Note Assist",
                           "A wrong key is put right and a chord completed: shhh plays the sheet's note. Off by default, and only in Natural playback.",
                           L::Basic, assistDefault, assistReset)) {
        row(p, "Note Assist", "Off (the default): only what you play counts. On: a wrong key is put right, and a near miss completed, once.",
            toggle(n.assist.enabled, "assistEnabled", [](NaturalMode& x, bool v) { x.assist.enabled = v; },
                   [](bool v) { return v ? QStringLiteral("Note Assist is on") : QStringLiteral("Note Assist is off"); }, true),
            Help{"A wrong key you press is kept from the game and the right key plays in its place, for as long as you hold yours. Keys of a chord you "
                 "didn't press are added. A note it helps with counts as assisted. Right keys reach the game as you play them.", {}, {},
                 "Playing r for t: shhh plays t. Playing q and e of [qet] at 50% strength: shhh plays t."});
        QVector<ControlRow*> rows, closeness;
        rows << row(p, "Always play the right note", "On (the default): every wrong key is kept from the game and the note's own key plays "
                    "in its place, however far off. Off: only an attempt that came close enough is helped.",
                    toggle(n.assist.enforce, "assistEnforce", [](NaturalMode& x, bool v) { x.assist.enforce = v; },
                           [](bool v) { return v ? QStringLiteral("Note Assist always plays the right note") : QStringLiteral("Note Assist helps only near misses"); },
                           true),
                    Help{"The sheet's note is what reaches the game: a wrong key is never played, and the right one plays in its place for as long "
                         "as you hold yours, in its own case, in chords too. Strength, Any wrong key, Tolerance, Missed notes and Intensity are for "
                         "the other way: helping only when you came close.",
                         "Off: a key too far off reaches the game as you played it, and counts as wrong.",
                         "On: whatever you press, the note you're on plays.", {}});
        closeness << row(p, "Strength", "How much help: more strength, less of a note you need to get before shhh plays the rest.",
                    value(10, 100, n.assist.strength, def.assist.strength, "%", 10, 100, 5, "assistStrength",
                          [change](int v) { change([v](NaturalMode& x) { x.assist.strength = v; }); }),
                    Help{"You need at least (100 − strength)% of a note's keys, right or nearly right.", "10%: almost all of a chord first.",
                         "100%: one key of a chord is enough.", "50%: two keys of a three-key chord."});
        closeness << row(p, "Any wrong key", "On: every wrong key is put right, however far off. Off: only a key within the tolerance below.",
                    toggle(n.assist.anyKey, "assistAnyKey", [](NaturalMode& x, bool v) { x.assist.anyKey = v; },
                           [](bool v) { return v ? QStringLiteral("Note Assist puts any wrong key right") : QStringLiteral("Note Assist puts only near misses right"); },
                           true),
                    Help{"Which wrong keys Note Assist recognizes as an attempt at the note you're on. A key of one of the next notes is never taken "
                         "for a wrong one while Keep up when you play ahead is on: you went on ahead.",
                         "Off: a key far from the note reaches the game as you played it, and counts as wrong.",
                         "On (the default): whatever key you press, the note you're on plays.", {}});
        auto* tolerance = row(p, "Tolerance", "A key up to this many semitones from the right one counts as nearly right.",
                    value(0, 3, n.assist.tolerance, def.assist.tolerance, "", 0, 3, 1, "assistTolerance",
                          [change](int v) { change([v](NaturalMode& x) { x.assist.tolerance = v; }); }, "Exact keys only"),
                    Help{"How far off a key may be and still count as nearly right, when Any wrong key is off.", "Exact: only the right keys count.",
                         "Wider: slips further away are put right.", "1 semitone catches a neighboring key."});
        closeness << tolerance;
        const QStringList scopes{"Single notes", "Chords", "Both"};
        auto* scope = new Dropdown(scopes, scopes.value(int(n.assist.scope)), "layers");
        scope->setObjectName("assistScope");
        scope->setDescriptions({"Only notes of one key.", "Only chords of two or more keys.", "Every note."});
        QObject::connect(scope, &Dropdown::changed, q, [scope, change] {
            const auto sc = NaturalMode::Assist::Scope(std::clamp(scope->currentIndex(), 0, 2));
            change([sc](NaturalMode& x) { x.assist.scope = sc; });
        });
        rows << row(p, "Helps with", "Which notes Note Assist completes.", scope);
        rows << row(p, "Partial chords", "Plays the keys of a chord you didn't press at all, when you got enough of it.",
                    toggle(n.assist.partial, "assistPartial", [](NaturalMode& x, bool v) { x.assist.partial = v; }, {}));
        closeness << row(p, "Missed notes", "Plays the right key in place of a wrong one you pressed (any wrong key, or one within the tolerance).",
                    toggle(n.assist.missed, "assistMissed", [](NaturalMode& x, bool v) { x.assist.missed = v; }, {}));
        closeness << row(p, "Intensity", "How much of what's missing shhh plays.",
                    value(25, 100, n.assist.intensity, def.assist.intensity, "%", 25, 100, 5, "assistIntensity",
                          [change](int v) { change([v](NaturalMode& x) { x.assist.intensity = v; }); }),
                    Help{"100% plays every missing key. Less plays only some of them (always at least one).", "A gentle nudge.", "The whole note.", {}});
        rows << row(p, "Right keys play as you press them", "On: a right key reaches the game the moment you press it. Off: Note Assist plays "
                    "every note: your keys are kept from the game and the note plays in their place.",
                    toggle(n.assist.ownKeys, "assistOwnKeys", [](NaturalMode& x, bool v) { x.assist.ownKeys = v; },
                           [](bool v) { return v ? QStringLiteral("Your right keys reach the game as you press them")
                                                 : QStringLiteral("Note Assist plays every note in place of your keys"); }),
                    Help{"Whether pressing the right note yourself is allowed to reach the game, or Note Assist plays every note for you.",
                         "Off: each key you press is held back until its attempt is judged, then the sheet's own keys play, exactly as written, "
                         "in the sheet's case, as long as you hold your keys.",
                         "On (the default): your right keys play untouched. Only wrong ones are put right.", {}});
        for (ControlRow* r : rows + closeness) if (!n.assist.enabled) block(r, QStringLiteral("Used when Note Assist is on."));
        if (n.assist.enabled && n.assist.enforce)
            for (ControlRow* r : closeness)
                block(r, QStringLiteral("Always play the right note is on: every wrong key is put right. Turn it off to help only near misses."));
        else if (n.assist.enabled && n.assist.anyKey)
            block(tolerance, QStringLiteral("Any wrong key is put right. Turn Any wrong key off to use a tolerance."));
    }

    auto feedbackDefault = [] {
        const NaturalMode c = Preferences::instance().naturalMode();
        const NaturalMode d;
        return c.showWrong == d.showWrong && c.showDone == d.showDone && c.showAssist == d.showAssist && c.showInput == d.showInput;
    };
    auto feedbackReset = [this, change] {
        change([](NaturalMode& x) { const NaturalMode d; x.showWrong = d.showWrong; x.showDone = d.showDone; x.showAssist = d.showAssist; x.showInput = d.showInput; });
        rebuild();
    };
    if (::Panel* p = panel("naturalFeedback", "eye", "Visual Feedback",
                           "What the Autoplayer and the Visual Viewer show as you play.", L::Basic, feedbackDefault, feedbackReset)) {
        row(p, "Wrong notes in red", "A note you got wrong turns red.",
            toggle(n.showWrong, "feedbackWrong", [](NaturalMode& x, bool v) { x.showWrong = v; }, {}));
        row(p, "Mark notes you've played", "Notes you got right are marked done, in green.",
            toggle(n.showDone, "feedbackDone", [](NaturalMode& x, bool v) { x.showDone = v; }, {}));
        row(p, "Mark assisted notes", "Notes Note Assist completed are marked in the accent color.",
            toggle(n.showAssist, "feedbackAssist", [](NaturalMode& x, bool v) { x.showAssist = v; }, {}));
        row(p, "Show what you play", "Under the notes, the keys shhh heard and how they counted, as you play.",
            toggle(n.showInput, "feedbackInput", [](NaturalMode& x, bool v) { x.showInput = v; }, {}));
    }

    auto* about = new ::Panel("book", "How Natural playback works", "You play and shhh keeps your place.");
    about->setObjectName("panel-naturalMode-about");
    about->setAiry();
    about->setCollapsible(false);
    about->body()->addWidget(makeLabel(QStringLiteral(
        "Choose Natural in the Autoplayer and press Start. Then play the sheet in your game as you normally would: your keys reach the "
        "game untouched, and shhh compares each note or chord you play with the next one in the sheet.\n\n"
        "Right notes are marked done and your place moves on. Wrong ones turn red. Skipped notes are marked too. Chords count when "
        "their keys come together. A {run} is played note by note.\n\n"
        "shhh never plays the sheet for you in Natural mode. Only Note Assist, when it's on, adds the part of a note you nearly got."),
        12, QFont::Normal, "2", true));
    side->addWidget(about);
    auto* use = new Button(Autoplayer::instance().natural() ? QStringLiteral("Open the Autoplayer") : QStringLiteral("Play in Natural mode"),
                           "piano", Button::Secondary, true);
    use->setObjectName("useNaturalMode");
    QObject::connect(use, &QAbstractButton::clicked, q, [] {
        Autoplayer::instance().setMode(Autoplayer::Mode::Natural);
        navigateTo("autoplayer");
    });
    side->addWidget(use, 0, Qt::AlignLeft);
}

void HumanizerPage::Impl::rebuild() {
    stale = false;
    build();
    layOutNow(q, {content, side});
}

void HumanizerPage::Impl::build() {
    builtFor = sheetKey();
    builtLevel = int(detail());
    builtHold = int(Preferences::instance().holdNote()) | int(Preferences::instance().holdNoteKeepsLength()) << 1
                         | int(Preferences::instance().autoScheduling()) << 2 | Preferences::instance().autoCountdownSec() << 3;
    Library::clearLayout(content);
    Library::clearLayout(side);
    pressPreview = nullptr;
    timingPreview = nullptr;
    comparison = nullptr;
    bracketText = nullptr;
    totals = nullptr;
    playTiming = nullptr;
    manual = HumanizerStore::instance().manual();
    autoProfile = HumanizerStore::instance().automatic();
    refreshBar();
    using L = Preferences::DetailLevel;
    const int kMax = DelayPattern::kMaxMs;
    QWidget* naturalAbout = nullptr;
    if (natural) {
        naturalModePanels();
        velocityPanel();
        content->addStretch(1);
        side->addStretch(1);
        return;
    }
    if (!automatic) {
        ManualProfile& m = manual;
        const ManualProfile def;
        naturalAbout = buildNatural(false);
        auto single = [](const DelayPattern& p) { return p.length() <= 1 && !p.randomized(); };
        if (::Panel* p = panel("presses", "keypress", "Key presses", "What happens between your key press and the note.", L::Basic,
                             [this, def] { return manual.press.isEmpty() && manual.variationMs == def.variationMs && manual.intensity == def.intensity; },
                             [this, def] { manual.press = def.press; manual.variationMs = def.variationMs; manual.intensity = def.intensity; saveManual("reset"); rebuild(); })) {
            auto* press = value(0, kMax, m.press.at(0, 0), 0, " ms", 0, 250, 5, "pressDelay",
                                [this](int v) { manual.press = DelayPattern(v); saveManual("press"); refreshPreview(); });
            ControlRow* r = row(p, "Delay after the press", "How long after your key press the note sounds.", press,
                Help{"The wait between pressing a trigger key and the note sounding.", "0 plays the note the instant you press.",
                     "Notes trail your presses, like a relaxed player.", "30 ms is barely noticeable. 120 ms feels clearly laid back."});
            if (!single(m.press)) r->setBlocked(patternText(compact, m.press));
            row(p, "Variation", "A little randomness in every delay, so notes don't sound mechanical.",
                value(0, 500, m.variationMs, 0, " ms", 0, 100, 1, "manualVariation",
                      [this](int v) { manual.variationMs = v; saveManual("variation"); refreshPreview(); }, "None"),
                Help{"A random amount, up to this much, added to or taken from each delay, different for every note.",
                     "Every note is timed exactly the same.", "Timing wanders more, like a person playing.",
                     "± 10 ms sounds natural. ± 60 ms starts to sound sloppy."});
            auto* intensity = value(0, 200, m.intensity, 100, "%", 0, 200, 5, nullptr,
                                    [this](int v) { manual.intensity = v; saveManual("intensity"); refreshPreview(); });
            intensity->slider()->setObjectName("manualIntensity");
            row(p, "Intensity", "How much of the randomness is used, without changing the settings themselves.", intensity,
                Help{"Scales every random variation of this configuration at once.", "0% plays everything exactly, every time.",
                     "200% makes every variation twice as wide.", "Turn it down for a tidy take, up for a loose one."});
        }
        if (::Panel* p = panel("chords", "spread", "Chords and runs", "How [chords] and {runs} spread out within one press.", L::Basic,
                             [this, def] { return manual.roll.isEmpty() && manual.run == def.run && manual.chordVariationMs == def.chordVariationMs; },
                             [this, def] { manual.roll = def.roll; manual.run = def.run; manual.chordVariationMs = def.chordVariationMs;
                                           saveManual("reset"); rebuild(); })) {
            auto* roll = value(0, 2000, m.roll.at(0, 0), 0, " ms", 0, 120, 1, "chordSpread",
                               [this](int v) { manual.roll = v ? DelayPattern(v) : DelayPattern(); saveManual("roll"); refreshPreview(); }, "Together");
            ControlRow* r = row(p, "Chord spread", "Time between the keys of a chord, lowest first, like a rolled chord.", roll,
                Help{"How far apart the keys of a [chord] are pressed.", "0 strikes every key together.",
                     "The chord ripples upward, one key after another.", "8 ms sounds human. 40 ms sounds like a harp."});
            if (!single(m.roll)) r->setBlocked(patternText(compact, m.roll));
            row(p, "Chord key variation", "Each key of a chord after the first comes up to this much later, at random. The first key is always on time.",
                value(0, 200, m.chordVariationMs, 0, " ms", 0, 60, 1, "manualChordVariation",
                      [this](int v) { manual.chordVariationMs = v; saveManual("chord variation"); refreshPreview(); }, "None"),
                Help{"A little randomness inside every [chord]: the keys after the first each come a random amount later, never earlier, "
                     "so they keep their order.", "Every chord's keys land exactly as spread.", "Chords sound looser, like real fingers.",
                     "3 to 8 ms is barely audible but human. 30 ms is clearly loose."});
            auto* run = value(0, 5000, m.run.at(0, 0), 100, " ms", 20, 300, 5, "runSpacing",
                              [this](int v) { manual.run = DelayPattern(v); saveManual("run"); refreshPreview(); });
            ControlRow* rr = row(p, "Run spacing", "Time between the notes of a {run}, which plays on its own after one press.", run,
                Help{"The gap between the notes of a {run}.", "Quicker runs.", "Slower runs.",
                     "{asd} at 100 ms takes 0.2 s from the first note to the last."});
            if (!single(m.run)) rr->setBlocked(patternText(compact, m.run));
        }
        if (::Panel* p = panel("holding", "tie", "Holding keys", Preferences::instance().keyRepeater().enabled
                                 ? QStringLiteral("The Key Repeater is on: held keys repeat as set in Settings.")
                                 : QStringLiteral("The Key Repeater is off: every press plays once, however long it's held."), L::Basic); p && compact) {
            auto* repeats = new Toggle(Preferences::instance().keyRepeater().enabled);
            repeats->setObjectName("compactRepeater");
            QObject::connect(repeats, &QAbstractButton::toggled, q, [](bool on) {
                KeyRepeater r = Preferences::instance().keyRepeater();
                r.enabled = on;
                Preferences::instance().setKeyRepeater(r);
            });
            QObject::connect(&Preferences::instance(), &Preferences::changed, repeats,
                             [repeats] { repeats->setCheckedSilently(Preferences::instance().keyRepeater().enabled); });
            row(p, "Key Repeater", "Held keys repeat, the way Settings has them", repeats);
        } else if (p) {
            auto* open = new Button("Key Repeater settings", "arrow-up-right", Button::Secondary, true);
            open->setObjectName("openRepeater");
            QObject::connect(open, &QAbstractButton::clicked, q, [] {
                navigateTo("settings");
                emit Bus::instance().revealSetting("repeater");
            });
            row(p, "Key Repeater", "What holding a trigger key or the repeat key does is set in Settings.", open);
        }
        if (::Panel* p = panel("length", "note-length", "Note length", "How long each note's keys stay down, and how much that varies.", L::Basic,
                             [this, def] { return manual.lengthMode == def.lengthMode && manual.lengthMs == def.lengthMs
                                                  && manual.lengthVariationMs == def.lengthVariationMs; },
                             [this, def] { manual.lengthMode = def.lengthMode; manual.lengthMs = def.lengthMs;
                                           manual.lengthVariationMs = def.lengthVariationMs; saveManual("reset"); rebuild(); })) {
            const bool held = Preferences::instance().holdNote();
            const QVector<NoteLength> modes = noteLengthModes(false);
            QStringList names, descriptions;
            for (NoteLength md : modes) { names << noteLengthName(md); descriptions << noteLengthDescription(md); }
            auto* mode = new Dropdown(names, noteLengthName(NoteLength(m.lengthMode)), "note-length");
            mode->setObjectName("manualLengthMode");
            mode->setDescriptions(descriptions);
            QObject::connect(mode, &Dropdown::changed, q, [this, mode, modes] {
                manual.lengthMode = int(modes.value(std::max(0, mode->currentIndex())));
                saveManual("length mode");
                rebuild();
            });
            row(p, "Length", "Where each note's length comes from when you press the trigger key.", mode,
                Help{"How long a note's keys are held after your press.", {}, {},
                     "Key hold uses the playback profile (30 ms for Normal). As written sustains each note for the length the sheet gives it."});
            auto* length = value(10, 10000, m.lengthMs, 120, " ms", 10, 1000, 10, "manualLength",
                                 [this](int v) { manual.lengthMs = v; saveManual("length"); refreshPreview(); });
            ControlRow* lengthRow = row(p, "Fixed length", "How long every note is held.", length,
                Help{"The time between a note's keys going down and coming up.", "Short, detached notes.", "Long, connected notes.", {}});
            if (NoteLength(m.lengthMode) != NoteLength::Fixed) block(lengthRow, QStringLiteral("Used when Length is Fixed."));
            ControlRow* variationRow = row(p, "Length variation", "A random difference in each note's length.",
                value(0, 1000, m.lengthVariationMs, 0, " ms", 0, 200, 5, "manualLengthVariation",
                      [this](int v) { manual.lengthVariationMs = v; saveManual("length variation"); refreshPreview(); }, "None"),
                Help{"Each note is held up to this much longer or shorter, never less than 10 ms.", "Every note the same length.",
                     "Lengths differ more from note to note, like a person playing.", "± 20 ms on a 120 ms length is subtle."});
            if (NoteLength(m.lengthMode) == NoteLength::AsWritten) block(variationRow, QStringLiteral("As written already gives every note its length."));
            if (held && compact) {
                auto* note = makeLabel("While you hold a trigger key, its note keeps sounding.", 11, QFont::Normal, "3", true);
                note->setObjectName("lengthHoldNote");
                note->setContentsMargins(0, 2, 0, 9);
                p->body()->addWidget(note);
            } else if (held) {
                auto* note = makeLabel(NoteLength(m.lengthMode) == NoteLength::Profile && !Preferences::instance().holdNoteKeepsLength()
                                           ? "Holding a trigger key holds the note (Settings › Key Repeater): it lasts as long as the key. "
                                             "Choose another length to make that the shortest a note can be."
                                           : "Holding a trigger key holds the note (Settings › Key Repeater): it lasts as long as the key, "
                                             "and never less than its length here.", 12, QFont::Normal, "3", true);
                note->setObjectName("lengthHoldNote");
                p->body()->addWidget(note);
            }
        }
        if (::Panel* p = panel("patterns", "steps", "Delay patterns", "Delays that change from note to note, key to key, or step to step.", L::Advanced,
                             [this, def] { return manual.press.isEmpty() && manual.roll.isEmpty() && manual.run == def.run && manual.maxPressMs == def.maxPressMs; },
                             [this, def] { manual.press = def.press; manual.roll = def.roll; manual.run = def.run; manual.maxPressMs = def.maxPressMs; saveManual("reset"); rebuild(); })) {
            const Help patternHelp{"A list of delays used in turn. 40;60;80 cycles through the three. 30-50 picks a value in between each time. "
                                   "100*2;50 repeats a value.", {}, {}, "0-15 gives each press a small, different wait."};
            auto* pressField = new PatternField(m.press, "e.g. 0-15");
            pressField->changed = [this](const DelayPattern& pt) { manual.press = pt; saveManual("press pattern"); refreshPreview(); };
            row(p, "Press delay  < >", "By note: the first note uses the first value, and so on.", pressField, patternHelp);
            auto* rollField = new PatternField(m.roll, "e.g. 6;10");
            rollField->changed = [this](const DelayPattern& pt) { manual.roll = pt; saveManual("roll pattern"); refreshPreview(); };
            row(p, "Chord spread  [ ]", "By key: between the 1st and 2nd key, the 2nd and 3rd…", rollField, patternHelp);
            auto* runField = new PatternField(m.run, "e.g. 120;90;90");
            runField->changed = [this](const DelayPattern& pt) { manual.run = pt; saveManual("run pattern"); refreshPreview(); };
            row(p, "Run spacing  { }", "Between the 1st and 2nd note of the run, the 2nd and 3rd…", runField, patternHelp);
            row(p, "Longest press delay", "No note waits longer than this after its press, whatever rules add.",
                value(0, kMax, m.maxPressMs, 1000, " ms", 0, 2000, 50, "maxPressDelay",
                      [this](int v) { manual.maxPressMs = v; saveManual("max"); refreshPreview(); }),
                Help{"A ceiling on the delay after a press.", "Keeps notes close to your presses even when rules add time.",
                     "Allows long, dramatic waits.", {}});
        }
        phrasesPanel(false);
        sectionsPanel(false);
        if (::Panel* p = panel("brackets", "brackets", "Bracket configuration", "All three patterns in one line: <press delay> [chord spread] {run spacing}.",
                             L::Expert)) {
            auto* edit = new QLineEdit(m.bracketConfig());
            edit->setObjectName("bracketConfig");
            edit->setAccessibleName("Bracket configuration");
            edit->setFont(sheetFont(13));
            edit->setToolTip("Leave a block out to keep its current value. Press Enter to apply.");
            auto* status = makeLabel("Press Enter or Apply. Blocks you leave out keep their values.", 12, QFont::Normal, "3", true);
            auto* apply = new Button("Apply", "check", Button::Secondary, true);
            auto doApply = [this, edit, status] {
                QString err;
                int pos = 0;
                ManualProfile next = manual;
                if (!ManualProfile::applyBracketConfig(edit->text(), &next, &err, &pos)) {
                    status->setText(QStringLiteral("Column %1: %2").arg(pos + 1).arg(err));
                    status->setProperty("tone", "1");
                    status->style()->unpolish(status);
                    status->style()->polish(status);
                    return;
                }
                manual = next;
                saveManual("brackets");
                edit->setText(manual.bracketConfig());
                status->setText("Applied");
                status->setProperty("tone", "3");
                status->style()->unpolish(status);
                status->style()->polish(status);
                refreshPreview();
            };
            QObject::connect(apply, &QAbstractButton::clicked, q, doApply);
            QObject::connect(edit, &QLineEdit::returnPressed, q, doApply);
            auto* line = new QHBoxLayout;
            line->setContentsMargins(0, 8, 0, 4);
            line->addWidget(edit, 1);
            line->addWidget(apply);
            p->body()->addLayout(line);
            p->body()->addWidget(status);
        }
        rulesPanel(false);
    } else {
        AutoProfile& a = autoProfile;
        const AutoProfile def;
        naturalAbout = buildNatural(true);
        if (::Panel* p = panel("pace", "metronome", "Pace", "Where the timing of a text sheet comes from. Imported MIDI files bring their own.", L::Basic,
                             [this, def] { return autoProfile.baseDelayMs == def.baseDelayMs && autoProfile.tempoPercent == def.tempoPercent
                                                  && autoProfile.useSourceTiming == def.useSourceTiming && autoProfile.countdownSec == def.countdownSec; },
                             [this, def] { autoProfile.baseDelayMs = def.baseDelayMs; autoProfile.tempoPercent = def.tempoPercent;
                                           autoProfile.useSourceTiming = def.useSourceTiming; autoProfile.countdownSec = def.countdownSec;
                                           saveAuto("reset"); rebuild(); })) {
            row(p, "Time between notes", "The basic gap from one note to the next in a text sheet.",
                value(10, kMax, a.baseDelayMs, 300, " ms", 50, 1500, 10, "baseDelay",
                      [this](int v) { autoProfile.baseDelayMs = v; saveAuto("base"); refreshPreview(); }),
                Help{"The gap between notes of a text sheet, before rests, variation and the rest.", "Faster playback.", "Slower playback.",
                     "300 ms is about 200 notes a minute."});
            row(p, "Speed", "Scales every gap: 100% as written, 200% twice as fast.",
                value(25, 400, a.tempoPercent, 100, "%", 25, 400, 5, "tempo",
                      [this](int v) { autoProfile.tempoPercent = v; saveAuto("tempo"); refreshPreview(); }),
                Help{"Speeds up or slows down every gap of this profile.", "Below 100%: slower.", "Above 100%: faster.",
                     "At 200% a 300 ms gap becomes 150 ms. The Autoplayer's speed applies on top."});
            auto* source = new Toggle(a.useSourceTiming);
            source->setObjectName("useSourceTiming");
            QObject::connect(source, &QAbstractButton::toggled, q, [this](bool on) {
                autoProfile.useSourceTiming = on;
                saveAuto("source");
                refreshPreview();
                toast(on ? "MIDI sheets follow their own rhythm" : "MIDI sheets are timed like text sheets", "sound");
            });
            row(p, "Follow MIDI timing", "Sheets imported from MIDI play with the file's own rhythm.", source,
                Help{"Uses the note timing stored with a sheet imported from a MIDI file.", "Off: timed from the gap above, like a text sheet.",
                     "On: plays the file's rhythm (still shaped by speed, variation and rules).", {}});
            if (compact) {
                auto* wait = new Toggle(Preferences::instance().autoScheduling());
                wait->setObjectName("compactScheduling");
                QObject::connect(wait, &QAbstractButton::toggled, q, [](bool on) { Preferences::instance().setAutoScheduling(on); });
                row(p, "Countdown", QStringLiteral("Waits %1 s before the first note").arg(Preferences::instance().autoCountdownSec()), wait);
            } else {
                auto* sched = new Button("Scheduling settings", "arrow-up-right", Button::Secondary, true);
                sched->setObjectName("openScheduling");
                QObject::connect(sched, &QAbstractButton::clicked, q, [] {
                    navigateTo("settings");
                    emit Bus::instance().revealSetting("autoScheduling");
                });
                row(p, "Countdown", Preferences::instance().autoScheduling()
                        ? QStringLiteral("Scheduling is on: %1 s before the first note.").arg(Preferences::instance().autoCountdownSec())
                        : QStringLiteral("Scheduling is off: playback starts at once."), sched);
            }
        }
        if (::Panel* p = panel("pauses", "rest", "Rests in the sheet", "Dashes, line breaks and bar lines in a text sheet become rests.", L::Basic,
                             [this, def] { return autoProfile.dashPauseMs == def.dashPauseMs && autoProfile.linePauseMs == def.linePauseMs && autoProfile.barPauseMs == def.barPauseMs; },
                             [this, def] { autoProfile.dashPauseMs = def.dashPauseMs; autoProfile.linePauseMs = def.linePauseMs; autoProfile.barPauseMs = def.barPauseMs;
                                           saveAuto("reset"); rebuild(); })) {
            row(p, "Each dash", "Added for every - between two notes.",
                value(0, kMax, a.dashPauseMs, 150, " ms", 0, 1000, 10, "dashPause",
                      [this](int v) { autoProfile.dashPauseMs = v; saveAuto("dash"); refreshPreview(); }),
                Help{"Extra time for each dash: t - y waits once, t -- y twice.", "Dashes barely pause.", "Dashes become clear rests.", {}});
            row(p, "Each line break", "Added where a new line starts. None by default: a new line is only how the sheet is laid out.",
                value(0, kMax, a.linePauseMs, 0, " ms", 0, 1000, 10, "linePause",
                      [this](int v) { autoProfile.linePauseMs = v; saveAuto("line"); refreshPreview(); }),
                Help{"Extra time at the end of each line of the sheet.", "Lines run into each other.", "A breath between lines, like phrases.", {}});
            if (detail() != L::Basic)
                row(p, "Each bar line", "Added for every | between two notes.",
                    value(0, kMax, a.barPauseMs, 0, " ms", 0, 1000, 10, "barPause",
                          [this](int v) { autoProfile.barPauseMs = v; saveAuto("bar"); refreshPreview(); }, "None"),
                    Help{"Extra time for each bar line.", "Bar lines are only visual.", "Bars are separated by a short rest.", {}});
        }
        if (::Panel* p = panel("length", "note-length", "Note length", "How long each note's keys stay down, and the gap before a key plays again.", L::Basic,
                             [this, def] { return autoProfile.lengthMode == def.lengthMode && autoProfile.lengthMs == def.lengthMs
                                                  && autoProfile.lengthVariationMs == def.lengthVariationMs && autoProfile.releaseGapMs == def.releaseGapMs; },
                             [this, def] { autoProfile.lengthMode = def.lengthMode; autoProfile.lengthMs = def.lengthMs;
                                           autoProfile.lengthVariationMs = def.lengthVariationMs; autoProfile.releaseGapMs = def.releaseGapMs;
                                           saveAuto("reset"); rebuild(); })) {
            const NoteLength lm = NoteLength(a.lengthMode);
            const QVector<NoteLength> modes = noteLengthModes(true);
            QStringList names, descriptions;
            for (NoteLength md : modes) { names << noteLengthName(md); descriptions << noteLengthDescription(md); }
            auto* mode = new Dropdown(names, noteLengthName(lm), "note-length");
            mode->setObjectName("autoLengthMode");
            mode->setDescriptions(descriptions);
            QObject::connect(mode, &Dropdown::changed, q, [this, mode, modes] {
                autoProfile.lengthMode = int(modes.value(std::max(0, mode->currentIndex())));
                saveAuto("length mode");
                rebuild();
            });
            row(p, "Length", "Where each note's length comes from.", mode,
                Help{"How long a note's keys are held after they're pressed.", {}, {},
                     "Until the next note gives smooth, legato playing. Fixed 200 ms gives even, ringing notes."});
            auto* length = value(10, 10000, a.lengthMs, 120, " ms", 10, 1000, 10, "autoLength",
                                 [this](int v) { autoProfile.lengthMs = v; saveAuto("length"); refreshPreview(); });
            const bool lastOnly = lm == NoteLength::UntilNext || lm == NoteLength::AsWritten;
            ControlRow* lengthRow = row(p, lastOnly ? "Last note's length" : "Fixed length",
                                        lastOnly ? "The last note has no next note to wait for: it's held this long (unless a MIDI file gives its length)."
                                                                    : "How long every note is held.", length,
                Help{"The time between a note's keys going down and coming up.", "Short, detached notes.", "Long, connected notes.", {}});
            if (lm == NoteLength::Profile) block(lengthRow, QStringLiteral("Used when Length is As written, Fixed or Until the next note."));
            ControlRow* variationRow = row(p, "Length variation", "A random difference in each note's length.",
                value(0, 1000, a.lengthVariationMs, 0, " ms", 0, 200, 5, "autoLengthVariation",
                      [this](int v) { autoProfile.lengthVariationMs = v; saveAuto("length variation"); refreshPreview(); }, "None"),
                Help{"Each note is held up to this much longer or shorter, never less than 10 ms.", "Every note the same length.",
                     "Lengths differ more from note to note.", "± 20 ms on a 120 ms length is subtle."});
            if (lastOnly) block(variationRow, QStringLiteral("This length already fits every note to the music."));
            row(p, "Gap before a key plays again", "A key still down when it's needed again is let go this long before.",
                value(0, 1000, a.releaseGapMs, 20, " ms", 0, 200, 5, "releaseGap",
                      [this](int v) { autoProfile.releaseGapMs = v; saveAuto("release gap"); refreshPreview(); }, "None"),
                Help{"Keeps releases and presses apart, so a repeated key is always heard as a new note. With Until the next note, "
                     "every note is let go this long before the next one starts.", "Notes join up as closely as possible.",
                     "A clearer break between notes.", "20 ms is enough for games to see the key come up."});
        }
        if (::Panel* p = panel("variation", "die", "Timing variation", "Random, human-like differences between gaps.", L::Basic,
                             [this, def] { return autoProfile.variationMs == def.variationMs && autoProfile.intensity == def.intensity
                                                  && autoProfile.variationPercent == def.variationPercent && autoProfile.chordVariationMs == def.chordVariationMs; },
                             [this, def] { autoProfile.variationMs = def.variationMs; autoProfile.intensity = def.intensity; autoProfile.variationPercent = def.variationPercent;
                                           autoProfile.chordVariationMs = def.chordVariationMs; saveAuto("reset"); rebuild(); })) {
            row(p, "Variation", "Random time added to or taken from each gap.",
                value(0, 1000, a.variationMs, 0, " ms", 0, 200, 1, "autoVariation",
                      [this](int v) { autoProfile.variationMs = v; saveAuto("variation"); refreshPreview(); }, "None"),
                Help{"Each gap changes by a random amount up to this much, earlier or later.", "Even, metronome-like timing.",
                     "Looser, more human timing.", "± 15 ms feels natural. ± 80 ms sounds hesitant."});
            row(p, "Chord key variation", "Each key of a chord after the first comes up to this much later, at random. The first key is always on time.",
                value(0, 200, a.chordVariationMs, 0, " ms", 0, 60, 1, "autoChordVariation",
                      [this](int v) { autoProfile.chordVariationMs = v; saveAuto("chord variation"); refreshPreview(); }, "None"),
                Help{"A little randomness inside every [chord]: the keys after the first each come a random amount later, never earlier, "
                     "so they keep their order.", "Every chord's keys land exactly as spread.", "Chords sound looser, like real fingers.",
                     "3 to 8 ms is barely audible but human. 30 ms is clearly loose."});
            auto* intensity = value(0, 200, a.intensity, 100, "%", 0, 200, 5, nullptr,
                                    [this](int v) { autoProfile.intensity = v; saveAuto("intensity"); refreshPreview(); });
            intensity->slider()->setObjectName("autoIntensity");
            row(p, "Intensity", "How much of the randomness is used, without changing the settings themselves.", intensity,
                Help{"Scales every random variation of this configuration at once.", "0% plays everything exactly, every time.",
                     "200% makes every variation twice as wide.", "Turn it down for a tidy take, up for a loose one."});
            if (detail() != L::Basic)
                row(p, "Variation in proportion", "Random change as a share of each gap: long gaps vary more than short ones.",
                    value(0, 50, a.variationPercent, 0, "%", 0, 50, 1, "variationPercent",
                          [this](int v) { autoProfile.variationPercent = v; saveAuto("variation %"); refreshPreview(); }, "None"),
                    Help{"Each gap changes by up to this share of itself.", "Off: only the fixed variation above.",
                         "Long pauses wander more, quick notes stay tight.", "10% lets a 1 s rest vary by ± 100 ms."});
        }
        if (::Panel* p = panel("limits", "limits", "Limits", "The shortest and longest gap allowed, applied last, after everything else.", L::Advanced,
                             [this, def] { return autoProfile.minDelayMs == def.minDelayMs && autoProfile.maxDelayMs == def.maxDelayMs; },
                             [this, def] { autoProfile.minDelayMs = def.minDelayMs; autoProfile.maxDelayMs = def.maxDelayMs; saveAuto("reset"); rebuild(); })) {
            ValueControl* lo = value(0, kMax, a.minDelayMs, 20, " ms", 0, 500, 5, "minDelay", {});
            ValueControl* hi = value(0, 60000, a.maxDelayMs, 5000, " ms", 500, 10000, 100, "maxDelay", {});
            QObject::connect(lo, &ValueControl::valueChanged, q, [this, hi](int v) {
                autoProfile.minDelayMs = v;
                if (autoProfile.maxDelayMs < v) { autoProfile.maxDelayMs = v; hi->setValue(v); notifyInfo("The longest gap was raised to match", "limits"); }
                saveAuto("min");
                refreshPreview();
            });
            QObject::connect(hi, &ValueControl::valueChanged, q, [this, hi](int v) {
                if (v < autoProfile.minDelayMs) { v = autoProfile.minDelayMs; hi->setValue(v); notifyInfo("The longest gap can't be shorter than the shortest", "limits"); }
                autoProfile.maxDelayMs = v;
                saveAuto("max");
                refreshPreview();
            });
            row(p, "Shortest gap", "No two notes come closer together than this.", lo,
                Help{"A floor for every gap, after rules and variation.", "Allows very quick notes.", "Keeps fast passages from blurring.", {}});
            row(p, "Longest gap", "No rest lasts longer than this.", hi,
                Help{"A ceiling for every gap, after rules and variation.", "Long rests are cut short.", "Allows long, dramatic rests.", {}});
        }
        if (::Panel* p = panel("chords", "spread", "Chords, runs and sequences", "Spreading chords and runs, and gaps that follow a pattern.", L::Advanced,
                             [this, def] { return autoProfile.sequence.isEmpty() && autoProfile.run == def.run && autoProfile.roll.isEmpty()
                                                  && autoProfile.chordExtraMs == 0 && autoProfile.runExtraMs == 0; },
                             [this, def] { autoProfile.sequence = def.sequence; autoProfile.run = def.run; autoProfile.roll = def.roll;
                                           autoProfile.chordExtraMs = def.chordExtraMs; autoProfile.runExtraMs = def.runExtraMs; saveAuto("reset"); rebuild(); })) {
            const Help patternHelp{"A list of delays used in turn. 40;60;80 cycles through the three. 30-50 picks a value in between each time. "
                                   "100*2;50 repeats a value.", {}, {}, "300;250;350 gives a gentle, uneven pulse."};
            auto* seq = new PatternField(a.sequence, "empty: the time between notes");
            seq->changed = [this](const DelayPattern& pt) { autoProfile.sequence = pt; saveAuto("sequence"); refreshPreview(); };
            row(p, "Sequence of gaps", "Instead of one time between notes, these in turn (text sheets).", seq, patternHelp);
            auto* run = new PatternField(a.run, "e.g. 100");
            run->changed = [this](const DelayPattern& pt) { autoProfile.run = pt; saveAuto("run"); refreshPreview(); };
            row(p, "Run spacing  { }", "Between the notes of a {run}.", run, patternHelp);
            auto* roll = new PatternField(a.roll, "empty: keys together");
            roll->changed = [this](const DelayPattern& pt) { autoProfile.roll = pt; saveAuto("roll"); refreshPreview(); };
            row(p, "Chord spread  [ ]", "Between the keys of a [chord], lowest first.", roll, patternHelp);
            row(p, "Before every chord", "Extra time (or less, when negative) before each chord.",
                value(-2000, 2000, a.chordExtraMs, 0, " ms", -300, 300, 5, "chordExtra",
                      [this](int v) { autoProfile.chordExtraMs = v; saveAuto("chord"); refreshPreview(); }),
                Help{"Adds time before every chord, so chords land with weight.", "Negative: chords come early.", "Chords arrive a little late.", {}});
            row(p, "Before every run", "Extra time (or less, when negative) before each run.",
                value(-2000, 2000, a.runExtraMs, 0, " ms", -300, 300, 5, "runExtra",
                      [this](int v) { autoProfile.runExtraMs = v; saveAuto("run extra"); refreshPreview(); }),
                Help{"Adds time before every run.", "Negative: runs start early.", "A small breath before each run.", {}});
        }
        if (::Panel* p = panel("curve", "tempo-curve", "Timing curve", "Change the speed gradually through the sheet: slow down to the end, speed up the middle…",
                             L::Expert, [this] { return autoProfile.curve.isEmpty(); },
                             [this] { autoProfile.curve.clear(); saveAuto("reset"); rebuild(); })) {
            QStringList names = AutoProfile::curveNames();
            int current = -1;
            for (int i = 0; i < names.size(); ++i) if (AutoProfile::cleanCurve(AutoProfile::curvePreset(i)) == a.curve) current = i;
            names << "Custom";
            auto* shape = new Dropdown(names, current >= 0 ? names[current] : names.last(), "tempo-curve");
            shape->setObjectName("curveShape");
            shape->setDescriptions({"The same speed from start to end.", "Starts a little slower and ends faster.",
                                    "Steady, then slows down towards the end.", "Eases in at the start and out at the end.",
                                    "Picks up through the middle, then settles back.", "Your own shape, drawn below."});
            auto* editor = new CurveEditor;
            editor->setObjectName("curveEditor");
            editor->setCurve(a.curve);
            QObject::connect(shape, &Dropdown::changed, q, [this, shape, editor, names] {
                const int i = shape->currentIndex();
                if (i < 0 || i >= names.size() - 1) return;
                autoProfile.curve = AutoProfile::cleanCurve(AutoProfile::curvePreset(i));
                editor->setCurve(autoProfile.curve);
                saveAuto("curve");
                refreshPreview();
            });
            editor->changed = [this, shape, names](const QVector<QPoint>& c) {
                autoProfile.curve = c;
                int match = -1;
                for (int i = 0; i < names.size() - 1; ++i) if (AutoProfile::cleanCurve(AutoProfile::curvePreset(i)) == c) match = i;
                shape->setCurrent(names[match >= 0 ? match : names.size() - 1], false);
                saveAuto("curve");
                refreshPreview();
            };
            row(p, "Shape", "Drag the points. Double-click to add one, right-click to remove it.", shape,
                Help{"How the speed changes from the start of the sheet to the end, on top of the speed above.", "Below 100%: slower there.",
                     "Above 100%: faster there.", "Slow down helps a sheet end gracefully."});
            p->body()->addWidget(editor);
        }
        phrasesPanel(true);
        sectionsPanel(true);
        rulesPanel(true);
    }
    velocityPanel();
    content->addStretch(1);
    if (!compact) {
        previewPanel();
        presetsPanel();
    }
    if (naturalAbout) side->addWidget(naturalAbout);
    side->addStretch(1);
    refreshPreview();
}
