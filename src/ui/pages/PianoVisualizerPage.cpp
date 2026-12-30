#include "Pages.h"
#include "ui/Icons.h"
#include "ui/Pacer.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "ui/Theme.h"
#include "ui/components/Access.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/viewer/Floaters.h"
#include "ui/viewer/LookPanel.h"
#include "ui/viewer/PianoKeyboard.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
QString clockText(qint64 ms) {
    const qint64 s = std::max<qint64>(0, ms / 1000);
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString cssColor(const QColor& c, double alpha) {
    return QStringLiteral("color: rgba(%1, %2, %3, %4);").arg(c.red()).arg(c.green()).arg(c.blue()).arg(int(std::lround(alpha * 255)));
}
}

class StageButton : public Interactive {
public:
    StageButton(const QString& text, const QString& icon) {
        setCursor(Qt::PointingHandCursor);
        set(text, icon);
    }
    void set(const QString& text, const QString& icon) {
        if (text == this->text() && icon == m_icon) return;
        setText(text);
        m_icon = icon;
        setFixedSize(QFontMetrics(font13()).horizontalAdvance(text) + kIcon + kGap + 2 * kSide, 28);
        update();
    }
    void setInk(const QColor& ink, const QColor& under) { m_ink = ink; m_under = under; update(); }
    void setOpen(bool on) { m_open = on; update(); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const double on = isDown() || m_open ? 1.0 : m_hover;
        drawFocus(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Button, m_under);
        const QColor ink = withAlpha(m_ink, isEnabled() ? 0.58 + 0.42 * on : 0.28);
        if (isCheckable()) box(p, ink);
        else Icons::draw(p, m_icon, ink, kSide, (height() - kIcon) / 2.0, kIcon, 1.8);
        p.setFont(font13());
        p.setPen(ink);
        p.drawText(QRectF(kSide + kIcon + kGap, 0, width(), height()), Qt::AlignVCenter | Qt::AlignLeft, text());
    }
private:
    void box(QPainter& p, const QColor& ink) const {
        const QRectF r(kSide + 0.5, std::floor((height() - 13) / 2.0) + 0.5, 13, 13);
        if (!isChecked()) {
            roundRect(p, r, Corner::Check, Qt::transparent, ink);
            return;
        }
        roundRect(p, r, Corner::Check, ink);
        QPainterPath tick;
        tick.moveTo(r.left() + 3.2, r.top() + 6.7);
        tick.lineTo(r.left() + 5.6, r.top() + 9.1);
        tick.lineTo(r.left() + 9.9, r.top() + 4.2);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(m_under, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(tick);
    }
    static QFont font13() { return uiFont(13, QFont::Medium); }
    static constexpr int kIcon = 14, kGap = 6, kSide = 9;
    QString m_icon;
    QColor m_ink = Qt::white, m_under = Qt::black;
    bool m_open = false;
};

class PianoStage : public QWidget {
public:
    PianoStage() { setObjectName("pianoStage"); }
    void setColors(const QColor& lane, const QColor& ink) {
        m_lane = lane;
        m_ink = ink;
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Frame * Theme::p().radius, m_lane, withAlpha(m_ink, 0.09));
    }
private:
    QColor m_lane = Qt::black, m_ink = Qt::white;
};

PianoVisualizerPage::PianoVisualizerPage()
    : Page("piano", "Piano Visualizer", {}, QWIDGETSIZE_MAX) {
    setFull();
    body()->setSpacing(10);

    m_stage = new PianoStage;
    m_stage->setMinimumHeight(300);
    m_stage->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* stage = new QVBoxLayout(m_stage);
    stage->setContentsMargins(14, 11, 14, 14);
    stage->setSpacing(8);
    auto* top = new QHBoxLayout;
    top->setSpacing(2);
    auto* titles = new QVBoxLayout;
    titles->setContentsMargins(2, 0, 8, 0);
    titles->setSpacing(1);
    m_name = new ElidedLabel;
    m_name->setObjectName("pianoSheetName");
    m_name->setElideMode(Qt::ElideRight);
    m_name->setFont(uiFont(15, QFont::DemiBold));
    m_name->setMinimumWidth(40);
    m_where = new ElidedLabel;
    m_where->setObjectName("pianoWhere");
    m_where->setElideMode(Qt::ElideRight);
    m_where->setFont(uiFont(13));
    m_where->setMinimumWidth(40);
    titles->addWidget(m_name);
    titles->addWidget(m_where);
    top->addLayout(titles, 1);
    m_sound = new StageButton("Sound", {});
    m_sound->setObjectName("pianoSound");
    m_sound->setCheckable(true);
    m_sound->setChecked(PianoPreview::instance().sound());
    m_sound->setToolTip("Hear the notes when you press Play here. It has nothing to do with the sound of your game");
    connect(m_sound, &QAbstractButton::clicked, this, [](bool on) { PianoPreview::instance().setSound(on); });
    m_pause = new StageButton("Play", "play");
    m_pause->setObjectName("pianoPause");
    connect(m_pause, &QAbstractButton::clicked, this, &PianoVisualizerPage::playOrPause);
    m_look = new StageButton("Look", "faders");
    m_look->setObjectName("pianoLook");
    m_look->setToolTip("Change how the piano looks");
    connect(m_look, &QAbstractButton::clicked, this, [this] {
        if (m_panel && !m_panel->closing()) m_panel->dismiss();
        else showLook();
    });
    m_floater = new StageButton("Floater", "window");
    m_floater->setObjectName("pianoOpenFloater");
    m_floater->setToolTip("Open this piano in a small window over your game");
    connect(m_floater, &QAbstractButton::clicked, this, [] { FloaterManager::instance().open(QStringLiteral("piano")); });
    for (StageButton* b : {m_sound, m_pause, m_look, m_floater}) top->addWidget(b, 0, Qt::AlignTop);
    stage->addLayout(top);
    m_piano = new PianoKeyboard;
    m_piano->setObjectName("pianoVisualizer");
    m_piano->setFill(true);
    stage->addWidget(m_piano, 1);
    body()->addWidget(m_stage, 1);

    auto* row = new EndsRow(8);
    row->setObjectName("pianoRow");
    m_start = new Button("Start", "", Button::Primary, true);
    m_start->setObjectName("pianoStart");
    connect(m_start, &QAbstractButton::clicked, this, [] {
        auto& ap = Autoplayer::instance();
        if (ap.inSession()) { ap.stop(); return; }
        if (PianoPreview::instance().playing()) { PianoPreview::instance().stop(); return; }
        QString err;
        if (!ap.start(&err)) notifyError(err);
    });
    row->left()->addWidget(m_start);
    m_bpmLabel = makeLabel("Tempo", 12, QFont::Medium, "2");
    m_bpm = new NumberField(1, 999, 120, " BPM", 1);
    m_bpm->setObjectName("pianoBpm");
    nameControl(m_bpm, "Tempo");
    m_bpm->setToolTip("How fast the sheet is played. The sheet itself doesn't change");
    connect(m_bpm, &NumberField::valueChanged, this, [](int v) { Autoplayer::instance().setBpm(v); });
    m_speed = makeLabel({}, 12, QFont::Medium, "3");
    m_speed->setObjectName("pianoSpeed");
    m_speedReset = new Button("100%", "undo", Button::Ghost, true);
    m_speedReset->setObjectName("pianoSpeedReset");
    m_speedReset->setToolTip("Back to the sheet's own tempo");
    connect(m_speedReset, &QAbstractButton::clicked, this, [] { Preferences::instance().setSpeedPercent(100); });
    for (QWidget* w : {static_cast<QWidget*>(m_bpmLabel), static_cast<QWidget*>(m_bpm), static_cast<QWidget*>(m_speed), static_cast<QWidget*>(m_speedReset)})
        row->right()->addWidget(w, 0, Qt::AlignVCenter);
    body()->addWidget(row);

    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, [this] { refresh(); });
    connect(&ap, &Autoplayer::sheetChanged, this, [this] { refresh(); });
    connect(&ap, &Autoplayer::modeChanged, this, [this] { refresh(); });
    connect(&ap, &Autoplayer::planChanged, this, [this] { refresh(); });
    Pacer::onNotes(this, [this] { if (isVisible()) refresh(); }, 66);
    connect(&Preferences::instance(), &Preferences::changed, this, [this] { if (isVisible()) refresh(); });
    connect(&PianoPreview::instance(), &PianoPreview::changed, this, [this] { refresh(); });
    connect(&PianoPreview::instance(), &PianoPreview::positionChanged, this, [this] { if (isVisible()) refresh(); });
    connect(&PianoLooks::instance(), &PianoLooks::changed, this, &PianoVisualizerPage::dress);
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, &PianoVisualizerPage::dress);
    connect(&Theme::instance(), &Theme::changed, this, &PianoVisualizerPage::dress);
    dress();
    refresh();
}

void PianoVisualizerPage::activated() { refresh(); }

void PianoVisualizerPage::dress() {
    const PianoLook& look = m_piano->look();
    const QColor lane = PianoPainter::laneColor(look), ink = PianoPainter::laneInk(look);
    m_stage->setColors(lane, ink);
    for (StageButton* b : {m_sound, m_pause, m_look, m_floater}) b->setInk(lane.lightnessF() < 0.5 ? Qt::white : Qt::black, lane);
    m_name->setStyleSheet(cssColor(ink, 0.95));
    m_where->setStyleSheet(cssColor(ink, 0.68));
}

void PianoVisualizerPage::showLook() {
    if (m_panel && !m_panel->closing()) return;
    m_panel = new LookPanel(m_look, m_piano, {m_pause, m_sound});
    connect(m_panel, &LookPanel::closed, this, [this] { m_look->setOpen(false); });
    m_look->setOpen(true);
    m_panel->popup();
}

void PianoVisualizerPage::playOrPause() {
    auto& ap = Autoplayer::instance();
    auto& preview = PianoPreview::instance();
    if (ap.active()) {
        m_piano->setFrozen(!m_piano->frozen());
        refresh();
        return;
    }
    QString err;
    if (ap.paused()) {
        if (!ap.resume(&err)) notifyError(err);
        return;
    }
    if (preview.playing()) {
        if (preview.paused()) preview.resume();
        else preview.pause();
        return;
    }
    if (!preview.start(-1, &err)) notifyInfo(err, "piano");
    else if (!err.isEmpty()) notifyInfo(err, "sound");
}

void PianoVisualizerPage::refresh() {
    const auto& ap = Autoplayer::instance();
    const auto& preview = PianoPreview::instance();
    if (m_piano->frozen() && !ap.active()) m_piano->setFrozen(false);
    const int total = ap.total();
    const bool here = !ap.inSession() && preview.playing();
    auto show = [](ElidedLabel* label, const QString& text) { if (label->text() != text) label->setFullText(text); };
    show(m_name, ap.sheetName().isEmpty() ? QStringLiteral("No sheet loaded") : ap.sheetName());
    const QString at = QStringLiteral("note %1 of %2").arg(std::clamp(here ? preview.position() : ap.position() + 1, std::min(1, total), total)).arg(total);
    const bool finished = ap.state() == Autoplayer::State::Finished;
    show(m_where, !total ? QStringLiteral("Load a sheet in the Autoplayer or on the Sheets page to see it here")
                : ap.active() && m_piano->frozen() ? QStringLiteral("Picture paused, your game keeps playing (%1)").arg(at)
                : ap.active() && ap.countdown() > 0 ? QStringLiteral("Starting in %1, %2").arg(ap.countdown()).arg(at)
                : ap.active() && ap.armed() ? QStringLiteral("Ready to start, %1").arg(at)
                : ap.active() ? QStringLiteral("Playing, %1").arg(at)
                : ap.paused() ? QStringLiteral("Paused, %1").arg(at)
                : here && preview.paused() ? QStringLiteral("Paused, %1").arg(at)
                : here ? QStringLiteral("Playing only here, %1").arg(at)
                : ap.position() > 0 && !finished ? QStringLiteral("Stopped, %1").arg(at)
                : QStringLiteral("%1, %2 note%3%4").arg(finished ? QStringLiteral("Finished") : QStringLiteral("Ready")).arg(total)
                      .arg(total == 1 ? QString() : QStringLiteral("s"), ap.plan().totalMs > 0 ? QStringLiteral(", ") + clockText(ap.plan().totalMs) : QString()));

    const bool moving = ap.inSession() ? ap.active() && !m_piano->frozen() : preview.moving();
    m_pause->set(moving ? QStringLiteral("Pause") : QStringLiteral("Play"), moving ? QStringLiteral("pause") : QStringLiteral("play"));
    m_pause->setEnabled(total > 0);
    m_pause->setToolTip(ap.active() ? (m_piano->frozen() ? QStringLiteral("Show the music again where it is now") : QStringLiteral("Stop only the picture. Your game keeps playing"))
                        : ap.paused() ? QStringLiteral("Go on playing in your game")
                        : here ? (preview.paused() ? QStringLiteral("Go on from here") : QStringLiteral("Pause"))
                               : QStringLiteral("Play the sheet only on this piano, not in your game"));

    const bool ends = ap.inSession() || here;
    m_start->setText(ends ? QStringLiteral("Stop") : QStringLiteral("Start"));
    m_start->setIconName(ends ? QStringLiteral("stop") : QString());
    const bool held = !ap.heldFor().isEmpty() && !ap.startsAfterHold();
    m_start->setEnabled(total > 0 && !held);
    m_start->setToolTip(held ? ap.heldFor() : ends ? QStringLiteral("Stop playing") : QStringLiteral("Play the sheet in your game, like Start on the Autoplayer page (%1 mode)").arg(Preferences::modeName(ap.mode())));
    m_sound->setVisible(!ap.inSession());
    if (m_sound->isChecked() != preview.sound()) m_sound->setChecked(preview.sound());
    const double base = ap.writtenBpm();
    const bool tempo = base > 0;
    m_bpm->setVisible(tempo);
    m_bpmLabel->setVisible(tempo);
    if (tempo) {
        m_bpm->setRange(std::max(1, int(std::ceil(base * Preferences::kSpeedMin / 100.0))), int(base * Preferences::kSpeedMax / 100.0));
        m_bpm->setValue(ap.bpm(), false);
    }
    const int speed = Preferences::instance().speedPercent();
    m_speed->setText(QStringLiteral("%1% speed").arg(speed));
    m_speed->setVisible(total > 0);
    m_speedReset->setVisible(speed != 100);
}
