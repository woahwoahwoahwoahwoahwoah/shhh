#include "SessionBox.h"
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
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/MidiPanel.h"
#include "ui/components/MidiTracksPanel.h"
#include "ui/components/QueuePanel.h"
#include "ui/components/VelocityPanel.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/pages/ProfilePicker.h"
#include "ui/viewer/Floaters.h"

#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QPropertyAnimation>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <cmath>

namespace {
QString holdToPlayText() {
    const QList<quint32>& keys = Preferences::instance().keys(Preferences::Action::Pause);
    return keys.isEmpty() ? QStringLiteral("Hold a key to play") : QStringLiteral("Hold %1 to play").arg(Keys::name(keys.first()));
}

QString outputText() {
    return MidiDevices::instance().outputStatus() == MidiDevices::Status::Connected
               ? QStringLiteral("The notes go only to the MIDI output: no keys are pressed.")
               : QStringLiteral("No MIDI output is connected, so keys are pressed as usual.");
}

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
    : Card(floating ? QMargins(2, 2, 2, 2) : QMargins(18, 18, 18, 16), false, 0, parent), m_floating(floating) {
    auto* session = this;
    const auto& prefs = Preferences::instance();
    s_boxes << this;
    setObjectName(floating ? QStringLiteral("floatingSessionBox") : QStringLiteral("sessionBox"));
    if (!floating) {
        auto* head = new QHBoxLayout;
        head->setSpacing(6);
        head->addWidget(new SectionLabel("Session"), 1, Qt::AlignVCenter);
        auto* pop = new IconButton("window", "Open the Session box in its own floating window, over your game", 26, 14);
        pop->setObjectName("sessionFloat");
        connect(pop, &QAbstractButton::clicked, this, [] { FloaterManager::instance().open(QStringLiteral("session")); });
        head->addWidget(pop, 0, Qt::AlignVCenter);
        session->body()->addLayout(head);
        session->body()->addSpacing(6);
    }
    m_tabs = new TabBar({"Playing", "Sound", "MIDI", "Sheet", "Target"}, 0);
    m_tabs->setObjectName("sessionTabs");
    m_tabs->setFill(true);
    m_tabs->setToolTip("Playing: how keys are pressed, the playback profile and timing · Sound: speed, tempo and pitch · "
                              "MIDI: devices, MIDI playback, velocity, sustain and tracks · Sheet: the sheet, the queue and presets · "
                              "Target: where notes go");
    connect(m_tabs, &TabBar::changed, this, [this](int i) { showTab(i, true); });
    session->body()->addWidget(m_tabs);
    session->body()->addSpacing(14);
    m_pages = new QStackedWidget;
    m_pages->setObjectName("sessionPages");
    auto tabPage = [this](const char* name) {
        auto* w = new QWidget;
        w->setObjectName(QString::fromLatin1(name));
        auto* v = new QVBoxLayout(w);
        v->setContentsMargins(0, 0, 0, 2);
        v->setSpacing(12);
        m_pages->addWidget(new TabScroll(w));
        return v;
    };
    QVBoxLayout* playingBox = tabPage("sessionTabPlaying");
    QVBoxLayout* soundBox = tabPage("sessionTabSound");
    QVBoxLayout* midiBox = tabPage("sessionTabMidi");
    QVBoxLayout* sheetBox = tabPage("sessionTabSheet");
    QVBoxLayout* targetBox = tabPage("sessionTabTarget");
    session->body()->addWidget(m_pages, 1);
    auto group = [](QVBoxLayout* box, const char* name, const QString& title, const QString& icon, const QString& note = {}) {
        auto* g = new FieldGroup(title, icon);
        g->setObjectName(QString::fromLatin1(name));
        if (!note.isEmpty()) g->addNote(note);
        box->addWidget(g);
        return g;
    };

    FieldGroup* keysGroup = group(playingBox, "sessionKeysGroup", "Keys", "keyboard", "How keys are pressed in your game.");
    m_pressMode = new SegmentedControl({"Hold", "Instant"}, prefs.instantPress() ? 1 : 0);
    m_pressMode->setObjectName("pressMode");
    m_pressMode->setToolTip("Hold: each note's keys stay down for their length (playback profile, Note Configuration) · "
                            "Instant: every key is pressed and let go at once. The timing between notes doesn't change.");
    connect(m_pressMode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setInstantPress(i == 1);
        toast(i == 1 ? QStringLiteral("Keys are pressed and let go at once") : QStringLiteral("Keys are held for each note's length"), "keyboard");
    });
    keysGroup->addRow("Key presses", m_pressMode);
    m_holdLabel = makeLabel(holdToPlayText(), 12, QFont::Medium, "2");
    m_holdLabel->setObjectName("holdToRunLabel");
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
    m_holdRow = new QWidget;
    {
        auto* line = new QHBoxLayout(m_holdRow);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(10);
        line->addWidget(m_holdLabel, 1);
        line->addWidget(m_holdToRun);
    }
    keysGroup->body()->addWidget(m_holdRow);
    m_anyKeysRow = new QWidget;
    {
        auto* line = new QHBoxLayout(m_anyKeysRow);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(6);
        line->addWidget(makeLabel("Play with any keys", 12, QFont::Medium, "2"), 1);
        auto* anyMore = new IconButton("settings", "Which keys, and how chords are recognized — Settings › Playback", 26, 14);
        anyMore->setObjectName("anyKeysSettings");
        connect(anyMore, &QAbstractButton::clicked, [] {
            navigateTo("settings");
            emit Bus::instance().revealSetting("anyKeys");
        });
        line->addWidget(anyMore);
        m_anyKeys = new Toggle(prefs.anyKeys().enabled);
        m_anyKeys->setObjectName("autoplayerAnyKeys");
        m_anyKeys->setToolTip("Your own keys stand in for the trigger: keys pressed together play the next note or chord — "
                              "Q, I, P and S at once play [qet]. The keys don't reach the game while shhh listens.");
        connect(m_anyKeys, &QAbstractButton::toggled, this, [](bool on) {
            AnyKeyInput a = Preferences::instance().anyKeys();
            a.enabled = on;
            Preferences::instance().setAnyKeys(a);
            toast(on ? QStringLiteral("Any keys play the next note") : QStringLiteral("Only the trigger keys play notes"), "keyboard");
        });
        line->addSpacing(4);
        line->addWidget(m_anyKeys);
    }
    keysGroup->body()->addWidget(m_anyKeysRow);
    m_noDoubles = new Toggle(prefs.noDoubles());
    m_noDoubles->setObjectName("noDoubles");
    m_noDoubles->setAccessibleName("No Doubles");
    connect(m_noDoubles, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setNoDoubles(on);
        toast(on ? QStringLiteral("No Doubles: a key still down isn't struck again") : QStringLiteral("Keys still down are struck again"), "keyboard");
    });
    keysGroup->addRow("No Doubles", m_noDoubles,
                      "A key that's still down isn't struck again (nor its MIDI note): it stays down, as long as the longer of the "
                      "two. Held notes, restrikes and sustain go on as they are; a key that has come up plays again as usual.");

    FieldGroup* timingGroup = group(playingBox, "sessionTimingGroup", "Note Configuration", "clock");
    timingGroup->titleLabel()->setObjectName("autoplayerTimingLabel");
    m_timingMode = new SegmentedControl({"Configured", "Original"}, prefs.originalTiming() ? 1 : 0);
    m_timingMode->setObjectName("autoplayerTiming");
    m_timingMode->setToolTip("Configured: timed by Note Configuration of this playback mode · Original: the sheet's own timing, "
                             "without Note Configuration. Switches at once, even while playing.");
    connect(m_timingMode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setOriginalTiming(i == 1);
        toast(i == 1 ? QStringLiteral("Original timing — Note Configuration is off") : QStringLiteral("Configured timing"), "sparkle");
    });
    timingGroup->addRow("Timing", m_timingMode);
    {
        auto* line = new QHBoxLayout;
        line->setSpacing(10);
        m_humanizerNote = makeLabel("", 11, QFont::Normal, "3", true);
        line->addWidget(m_humanizerNote, 1);
        auto* editHum = new Button("Edit", "settings", Button::Ghost, true);
        editHum->setObjectName("noteConfigurationOpen");
        editHum->setToolTip("Shape the timing of this playback mode in Note Configuration (Natural: how your playing is followed)");
        connect(editHum, &QAbstractButton::clicked, [] {
            if (Autoplayer::instance().natural()) emit Bus::instance().openNaturalSettings();
            else navigateTo("humanizer");
        });
        line->addWidget(editHum, 0, Qt::AlignTop);
        timingGroup->body()->addLayout(line);
    }

    FieldGroup* profileGroup = group(playingBox, "sessionProfileGroup", "Playback profile", "activity");
    auto* manage = new Button("Choose…", {}, Button::Ghost, true);
    manage->setObjectName("profileChoose");
    manage->setToolTip("All your playback profiles, with what each does — choose one, or open one to edit");
    connect(manage, &QAbstractButton::clicked, this, [this] { ProfilePicker::choose(this); });
    profileGroup->addHeaderWidget(manage);
    m_profile = new Dropdown({}, {}, "activity");
    m_profile->setObjectName("profile");
    m_profile->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_profile, &Dropdown::aboutToOpen, this, &SessionBox::refreshProfiles);
    connect(m_profile, &Dropdown::changed, this, [this] {
        const int i = m_profile->currentIndex();
        if (i < 0 || i >= m_profileIds.size()) return;
        Preferences::instance().setActiveProfile(m_profileIds[i]);
        toast(QStringLiteral("Profile: %1").arg(Preferences::instance().activeProfile().name), "activity");
    });
    profileGroup->body()->addWidget(m_profile);
    m_profileNote = profileGroup->addNote();

    FieldGroup* speedGroup = group(soundBox, "sessionSpeedGroup", "Speed", "clock", "Scales the timing live; the sheet stays as it is.");
    {
        auto* speedRow = new QHBoxLayout;
        speedRow->setSpacing(6);
        auto* slower = new IconButton("minus", "Slower  (−5%)", 30, 15);
        m_speed = new QSpinBox;
        m_speed->setObjectName("speed");
        m_speed->setRange(Preferences::kSpeedMin, Preferences::kSpeedMax);
        m_speed->setSingleStep(5);
        m_speed->setValue(prefs.speedPercent());
        m_speed->setSuffix("%");
        m_speed->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_speed->setAlignment(Qt::AlignCenter);
        m_speed->setFixedWidth(72);
        m_speed->setKeyboardTracking(false);
        m_speed->setToolTip("Playback speed: 200% plays twice as fast. Applies at once, even while playing.");
        connect(m_speed, &QSpinBox::valueChanged, this, [](int v) { Preferences::instance().setSpeedPercent(v); });
        auto* faster = new IconButton("plus", "Faster  (+5%)", 30, 15);
        connect(slower, &QAbstractButton::clicked, this, [this] { m_speed->setValue(m_speed->value() - 5); });
        connect(faster, &QAbstractButton::clicked, this, [this] { m_speed->setValue(m_speed->value() + 5); });
        m_speedReset = new Button("Normal", "undo", Button::Ghost, true);
        m_speedReset->setObjectName("speedReset");
        m_speedReset->setToolTip("Back to 100%");
        connect(m_speedReset, &QAbstractButton::clicked, this, [this] { m_speed->setValue(100); });
        speedRow->addWidget(slower);
        speedRow->addWidget(m_speed);
        speedRow->addWidget(faster);
        speedRow->addWidget(m_speedReset);
        speedRow->addStretch();
        speedGroup->body()->addLayout(speedRow);
    }
    m_bpm = new QSpinBox;
    m_bpm->setObjectName("bpm");
    m_bpm->setRange(1, 2000);
    m_bpm->setSuffix(" BPM");
    m_bpm->setButtonSymbols(QAbstractSpinBox::NoButtons);
    m_bpm->setAlignment(Qt::AlignCenter);
    m_bpm->ensurePolished();
    m_bpm->setFixedWidth(std::max(108, m_bpm->sizeHint().width() + 12));
    m_bpm->setKeyboardTracking(false);
    m_bpm->setToolTip("Tempo of Automatic playback, in beats per minute — a beat being the sheet's most common gap between notes. "
                      "Changing it changes the speed; the sheet itself stays as it is.");
    connect(m_bpm, &QSpinBox::valueChanged, this, [](int v) { Autoplayer::instance().setBpm(v); });
    m_bpmLabel = makeLabel("Tempo", 12, QFont::Medium, "2");
    m_tempoRow = new QWidget;
    {
        auto* tempoRow = new QHBoxLayout(m_tempoRow);
        tempoRow->setContentsMargins(0, 0, 0, 0);
        tempoRow->setSpacing(12);
        tempoRow->addWidget(m_bpmLabel, 1);
        tempoRow->addWidget(m_bpm);
    }
    speedGroup->body()->addWidget(m_tempoRow);

    FieldGroup* pitchGroup = group(soundBox, "sessionPitchGroup", "Pitch", "transpose");
    {
        auto* pitch = new QWidget;
        auto* grid = new QGridLayout(pitch);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setHorizontalSpacing(12);
        grid->setVerticalSpacing(8);
        m_transpose = new RangeControl(Preferences::kTransposeMin, Preferences::kTransposeMax, prefs.transpose(), 12);
        m_transpose->setObjectName("transpose");
        m_transpose->setToolTip("Shift every note by semitones (−24 to +24)");
        connect(m_transpose, &RangeControl::valueChanged, this, [](int v) { Preferences::instance().setTranspose(v); });
        m_octave = new RangeControl(Preferences::kOctaveMin, Preferences::kOctaveMax, prefs.octave(), 1);
        m_octave->setObjectName("octave");
        m_octave->setToolTip("Shift every note by whole octaves (−4 to +4)");
        connect(m_octave, &RangeControl::valueChanged, this, [](int v) { Preferences::instance().setOctave(v); });
        grid->addWidget(makeLabel("Transpose", 12, QFont::Medium, "2"), 0, 0);
        grid->addWidget(m_transpose, 0, 1);
        grid->addWidget(makeLabel("Octave", 12, QFont::Medium, "2"), 1, 0);
        grid->addWidget(m_octave, 1, 1);
        grid->setColumnStretch(1, 1);
        pitchGroup->body()->addWidget(pitch);
    }
    m_smartTranspose = new Toggle(prefs.smartTranspose());
    m_smartTranspose->setObjectName("smartTranspose");
    m_smartTranspose->setAccessibleName("Smart Transpose");
    connect(m_smartTranspose, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setSmartTranspose(on);
        toast(on ? QStringLiteral("Smart Transpose: notes past the keyboard play in range") : QStringLiteral("Smart Transpose off: notes keep their written octave"),
              "transpose");
    });
    pitchGroup->addRow("Smart Transpose", m_smartTranspose,
                       "Notes past the keyboard move by whole octaves into range, as you see and as they play — keys and MIDI alike — "
                       "and their octave marks go. With 88 Keys and a MIDI output, the range is a piano's 88 keys. The sheet itself "
                       "doesn't change: turn it off and every note is back as written.");
    m_pitchNote = pitchGroup->addNote();

    FieldGroup* devicesGroup = group(midiBox, "sessionMidiDevicesGroup", "MIDI Devices", "piano");
    devicesGroup->body()->addWidget(new MidiPanel("session"));

    FieldGroup* midiPlayGroup = group(midiBox, "sessionMidiPlaybackGroup", "MIDI Playback", "play");
    m_midiModeNote = midiPlayGroup->addNote();
    m_midiModeNote->setObjectName("sessionMidiModeNote");
    m_keepMidi = new Toggle(prefs.keepMidiPlaying());
    m_keepMidi->setObjectName("keepMidiPlaying");
    m_keepMidi->setAccessibleName("Keep MIDI Playing");
    connect(m_keepMidi, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setKeepMidiPlaying(on);
        toast(on ? QStringLiteral("MIDI keeps playing whatever window is in front") : QStringLiteral("MIDI playing follows the target window again"), "sound");
    });
    midiPlayGroup->addRow("Keep MIDI Playing", m_keepMidi,
                          "With a MIDI output connected, playback goes on whatever window is in front — shhh, the game or "
                          "anything else. Off: it follows the target window, like keys do.");
    m_fullKeyboard = new Toggle(prefs.fullKeyboard());
    m_fullKeyboard->setObjectName("fullKeyboard");
    m_fullKeyboard->setAccessibleName("88 Keys");
    connect(m_fullKeyboard, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setFullKeyboard(on);
        toast(on ? QStringLiteral("88 Keys: MIDI sheets play at their own pitch on the MIDI output") : QStringLiteral("The MIDI output plays the game's 61 keys"), "piano");
    });
    midiPlayGroup->addRow("88 Keys", m_fullKeyboard,
                          "On the MIDI output, a sheet imported from a MIDI file plays every note at its own pitch, across a piano's 88 keys "
                          "(A0–C8); instead of where it was moved to fit the game's 61. The keys pressed in the game stay the same. "
                          "A sheet can have 88 Keys of its own too, in Sheets › Details.");
    midiPlayGroup->addDivider();
    midiPlayGroup->body()->addWidget(makeLabel("Velocity", 12, QFont::Medium, "2"));
    midiPlayGroup->body()->addWidget(new VelocityPanel(VelocityPanel::Part::Basic));

    FieldGroup* sustainGroup = group(midiBox, "sessionMidiSustainGroup", "MIDI Sustain", "waveform",
                                     "Notes ring on after their keys come up, like a held pedal.");
    m_sustain = new Toggle(prefs.simulateSustain());
    m_sustain->setObjectName("simulateSustain");
    m_sustain->setAccessibleName("Simulate Sustain");
    connect(m_sustain, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setSimulateSustain(on);
        toast(on ? QStringLiteral("Simulate Sustain: MIDI notes ring on after their keys come up") : QStringLiteral("MIDI notes stop with their keys"), "sound");
    });
    sustainGroup->addRow("Simulate Sustain", m_sustain,
                         "On the MIDI output, a note whose key comes up sounds on for the cutoff — no pedal or key needed. Nothing is "
                         "left sounding when playing stops or the output goes.");
    m_sustainCutoff = new NumberField(Preferences::kSustainMinMs / 100, Preferences::kSustainMaxMs / 100, prefs.sustainCutoffMs() / 100, " s");
    m_sustainCutoff->setDecimals(1);
    m_sustainCutoff->setObjectName("sustainCutoff");
    connect(m_sustainCutoff, &NumberField::valueChanged, this, [](int tenths) { Preferences::instance().setSustainCutoffMs(tenths * 100); });
    sustainGroup->addRow("Cutoff", m_sustainCutoff, "How long a note sounds on after its key comes up");

    FieldGroup* tracksGroup = group(midiBox, "sessionMidiTracksGroup", "MIDI Tracks", "bars");
    tracksGroup->body()->addWidget(new MidiTracksPanel);

    FieldGroup* sheetGroup = group(sheetBox, "sessionSheetGroup", "Sheet", "sheets");
    {
        auto* sheetRow = new QHBoxLayout;
        sheetRow->setSpacing(6);
        m_sheets = new Dropdown({}, {}, "sheets");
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
        sheetGroup->body()->addLayout(sheetRow);
    }

    FieldGroup* queueGroup = group(sheetBox, "sessionQueueGroup", {}, {});
    queueGroup->body()->addWidget(new QueuePanel);

    FieldGroup* presetGroup = group(sheetBox, "sessionPresetGroup", "Presets", "layers", "Your playback settings, saved together to bring back at once.");
    {
        auto* managePresets = new Button("Manage", {}, Button::Ghost, true);
        managePresets->setToolTip("Rename, update and delete presets in Settings");
        connect(managePresets, &QAbstractButton::clicked, [] {
            navigateTo("settings");
            emit Bus::instance().revealSetting("presets");
        });
        presetGroup->addHeaderWidget(managePresets);
        auto* presetRow = new QHBoxLayout;
        presetRow->setSpacing(6);
        m_preset = new Dropdown({}, {}, "layers");
        m_preset->setObjectName("preset");
        m_preset->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(m_preset, &Dropdown::aboutToOpen, this, &SessionBox::refreshPresets);
        connect(m_preset, &Dropdown::changed, this, [this] {
            const int i = m_preset->currentIndex();
            if (i < 0 || i >= m_presetIds.size()) return;
            const QString name = m_preset->current();
            const QStringList missing = PresetStore::instance().apply(m_presetIds[i]);
            if (missing.isEmpty()) toast(QStringLiteral("Preset: %1").arg(name), "layers");
            else notifyInfo(QStringLiteral("Preset %1 applied, except %2 (deleted) — the current one was kept").arg(name, missing.join(", ")));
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
        presetGroup->body()->addLayout(presetRow);
    }

    FieldGroup* sendGroup = group(targetBox, "sessionSendGroup", "Send notes to", "target");
    m_mode = new SegmentedControl({"System-wide", "Target window"},
                                  prefs.targetMode() == Preferences::TargetMode::Window ? 1 : 0);
    connect(m_mode, &SegmentedControl::changed, this, [](int i) {
        Preferences::instance().setTargetMode(i == 1 ? Preferences::TargetMode::Window : Preferences::TargetMode::SystemWide);
        toast(i == 1 ? "Notes go only to the target window" : "Notes go to whichever window is focused", "target");
    });
    sendGroup->body()->addWidget(m_mode, 0, Qt::AlignLeft);
    m_targetBox = new QWidget;
    {
        auto* tbox = new QVBoxLayout(m_targetBox);
        tbox->setContentsMargins(0, 0, 0, 0);
        tbox->setSpacing(10);
        m_target = new Dropdown({}, {}, "target");
        m_target->setPlaceholder("Choose the piano game window");
        m_target->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(m_target, &Dropdown::aboutToOpen, this, &SessionBox::refreshTargets);
        connect(m_target, &Dropdown::changed, this, [this] {
            const int i = m_target->currentIndex();
            if (i < 0) return;
            Preferences::instance().setTarget(m_targetExes[i], m_targetTitles[i]);
            toast(QStringLiteral("Notes will go to %1").arg(m_targetExes[i]), "target");
        });
        tbox->addWidget(m_target);
        auto* bgRow = new QHBoxLayout;
        bgRow->setSpacing(10);
        m_background = new Toggle(prefs.backgroundTarget());
        m_background->setObjectName("backgroundTarget");
        m_background->setToolTip("Automatic playback keeps sending notes to this window while another one is in front.\n"
                                 "They go as window messages, without bringing it forward. Many games read the keyboard\n"
                                 "directly and ignore these — shhh can't tell, so if nothing plays, turn this off.");
        connect(m_background, &QAbstractButton::toggled, this, [](bool on) {
            Preferences::instance().setBackgroundTarget(on);
            toast(on ? "Automatic playback keeps going when the window isn't in front (if the app accepts background keys)"
                     : "Playback pauses when the window isn't in front", "target");
        });
        bgRow->addWidget(makeLabel("Keep playing when it isn't in front", 12, QFont::Medium, "2"), 1);
        bgRow->addWidget(m_background);
        tbox->addLayout(bgRow);
    }
    sendGroup->body()->addWidget(m_targetBox);
    m_targetNote = sendGroup->addNote();

    FieldGroup* resumeGroup = group(targetBox, "sessionResumeGroup", "Auto Resume", "play",
                                    "Automatic: playback paused because you left the game's window plays on once you're back. "
                                    "A pause or stop of your own is never undone.");
    m_autoResume = new Toggle(prefs.autoResume());
    m_autoResume->setObjectName("autoResume");
    connect(m_autoResume, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setAutoResume(on);
        toast(on ? "Playback paused by leaving the game plays on when you're back"
                 : "Playback paused by leaving the game waits for Resume", "play");
    });
    resumeGroup->addRow("Auto Resume", m_autoResume);

    for (QVBoxLayout* box : {playingBox, soundBox, midiBox, sheetBox, targetBox}) box->addStretch(1);
    session->body()->addSpacing(12);
    session->body()->addWidget(new Divider);
    session->body()->addSpacing(12);
    m_restartNote = makeLabel("", 12, QFont::Normal, "3", true);
    m_restartNote->setObjectName("sessionKeyNote");
    session->body()->addWidget(m_restartNote);
    if (!floating) setFixedHeight(kHeight);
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
    refreshSheets();
    refreshTargets();
    refreshProfiles();
    refreshPresets();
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

void SessionBox::paintEvent(QPaintEvent* e) {
    if (!m_floating) Card::paintEvent(e);
}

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
    m_holdLabel->setText(holdToPlayText());
    m_holdToRun->setAccessibleName(holdToPlayText());
    m_holdToRun->setCheckedSilently(prefs.holdToPlay(ap.mode()));
    m_noDoubles->setCheckedSilently(prefs.noDoubles());
    m_sustain->setCheckedSilently(prefs.simulateSustain());
    m_sustainCutoff->setValue(prefs.sustainCutoffMs() / 100, false);
    m_fullKeyboard->setCheckedSilently(prefs.fullKeyboard());
    m_keepMidi->setCheckedSilently(prefs.keepMidiPlaying());
    m_smartTranspose->setCheckedSilently(prefs.smartTranspose());
    m_midiModeNote->setText(outputText());
    m_holdToRun->setToolTip(pauseName.isEmpty()
        ? QStringLiteral("Play while the pause key is held — bind one in Settings › Keyboard Shortcuts first")
        : ap.automatic()
            ? QStringLiteral("On: Automatic plays only while %1 is held — letting go stops the notes at once, holding it again carries on").arg(pauseName)
            : QStringLiteral("On: hold %1 and the notes play on in their own time, stopping the moment you let go; %2 still plays one note "
                             "at a time").arg(pauseName, keys));
    m_holdLabel->setToolTip(m_holdToRun->toolTip());
    m_pressMode->setIndex(prefs.instantPress() ? 1 : 0, false);
    if (m_speed->value() != prefs.speedPercent()) { const QSignalBlocker b(m_speed); m_speed->setValue(prefs.speedPercent()); }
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
    m_anyKeys->setCheckedSilently(prefs.anyKeys().enabled);
    m_anyKeysRow->setVisible(ap.mode() == Autoplayer::Mode::Manual);
    m_humanizerNote->setText(ap.natural()
        ? QStringLiteral("Natural: you play, shhh follows. Wrong notes, skipping and Note Assist (%1) are set in Note Configuration › Natural.")
              .arg(prefs.naturalMode().assist.enabled ? QStringLiteral("on") : QStringLiteral("off"))
        : prefs.originalTiming()
        ? QStringLiteral("Original timing: the sheet as written, no Note Configuration (the playback profile still sets key hold).")
        : QStringLiteral("%1 Configuration: %2").arg(ap.automatic() ? "Automatic" : "Manual",
              ap.automatic() ? HumanizerStore::instance().automatic().name : HumanizerStore::instance().manual().name));
    m_sheets->setEnabled(!ap.inSession() && !s_editing);
    m_sheets->setToolTip(ap.inSession() ? QStringLiteral("Stop the autoplayer to switch sheets")
                         : s_editing ? QStringLiteral("Press Done first") : QString());

    m_mode->setIndex(windowMode ? 1 : 0, false);
    m_targetBox->setVisible(windowMode);
    m_targetNote->setText(!windowMode
        ? QStringLiteral("System-wide: the trigger works in any app, and notes go to whichever window is focused (never to shhh).")
        : prefs.targetExe().isEmpty()
            ? QStringLiteral("Notes are only sent to this window, and only while it's focused.")
        : prefs.backgroundTarget()
            ? QStringLiteral("Automatic: notes keep going to %1 when it isn't in front, as window messages — some games ignore "
                             "those. Manual and Natural play only while it's focused.").arg(prefs.targetExe())
            : QStringLiteral("Notes go to %1 only while it's the focused window.").arg(prefs.targetExe()));
    if (m_background && m_background->isChecked() != prefs.backgroundTarget()) m_background->setCheckedSilently(prefs.backgroundTarget());

    if (m_transpose->value() != prefs.transpose()) m_transpose->setValue(prefs.transpose());
    if (m_octave->value() != prefs.octave()) m_octave->setValue(prefs.octave());
    m_pitchNote->setText(ap.droppedNotes()
        ? QStringLiteral("%1 key%2 fall outside the 61-key range and are skipped (Settings › Playback can keep them in range).")
              .arg(ap.droppedNotes()).arg(ap.droppedNotes() == 1 ? "" : "s")
        : ap.foldedNotes()
        ? QStringLiteral("%1 key%2 past the 61-key range move by octaves into it, so no note is skipped.")
              .arg(ap.foldedNotes()).arg(ap.foldedNotes() == 1 ? "" : "s")
        : QStringLiteral("Both apply from the next note played."));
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
    m_profileNote->setText(QStringLiteral("Keys held %1 ms · struck %2. Timing between and inside notes is Note Configuration's.")
                               .arg(active.holdMs)
                               .arg(active.repeat == 1 ? QStringLiteral("once") : QStringLiteral("%1 times").arg(active.repeat)));
}

void SessionBox::refreshTargets() {
    const auto& prefs = Preferences::instance();
    m_targetExes.clear();
    m_targetTitles.clear();
    QStringList labels;
    QString current;
    for (const WindowInfo& w : Windows::list()) {
        if (m_targetExes.contains(w.exe, Qt::CaseInsensitive)) continue;
        const QString label = QStringLiteral("%1 — %2").arg(w.title.left(40), w.exe);
        m_targetExes << w.exe;
        m_targetTitles << w.title;
        labels << label;
        if (w.exe.compare(prefs.targetExe(), Qt::CaseInsensitive) == 0) current = label;
    }
    if (current.isEmpty() && !prefs.targetExe().isEmpty()) {
        current = QStringLiteral("%1 — %2 (not running)").arg(prefs.targetTitle().left(40), prefs.targetExe());
        m_targetExes.prepend(prefs.targetExe());
        m_targetTitles.prepend(prefs.targetTitle());
        labels.prepend(current);
    }
    m_target->setOptions(labels, current);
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
