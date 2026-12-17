#include "AudioReaderPage.h"
#include "EngineChoice.h"
#include "YouTubeCard.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/audio/Analysis.h"
#include "core/audio/AudioStore.h"
#include "core/audio/Decoder.h"
#include "ui/Icons.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMimeData>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

using namespace Audio;
using TranscribeUi::label;

namespace {
// A link dragged from the browser, or copied there.
QString linkIn(const QMimeData* m) {
    if (!m) return {};
    for (const QUrl& u : m->urls()) if (!u.isLocalFile() && YouTube::parse(u.toString()).isValid()) return u.toString();
    const QString text = m->hasText() ? m->text().trimmed() : QString();
    return text.size() < 400 && YouTube::looksLikeLink(text) && YouTube::parse(text).isValid() ? text : QString();
}

QStringList keyNames() {
    QStringList names;
    for (int m = kLowestMidi; m <= kHighestMidi; ++m) names << noteName(m);
    return names;
}
} // namespace

AudioReaderPage::AudioReaderPage()
    : ReaderPage({QStringLiteral("audio"), QStringLiteral("Audio Reader"),
                  QStringLiteral("A recording, or the sound of a video, heard note by note into MIDI and a shhh sheet. Everything is heard on this computer."),
                  QStringLiteral("audio"), QStringLiteral("audioReader"), QStringLiteral("waveform"), QStringLiteral("recording"), false, Store::instance()}) {
    build();
}

// =============================================================== start view
QWidget* AudioReaderPage::buildStart() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    // The recording.
    auto* zone = new TranscribeUi::DropZone;
    m_dropZone = zone;
    {
        auto* z = new QVBoxLayout(zone);
        z->setContentsMargins(24, 28, 24, 24);
        z->setSpacing(8);
        z->addStretch(1);
        z->addWidget(new IconTile("waveform", 52, 26), 0, Qt::AlignHCenter);
        z->addSpacing(4);
        auto* t = label(QStringLiteral("Drop a recording here"), 17, QFont::DemiBold);
        t->setAlignment(Qt::AlignCenter);
        z->addWidget(t);
        auto* s = label(QStringLiteral("Piano music works best — a recording, or a video's soundtrack. Every note is heard: chords, "
                                       "overlapping notes, when each starts and how long it lasts, and the beat. Then check what was "
                                       "heard against the recording, correct it, and make MIDI and a shhh sheet."),
                        12, QFont::Normal, "2", true);
        s->setAlignment(Qt::AlignCenter);
        s->setMaximumWidth(640);
        s->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto* line = new QHBoxLayout;
        line->addStretch(1);
        line->addWidget(s, 100);
        line->addStretch(1);
        z->addLayout(line);
        z->addSpacing(6);
        m_choose = new Button(QStringLiteral("Choose a recording…"), "upload", Button::Primary);
        m_choose->setObjectName("audioChoose");
        connect(m_choose, &QAbstractButton::clicked, this, &AudioReaderPage::chooseFile);
        z->addWidget(m_choose, 0, Qt::AlignHCenter);
        auto* formats = label(QStringLiteral("MP3, WAV, FLAC, M4A, AAC, OGG, Opus, WMA, AIFF · videos: MP4, MOV, MKV, WebM, AVI (their sound is used)"),
                              11, QFont::Normal, "3", true);
        formats->setAlignment(Qt::AlignCenter);
        z->addSpacing(4);
        z->addWidget(formats);
        m_engineLine = label({}, 11, QFont::Normal, "3", true);
        m_engineLine->setAlignment(Qt::AlignCenter);
        z->addWidget(m_engineLine);
        z->addStretch(1);
    }
    v->addWidget(zone);

    // Who listens (beside the review too, where a reading can be made again with the other).
    m_engines = new EngineChoice(QStringLiteral("audio"), false, m_settings.engine);
    connect(m_engines, &EngineChoice::changed, this, [this](Engine e) {
        m_settings.engine = e;
        m_settings.save();
        refreshReady();
        refreshFinding();
    });
    connect(m_engines, &EngineChoice::readAgain, this, [this] { if (QString err; !readAgain(&err)) notifyError(err); });
    m_head = m_engines;
    m_headSlot = new QVBoxLayout;
    m_headSlot->setContentsMargins(0, 0, 0, 0);
    m_headSlot->addWidget(m_engines);
    v->addLayout(m_headSlot);

    // Or a YouTube link: heard while it plays, then read the same way.
    m_youTube = new YouTubeCard;
    m_youTube->blocked = [this] {
        if (const QString why = busy(); !why.isEmpty()) return why;
        QString why;
        return m_engines->ready(&why) ? QString() : why;
    };
    connect(m_youTube, &YouTubeCard::listeningStarted, this, [this] { pause(); });
    connect(m_youTube, &YouTubeCard::heard, this, [this](const QString& path, const QString&) {
        QString err;
        if (!startFile(path, &err)) { QFile::remove(path); m_youTube->showProblem(err); return; }
        m_fromLink = true;
    });
    v->addWidget(m_youTube);

    m_settingsBox = buildSettings();
    m_startSlot = new QVBoxLayout;
    m_startSlot->setContentsMargins(0, 0, 0, 0);
    m_startSlot->addWidget(m_settingsBox);
    v->addLayout(m_startSlot);
    v->addWidget(buildHistory());
    v->addStretch(1);
    return w;
}

void AudioReaderPage::addFinding(QVBoxLayout* v) {
    auto save = [this] { m_settings.save(); };
    auto* find = new ::Panel("waveform", QStringLiteral("Finding notes"), QStringLiteral("How sure a sound must be to become a note"));
    find->setObjectName("audioFinding");
    auto row = [find](QVector<QWidget*>* only, QWidget* r) {
        find->body()->addWidget(r);
        if (only) *only << r;
    };
    {
        m_detection = new Slider(0, 100, m_settings.detection, 10);
        m_detection->setObjectName("audioDetection");
        m_detection->setDefaultValue(50);
        m_detection->setRangeLabels(QStringLiteral("Clear notes only"), QStringLiteral("Faint ones too"));
        connect(m_detection, &Slider::valueChanged, this, [this](int v) { m_settings.detection = v; });
        connect(m_detection, &Slider::committed, this, save);
        row(&m_legacyRows, new ControlRow(QStringLiteral("Detection"), QStringLiteral("How clearly a note's start must be heard"), m_detection,
            Help{QStringLiteral("Every note starts with an attack the model hears more or less clearly."),
                 QStringLiteral("Lower: only notes heard clearly. Fewer wrong notes, more missed in a dense or quiet passage."),
                 QStringLiteral("Higher: faint notes too. Fewer missed, more that weren't played (they're marked to check)."),
                 QStringLiteral("The middle suits most piano recordings.")}));
        m_certainty = new Slider(0, 100, m_settings.detection, 10);
        m_certainty->setObjectName("audioCertainty");
        m_certainty->setDefaultValue(50);
        m_certainty->setRangeLabels(QStringLiteral("Certain notes only"), QStringLiteral("Doubtful ones too"));
        connect(m_certainty, &Slider::valueChanged, this, [this](int v) { m_settings.detection = v; });
        connect(m_certainty, &Slider::committed, this, save);
        row(&m_advancedRows, new ControlRow(QStringLiteral("Detection"), QStringLiteral("How sure the Shhh Audio Engine must be of a note"), m_certainty,
            Help{QStringLiteral("The Shhh Audio Engine says how sure it is of every note it hears."),
                 QStringLiteral("Lower: notes it was less sure of are left out (how many is said)."),
                 QStringLiteral("Higher: notes only the Legacy engine heard are added too, every one marked doubtful for you to check."),
                 QStringLiteral("The middle: exactly the notes the Shhh Audio Engine heard.")}));
        auto* sustain = new Slider(0, 100, m_settings.sustain, 10);
        sustain->setObjectName("audioSustain");
        sustain->setDefaultValue(50);
        sustain->setRangeLabels(QStringLiteral("End early"), QStringLiteral("Held long"));
        connect(sustain, &Slider::valueChanged, this, [this](int v) { m_settings.sustain = v; });
        connect(sustain, &Slider::committed, this, save);
        row(&m_legacyRows, new ControlRow(QStringLiteral("Note endings"), QStringLiteral("How long a note lasts while it fades"), sustain,
            Help{QStringLiteral("A piano note fades away; a note ends where it's heard too faintly."),
                 QStringLiteral("End early: shorter notes, ended as they fade."),
                 QStringLiteral("Held long: notes last as long as anything of them is heard (with the pedal down, much longer)."), {}}));
        auto* shortest = new NumberField(30, 1000, m_settings.shortestMs, QStringLiteral(" ms"), 10);
        connect(shortest, &NumberField::valueChanged, this, [this, save](int v) { m_settings.shortestMs = v; save(); });
        row(&m_legacyRows, new ControlRow(QStringLiteral("Shortest note"), QStringLiteral("Shorter sounds aren't made into notes (how many is said)"), shortest,
            Help{QStringLiteral("Very short sounds are often noise, a click or part of another note."),
                 QStringLiteral("Lower: fast notes and grace notes are kept, and more noise with them."),
                 QStringLiteral("Higher: only notes held a while."), QStringLiteral("70 ms suits most music, fast runs included.")}));
        auto* shortestSure = new NumberField(10, 1000, m_settings.shortestSureMs, QStringLiteral(" ms"), 10);
        shortestSure->setObjectName("audioShortestSure");
        connect(shortestSure, &NumberField::valueChanged, this, [this, save](int v) { m_settings.shortestSureMs = v; save(); });
        row(&m_advancedRows, new ControlRow(QStringLiteral("Shortest note"), QStringLiteral("Notes held a shorter time are left out (how many is said)"), shortestSure,
            Help{QStringLiteral("The Shhh Audio Engine hears when each key is let go, so short notes are real ones: fast and staccato playing is full of them."),
                 {}, QStringLiteral("Higher: only notes held a while."), QStringLiteral("20 ms keeps nearly everything.")}));
        auto* attackless = new Toggle(m_settings.attackless);
        connect(attackless, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.attackless = on; save(); });
        row(&m_legacyRows, new ControlRow(QStringLiteral("Sounds without an attack"), QStringLiteral("Long sounds with no start heard: a voice, strings, a synthesizer, reverb"), attackless,
            Help{QStringLiteral("A piano note always starts with an attack. Sounds heard with none usually aren't piano notes."),
                 QStringLiteral("Off: they aren't made into notes (how many is said)."),
                 QStringLiteral("On: they become notes, every one marked doubtful for you to check."), {}}));
        auto* lowest = new Dropdown(keyNames(), noteName(m_settings.lowest));
        auto* highest = new Dropdown(keyNames(), noteName(m_settings.highest));
        lowest->setObjectName("audioLowest");
        highest->setObjectName("audioHighest");
        connect(lowest, &Dropdown::changed, this, [this, save, lowest, highest] {
            m_settings.lowest = kLowestMidi + lowest->currentIndex();
            if (m_settings.highest < m_settings.lowest) { m_settings.highest = m_settings.lowest; highest->setCurrent(noteName(m_settings.highest), false); }
            save();
        });
        connect(highest, &Dropdown::changed, this, [this, save, lowest, highest] {
            m_settings.highest = kLowestMidi + highest->currentIndex();
            if (m_settings.lowest > m_settings.highest) { m_settings.lowest = m_settings.highest; lowest->setCurrent(noteName(m_settings.lowest), false); }
            save();
        });
        auto* range = new QWidget;
        auto* rh = new QHBoxLayout(range);
        rh->setContentsMargins(0, 0, 0, 0);
        rh->setSpacing(6);
        rh->addWidget(lowest);
        rh->addWidget(label(QStringLiteral("to"), 12, QFont::Normal, "3"));
        rh->addWidget(highest);
        row(nullptr, new ControlRow(QStringLiteral("Range"), QStringLiteral("Notes outside it aren't looked for"), range,
            Help{QStringLiteral("The whole piano is A0 to C8."), {}, {},
                 QStringLiteral("Narrow it when you know the music stays in a range: a bass line or a rumble below it is then ignored.")}));
        row(nullptr, unsureRow());
    }
    v->addWidget(find);
    find->setExpanded(false, false);
    refreshFinding();
}

// The rows that suit the engine: the one that read what's open, or the one that will read the next.
void AudioReaderPage::refreshFinding() {
    const bool advanced = m_view == View::Review ? m_t.source == QLatin1String("advanced") : m_settings.engine == Engine::Advanced;
    for (QWidget* r : m_legacyRows) r->setVisible(!advanced);
    for (QWidget* r : m_advancedRows) r->setVisible(advanced);
    (advanced ? m_certainty : m_detection)->setValue(m_settings.detection);
}

void AudioReaderPage::refreshReady() {
    m_engines->refresh();
    const bool there = m_engines->ready();
    m_engineLine->setText(!there ? QStringLiteral("This engine can't run yet (see below)")
                          : m_settings.engine == Engine::Advanced ? QStringLiteral("Heard by the Shhh Audio Engine, on this computer · nothing is sent anywhere")
                                                                  : QStringLiteral("Heard by Basic Pitch, Spotify's open note model, on this computer · nothing is sent anywhere"));
    m_choose->setEnabled(there);
    m_choose->setToolTip(there ? QStringLiteral("An audio file, or a video (its sound is used)") : QStringLiteral("The engine chosen below isn't installed"));
}

void AudioReaderPage::setEngine(Engine e) {
    m_engines->setEngine(e);
    m_settings.engine = e;
    m_settings.save();
    refreshReady();
    refreshFinding();
}

// ================================================================= reading
void AudioReaderPage::chooseFile() {
    const QString start = Paths::settings().value("audioReader/lastFolder", QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose a recording"), start, mediaFilter());
    if (path.isEmpty()) return;
    Paths::settings().setValue("audioReader/lastFolder", QFileInfo(path).absolutePath());
    QString err;
    if (!startFile(path, &err)) notifyError(err);
}

bool AudioReaderPage::startFile(const QString& path, QString* error) {
    if (const QString why = busy(); !why.isEmpty()) { if (error) *error = why; return false; }
    if (!QFileInfo(path).isFile()) { if (error) *error = QStringLiteral("%1 isn't there").arg(QFileInfo(path).fileName()); return false; }
    QString why;
    if (!m_engines->ready(&why)) { if (error) *error = why; return false; }
    if (!recordId().isEmpty()) closeReview();
    m_fromLink = false;
    return begin(path, {}, error);
}

bool AudioReaderPage::begin(const QString& path, const QString& again, QString* error) {
    auto* job = new Job(this);
    if (!job->start(path, m_settings, error, again)) { delete job; return false; }
    follow(job);
    return true;
}

bool AudioReaderPage::readAgain(QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (recordId().isEmpty()) return fail(QStringLiteral("No recording is open"));
    if (const QString why = busy(); !why.isEmpty()) return fail(why);
    if (!QFileInfo(record().sourcePath).isFile()) return fail(QStringLiteral("The recording isn't there anymore: locate it above first"));
    pause();
    cancelCheck();
    saveNow();
    return begin(record().sourcePath, recordId(), error);
}

bool AudioReaderPage::retry(QString* error) {
    if (!reading()) return false;
    return reading()->isAgain() ? begin(reading()->path(), recordId(), error) : startFile(reading()->path(), error);
}

bool AudioReaderPage::finishedEmpty() {
    if (job()->engine() == Engine::Advanced && job()->elapsedMs() > 0) {
        EngineChoice::remember(job()->record().seconds / (job()->elapsedMs() / 1000.0));
        m_engines->refresh();
    }
    if (!m_fromLink || !job()->transcription().isEmpty()) return false;
    // Heard, but not a note in it: said, rather than an empty transcription to look at.
    const Record r = job()->record();
    const QStringList limits = job()->transcription().limits;
    Store::instance().remove(r.id);
    reading()->deleteLater();
    rebuildHistory();
    showView(View::Start);
    m_youTube->showProblem(QStringLiteral("The video was heard (%1:%2), but no piano notes were found in it. %3").arg(int(r.seconds) / 60).arg(int(r.seconds) % 60, 2, 10, QLatin1Char('0'))
                               .arg(limits.isEmpty() ? QStringLiteral("Is it piano music? Detection, under Finding notes, can be raised for a quiet recording") : limits.first()));
    return true;
}

// ================================================================== review
void AudioReaderPage::loaded() {
    m_heardNotes = Heard{};
    if (m_t.source == QLatin1String("advanced")) Store::instance().loadHeard(recordId(), &m_heardNotes);
    m_reanalyze->setEnabled(canFindAgain());
    m_engines->setReadBy(engineTitle(m_t.source == QLatin1String("advanced") ? Engine::Advanced : Engine::Legacy));
    QTimer::singleShot(0, this, [this] { refreshFinding(); });   // (once the review shows)
}

void AudioReaderPage::closing() {
    m_heardNotes = Heard{};
    m_engines->setReadBy({});
    QTimer::singleShot(0, this, [this] { refreshFinding(); });
}

bool AudioReaderPage::canFindAgain() const {
    return m_t.source == QLatin1String("advanced") ? !m_heardNotes.isEmpty() : ReaderPage::canFindAgain();
}

Transcription AudioReaderPage::findAgain() const {
    return m_t.source == QLatin1String("advanced") ? refine(m_heardNotes, m_act, m_wave, m_settings, m_t.duration) : analyze(m_act, m_wave, m_settings);
}

// ============================================================ drag and drop
bool AudioReaderPage::takes(const QMimeData* m) const { return ReaderPage::takes(m) || (view() == View::Start && !linkIn(m).isEmpty()); }

void AudioReaderPage::drop(const QMimeData* m) {
    if (ReaderPage::takes(m)) { ReaderPage::drop(m); return; }
    m_youTube->setLink(linkIn(m));
    ensureWidgetVisible(m_youTube);
}
