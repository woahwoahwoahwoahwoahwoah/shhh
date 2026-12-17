#include "Pages.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Notation.h"
#include "core/Preferences.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"
#include "ui/components/ColorPicker.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/viewer/Floaters.h"
#include "ui/viewer/PianoKeyboard.h"
#include "ui/viewer/ViewerStyle.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
// A change to how the keys look: saved, and every piano on screen follows at once.
void changeStyle(const std::function<void(ViewerStyle&)>& fn) {
    ViewerStyle v = ViewerStyle::current();
    fn(v);
    v.save();
}

QString clockText(qint64 ms) {
    const qint64 s = std::max<qint64>(0, ms / 1000);
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}
} // namespace

PianoVisualizerPage::PianoVisualizerPage()
    : Page("piano", "Piano Visualizer", "The sheet on a piano of its own: every key lit as it sounds, the notes falling onto it, "
                                         "their names along the bottom. The Piano floaters look the same.", 1400) {
    auto* floater = new Button("Piano floater", "window", Button::Secondary);
    floater->setObjectName("pianoOpenFloater");
    floater->setToolTip("A Piano floater over your game, with everything set here");
    connect(floater, &QAbstractButton::clicked, this, [] { FloaterManager::instance().open(QStringLiteral("piano")); });
    header()->add(floater);

    // ---------------------------------------------------------------- the piano
    auto* card = new Card(QMargins(18, 14, 18, 14), false, 10);
    card->setObjectName("pianoVisualizerCard");
    auto* top = new QHBoxLayout;
    top->setSpacing(10);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(1);
    m_title = makeLabel({}, 15, QFont::DemiBold);
    m_title->setObjectName("pianoSheetName");
    m_title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_where = makeLabel({}, 12, QFont::Normal, "3");
    m_where->setObjectName("pianoWhere");
    titles->addWidget(m_title);
    titles->addWidget(m_where);
    top->addLayout(titles, 1);
    // Tempo: the Autoplayer's speed, as beats a minute when the sheet has a beat.
    m_bpmLabel = makeLabel("Tempo", 12, QFont::Medium, "2");
    top->addWidget(m_bpmLabel, 0, Qt::AlignVCenter);
    m_bpm = new NumberField(1, 999, 120, " BPM", 1);
    m_bpm->setObjectName("pianoBpm");
    m_bpm->setToolTip("The tempo playback goes at — the sheet itself doesn't change (the Autoplayer's speed)");
    connect(m_bpm, &NumberField::valueChanged, this, [](int v) { Autoplayer::instance().setBpm(v); });
    top->addWidget(m_bpm, 0, Qt::AlignVCenter);
    m_speed = makeLabel({}, 12, QFont::Medium, "3");
    m_speed->setObjectName("pianoSpeed");
    top->addWidget(m_speed, 0, Qt::AlignVCenter);
    m_speedReset = new Button("100%", "undo", Button::Ghost, true);
    m_speedReset->setObjectName("pianoSpeedReset");
    m_speedReset->setToolTip("Back to the sheet's own tempo");
    connect(m_speedReset, &QAbstractButton::clicked, this, [] { Preferences::instance().setSpeedPercent(100); });
    top->addWidget(m_speedReset, 0, Qt::AlignVCenter);
    card->body()->addLayout(top);

    auto* transport = new QHBoxLayout;
    transport->setSpacing(8);
    m_start = new Button("Start", "play", Button::Primary, true);
    m_start->setObjectName("pianoStart");
    connect(m_start, &QAbstractButton::clicked, this, [] {
        auto& ap = Autoplayer::instance();
        if (ap.inSession()) { ap.stop(); return; }
        QString err;
        if (!ap.start(&err)) notifyError(err);
    });
    m_pause = new Button("Pause", "pause", Button::Secondary, true);
    m_pause->setObjectName("pianoPause");
    connect(m_pause, &QAbstractButton::clicked, this, [] {
        auto& ap = Autoplayer::instance();
        if (ap.active()) ap.pause();
        else if (ap.paused()) { QString err; if (!ap.resume(&err)) notifyError(err); }
    });
    m_preview = new Button("Preview", "eye", Button::Secondary, true);
    m_preview->setObjectName("pianoPreview");
    m_preview->setToolTip("Play the sheet on the pianos only — nothing reaches your game — at the tempo set here");
    connect(m_preview, &QAbstractButton::clicked, this, [] {
        auto& pv = PianoPreview::instance();
        if (pv.playing()) { pv.stop(); return; }
        QString err;
        if (!pv.start(-1, &err)) notifyInfo(err, "piano");
        else if (!err.isEmpty()) notifyInfo(err, "sound");
    });
    m_sound = new Button("Sound", {}, Button::Ghost, true);
    m_sound->setObjectName("pianoPreviewSound");
    m_sound->setCheckStyle(true);
    m_sound->setChecked(PianoPreview::instance().sound());
    m_sound->setToolTip("Hear the preview through Windows' own MIDI synthesizer");
    connect(m_sound, &QAbstractButton::clicked, this, [](bool on) { PianoPreview::instance().setSound(on); });
    transport->addWidget(m_start);
    transport->addWidget(m_pause);
    transport->addSpacing(6);
    transport->addWidget(m_preview);
    transport->addWidget(m_sound);
    transport->addStretch(1);
    m_now = makeLabel({}, 12, QFont::Medium, "2");
    m_now->setObjectName("pianoNowPlaying");
    m_now->setTextFormat(Qt::RichText);
    transport->addWidget(m_now, 0, Qt::AlignVCenter);
    card->body()->addLayout(transport);

    m_piano = new PianoKeyboard;
    m_piano->setObjectName("pianoVisualizer");
    m_piano->setFill(true);
    m_piano->setMinimumHeight(400);
    card->body()->addWidget(m_piano, 1);
    body()->addWidget(card);

    body()->addSpacing(4);
    body()->addWidget(buildSettings());
    finish();

    // ------------------------------------------------------------------ wiring
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, [this] { refreshTransport(); });
    connect(&ap, &Autoplayer::sheetChanged, this, [this] { refreshTransport(); });
    connect(&ap, &Autoplayer::modeChanged, this, [this] { refreshTransport(); });
    connect(&ap, &Autoplayer::planChanged, this, [this] { refreshTransport(); });
    connect(&ap, &Autoplayer::progressChanged, this, [this] { if (isVisible()) { refreshTransport(); m_nowTimer->start(); } });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] { if (isVisible()) refreshTransport(); });
    connect(&PianoPreview::instance(), &PianoPreview::changed, this, [this] { refreshTransport(); });
    connect(&PianoPreview::instance(), &PianoPreview::positionChanged, this, [this] { if (isVisible()) { refreshTransport(); m_nowTimer->start(); } });
    // The line under the keys follows the keys — at most every 60 ms, and only while it's seen.
    m_nowTimer = new QTimer(this);
    m_nowTimer->setSingleShot(true);
    m_nowTimer->setInterval(60);
    connect(m_nowTimer, &QTimer::timeout, this, [this] { refreshNow(); });
    connect(&SoundingKeys::instance(), &SoundingKeys::changed, this, [this] { if (isVisible() && !m_nowTimer->isActive()) m_nowTimer->start(); });
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, [this] { for (const auto& s : m_syncs) s(); });
    refreshTransport();
    refreshNow();
}

void PianoVisualizerPage::activated() {
    refreshTransport();
    refreshNow();
}

QString PianoVisualizerPage::nowPlaying() const {
    const auto& sk = SoundingKeys::instance();
    QList<int> pitches = sk.active().keys();
    std::sort(pitches.begin(), pitches.end());
    QStringList names;
    for (const int p : pitches) names << Notation::noteName(p);
    return names.join(QStringLiteral("  "));
}

void PianoVisualizerPage::refreshNow() {
    const QString names = nowPlaying();
    m_now->setText(names.isEmpty() ? QStringLiteral("<span style='color:%1'>The keys sounding show here</span>").arg(Theme::p().text3.name())
                                   : QStringLiteral("Sounding: <b>%1</b>").arg(names.toHtmlEscaped()));
}

void PianoVisualizerPage::refreshTransport() {
    const auto& ap = Autoplayer::instance();
    const auto& pv = PianoPreview::instance();
    const QString name = ap.sheetName();
    m_title->setText(name.isEmpty() ? QStringLiteral("No sheet loaded") : name);
    m_title->setToolTip(name);
    const int total = ap.total();
    QString where;
    if (!total) where = QStringLiteral("Load a sheet in the Autoplayer or the Sheets page to see it here");
    else if (pv.playing()) where = QStringLiteral("Preview · note %1 of %2 · on the pianos only").arg(std::min(pv.position(), total)).arg(total);
    else {
        const QString state = ap.state() == Autoplayer::State::Active ? QStringLiteral("Playing")
                            : ap.state() == Autoplayer::State::Paused ? QStringLiteral("Paused")
                            : ap.state() == Autoplayer::State::Finished ? QStringLiteral("Finished") : QStringLiteral("Stopped");
        const qint64 length = ap.plan().totalMs;
        where = QStringLiteral("%1 · %2 mode · note %3 of %4%5").arg(state, Preferences::modeName(ap.mode()))
                    .arg(std::min(ap.position() + 1, total)).arg(total)
                    .arg(length > 0 ? QStringLiteral(" · %1").arg(clockText(length)) : QString());
    }
    m_where->setText(where);
    m_start->setText(ap.inSession() ? QStringLiteral("Stop") : QStringLiteral("Start"));
    m_start->setIconName(ap.inSession() ? QStringLiteral("stop") : QStringLiteral("play"));
    m_start->setEnabled(total > 0);
    m_start->setToolTip(ap.inSession() ? QStringLiteral("End playback") : QStringLiteral("Start playback in %1 mode, as the Autoplayer does").arg(Preferences::modeName(ap.mode())));
    m_pause->setVisible(ap.inSession());
    m_pause->setText(ap.paused() ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    m_pause->setIconName(ap.paused() ? QStringLiteral("play") : QStringLiteral("pause"));
    m_preview->setText(pv.playing() ? QStringLiteral("Stop preview") : QStringLiteral("Preview"));
    m_preview->setIconName(pv.playing() ? QStringLiteral("stop") : QStringLiteral("eye"));
    m_preview->setEnabled(total > 0 && !ap.inSession());
    if (m_sound->isChecked() != pv.sound()) m_sound->setChecked(pv.sound());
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

QWidget* PianoVisualizerPage::buildSettings() {
    auto* host = new QWidget;
    host->setObjectName("pianoSettings");
    auto* v = new QVBoxLayout(host);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto* head = new QHBoxLayout;
    head->addWidget(new SectionLabel("How the keys look"), 1);
    auto* reset = new Button("Reset the look", "undo", Button::Ghost, true);
    reset->setObjectName("pianoResetLook");
    reset->setToolTip("The key style, colors, glow and motion back to how they start (labels, key light and sizes stay)");
    connect(reset, &QAbstractButton::clicked, this, [] {
        changeStyle([](ViewerStyle& s) { s.resetVisualizer(); });
        toast("The piano looks as it did at first", "undo");
    });
    head->addWidget(reset);
    v->addLayout(head);
    v->addWidget(makeLabel("Shared with every Piano floater: a change here shows there at once.", 12, QFont::Normal, "3", true));
    const ViewerStyle vs = ViewerStyle::current();
    const ViewerStyle def;
    auto* grid = new ResponsiveGrid(420, 2, 14);
    grid->setItemAlignment(Qt::AlignTop);   // side by side, a shorter panel keeps its own height

    // A row's control kept in step with the saved setting (it may change elsewhere too).
    auto value = [this](int min, int max, int now, int dflt, const QString& suffix, const char* name, std::function<int(const ViewerStyle&)> get,
                        std::function<void(ViewerStyle&, int)> set) {
        auto* c = new ValueControl(min, max, now, dflt, suffix, min, max, 1);
        c->setObjectName(QString::fromLatin1(name));
        connect(c, &ValueControl::valueChanged, this, [set](int x) { changeStyle([&](ViewerStyle& s) { set(s, x); }); });
        m_syncs << [c, get] { if (c->value() != get(ViewerStyle::current())) c->setValue(get(ViewerStyle::current())); };
        return c;
    };
    auto toggle = [this](bool now, const char* name, std::function<bool(const ViewerStyle&)> get, std::function<void(ViewerStyle&, bool)> set) {
        auto* t = new Toggle(now);
        t->setObjectName(QString::fromLatin1(name));
        connect(t, &QAbstractButton::toggled, this, [set](bool on) { changeStyle([&](ViewerStyle& s) { set(s, on); }); });
        m_syncs << [t, get] { t->setCheckedSilently(get(ViewerStyle::current())); };
        return t;
    };
    auto segments = [this](const QStringList& names, int now, const char* name, std::function<int(const ViewerStyle&)> get,
                           std::function<void(ViewerStyle&, int)> set) {
        auto* s = new SegmentedControl(names, now);
        s->setObjectName(QString::fromLatin1(name));
        connect(s, &SegmentedControl::changed, this, [set](int i) { changeStyle([&](ViewerStyle& x) { set(x, i); }); });
        m_syncs << [s, get] { s->setIndex(get(ViewerStyle::current()), false); };
        return s;
    };
    // A color of your own, or the theme's ("Theme" goes back to it).
    auto color = [this](const char* name, std::function<QColor(const ViewerStyle&)> shown, std::function<QColor(const ViewerStyle&)> own,
                        std::function<void(ViewerStyle&, const QColor&)> set) {
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        auto* back = new Button("Theme", "undo", Button::Ghost, true);
        back->setObjectName(QStringLiteral("%1Reset").arg(QLatin1String(name)));
        back->setToolTip("Back to the color the theme gives it");
        auto* swatch = new ColorSwatch(shown(ViewerStyle::current()));
        swatch->setObjectName(QString::fromLatin1(name));
        connect(swatch, &ColorSwatch::picked, this, [set](const QColor& c) { changeStyle([&](ViewerStyle& s) { set(s, c); }); });
        connect(back, &QAbstractButton::clicked, this, [set] { changeStyle([&](ViewerStyle& s) { set(s, QColor()); }); });
        h->addWidget(back);
        h->addWidget(swatch);
        auto sync = [swatch, back, shown, own] {
            swatch->setColor(shown(ViewerStyle::current()));
            back->setVisible(own(ViewerStyle::current()).isValid());
        };
        m_syncs << sync;
        connect(&Theme::instance(), &Theme::changed, w, sync);
        sync();
        return w;
    };

    // ---- Keys
    {
        auto* p = new ::Panel("piano", "Keys", "Their style, colors and shape");
        p->setObjectName("pianoPanelKeys");
        auto* style = new Dropdown(ViewerStyle::keyStyleNames(), ViewerStyle::keyStyleNames().value(int(vs.keyStyle)), "piano");
        style->setObjectName("pianoKeyStyle");
        style->setDescriptions(ViewerStyle::keyStyleDescriptions());
        connect(style, &Dropdown::changed, this, [style] {
            const int i = std::clamp(style->currentIndex(), 0, int(ViewerStyle::keyStyleNames().size()) - 1);
            changeStyle([i](ViewerStyle& s) { s.keyStyle = ViewerStyle::KeyStyle(i); });
        });
        m_syncs << [style] { style->setCurrent(ViewerStyle::keyStyleNames().value(int(ViewerStyle::current().keyStyle)), false); };
        p->body()->addWidget(new ControlRow("Key style", "How the keys are drawn, and how they light up.", style,
                                            Help{"Realistic is how the keys have always looked. Neon looks its best on a dark theme.", {}, {}, {}}));
        p->body()->addWidget(new ControlRow("Key colors", "Theme: the theme's own light and dark · Classic: ivory and ebony.",
                                            segments(ViewerStyle::keyColorNames(), int(vs.keyColors), "pianoKeyColors",
                                                     [](const ViewerStyle& s) { return int(s.keyColors); },
                                                     [](ViewerStyle& s, int i) { s.keyColors = ViewerStyle::KeyColors(std::clamp(i, 0, 1)); })));
        auto keyBase = [](bool black) { return PianoKeys::themeKeyColor(black); };
        p->body()->addWidget(new ControlRow("White keys", "A color of your own for the white keys.",
                                            color("pianoWhiteKeys", [keyBase](const ViewerStyle& s) { return s.whiteKeyColor.isValid() ? s.whiteKeyColor : keyBase(false); },
                                                  [](const ViewerStyle& s) { return s.whiteKeyColor; },
                                                  [](ViewerStyle& s, const QColor& c) { s.whiteKeyColor = c; })));
        p->body()->addWidget(new ControlRow("Black keys", "A color of your own for the black keys.",
                                            color("pianoBlackKeys", [keyBase](const ViewerStyle& s) { return s.blackKeyColor.isValid() ? s.blackKeyColor : keyBase(true); },
                                                  [](const ViewerStyle& s) { return s.blackKeyColor; },
                                                  [](ViewerStyle& s, const QColor& c) { s.blackKeyColor = c; })));
        p->body()->addWidget(new ControlRow("Corners", "How rounded the keys' fronts are.",
                                            value(0, 200, vs.keyRoundness, def.keyRoundness, "%", "pianoRoundness",
                                                  [](const ViewerStyle& s) { return s.keyRoundness; }, [](ViewerStyle& s, int x) { s.keyRoundness = x; })));
        p->body()->addWidget(new ControlRow("Opacity", "Lower it to let the keys sit back.",
                                            value(30, 100, vs.keyboardOpacity, def.keyboardOpacity, "%", "pianoOpacity",
                                                  [](const ViewerStyle& s) { return s.keyboardOpacity; }, [](ViewerStyle& s, int x) { s.keyboardOpacity = x; })));
        grid->add(p);
    }
    // ---- Light and glow
    {
        auto* p = new ::Panel("sparkle", "Light and glow", "What a sounding key is lit with, and how it glows");
        p->setObjectName("pianoPanelGlow");
        p->body()->addWidget(new ControlRow("Sounding keys", "Lit in the key light, or in the color of their note (notes, chord notes and run notes each their own).",
                                            segments(ViewerStyle::keyHighlightNames(), int(vs.keyHighlight), "pianoKeyHighlight",
                                                     [](const ViewerStyle& s) { return int(s.keyHighlight); },
                                                     [](ViewerStyle& s, int i) { s.keyHighlight = ViewerStyle::KeyHighlight(std::clamp(i, 0, 1)); })));
        // The light the floaters use (their own, if one was set in Settings; else the shared one).
        p->body()->addWidget(new ControlRow("Key light", "The light on a sounding key. Theme: the theme's own.",
                                            color("pianoKeyLight", [](const ViewerStyle& s) { return s.keyLightFor(true); },
                                                  [](const ViewerStyle& s) { return s.floaterKeyLight.isValid() ? s.floaterKeyLight : s.keyLight; },
                                                  [](ViewerStyle& s, const QColor& c) {
                                                      if (s.floaterKeyLight.isValid() && c.isValid()) s.floaterKeyLight = c;
                                                      else if (!c.isValid() && s.floaterKeyLight.isValid()) s.floaterKeyLight = QColor();
                                                      else s.keyLight = c;
                                                  })));
        p->body()->addWidget(new ControlRow("Glow", "A sounding key glows, its light spreading over the notes above it.",
                                            toggle(vs.glow, "pianoGlow", [](const ViewerStyle& s) { return s.glow; }, [](ViewerStyle& s, bool on) { s.glow = on; }),
                                            Help{"Turn it off for keys that only change color.", {}, {}, {}}));
        p->body()->addWidget(new ControlRow("Intensity", "How bright the glow is.",
                                            value(10, 100, vs.glowIntensity, def.glowIntensity, "%", "pianoGlowIntensity",
                                                  [](const ViewerStyle& s) { return s.glowIntensity; }, [](ViewerStyle& s, int x) { s.glowIntensity = x; })));
        p->body()->addWidget(new ControlRow("Reach", "How far the glow rises above the keys.",
                                            value(8, 80, vs.glowSize, def.glowSize, " px", "pianoGlowSize",
                                                  [](const ViewerStyle& s) { return s.glowSize; }, [](ViewerStyle& s, int x) { s.glowSize = x; })));
        p->body()->addWidget(new ControlRow("Landing notes glow", "The next note glows as it falls onto its key.",
                                            toggle(vs.glowNotes, "pianoGlowNotes", [](const ViewerStyle& s) { return s.glowNotes; },
                                                   [](ViewerStyle& s, bool on) { s.glowNotes = on; })));
        grid->add(p);
    }
    // ---- Motion
    {
        auto* p = new ::Panel("activity", "Motion", "How the notes move and the keys go down and up");
        p->setObjectName("pianoPanelMotion");
        p->body()->addWidget(new ControlRow("Notes", "Falling: the coming notes fall onto their keys · Ascending: each key played rises from it.",
                                            segments(ViewerStyle::pianoMotionNames(), int(vs.pianoMotion), "pianoMotion",
                                                     [](const ViewerStyle& s) { return int(s.pianoMotion); },
                                                     [](ViewerStyle& s, int i) { s.pianoMotion = ViewerStyle::PianoMotion(std::clamp(i, 0, 1)); })));
        p->body()->addWidget(new ControlRow("Fall speed", "Faster notes show less of what's coming, further apart.",
                                            value(50, 250, vs.fallSpeed, def.fallSpeed, "%", "pianoFallSpeed",
                                                  [](const ViewerStyle& s) { return s.fallSpeed; }, [](ViewerStyle& s, int x) { s.fallSpeed = x; })));
        p->body()->addWidget(new ControlRow("Keys stay lit", "For as long as their note sounds, or exactly while the key is down.",
                                            segments(ViewerStyle::keyHoldNames(), int(vs.keyHold), "pianoKeyHold",
                                                     [](const ViewerStyle& s) { return int(s.keyHold); },
                                                     [](ViewerStyle& s, int i) { s.keyHold = ViewerStyle::KeyHold(std::clamp(i, 0, 1)); }),
                                            Help{"shhh presses a key only briefly (the playback profile's key hold) — a long note's key is up long before "
                                                 "the note is over.", "While the key is down: exactly what reaches the game, a quick flash for most notes.",
                                                 "For the note's length (the default): each key stays down as long as its note lasts in the sheet's timing.", {}}));
        p->body()->addWidget(new ControlRow("Press depth", "How far a key sinks when it's played.",
                                            value(0, 200, vs.pressDepth, def.pressDepth, "%", "pianoPressDepth",
                                                  [](const ViewerStyle& s) { return s.pressDepth; }, [](ViewerStyle& s, int x) { s.pressDepth = x; })));
        p->body()->addWidget(new ControlRow("Release", "How gently a key comes back up.",
                                            value(40, 600, vs.releaseMs, def.releaseMs, " ms", "pianoRelease",
                                                  [](const ViewerStyle& s) { return s.releaseMs; }, [](ViewerStyle& s, int x) { s.releaseMs = x; })));
        grid->add(p);
    }
    // ---- Labels and size
    {
        auto* p = new ::Panel("font", "Labels and size", "What the keys say, and how big they are");
        p->setObjectName("pianoPanelLabels");
        auto* labels = new Dropdown(ViewerStyle::keyLabelNames(), ViewerStyle::keyLabelNames().value(int(vs.keyLabels)), "font");
        labels->setObjectName("pianoKeyLabels");
        labels->setDescriptions({"No labels on the keys.", "The note (C4) and, set apart, the key that plays it (t).",
                                 "Only the computer key that plays each one (t, y, u …).", "Only the note on every white key (C4, D4 …)."});
        connect(labels, &Dropdown::changed, this, [labels] {
            const int i = std::max(0, labels->currentIndex());
            changeStyle([i](ViewerStyle& s) { s.keyLabels = ViewerStyle::KeyLabels(i); });
        });
        m_syncs << [labels] { labels->setCurrent(ViewerStyle::keyLabelNames().value(int(ViewerStyle::current().keyLabels)), false); };
        p->body()->addWidget(new ControlRow("Labels", "What the keys are labeled with (only where there's room).", labels));
        p->body()->addWidget(new ControlRow("Names along the bottom", "The names of the sounding notes, each under its key.",
                                            toggle(vs.noteStrip, "pianoNoteStrip", [](const ViewerStyle& s) { return s.noteStrip; },
                                                   [](ViewerStyle& s, bool on) { s.noteStrip = on; })));
        p->body()->addWidget(new ControlRow("Key height", "How tall the keys are at most; the notes falling onto them get the rest.",
                                            value(24, 140, vs.keyboardSize, def.keyboardSize, " px", "pianoKeySize",
                                                  [](const ViewerStyle& s) { return s.keyboardSize; }, [](ViewerStyle& s, int x) { s.keyboardSize = x; })));
        grid->add(p);
    }
    v->addWidget(grid);
    return host;
}
