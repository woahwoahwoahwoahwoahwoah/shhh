#include "TranscribePage.h"
#include "PdfPageView.h"
#include "ScoreRoll.h"
#include "CheckPanel.h"
#include "TranscribeWidgets.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "core/transcribe/Engine.h"
#include "core/transcribe/ScoreEdit.h"
#include "core/transcribe/Validate.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/library/BracketOptions.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QKeyEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QStyle>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QThread>
#include <QUndoCommand>
#include <QUndoStack>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace Transcribe;

namespace {
using TranscribeUi::label;
using TranscribeUi::CheckPanel;
using TranscribeUi::ClickLabel;
using TranscribeUi::DropZone;
using TranscribeUi::ProgressLine;
using TranscribeUi::StageRow;
using TranscribeUi::Suggestion;

constexpr int kSpot = -2;   // the mark of a suggestion that isn't a note yet

QString pdfIn(const QMimeData* m) {
    if (!m || !m->hasUrls()) return {};
    for (const QUrl& u : m->urls())
        if (u.isLocalFile() && u.toLocalFile().endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive)) return u.toLocalFile();
    return {};
}

QString when(const QDateTime& t) { return Library::relativeTime(t); }

// ---------------------------------------------------------- undo snapshots
class Snapshot : public QUndoCommand {
public:
    Snapshot(const QString& what, Score before, Score after, std::function<void(const Score&)> apply)
        : QUndoCommand(what), m_before(std::move(before)), m_after(std::move(after)), m_apply(std::move(apply)) {}
    void undo() override { m_apply(m_before); }
    void redo() override { m_apply(m_after); }
private:
    Score m_before, m_after;
    std::function<void(const Score&)> m_apply;
};

// Note lengths offered in review, in quarters.
struct Length { const char* name; Frac q; };
const QVector<Length>& lengths() {
    static const QVector<Length> l = {
        {"32nd", Frac(1, 8)}, {"16th", Frac(1, 4)}, {"Triplet eighth", Frac(1, 3)}, {"Dotted 16th", Frac(3, 8)}, {"Eighth", Frac(1, 2)},
        {"Triplet quarter", Frac(2, 3)}, {"Dotted eighth", Frac(3, 4)}, {"Quarter", Frac(1)}, {"Dotted quarter", Frac(3, 2)},
        {"Half", Frac(2)}, {"Dotted half", Frac(3)}, {"Whole", Frac(4)}, {"Dotted whole", Frac(6)}};
    return l;
}
QString lengthName(const Frac& q) {
    for (const Length& l : lengths()) if (l.q == q) return QString::fromLatin1(l.name);
    return QStringLiteral("%1 quarters").arg(q.toString());
}

QString statusWord(const QString& s) {
    if (s == QLatin1String("converted")) return QStringLiteral("Sheet made");
    if (s == QLatin1String("reviewed")) return QStringLiteral("Checked");
    if (s == QLatin1String("recognized")) return QStringLiteral("Read");
    if (s == QLatin1String("failed")) return QStringLiteral("Failed");
    return s;
}
Tag::Tone statusTone(const QString& s) {
    if (s == QLatin1String("converted")) return Tag::Success;
    if (s == QLatin1String("failed")) return Tag::Danger;
    if (s == QLatin1String("reviewed")) return Tag::Info;
    return Tag::Neutral;
}
QString beatOf(const Note& n, const Measure& m) {
    const Frac beats = n.offset * Frac(m.beatType, 4);
    const qint64 whole = beats.num / beats.den;
    const Frac rest = beats - Frac(whole);
    if (rest.num == 0) return QString::number(whole + 1);
    if (rest == Frac(1, 2)) return QStringLiteral("%1½").arg(whole + 1);
    return QStringLiteral("%1 + %2").arg(whole + 1).arg(rest.toString());
}
// Moves a note by `steps` of the grid, across bar lines.
bool moveBy(Score* s, int id, int steps, const Frac& grid) {
    const Note* n = s->find(id);
    if (!n) return false;
    const Frac at = s->measureStart(n->measure) + n->offset + grid * Frac(steps);
    if (at < Frac()) return false;
    for (int m = 0; m < s->measures.size(); ++m) {
        const Frac start = s->measureStart(m);
        const Measure& meas = s->measures[m];
        const Frac len = Frac() < meas.length ? meas.length : meas.expected;
        if (!(at < start) && at < start + len) return setStart(s, id, m, at - start);
    }
    return false;
}
} // namespace

// ================================================================ the page
TranscribePage::TranscribePage()
    : Page("transcribe", "PDF Transcriber",
           "Printed piano music, from a PDF, read into MIDI and a shhh sheet. Everything is read on this computer.", 1320) {
    m_settings = Settings::load();
    m_undo = new QUndoStack(this);
    m_save.setSingleShot(true);
    m_save.setInterval(500);
    connect(&m_save, &QTimer::timeout, this, &TranscribePage::saveNow);
    m_clock.setInterval(500);
    connect(&m_clock, &QTimer::timeout, this, [this] {
        if (m_job && m_progressElapsed) m_progressElapsed->setText(QStringLiteral("%1:%2").arg(m_job->elapsedMs() / 60000)
                                                                     .arg((m_job->elapsedMs() / 1000) % 60, 2, 10, QLatin1Char('0')));
    });
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);

    m_views = {buildStart(), buildProgress(), buildReview()};
    for (QWidget* view : m_views) body()->addWidget(view);

    connect(&TranscriptionStore::instance(), &TranscriptionStore::changed, this, [this] { rebuildHistory(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { if (view() == View::Review) refreshConverted(); });
    connect(&m_preview, &Preview::positionChanged, this, [this](double s) { m_roll->setPlayhead(writtenAt(s)); });
    connect(&m_preview, &Preview::stopped, this, [this] {
        m_roll->setPlayhead(-1);
        m_listen->setText(QStringLiteral("Listen"));
        m_listen->setIconName("play");
    });
    connect(m_undo, &QUndoStack::indexChanged, this, [this] {
        m_undoButton->setEnabled(m_undo->canUndo());
        m_redoButton->setEnabled(m_undo->canRedo());
        m_undoButton->setToolTip(m_undo->canUndo() ? QStringLiteral("Undo: %1 (Ctrl+Z)").arg(m_undo->undoText()) : QStringLiteral("Nothing to undo"));
        m_redoButton->setToolTip(m_undo->canRedo() ? QStringLiteral("Redo: %1 (Ctrl+Y)").arg(m_undo->redoText()) : QStringLiteral("Nothing to redo"));
    });
    rebuildHistory();
    refreshEngine();
    showView(View::Start);
    finish();
}

TranscribePage::~TranscribePage() {
    m_preview.stop();
    saveNow();
}

void TranscribePage::activated() {
    refreshEngine();
    rebuildHistory();
}

TranscribePage::View TranscribePage::view() const { return m_view; }

void TranscribePage::showView(View v) {
    // Only the view shown takes room: the page is as tall as it is.
    m_view = v;
    for (int i = 0; i < m_views.size(); ++i) m_views[i]->setVisible(i == int(v));
    verticalScrollBar()->setValue(0);
}

// =============================================================== start view
QWidget* TranscribePage::buildStart() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    // When the recognizer isn't there: what to do about it.
    m_engineCard = new Card(QMargins(18, 16, 18, 16));
    {
        auto* h = new QHBoxLayout;
        h->setSpacing(14);
        h->addWidget(new IconTile("info", 36, 18), 0, Qt::AlignTop);
        auto* t = new QVBoxLayout;
        t->setSpacing(4);
        t->addWidget(label(QStringLiteral("The music recognizer isn't installed"), 14, QFont::DemiBold));
        m_engineText = label({}, 12, QFont::Normal, "2", true);
        t->addWidget(m_engineText);
        h->addLayout(t, 1);
        auto* choose = new Button(QStringLiteral("Choose Audiveris.exe…"), "folder");
        choose->setToolTip(QStringLiteral("If Audiveris is installed somewhere else, point shhh to its Audiveris.exe"));
        connect(choose, &QAbstractButton::clicked, this, [this] {
            const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose Audiveris.exe"), QString(), QStringLiteral("Audiveris (Audiveris.exe)"));
            if (path.isEmpty()) return;
            Paths::settings().setValue("transcribe/enginePath", path);
            refreshEngine();
            if (Engine::available()) toast(QStringLiteral("The music recognizer is ready"));
            else notifyError(QStringLiteral("That isn't a working Audiveris.exe"));
        });
        h->addWidget(choose, 0, Qt::AlignVCenter);
        m_engineCard->body()->addLayout(h);
    }
    v->addWidget(m_engineCard);

    // The PDF.
    auto* zone = new DropZone;
    m_dropZone = zone;
    {
        auto* z = new QVBoxLayout(zone);
        z->setContentsMargins(24, 28, 24, 24);
        z->setSpacing(8);
        z->addStretch(1);
        auto* tile = new IconTile("transcribe", 52, 26);
        z->addWidget(tile, 0, Qt::AlignHCenter);
        z->addSpacing(4);
        auto* t = label(QStringLiteral("Drop a PDF of piano sheet music here"), 17, QFont::DemiBold);
        t->setAlignment(Qt::AlignCenter);
        z->addWidget(t);
        auto* s = label(QStringLiteral("Printed or scanned, one page or many. The music is read note by note — both hands, chords, "
                                       "accidentals, rhythm and tempo — into MIDI you can check, correct and turn into a shhh sheet."),
                        12, QFont::Normal, "2", true);
        s->setAlignment(Qt::AlignCenter);
        s->setMaximumWidth(620);
        s->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto* line = new QHBoxLayout;
        line->addStretch(1);
        line->addWidget(s, 100);
        line->addStretch(1);
        z->addLayout(line);
        z->addSpacing(6);
        auto* choose = new Button(QStringLiteral("Choose PDF…"), "upload", Button::Primary);
        choose->setObjectName("transcribeChoosePdf");
        connect(choose, &QAbstractButton::clicked, this, &TranscribePage::choosePdf);
        z->addWidget(choose, 0, Qt::AlignHCenter);
        m_engineLine = label({}, 11, QFont::Normal, "3", true);
        m_engineLine->setAlignment(Qt::AlignCenter);
        z->addSpacing(4);
        z->addWidget(m_engineLine);
        z->addStretch(1);
    }
    v->addWidget(zone);

    v->addWidget(buildSettings());

    // Transcriptions made before.
    m_historyPanel = new ::Panel("history", QStringLiteral("Transcriptions"), QStringLiteral("Open one to check it, export it or make it a sheet"));
    auto* import = new Button(QStringLiteral("Import data…"), "download", Button::Ghost, true);
    import->setToolTip(QStringLiteral("Open transcription data saved from shhh (.shhhtranscription) to keep checking it"));
    connect(import, &QAbstractButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Import transcription data"),
                                                          QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                                          QStringLiteral("Transcription data (*.shhhtranscription)"));
        if (path.isEmpty()) return;
        QString err;
        if (!importDataFrom(path, &err)) notifyError(err);
    });
    m_historyPanel->addHeaderWidget(import);
    m_historyList = new QVBoxLayout;
    m_historyList->setSpacing(2);
    m_historyPanel->body()->addLayout(m_historyList);
    v->addWidget(m_historyPanel);
    v->addStretch(1);
    return w;
}

QWidget* TranscribePage::buildSettings() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    auto save = [this] { m_settings.save(); };

    // ---- Recognition
    auto* rec = new ::Panel("eye", QStringLiteral("Recognition"), QStringLiteral("How the pages are read"));
    rec->setObjectName("transcribeRecognition");
    {
        auto* detail = new Dropdown({"Auto", "Standard", "Fine"}, m_settings.detail == 400 ? "Fine" : m_settings.detail == 300 ? "Standard" : "Auto");
        detail->setDescriptions({"300 dpi for ordinary print; small print is read finer (up to 450 dpi), very large print coarser",
                                 "Always 300 dpi: what the recognizer is tuned for",
                                 "Always 400 dpi: for small print, a little slower"});
        connect(detail, &Dropdown::changed, this, [this, save](const QString& c) { m_settings.detail = c == "Fine" ? 400 : c == "Standard" ? 300 : 0; save(); });
        rec->body()->addWidget(new ControlRow(QStringLiteral("Reading detail"), QStringLiteral("How finely pages are drawn for the recognizer"), detail,
            Help{QStringLiteral("The resolution each page is drawn at before its music is read."),
                 QStringLiteral("Standard: 300 dots per inch, right for most printed music."),
                 QStringLiteral("Fine: 400 dots per inch, for small print — slower, and no better (sometimes worse) for ordinary print."),
                 QStringLiteral("Auto measures the staff lines and picks the resolution for you.")}));
        const int scansIndex = int(m_settings.scans);
        auto* scans = new Dropdown({"When needed", "Always", "Never"}, QStringList{"When needed", "Always", "Never"}.value(scansIndex));
        scans->setDescriptions({"Pages that look scanned or photographed are straightened and cleaned; clean digital pages are left as they are",
                                "Every page is straightened and cleaned",
                                "Pages are read exactly as they are"});
        connect(scans, &Dropdown::changed, this, [this, save, scans] { m_settings.scans = Settings::Scans(scans->currentIndex()); save(); });
        rec->body()->addWidget(new ControlRow(QStringLiteral("Scanned pages"), QStringLiteral("Straighten tilted pages, whiten dark edges, lift faint print, remove specks"), scans,
            Help{QStringLiteral("Scans often come out turned, gray, faint or specked; the recognizer reads them better cleaned up."),
                 QStringLiteral("Never: pages are read as they are."),
                 QStringLiteral("Always: every page is cleaned, even ones that don't need it."),
                 QStringLiteral("The original PDF is never changed: the cleaned pages are only for reading.")}));
        auto* pages = new QLineEdit(m_settings.pages);
        pages->setObjectName("transcribePages");
        pages->setPlaceholderText(QStringLiteral("All pages"));
        pages->setFixedWidth(180);
        pages->setToolTip(QStringLiteral("For example: 1-3, 5"));
        connect(pages, &QLineEdit::editingFinished, this, [this, save, pages] {
            QString err;
            const QString text = pages->text().trimmed();
            if (!text.isEmpty() && Settings::parsePages(text, 100000, &err).isEmpty()) {
                pages->setProperty("invalid", true);
                pages->style()->unpolish(pages);
                pages->style()->polish(pages);
                notifyWarning(err);
                return;
            }
            pages->setProperty("invalid", false);
            pages->style()->unpolish(pages);
            pages->style()->polish(pages);
            m_settings.pages = text;
            save();
        });
        rec->body()->addWidget(new ControlRow(QStringLiteral("Pages to read"), QStringLiteral("Leave empty for every page"), pages,
            Help{QStringLiteral("Only these pages are read: single pages and ranges, separated by commas (1-3, 5)."), {}, {},
                 QStringLiteral("Pages without music, like a cover, are left out by themselves.")}));
        auto* sens = new SegmentedControl({"Relaxed", "Normal", "Strict"}, m_settings.sensitivity);
        connect(sens, &SegmentedControl::changed, this, [this, save](int i) {
            m_settings.sensitivity = i;
            save();
            if (view() == View::Review) { validate(&m_score, m_settings.validateOptions()); scoreChanged(false); }
        });
        rec->body()->addWidget(new ControlRow(QStringLiteral("Review sensitivity"), QStringLiteral("How unsure a reading must be before it's marked for you to check"), sens,
            Help{QStringLiteral("Every note gets a confidence from how clearly it was seen and whether its measure adds up."),
                 QStringLiteral("Relaxed: only notes the recognizer clearly struggled with are marked."),
                 QStringLiteral("Strict: anything less than clear is marked — more to look at, less missed."), {}}));
    }
    v->addWidget(rec);

    // ---- Musical interpretation
    auto* mus = new ::Panel("piano", QStringLiteral("Musical interpretation"), QStringLiteral("How what's read becomes music: hands, chords, signs, tempo"));
    mus->setObjectName("transcribeInterpretation");
    {
        auto* grand = new Toggle(m_settings.grandStaff);
        connect(grand, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.grandStaff = on; save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Piano grand staff"), QStringLiteral("Two staves joined by a brace are one piano"), grand,
            Help{QStringLiteral("In piano music the upper staff is usually the right hand, the lower the left."),
                 QStringLiteral("Off: notes aren't divided into hands (one part)."),
                 QStringLiteral("On: each note keeps the hand of its staff, kept apart in the MIDI."), {}}));
        auto* split = new Dropdown({}, {});
        QStringList names;
        for (int m = 48; m <= 72; ++m) {
            QChar step;
            int alter = 0, octave = 0;
            spell(m, 0, &step, &alter, &octave);
            names << QStringLiteral("%1%2%3").arg(step).arg(alter > 0 ? QStringLiteral("♯") : QString()).arg(octave);
        }
        split->setOptions(names, names.value(m_settings.splitMidi - 48));
        split->setEnabled(m_settings.handsBySplit);
        auto* hands = new SegmentedControl({"By staff", "By pitch"}, m_settings.handsBySplit ? 1 : 0);
        connect(hands, &SegmentedControl::changed, this, [this, save, split](int i) { m_settings.handsBySplit = i == 1; split->setEnabled(i == 1); save(); });
        connect(split, &Dropdown::changed, this, [this, save, split] { m_settings.splitMidi = 48 + split->currentIndex(); save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Hands"), QStringLiteral("Which notes the right and the left hand play"), hands,
            Help{QStringLiteral("By staff: the upper staff is the right hand, the lower the left — as printed."),
                 {}, QStringLiteral("By pitch: notes from the split point up are the right hand, below it the left, whatever staff they're on."),
                 QStringLiteral("By pitch helps when one hand crosses onto the other staff.")}));
        mus->body()->addWidget(new ControlRow(QStringLiteral("Split point"), QStringLiteral("Where the hands divide, when they're divided by pitch"), split,
            Help{QStringLiteral("Notes from this one up go to the right hand, lower ones to the left."), QStringLiteral("Lower: more notes for the right hand."),
                 QStringLiteral("Higher: more notes for the left hand."), QStringLiteral("Only used when Hands is By pitch.")}));
        auto* chords = new SegmentedControl({"Every note", "Top note"}, m_settings.topNoteOnly ? 1 : 0);
        connect(chords, &SegmentedControl::changed, this, [this, save](int i) { m_settings.topNoteOnly = i == 1; save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Chords"), QStringLiteral("Keep every note of a chord, or only its top note (a melody)"), chords,
            Help{QStringLiteral("Notes struck together on a staff are a chord."), {}, QStringLiteral("Top note: only the highest note of each chord is kept — the melody, for simpler playing."),
                 QStringLiteral("Every note keeps the music as written.")}));
        auto* acc = new Toggle(m_settings.accidentalsLastMeasure);
        connect(acc, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.accidentalsLastMeasure = on; save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Accidentals last the measure"), QStringLiteral("A ♯, ♭ or ♮ holds for the same note until the bar line"), acc,
            Help{QStringLiteral("The rule of printed music: a sign before a note also changes the same note later in its measure."),
                 QStringLiteral("Off: a sign changes only the note it's printed before."),
                 QStringLiteral("On (as printed music means it): the sign holds until the bar line. The key signature always applies."), {}}));
        auto* tempo = new Toggle(m_settings.useScoreTempo);
        auto* bpm = new NumberField(20, 300, m_settings.defaultBpm, QStringLiteral(" bpm"), 1);
        connect(tempo, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.useScoreTempo = on; save(); });
        connect(bpm, &NumberField::valueChanged, this, [this, save](int value) { m_settings.defaultBpm = value; save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Tempo from the score"), QStringLiteral("Metronome marks (♩ = 72) and tempo words (Allegro, Andante…) on the page"), tempo,
            Help{QStringLiteral("Tempo marks printed on the page set the speed, and change it where they change. shhh reads them itself with "
                                "Windows' text recognition, and counts the note each mark shows: a quarter, a half, an eighth, dotted or not."),
                 QStringLiteral("Off: the tempo below is used throughout."), {},
                 QStringLiteral("You can correct the tempo while checking a transcription.")}));
        mus->body()->addWidget(new ControlRow(QStringLiteral("Tempo when none is given"), QStringLiteral("Quarter notes per minute, where the page has no tempo mark"), bpm,
            Help{QStringLiteral("The speed used where nothing on the page says how fast to play (bpm: quarter notes per minute)."),
                 QStringLiteral("Lower: slower."), QStringLiteral("Higher: faster."),
                 QStringLiteral("Also used where a printed mark couldn't be read — check the tempo while reviewing.")}));
        auto* sig = new Toggle(m_settings.useTimeSignatures);
        connect(sig, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.useTimeSignatures = on; save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Check measures by time signature"), QStringLiteral("A measure that doesn't add up to its time signature is marked to check"), sig,
            Help{QStringLiteral("Each measure should hold what its time signature says (3/4: three quarter notes)."),
                 QStringLiteral("Off: every measure is checked as 4/4 — for music with no time signature."), {}, {}}));
        auto* repeats = new Toggle(m_settings.repeats);
        connect(repeats, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.repeats = on; save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Play repeats"), QStringLiteral("Repeat signs and 1st/2nd endings are played as written"), repeats,
            Help{QStringLiteral("Music between repeat signs is played twice, the endings in turn."),
                 QStringLiteral("Off: everything is played once, straight through."), {}, {}}));
        auto* grace = new Toggle(m_settings.keepGrace);
        connect(grace, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.keepGrace = on; save(); });
        mus->body()->addWidget(new ControlRow(QStringLiteral("Grace notes"), QStringLiteral("Play the small ornamental notes, very short, before their note"), grace,
            Help{QStringLiteral("Grace notes are printed small and take no time of their own in the measure."),
                 QStringLiteral("Off: they're left out."), QStringLiteral("On: each is played as a 32nd note just before its main note."), {}}));
    }
    v->addWidget(mus);

    // ---- Output
    auto* out = new ::Panel("save", QStringLiteral("Output"), QStringLiteral("The MIDI file and the shhh sheet"));
    out->setObjectName("transcribeOutput");
    {
        auto* saveMidi = new Toggle(m_settings.saveMidi);
        connect(saveMidi, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.saveMidi = on; save(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Save a MIDI file"), QStringLiteral("Each transcription also as a .mid file, named after the piece"), saveMidi,
            Help{QStringLiteral("After reading, a copy of the MIDI is saved in the folder below."), QStringLiteral("Off: the MIDI stays with the transcription — export it from there when you want it."), {}, {}}));
        auto* folderRow = new QWidget;
        auto* fh = new QHBoxLayout(folderRow);
        fh->setContentsMargins(0, 0, 0, 0);
        fh->setSpacing(8);
        auto* folder = new ElidedLabel;
        folder->setMinimumWidth(160);
        folder->setMaximumWidth(320);
        folder->setFullText(QDir::toNativeSeparators(m_settings.midiFolderOrDefault()));
        auto* pick = new Button(QStringLiteral("Choose…"), "folder", Button::Secondary, true);
        connect(pick, &QAbstractButton::clicked, this, [this, save, folder] {
            const QString dir = QFileDialog::getExistingDirectory(window(), QStringLiteral("Where MIDI files are saved"), m_settings.midiFolderOrDefault());
            if (dir.isEmpty()) return;
            m_settings.midiFolder = dir;
            folder->setFullText(QDir::toNativeSeparators(dir));
            save();
        });
        fh->addWidget(folder);
        fh->addWidget(pick);
        out->body()->addWidget(new ControlRow(QStringLiteral("MIDI folder"), QStringLiteral("Where those files go"), folderRow,
            Help{QStringLiteral("The folder MIDI copies are saved in. A file there already is never replaced: a number is added instead."), {}, {}, {}}));
        auto* tracks = new SegmentedControl({"One per hand", "One track"}, m_settings.trackPerHand ? 0 : 1);
        connect(tracks, &SegmentedControl::changed, this, [this, save](int i) { m_settings.trackPerHand = i == 0; save(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("MIDI tracks"), QStringLiteral("The right and left hand as tracks of their own, or one piano track"), tracks,
            Help{QStringLiteral("How the hands are laid out in MIDI files."), {}, {},
                 QStringLiteral("One per hand lets a MIDI editor or player show, mute or practice each hand on its own.")}));
        auto* pedal = new Toggle(m_settings.pedal);
        connect(pedal, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.pedal = on; save(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Sustain pedal"), QStringLiteral("Pedal marks read on the page go into the MIDI"), pedal,
            Help{QStringLiteral("Ped. and its release, as the sustain pedal (controller 64)."), QStringLiteral("Off: no pedal; notes end when written."), {}, {}}));
        auto* range = new Dropdown({"Move by octaves", "Leave out"}, m_settings.foldOutOfRange ? "Move by octaves" : "Leave out");
        range->setDescriptions({"A note below C2 or above C7 moves by whole octaves until it fits", "A note outside C2–C7 isn't in the sheet"});
        connect(range, &Dropdown::changed, this, [this, save, range] { m_settings.foldOutOfRange = range->currentIndex() == 0; save(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Notes outside the keys"), QStringLiteral("shhh sheets play C2 to C7 (61 keys), as imported MIDI files do"), range,
            Help{QStringLiteral("A piano has 88 keys, a shhh sheet 61. Notes below C2 or above C7 can't be played as they are."),
                 {}, {}, QStringLiteral("The same rule as importing a MIDI file. The MIDI file itself keeps every note.")}));
        auto* transpose = new NumberField(-24, 24, m_settings.transpose, QStringLiteral(" semitones"), 1);
        connect(transpose, &NumberField::valueChanged, this, [this, save](int value) { m_settings.transpose = value; save(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Transpose the sheet"), QStringLiteral("Move the sheet up or down, as when importing a MIDI file"), transpose,
            Help{QStringLiteral("Every note of the shhh sheet moves by this many semitones (12 is an octave)."),
                 QStringLiteral("Down: lower."), QStringLiteral("Up: higher."), QStringLiteral("The MIDI file and the transcription aren't transposed.")}));
        auto* brackets = new BracketOptions(m_settings.brackets);
        connect(brackets, &BracketOptions::changed, this, [this, save](const Midi::Brackets& b) { m_settings.brackets = b; save(); });
        out->body()->addWidget(brackets);
        auto* name = new SegmentedControl({"Title on the page", "File name"}, m_settings.nameFromTitle ? 0 : 1);
        connect(name, &SegmentedControl::changed, this, [this, save](int i) { m_settings.nameFromTitle = i == 0; save(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Names"), QStringLiteral("What the sheet and the MIDI file are called"), name,
            Help{QStringLiteral("The title printed at the top of the music, or the PDF's file name."), {}, {},
                 QStringLiteral("Without a title on the page, the file name is used.")}));
    }
    v->addWidget(out);
    for (::Panel* p : {rec, mus, out}) p->setExpanded(false, false);
    return w;
}

void TranscribePage::refreshEngine() {
    QString why;
    const QString exe = Engine::locate(&why);
    m_engineCard->setVisible(exe.isEmpty());
    if (exe.isEmpty())
        m_engineText->setText(QStringLiteral("%1 shhh reads music with Audiveris, an open-source recognizer shipped with it in an "
                                             "“audiveris” folder beside shhh.exe. Reinstall shhh from its release zip to get it back.").arg(why));
    m_engineLine->setText(exe.isEmpty() ? QStringLiteral("Reading music needs the recognizer (see above)")
                                        : QStringLiteral("Read with Audiveris (open source) on this computer · nothing is sent anywhere"));
    if (auto* b = m_dropZone->findChild<Button*>("transcribeChoosePdf")) {
        b->setEnabled(!exe.isEmpty());
        b->setToolTip(exe.isEmpty() ? QStringLiteral("The music recognizer isn't installed") : QStringLiteral("A PDF of piano sheet music"));
    }
}

void TranscribePage::choosePdf() {
    const QString start = Paths::settings().value("transcribe/lastFolder", QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose a PDF of piano music"), start, QStringLiteral("PDF files (*.pdf)"));
    if (path.isEmpty()) return;
    Paths::settings().setValue("transcribe/lastFolder", QFileInfo(path).absolutePath());
    QString err;
    if (!startPdf(path, &err)) notifyError(err);
}

void TranscribePage::rebuildHistory() {
    if (!m_historyList) return;
    Library::clearLayout(m_historyList);
    const auto& all = TranscriptionStore::instance().all();
    m_historyPanel->setVisible(true);
    if (all.isEmpty()) {
        auto* empty = label(QStringLiteral("Nothing transcribed yet. Transcriptions you make are kept here, to open again, "
                                           "export or turn into sheets. The PDFs themselves aren't copied."), 12, QFont::Normal, "3", true);
        m_historyList->addWidget(empty);
        return;
    }
    for (const Record& r : all) {
        auto* row = new QWidget;
        row->setObjectName("transcriptionRow");
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(4, 8, 4, 8);
        h->setSpacing(12);
        h->addWidget(new IconTile(r.status == QLatin1String("failed") ? "x" : "transcribe", 34, 16));
        auto* t = new QVBoxLayout;
        t->setSpacing(2);
        auto* title = label(r.title.isEmpty() ? r.pdfName : r.title, 13, QFont::DemiBold, nullptr, true);
        t->addWidget(title);
        QStringList meta{r.pdfName};
        if (r.pdfPages) meta << QStringLiteral("%1 page%2").arg(r.pdfPages).arg(r.pdfPages == 1 ? "" : "s");
        meta << when(r.modified.isValid() ? r.modified : r.created);
        if (r.notes) meta << QStringLiteral("%1 notes").arg(r.notes);
        if (r.status == QLatin1String("failed") && !r.error.isEmpty()) meta << r.error;
        auto* sub = label(meta.join(QStringLiteral(" · ")), 12, QFont::Normal, "3", true);
        sub->setToolTip(QDir::toNativeSeparators(r.pdfPath));
        t->addWidget(sub);
        h->addLayout(t, 1);
        h->addWidget(new Tag(statusWord(r.status), statusTone(r.status)));
        const QString id = r.id;
        if (r.status == QLatin1String("failed")) {
            auto* again = new Button(QStringLiteral("Try again"), "refresh", Button::Secondary, true);
            again->setEnabled(QFileInfo::exists(r.pdfPath));
            again->setToolTip(again->isEnabled() ? QStringLiteral("Read the PDF again with the settings above") : QStringLiteral("The PDF isn't there anymore"));
            const QString pdf = r.pdfPath;
            connect(again, &QAbstractButton::clicked, this, [this, pdf, id] {
                QString err;
                if (startPdf(pdf, &err)) TranscriptionStore::instance().remove(id);
                else notifyError(err);
            });
            h->addWidget(again);
        } else {
            auto* open = new Button(QStringLiteral("Open"), "eye", Button::Secondary, true);
            connect(open, &QAbstractButton::clicked, this, [this, id] {
                QString err;
                if (!openRecord(id, &err)) notifyError(err);
            });
            h->addWidget(open);
        }
        auto* more = new IconButton("more", QStringLiteral("More"), 30, 16);
        const QString sheetId = r.sheetId;
        const bool hasMidi = QFileInfo::exists(TranscriptionStore::instance().midiPath(id));
        const QString title2 = r.title.isEmpty() ? QFileInfo(r.pdfName).completeBaseName() : r.title;
        connect(more, &QAbstractButton::clicked, this, [this, more, id, sheetId, hasMidi, title2] {
            Menu m(this);
            if (hasMidi)
                m.add(QStringLiteral("Export MIDI…"), "download", {}, [this, id, title2] {
                    QString path = QFileDialog::getSaveFileName(window(), QStringLiteral("Export MIDI"),
                                                                QDir(m_settings.midiFolderOrDefault()).filePath(title2 + QStringLiteral(".mid")),
                                                                QStringLiteral("MIDI files (*.mid)"));
                    if (path.isEmpty()) return;
                    QFile::remove(path);
                    if (QFile::copy(TranscriptionStore::instance().midiPath(id), path)) toast(QStringLiteral("MIDI saved"), "download");
                    else notifyError(QStringLiteral("The MIDI file couldn't be saved there"));
                });
            if (!sheetId.isEmpty() && SheetStore::instance().find(sheetId))
                m.add(QStringLiteral("Open its sheet"), "sheets", {}, [sheetId] { navigateTo("sheets"); emit Bus::instance().openSheet(sheetId); });
            m.add(QStringLiteral("Export transcription data…"), "save", {}, [this, id, title2] {
                const QString path = QFileDialog::getSaveFileName(window(), QStringLiteral("Export transcription data"),
                                                                  QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(title2 + QStringLiteral(".shhhtranscription")),
                                                                  QStringLiteral("Transcription data (*.shhhtranscription)"));
                if (path.isEmpty()) return;
                QSaveFile f(path);
                if (f.open(QIODevice::WriteOnly) && f.write(TranscriptionStore::instance().exportData(id)) > 0 && f.commit()) toast(QStringLiteral("Transcription data saved"), "save");
                else notifyError(QStringLiteral("It couldn't be saved there"));
            });
            m.addSeparator();
            m.add(QStringLiteral("Delete"), "trash", {}, [this, id, title2] {
                if (!Library::confirm(this, QStringLiteral("Delete transcription"), QStringLiteral("Delete “%1”?").arg(title2),
                                      QStringLiteral("Its notes, corrections and MIDI go. The PDF and any sheet made from it stay."), QStringLiteral("Delete")))
                    return;
                if (m_recordId == id) closeReview();
                TranscriptionStore::instance().remove(id);
            }, true);
            m.popupBelow(more, true);
        });
        h->addWidget(more);
        m_historyList->addWidget(row);
    }
}

// ============================================================ progress view
QWidget* TranscribePage::buildProgress() {
    auto* card = new Card(QMargins(24, 22, 24, 22), false, 14);
    auto* head = new QHBoxLayout;
    head->setSpacing(14);
    head->addWidget(new IconTile("transcribe", 40, 20), 0, Qt::AlignTop);
    auto* t = new QVBoxLayout;
    t->setSpacing(3);
    m_progressTitle = label({}, 17, QFont::DemiBold);
    m_progressSub = label({}, 12, QFont::Normal, "3", true);
    t->addWidget(m_progressTitle);
    t->addWidget(m_progressSub);
    head->addLayout(t, 1);
    m_progressElapsed = label(QStringLiteral("0:00"), 13, QFont::DemiBold, "2");
    m_progressElapsed->setToolTip(QStringLiteral("Time so far"));
    head->addWidget(m_progressElapsed, 0, Qt::AlignTop);
    card->body()->addLayout(head);
    auto* bar = new QHBoxLayout;
    bar->setSpacing(12);
    auto* line = new ProgressLine;
    m_progressBar = line;
    bar->addWidget(line, 1);
    m_progressPercent = label(QStringLiteral("0%"), 12, QFont::DemiBold, "2");
    m_progressPercent->setMinimumWidth(40);
    bar->addWidget(m_progressPercent);
    card->body()->addLayout(bar);
    card->body()->addSpacing(4);
    for (int i = 0; i < kStages; ++i) {
        auto* row = new StageRow(stageTitle(Stage(i)));
        row->setObjectName(QStringLiteral("stage%1").arg(i + 1));
        m_stageRows << row;
        card->body()->addWidget(row);
    }
    m_progressError = label({}, 13, QFont::Normal, nullptr, true);
    m_progressError->setObjectName("transcribeError");
    m_progressError->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_progressError->hide();
    card->body()->addWidget(m_progressError);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    m_back = new Button(QStringLiteral("Back"), "chevron-left", Button::Ghost);
    m_retry = new Button(QStringLiteral("Try again"), "refresh", Button::Primary);
    m_retry->setToolTip(QStringLiteral("From the stage that failed: what was finished isn't done again"));
    m_cancel = new Button(QStringLiteral("Cancel"), "x");
    m_cancel->setToolTip(QStringLiteral("Stop reading: nothing is kept"));
    buttons->addWidget(m_back);
    buttons->addWidget(m_retry);
    buttons->addWidget(m_cancel);
    card->body()->addLayout(buttons);
    connect(m_cancel, &QAbstractButton::clicked, this, [this] { if (m_job) m_job->cancel(); });
    connect(m_retry, &QAbstractButton::clicked, this, [this] {
        if (!m_job) return;
        QString err;
        if (m_job->retry(&err)) {
            m_progressError->hide();
            static_cast<ProgressLine*>(m_progressBar)->setFailed(false);
            m_clock.start();
            onJobChanged();
        } else {
            notifyError(err);
        }
    });
    connect(m_back, &QAbstractButton::clicked, this, [this] {
        if (m_job && m_job->running()) return;
        showView(View::Start);
        rebuildHistory();
    });
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->addWidget(card);
    v->addStretch(1);
    return w;
}

bool TranscribePage::startPdf(const QString& path, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (m_job && m_job->running()) return fail(QStringLiteral("A PDF is being read already — wait for it, or cancel it"));
    if (!QFileInfo(path).isFile()) return fail(QStringLiteral("%1 isn't there").arg(QFileInfo(path).fileName()));
    QString why;
    if (Engine::locate(&why).isEmpty()) return fail(why);
    saveNow();
    m_preview.stop();
    if (m_job) m_job->deleteLater();
    auto* job = new Job(this);
    QString err;
    if (!job->start(path, m_settings, &err)) { delete job; return fail(err); }
    m_job = job;
    connect(job, &Job::changed, this, &TranscribePage::onJobChanged);
    connect(job, &Job::finished, this, &TranscribePage::onJobFinished);
    m_progressTitle->setText(QStringLiteral("Reading “%1”").arg(QFileInfo(path).fileName()));
    m_progressSub->setText(QDir::toNativeSeparators(path));
    m_progressError->hide();
    static_cast<ProgressLine*>(m_progressBar)->setFailed(false);
    m_progressElapsed->setText(QStringLiteral("0:00"));
    m_clock.start();
    showView(View::Progress);
    onJobChanged();
    return true;
}

void TranscribePage::onJobChanged() {
    if (!m_job) return;
    for (int i = 0; i < kStages; ++i) {
        auto* row = static_cast<StageRow*>(m_stageRows[i]);
        QString detail = m_job->detail(Stage(i));
        if (Stage(i) == Stage::Convert && m_job->state(Stage::Convert) == StageState::Pending)
            detail = QStringLiteral("After you've checked the notes: Transcribe makes the shhh sheet");
        row->set(m_job->state(Stage(i)), detail);
    }
    const double p = m_job->progress();
    static_cast<ProgressLine*>(m_progressBar)->setValue(p);
    m_progressPercent->setText(QStringLiteral("%1%").arg(int(std::floor(p * 100))));
    const bool running = m_job->running();
    m_cancel->setVisible(running);
    m_retry->setVisible(!running && !m_job->succeeded());
    m_back->setVisible(!running);
    if (m_job->record().pdfPages > 0)
        m_progressSub->setText(QStringLiteral("%1 · %2 page%3").arg(QDir::toNativeSeparators(m_job->record().pdfPath)).arg(m_job->record().pdfPages)
                                   .arg(m_job->record().pdfPages == 1 ? "" : "s"));
}

void TranscribePage::onJobFinished(bool ok) {
    m_clock.stop();
    if (!m_job) return;
    onJobChanged();
    if (ok) {
        const Record r = m_job->record();
        loadScore(r, m_job->score());
        // What was read, and what wasn't sure: never a plain "done" when measures don't add up.
        QSet<int> measures;
        for (const Issue& i : m_score.issues) if (i.measure >= 0) measures.insert(i.measure);
        QStringList parts{QStringLiteral("Read %1 notes").arg(r.notes)};
        if (!r.meter.isEmpty()) parts << QStringLiteral("the time signature was misread (%1) and read again: %2").arg(r.meterRead, r.meter);
        if (!measures.isEmpty()) {
            parts << QStringLiteral("%1 measure%2 don't add up and %3 marked").arg(measures.size()).arg(measures.size() == 1 ? "" : "s")
                         .arg(measures.size() == 1 ? "is" : "are");
            notifyWarning(parts.join(QStringLiteral(" · ")));
        } else {
            toast(parts.join(QStringLiteral(" · ")) + QStringLiteral(". The ones to check are marked"), "transcribe");
        }
        if (m_check->automatic()) if (QString err; !checkNotes(&err)) m_check->setProblem(err);
        return;
    }
    if (m_job->error() == QLatin1String("Cancelled")) {
        showView(View::Start);
        toast(QStringLiteral("Cancelled. Nothing was kept"), "x");
        return;
    }
    static_cast<ProgressLine*>(m_progressBar)->setFailed(true);
    m_progressError->setText(QStringLiteral("<b>It couldn't be read.</b> %1").arg(m_job->error().toHtmlEscaped()));
    m_progressError->setTextFormat(Qt::RichText);
    m_progressError->show();
}

// ============================================================== review view
QWidget* TranscribePage::buildReview() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);

    // What it is, how it went, what to do with it.
    auto* top = new Card(QMargins(20, 16, 20, 16), false, 10);
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        auto* t = new QVBoxLayout;
        t->setSpacing(2);
        m_title = label({}, 18, QFont::DemiBold, nullptr, true);
        m_title->setObjectName("transcriptionTitle");
        m_meta = label({}, 12, QFont::Normal, "3", true);
        t->addWidget(m_title);
        t->addWidget(m_meta);
        row->addLayout(t, 1);
        auto* close = new Button(QStringLiteral("Close"), "x", Button::Ghost);
        close->setToolTip(QStringLiteral("Back to the start (corrections are saved)"));
        connect(close, &QAbstractButton::clicked, this, &TranscribePage::closeReview);
        row->addWidget(close, 0, Qt::AlignTop);
        top->body()->addLayout(row);
        auto* tags = new ChipFlow;
        tags->setSpacing(6, 6);
        m_tagNotes = new Tag({}, Tag::Neutral);
        m_tagSure = new Tag({}, Tag::Success, true);
        m_tagCheck = new Tag({}, Tag::Warning, true);
        m_tagDoubt = new Tag({}, Tag::Danger, true);
        m_tagSure->setToolTip(QStringLiteral("Read clearly"));
        m_tagCheck->setToolTip(QStringLiteral("Worth a look: outlined in amber"));
        m_tagDoubt->setToolTip(QStringLiteral("Probably wrong somewhere: outlined in red"));
        for (Tag* tag : {m_tagNotes, m_tagSure, m_tagCheck, m_tagDoubt}) tags->add(tag);
        m_deleteDoubtful = new Button(QStringLiteral("Delete doubtful"), "trash", Button::Ghost, true);
        m_deleteDoubtful->setObjectName("transcribeDeleteDoubtful");
        connect(m_deleteDoubtful, &QAbstractButton::clicked, this, &TranscribePage::deleteDoubtful);
        tags->add(m_deleteDoubtful);
        m_listen = new Button(QStringLiteral("Listen"), "play");
        m_listen->setObjectName("transcribeListen");
        m_listen->setToolTip(QStringLiteral("Hear it through Windows' MIDI synthesizer — from the selected note, if one is selected"));
        connect(m_listen, &QAbstractButton::clicked, this, [this] { listen(!listening()); });
        m_reread = new Button(QStringLiteral("Read again"), "refresh");
        m_reread->setToolTip(QStringLiteral("Apply the Musical interpretation settings (hands, chords, tempo…) to what was recognized, "
                                            "without recognizing the pages again. Your corrections are replaced — Undo brings them back."));
        connect(m_reread, &QAbstractButton::clicked, this, [this] {
            QString err;
            if (!reread(&err)) notifyError(err);
            else toast(QStringLiteral("Read again with the current settings"), "refresh");
        });
        auto* exportButton = new Button(QStringLiteral("Export"), "download");
        connect(exportButton, &QAbstractButton::clicked, this, [this, exportButton] {
            Menu m(this);
            const QString base = nameFor(m_score, m_record, m_settings);
            m.add(QStringLiteral("MIDI file…"), "sound", {}, [this, base] {
                const QString path = QFileDialog::getSaveFileName(window(), QStringLiteral("Export MIDI"), QDir(m_settings.midiFolderOrDefault()).filePath(base + QStringLiteral(".mid")),
                                                                  QStringLiteral("MIDI files (*.mid)"));
                if (path.isEmpty()) return;
                QString err;
                if (exportMidiTo(path, &err)) toast(QStringLiteral("MIDI saved: %1").arg(QFileInfo(path).fileName()), "download");
                else notifyError(err);
            });
            m.add(QStringLiteral("Transcription data…"), "save", {}, [this, base] {
                const QString path = QFileDialog::getSaveFileName(window(), QStringLiteral("Export transcription data"),
                                                                  QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(base + QStringLiteral(".shhhtranscription")),
                                                                  QStringLiteral("Transcription data (*.shhhtranscription)"));
                if (path.isEmpty()) return;
                QString err;
                if (exportDataTo(path, &err)) toast(QStringLiteral("Transcription data saved"), "save");
                else notifyError(err);
            });
            m.popupBelow(exportButton);
        });
        m_convert = new Button(QStringLiteral("Transcribe"), "sheets", Button::Primary);
        m_convert->setObjectName("transcribeConvert");
        m_convert->setToolTip(QStringLiteral("Make it a shhh sheet, through shhh's MIDI import: the same timing, key mapping and range as importing a .mid file"));
        connect(m_convert, &QAbstractButton::clicked, this, [this] {
            const SheetEntry* existing = m_record.sheetId.isEmpty() ? nullptr : SheetStore::instance().find(m_record.sheetId);
            auto run = [this](bool replace) {
                const SheetConversion c = convertNow(replace);
                if (!c.ok) { notifyError(c.error); return; }
                QString extra;
                if (c.folded) extra = QStringLiteral(" · %1 moved by octaves to fit").arg(c.folded);
                if (c.dropped) extra += QStringLiteral(" · %1 outside the keys left out").arg(c.dropped);
                toast(QStringLiteral("%1 “%2”%3").arg(c.replaced ? QStringLiteral("Updated") : QStringLiteral("Saved as sheet"), c.name, extra), "sheets");
            };
            if (!existing) { run(false); return; }
            Menu m(this);
            m.addChoice(QStringLiteral("Update “%1”").arg(existing->name), QStringLiteral("Its notes become these (a version of it is kept)"), false, [run] { run(true); });
            m.addChoice(QStringLiteral("Make a new sheet"), QStringLiteral("“%1” stays as it is").arg(existing->name), false, [run] { run(false); });
            m.popupBelow(m_convert, true);
        });
        top->body()->addWidget(tags);
        // The actions, from the left like everything else on the page.
        auto* actions = new QHBoxLayout;
        actions->setSpacing(8);
        actions->addWidget(m_listen);
        actions->addWidget(m_reread);
        actions->addWidget(exportButton);
        actions->addWidget(m_convert);
        actions->addStretch(1);
        top->body()->addLayout(actions);
    }
    v->addWidget(top);

    // After conversion: where the sheet is.
    m_converted = new Card(QMargins(18, 12, 18, 12), false, 8);
    m_converted->setObjectName("transcribeConverted");
    {
        // Where it is, and what to do with it beside that (under it in a narrow window).
        auto* row = new ResponsiveRow(800, 10);
        auto* said = new QWidget;
        auto* sh = new QHBoxLayout(said);
        sh->setContentsMargins(0, 0, 0, 0);
        sh->setSpacing(10);
        sh->addWidget(new IconTile("check", 30, 16));
        m_convertedText = label({}, 13, QFont::Normal, nullptr, true);
        sh->addWidget(m_convertedText, 1);
        row->box()->addWidget(said, 1);
        auto* open = new QWidget;
        auto* oh = new QHBoxLayout(open);
        oh->setContentsMargins(0, 0, 0, 0);
        oh->setSpacing(10);
        auto* play = new Button(QStringLiteral("Play in Autoplayer"), "play", Button::Secondary, true);
        auto* viewer = new Button(QStringLiteral("Visual Viewer"), "eye", Button::Secondary, true);
        auto* sheets = new Button(QStringLiteral("Open in Sheets"), "sheets", Button::Secondary, true);
        play->setToolTip(QStringLiteral("Load the sheet into the Autoplayer"));
        viewer->setToolTip(QStringLiteral("See and edit its notes in the Visual Viewer"));
        sheets->setToolTip(QStringLiteral("Open it in the Sheet Editor"));
        connect(play, &QAbstractButton::clicked, this, [this] { Library::loadIntoAutoplayer(m_record.sheetId, this); });
        connect(viewer, &QAbstractButton::clicked, this, [this] { if (Library::loadIntoAutoplayer(m_record.sheetId, this, false)) navigateTo("viewer"); });
        connect(sheets, &QAbstractButton::clicked, this, [this] { const QString id = m_record.sheetId; navigateTo("sheets"); emit Bus::instance().openSheet(id); });
        oh->addWidget(play);
        oh->addWidget(viewer);
        oh->addWidget(sheets);
        oh->addStretch(1);
        row->box()->addWidget(open);
        m_converted->body()->addWidget(row);
    }
    v->addWidget(m_converted);

    // The page and the note: side by side when there's room, else one above the other.
    auto* middle = new ResponsiveRow(980, 14);
    auto* pageCard = new Card(QMargins(14, 12, 14, 12), false, 8);
    {
        auto* head = new QHBoxLayout;
        head->addWidget(label(QStringLiteral("The original page"), 13, QFont::DemiBold));
        m_pdfNote = label({}, 12, QFont::Normal, "3");
        head->addWidget(m_pdfNote, 1);
        m_locate = new Button(QStringLiteral("Locate PDF…"), "folder", Button::Secondary, true);
        m_locate->setToolTip(QStringLiteral("The PDF moved: show shhh where it is now"));
        connect(m_locate, &QAbstractButton::clicked, this, [this] {
            const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Where is %1?").arg(m_record.pdfName), QString(), QStringLiteral("PDF files (*.pdf)"));
            if (path.isEmpty()) return;
            QString err;
            if (!locatePdf(path, &err)) notifyError(err);
        });
        head->addWidget(m_locate);
        pageCard->body()->addLayout(head);
        m_pdf = new PdfPageView;
        m_pdf->setObjectName("transcribePdf");
        // At least this tall, and taller when the note panel beside it is (the page scrolls inside).
        m_pdf->setMinimumHeight(720);
        m_pdf->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        pageCard->body()->addWidget(m_pdf, 1);
        connect(m_pdf, &PdfPageView::markClicked, this, [this](int id) { selectNote(id); });
    }
    middle->box()->addWidget(pageCard, 3);

    auto* sideWidget = new QWidget;
    sideWidget->setMinimumWidth(320);
    sideWidget->setMaximumWidth(380);
    connect(middle, &ResponsiveRow::directionChanged, sideWidget, [sideWidget, middle, w](bool horizontal) {
        sideWidget->setMaximumWidth(horizontal ? 380 : QWIDGETSIZE_MAX);
        // The row turns while it's being laid out: lay the view out again afterwards, at the
        // height it has now (side by side is shorter than stacked).
        QTimer::singleShot(0, middle, [middle, w] {
            middle->updateGeometry();
            w->layout()->invalidate();
            w->updateGeometry();
        });
    });
    auto* side = new QVBoxLayout(sideWidget);
    side->setContentsMargins(0, 0, 0, 0);
    side->setSpacing(14);
    // The selected note, and what can be changed about it.
    auto* noteCard = new Card(QMargins(16, 14, 16, 14), false, 10);
    {
        m_inspector = new QStackedWidget;
        // Nothing selected.
        auto* none = new QWidget;
        auto* nv = new QVBoxLayout(none);
        nv->setContentsMargins(0, 0, 0, 0);
        nv->setSpacing(8);
        nv->addWidget(label(QStringLiteral("Check the notes"), 14, QFont::DemiBold));
        nv->addWidget(label(QStringLiteral("Click a note on the page or on the timeline below to see what was read and correct it. "
                                           "Amber notes are worth a look; red ones are probably wrong."), 12, QFont::Normal, "2", true));
        m_toCheck = label({}, 12, QFont::DemiBold, "2");
        nv->addWidget(m_toCheck);
        auto* next = new Button(QStringLiteral("Next to check"), "chevron-right", Button::Primary, true);
        next->setObjectName("transcribeNextToCheck");
        connect(next, &QAbstractButton::clicked, this, &TranscribePage::selectNextToCheck);
        nv->addWidget(next, 0, Qt::AlignLeft);
        nv->addStretch(1);
        m_inspector->addWidget(none);
        // A note.
        auto* one = new QWidget;
        auto* ov = new QVBoxLayout(one);
        ov->setContentsMargins(0, 0, 0, 0);
        ov->setSpacing(8);
        auto* head = new QHBoxLayout;
        m_noteTitle = label({}, 18, QFont::DemiBold);
        m_noteTitle->setObjectName("noteTitle");
        head->addWidget(m_noteTitle);
        head->addStretch(1);
        m_noteTag = new Tag({}, Tag::Neutral, true);
        head->addWidget(m_noteTag);
        ov->addLayout(head);
        m_noteWhere = label({}, 12, QFont::Normal, "2", true);
        ov->addWidget(m_noteWhere);
        m_noteDoubts = label({}, 12, QFont::Normal, nullptr, true);
        m_noteDoubts->setTextFormat(Qt::RichText);
        ov->addWidget(m_noteDoubts);
        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(8);
        int r = 0;
        auto rowLabel = [&](const QString& s) { grid->addWidget(label(s, 12, QFont::Normal, "2"), r, 0); };
        auto stepButtons = [this](const QString& downTip, const QString& upTip, std::function<void(int)> fn) {
            auto* box = new QWidget;
            auto* h = new QHBoxLayout(box);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(4);
            auto* down = new IconButton("minus", downTip, 30, 14);
            auto* up = new IconButton("plus", upTip, 30, 14);
            connect(down, &QAbstractButton::clicked, this, [fn] { fn(-1); });
            connect(up, &QAbstractButton::clicked, this, [fn] { fn(1); });
            h->addWidget(down);
            h->addWidget(up);
            h->addStretch(1);
            return box;
        };
        rowLabel(QStringLiteral("Pitch"));
        grid->addWidget(stepButtons(QStringLiteral("A semitone lower (↓)"), QStringLiteral("A semitone higher (↑)"), [this](int d) {
            const int id = m_selected;
            const Note* n = m_score.find(id);
            if (n) edit(QStringLiteral("Change pitch"), [id, d, midi = n->midi](Score* s) { return setPitch(s, id, midi + d); });
        }), r++, 1);
        rowLabel(QStringLiteral("Octave"));
        grid->addWidget(stepButtons(QStringLiteral("An octave lower (Shift+↓)"), QStringLiteral("An octave higher (Shift+↑)"), [this](int d) {
            const int id = m_selected;
            edit(QStringLiteral("Change octave"), [id, d](Score* s) { return moveOctave(s, id, d); });
        }), r++, 1);
        rowLabel(QStringLiteral("Sign"));
        m_noteSign = new SegmentedControl({"♭♭", "♭", "♮", "♯", "♯♯"}, 2);
        m_noteSign->setToolTip(QStringLiteral("The sign before the note. As in print, it holds for the same note later in the measure"));
        connect(m_noteSign, &SegmentedControl::changed, this, [this](int i) {
            if (m_building) return;
            const int id = m_selected;
            edit(QStringLiteral("Change sign"), [id, i](Score* s) { return setAlteration(s, id, i - 2); });
        });
        grid->addWidget(m_noteSign, r++, 1);
        rowLabel(QStringLiteral("Length"));
        QStringList names;
        for (const Length& l : lengths()) names << QString::fromLatin1(l.name);
        m_noteLength = new Dropdown(names, QStringLiteral("Quarter"));
        connect(m_noteLength, &Dropdown::changed, this, [this](const QString& name) {
            if (m_building) return;
            const int id = m_selected;
            for (const Length& l : lengths())
                if (name == QLatin1String(l.name)) { edit(QStringLiteral("Change length"), [id, q = l.q](Score* s) { return setDuration(s, id, q); }); break; }
        });
        grid->addWidget(m_noteLength, r++, 1);
        rowLabel(QStringLiteral("Timing"));
        grid->addWidget(stepButtons(QStringLiteral("Earlier, by the timeline's grid (←)"), QStringLiteral("Later, by the timeline's grid (→)"), [this](int d) {
            const int id = m_selected;
            const Frac g = m_roll->grid();
            edit(QStringLiteral("Move note"), [id, d, g](Score* s) { return moveBy(s, id, d, g); });
        }), r++, 1);
        rowLabel(QStringLiteral("Staff"));
        m_noteStaff = new SegmentedControl({"Upper", "Lower"}, 0);
        m_noteStaff->setToolTip(QStringLiteral("The staff it belongs to; its hand follows (upper: right, lower: left)"));
        connect(m_noteStaff, &SegmentedControl::changed, this, [this](int i) {
            if (m_building) return;
            const int id = m_selected;
            edit(QStringLiteral("Change staff"), [id, i](Score* s) { return setStaff(s, id, i + 1); });
        });
        grid->addWidget(m_noteStaff, r++, 1);
        rowLabel(QStringLiteral("Hand"));
        m_noteHand = new SegmentedControl({"Right", "Left"}, 0);
        m_noteHand->setToolTip(QStringLiteral("Which hand plays it (its MIDI track)"));
        connect(m_noteHand, &SegmentedControl::changed, this, [this](int i) {
            if (m_building) return;
            const int id = m_selected;
            edit(QStringLiteral("Change hand"), [id, i](Score* s) { return setHand(s, id, i == 0 ? Hand::Right : Hand::Left); });
        });
        grid->addWidget(m_noteHand, r++, 1);
        grid->setColumnStretch(1, 1);
        ov->addLayout(grid);
        auto* actions = new QHBoxLayout;
        actions->setSpacing(6);
        m_noteOk = new Button(QStringLiteral("Looks right"), "check", Button::Secondary, true);
        m_noteOk->setToolTip(QStringLiteral("Mark it as checked: it no longer counts as unsure"));
        connect(m_noteOk, &QAbstractButton::clicked, this, [this] {
            const int id = m_selected;
            if (edit(QStringLiteral("Mark as checked"), [id](Score* s) {
                    Note* n = s->find(id);
                    if (!n || n->edited || n->added) return false;
                    n->edited = true;
                    return true;
                }))
                selectNextToCheck();
        });
        auto* nextCheck = new Button(QStringLiteral("Next"), "chevron-right", Button::Ghost, true);
        nextCheck->setToolTip(QStringLiteral("The next note to check"));
        connect(nextCheck, &QAbstractButton::clicked, this, &TranscribePage::selectNextToCheck);
        auto* remove = new Button(QStringLiteral("Delete"), "trash", Button::Danger, true);
        remove->setToolTip(QStringLiteral("Remove this note (Delete)"));
        connect(remove, &QAbstractButton::clicked, this, [this] {
            const int id = m_selected;
            const int i = m_score.indexOf(id);
            const int nextId = i >= 0 && i + 1 < m_score.notes.size() ? m_score.notes[i + 1].id : 0;
            if (edit(QStringLiteral("Delete note"), [id](Score* s) { return removeNote(s, id); })) selectNote(nextId);
        });
        actions->addWidget(m_noteOk);
        actions->addWidget(nextCheck);
        actions->addStretch(1);
        actions->addWidget(remove);
        ov->addLayout(actions);
        ov->addStretch(1);
        m_inspector->addWidget(one);
        noteCard->body()->addWidget(m_inspector);
    }
    side->addWidget(noteCard);
    // Measures that don't add up, and other things found.
    auto* issuesCard = new Card(QMargins(16, 14, 16, 14), false, 8);
    issuesCard->body()->addWidget(label(QStringLiteral("Found while checking"), 14, QFont::DemiBold));
    m_issues = new QVBoxLayout;
    m_issues->setSpacing(4);
    issuesCard->body()->addLayout(m_issues);
    side->addWidget(issuesCard);
    // Tempo.
    auto* tempoCard = new Card(QMargins(16, 14, 16, 14), false, 8);
    tempoCard->body()->addWidget(label(QStringLiteral("Tempo"), 14, QFont::DemiBold));
    m_tempos = new QVBoxLayout;
    m_tempos->setSpacing(6);
    tempoCard->body()->addLayout(m_tempos);
    side->addWidget(tempoCard);
    side->addStretch(1);
    middle->box()->addWidget(sideWidget, 0);
    v->addWidget(middle);

    // A second look at the notes, against the page and the rest of the piece.
    m_check = new CheckPanel(QStringLiteral("pdf"),
        QStringLiteral("Compares the notes with what the reading left unused: note heads that didn't fit, what's printed in one column, the dot or triplet that "
                       "makes a measure add up, and the same passage elsewhere in the piece. It only suggests; you decide."));
    m_check->setAutomatic(Paths::settings().value("transcribe/autoCheck", false).toBool());
    connect(m_check, &CheckPanel::automaticChanged, this, [](bool on) { Paths::settings().setValue("transcribe/autoCheck", on); });
    connect(m_check, &CheckPanel::check, this, [this] { QString err; if (!checkNotes(&err)) m_check->setProblem(err); });
    connect(m_check, &CheckPanel::cancel, this, [this] { forgetCheck(); });
    connect(m_check, &CheckPanel::lookAt, this, &TranscribePage::showFinding);
    connect(m_check, &CheckPanel::apply, this, [this](int id) { applyFindings({id}); });
    connect(m_check, &CheckPanel::skip, this, [this](int id) { m_skipped.insert(id); m_spot = {}; refreshMarks(); refreshFindings(); });
    connect(m_check, &CheckPanel::applyLikely, this, [this] {
        QList<int> ids;
        for (const Finding& f : findings()) if (f.likely()) ids << f.id;
        const int count = int(ids.size());
        if (applyFindings(ids)) toast(QStringLiteral("Applied %1 suggestion%2. Undo brings the notes back").arg(count).arg(count == 1 ? "" : "s"), "check");
    });
    v->addWidget(m_check);

    // The timeline.
    auto* rollCard = new Card(QMargins(14, 12, 14, 12), false, 8);
    QLabel* legend = nullptr;
    {
        auto* bar = new EndsRow;
        auto* head = bar->left();
        head->addWidget(label(QStringLiteral("Notes"), 13, QFont::DemiBold));
        legend = label(QStringLiteral("<span style='color:%1'>■</span> right hand &nbsp; <span style='color:%2'>■</span> left hand &nbsp; "
                                            "<span style='color:%3'>▢</span> check &nbsp; <span style='color:%4'>▢</span> doubtful &nbsp; "
                                            "· dot: checked or added by you")
                                 .arg(ScoreRoll::handColor(Hand::Right).name(), ScoreRoll::handColor(Hand::Left).name(),
                                      Theme::p().warning.name(), Theme::p().danger.name()),
                             12, QFont::Normal, "3", true);
        legend->setTextFormat(Qt::RichText);
        head = bar->right();
        head->addWidget(label(QStringLiteral("Grid"), 12, QFont::Normal, "2"));
        m_grid = new Dropdown({"1/32", "1/16", "1/8", "1/4", "Triplet 1/8"}, "1/16");
        m_grid->setToolTip(QStringLiteral("The steps notes move by and are added on"));
        connect(m_grid, &Dropdown::changed, this, [this](const QString& g) {
            static const QHash<QString, Frac> q = {{"1/32", Frac(1, 8)}, {"1/16", Frac(1, 4)}, {"1/8", Frac(1, 2)}, {"1/4", Frac(1)}, {"Triplet 1/8", Frac(1, 3)}};
            m_roll->setGrid(q.value(g, Frac(1, 4)));
        });
        head->addWidget(m_grid);
        head->addSpacing(6);
        head->addWidget(label(QStringLiteral("Add notes"), 12, QFont::Normal, "2"));
        m_addMode = new Toggle(false);
        m_addMode->setToolTip(QStringLiteral("On: click an empty spot on the timeline to add a quarter note there"));
        connect(m_addMode, &QAbstractButton::toggled, this, [this](bool on) { m_roll->setAddMode(on); });
        head->addWidget(m_addMode);
        head->addSpacing(6);
        m_undoButton = new IconButton("undo", QStringLiteral("Nothing to undo"), 30, 16);
        m_redoButton = new IconButton("redo", QStringLiteral("Nothing to redo"), 30, 16);
        m_redoButton->setObjectName("transcribeRedo");
        m_undoButton->setEnabled(false);
        m_redoButton->setEnabled(false);
        connect(m_undoButton, &QAbstractButton::clicked, this, &TranscribePage::undo);
        connect(m_redoButton, &QAbstractButton::clicked, this, &TranscribePage::redo);
        head->addWidget(m_undoButton);
        head->addWidget(m_redoButton);
        rollCard->body()->addWidget(bar);
        m_roll = new ScoreRoll;
        m_roll->setObjectName("transcribeRoll");
        m_roll->setMinimumHeight(300);
        m_roll->setScore(&m_score);
        rollCard->body()->addWidget(m_roll);
        rollCard->body()->addWidget(legend);
        connect(m_roll, &ScoreRoll::noteClicked, this, [this](int id) { selectNote(id); });
        connect(m_roll, &ScoreRoll::addRequested, this, [this](int measure, const Frac& offset, int midi) {
            int added = 0;
            const int staff = midi >= 60 ? 1 : 2;
            if (edit(QStringLiteral("Add note"), [&](Score* s) { added = addNote(s, measure, offset, midi, Frac(1), staff); return added != 0; }))
                selectNote(added);
        });
        connect(m_roll, &ScoreRoll::editRequested, this, [this](const QString& kind, int amount) {
            const int id = m_selected;
            const Note* n = m_score.find(id);
            if (!n) return;
            const Frac g = m_roll->grid();
            if (kind == QLatin1String("pitch")) edit(QStringLiteral("Change pitch"), [id, midi = n->midi + amount](Score* s) { return setPitch(s, id, midi); });
            else if (kind == QLatin1String("octave")) edit(QStringLiteral("Change octave"), [id, amount](Score* s) { return moveOctave(s, id, amount); });
            else if (kind == QLatin1String("move")) edit(QStringLiteral("Move note"), [id, amount, g](Score* s) { return moveBy(s, id, amount, g); });
            else if (kind == QLatin1String("length")) {
                const Frac len = n->duration + g * Frac(amount);
                edit(QStringLiteral("Change length"), [id, len](Score* s) { return setDuration(s, id, len); });
            } else if (kind == QLatin1String("delete")) {
                const int i = m_score.indexOf(id);
                const int nextId = i >= 0 && i + 1 < m_score.notes.size() ? m_score.notes[i + 1].id : 0;
                if (edit(QStringLiteral("Delete note"), [id](Score* s) { return removeNote(s, id); })) selectNote(nextId);
            }
        });
    }
    v->addWidget(rollCard);

    auto* undo = new QShortcut(QKeySequence::Undo, w, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(undo, &QShortcut::activated, this, &TranscribePage::undo);
    auto* redo = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Y")), w, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(redo, &QShortcut::activated, this, &TranscribePage::redo);
    auto* redo2 = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Z")), w, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(redo2, &QShortcut::activated, this, &TranscribePage::redo);
    return w;
}

bool TranscribePage::openRecord(const QString& id, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    const Record* r = TranscriptionStore::instance().find(id);
    if (!r) return fail(QStringLiteral("That transcription isn't in the history anymore"));
    if (r->status == QLatin1String("failed")) return fail(QStringLiteral("It wasn't read: %1").arg(r->error));
    Score s;
    QString err;
    if (!TranscriptionStore::instance().loadScore(id, &s, &err)) return fail(err.isEmpty() ? QStringLiteral("Its notes couldn't be read") : err);
    saveNow();
    loadScore(*r, s);
    return true;
}

void TranscribePage::loadScore(const Record& record, const Score& score) {
    m_preview.stop();
    m_record = record;
    m_recordId = record.id;
    m_score = score;
    validate(&m_score, m_settings.validateOptions());
    m_undo->clear();
    m_dirty = false;
    m_selected = 0;
    m_addMode->setChecked(false);
    m_roll->setScore(&m_score);
    m_roll->setSelected(0, false);
    forgetCheck();
    openPdfFor(record);
    showView(View::Review);
    refreshReview();
}

void TranscribePage::closeReview() {
    saveNow();
    m_preview.stop();
    m_pdf->closePdf();
    m_recordId.clear();
    m_record = Record{};
    m_score = Score{};
    forgetCheck();
    m_roll->refresh();
    m_undo->clear();
    showView(View::Start);
    rebuildHistory();
}

void TranscribePage::openPdfFor(const Record& record) {
    QString err;
    const bool there = QFileInfo::exists(record.pdfPath);
    if (there && m_pdf->openPdf(record.pdfPath, &err)) {
        m_locate->hide();
        m_pdfNote->setText(QStringLiteral("· %1").arg(record.pdfName));
        return;
    }
    m_pdf->closePdf();
    m_pdf->setMessage(there ? QStringLiteral("The PDF couldn't be shown: %1").arg(err)
                            : QStringLiteral("The PDF isn't at %1 anymore.\nIf it moved, Locate PDF shows shhh where it is. The notes are all here either way.")
                                  .arg(QDir::toNativeSeparators(record.pdfPath)));
    m_locate->setVisible(!there || record.pdfPath.isEmpty());
    m_pdfNote->setText(QStringLiteral("· %1").arg(record.pdfName));
}

bool TranscribePage::locatePdf(const QString& path, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (m_recordId.isEmpty()) return fail(QStringLiteral("No transcription is open"));
    if (!m_record.pdfHash.isEmpty() && sha256Of(path) != m_record.pdfHash)
        return fail(QStringLiteral("That isn't the same PDF (its contents differ from “%1”)").arg(m_record.pdfName));
    m_record.pdfPath = QFileInfo(path).absoluteFilePath();
    m_record.pdfName = QFileInfo(path).fileName();
    TranscriptionStore::instance().put(m_record);
    openPdfFor(m_record);
    refreshMarks();
    return true;
}

void TranscribePage::selectNote(int noteId) {
    if (noteId && !m_score.find(noteId)) noteId = 0;
    m_selected = noteId;
    m_roll->setSelected(noteId);
    m_pdf->setSelected(noteId);
    refreshInspector();
}

void TranscribePage::selectNextToCheck() {
    if (m_score.notes.isEmpty()) return;
    const int start = m_selected ? m_score.indexOf(m_selected) : -1;
    const int n = int(m_score.notes.size());
    for (int k = 1; k <= n; ++k) {
        const Note& note = m_score.notes[(start + k + n) % n];
        if (note.confidence != Confidence::High) { selectNote(note.id); return; }
    }
    toast(QStringLiteral("Nothing left to check"), "check");
}

// Every note still marked doubtful (outlined in red, not checked, changed or added by you) goes,
// after you confirm — one step Undo brings back. Nothing else changes.
void TranscribePage::deleteDoubtful() {
    int doubtful = 0, checked = 0;
    for (const Note& n : m_score.notes) {
        if (n.confidence != Confidence::Low) continue;
        if (!n.edited && !n.added) ++doubtful; else ++checked;
    }
    if (!doubtful) return;
    if (!Library::confirm(this, QStringLiteral("Delete doubtful notes"),
                          QStringLiteral("Delete the %1 doubtful note%2?").arg(doubtful).arg(doubtful == 1 ? "" : "s"),
                          QStringLiteral("Only notes marked doubtful (red) go%1. Undo brings them back.")
                              .arg(checked ? QStringLiteral("; the %1 you checked, changed or added stay").arg(checked) : QString()),
                          QStringLiteral("Delete them")))
        return;
    const int before = int(m_score.notes.size());
    if (!edit(QStringLiteral("Delete doubtful notes"), [](Score* s) {
            return s->notes.removeIf([](const Note& n) { return n.confidence == Confidence::Low && !n.edited && !n.added; }) > 0;
        }))
        return;
    const int gone = before - int(m_score.notes.size());
    toast(QStringLiteral("Deleted %1 doubtful note%2").arg(gone).arg(gone == 1 ? "" : "s"), "trash");
}

// ---------------------------------------------------------------- Advanced Auto-Check
bool TranscribePage::checkNotes(QString* error) {
    if (m_recordId.isEmpty() || m_score.notes.isEmpty()) { if (error) *error = QStringLiteral("There are no notes to check"); return false; }
    forgetCheck();
    m_check->setChecking(0.1);
    const int run = m_checkRun = ++m_checkRuns;
    const QPointer<TranscribePage> page(this);
    auto* thread = QThread::create([page, run, s = m_score, r = m_record, folder = TranscriptionStore::instance().folderOf(m_recordId), settings = m_settings] {
        // The pages as the engine read them: the heads it left out, and where everything is printed.
        Score read;
        const bool have = readAgain(r, folder, settings, &read, nullptr);
        QMetaObject::invokeMethod(qApp, [page, run] { if (page && page->m_checkRun == run) page->m_check->setChecking(0.6); }, Qt::QueuedConnection);
        const QVector<Finding> found = checkScore(s, have ? &read : nullptr);
        QMetaObject::invokeMethod(qApp, [page, run, found] {
            if (!page || page->m_checkRun != run) return;   // cancelled, or another transcription by now
            page->m_checkRun = 0;
            page->m_findings = found;
            page->refreshFindings();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);   // playing a sheet comes first
    return true;
}

void TranscribePage::forgetCheck() {
    m_checkRun = 0;
    m_findings.clear();
    m_skipped.clear();
    m_check->reset();
    if (!m_spot.isNull()) { m_spot = {}; m_spotPage = -1; refreshMarks(); }
}

QVector<Finding> TranscribePage::findings() const {
    QVector<Finding> out;
    for (const Finding& f : m_findings) if (!m_skipped.contains(f.id) && stillApplies(m_score, f)) out << f;
    return out;
}

void TranscribePage::refreshFindings() {
    if (checking() || (m_findings.isEmpty() && m_check->state() != CheckPanel::State::Checking)) return;
    static const QStringList kinds{QStringLiteral("Missing note"), QStringLiteral("Rhythm"), QStringLiteral("Timing"),
                                   QStringLiteral("Pitch"), QStringLiteral("Extra note"), QStringLiteral("Right")};
    QVector<Suggestion> all;
    for (const Finding& f : findings())
        all << Suggestion{f.id, f.likely(), kinds.value(int(f.kind)), f.title, f.why, f.fix, f.page >= 0 ? QStringLiteral("Page %1").arg(f.page + 1) : QString()};
    m_check->setResults(all);
}

void TranscribePage::showFinding(int id) {
    for (const Finding& f : m_findings) {
        if (f.id != id) continue;
        const QVector<int> ids = f.notes();
        selectNote(ids.isEmpty() ? 0 : ids.first());
        // A head that isn't a note yet: outlined where it's printed.
        m_spot = ids.isEmpty() ? f.box : QRectF();
        m_spotPage = ids.isEmpty() ? f.page : -1;
        refreshMarks();
        m_pdf->setSelected(ids.isEmpty() ? kSpot : ids.first());
        ensureWidgetVisible(m_pdf, 0, 40);
        return;
    }
}

bool TranscribePage::applyFindings(const QList<int>& ids) {
    QVector<Finding> chosen;
    for (const Finding& f : findings()) if (ids.contains(f.id)) chosen << f;
    if (chosen.isEmpty()) return false;
    m_spot = {};
    m_spotPage = -1;
    return edit(chosen.size() == 1 ? chosen.first().fix : QStringLiteral("Apply %1 suggestions").arg(chosen.size()), [&chosen](Score* s) {
        bool any = false;
        for (const Finding& f : chosen) any |= applyFinding(s, f);   // (one that another of them made pointless is left out)
        return any;
    });
}

bool TranscribePage::edit(const QString& what, const std::function<bool(Score*)>& change) {
    if (m_recordId.isEmpty()) return false;
    Score after = m_score;
    if (!change(&after)) return false;
    validate(&after, m_settings.validateOptions());
    m_undo->push(new Snapshot(what, m_score, after, [this](const Score& s) { setScoreFromHistory(s); }));
    return true;
}

void TranscribePage::setScoreFromHistory(const Score& s) {
    m_score = s;
    if (m_selected && !m_score.find(m_selected)) m_selected = 0;
    scoreChanged(true);
}

bool TranscribePage::canUndo() const { return m_undo->canUndo(); }
bool TranscribePage::canRedo() const { return m_undo->canRedo(); }
void TranscribePage::undo() { if (view() == View::Review) m_undo->undo(); }
void TranscribePage::redo() { if (view() == View::Review) m_undo->redo(); }

void TranscribePage::scoreChanged(bool save) {
    if (m_preview.playing()) m_preview.stop();
    m_roll->refresh();
    m_roll->setSelected(m_selected, false);
    refreshMarks();
    m_pdf->setSelected(m_selected);
    refreshInspector();
    refreshIssues();
    refreshTempos();
    refreshReview();
    refreshFindings();
    if (save) {
        m_dirty = true;
        m_save.start();
    }
}

void TranscribePage::saveNow() {
    m_save.stop();
    if (!m_dirty || m_recordId.isEmpty()) return;
    m_dirty = false;
    auto& store = TranscriptionStore::instance();
    store.saveScore(m_recordId, m_score);
    store.saveMidi(m_recordId, midiFor(m_score, m_settings));
    const Record* current = store.find(m_recordId);
    Record r = current ? *current : m_record;
    r.notes = int(m_score.notes.size());
    r.high = r.medium = r.low = 0;
    for (const Note& n : m_score.notes) {
        if (n.confidence == Confidence::High) ++r.high;
        else if (n.confidence == Confidence::Medium) ++r.medium;
        else ++r.low;
    }
    if (r.status != QLatin1String("converted")) r.status = QStringLiteral("reviewed");
    r.modified = QDateTime::currentDateTime();
    m_record = r;
    store.put(r);
}

bool TranscribePage::reread(QString* error) {
    if (m_recordId.isEmpty()) { if (error) *error = QStringLiteral("No transcription is open"); return false; }
    Score s;
    if (!reinterpret(m_recordId, m_settings, &s, error)) return false;
    return edit(QStringLiteral("Read again"), [&s](Score* score) { *score = s; return true; });
}

bool TranscribePage::exportMidiTo(const QString& path, QString* error) {
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(midiFor(m_score, m_settings)) <= 0 || !f.commit()) {
        if (error) *error = QStringLiteral("The MIDI file couldn't be saved there");
        return false;
    }
    return true;
}

bool TranscribePage::exportDataTo(const QString& path, QString* error) {
    saveNow();
    const QByteArray data = TranscriptionStore::instance().exportData(m_recordId);
    QSaveFile f(path);
    if (data.isEmpty() || !f.open(QIODevice::WriteOnly) || f.write(data) <= 0 || !f.commit()) {
        if (error) *error = QStringLiteral("The transcription data couldn't be saved there");
        return false;
    }
    return true;
}

bool TranscribePage::importDataFrom(const QString& path, QString* error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("%1 couldn't be opened").arg(QFileInfo(path).fileName()); return false; }
    const QString id = TranscriptionStore::instance().importData(f.readAll(), error);
    if (id.isEmpty()) return false;
    toast(QStringLiteral("Imported. It's at the top of Transcriptions"), "download");
    return openRecord(id, error);
}

SheetConversion TranscribePage::convertNow(bool replaceExisting) {
    saveNow();
    SheetConversion c = convertToSheet(m_score, m_recordId, m_settings, replaceExisting);
    if (c.ok) {
        if (const Record* r = TranscriptionStore::instance().find(m_recordId)) m_record = *r;
        refreshConverted();
        refreshReview();
    }
    return c;
}

void TranscribePage::listen(bool on) {
    if (!on) { m_preview.stop(); return; }
    if (m_score.notes.isEmpty()) return;
    m_performance = perform(m_score, m_settings.repeats);
    double from = 0;
    if (m_selected)
        for (const PerformedNote& n : m_performance.notes)
            if (n.noteId == m_selected) { from = std::max(0.0, m_performance.seconds(n.start) - 0.05); break; }
    QString err;
    if (!m_preview.play(m_performance, from, &err)) { notifyError(err); return; }
    m_listen->setText(QStringLiteral("Stop"));
    m_listen->setIconName("stop");
}

double TranscribePage::writtenAt(double seconds) const {
    const Frac q = m_performance.at(seconds);
    const int k = m_performance.occurrenceAt(q);
    if (k < 0 || k >= m_performance.order.size()) return -1;
    const int m = m_performance.order[k];
    return (m_score.measureStart(m) + (q - m_performance.orderStart[k])).value();
}

// ------------------------------------------------------------- refreshing
void TranscribePage::refreshReview() {
    m_title->setText(m_score.title.isEmpty() ? m_record.title : m_score.title);
    QStringList meta{m_record.pdfName};
    if (m_score.pages) meta << QStringLiteral("%1 page%2 read").arg(m_score.pages).arg(m_score.pages == 1 ? "" : "s");
    meta << QStringLiteral("%1 measures").arg(m_score.measures.size());
    if (!m_score.engine.isEmpty()) meta << m_score.engine;
    if (m_record.created.isValid()) meta << QStringLiteral("read %1").arg(when(m_record.created));
    m_meta->setText(meta.join(QStringLiteral(" · ")));
    int high = 0, medium = 0, low = 0, right = 0, left = 0;
    for (const Note& n : m_score.notes) {
        high += n.confidence == Confidence::High;
        medium += n.confidence == Confidence::Medium;
        low += n.confidence == Confidence::Low;
        right += n.hand == Hand::Right;
        left += n.hand == Hand::Left;
    }
    m_tagNotes->setText(QStringLiteral("%1 notes · right %2 · left %3").arg(m_score.notes.size()).arg(right).arg(left));
    m_tagSure->setText(QStringLiteral("%1 sure").arg(high));
    m_tagCheck->setText(QStringLiteral("%1 to check").arg(medium));
    m_tagDoubt->setText(QStringLiteral("%1 doubtful").arg(low));
    m_tagCheck->setVisible(medium > 0);
    m_tagDoubt->setVisible(low > 0);
    int deletable = 0;
    for (const Note& n : m_score.notes) deletable += n.confidence == Confidence::Low && !n.edited && !n.added;
    m_deleteDoubtful->setVisible(deletable > 0);
    m_deleteDoubtful->setToolTip(QStringLiteral("Delete the %1 doubtful note%2 you haven't checked (outlined in red) — Undo brings them back")
                                     .arg(deletable).arg(deletable == 1 ? "" : "s"));
    m_toCheck->setText(medium + low ? QStringLiteral("%1 note%2 to check").arg(medium + low).arg(medium + low == 1 ? "" : "s")
                                    : QStringLiteral("Every note was read clearly"));
    const bool canReread = canReinterpret(m_recordId);
    m_reread->setEnabled(canReread);
    if (!canReread) m_reread->setToolTip(QStringLiteral("What the recognizer read isn't kept with this transcription (it came from transcription data)"));
    m_convert->setEnabled(!m_score.notes.isEmpty());
    refreshConverted();
    refreshMarks();
    refreshInspector();
    refreshIssues();
    refreshTempos();
}

void TranscribePage::refreshConverted() {
    const SheetEntry* e = m_record.sheetId.isEmpty() ? nullptr : SheetStore::instance().find(m_record.sheetId);
    m_converted->setVisible(e != nullptr);
    if (e) m_convertedText->setText(QStringLiteral("Saved as the sheet <b>%1</b>. Corrected something since? Transcribe again to update it.").arg(e->name.toHtmlEscaped()));
    m_convert->setText(QStringLiteral("Transcribe"));
    m_convert->setToolTip(e ? QStringLiteral("Update the sheet “%1” with these notes, or make a new sheet").arg(e->name)
                            : QStringLiteral("Make it a shhh sheet, through shhh's MIDI import: the same timing, key mapping and range as importing a .mid file"));
}

void TranscribePage::refreshMarks() {
    QVector<PdfPageView::Mark> marks;
    const Palette& t = Theme::p();
    for (const Note& n : m_score.notes) {
        if (n.page < 0 || n.box.isNull()) continue;
        PdfPageView::Mark m;
        m.id = n.id;
        m.page = n.page;
        m.box = n.box;
        m.doubtful = n.confidence != Confidence::High;
        m.color = n.confidence == Confidence::Low ? t.danger : n.confidence == Confidence::Medium ? t.warning : ScoreRoll::handColor(n.hand);
        marks << m;
    }
    if (m_spotPage >= 0 && !m_spot.isNull()) {   // where a suggestion is
        PdfPageView::Mark m;
        m.id = kSpot;
        m.page = m_spotPage;
        m.box = m_spot;
        m.doubtful = true;
        m.color = t.accent;
        marks << m;
    }
    m_pdf->setMarks(marks);
}

void TranscribePage::refreshInspector() {
    const Note* n = m_selected ? m_score.find(m_selected) : nullptr;
    m_inspector->setCurrentIndex(n ? 1 : 0);
    if (!n) return;
    m_building = true;
    const Measure& meas = m_score.measures.value(n->measure);
    m_noteTitle->setText(n->name());
    const bool checked = n->edited || n->added;
    m_noteTag->setText(n->added ? QStringLiteral("Added") : n->edited ? QStringLiteral("Checked")
                     : n->confidence == Confidence::High ? QStringLiteral("Sure") : n->confidence == Confidence::Medium ? QStringLiteral("Check") : QStringLiteral("Doubtful"));
    m_noteTag->setTone(checked ? Tag::Info : n->confidence == Confidence::High ? Tag::Success : n->confidence == Confidence::Medium ? Tag::Warning : Tag::Danger);
    QStringList where{QStringLiteral("Measure %1, beat %2").arg(meas.number, beatOf(*n, meas)), lengthName(n->duration).toLower(), handName(n->hand)};
    if (n->tieParts > 1) where << QStringLiteral("%1 tied notes").arg(n->tieParts);
    if (n->page >= 0) where << QStringLiteral("page %1").arg(n->page + 1);
    else where << QStringLiteral("not placed on the page");
    if (n->engineScore >= 0) where << QStringLiteral("seen %1% clearly").arg(int(std::lround(n->engineScore * 100)));
    m_noteWhere->setText(where.join(QStringLiteral(" · ")));
    QStringList doubts;
    for (const QString& d : n->doubts) doubts << QStringLiteral("• %1").arg(d.toHtmlEscaped());
    m_noteDoubts->setText(doubts.join(QStringLiteral("<br>")));
    m_noteDoubts->setStyleSheet(QStringLiteral("color: %1;").arg((n->confidence == Confidence::Low ? Theme::p().danger : Theme::p().warning).name()));
    m_noteDoubts->setVisible(!doubts.isEmpty());
    m_noteSign->setIndex(std::clamp(n->alter + 2, 0, 4), false);
    const QString len = lengthName(n->duration);
    QStringList names;
    for (const Length& l : lengths()) names << QString::fromLatin1(l.name);
    if (!names.contains(len)) names << len;
    m_noteLength->setOptions(names, len);
    m_noteStaff->setIndex(n->staff == 2 ? 1 : 0, false);
    m_noteHand->setIndex(n->hand == Hand::Left ? 1 : 0, false);
    m_noteOk->setEnabled(!checked && n->confidence != Confidence::High);
    m_building = false;
}

void TranscribePage::refreshIssues() {
    Library::clearLayout(m_issues);
    if (!m_record.meter.isEmpty() && !m_record.meterRead.isEmpty())
        m_issues->addWidget(label(QStringLiteral("The recognizer read the time signature as %1, but the measures hold %2: it had left out what "
                                                 "didn't fit, so the pages were read again without it. %2 is used.").arg(m_record.meterRead, m_record.meter),
                                  12, QFont::Normal, "2", true));
    if (m_score.issues.isEmpty()) {
        m_issues->addWidget(label(QStringLiteral("Every measure adds up to its time signature, and the signs agree with the key."), 12, QFont::Normal, "3", true));
        return;
    }
    int shown = 0;
    for (const Issue& issue : m_score.issues) {
        if (shown == 8) {
            m_issues->addWidget(label(QStringLiteral("…and %1 more").arg(m_score.issues.size() - shown), 12, QFont::Normal, "3"));
            break;
        }
        const int measure = issue.measure, staff = issue.staff;
        const QColor tone = issue.level == Confidence::Low ? Theme::p().danger : Theme::p().warning;
        auto* b = new ClickLabel(QStringLiteral("<span style='color:%1'>●</span> %2").arg(tone.name(), issue.text.toHtmlEscaped()), [this, measure, staff] {
            for (const Note& n : m_score.notes)
                if (n.measure == measure && (staff == 0 || n.staff == staff)) { selectNote(n.id); return; }
        });
        b->setTextFormat(Qt::RichText);
        b->setToolTip(measure >= 0 ? QStringLiteral("Show it") : QString());
        m_issues->addWidget(b);
        ++shown;
    }
}

void TranscribePage::refreshTempos() {
    Library::clearLayout(m_tempos);
    for (int i = 0; i < m_score.tempos.size(); ++i) {
        const Tempo t = m_score.tempos[i];
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        const QString from = i == 0 ? QStringLiteral("From the start") : QStringLiteral("From measure %1").arg(m_score.measures.value(t.measure).number);
        const QString source = t.source == QLatin1String("score") || t.source == QLatin1String("text") ? QStringLiteral("on the page")
                             : t.source == QLatin1String("words") ? QStringLiteral("from a tempo word")
                             : t.source == QLatin1String("you") ? QStringLiteral("set by you")
                                                                : QStringLiteral("none on the page: your setting");
        auto* l = label(QStringLiteral("%1<br><span style='font-size:11px'>%2</span>").arg(from, source), 12, QFont::Normal, "2");
        l->setTextFormat(Qt::RichText);
        row->addWidget(l, 1);
        auto* bpm = new NumberField(20, 400, int(std::lround(t.bpm)), QStringLiteral(" bpm"), 1);
        bpm->setToolTip(QStringLiteral("Quarter notes per minute"));
        bpm->setObjectName(QStringLiteral("tempo%1").arg(i));
        const int measure = t.measure;
        connect(bpm, &NumberField::valueChanged, this, [this, measure](int value) {
            edit(QStringLiteral("Change tempo"), [measure, value](Score* s) { return setTempo(s, measure, value); });
        });
        row->addWidget(bpm);
        if (i > 0) {
            auto* remove = new IconButton("trash", QStringLiteral("Remove this tempo change"), 28, 14);
            connect(remove, &QAbstractButton::clicked, this, [this, i] { edit(QStringLiteral("Remove tempo change"), [i](Score* s) { return removeTempo(s, i); }); });
            row->addWidget(remove);
        }
        m_tempos->addLayout(row);
    }
    if (m_score.measures.size() > 1) {
        auto* add = new QHBoxLayout;
        add->setSpacing(6);
        add->addWidget(label(QStringLiteral("Change it from measure"), 12, QFont::Normal, "3"));
        auto* at = new NumberField(2, int(m_score.measures.size()), std::min(2, int(m_score.measures.size())), {}, 1);
        add->addWidget(at);
        auto* go = new Button(QStringLiteral("Add"), "plus", Button::Secondary, true);
        connect(go, &QAbstractButton::clicked, this, [this, at] {
            const int measure = at->value() - 1;
            // Starts at the tempo playing there, to change from.
            double bpm = m_score.tempos.isEmpty() ? m_settings.defaultBpm : m_score.tempos.first().bpm;
            for (const Tempo& t : m_score.tempos) if (t.measure <= measure) bpm = t.bpm;
            edit(QStringLiteral("Add tempo change"), [measure, bpm](Score* s) { return setTempo(s, measure, bpm); });
        });
        add->addWidget(go);
        add->addStretch(1);
        m_tempos->addLayout(add);
    }
}

// ------------------------------------------------------------ drag & drop
void TranscribePage::dragEnterEvent(QDragEnterEvent* e) {
    if (view() == View::Start && !pdfIn(e->mimeData()).isEmpty()) {
        e->acceptProposedAction();
        static_cast<DropZone*>(m_dropZone)->setHot(true);
        return;
    }
    Page::dragEnterEvent(e);
}

void TranscribePage::dragLeaveEvent(QDragLeaveEvent* e) {
    static_cast<DropZone*>(m_dropZone)->setHot(false);
    Page::dragLeaveEvent(e);
}

void TranscribePage::dropEvent(QDropEvent* e) {
    static_cast<DropZone*>(m_dropZone)->setHot(false);
    const QString path = pdfIn(e->mimeData());
    if (view() != View::Start || path.isEmpty()) { Page::dropEvent(e); return; }
    e->acceptProposedAction();
    QString err;
    if (!startPdf(path, &err)) notifyError(err);
}
