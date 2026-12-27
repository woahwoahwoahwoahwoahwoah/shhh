#include "MidiImporterPage.h"
#include "ImportHistory.h"
#include "TranscribeWidgets.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Midi.h"
#include "core/Notation.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "ui/Theme.h"
#include "ui/library/BracketOptions.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/library/MidiImportDialog.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

using TranscribeUi::label;
using TranscribeUi::DropZone;

namespace {
bool isMidiPath(const QString& path) {
    return path.endsWith(QLatin1String(".mid"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".midi"), Qt::CaseInsensitive);
}

QString midiIn(const QMimeData* m) {
    if (!m || !m->hasUrls()) return {};
    for (const QUrl& u : m->urls())
        if (u.isLocalFile() && isMidiPath(u.toLocalFile())) return u.toLocalFile();
    return {};
}

}

MidiImporterPage::MidiImporterPage()
    : Page("midi", "MIDI Importer",
           "A MIDI file into a shhh sheet: its tracks, chords, timing and lengths, shown before anything is made.") {
    setAcceptDrops(true);
    m_start = buildStart();
    body()->addWidget(m_start);

    m_fileView = new Card(QMargins(22, 18, 22, 18), false, 10);
    m_fileView->setObjectName("midiFileCard");
    m_import = new MidiImportView;
    m_import->setObjectName("midiImportView");
    m_import->setCancelText(QStringLiteral("Close"));
    static_cast<Card*>(m_fileView)->body()->addWidget(m_import);
    connect(m_import, &MidiImportView::imported, this, &MidiImporterPage::imported);
    connect(m_import, &MidiImportView::cancelRequested, this, &MidiImporterPage::closeFile);
    m_fileView->hide();
    body()->addWidget(m_fileView);
    body()->addStretch(1);
    finish();

    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] {
        refreshResult();
        if (isVisible()) m_history->refresh();
    });
    m_history->refresh();
    showView(View::Start);
}

void MidiImporterPage::activated() {
    refreshResult();
    m_history->refresh();
}

QWidget* MidiImporterPage::buildStart() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    m_result = new Card(QMargins(18, 12, 18, 12), false, 8);
    m_result->setObjectName("midiResult");
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(new IconTile("check", 30, 16));
        m_resultText = label({}, 13, QFont::Normal, nullptr, true);
        m_resultText->setObjectName("midiResultText");
        m_resultText->setTextFormat(Qt::RichText);
        row->addWidget(m_resultText, 1);
        TranscribeUi::addSheetButtons(row, this, [this] { return m_lastSheet; });
        auto* close = new IconButton("x", QStringLiteral("Dismiss"), 28, 14);
        connect(close, &QAbstractButton::clicked, this, [this] { m_lastSheet.clear(); refreshResult(); });
        row->addWidget(close);
        m_result->body()->addLayout(row);
    }
    m_result->hide();
    v->addWidget(m_result);

    m_error = new Card(QMargins(18, 12, 18, 12), false, 8);
    m_error->setObjectName("midiError");
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(new IconTile("info", 30, 16));
        m_errorText = label({}, 13, QFont::Normal, nullptr, true);
        m_errorText->setObjectName("midiErrorText");
        row->addWidget(m_errorText, 1);
        auto* close = new IconButton("x", QStringLiteral("Dismiss"), 28, 14);
        connect(close, &QAbstractButton::clicked, m_error, &QWidget::hide);
        row->addWidget(close);
        m_error->body()->addLayout(row);
    }
    m_error->hide();
    v->addWidget(m_error);

    auto* zone = new DropZone;
    zone->setObjectName("midiDropZone");
    m_dropZone = zone;
    {
        auto* z = new QVBoxLayout(zone);
        z->setContentsMargins(24, 28, 24, 24);
        z->setSpacing(8);
        z->addStretch(1);
        z->addWidget(new IconTile("midi", 52, 26), 0, Qt::AlignHCenter);
        z->addSpacing(4);
        auto* t = label(QStringLiteral("Drop a MIDI file here"), 17, QFont::DemiBold);
        t->setAlignment(Qt::AlignCenter);
        z->addWidget(t);
        auto* s = label(QStringLiteral("A .mid or .midi file: any number of tracks, tempo changes and all. Choose the tracks to keep and how "
                                       "chords are made. The sheet is shown before it's made, with the file's own timing, lengths and velocities."),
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
        auto* choose = new Button(QStringLiteral("Choose MIDI…"), "upload", Button::Primary);
        choose->setObjectName("midiChoose");
        connect(choose, &QAbstractButton::clicked, this, &MidiImporterPage::chooseFile);
        z->addWidget(choose, 0, Qt::AlignHCenter);
        z->addSpacing(4);
        auto* note = label(QStringLiteral("Read on this computer · nothing is sent anywhere · existing sheets are never replaced"), 11, QFont::Normal, "3", true);
        note->setAlignment(Qt::AlignCenter);
        z->addWidget(note);
        z->addStretch(1);
    }
    v->addWidget(zone);

    v->addWidget(buildSettings());

    m_history = new ImportHistory({QStringLiteral("midi/history"), QStringLiteral("midiHistory"), QStringLiteral("Imported here"),
                                   QStringLiteral("The sheets MIDI files became, to play or open again"),
                                   QStringLiteral("Nothing imported here yet. The sheets MIDI files become are listed here, to play or open again. "
                                                  "They are in your library too.")});
    v->addWidget(m_history);
    return w;
}

QWidget* MidiImporterPage::buildSettings() {
    auto* p = new ::Panel("settings", QStringLiteral("How files are read"), QStringLiteral("What every MIDI file starts with. Change them for one file beside its preview"));
    p->setObjectName("midiSettings");
    QSettings& s = Paths::settings();
    const int oldWindow = s.value("midi/chordToleranceMs", 30).toInt();
    const int window = s.value("midi/chordWindowMs", oldWindow != 30 ? oldWindow : Midi::Options{}.chordToleranceMs).toInt();
    auto* drums = new Toggle(s.value("midi/skipPercussion", true).toBool());
    drums->setObjectName("midiDefaultDrums");
    connect(drums, &QAbstractButton::toggled, this, [](bool on) { Paths::settings().setValue("midi/skipPercussion", on); });
    p->body()->addWidget(new ControlRow(QStringLiteral("Leave out drums"), QStringLiteral("Channel 10 holds drums, not notes a piano can play."), drums));
    auto* chord = new ValueControl(0, 200, window, Midi::Options{}.chordToleranceMs, QStringLiteral(" ms"), 0, 100, 1);
    chord->setObjectName("midiDefaultChordWindow");
    connect(chord, &ValueControl::valueChanged, this, [](int ms) { Paths::settings().setValue("midi/chordWindowMs", ms); });
    p->body()->addWidget(new ControlRow(QStringLiteral("Chord window"), QStringLiteral("Notes starting this close together become one [chord]. Each key still plays at its own time."),
                                        chord, Help{QStringLiteral("Small keeps fast passages as separate notes (32nd notes at 270 BPM are 14 ms apart)."),
                                                    QStringLiteral("0: only notes starting at the very same moment."), QStringLiteral("Larger: rolled chords become one."),
                                                    QStringLiteral("10 ms suits most files.")}));
    auto* keys = KeyRange::make(s.value("midi/keys", 61).toInt());
    keys->setObjectName("midiDefaultKeys");
    connect(keys, &Dropdown::changed, this, [keys] { Paths::settings().setValue("midi/keys", KeyRange::chosen(keys)); });
    p->body()->addWidget(new ControlRow(QStringLiteral("Keys to import"), KeyRange::summary(), keys, Help{KeyRange::help(), {}, {}, {}}));
    auto* range = new SegmentedControl({QStringLiteral("Move by octaves"), QStringLiteral("Leave out")}, s.value("midi/fold", true).toBool() ? 0 : 1);
    range->setObjectName("midiDefaultRange");
    connect(range, &SegmentedControl::changed, this, [](int i) { Paths::settings().setValue("midi/fold", i == 0); });
    p->body()->addWidget(new ControlRow(QStringLiteral("Notes out of range"), QStringLiteral("Notes outside the keys imported."), range));
    auto* bars = new Toggle(s.value("midi/lineBreakPerBar", true).toBool());
    bars->setObjectName("midiDefaultLines");
    connect(bars, &QAbstractButton::toggled, this, [](bool on) { Paths::settings().setValue("midi/lineBreakPerBar", on); });
    p->body()->addWidget(new ControlRow(QStringLiteral("A line per bar"), QStringLiteral("The sheet starts a new line at every bar, so it reads like the music."), bars));
    auto* brackets = new BracketOptions(Midi::Brackets::load(QStringLiteral("midi")));
    connect(brackets, &BracketOptions::changed, this, [](const Midi::Brackets& b) { b.save(QStringLiteral("midi")); });
    p->body()->addWidget(brackets);
    m_syncSettings = [drums, chord, keys, range, bars, brackets] {
        QSettings& st = Paths::settings();
        drums->setCheckedSilently(st.value("midi/skipPercussion", true).toBool());
        KeyRange::show(keys, st.value("midi/keys", 61).toInt());
        chord->setValue(st.value("midi/chordWindowMs", Midi::Options{}.chordToleranceMs).toInt());
        range->setIndex(st.value("midi/fold", true).toBool() ? 0 : 1, false);
        bars->setCheckedSilently(st.value("midi/lineBreakPerBar", true).toBool());
        brackets->setValue(Midi::Brackets::load(QStringLiteral("midi")));
    };
    return p;
}

void MidiImporterPage::showView(View view) {
    m_view = view;
    m_start->setVisible(view == View::Start);
    m_fileView->setVisible(view == View::File);
    if (view == View::Start && m_syncSettings) m_syncSettings();
}

void MidiImporterPage::chooseFile() {
    const QString start = Paths::settings().value("midi/lastFolder", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose a MIDI file"), start, QStringLiteral("MIDI files (*.mid *.midi)"));
    if (path.isEmpty()) return;
    Paths::settings().setValue("midi/lastFolder", QFileInfo(path).absolutePath());
    QString err;
    if (!openFile(path, &err)) notifyError(err);
}

bool MidiImporterPage::openFile(const QString& path, QString* error) {
    const QString file = QFileInfo(path).fileName();
    auto fail = [&](const QString& m) {
        m_errorText->setText(m);
        m_error->show();
        showView(View::Start);
        if (error) *error = m;
        return false;
    };
    if (!QFileInfo(path).isFile()) return fail(QStringLiteral("“%1” isn't there any more").arg(file));
    if (!isMidiPath(path)) return fail(QStringLiteral("“%1” isn't a MIDI file (.mid, .midi)").arg(file));
    QString why;
    if (!m_import->load(path, &why)) return fail(QStringLiteral("“%1” can't be read: %2").arg(file, why));
    m_error->hide();
    m_lastFile = file;
    showView(View::File);
    ensureVisible(0, 0);
    return true;
}

void MidiImporterPage::closeFile() {
    m_import->clear();
    showView(View::Start);
}

void MidiImporterPage::imported(const QString& id, bool play) {
    m_lastSheet = id;
    m_history->note(id, m_lastFile);
    m_import->clear();
    showView(View::Start);
    refreshResult();
    if (play) {
        Autoplayer::instance().setMode(Autoplayer::Mode::Automatic);
        Library::loadIntoAutoplayer(id, this);
    }
}

void MidiImporterPage::refreshResult() {
    const SheetEntry* e = m_lastSheet.isEmpty() ? nullptr : SheetStore::instance().find(m_lastSheet);
    if (!e) {
        m_lastSheet.clear();
        m_result->hide();
        return;
    }
    const Notation::Sheet sheet = Notation::parse(e->text);
    int chords = 0;
    for (const auto& ev : sheet.events) chords += !ev.steps.isEmpty() && ev.steps.first().keys.size() > 1;
    const qint64 ms = Autoplayer::instance().estimateMs(e->id);
    m_resultText->setText(QStringLiteral("<b>%1</b> is a sheet now, from %2: %3 notes, %4 chord%5%6, with the file's own timing and lengths.")
                              .arg(e->name.toHtmlEscaped(), m_lastFile.toHtmlEscaped(), QString::number(sheet.events.size()), QString::number(chords),
                                   chords == 1 ? QString() : QStringLiteral("s"),
                                   ms > 0 ? QStringLiteral(", ") + Autoplayer::formatEstimate(ms) + QStringLiteral(" long") : QString()));
    m_result->show();
}

QStringList MidiImporterPage::historySheets() const { return m_history->sheets(); }

void MidiImporterPage::dragEnterEvent(QDragEnterEvent* e) {
    if (!midiIn(e->mimeData()).isEmpty()) {
        e->acceptProposedAction();
        static_cast<DropZone*>(m_dropZone)->setHot(true);
        return;
    }
    Page::dragEnterEvent(e);
}

void MidiImporterPage::dragLeaveEvent(QDragLeaveEvent* e) {
    static_cast<DropZone*>(m_dropZone)->setHot(false);
    Page::dragLeaveEvent(e);
}

void MidiImporterPage::dropEvent(QDropEvent* e) {
    static_cast<DropZone*>(m_dropZone)->setHot(false);
    const QString path = midiIn(e->mimeData());
    if (path.isEmpty()) { Page::dropEvent(e); return; }
    e->acceptProposedAction();
    QString err;
    if (!openFile(path, &err)) notifyError(err);
}
