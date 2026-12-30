#include "CompactView.h"
#include "CompactHumanize.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Input.h"
#include "core/MidiDevices.h"
#include "core/Preferences.h"
#include "core/Velocity.h"
#include "core/SheetStore.h"
#include "core/humanize/Studio.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/FocusKeeper.h"
#include "ui/components/HumanizeSheet.h"
#include "ui/components/MidiPanel.h"
#include "ui/components/MidiTracksPanel.h"
#include "ui/components/VelocityPanel.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/viewer/ActivityTimeline.h"
#include "ui/viewer/FloatingViewer.h"
#include "ui/viewer/Floaters.h"
#include "core/Paths.h"
#include "ui/Glass.h"
#include <QCloseEvent>
#include <QEvent>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScreen>
#include <QSpinBox>
#include <QSignalBlocker>
#include <QSettings>
#include <QStackedWidget>
#include <functional>
#include <QVBoxLayout>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
class OnShow : public QObject {
public:
    OnShow(QWidget* w, std::function<void()> fn) : QObject(w), m_fn(std::move(fn)) { w->installEventFilter(this); }
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::Show) m_fn();
        return false;
    }
private:
    std::function<void()> m_fn;
};

QString stateText() {
    const auto& ap = Autoplayer::instance();
    if (ap.scheduled()) return QStringLiteral("Starts in %1:%2").arg(ap.scheduledIn() / 60).arg(ap.scheduledIn() % 60, 2, 10, QLatin1Char('0'));
    if (ap.armed()) return QStringLiteral("Press %1 to begin").arg(Preferences::instance().keyNames(Preferences::Action::Pause));
    if (ap.countdown() > 0) return QStringLiteral("Starting in %1").arg(ap.countdown());
    if (ap.active()) return ap.automatic() ? QStringLiteral("Playing") : ap.natural() ? QStringLiteral("Following you") : QStringLiteral("Listening");
    if (ap.paused()) return QStringLiteral("Paused");
    return {};
}

void fadeIn(QWidget* page) {
    if (!page->isVisible() || !Theme::motion()) return;
    auto* fx = new QGraphicsOpacityEffect(page);
    fx->setOpacity(0.0);
    page->setGraphicsEffect(fx);
    auto* fade = new QPropertyAnimation(fx, "opacity", fx);
    fade->setDuration(150);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->setEasingCurve(QEasingCurve::OutCubic);
    QObject::connect(fade, &QPropertyAnimation::finished, page, [page] { page->setGraphicsEffect(nullptr); });
    fade->start();
}

class HeightGrip : public QWidget {
public:
    HeightGrip(CompactWindow* window) : QWidget(window), m_window(window) {
        setObjectName("compactGrip");
        setCursor(Qt::SizeVerCursor);
        setToolTip("Drag to change the height, double-click for the usual one");
        setAccessibleName("Height of the compact window");
    }
protected:
    void enterEvent(QEnterEvent*) override { m_hot = true; update(); }
    void leaveEvent(QEvent*) override { m_hot = false; update(); }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        m_from = e->globalPosition().y();
        m_height = m_window->contentHeight();
        m_held = true;
        update();
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (m_held) m_window->setContentHeight(m_height + qRound(e->globalPosition().y() - m_from), false);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (!m_held || e->button() != Qt::LeftButton) return;
        m_held = false;
        m_window->setContentHeight(m_window->contentHeight());
        update();
    }
    void mouseDoubleClickEvent(QMouseEvent*) override {
        m_held = false;
        m_window->setContentHeight(CompactWindow::kContent);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(t.text, m_held ? 0.7 : m_hot ? 0.5 : 0.2));
        p.drawRoundedRect(QRectF(width() / 2.0 - 17, height() - 6, 34, 3), 1.5, 1.5);
    }
private:
    CompactWindow* m_window;
    double m_from = 0;
    int m_height = 0;
    bool m_hot = false, m_held = false;
};

QRect screenArea(const QPoint& at) {
    QScreen* s = QGuiApplication::screenAt(at);
    if (!s) s = QGuiApplication::primaryScreen();
    return s ? s->availableGeometry() : QRect(0, 0, 1280, 720);
}
}

QVBoxLayout* CompactPage::scrolled(const QString& name) {
    auto* whole = new QVBoxLayout(this);
    whole->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new SteadyScroll;
    scroll->setObjectName(name);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* column = new QWidget;
    scroll->setWidget(column);
    scroll->viewport()->setAutoFillBackground(false);
    column->setAutoFillBackground(false);
    whole->addWidget(scroll);
    new OverlayScrollBar(scroll);
    auto* inside = new QVBoxLayout(column);
    inside->setContentsMargins(14, 12, 14, 14);
    inside->setSpacing(0);
    return inside;
}

CompactView::CompactView(QWidget* parent) : CompactPage(QStringLiteral("player"), QStringLiteral("Play"), parent) {
    setObjectName("compactView");
    auto* outer = scrolled(QStringLiteral("compactPlayScroll"));

    auto* top = new QHBoxLayout;
    top->setSpacing(6);
    auto open = [&](const QString& text, const QString& icon, const char* object, const QString& tip, std::function<void()> fn) {
        auto* b = new Button(text, icon, Button::Secondary, true);
        b->setObjectName(QString::fromLatin1(object));
        b->setToolTip(tip);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QAbstractButton::clicked, this, std::move(fn));
        top->addWidget(b, b->sizeHint().width());
    };
    open("Import MIDI", "midi", "compactImportMidi", "Turn a .mid or .midi file into a sheet, save it to your library and load it here",
         [this] { Library::importMidiFile({}, this); });
    open("Viewer", "eye", "compactViewer", "Open a Visual Viewer floater over your game", [] { FloaterManager::instance().open(VisualViewers::kKind); });
    open("Session", "window", "compactSession", "Open the Session box in its own floater, for every playing setting",
         [] { FloaterManager::instance().open(QStringLiteral("session")); });
    outer->addLayout(top);
    outer->addSpacing(8);

    m_sheets = new Dropdown({}, {}, "sheets");
    m_sheets->setObjectName("compactSheet");
    m_sheets->setAccessibleName("Sheet");
    m_sheets->setPlaceholder("Choose a sheet");
    m_sheets->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_sheets, &Dropdown::aboutToOpen, this, &CompactView::refreshSheets);
    connect(m_sheets, &Dropdown::changed, this, [this] {
        const int i = m_sheets->currentIndex();
        if (i < 0 || i >= m_sheetIds.size()) return;
        Library::loadIntoAutoplayer(m_sheetIds[i], this, false);
        refreshSheets();
    });
    outer->addWidget(m_sheets);
    outer->addSpacing(10);
    outer->addWidget(buildPlayer());
    outer->addSpacing(10);

    m_mode = new SegmentedControl({"Automatic", "Manual", "Natural"}, Preferences::modeIndex(Autoplayer::instance().mode()));
    m_mode->setObjectName("compactMode");
    m_mode->setAccessibleName("Play mode");
    m_mode->setStretch(true);
    m_mode->setOptionTips({"shhh plays the sheet in its own time", "Each key you press plays the next note",
                           "You play the notes and shhh follows along"});
    connect(m_mode, &SegmentedControl::changed, this, [](int i) { Autoplayer::instance().setMode(Preferences::modeAt(i)); });
    outer->addWidget(m_mode);
    outer->addSpacing(8);

    auto* speedRow = new QHBoxLayout;
    speedRow->setContentsMargins(2, 0, 2, 0);
    speedRow->setSpacing(10);
    speedRow->addWidget(makeLabel("Speed", 13, QFont::Medium, "1"));
    m_speed = new SliderField(Preferences::kSpeedMin, Preferences::kSpeedMax, Preferences::instance().speedPercent(), 100, "%", 25);
    m_speed->setObjectName("compactSpeed");
    m_speed->setPlainValue();
    m_speed->slider()->setAccessibleName("Speed");
    m_speed->slider()->setSnap(5);
    m_speed->setTip("Playback speed: 200% plays twice as fast. Applies at once, even while playing. Double-click: back to 100%.");
    connect(m_speed, &SliderField::valueChanged, this, [](int v) { Preferences::instance().setSpeedPercent(v); });
    speedRow->addWidget(m_speed, 1);
    outer->addLayout(speedRow);
    outer->addSpacing(10);
    outer->addWidget(buildPlayback());
    outer->addSpacing(10);
    outer->addWidget(buildHumanize());
    outer->addSpacing(10);
    outer->addWidget(buildMidi());
    outer->addStretch(1);

    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, &CompactView::refresh);
    connect(&ap, &Autoplayer::progressChanged, this, &CompactView::refresh);
    connect(&ap, &Autoplayer::sheetChanged, this, [this] { refreshSheets(); refresh(); });
    connect(&ap, &Autoplayer::modeChanged, this, &CompactView::refresh);
    connect(&Preferences::instance(), &Preferences::changed, this, &CompactView::refresh);
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { refreshSheets(); refreshMore(); });
    connect(&ap, &Autoplayer::sheetChanged, this, &CompactView::refreshMore);
    connect(&Preferences::instance(), &Preferences::changed, this, &CompactView::refreshMore);
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, &CompactView::refreshMore);
    connect(&Humanize::Studio::instance(), &Humanize::Studio::changed, this, &CompactView::refreshHumanize);
    new OnShow(this, [this] { refreshSheets(); refreshMore(); refreshHumanize(); });
    refreshSheets();
    refresh();
    refreshMore();
}

QWidget* CompactView::buildPlayer() {
    auto* card = new Card(QMargins(16, 12, 16, 10), false, 0);
    card->setObjectName("compactPlayer");
    auto* c = card->body();
    auto* title = new ElidedLabel;
    title->setObjectName("compactTitle");
    title->setElideMode(Qt::ElideRight);
    title->setFont(uiFont(18, QFont::DemiBold, true, -0.2));
    title->setProperty("tone", "1");
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_title = title;
    c->addWidget(m_title);
    c->addSpacing(2);
    m_detail = makeLabel({}, 12, QFont::Normal, "3");
    m_detail->setObjectName("compactDetail");
    m_detail->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    c->addWidget(m_detail);
    c->addSpacing(6);
    QWidget* strip = VisualViewers::noteStrip(true, true);
    strip->setObjectName("compactNotes");
    strip->setFixedHeight(46);
    c->addWidget(strip);
    c->addSpacing(4);
    auto* timeline = new ActivityTimeline(true);
    timeline->setObjectName("compactTimeline");
    timeline->setFocusPolicy(Qt::NoFocus);
    c->addWidget(timeline);
    c->addSpacing(8);

    auto* transport = new QHBoxLayout;
    transport->setSpacing(6);
    auto icon = [&](const QString& name, const QString& tip, const char* object, std::function<void()> fn) {
        auto* b = new IconButton(name, tip, 34, 18);
        b->setObjectName(QString::fromLatin1(object));
        connect(b, &QAbstractButton::clicked, this, std::move(fn));
        return b;
    };
    auto* restart = icon("refresh", "Back to the start", "compactRestart", [] { Autoplayer::instance().restart(); });
    m_back = icon("skip-back", "Previous note", "compactBack", [] { Autoplayer::instance().stepBack(); });
    m_play = new Button("Start", "play", Button::Primary);
    m_play->setObjectName("compactPlay");
    {
        int widest = 0;
        for (const char* text : {"Start", "Pause", "Resume"}) {
            m_play->setText(QString::fromLatin1(text));
            widest = std::max(widest, m_play->sizeHint().width());
        }
        m_play->setFixedWidth(widest);
    }
    connect(m_play, &QAbstractButton::clicked, this, [this] {
        auto& a = Autoplayer::instance();
        if (a.active()) {
            a.pause();
            return;
        }
        const auto& p = Preferences::instance();
        Windows::handBack(quintptr(window()->winId()),
                          p.targetMode() == Preferences::TargetMode::SystemWide ? QString() : p.targetExe());
        QString err;
        if (!(a.paused() ? a.resume(&err) : a.start(&err)) && !err.isEmpty()) notifyError(err);
    });
    m_next = icon("skip-forward", "Next note", "compactNext", [] {
        auto& a = Autoplayer::instance();
        QString err;
        if (a.natural() && a.active()) {
            if (!a.skip(&err) && !err.isEmpty()) notifyError(err);
            return;
        }
        if (a.total()) a.seek(std::min(a.position() + 1, a.total() - 1));
    });
    m_stop = icon("stop", "Stop", "compactStop", [] { Autoplayer::instance().stop(); });
    transport->addStretch(1);
    transport->addWidget(restart);
    transport->addWidget(m_back);
    transport->addSpacing(4);
    transport->addWidget(m_play);
    transport->addSpacing(4);
    transport->addWidget(m_next);
    transport->addWidget(m_stop);
    transport->addStretch(1);
    c->addLayout(transport);
    return card;
}

QWidget* CompactView::buildPlayback() {
    const auto& prefs = Preferences::instance();
    auto* box = new RowBox("Playback");
    box->setObjectName("compactPlayback");
    auto toggle = [this](const char* object, bool on, std::function<void(bool)> set) {
        auto* t = new Toggle(on);
        t->setObjectName(QString::fromLatin1(object));
        connect(t, &QAbstractButton::toggled, this, std::move(set));
        return t;
    };
    auto shift = [this](const char* object, int min, int max, int now, std::function<void(int)> set) {
        auto* f = new NumberField(min, max, now, {});
        f->setObjectName(QString::fromLatin1(object));
        f->setSigned(true);
        f->setFixedWidth(100);
        connect(f, &NumberField::valueChanged, this, std::move(set));
        return f;
    };
    m_sustain = toggle("compactSustain", prefs.simulateSustain(), [](bool on) { Preferences::instance().setSimulateSustain(on); });
    box->add("Sustain", "Notes ring on, like a held piano pedal", m_sustain,
             "Uses your game's pedal key, or the MIDI output when one is connected. Set the pedal key in the Session floater, under Sound.");
    m_sustainMore = new QWidget;
    m_sustainMore->setObjectName("compactSustainMore");
    auto* more = new QVBoxLayout(m_sustainMore);
    more->setContentsMargins(0, 0, 0, 12);
    more->setSpacing(6);
    m_sustainMode = new SegmentedControl(Preferences::sustainModeNames(), int(prefs.sustainMode()));
    m_sustainMode->setObjectName("compactSustainMode");
    m_sustainMode->setAccessibleName("Sustain mode");
    m_sustainMode->setStretch(true);
    connect(m_sustainMode, &SegmentedControl::changed, this, [](int i) { Preferences::instance().setSustainMode(Preferences::SustainMode(i)); });
    more->addWidget(m_sustainMode);
    m_sustainText = makeLabel({}, 11, QFont::Normal, "3", true);
    m_sustainText->setObjectName("compactSustainText");
    more->addWidget(m_sustainText);
    box->body()->addWidget(m_sustainMore);

    m_noDoubles = toggle("compactNoDoubles", prefs.noDoubles(), [](bool on) { Preferences::instance().setNoDoubles(on); });
    box->add("No Doubles", "A key that's still down isn't struck again", m_noDoubles,
             "The key stays down for the longer of the two notes. A key that has come up plays again as usual.");
    m_fullKeyboard = toggle("compactFullKeyboard", prefs.fullKeyboard(), [](bool on) { Preferences::instance().setFullKeyboard(on); });
    box->add("88 Keys", "MIDI sheets use a full piano on the MIDI output", m_fullKeyboard,
             "A sheet imported from a MIDI file plays every note at its own pitch on the MIDI output, across a piano's 88 keys. "
             "The keys pressed in the game stay the same.");
    m_transpose = shift("compactTranspose", Preferences::kTransposeMin, Preferences::kTransposeMax, prefs.transpose(),
                        [](int v) { Preferences::instance().setTranspose(v); });
    box->add("Transpose", "Moves notes by semitones", m_transpose);
    m_octave = shift("compactOctave", Preferences::kOctaveMin, Preferences::kOctaveMax, prefs.octave(),
                     [](int v) { Preferences::instance().setOctave(v); });
    box->add("Octave", "Moves notes by whole octaves", m_octave);
    m_smartTranspose = toggle("compactSmartTranspose", prefs.smartTranspose(), [](bool on) { Preferences::instance().setSmartTranspose(on); });
    box->add("Smart Transpose", "Brings notes past the keyboard back into range", m_smartTranspose,
             "They move by whole octaves, as you see them and as they play. The sheet itself doesn't change: turn it off and every "
             "note is back as written.");
    return box;
}

QWidget* CompactView::buildHumanize() {
    auto* box = new RowBox("Smart Humanization");
    box->setObjectName("compactHumanizeBox");
    m_humanizeRow = box->add("This sheet", HumanizeSheet::status(), new HumanizeSheet(QStringLiteral("compact")), "Makes the loaded sheet sound as if a person played it. Its original is kept");
    m_humanizeEvery = box->add(HumanizeEvery::title(), HumanizeEvery::text(), new HumanizeEvery("compactHumanizeEvery"), HumanizeEvery::tip());
    ::Panel* settings = section("humanize", "Settings", "Pedal, velocity and timing", new CompactHumanize);
    m_humanizeNow = settings->findChild<QLabel*>("compactNow-humanize");
    box->body()->addWidget(settings);
    return box;
}

void CompactView::refreshHumanize() {
    if (!isVisible()) return;
    m_humanizeRow->setDescription(HumanizeSheet::status());
    m_humanizeEvery->setDescription(HumanizeEvery::text());
    static_cast<ElidedLabel*>(m_humanizeNow)->setFullText(CompactHumanize::brief());
}

QWidget* CompactView::buildMidi() {
    auto* box = new RowBox("MIDI");
    box->setObjectName("compactMidi");
    m_tracks = section("tracks", "Tracks", "Which parts of a MIDI sheet play", new MidiTracksPanel);
    auto* hardness = new VelocityPanel(VelocityPanel::Part::Basic);
    for (auto* field : hardness->findChildren<SliderField*>()) {
        field->spin()->setStyleSheet(QStringLiteral("QSpinBox { border: none; background: transparent; padding: 0; min-height: 0; }"));
        field->spin()->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    ::Panel* velocity = section("velocity", "Velocity", "How hard notes are played", hardness);
    ::Panel* midi = section("midi", "Devices", "Your MIDI keyboard and output", new MidiPanel("compact"));
    m_tracksNow = m_tracks->findChild<QLabel*>("compactNow-tracks");
    m_velocityNow = velocity->findChild<QLabel*>("compactNow-velocity");
    m_midiNow = midi->findChild<QLabel*>("compactNow-midi");
    for (::Panel* p : {m_tracks, velocity, midi}) box->body()->addWidget(p);
    return box;
}

::Panel* CompactView::section(const QString& key, const QString& title, const QString& description, QWidget* content) {
    const QString where = QStringLiteral("compact/playOpen");
    auto* p = new ::Panel({}, title, description);
    p->setObjectName(QStringLiteral("compactSection-") + key);
    p->setBare(true);
    auto* now = new ElidedLabel;
    now->setObjectName(QStringLiteral("compactNow-") + key);
    now->setElideMode(Qt::ElideRight);
    now->setFont(uiFont(12));
    now->setProperty("tone", "2");
    now->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    now->setFixedWidth(112);
    p->addHeaderWidget(now);
    p->body()->addWidget(content);
    p->setExpanded(Paths::settings().value(where).toString() == key, false);
    connect(p, &::Panel::toggled, this, [this, p, key, where](bool open) {
        const QString was = Paths::settings().value(where).toString();
        if (open) {
            Paths::settings().setValue(where, key);
            for (::Panel* other : std::as_const(m_sections)) if (other != p && other->expanded()) other->setExpanded(false);
        } else if (was == key) {
            Paths::settings().setValue(where, QString());
        }
    });
    m_sections << p;
    return p;
}

void CompactView::refreshMore() {
    if (!isVisible()) return;
    const auto& prefs = Preferences::instance();
    static const char* const modes[] = {"The pedal key follows the music and lifts at each chord", "The pedal stays down until playing stops",
                                        "Like Pedal, for games where a press turns it on or off"};
    m_sustain->setCheckedSilently(prefs.simulateSustain());
    m_sustainMore->setVisible(prefs.simulateSustain());
    m_sustainMode->setIndex(int(prefs.sustainMode()), false);
    m_sustainText->setText(QString::fromLatin1(modes[int(prefs.sustainMode())]));
    m_noDoubles->setCheckedSilently(prefs.noDoubles());
    m_fullKeyboard->setCheckedSilently(prefs.fullKeyboard());
    m_transpose->setValue(prefs.transpose(), false);
    m_octave->setValue(prefs.octave(), false);
    m_smartTranspose->setCheckedSilently(prefs.smartTranspose());
    const auto* tracks = m_tracks->findChild<MidiTracksPanel*>();
    static_cast<ElidedLabel*>(m_tracksNow)->setFullText(tracks->tracks() ? QStringLiteral("%1 of %2 on").arg(tracks->playing()).arg(tracks->tracks())
                                                                         : QStringLiteral("None"));
    const Velocity::Settings velocity = Velocity::current();
    static_cast<ElidedLabel*>(m_velocityNow)->setFullText(velocity.on ? Velocity::modeName(velocity.mode) : QStringLiteral("Off"));
    const auto& midi = MidiDevices::instance();
    QStringList devices;
    const bool in = midi.inputStatus() == MidiDevices::Status::Connected;
    if (in) devices << QStringLiteral("In: %1").arg(midi.inputName());
    if (midi.outputConnected()) devices << QStringLiteral("Out: %1").arg(midi.outputName());
    m_midiNow->setText(devices.isEmpty() ? QStringLiteral("Not connected") : devices.size() == 2 ? QStringLiteral("In and out") : in ? QStringLiteral("Input") : QStringLiteral("Output"));
    if (midi.inputToKeys() && in) devices << QStringLiteral("Bridge on");
    m_midiNow->setToolTip(devices.join(QStringLiteral(" · ")));
}

void CompactView::refreshSheets() {
    m_sheetIds.clear();
    QStringList names;
    for (const auto& s : SheetStore::instance().all()) {
        m_sheetIds << s.id;
        names << s.name;
    }
    const auto& ap = Autoplayer::instance();
    const bool loaded = !ap.sheetId().isEmpty() || ap.hasDraft();
    m_sheets->setPlaceholder(loaded ? QStringLiteral("Change sheet") : QStringLiteral("Choose a sheet"));
    m_sheets->setOptions(names, QString());
}

void CompactView::refresh() {
    if (!isVisible()) return;
    const auto& ap = Autoplayer::instance();
    const auto& prefs = Preferences::instance();
    const bool loaded = !ap.sheetId().isEmpty() || ap.hasDraft();
    static_cast<ElidedLabel*>(m_title)->setFullText(loaded ? ap.sheetName() : QStringLiteral("Pick a sheet to play"));
    QStringList detail;
    if (const QString state = stateText(); !state.isEmpty()) detail << state;
    if (ap.total()) detail << QStringLiteral("note %1 of %2").arg(std::min(ap.position() + 1, ap.total())).arg(ap.total());
    if (prefs.speedPercent() != 100) detail << QStringLiteral("%1%").arg(prefs.speedPercent());
    if (prefs.pitchShift()) detail << QStringLiteral("%1%2 semitones").arg(prefs.pitchShift() > 0 ? "+" : "").arg(prefs.pitchShift());
    QString words = detail.join(QStringLiteral(" · "));
    if (!loaded && words.isEmpty()) words = QStringLiteral("Choose one above, or import a MIDI file");
    else if (!words.isEmpty()) words[0] = words[0].toUpper();
    m_detail->setText(words);
    m_sheets->setEnabled(!ap.inSession());
    m_sheets->setToolTip(ap.inSession() ? QStringLiteral("Stop playing to change the sheet") : QStringLiteral("Pick a sheet from your library to play"));
    m_play->setText(ap.active() ? QStringLiteral("Pause") : ap.paused() ? QStringLiteral("Resume") : QStringLiteral("Start"));
    m_play->setIconName(ap.active() ? "pause" : ap.paused() ? "play" : "");
    m_play->setEnabled(loaded);
    m_back->setEnabled(ap.total() > 0);
    m_next->setEnabled(ap.total() > 0);
    m_next->setToolTip(ap.natural() ? QStringLiteral("Skip this note") : QStringLiteral("Next note"));
    m_stop->setEnabled(ap.inSession() || ap.scheduled());
    m_mode->setIndex(Preferences::modeIndex(ap.mode()), false);
    m_speed->setValue(prefs.speedPercent());
}

CompactWindow::CompactWindow(QWidget* owner)
    : QWidget(nullptr, Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinimizeButtonHint) {
    setObjectName("compactWindow");
    setWindowTitle(QStringLiteral("shhh"));
    if (owner) setWindowIcon(owner->windowIcon());
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_QuitOnClose, false);
    setProperty("glassOwnBackdrop", true);
    setProperty("plainControls", true);
    m_keeper = new FocusKeeper(this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(kShadow, kShadow - 2, kShadow, kShadow);
    v->setSpacing(0);

    m_bar = new QWidget;
    m_bar->setObjectName("compactTitleBar");
    m_bar->setFixedHeight(kTitle);
    m_bar->setCursor(Qt::SizeAllCursor);
    auto* bar = new QHBoxLayout(m_bar);
    bar->setContentsMargins(14, 0, 8, 0);
    bar->setSpacing(6);
    auto* logo = new LogoMark(16);
    logo->setObjectName("compactLogo");
    bar->addWidget(logo, 0, Qt::AlignVCenter);
    auto* name = makeLabel("shhh", 12, QFont::DemiBold, "1");
    name->setObjectName("compactName");
    bar->addWidget(name, 0, Qt::AlignVCenter);
    bar->addStretch(1);
    auto add = [&](const QString& icon, const QString& tip, const char* object) {
        auto* b = new IconButton(icon, tip, 24, 14);
        b->setObjectName(QString::fromLatin1(object));
        b->setCursor(Qt::ArrowCursor);
        b->setFocusPolicy(Qt::NoFocus);
        bar->addWidget(b, 0, Qt::AlignVCenter);
        return b;
    };
    m_pin = add("pin", "Keep the compact window on top of other windows", "compactPin");
    m_pin->setCheckable(true);
    m_pin->setChecked(m_pinned);
    connect(m_pin, &QAbstractButton::toggled, this, [this](bool on) {
        setPinned(on);
        toast(on ? "The compact window stays on top" : "The compact window no longer stays on top", "pin");
    });
    connect(add("expand", "Back to the full window", "compactExpand"), &QAbstractButton::clicked, this, &CompactWindow::expandRequested);
    connect(add("minus", "Minimize", "compactMinimize"), &QAbstractButton::clicked, this, &QWidget::showMinimized);
    connect(add("x", "Close", "compactClose"), &QAbstractButton::clicked, this, &CompactWindow::closeRequested);
    v->addWidget(m_bar);
    m_tabSlot = new QWidget;
    m_tabSlot->setObjectName("compactTabSlot");
    m_tabSlot->setFixedHeight(kTabs);
    auto* slot = new QHBoxLayout(m_tabSlot);
    slot->setContentsMargins(6, 0, 6, 0);
    v->addWidget(m_tabSlot);

    m_pages = new QStackedWidget;
    m_pages->setObjectName("compactPages");
    v->addWidget(m_pages, 1);
    m_view = new CompactView;
    addPage(m_view);
    m_grip = new HeightGrip(this);
    m_content = Paths::settings().value(QStringLiteral("compact/height"), kContent).toInt();
    fitTo(screenArea(QCursor::pos()));

    connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    connect(&Glass::instance(), &Glass::changed, this, qOverload<>(&QWidget::update));
    connect(&Glass::instance(), &Glass::frameChanged, this, [this] { if (isVisible()) update(); });
}

void CompactWindow::addPage(CompactPage* page) {
    m_pages->addWidget(page);
    rebuildTabs();
}

void CompactWindow::rebuildTabs() {
    QStringList names;
    for (int i = 0; i < m_pages->count(); ++i) names << static_cast<CompactPage*>(m_pages->widget(i))->title();
    delete m_tabs;
    m_tabs = new TabBar(names, m_pages->currentIndex());
    m_tabs->setObjectName("compactTabs");
    m_tabs->setDense(true);
    m_tabs->setFill(true);
    connect(m_tabs, &TabBar::changed, this, [this](int i) { showPage(static_cast<CompactPage*>(m_pages->widget(i))->key()); });
    m_tabSlot->layout()->addWidget(m_tabs);
}

void CompactWindow::showLastPage() { showPage(Paths::settings().value(QStringLiteral("compact/tab")).toString()); }

CompactPage* CompactWindow::page() const { return static_cast<CompactPage*>(m_pages->currentWidget()); }

bool CompactWindow::showPage(const QString& key) {
    for (int i = 0; i < m_pages->count(); ++i) {
        auto* p = static_cast<CompactPage*>(m_pages->widget(i));
        if (p->key() != key) continue;
        if (p == page()) return true;
        if (QWidget* f = focusWidget(); f && page()->isAncestorOf(f)) setFocus(Qt::OtherFocusReason);
        m_pages->setCurrentIndex(i);
        m_tabs->setIndex(i, false);
        Paths::settings().setValue(QStringLiteral("compact/tab"), key);
        fadeIn(p);
        emit pageChanged(key);
        return true;
    }
    return false;
}

void CompactWindow::fitTo(const QRect& area) {
    const int room = std::max(260, area.height() - kAround - 8);
    const int least = std::min(room, kLeastContent), most = std::min(room, kMostContent);
    setFixedWidth(kWidth + 2 * kShadow);
    setMinimumHeight(kAround + least);
    setMaximumHeight(kAround + most);
    resize(width(), kAround + std::clamp(m_content, least, most));
}

void CompactWindow::setContentHeight(int px, bool keep) {
    const QRect area = screenArea(geometry().center());
    const int below = std::max(minimumHeight(), area.bottom() + 1 + kShadow - y());
    resize(width(), std::clamp(kAround + px, minimumHeight(), std::min(maximumHeight(), below)));
    if (!keep) return;
    m_content = contentHeight();
    Paths::settings().setValue(QStringLiteral("compact/height"), m_content);
}

void CompactWindow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    m_grip->setGeometry(kShadow + 12, height() - kShadow - 10, width() - 2 * kShadow - 24, 10);
    m_grip->raise();
}

void CompactWindow::setPinned(bool on) {
    m_pinned = on;
    if (m_pin->isChecked() != on) {
        const QSignalBlocker b(m_pin);
        m_pin->setChecked(on);
    }
    applyOnTop();
}

QRect CompactWindow::placeBeside(const QRect& from) const {
    QRect r(QPoint(0, 0), size());
    const QRect area = screenArea(from.isValid() ? from.center() : QCursor::pos());
    if (from.isValid()) r.moveTopRight(QPoint(from.right() + kShadow, from.top() - kShadow + 2));
    else r.moveTopRight(QPoint(area.right() - 24 + kShadow, area.top() + 24 - kShadow));
    r.moveLeft(std::clamp(r.left(), area.left() - kShadow, std::max(area.left() - kShadow, area.right() - r.width() + kShadow + 1)));
    r.moveTop(std::clamp(r.top(), area.top() - kShadow + 2, std::max(area.top(), area.bottom() - r.height() + kShadow + 1)));
    return r;
}

void CompactWindow::present(const QRect& from, bool animate) {
    if (auto* old = findChild<QPropertyAnimation*>(QStringLiteral("compactFade"), Qt::FindDirectChildrenOnly)) old->stop();
    if (!isVisible()) {
        const QVariant saved = Paths::settings().value(QStringLiteral("window/compactPos"));
        fitTo(screenArea(saved.isValid() ? QRect(saved.toPoint(), size()).center() : from.isValid() ? from.center() : QCursor::pos()));
        QRect r(saved.toPoint(), size());
        if (!saved.isValid() || !QGuiApplication::screenAt(r.center())) r = placeBeside(from);
        m_placing = true;
        move(r.topLeft());
        m_placing = false;
    }
    page()->refresh();
    const bool fade = animate && !isVisible() && Theme::motion();
    setWindowOpacity(fade ? 0.0 : 1.0);
    if (isMinimized()) showNormal();
    else show();
    applyOnTop();
    raise();
    activateWindow();
    setFocus(Qt::OtherFocusReason);
    m_keeper->giveBackSoon(60);
    if (!fade) return;
    auto* in = new QPropertyAnimation(this, "windowOpacity", this);
    in->setObjectName(QStringLiteral("compactFade"));
    in->setDuration(200);
    in->setStartValue(0.0);
    in->setEndValue(1.0);
    in->setEasingCurve(QEasingCurve::OutCubic);
    in->start(QAbstractAnimation::DeleteWhenStopped);
}

void CompactWindow::dismiss(bool animate) {
    if (auto* old = findChild<QPropertyAnimation*>(QStringLiteral("compactFade"), Qt::FindDirectChildrenOnly)) old->stop();
    if (!isVisible()) return;
    if (!animate || !Theme::motion() || isMinimized()) {
        hide();
        setWindowOpacity(1.0);
        return;
    }
    auto* out = new QPropertyAnimation(this, "windowOpacity", this);
    out->setObjectName(QStringLiteral("compactFade"));
    out->setDuration(140);
    out->setStartValue(windowOpacity());
    out->setEndValue(0.0);
    out->setEasingCurve(QEasingCurve::InCubic);
    connect(out, &QPropertyAnimation::finished, this, [this] {
        hide();
        setWindowOpacity(1.0);
    });
    out->start(QAbstractAnimation::DeleteWhenStopped);
}

void CompactWindow::applyOnTop() {
#ifdef Q_OS_WIN
    if (testAttribute(Qt::WA_WState_Created))
        SetWindowPos(reinterpret_cast<HWND>(winId()), m_pinned ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    FloaterManager::instance().setUnder(this);
#else
    if (bool(windowFlags() & Qt::WindowStaysOnTopHint) == m_pinned) return;
    const bool shown = isVisible();
    setWindowFlag(Qt::WindowStaysOnTopHint, m_pinned);
    if (shown) show();
#endif
}

void CompactWindow::changeEvent(QEvent* e) {
    QWidget::changeEvent(e);
    if (e->type() == QEvent::WindowStateChange) FloaterManager::instance().restack();
}

void CompactWindow::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    FloaterManager::instance().restack();
}

bool CompactWindow::nativeEvent(const QByteArray& type, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    const MSG* msg = static_cast<MSG*>(message);
    if (msg->message == WM_WINDOWPOSCHANGED && isVisible() && !(reinterpret_cast<const WINDOWPOS*>(msg->lParam)->flags & SWP_NOZORDER))
        FloaterManager::instance().restack();
#endif
    return QWidget::nativeEvent(type, message, result);
}

void CompactWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF body = QRectF(rect()).adjusted(kShadow, kShadow - 2, -kShadow, -kShadow);
    const double radius = 12 * t.radius;
    p.setPen(Qt::NoPen);
    for (int i = kShadow; i > 0; i -= 2) {
        p.setBrush(withAlpha(Qt::black, t.dark ? 0.05 : 0.02));
        p.drawRoundedRect(body.adjusted(-i / 2.0, 0, i / 2.0, i), radius + i / 2.0, radius + i / 2.0);
    }
    Glass& g = Glass::instance();
    if (g.active()) {
        g.paintSample(p, body, radius, body, t, t.bg, Glass::Layer::Chrome);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(t.border, 1.0));
        p.drawRoundedRect(body.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    } else {
        roundRect(p, body.adjusted(0.5, 0.5, -0.5, -0.5), 12, t.bg, t.border);
    }
}

void CompactWindow::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !m_bar->geometry().contains(e->position().toPoint())) return;
    m_dragging = true;
    m_dragOffset = e->globalPosition().toPoint() - frameGeometry().topLeft();
}

void CompactWindow::mouseMoveEvent(QMouseEvent* e) {
    if (m_dragging) move(e->globalPosition().toPoint() - m_dragOffset);
}

void CompactWindow::mouseReleaseEvent(QMouseEvent*) {
    if (!m_dragging) return;
    m_dragging = false;
    const QRect area = screenArea(geometry().center());
    QRect r = geometry();
    const QRect seen = r.adjusted(kShadow, kShadow - 2, -kShadow, -kShadow);
    constexpr int snap = 18;
    if (std::abs(seen.left() - area.left()) < snap) r.translate(area.left() - seen.left(), 0);
    if (std::abs(seen.right() - area.right()) < snap) r.translate(area.right() - seen.right(), 0);
    if (std::abs(seen.top() - area.top()) < snap) r.translate(0, area.top() - seen.top());
    if (std::abs(seen.bottom() - area.bottom()) < snap) r.translate(0, area.bottom() - seen.bottom());
    r.moveTop(std::clamp(r.top(), area.top() - kShadow + 2, area.bottom() - kTitle - kShadow));
    r.moveLeft(std::clamp(r.left(), area.left() - r.width() + 80, area.right() - 80));
    move(r.topLeft());
}

void CompactWindow::moveEvent(QMoveEvent* e) {
    QWidget::moveEvent(e);
    if (isVisible() && !m_placing && !isMinimized()) Paths::settings().setValue(QStringLiteral("window/compactPos"), pos());
}

void CompactWindow::closeEvent(QCloseEvent* e) {
    e->ignore();
    emit closeRequested();
}
