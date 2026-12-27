#include "VelocityPanel.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using Velocity::Point;

VelocityCurve::VelocityCurve(bool editable, QWidget* parent) : QWidget(parent), m_editable(editable) {
    m_points = Velocity::Settings::defaultCurve();
    setMinimumSize(editable ? QSize(360, 200) : QSize(120, 48));
    setSizePolicy(QSizePolicy::Expanding, editable ? QSizePolicy::Expanding : QSizePolicy::Fixed);
    setCursor(editable ? Qt::CrossCursor : Qt::PointingHandCursor);
    setMouseTracking(editable);
    setToolTip(editable ? QStringLiteral("Drag a point to move it · double-click to add one · right-click a point to remove it")
                        : QStringLiteral("Velocity through the sheet: click to edit the curve"));
}

void VelocityCurve::setPoints(const QVector<Point>& points) {
    m_points = points.size() >= 2 ? points : Velocity::Settings::defaultCurve();
    std::sort(m_points.begin(), m_points.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    update();
}

void VelocityCurve::setSmooth(bool on) {
    if (on == m_smooth) return;
    m_smooth = on;
    update();
}

QRectF VelocityCurve::plot() const {
    return m_editable ? QRectF(rect()).adjusted(40, 12, -14, -26) : QRectF(rect()).adjusted(4, 4, -4, -4);
}

QPointF VelocityCurve::at(const Point& p) const {
    const QRectF r = plot();
    return {r.left() + p.x * r.width(), r.bottom() - (p.v - 1) / 126.0 * r.height()};
}

Point VelocityCurve::valueAt(const QPointF& pos) const {
    const QRectF r = plot();
    return {std::clamp((pos.x() - r.left()) / r.width(), 0.0, 1.0),
            std::clamp(int(std::lround(1 + (r.bottom() - pos.y()) / r.height() * 126.0)), 1, 127)};
}

int VelocityCurve::pointAt(const QPointF& pos) const {
    for (int i = 0; i < m_points.size(); ++i)
        if (QLineF(at(m_points[i]), pos).length() <= 9) return i;
    return -1;
}

void VelocityCurve::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r = plot();
    roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Group, withAlpha(t.bg, t.dark ? 0.6 : 0.4), t.border);
    p.setFont(uiFont(10));
    for (const int v : {32, 64, 96, 127}) {
        const double y = r.bottom() - (v - 1) / 126.0 * r.height();
        p.setPen(QPen(withAlpha(t.text3, 0.25), 1, Qt::DotLine));
        p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
        if (m_editable) {
            p.setPen(t.text3);
            p.drawText(QRectF(2, y - 8, r.left() - 8, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(v));
        }
    }
    if (m_editable) {
        p.setPen(t.text3);
        p.drawText(QRectF(r.left(), r.bottom() + 6, r.width() / 2, 16), Qt::AlignLeft, QStringLiteral("Start of the sheet"));
        p.drawText(QRectF(r.center().x(), r.bottom() + 6, r.width() / 2, 16), Qt::AlignRight, QStringLiteral("End"));
    }
    QPainterPath curve;
    const int steps = std::max(40, int(r.width() / 3));
    for (int i = 0; i <= steps; ++i) {
        const double x = double(i) / steps;
        const QPointF q(r.left() + x * r.width(), r.bottom() - (Velocity::curveAt(m_points, x, m_smooth) - 1) / 126.0 * r.height());
        if (i == 0) curve.moveTo(q);
        else curve.lineTo(q);
    }
    QPainterPath fill = curve;
    fill.lineTo(r.bottomRight());
    fill.lineTo(r.bottomLeft());
    fill.closeSubpath();
    p.fillPath(fill, withAlpha(t.accent, 0.12));
    p.setPen(QPen(t.accent, m_editable ? 2.2 : 1.6));
    p.setBrush(Qt::NoBrush);
    p.drawPath(curve);
    if (!m_editable) return;
    for (int i = 0; i < m_points.size(); ++i) {
        const QPointF c = at(m_points[i]);
        p.setPen(QPen(t.accent, 2));
        p.setBrush(i == m_drag ? t.accent : t.panel);
        p.drawEllipse(c, 5.5, 5.5);
    }
}

void VelocityCurve::mousePressEvent(QMouseEvent* e) {
    if (!m_editable) {
        if (e->button() == Qt::LeftButton) emit clicked();
        return;
    }
    const int i = pointAt(e->position());
    if (e->button() == Qt::RightButton) {
        if (i > 0 && i < m_points.size() - 1) {
            m_points.remove(i);
            update();
            emit changed();
        }
        return;
    }
    if (e->button() == Qt::LeftButton && i >= 0) {
        m_drag = i;
        update();
    }
}

void VelocityCurve::mouseMoveEvent(QMouseEvent* e) {
    if (!m_editable) return;
    if (m_drag < 0) {
        setCursor(pointAt(e->position()) >= 0 ? Qt::SizeAllCursor : Qt::CrossCursor);
        return;
    }
    Point v = valueAt(e->position());
    const int last = int(m_points.size()) - 1;
    if (m_drag == 0) v.x = 0;
    else if (m_drag == last) v.x = 1;
    else v.x = std::clamp(v.x, m_points[m_drag - 1].x + 0.01, m_points[m_drag + 1].x - 0.01);
    m_points[m_drag] = v;
    update();
    emit changed();
}

void VelocityCurve::mouseReleaseEvent(QMouseEvent*) {
    if (m_drag < 0) return;
    m_drag = -1;
    update();
}

void VelocityCurve::mouseDoubleClickEvent(QMouseEvent* e) {
    if (!m_editable || e->button() != Qt::LeftButton) return;
    const int i = pointAt(e->position());
    if (i > 0 && i < m_points.size() - 1) {
        m_points.remove(i);
    } else if (i < 0) {
        const Point v = valueAt(e->position());
        if (v.x <= 0.005 || v.x >= 0.995 || m_points.size() >= 24) return;
        m_points << v;
        std::sort(m_points.begin(), m_points.end(), [](const Point& a, const Point& b) { return a.x < b.x; });
    } else {
        return;
    }
    update();
    emit changed();
}

namespace {
QStringList presetChoices() { return QStringList{QStringLiteral("Custom")} + Velocity::presetNames(); }
QStringList presetDescriptions() {
    return {QStringLiteral("Your own points, as you've drawn them."),
            QStringLiteral("Even steps from soft to loud across the sheet."),
            QStringLiteral("Most of the rise comes early, then it levels out."),
            QStringLiteral("Gentle at first, rising faster toward the end."),
            QStringLiteral("Gentle at both ends, with the change in the middle.")};
}
QString presetShown(const QVector<Point>& points) { return presetChoices().value(Velocity::presetOf(points) + 1); }
}

VelocityCurveDialog::VelocityCurveDialog(const QVector<Point>& points, bool smooth, QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Velocity curve"));
    setObjectName(QStringLiteral("velocityCurveDialog"));
    applyNativeTitleBar(this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    v->addWidget(makeLabel(QStringLiteral("Velocity curve"), 18, QFont::DemiBold, "1", false, true));
    v->addWidget(makeLabel(QStringLiteral("How hard the notes play, from the start of the sheet to its end (or through every so many notes, "
                                          "when the curve repeats). Higher is louder: 1 is the softest, 127 the hardest. Start from a preset "
                                          "or drag a point. Double-click to add one, right-click a point to remove it."),
                           12, QFont::Normal, "3", true));
    v->addSpacing(2);
    auto* tools = new QHBoxLayout;
    tools->setSpacing(10);
    tools->addWidget(makeLabel(QStringLiteral("Preset"), 12, QFont::Medium, "2"));
    m_preset = new Dropdown(presetChoices(), presetShown(points), "activity");
    m_preset->setObjectName(QStringLiteral("velocityCurvePreset"));
    m_preset->setDescriptions(presetDescriptions());
    m_preset->setAccessibleName(QStringLiteral("Velocity curve preset"));
    tools->addWidget(m_preset);
    tools->addStretch();
    auto* smoothName = makeLabel(QStringLiteral("Smooth"), 12, QFont::Medium, "2");
    tools->addWidget(smoothName);
    m_smooth = new Toggle(smooth);
    m_smooth->setObjectName(QStringLiteral("velocityCurveSmooth"));
    m_smooth->setAccessibleName(QStringLiteral("Smooth"));
    m_smooth->setToolTip(QStringLiteral("Softens sudden jumps between neighboring points and keeps the curve's shape. The notes play "
                                        "the curve as it's drawn here"));
    smoothName->setToolTip(m_smooth->toolTip());
    tools->addWidget(m_smooth);
    v->addLayout(tools);
    m_curve = new VelocityCurve(true);
    m_curve->setObjectName(QStringLiteral("velocityCurveEditor"));
    m_curve->setPoints(points);
    m_curve->setSmooth(smooth);
    v->addWidget(m_curve, 1);
    m_readout = makeLabel({}, 12, QFont::Medium, "2");
    m_readout->setObjectName(QStringLiteral("velocityCurveReadout"));
    v->addWidget(m_readout);
    connect(m_curve, &VelocityCurve::changed, this, [this] { showPreset(); readout(); });
    connect(m_preset, &Dropdown::changed, this, [this] {
        const int i = m_preset->currentIndex() - 1;
        if (i < 0) return;
        m_curve->setPoints(Velocity::presetCurve(Velocity::Preset(i), m_curve->points()));
        readout();
    });
    connect(m_smooth, &QAbstractButton::toggled, this, [this](bool on) {
        m_curve->setSmooth(on);
        readout();
    });
    readout();
    auto* foot = new QHBoxLayout;
    foot->setSpacing(8);
    auto* reset = new Button(QStringLiteral("Reset"), "undo", Button::Ghost);
    reset->setObjectName(QStringLiteral("velocityCurveReset"));
    reset->setToolTip(QStringLiteral("Back to the curve shhh starts with, unsmoothed"));
    connect(reset, &QAbstractButton::clicked, this, [this] {
        m_curve->setPoints(Velocity::Settings::defaultCurve());
        m_smooth->setChecked(false);
        showPreset();
        readout();
    });
    foot->addWidget(reset);
    foot->addStretch();
    auto* cancel = new Button(QStringLiteral("Cancel"), {}, Button::Secondary);
    cancel->setObjectName(QStringLiteral("velocityCurveCancel"));
    connect(cancel, &QAbstractButton::clicked, this, &QDialog::reject);
    foot->addWidget(cancel);
    auto* use = new Button(QStringLiteral("Use this curve"), "check", Button::Primary);
    use->setObjectName(QStringLiteral("velocityCurveUse"));
    connect(use, &QAbstractButton::clicked, this, &QDialog::accept);
    foot->addWidget(use);
    v->addLayout(foot);
    setMinimumSize(480, 400);
    resize(640, 480);
}

void VelocityCurveDialog::showPreset() { m_preset->setCurrent(presetShown(m_curve->points()), false); }

void VelocityCurveDialog::readout() {
    const auto pts = m_curve->points();
    QStringList at;
    for (const Point& p : pts) at << QStringLiteral("%1% → %2").arg(int(std::lround(p.x * 100))).arg(p.v);
    m_readout->setText(QStringLiteral("%1 points%2: %3").arg(pts.size()).arg(m_curve->smooth() ? QStringLiteral(", smoothed") : QString(),
                                                                         at.join(QStringLiteral(" · "))));
}

bool VelocityCurveDialog::smooth() const { return m_smooth->isChecked(); }

QVector<Point> VelocityCurveDialog::points() const { return m_curve->points(); }

namespace {
int orderOf(Velocity::Mode m) { return int(Velocity::modeOrder().indexOf(m)); }
bool hasMore(const Velocity::Settings& s) {
    switch (s.mode) {
    case Velocity::Mode::Random:
    case Velocity::Mode::Curve:
    case Velocity::Mode::Speed: return true;
    case Velocity::Mode::Dynamic: return s.shape == Velocity::Shape::Wave;
    case Velocity::Mode::Constant:
    case Velocity::Mode::Sheet: break;
    }
    return false;
}
QGridLayout* grid(QWidget* w) {
    auto* g = new QGridLayout(w);
    g->setContentsMargins(0, 0, 0, 0);
    g->setHorizontalSpacing(10);
    g->setVerticalSpacing(8);
    g->setColumnStretch(0, 1);
    return g;
}
QLabel* fieldName(const QString& text) { return makeLabel(text, 12, QFont::Normal, "3"); }

void fitStack(QStackedWidget* stack, int page) {
    stack->setCurrentIndex(page);
    for (int i = 0; i < stack->count(); ++i)
        stack->widget(i)->setSizePolicy(QSizePolicy::Preferred, i == page ? QSizePolicy::Preferred : QSizePolicy::Ignored);
    stack->updateGeometry();
}
}

VelocityPanel::VelocityPanel(Part part, QWidget* parent) : QWidget(parent), m_part(part) {
    setObjectName(part == Part::Full ? QStringLiteral("velocityFull") : QStringLiteral("velocityPanel"));
    const QString px = part == Part::Full ? QStringLiteral("full-") : QString();
    auto name = [&px](const char* n) { return px + QString::fromLatin1(n); };
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    m_shown = Velocity::current();
    auto field = [&](int max, int value, int byDefault, const char* objectName, const QString& tip) {
        auto* f = new SliderField(1, max, value, byDefault, {}, 16);
        f->setObjectName(name(objectName));
        f->setTip(tip);
        return f;
    };
    auto wide = [](QGridLayout* g) {
        g->setColumnStretch(0, 0);
        g->setColumnStretch(1, 1);
    };
    const Velocity::Settings byDefault;
    const bool more = part == Part::Full;
    {
        QStringList names;
        for (const Velocity::Mode m : Velocity::modeOrder()) names << Velocity::modeName(m);
        m_mode = new Dropdown(names, Velocity::modeName(m_shown.mode), "sound");
        m_mode->setObjectName(name("velocityMode"));
        m_mode->setDescriptions({QStringLiteral("A MIDI sheet's own velocities, key by key"),
                                 QStringLiteral("Every note as hard as the others"),
                                 QStringLiteral("Between two velocities, changing a little from note to note"),
                                 QStringLiteral("A gradual shape through the sheet: rise, fall, swell or wave"),
                                 QStringLiteral("Your own curve, drawn point by point"),
                                 QStringLiteral("Harder as notes come faster, softer as they slow down")});
        m_mode->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_on = new Toggle(m_shown.on);
        m_on->setObjectName(name("velocityOn"));
        m_on->setAccessibleName(QStringLiteral("Velocity"));
        m_on->setToolTip(QStringLiteral("Off: every note plays equally hard, at %1, whatever the sheet or the note's own velocity says. "
                                        "Your settings are kept for when you turn it back on.").arg(Velocity::Settings::kPlain));
        connect(m_on, &QAbstractButton::toggled, this, [this](bool on) {
            Velocity::Settings s = m_shown;
            s.on = on;
            save(s);
            toast(on ? QStringLiteral("Velocity is on: %1").arg(Velocity::modeName(s.mode)) : QStringLiteral("Velocity is off: every note plays equally hard"),
                  "sound");
        });
        auto* line = new QHBoxLayout;
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(10);
        line->addWidget(m_mode, 1);
        line->addWidget(m_on, 0, Qt::AlignVCenter);
        v->addLayout(line);
        m_offText = makeLabel(QStringLiteral("Off: every note plays equally hard."), 11, QFont::Normal, "3", true);
        m_offText->setObjectName(name("velocityOffText"));
        v->addWidget(m_offText);
        connect(m_mode, &Dropdown::changed, this, [this] {
            const int i = m_mode->currentIndex();
            if (i < 0 || i >= Velocity::modeOrder().size()) return;
            Velocity::Settings s = m_shown;
            s.mode = Velocity::modeOrder()[i];
            save(s);
            toast(QStringLiteral("MIDI velocity: %1").arg(Velocity::modeName(s.mode)), "sound");
        });
        m_pages = new QStackedWidget;
        m_pages->setObjectName(name("velocityPages"));
        auto page = [this] {
            auto* w = new QWidget;
            m_pages->addWidget(w);
            return grid(w);
        };
        {
            QGridLayout* g = page();
            wide(g);
            m_fallback = field(127, m_shown.constant, byDefault.constant, "velocityFallback",
                               QStringLiteral("How hard notes play that have no velocity in the sheet: a typed sheet, Note Assist"));
            g->addWidget(fieldName(QStringLiteral("Without its own")), 0, 0);
            g->addWidget(m_fallback, 0, 1);
            connect(m_fallback, &SliderField::valueChanged, this, [this](int value) {
                Velocity::Settings s = m_shown;
                s.constant = value;
                save(s);
            });
        }
        {
            QGridLayout* g = page();
            m_constant = new Slider(1, 127, m_shown.constant, 16);
            m_constant->setObjectName(name("velocityConstant"));
            m_constant->setDefaultValue(100);
            m_constant->setRangeLabels(QStringLiteral("Soft"), QStringLiteral("Hard"));
            m_constant->setToolTip(QStringLiteral("The velocity of every note: 1 is the softest, 127 the hardest"));
            m_constantText = makeLabel({}, 12, QFont::Medium, "2");
            m_constantText->setObjectName(name("velocityConstantText"));
            g->addWidget(m_constant, 0, 0, 1, 2);
            g->addWidget(m_constantText, 1, 0, 1, 2);
            connect(m_constant, &Slider::valueChanged, this, [this](int value) {
                m_constantText->setText(Velocity::describe(value));
                Velocity::Settings s = m_shown;
                s.constant = value;
                save(s);
            });
        }
        {
            QGridLayout* g = page();
            wide(g);
            m_min = field(127, m_shown.randomMin, byDefault.randomMin, "velocityMin", QStringLiteral("The softest a note plays"));
            m_max = field(127, m_shown.randomMax, byDefault.randomMax, "velocityMax", QStringLiteral("The hardest a note plays"));
            g->addWidget(fieldName(QStringLiteral("Lowest")), 0, 0);
            g->addWidget(m_min, 0, 1);
            g->addWidget(fieldName(QStringLiteral("Highest")), 1, 0);
            g->addWidget(m_max, 1, 1);
            connect(m_min, &SliderField::valueChanged, this, [this](int n) {
                Velocity::Settings s = m_shown;
                s.randomMin = n;
                s.randomMax = std::max(n, s.randomMax);
                save(s);
            });
            connect(m_max, &SliderField::valueChanged, this, [this](int n) {
                Velocity::Settings s = m_shown;
                s.randomMax = n;
                s.randomMin = std::min(n, s.randomMin);
                save(s);
            });
        }
        {
            QGridLayout* g = page();
            const QStringList shapes{QStringLiteral("Rise"), QStringLiteral("Fall"), QStringLiteral("Swell"), QStringLiteral("Wave")};
            m_shape = new Dropdown(shapes, shapes.value(int(m_shown.shape)));
            m_shape->setObjectName(name("velocityShape"));
            m_shape->setDescriptions({QStringLiteral("From soft to loud through the sheet"), QStringLiteral("From loud to soft"),
                                      QStringLiteral("Up to the middle of the sheet and back"), QStringLiteral("Up and down, again and again")});
            wide(g);
            m_from = field(127, m_shown.from, byDefault.from, "velocityFrom", QStringLiteral("Where the shape starts (and, for Swell and Wave, where it comes back to)"));
            m_to = field(127, m_shown.to, byDefault.to, "velocityTo", QStringLiteral("Where the shape goes to"));
            g->addWidget(fieldName(QStringLiteral("Shape")), 0, 0);
            g->addWidget(m_shape, 0, 1);
            g->addWidget(fieldName(QStringLiteral("From")), 1, 0);
            g->addWidget(m_from, 1, 1);
            g->addWidget(fieldName(QStringLiteral("To")), 2, 0);
            g->addWidget(m_to, 2, 1);
            auto changed = [this] {
                Velocity::Settings s = m_shown;
                s.shape = Velocity::Shape(std::max(0, m_shape->currentIndex()));
                s.from = m_from->value();
                s.to = m_to->value();
                save(s);
            };
            connect(m_shape, &Dropdown::changed, this, changed);
            connect(m_from, &SliderField::valueChanged, this, changed);
            connect(m_to, &SliderField::valueChanged, this, changed);
        }
        {
            QGridLayout* g = page();
            const bool inline_ = part == Part::Full;
            m_curve = new VelocityCurve(inline_);
            m_curve->setObjectName(name("velocityCurve"));
            m_curve->setPoints(m_shown.curve);
            m_curve->setSmooth(m_shown.curveSmooth);
            g->addWidget(m_curve, 0, 0, 1, 2);
            if (inline_) {
                m_curve->setMinimumSize(240, 180);
                connect(m_curve, &VelocityCurve::changed, this, [this] {
                    Velocity::Settings s = m_shown;
                    s.curve = m_curve->points();
                    save(s);
                });
                auto* tools = new EndsRow(10);
                QHBoxLayout* th = tools->left();
                th->setSpacing(10);
                m_curvePreset = new Dropdown(presetChoices(), presetShown(m_shown.curve), "activity");
                m_curvePreset->setObjectName(name("velocityCurvePreset"));
                m_curvePreset->setDescriptions(presetDescriptions());
                m_curvePreset->setAccessibleName(QStringLiteral("Velocity curve preset"));
                connect(m_curvePreset, &Dropdown::changed, this, [this] {
                    const int i = m_curvePreset->currentIndex() - 1;
                    if (i < 0) return;
                    Velocity::Settings s = m_shown;
                    s.curve = Velocity::presetCurve(Velocity::Preset(i), s.curve);
                    save(s);
                });
                th->addWidget(m_curvePreset);
                auto* smoothName = makeLabel(QStringLiteral("Smooth"), 12, QFont::Normal, "3");
                m_curveSmooth = new Toggle(m_shown.curveSmooth);
                m_curveSmooth->setObjectName(name("velocityCurveSmooth"));
                m_curveSmooth->setAccessibleName(QStringLiteral("Smooth"));
                m_curveSmooth->setToolTip(QStringLiteral("Softens sudden jumps between neighboring points and keeps the curve's shape"));
                smoothName->setToolTip(m_curveSmooth->toolTip());
                connect(m_curveSmooth, &QAbstractButton::toggled, this, [this](bool on) {
                    Velocity::Settings s = m_shown;
                    s.curveSmooth = on;
                    save(s);
                });
                th->addSpacing(6);
                th->addWidget(smoothName);
                th->addWidget(m_curveSmooth);
                auto* reset = new Button(QStringLiteral("Reset curve"), "undo", Button::Ghost, true);
                reset->setObjectName(name("velocityCurveReset"));
                connect(reset, &QAbstractButton::clicked, this, [this] {
                    Velocity::Settings s = m_shown;
                    s.curve = Velocity::Settings::defaultCurve();
                    s.curveSmooth = false;
                    save(s);
                });
                tools->right()->addWidget(reset);
                g->addWidget(tools, 1, 0, 1, 2);
            } else {
                auto* edit = new Button(QStringLiteral("Edit curve…"), "pen", Button::Ghost, true);
                edit->setObjectName(name("velocityCurveEdit"));
                edit->setToolTip(QStringLiteral("Add, move and remove the curve's points"));
                auto open = [this] {
                    VelocityCurveDialog d(m_shown.curve, m_shown.curveSmooth, window());
                    if (d.exec() != QDialog::Accepted) return;
                    Velocity::Settings s = m_shown;
                    s.curve = d.points();
                    s.curveSmooth = d.smooth();
                    save(s);
                    toast(QStringLiteral("Velocity curve: %1 points%2").arg(s.curve.size()).arg(s.curveSmooth ? QStringLiteral(", smoothed") : QString()),
                          "sound");
                };
                connect(edit, &QAbstractButton::clicked, this, open);
                connect(m_curve, &VelocityCurve::clicked, this, open);
                g->addWidget(edit, 1, 0, 1, 2, Qt::AlignLeft);
            }
        }
        {
            QGridLayout* g = page();
            wide(g);
            m_speedMin = field(127, m_shown.speedMin, byDefault.speedMin, "velocitySpeedMin", QStringLiteral("How hard notes play when they come slowly"));
            m_speedMax = field(127, m_shown.speedMax, byDefault.speedMax, "velocitySpeedMax", QStringLiteral("How hard notes play when they come fast"));
            g->addWidget(fieldName(QStringLiteral("Softest")), 0, 0);
            g->addWidget(m_speedMin, 0, 1);
            g->addWidget(fieldName(QStringLiteral("Hardest")), 1, 0);
            g->addWidget(m_speedMax, 1, 1);
            connect(m_speedMin, &SliderField::valueChanged, this, [this](int n) {
                Velocity::Settings s = m_shown;
                s.speedMin = n;
                s.speedMax = std::max(n, s.speedMax);
                save(s);
            });
            connect(m_speedMax, &SliderField::valueChanged, this, [this](int n) {
                Velocity::Settings s = m_shown;
                s.speedMax = n;
                s.speedMin = std::min(n, s.speedMin);
                save(s);
            });
        }
        v->addWidget(m_pages);
    }
    if (more) {
        m_moreBox = new QWidget;
        auto* mv = new QVBoxLayout(m_moreBox);
        mv->setContentsMargins(0, 0, 0, 0);
        mv->setSpacing(8);
        m_moreTitle = makeLabel({}, 12, QFont::Medium, "2");
        m_moreTitle->setObjectName(name("velocityMoreTitle"));
        mv->addWidget(m_moreTitle);
        m_more = new QStackedWidget;
        m_more->setObjectName(name("velocityMorePages"));
        auto page = [this] {
            auto* w = new QWidget;
            m_more->addWidget(w);
            return grid(w);
        };
        page();
        page();
        {
            QGridLayout* g = page();
            wide(g);
            m_step = field(126, m_shown.randomStep, byDefault.randomStep, "velocityStep",
                           QStringLiteral("The most a note's velocity differs from the note before it: small, and it wanders gently. "
                                          "Large, and notes can be far apart"));
            g->addWidget(fieldName(QStringLiteral("Most change per note")), 0, 0);
            g->addWidget(m_step, 0, 1);
            connect(m_step, &SliderField::valueChanged, this, [this](int n) {
                Velocity::Settings s = m_shown;
                s.randomStep = n;
                save(s);
            });
        }
        {
            QGridLayout* g = page();
            m_wave = new NumberField(2, 512, m_shown.waveNotes, QStringLiteral(" notes"));
            m_wave->setObjectName(name("velocityWave"));
            m_wave->setToolTip(QStringLiteral("Notes from one crest of the wave to the next"));
            g->addWidget(fieldName(QStringLiteral("A wave every")), 0, 0);
            g->addWidget(m_wave, 0, 1);
            connect(m_wave, &NumberField::valueChanged, this, [this](int n) {
                Velocity::Settings s = m_shown;
                s.waveNotes = n;
                save(s);
            });
        }
        {
            QGridLayout* g = page();
            m_every = new NumberField(1, 4096, std::max(1, m_shown.curveEvery), QStringLiteral(" notes"));
            m_every->setObjectName(name("velocityEvery"));
            m_every->setSpecialValueText(QStringLiteral("Whole sheet"));
            m_every->setToolTip(QStringLiteral("Whole sheet: the curve runs once, from the first note to the last · a number: it starts again "
                                               "every so many notes"));
            g->addWidget(fieldName(QStringLiteral("Across")), 0, 0);
            g->addWidget(m_every, 0, 1);
            connect(m_every, &NumberField::valueChanged, this, [this](int n) {
                Velocity::Settings s = m_shown;
                s.curveEvery = n <= 1 ? 0 : n;
                save(s);
            });
        }
        {
            QGridLayout* g = page();
            int row = 0;
            auto slider = [&](Slider*& out, const char* objectName, const QString& label, const QString& low, const QString& high,
                              const QString& tip, int Velocity::Settings::*member) {
                auto* head = new QHBoxLayout;
                head->setSpacing(6);
                head->addWidget(fieldName(label), 1);
                auto* value = makeLabel({}, 12, QFont::Medium, "2");
                value->setObjectName(name(objectName) + QStringLiteral("Value"));
                value->setFixedSize(QFontMetrics(value->font()).horizontalAdvance(QStringLiteral("100%")) + 6,
                                    std::max(18, QFontMetrics(value->font()).height() + 2));
                value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                head->addWidget(value);
                g->addLayout(head, row++, 0, 1, 2);
                out = new Slider(0, 100, m_shown.*member, 25);
                out->setObjectName(name(objectName));
                out->setDefaultValue(Velocity::Settings{}.*member);
                out->setRangeLabels(low, high);
                out->setToolTip(tip);
                g->addWidget(out, row++, 0, 1, 2);
                connect(out, &Slider::valueChanged, value, [value](int n) { value->setText(QStringLiteral("%1%").arg(n)); });
                value->setText(QStringLiteral("%1%").arg(m_shown.*member));
                connect(out, &Slider::committed, this, [this, member](int n) {
                    Velocity::Settings s = m_shown;
                    s.*member = n;
                    save(s);
                });
            };
            slider(m_sensitivity, "velocitySensitivity", QStringLiteral("Sensitivity"), QStringLiteral("Gentle"), QStringLiteral("Strong"),
                   QStringLiteral("How much a change of speed changes the velocity: strong, and a little faster is already a lot louder"),
                   &Velocity::Settings::speedSensitivity);
            slider(m_response, "velocityResponse", QStringLiteral("Response speed"), QStringLiteral("Slow"), QStringLiteral("Quick"),
                   QStringLiteral("How fast the velocity follows the speed: quick, and the next note is already there. Slow, and it moves over several notes"),
                   &Velocity::Settings::speedResponse);
            slider(m_smoothing, "velocitySmoothing", QStringLiteral("Smoothing"), QStringLiteral("None"), QStringLiteral("Much"),
                   QStringLiteral("How many notes the speed is measured over: much, and one quick or slow note hardly counts"),
                   &Velocity::Settings::speedSmoothing);
            auto* reset = new Button(QStringLiteral("Reset to defaults"), "undo", Button::Ghost, true);
            reset->setObjectName(name("velocitySpeedReset"));
            reset->setToolTip(QStringLiteral("Softest, hardest, sensitivity, response speed and smoothing as shhh starts with them"));
            connect(reset, &QAbstractButton::clicked, this, [this] {
                const Velocity::Settings d;
                Velocity::Settings s = m_shown;
                s.speedMin = d.speedMin;
                s.speedMax = d.speedMax;
                s.speedSensitivity = d.speedSensitivity;
                s.speedResponse = d.speedResponse;
                s.speedSmoothing = d.speedSmoothing;
                save(s);
                toast(QStringLiteral("Playing speed velocity reset"), "undo");
            });
            g->addWidget(reset, row++, 0, 1, 2, Qt::AlignLeft);
        }
        mv->addWidget(m_more);
        v->addWidget(m_moreBox);
    }
    connect(&Preferences::instance(), &Preferences::changed, this, &VelocityPanel::sync);
    sync();
}

void VelocityPanel::save(const Velocity::Settings& s) {
    m_shown = s;
    Preferences::instance().setVelocity(s.toJson());
    sync();
}

void VelocityPanel::sync() {
    m_shown = Velocity::current();
    const Velocity::Settings& s = m_shown;
    const int page = std::max(0, orderOf(s.mode));
    if (m_mode) {
        m_on->setCheckedSilently(s.on);
        m_offText->setVisible(!s.on);
        m_mode->setEnabled(s.on);
        m_pages->setVisible(s.on);
        m_mode->setCurrent(Velocity::modeName(s.mode), false);
        fitStack(m_pages, page);
        m_fallback->setValue(s.constant, false);
        m_constant->setValue(s.constant, false);
        m_constantText->setText(Velocity::describe(s.constant));
        m_min->setValue(s.randomMin, false);
        m_max->setValue(s.randomMax, false);
        m_shape->setCurrent(Velocity::shapeName(s.shape), false);
        m_from->setValue(s.from, false);
        m_to->setValue(s.to, false);
        m_curve->setPoints(s.curve);
        m_curve->setSmooth(s.curveSmooth);
        if (m_curvePreset) m_curvePreset->setCurrent(presetShown(s.curve), false);
        if (m_curveSmooth) m_curveSmooth->setCheckedSilently(s.curveSmooth);
        m_speedMin->setValue(s.speedMin, false);
        m_speedMax->setValue(s.speedMax, false);
    }
    if (m_more) {
        fitStack(m_more, page);
        m_moreTitle->setText(QStringLiteral("Velocity · %1").arg(Velocity::modeName(s.mode)));
        m_step->setValue(s.randomStep, false);
        m_wave->setValue(s.waveNotes, false);
        m_every->setValue(std::max(1, s.curveEvery), false);
        m_sensitivity->setValue(s.speedSensitivity, false);
        m_response->setValue(s.speedResponse, false);
        m_smoothing->setValue(s.speedSmoothing, false);
        for (Slider* bar : {m_sensitivity, m_response, m_smoothing})
            if (auto* shown = findChild<QLabel*>(bar->objectName() + QStringLiteral("Value"))) shown->setText(QStringLiteral("%1%").arg(bar->value()));
        const bool any = s.on && hasMore(s);
        m_moreBox->setVisible(any);
    }
}
