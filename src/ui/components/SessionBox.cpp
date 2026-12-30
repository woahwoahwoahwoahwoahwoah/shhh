#include "SessionBox.h"
#include "TargetPicker.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Humanizer.h"
#include "core/Keys.h"
#include "core/MidiDevices.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/Presets.h"
#include "core/SheetStore.h"
#include "core/Input.h"
#include "core/humanize/Studio.h"
#include "ui/Theme.h"
#include "ui/components/Access.h"
#include "ui/components/ConfigPick.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/HumanizeSheet.h"
#include "ui/components/MidiPanel.h"
#include "ui/components/MidiTracksPanel.h"
#include "ui/components/QueuePanel.h"
#include "ui/components/VelocityPanel.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/pages/ProfilePicker.h"
#include "ui/viewer/Floaters.h"

#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace {
QString holdToPlayText() {
    const QList<quint32>& keys = Preferences::instance().keys(Preferences::Action::Pause);
    return keys.isEmpty() ? QStringLiteral("Hold a key to play") : QStringLiteral("Hold %1 to play").arg(Keys::name(keys.first()));
}

QString outputText() {
    return MidiDevices::instance().outputStatus() == MidiDevices::Status::Connected
               ? QStringLiteral("Notes go only to the MIDI output: no keys are pressed.")
               : QStringLiteral("No MIDI output is connected, so keys are pressed.");
}

}

QString sustainWarning() {
    const Preferences& p = Preferences::instance();
    const MidiDevices* const midi = MidiDevices::made();
    if (midi && midi->keysOff()) return QStringLiteral("A MIDI output is connected: the notes ring on there, and no key is pressed.");
    const quint32 vk = p.pedalKey();
    QStringList text;
    if (!vk) text << QStringLiteral("No pedal key, so only a MIDI output sustains.");
    if (Autoplayer::instance().natural() && p.sustainMode() != Preferences::SustainMode::Always)
        text << QStringLiteral("In Natural Mode only Always applies, since you play the notes.");
    for (int a = 0; a < Preferences::kActionCount && vk; ++a)
        if (p.isBound(Preferences::Action(a), vk)) {
            text << QStringLiteral("%1 is also your %2 key: choose another pedal key.").arg(Keys::name(vk), Preferences::actionName(Preferences::Action(a)));
            break;
        }
    return text.join(QLatin1Char(' '));
}

namespace {
class GroupColumns : public QVBoxLayout {
public:
    explicit GroupColumns(QWidget* on) : QVBoxLayout(on) {}
    bool hasHeightForWidth() const override { return true; }
    QSize minimumSize() const override { return {QVBoxLayout::minimumSize().width(), 0}; }
    int heightForWidth(int w) const override { return w < kTwo ? QVBoxLayout::heightForWidth(w) : spread(w, nullptr); }
    int minimumHeightForWidth(int w) const override { return w < kTwo ? QVBoxLayout::minimumHeightForWidth(w) : spread(w, nullptr); }
    void setGeometry(const QRect& r) override {
        if (r.width() >= kTwo) {
            QLayout::setGeometry(r);
            spread(r.width(), &r);
            return;
        }
        const QVector<FieldGroup*> all = groups();
        for (int i = 0; i < all.size(); ++i) dress(all[i], i == 0);
        QVBoxLayout::setGeometry(r);
    }
    static void dress(FieldGroup* g, bool first) {
        const int top = first ? kFirst : kNext;
        if (g->plain() && g->layout()->contentsMargins().top() == top) return;
        g->setPlain(first);
        g->layout()->setContentsMargins(0, top, 0, 0);
    }
    static constexpr int kTwo = 600, kBetween = 40, kFirst = 6, kNext = 20;
private:
    QVector<FieldGroup*> groups() const {
        QVector<FieldGroup*> all;
        for (int i = 0; i < count(); ++i)
            if (auto* g = qobject_cast<FieldGroup*>(itemAt(i)->widget()); g && !itemAt(i)->isEmpty()) all << g;
        return all;
    }
    int spread(int w, const QRect* put) const {
        const QVector<FieldGroup*> all = groups();
        const QMargins m = contentsMargins();
        const int column = (w - m.left() - m.right() - kBetween) / 2;
        QVector<int> tall;
        int total = 0;
        for (const FieldGroup* g : all) {
            tall << g->heightForWidth(column) - g->layout()->contentsMargins().top();
            total += tall.last() + kNext;
        }
        int split = int(all.size()), least = total, left = 0;
        for (int i = 0; i + 1 < all.size(); ++i) {
            left += tall[i] + kNext;
            if (const int higher = std::max(left, total - left); higher < least) { least = higher; split = i + 1; }
        }
        int ends[2] = {m.top(), m.top()};
        for (int i = 0; i < all.size(); ++i) {
            const int side = i < split ? 0 : 1, h = tall[i] + (i == 0 || i == split ? kFirst : kNext);
            if (put) {
                dress(all[i], i == 0 || i == split);
                all[i]->setGeometry(put->left() + m.left() + side * (column + kBetween), put->top() + ends[side], column, h);
            }
            ends[side] += h;
        }
        return std::max(ends[0], ends[1]) + m.bottom();
    }
};

class TabScroll : public SteadyScroll {
public:
    explicit TabScroll(QWidget* content) {
        setObjectName("sessionTabScroll");
        setFrameShape(QFrame::NoFrame);
        setWidgetResizable(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setAutoFillBackground(false);
        content->setAutoFillBackground(false);
        setWidget(content);
        content->setAutoFillBackground(false);
    }
    QSize minimumSizeHint() const override { return {widget() ? widget()->minimumSizeHint().width() : 0, 60}; }
};
}

SessionBox::SessionBox(bool floating, QWidget* parent)
    : Card(QMargins(0, 0, 0, 0), false, 0, parent), m_floating(floating) {
    auto* session = this;
    const auto& prefs = Preferences::instance();
    s_boxes << this;
    setObjectName(floating ? QStringLiteral("floatingSessionBox") : QStringLiteral("sessionBox"));
    m_tabs = new TabBar({"Playing", "Sound", "MIDI", "Sheet", "Target"}, 0);
    m_tabs->setObjectName("sessionTabs");
    m_tabs->setFill(true);
    m_tabs->setTips({"How keys are pressed, Note Configuration, Humanization and the playback profile",
                     "Speed, tempo, pitch and sustain",
                     "MIDI devices, MIDI playback, velocity and tracks",
                     "The sheet to play, the queue and your presets",
                     "Which window the notes go to"});
    connect(m_tabs, &TabBar::changed, this, [this](int i) { showTab(i, true); });
    auto* top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(6);
    top->addWidget(m_tabs, 1);
    if (!floating) {
        auto* pop = new IconButton("window", "Open the Session box in its own floating window, over your game", 26, 14);
        pop->setObjectName("sessionFloat");
        connect(pop, &QAbstractButton::clicked, this, [] { FloaterManager::instance().open(QStringLiteral("session")); });
        top->addWidget(pop, 0, Qt::AlignVCenter);
    }
    session->body()->addLayout(top);
    m_pages = new QStackedWidget;
    m_pages->setObjectName("sessionPages");
    auto tabPage = [this, floating](const char* name) {
        auto* w = new QWidget;
        w->setObjectName(QString::fromLatin1(name));
        QVBoxLayout* v = floating ? new GroupColumns(w) : new QVBoxLayout(w);
        v->setContentsMargins(floating ? FieldGroup::kSide : 0, 0, floating ? FieldGroup::kSide : kGutter, floating ? 10 : 0);
        v->setSpacing(0);
        m_pages->addWidget(new TabScroll(w));
        return v;
    };
    QVBoxLayout* playingBox = tabPage("sessionTabPlaying");
    QVBoxLayout* soundBox = tabPage("sessionTabSound");
    QVBoxLayout* midiBox = tabPage("sessionTabMidi");
    QVBoxLayout* sheetBox = tabPage("sessionTabSheet");
    QVBoxLayout* targetBox = tabPage("sessionTabTarget");
    session->body()->addWidget(m_pages, 1);
    for (int i = 0; i < m_pages->count(); ++i)
        if (auto* area = qobject_cast<QScrollArea*>(m_pages->widget(i))) new OverlayScrollBar(area, this);
    auto group = [floating](QVBoxLayout* box, const char* name, const QString& title, const QString& icon, const QString& subtitle = {}) {
        auto* g = new FieldGroup(title, icon, subtitle);
        g->setObjectName(QString::fromLatin1(name));
        if (floating) GroupColumns::dress(g, box->count() == 0);
        else g->setPlain(box->count() == 0);
        box->addWidget(g);
        return g;
    };
    auto together = [](const QList<QWidget*>& controls, int gap) {
        auto* host = new QWidget;
        auto* line = new QHBoxLayout(host);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(gap);
        for (QWidget* w : controls) line->addWidget(w, 0, Qt::AlignVCenter);
        return host;
    };

    FieldGroup* keysGroup = group(playingBox, "sessionKeysGroup", "Keys", "keyboard");
    m_pressMode = new SegmentedControl({"Hold", "Instant"}, prefs.instantPress() ? 1 : 0);
    m_pressMode->setObjectName("pressMode");
    m_pressMode->setToolTip("In Manual Mode. Hold: each note's keys stay down for their length (playback profile, Note Configuration) · "
                            "Instant: every key is pressed and let go at once. The timing between notes doesn't change.");
    connect(m_pressMode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setInstantPress(i == 1);
        toast(i == 1 ? QStringLiteral("Keys are pressed and let go at once") : QStringLiteral("Keys are held for each note's length"), "keyboard");
    });
    m_holdToRun = new Toggle(prefs.holdToPlay(Autoplayer::instance().mode()));
    m_holdToRun->setObjectName("holdToRun");
    m_holdToRun->setAccessibleName(holdToPlayText());
    connect(m_holdToRun, &QAbstractButton::toggled, this, [this](bool on) {
        auto& p = Preferences::instance();
        const bool automatic = Autoplayer::instance().automatic();
        if (automatic) p.setHoldToRun(on);
        else p.setManualHoldToPlay(on);
        const QString key = p.keyNames(Preferences::Action::Pause);
        const QString held = key.isEmpty() ? QStringLiteral("the pause key") : key;
        if (automatic)
            toast(on ? QStringLiteral("Automatic plays only while %1 is held").arg(held)
                     : QStringLiteral("Automatic plays the whole sheet by itself again"), "keyboard");
        else
            toast(on ? QStringLiteral("Manual: hold %1 and the notes play on in their own time").arg(held)
                     : QStringLiteral("Manual: %1 pauses again").arg(held), "keyboard");
        refresh();
    });
    m_holdRow = keysGroup->addRow(holdToPlayText(), QStringLiteral("Notes play on while the key is down"), m_holdToRun);
    m_holdRow->titleLabel()->setObjectName("holdToRunLabel");
    {
        auto* anyMore = new IconButton("settings", "Which keys, and how chords are recognized (Settings › Playback)", 26, 14);
        anyMore->setObjectName("anyKeysSettings");
        connect(anyMore, &QAbstractButton::clicked, [] {
            navigateTo("settings");
            emit Bus::instance().revealSetting("anyKeys");
        });
        const QString tip = QStringLiteral("Your own keys stand in for the trigger: keys pressed together play the next note or chord: "
                                           "Q, I, P and S at once play [qet]. The keys don't reach the game while shhh listens.");
        m_anyKeys = new Toggle(prefs.anyKeys().enabled);
        m_anyKeys->setObjectName("autoplayerAnyKeys");
        m_anyKeys->setAccessibleName("Play with any keys");
        m_anyKeys->setToolTip(tip);
        connect(m_anyKeys, &QAbstractButton::toggled, this, [](bool on) {
            AnyKeyInput a = Preferences::instance().anyKeys();
            a.enabled = on;
            Preferences::instance().setAnyKeys(a);
            toast(on ? QStringLiteral("Any keys play the next note") : QStringLiteral("Only the trigger keys play notes"), "keyboard");
        });
        m_anyKeysRow = keysGroup->addRow("Play with any keys", "Your own keys stand in for the trigger", together({anyMore, m_anyKeys}, 8), tip);
    }
    m_fullKeyboard = new Toggle(prefs.fullKeyboard());
    m_fullKeyboard->setObjectName("fullKeyboard");
    m_fullKeyboard->setAccessibleName("88 Keys");
    connect(m_fullKeyboard, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setFullKeyboard(on);
        toast(on ? QStringLiteral("88 Keys: MIDI sheets play at their own pitch on the MIDI output") : QStringLiteral("The MIDI output plays the game's 61 keys"), "piano");
    });
    keysGroup->addRow("88 Keys", "MIDI sheets use a full piano on the MIDI output", m_fullKeyboard,
                          "On the MIDI output, a sheet imported from a MIDI file plays every note at its own pitch, across a piano's 88 keys "
                          "(A0 to C8), instead of where it was moved to fit the game's 61. The keys pressed in the game stay the same. "
                          "A sheet can have 88 Keys of its own too, in Sheets › Details.");
    m_noDoubles = new Toggle(prefs.noDoubles());
    m_noDoubles->setObjectName("noDoubles");
    m_noDoubles->setAccessibleName("No Doubles");
    connect(m_noDoubles, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setNoDoubles(on);
        toast(on ? QStringLiteral("No Doubles: a key still down isn't struck again") : QStringLiteral("Keys still down are struck again"), "keyboard");
    });
    keysGroup->addRow("No Doubles", "A key that's still down isn't struck again", m_noDoubles,
                      "A key that's still down isn't struck again (nor its MIDI note): it stays down, as long as the longer of the "
                      "two. Held notes, restrikes and sustain go on as they are. A key that has come up plays again as usual.");
    m_pressRow = keysGroup->addRow("Key presses", "Held, or let go at once", m_pressMode, m_pressMode->toolTip());

    FieldGroup* timingGroup = group(playingBox, "sessionTimingGroup", "Note Configuration", "clock");
    timingGroup->titleLabel()->setObjectName("autoplayerTimingLabel");
    m_timingMode = new SegmentedControl({"Configured", "Original"}, prefs.originalTiming() ? 1 : 0);
    m_timingMode->setObjectName("autoplayerTiming");
    m_timingMode->setToolTip("Configured: timed by Note Configuration of this playback mode · Original: the sheet's own timing, "
                             "without Note Configuration. Switches at once, even while playing.");
    connect(m_timingMode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setOriginalTiming(i == 1);
        toast(i == 1 ? QStringLiteral("Original: Note Configuration is off") : QStringLiteral("Configured: Note Configuration is on"), "sparkle");
    });
    m_timingRow = timingGroup->addRow("Configuration", {}, m_timingMode, m_timingMode->toolTip(), true);
    {
        auto* editHum = new Button("Edit", "settings", Button::Ghost, true);
        editHum->setObjectName("noteConfigurationOpen");
        editHum->setToolTip("Shape the timing of this playback mode in Note Configuration (Natural: how your playing is followed)");
        connect(editHum, &QAbstractButton::clicked, [] {
            if (Autoplayer::instance().natural()) emit Bus::instance().openNaturalSettings();
            else navigateTo("humanizer");
        });
        timingGroup->addHeaderWidget(editHum);
    }

    FieldGroup* humanizeGroup = group(playingBox, "sessionHumanizeGroup", "Humanization", "wand");
    {
        auto* edit = new Button("Edit", "settings", Button::Ghost, true);
        edit->setObjectName("humanizationOpen");
        edit->setToolTip("All settings, and a picture of the sheet before and after, on the Smart Humanization page");
        connect(edit, &QAbstractButton::clicked, [] { navigateTo("humanization"); });
        humanizeGroup->addHeaderWidget(edit);
        m_humanizeRow = humanizeGroup->addRow("This sheet", {}, new HumanizeSheet(QStringLiteral("session")), "Makes the loaded sheet sound as if a person played it. Its original is kept");
        m_humanizeEvery = humanizeGroup->addRow(HumanizeEvery::title(), HumanizeEvery::text(), new HumanizeEvery("sessionHumanizeEvery"), HumanizeEvery::tip());
        m_humanizeConfig = humanizeGroup->addRow("Config", "Your saved humanization settings", new ConfigPick("sessionHumanizeConfig"), {}, true);
        struct Part { const char* title; const char* text; const char* name; bool& (*on)(Humanize::Settings&); };
        static constexpr Part kParts[] = {
            {"Pedal", "Pressed and lifted by the AI", "sessionHumanizePedal", [](Humanize::Settings& s) -> bool& { return s.pedal.on; }},
            {"Velocity", "How loud each note is, by the AI", "sessionHumanizeVelocity", [](Humanize::Settings& s) -> bool& { return s.velocity.on; }},
            {"MIDI Randomization", "", "sessionHumanizeRandom", [](Humanize::Settings& s) -> bool& { return s.random.on; }}};
        for (int i = 0; i < 3; ++i) {
            auto* t = m_humanizeParts[i] = new Toggle;
            t->setObjectName(QLatin1String(kParts[i].name));
            connect(t, &QAbstractButton::toggled, this, [on = kParts[i].on](bool v) {
                Humanize::SettingsStore::instance().change([&](Humanize::Settings& s) { on(s) = v; });
            });
            BriefRow* row = humanizeGroup->addRow(QLatin1String(kParts[i].title), QLatin1String(kParts[i].text), t, "Used the next time you start Humanization. The same switch as on the Smart Humanization page");
            if (i == 2) m_humanizeRandom = row;
        }
        auto* turnOn = new Button("Turn on", {}, Button::Secondary, true);
        turnOn->setObjectName("sessionHumanizeSustain");
        connect(turnOn, &QAbstractButton::clicked, this, [] { Preferences::instance().setSimulateSustain(true); });
        m_humanizeOffer = humanizeGroup->addRow("Sustain is off", "You won't hear this sheet's pedal", turnOn, "Turns on Simulate Sustain, in the Sound tab");
    }

    FieldGroup* profileGroup = group(playingBox, "sessionProfileGroup", "Playback profile", "activity", "How long keys are held, and how often they're struck");
    auto* manage = new Button("Choose…", {}, Button::Ghost, true);
    manage->setObjectName("profileChoose");
    manage->setToolTip("All your playback profiles, with what each does. Choose one, or open one to edit");
    connect(manage, &QAbstractButton::clicked, this, [this] { ProfilePicker::choose(this); });
    profileGroup->addHeaderWidget(manage);
    m_profile = new Dropdown({}, {}, "activity");
    m_profile->setObjectName("profile");
    m_profile->setAccessibleName("Playback profile");
    m_profile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_profile, &Dropdown::aboutToOpen, this, &SessionBox::refreshProfiles);
    connect(m_profile, &Dropdown::changed, this, [this] {
        const int i = m_profile->currentIndex();
        if (i < 0 || i >= m_profileIds.size()) return;
        Preferences::instance().setActiveProfile(m_profileIds[i]);
        toast(QStringLiteral("Profile: %1").arg(Preferences::instance().activeProfile().name), "activity");
    });
    profileGroup->addPlain(m_profile);
    m_profileNote = profileGroup->addNote();

    FieldGroup* speedGroup = group(soundBox, "sessionSpeedGroup", "Speed", "clock", "Faster or slower, at once. The sheet stays as it is.");
    m_speed = new SliderField(Preferences::kSpeedMin, Preferences::kSpeedMax, prefs.speedPercent(), 100, "%", 25);
    m_speed->setObjectName("speedControl");
    nameControl(m_speed, "Speed");
    m_speed->slider()->setObjectName("speedSlider");
    m_speed->slider()->setAccessibleName("Speed");
    m_speed->slider()->setSnap(5);
    m_speed->spin()->setObjectName("speed");
    m_speed->setTip("Playback speed: 200% plays twice as fast. Applies at once, even while playing.");
    m_speed->setStepButtons(5, "Slower (−5%)", "Faster (+5%)");
    connect(m_speed, &SliderField::valueChanged, this, [](int v) { Preferences::instance().setSpeedPercent(v); });
    speedGroup->addPlain(m_speed);
    m_speedReset = new Button("Normal", "undo", Button::Ghost, true);
    m_speedReset->setObjectName("speedReset");
    m_speedReset->setToolTip("Back to 100%");
    QSizePolicy kept = m_speedReset->sizePolicy();
    kept.setRetainSizeWhenHidden(true);
    m_speedReset->setSizePolicy(kept);
    connect(m_speedReset, &QAbstractButton::clicked, this, [this] { m_speed->setValue(100, true); });
    speedGroup->addHeaderWidget(m_speedReset);
    m_bpm = new QSpinBox;
    m_bpm->setObjectName("bpm");
    m_bpm->setRange(1, 2000);
    m_bpm->setSuffix(" BPM");
    m_bpm->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_bpm->setAlignment(Qt::AlignCenter);
    m_bpm->ensurePolished();
    m_bpm->setFixedWidth(std::max(108, m_bpm->sizeHint().width() + 12));
    m_bpm->setKeyboardTracking(false);
    m_bpm->setToolTip("Tempo of Automatic playback, in beats per minute, a beat being the sheet's most common gap between notes. "
                      "Changing it changes the speed. The sheet itself stays as it is.");
    connect(m_bpm, &QSpinBox::valueChanged, this, [](int v) { Autoplayer::instance().setBpm(v); });
    m_tempoRow = speedGroup->addRow("Tempo", "Changing it changes the speed", m_bpm, m_bpm->toolTip());

    FieldGroup* pitchGroup = group(soundBox, "sessionPitchGroup", "Pitch", "transpose");
    m_transpose = new RangeControl(Preferences::kTransposeMin, Preferences::kTransposeMax, prefs.transpose(), 12);
    m_transpose->setObjectName("transpose");
    connect(m_transpose, &RangeControl::valueChanged, this, [](int v) { Preferences::instance().setTranspose(v); });
    pitchGroup->addRow("Transpose", "Moves notes by semitones", m_transpose, "Shift every note by semitones (−24 to +24), from the next note played");
    m_octave = new RangeControl(Preferences::kOctaveMin, Preferences::kOctaveMax, prefs.octave(), 1);
    m_octave->setObjectName("octave");
    connect(m_octave, &RangeControl::valueChanged, this, [](int v) { Preferences::instance().setOctave(v); });
    pitchGroup->addRow("Octave", "Moves notes by octaves", m_octave, "Shift every note by whole octaves (−4 to +4), from the next note played");
    m_smartTranspose = new Toggle(prefs.smartTranspose());
    m_smartTranspose->setObjectName("smartTranspose");
    m_smartTranspose->setAccessibleName("Smart Transpose");
    connect(m_smartTranspose, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setSmartTranspose(on);
        toast(on ? QStringLiteral("Smart Transpose: notes past the keyboard play in range") : QStringLiteral("Smart Transpose off: notes keep their written octave"),
              "transpose");
    });
    pitchGroup->addRow("Smart Transpose", "Brings notes past the keyboard back into range", m_smartTranspose,
                       "Notes past the keyboard move by whole octaves into range, as you see and as they play, keys and MIDI alike, "
                       "and their octave marks go. With 88 Keys and a MIDI output, the range is a piano's 88 keys. The sheet itself "
                       "doesn't change: turn it off and every note is back as written.");
    m_pitchNote = pitchGroup->addNote();

    FieldGroup* sustainGroup = group(soundBox, "sessionSustainGroup", "Sustain", "waveform");
    m_sustain = new Toggle(prefs.simulateSustain());
    m_sustain->setObjectName("simulateSustain");
    m_sustain->setAccessibleName("Simulate Sustain");
    connect(m_sustain, &QAbstractButton::toggled, this, [this, sustainGroup](bool on) {
        Preferences::instance().setSimulateSustain(on);
        if (on) showGroup(sustainGroup);
        toast(on ? QStringLiteral("Sustain on: %1").arg(Preferences::sustainModeName(Preferences::instance().sustainMode()))
                 : QStringLiteral("Sustain off: notes stop with their keys"), "waveform");
    });
    m_sustainMode = new Dropdown(Preferences::sustainModeNames(), Preferences::sustainModeName(prefs.sustainMode()));
    m_sustainMode->setObjectName("sustainMode");
    m_sustainMode->setAccessibleName("Sustain mode");
    m_sustainMode->setDescriptions({QStringLiteral("Follows the pedal in the sheet. A sheet without one gets a pedal from shhh: held while the music rings, lifted for a "
                                                   "moment at each chord so they don't blur, and let go after the cutoff of silence."),
                                    QStringLiteral("Holds the pedal key from the first note to the end, and lets go when playing pauses, stops or ends."),
                                    QStringLiteral("For games where one press of the pedal key turns sustain on and the next one turns it off. Follows the pedal just like "
                                                   "Pedal, but presses the key once each time the pedal goes down or comes up. Start with sustain off in the game.")});
    connect(m_sustainMode, &Dropdown::changed, this, [this] {
        const int i = m_sustainMode->currentIndex();
        if (i < 0) return;
        Preferences::instance().setSustainMode(Preferences::SustainMode(i));
        toast(QStringLiteral("Sustain: %1").arg(m_sustainMode->current()), "waveform");
    });
    m_sustainMode->setToolTip("Pedal, Always or Toggle: open the list to read what each one does");
    sustainGroup->addRow("Simulate Sustain", "Notes ring on, like a held piano pedal", together({m_sustainMode, m_sustain}, 10),
                         "Holds your game's pedal key down while it's the window in front, or sustains on the MIDI output when one is connected. "
                         "Nothing is left held when playing pauses, stops or ends.");
    m_sustainNote = sustainGroup->addNote();
    m_sustainNote->setObjectName("sustainNote");
    {
        m_pedalKey = new KeyRecorder(true);
        m_pedalKey->setObjectName("pedalKey");
        m_pedalKey->setSlim(true);
        m_pedalKey->setAccessibleName("Pedal key");
        m_pedalKey->setToolTip("Click, then press the key your game uses as its sustain pedal. Delete or Backspace: no key");
        connect(m_pedalKey, &KeyRecorder::recorded, this, [this](quint32 vk) {
            if (Keys::isNoteKey(vk)) {
                notifyError(QStringLiteral("%1 plays a note: choose a key your sheets don't use, like Space").arg(Keys::name(vk)));
                refresh();
                return;
            }
            Preferences::instance().setPedalKey(vk);
            toast(QStringLiteral("Pedal key: %1").arg(Keys::name(vk)), "keyboard");
        });
        connect(m_pedalKey, &KeyRecorder::cleared, this, [] {
            Preferences::instance().setPedalKey(0);
            toast(QStringLiteral("No pedal key: only a MIDI output sustains"), "keyboard");
        });
        connect(m_pedalKey, &KeyRecorder::cancelled, this, &SessionBox::refresh);
        connect(&KeySender::instance(), &KeySender::pedalMoved, m_pedalKey, &KeyRecorder::setHeld);
        m_pedalKey->setHeld(KeySender::instance().pedalHeld);
        BriefRow* pedalRow = sustainGroup->addRow("Pedal key", "The key your game sustains with", m_pedalKey, m_pedalKey->toolTip());
        m_sustainInverted = new Toggle(prefs.sustainInverted());
        m_sustainInverted->setObjectName("sustainInverted");
        m_sustainInverted->setToolTip("For games that sustain unless the key is down: the pedal key is held while the pedal is up, "
                                      "and let go while it's down");
        connect(m_sustainInverted, &QAbstractButton::toggled, this, [](bool on) {
            Preferences::instance().setSustainInverted(on);
            toast(on ? QStringLiteral("Inverted: the pedal key is held while the pedal is up")
                     : QStringLiteral("The pedal key is held while the pedal is down"), "waveform");
        });
        m_invertedRow = sustainGroup->addRow("Inverted", "For games that sustain until the key is pressed", m_sustainInverted, m_sustainInverted->toolTip());
        m_sustainRows << pedalRow;
    }
    m_sustainCutoff = new SliderField(Preferences::kSustainMinMs / 100, Preferences::kSustainMaxMs / 100, prefs.sustainCutoffMs() / 100, 40, " s", 50);
    m_sustainCutoff->setDecimals(1);
    m_sustainCutoff->setObjectName("sustainCutoff");
    m_sustainCutoff->slider()->setAccessibleName("Sustain cutoff");
    m_sustainCutoff->setTip("The longest a note rings on after its key comes up: the pedal lifts after this much silence");
    connect(m_sustainCutoff, &SliderField::valueChanged, this, [](int tenths) { Preferences::instance().setSustainCutoffMs(tenths * 100); });
    m_sustainRows << sustainGroup->addRow("Cutoff", "How long notes can ring", m_sustainCutoff);

    FieldGroup* devicesGroup = group(midiBox, "sessionMidiDevicesGroup", "MIDI Devices", "piano", "Your MIDI keyboard, and where notes go as MIDI");
    devicesGroup->addPlain(new MidiPanel("session"));

    m_midiPlayGroup = group(midiBox, "sessionMidiPlaybackGroup", "MIDI Playback", "play", outputText());
    m_midiPlayGroup->subtitleLabel()->setObjectName("sessionMidiModeNote");
    m_keepMidi = new Toggle(prefs.keepMidiPlaying());
    m_keepMidi->setObjectName("keepMidiPlaying");
    m_keepMidi->setAccessibleName("Keep MIDI Playing");
    connect(m_keepMidi, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setKeepMidiPlaying(on);
        toast(on ? QStringLiteral("MIDI keeps playing whatever window is in front") : QStringLiteral("MIDI playing follows the target window again"), "sound");
    });
    m_midiPlayGroup->addRow("Keep MIDI Playing", "Goes on whatever window is in front", m_keepMidi,
                          "With a MIDI output connected, playback goes on whatever window is in front: shhh, the game or "
                          "anything else. Off: it follows the target window, like keys do.");
    m_midiPlayGroup->addRow("Velocity", "How hard notes are played", new VelocityPanel(VelocityPanel::Part::Basic), {}, true);

    FieldGroup* tracksGroup = group(midiBox, "sessionMidiTracksGroup", "MIDI Tracks", "bars", "Which parts of a MIDI sheet play");
    tracksGroup->addPlain(new MidiTracksPanel);

    FieldGroup* sheetGroup = group(sheetBox, "sessionSheetGroup", "Sheet", "sheets", "The one the Autoplayer plays");
    {
        auto* sheetLine = new QWidget;
        auto* sheetRow = new QHBoxLayout(sheetLine);
        sheetRow->setContentsMargins(0, 0, 0, 0);
        sheetRow->setSpacing(6);
        m_sheets = new Dropdown({}, {}, "sheets");
        m_sheets->setAccessibleName("Sheet");
        m_sheets->setPlaceholder("Choose a sheet");
        m_sheets->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(m_sheets, &Dropdown::aboutToOpen, this, &SessionBox::refreshSheets);
        connect(m_sheets, &Dropdown::changed, this, [this] {
            const int i = m_sheets->currentIndex();
            if (i < 0) return;
            if (!Library::loadIntoAutoplayer(m_sheetIds[i], this, false)) refreshSheets();
        });
        sheetRow->addWidget(m_sheets, 1);
        auto* library2 = new IconButton("sheets", "Open in Sheets");
        connect(library2, &QAbstractButton::clicked, [] {
            navigateTo("sheets");
            if (!Autoplayer::instance().sheetId().isEmpty()) emit Bus::instance().openSheet(Autoplayer::instance().sheetId());
        });
        sheetRow->addWidget(library2);
        sheetGroup->addPlain(sheetLine);
    }

    FieldGroup* queueGroup = group(sheetBox, "sessionQueueGroup", {}, {});
    auto* queue = new QueuePanel;
    queueGroup->adoptHead(queue->head());
    queueGroup->addPlain(queue);

    FieldGroup* presetGroup = group(sheetBox, "sessionPresetGroup", "Presets", "layers", "Your playback settings, saved to bring back at once");
    {
        auto* managePresets = new Button("Manage", {}, Button::Ghost, true);
        managePresets->setToolTip("Rename, update and delete presets in Settings");
        connect(managePresets, &QAbstractButton::clicked, [] {
            navigateTo("settings");
            emit Bus::instance().revealSetting("presets");
        });
        presetGroup->addHeaderWidget(managePresets);
        auto* presetLine = new QWidget;
        auto* presetRow = new QHBoxLayout(presetLine);
        presetRow->setContentsMargins(0, 0, 0, 0);
        presetRow->setSpacing(6);
        m_preset = new Dropdown({}, {}, "layers");
        m_preset->setObjectName("preset");
        m_preset->setAccessibleName("Preset");
        m_preset->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(m_preset, &Dropdown::aboutToOpen, this, &SessionBox::refreshPresets);
        connect(m_preset, &Dropdown::changed, this, [this] {
            const int i = m_preset->currentIndex();
            if (i < 0 || i >= m_presetIds.size()) return;
            const QString name = m_preset->current();
            const QStringList missing = PresetStore::instance().apply(m_presetIds[i]);
            if (missing.isEmpty()) toast(QStringLiteral("Preset: %1").arg(name), "layers");
            else notifyInfo(QStringLiteral("Preset %1 applied, except %2 (deleted): the current one was kept").arg(name, missing.join(", ")));
            refreshPresets();
        });
        presetRow->addWidget(m_preset, 1);
        auto* savePreset = new IconButton("plus", "Save these settings as a preset");
        savePreset->setObjectName("savePresetHere");
        connect(savePreset, &QAbstractButton::clicked, this, [this] {
            const auto name = Library::askText(this, "Save preset", "Name", PresetStore::instance().uniqueName("My preset"), "Save");
            if (!name || name->trimmed().isEmpty()) return;
            PresetStore::instance().add(PresetStore::capture(*name));
            toast("Preset saved", "save");
        });
        presetRow->addWidget(savePreset);
        presetGroup->addPlain(presetLine);
    }

    FieldGroup* sendGroup = group(targetBox, "sessionSendGroup", "Send notes to", "target");
    m_mode = new SegmentedControl({"System-wide", "Target window"},
                                  prefs.targetMode() == Preferences::TargetMode::Window ? 1 : 0);
    m_mode->setAccessibleName("Send notes to");
    connect(m_mode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setTargetMode(i == 1 ? Preferences::TargetMode::Window : Preferences::TargetMode::SystemWide);
        toast(i == 1 ? "Notes go only to the target window" : "Notes go to whichever window is focused", "target");
    });
    m_mode->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    sendGroup->addPlain(m_mode);
    m_targetNote = sendGroup->addNote();
    m_targetBox = sendGroup->addRow("Target window", "The only window notes are played into", new TargetPicker, {}, true);

    FieldGroup* resumeGroup = group(targetBox, "sessionResumeGroup", "When you leave the game", "play");
    m_autoResume = new Toggle(prefs.autoResume());
    m_autoResume->setObjectName("autoResume");
    connect(m_autoResume, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setAutoResume(on);
        toast(on ? "Playback paused by leaving the game plays on when you're back"
                 : "Playback paused by leaving the game waits for Resume", "play");
    });
    resumeGroup->addRow("Auto Resume", "Plays on once you're back. Your own pause or stop stays.", m_autoResume,
                        "Automatic: playback paused because you left the game's window plays on once you're back. "
                        "A pause or stop of your own is never undone.");

    for (QVBoxLayout* box : {playingBox, soundBox, midiBox, sheetBox, targetBox}) box->addStretch(1);
    session->body()->addWidget(new Divider);
    m_restartNote = makeLabel("", 11, QFont::Normal, "3", true);
    m_restartNote->setObjectName("sessionKeyNote");
    if (floating) m_restartNote->setContentsMargins(FieldGroup::kSide, 8, FieldGroup::kSide, 9);
    else m_restartNote->setContentsMargins(0, 8, 0, 0);
    session->body()->addWidget(m_restartNote);
    if (!floating) setFixedHeight(kHeight);
    else for (BriefRow* row : findChildren<BriefRow*>()) row->layout()->setContentsMargins(0, 7, 0, 7);
    for (SegmentedControl* s : {m_pressMode, m_timingMode, m_mode}) s->setBare(true);
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, [this] { refresh(); });
    connect(&ap, &Autoplayer::sheetChanged, this, [this] { refresh(); });
    connect(&ap, &Autoplayer::modeChanged, this, [this] { refresh(); });
    connect(&ap, &Autoplayer::planChanged, this, [this] { refresh(); });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] { refreshProfiles(); refreshPresets(); refresh(); });
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, &SessionBox::refresh);
    connect(&PresetStore::instance(), &PresetStore::changed, this, &SessionBox::refreshPresets);
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, [this] { refreshPresets(); refresh(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, &SessionBox::refreshSheets);
    connect(&Humanize::Studio::instance(), &Humanize::Studio::changed, this, &SessionBox::refreshHumanization);
    connect(&Humanize::ConfigStore::instance(), &Humanize::ConfigStore::listChanged, this, &SessionBox::refreshHumanization);
    refreshSheets();
    refreshProfiles();
    refreshPresets();
    refreshHumanization();
    QString lastTab = Paths::settings().value(tabKey()).toString();
    if (lastTab.isEmpty() && !floating && Paths::settings().contains("autoplayer/sessionTab"))
        lastTab = QStringList{"Sheet", "Target", "Playing", "Sound"}.value(Paths::settings().value("autoplayer/sessionTab").toInt());
    int openTab = 0;
    for (int i = 0; i < m_tabs->count(); ++i)
        if (m_tabs->tabText(i) == lastTab) openTab = i;
    showTab(openTab, false);
    refresh();
}

SessionBox::~SessionBox() { s_boxes.removeAll(QPointer<SessionBox>(this)); }

void SessionBox::paintEvent(QPaintEvent*) {}

QList<SessionBox*> SessionBox::all() {
    QList<SessionBox*> out;
    for (const auto& b : std::as_const(s_boxes)) if (b) out << b.data();
    return out;
}

void SessionBox::setEditing(bool editing) {
    if (editing == s_editing) return;
    s_editing = editing;
    for (SessionBox* b : all()) b->refresh();
}

QString SessionBox::tabKey() const {
    return m_floating ? QStringLiteral("floaters/sessionTabName") : QStringLiteral("autoplayer/sessionTabName");
}

int SessionBox::tab() const { return m_tabs->index(); }

void SessionBox::showGroup(QWidget* group) {
    QTimer::singleShot(0, group, [group] {
        QWidget* up = group->parentWidget();
        while (up && !qobject_cast<QScrollArea*>(up)) up = up->parentWidget();
        auto* area = qobject_cast<QScrollArea*>(up);
        if (!area || !group->isVisible()) return;
        QScrollBar* bar = area->verticalScrollBar();
        const int top = group->mapTo(area->widget(), QPoint(0, 0)).y();
        const int to = std::min(top, std::max(bar->value(), top + group->height() - area->viewport()->height()));
        if (to == bar->value()) return;
        if (!Theme::motion()) { bar->setValue(to); return; }
        auto* slide = new QPropertyAnimation(bar, "value", bar);
        slide->setDuration(200);
        slide->setStartValue(bar->value());
        slide->setEndValue(to);
        slide->setEasingCurve(QEasingCurve::OutCubic);
        slide->start(QAbstractAnimation::DeleteWhenStopped);
    });
}

void SessionBox::showTab(int i, bool animate) {
    i = std::clamp(i, 0, m_pages->count() - 1);
    if (m_tabs->index() != i) m_tabs->setIndex(i, false);
    m_pages->setCurrentIndex(i);
    Paths::settings().setValue(tabKey(), m_tabs->tabText(i));
    QWidget* page = m_pages->widget(i);
    if (!animate || !Theme::motion()) return;
    auto* fx = new QGraphicsOpacityEffect(page);
    fx->setOpacity(0.0);
    page->setGraphicsEffect(fx);
    auto* fade = new QPropertyAnimation(fx, "opacity", page);
    fade->setDuration(150);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    connect(fade, &QPropertyAnimation::finished, page, [page] { page->setGraphicsEffect(nullptr); });
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void SessionBox::refresh() {
    const auto& ap = Autoplayer::instance();
    const auto& prefs = Preferences::instance();
    const QString keys = prefs.keyNames(Preferences::Action::Trigger);
    const bool windowMode = prefs.targetMode() == Preferences::TargetMode::Window;
    if (m_autoResume->isChecked() != prefs.autoResume()) m_autoResume->setCheckedSilently(prefs.autoResume());
    const QString pauseName = prefs.keyNames(Preferences::Action::Pause);
    m_holdRow->setVisible(!ap.natural());
    m_holdRow->titleLabel()->setText(holdToPlayText());
    m_holdRow->setDescription(ap.automatic() ? QStringLiteral("Plays only while the key is down") : QStringLiteral("Notes play on while the key is down"));
    m_holdToRun->setAccessibleName(holdToPlayText());
    m_holdToRun->setCheckedSilently(prefs.holdToPlay(ap.mode()));
    m_noDoubles->setCheckedSilently(prefs.noDoubles());
    m_sustain->setCheckedSilently(prefs.simulateSustain());
    m_sustainCutoff->setValue(prefs.sustainCutoffMs() / 100);
    m_sustainMode->setCurrent(Preferences::sustainModeName(prefs.sustainMode()), false);
    m_sustainInverted->setCheckedSilently(prefs.sustainInverted());
    for (QWidget* w : std::as_const(m_sustainRows)) w->setVisible(prefs.simulateSustain());
    m_invertedRow->setVisible(prefs.simulateSustain() && prefs.sustainMode() == Preferences::SustainMode::Pedal);
    if (!m_pedalKey->recording()) m_pedalKey->setKeyName(prefs.pedalKey() ? Keys::name(prefs.pedalKey()) : QString());
    QString sustainText = sustainWarning();
    if (sustainText.isEmpty() && prefs.sustainMode() != Preferences::SustainMode::Always && ap.plan().pedals > 0 && !ap.natural()) sustainText = QStringLiteral("Follows this sheet's own pedal.");
    m_sustainNote->setText(sustainText);
    m_sustainNote->setVisible(prefs.simulateSustain() && !sustainText.isEmpty());
    m_fullKeyboard->setCheckedSilently(prefs.fullKeyboard());
    m_keepMidi->setCheckedSilently(prefs.keepMidiPlaying());
    m_smartTranspose->setCheckedSilently(prefs.smartTranspose());
    m_midiPlayGroup->setSubtitle(outputText());
    m_holdToRun->setToolTip(pauseName.isEmpty()
        ? QStringLiteral("Play while the pause key is held: bind one in Settings › Keyboard Shortcuts first")
        : ap.automatic()
            ? QStringLiteral("On: Automatic plays only while %1 is held: letting go stops the notes at once, holding it again carries on").arg(pauseName)
            : QStringLiteral("On: hold %1 and the notes play on in their own time, stopping the moment you let go. %2 still plays one note "
                             "at a time").arg(pauseName, keys));
    m_holdRow->titleLabel()->setToolTip(m_holdToRun->toolTip());
    m_pressMode->setIndex(prefs.instantPress() ? 1 : 0, false);
    m_pressRow->setVisible(ap.mode() == Autoplayer::Mode::Manual);
    m_speed->setValue(prefs.speedPercent());
    m_speedReset->setVisible(prefs.speedPercent() != 100);
    {
        const double base = ap.writtenBpm();
        const bool tempo = ap.automatic() && base > 0;
        m_tempoRow->setVisible(tempo);
        if (tempo) {
            const QSignalBlocker b(m_bpm);
            m_bpm->setRange(std::max(1, int(std::ceil(base * Preferences::kSpeedMin / 100.0))), int(base * Preferences::kSpeedMax / 100.0));
            m_bpm->setValue(ap.bpm());
        }
    }
    m_timingMode->setIndex(prefs.originalTiming() ? 1 : 0, false);
    m_timingMode->setVisible(!ap.natural());
    m_anyKeys->setCheckedSilently(prefs.anyKeys().enabled);
    m_anyKeysRow->setVisible(ap.mode() == Autoplayer::Mode::Manual);
    m_timingRow->setDescription(ap.natural()
        ? QStringLiteral("You play and shhh follows. Note Assist is %1.").arg(prefs.naturalMode().assist.enabled ? QStringLiteral("on") : QStringLiteral("off"))
        : prefs.originalTiming()
        ? QStringLiteral("As the sheet is written. Note Configuration is off.")
        : QStringLiteral("Timed by the %1 profile “%2”").arg(ap.automatic() ? "Automatic" : "Manual",
              ap.automatic() ? HumanizerStore::instance().automatic().name : HumanizerStore::instance().manual().name));
    m_sheets->setEnabled(!ap.inSession() && !s_editing);
    m_sheets->setToolTip(ap.inSession() ? QStringLiteral("Stop the autoplayer to switch sheets")
                         : s_editing ? QStringLiteral("Press Done first") : QString());

    m_mode->setIndex(windowMode ? 1 : 0, false);
    m_targetBox->setVisible(windowMode);
    m_targetNote->setText(!windowMode
        ? QStringLiteral("The trigger works in any app, and notes go to whichever window is focused, never to shhh.")
        : prefs.targetExe().isEmpty()
            ? QStringLiteral("Notes are only sent to this window, and only while it's focused.")
            : QStringLiteral("Notes go to %1 only while it's the focused window.").arg(prefs.targetExe()));

    if (m_transpose->value() != prefs.transpose()) m_transpose->setValue(prefs.transpose());
    if (m_octave->value() != prefs.octave()) m_octave->setValue(prefs.octave());
    m_pitchNote->setText(ap.droppedNotes()
        ? QStringLiteral("%1 key%2 fall outside the 61-key range and are skipped (Settings › Playback can keep them in range).")
              .arg(ap.droppedNotes()).arg(ap.droppedNotes() == 1 ? "" : "s")
        : ap.foldedNotes()
        ? QStringLiteral("%1 key%2 past the 61-key range move by octaves into it, so no note is skipped.")
              .arg(ap.foldedNotes()).arg(ap.foldedNotes() == 1 ? "" : "s")
        : QString());
    m_pitchNote->setVisible(!m_pitchNote->text().isEmpty());
    QStringList keyTips;
    auto tip = [&](Preferences::Action a, const QString& what) {
        if (!prefs.keys(a).isEmpty()) keyTips << QStringLiteral("%1 %2").arg(prefs.keyNames(a, QStringLiteral("/")), what);
    };
    tip(Preferences::Action::Restart, QStringLiteral("starts over"));
    if (ap.natural() && prefs.naturalMode().allowSkip) tip(Preferences::Action::Trigger, QStringLiteral("skips a note"));
    if (ap.mode() == Autoplayer::Mode::Manual)
        tip(Preferences::Action::Repeat, prefs.keyRepeater().enabled && prefs.keyRepeater().bracket ? QStringLiteral("repeats the last note while held")
                                                                                                     : QStringLiteral("strikes the last note again"));
    tip(Preferences::Action::Previous, prefs.previousPlays() && !ap.natural() ? QStringLiteral("plays the note before") : QStringLiteral("goes back one note"));
    tip(Preferences::Action::Pause, prefs.holdToPlay(ap.mode()) ? QStringLiteral("plays while held") : QStringLiteral("pauses"));
    m_restartNote->setText(keyTips.isEmpty() ? QStringLiteral("Bind keys in Settings to restart, go back or pause from your game.")
                                             : keyTips.join(QStringLiteral(" · ")) + QStringLiteral("."));

    const int cur = int(m_sheetIds.indexOf(ap.sheetId()));
    if ((cur >= 0 && !ap.hasDraft() && m_sheets->currentIndex() != cur) || (ap.hasDraft() && m_sheets->currentIndex() >= 0))
        refreshSheets();
}

void SessionBox::refreshHumanization() {
    const auto& studio = Humanize::Studio::instance();
    const Humanize::Settings& s = Humanize::SettingsStore::instance().now();
    m_humanizeRow->setDescription(HumanizeSheet::status());
    m_humanizeEvery->setDescription(HumanizeEvery::text());
    m_humanizeConfig->setVisible(!Humanize::ConfigStore::instance().all().isEmpty());
    const bool on[] = {s.pedal.on, s.velocity.on, s.random.on};
    for (int i = 0; i < 3; ++i) m_humanizeParts[i]->setCheckedSilently(on[i]);
    QStringList random;
    if (s.random.drift.on) random << QStringLiteral("drift");
    if (s.random.starts.on) random << QStringLiteral("starts");
    if (s.random.durations.on) random << QStringLiteral("durations");
    QString text = random.isEmpty() ? QStringLiteral("nothing is turned on for it") : Humanize::Settings::joined(random);
    text[0] = text[0].toUpper();
    m_humanizeRandom->setDescription(text);
    m_humanizeOffer->setVisible(studio.loaded() && studio.humanized() && studio.parts().contains(QLatin1String("pedal")) && Humanize::Studio::pedalSilent() == Humanize::Studio::Silent::SustainOff);
}

void SessionBox::refreshSheets() {
    m_sheetIds.clear();
    QStringList names;
    for (const auto& s : SheetStore::instance().all()) {
        m_sheetIds << s.id;
        names << s.name;
    }
    const auto& ap = Autoplayer::instance();
    const int cur = int(m_sheetIds.indexOf(ap.sheetId()));
    m_sheets->setPlaceholder(ap.hasDraft() ? QStringLiteral("Unsaved: %1").arg(ap.sheetName()) : QStringLiteral("Choose a sheet"));
    m_sheets->setOptions(names, cur >= 0 && !ap.hasDraft() ? names[cur] : QString());
}

void SessionBox::refreshProfiles() {
    const auto& prefs = Preferences::instance();
    m_profileIds.clear();
    QStringList names;
    for (const auto& p : prefs.profiles()) {
        m_profileIds << p.id;
        names << p.name;
    }
    const PlaybackProfile active = prefs.activeProfile();
    m_profile->setOptions(names, active.name);
    m_profileNote->setText(QStringLiteral("Keys held %1 ms, struck %2")
                               .arg(active.holdMs)
                               .arg(active.repeat == 1 ? QStringLiteral("once") : QStringLiteral("%1 times").arg(active.repeat)));
}

void SessionBox::refreshPresets() {
    if (!m_preset) return;
    m_presetIds.clear();
    QStringList names;
    for (const auto& p : PresetStore::instance().all()) { m_presetIds << p.id; names << p.name; }
    const QString match = PresetStore::instance().matching();
    const int cur = int(m_presetIds.indexOf(match));
    m_preset->setPlaceholder(names.isEmpty() ? QStringLiteral("No presets yet") : QStringLiteral("Custom settings"));
    m_preset->setOptions(names, cur >= 0 ? names[cur] : QString());
    m_preset->setToolTip(cur >= 0 ? PresetStore::instance().find(match)->summary()
                                  : QStringLiteral("The settings in use don't match a preset. Choose one to switch to it."));
}
