#include "MidiImporterPage.h"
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

#include <QDateTime>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMimeData>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

using TranscribeUi::label;
using TranscribeUi::DropZone;

namespace {
constexpr int kHistoryMax = 30;

bool isMidiPath(const QString& path) {
    return path.endsWith(QLatin1String(".mid"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".midi"), Qt::CaseInsensitive);
}

QString midiIn(const QMimeData* m) {
    if (!m || !m->hasUrls()) return {};
    for (const QUrl& u : m->urls())
        if (u.isLocalFile() && isMidiPath(u.toLocalFile())) return u.toLocalFile();
    return {};
}

void addSheetButtons(QHBoxLayout* row, QWidget* owner, const std::function<QString()>& sheet, bool small) {
    auto* play = new Button(QStringLiteral("Play in Autoplayer"), "play", Button::Secondary, true);
    auto* viewer = new Button(QStringLiteral("Visual Viewer"), "eye", Button::Secondary, true);
    auto* sheets = new Button(QStringLiteral("Open in Sheets"), "sheets", Button::Secondary, true);
    play->setToolTip(QStringLiteral("Load the sheet into the Autoplayer"));
    viewer->setToolTip(QStringLiteral("See and edit its notes in the Visual Viewer"));
    sheets->setToolTip(QStringLiteral("Open it in the Sheet Editor"));
    QObject::connect(play, &QAbstractButton::clicked, owner, [owner, sheet] { Library::loadIntoAutoplayer(sheet(), owner); });
    QObject::connect(viewer, &QAbstractButton::clicked, owner, [owner, sheet] { if (Library::loadIntoAutoplayer(sheet(), owner, false)) navigateTo("viewer"); });
    QObject::connect(sheets, &QAbstractButton::clicked, owner, [sheet] { const QString id = sheet(); navigateTo("sheets"); emit Bus::instance().openSheet(id); });
    if (small) { viewer->hide(); }
    row->addWidget(play);
    row->addWidget(viewer);
    row->addWidget(sheets);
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
        if (isVisible()) rebuildHistory();
    });
    rebuildHistory();
    showView(View::Start);
}

void MidiImporterPage::activated() {
    refreshResult();
    rebuildHistory();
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
        addSheetButtons(row, this, [this] { return m_lastSheet; }, false);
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
                                       "chords are made; the sheet is shown before it's made, with the file's own timing, lengths and velocities."),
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

    auto* history = new ::Panel("history", QStringLiteral("Imported here"), QStringLiteral("The sheets MIDI files became, to play or open again"));
    history->setObjectName("midiHistory");
    m_historyClear = new Button(QStringLiteral("Clear list"), "trash", Button::Ghost, true);
    m_historyClear->setObjectName("midiHistoryClear");
    m_historyClear->setToolTip(QStringLiteral("Empty this list. The sheets stay in your library"));
    connect(m_historyClear, &QAbstractButton::clicked, this, [this] {
        setHistory({});
        rebuildHistory();
        toast(QStringLiteral("Imported here is empty. Your sheets are still in your library"), "trash");
    });
    history->addHeaderWidget(m_historyClear);
    m_historyList = new QVBoxLayout;
    m_historyList->setSpacing(2);
    history->body()->addLayout(m_historyList);
    v->addWidget(history);
    return w;
}

QWidget* MidiImporterPage::buildSettings() {
    auto* p = new ::Panel("settings", QStringLiteral("How files are read"), QStringLiteral("What every MIDI file starts with; change them for one file beside its preview"));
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
    p->body()->addWidget(new ControlRow(QStringLiteral("Chord window"), QStringLiteral("Notes starting this close together become one [chord]; each key still plays at its own time."),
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
    QJsonArray entries = history(), kept;
    kept.append(QJsonObject{{"sheet", id}, {"file", m_lastFile}, {"at", QDateTime::currentDateTime().toString(Qt::ISODate)}});
    for (const QJsonValue& e : entries)
        if (e.toObject().value("sheet").toString() != id && kept.size() < kHistoryMax) kept.append(e);
    setHistory(kept);
    m_import->clear();
    showView(View::Start);
    refreshResult();
    rebuildHistory();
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

QJsonArray MidiImporterPage::history() const {
    return QJsonDocument::fromJson(Paths::settings().value("midi/history").toString().toUtf8()).array();
}

void MidiImporterPage::setHistory(const QJsonArray& entries) {
    Paths::settings().setValue("midi/history", QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact)));
}

QStringList MidiImporterPage::historySheets() const {
    QStringList out;
    for (const QJsonValue& e : history()) {
        const QString id = e.toObject().value("sheet").toString();
        if (SheetStore::instance().find(id)) out << id;
    }
    return out;
}

void MidiImporterPage::rebuildHistory() {
    Library::clearLayout(m_historyList);
    int shown = 0;
    for (const QJsonValue& v : history()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("sheet").toString();
        const SheetEntry* e = SheetStore::instance().find(id);
        if (!e) continue;
        ++shown;
        auto* row = new ResponsiveRow(560, 10);
        row->setObjectName("midiHistoryRow");
        auto* lead = new QWidget;
        auto* h = new QHBoxLayout(lead);
        h->setContentsMargins(4, 4, 0, 4);
        h->setSpacing(10);
        h->addWidget(new IconView("sheets", 15, "2"));
        auto* t = new QVBoxLayout;
        t->setSpacing(0);
        t->addWidget(label(e->name, 13, QFont::Medium));
        const QDateTime at = QDateTime::fromString(o.value("at").toString(), Qt::ISODate);
        t->addWidget(label(QStringLiteral("%1 · %2 · %3").arg(o.value("file").toString(), Library::noteCount(*e), Library::relativeTime(at)), 11, QFont::Normal, "3"));
        h->addLayout(t, 1);
        row->box()->addWidget(lead, 1);
        auto* buttons = new QWidget;
        auto* bh = new QHBoxLayout(buttons);
        bh->setContentsMargins(0, 0, 0, 0);
        bh->setSpacing(10);
        addSheetButtons(bh, this, [id] { return id; }, true);
        row->addSide(buttons, 0, Qt::AlignVCenter, 29);
        m_historyList->addWidget(row);
    }
    m_historyClear->setVisible(shown > 0);
    if (!shown)
        m_historyList->addWidget(label(QStringLiteral("Nothing imported here yet. The sheets MIDI files become are listed here, to play or open again; "
                                                      "they're in your library too."), 12, QFont::Normal, "3", true));
}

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
