#include "MidiImportDialog.h"
#include "BracketOptions.h"
#include "LibraryWidgets.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/OctaveMarks.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QScreen>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QSpinBox>

namespace {
class TrackRow : public Interactive {
public:
    TrackRow(const Midi::Track& t, bool on) : m_track(t) {
        setCheckable(true);
        setChecked(on);
        setFixedHeight(44);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(t.name);
    }
    int index() const { return m_track.index; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        roundRect(p, r, Corner::Row, withAlpha(t.hover, 0.7 * m_hover));
        drawFocus(p, r, Corner::Row);
        const QRectF box(10, (height() - 18) / 2.0, 18, 18);
        if (isChecked()) {
            roundRect(p, box, Corner::Check, t.accent);
            Icons::draw(p, "check", t.onAccent, box.left() + 2, box.top() + 2, 14, 2.2);
        } else {
            roundRect(p, box.adjusted(0.5, 0.5, -0.5, -0.5), Corner::Check, t.panel, t.borderStrong);
        }
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(40, 5, width() - 50, 18), Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(m_track.name, Qt::ElideRight, width() - 50));
        p.setFont(uiFont(11));
        p.setPen(t.text3);
        QString sub = m_track.notes ? QStringLiteral("%1 notes · %2 to %3").arg(m_track.notes)
                                          .arg(Notation::noteName(m_track.minPitch - 36), Notation::noteName(m_track.maxPitch - 36))
                                    : QStringLiteral("No notes");
        if (m_track.percussionOnly()) sub += QStringLiteral(" · drums");
        p.drawText(QRectF(40, 23, width() - 50, 16), Qt::AlignVCenter, sub);
    }
private:
    Midi::Track m_track;
};
}

Midi::Options MidiImport::savedOptions(const Midi::File& file) {
    QSettings& s = Paths::settings();
    Midi::Options o;
    o.skipPercussion = s.value("midi/skipPercussion", true).toBool();
    const int oldWindow = s.value("midi/chordToleranceMs", 30).toInt();
    o.chordToleranceMs = s.value("midi/chordWindowMs", oldWindow != 30 ? oldWindow : Midi::Options{}.chordToleranceMs).toInt();
    o.foldOutOfRange = s.value("midi/fold", true).toBool();
    o.keys = s.value("midi/keys", 61).toInt();
    if (!Midi::Options::keyChoices().contains(o.keys)) o.keys = 61;
    o.lineBreakPerBar = s.value("midi/lineBreakPerBar", true).toBool();
    o.brackets = Midi::Brackets::load(QStringLiteral("midi"));
    for (const auto& t : file.tracks)
        if (t.notes > 0 && !(o.skipPercussion && t.percussionOnly())) o.tracks.insert(t.index);
    return o;
}

QString MidiImport::makeSheet(const QString& name, const Midi::Conversion& conversion, int keys, QString* error) {
    auto& store = SheetStore::instance();
    const QString id = store.create(store.uniqueName(name), conversion.text, error);
    if (id.isEmpty()) return {};
    store.setTiming(id, conversion.timing);
    if (keys == 88) store.setKeys88(id, true);
    store.markImported(id);
    return id;
}

MidiImportView::MidiImportView(QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
}

void MidiImportView::clear() {
    m_ok = false;
    m_path.clear();
    m_importedId.clear();
    m_loadAfter = false;
    m_file = Midi::File{};
    m_conversion = Midi::Conversion{};
    if (m_inner) { m_inner->hide(); m_inner->setParent(nullptr); m_inner->deleteLater(); }
    m_inner = nullptr;
    m_tracks = nullptr;
    m_name = nullptr;
    m_summary = m_stats = m_warnings = nullptr;
    m_preview = nullptr;
    m_cancel = nullptr;
}

bool MidiImportView::load(const QString& path, QString* error) {
    clear();
    Midi::File file;
    QString why;
    if (!Midi::parseFile(path, &file, &why)) {
        if (error) *error = why;
        return false;
    }
    m_file = file;
    m_path = path;
    m_ok = true;
    m_options = MidiImport::savedOptions(m_file);
    build();
    return true;
}

QString MidiImportView::summary() const {
    if (!m_ok) return {};
    return QStringLiteral("Format %1 · %2 track%3 · %4 notes · %5 · %6")
        .arg(m_file.format).arg(m_file.tracks.size()).arg(m_file.tracks.size() == 1 ? "" : "s").arg(m_file.notes.size())
        .arg(QStringLiteral("%1:%2").arg(int(m_file.seconds()) / 60).arg(int(m_file.seconds()) % 60, 2, 10, QLatin1Char('0')))
        .arg(m_file.smpte ? QStringLiteral("SMPTE timing") : QStringLiteral("%1 ticks per beat").arg(m_file.division));
}

void MidiImportView::setCancelText(const QString& text) {
    m_cancelText = text;
    if (m_cancel) m_cancel->setText(text);
}

void MidiImportView::build() {
    m_inner = new QWidget(this);
    layout()->addWidget(m_inner);
    auto* v = new QVBoxLayout(m_inner);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    auto* title = makeLabel(QFileInfo(m_path).fileName(), 17, QFont::DemiBold, "1", false, true);
    title->setObjectName("midiFileName");
    v->addWidget(title);
    m_summary = makeLabel(summary(), 12, QFont::Normal, "3", true);
    m_summary->setObjectName("midiFileSummary");
    v->addWidget(m_summary);

    v->setSpacing(10);
    auto* row = new QHBoxLayout;
    row->setSpacing(16);
    auto* left = new QVBoxLayout;
    left->setSpacing(6);
    left->addWidget(new SectionLabel("Tracks", SectionLabel::Strip));
    auto* scroll = new QScrollArea;
    scroll->setFocusPolicy(Qt::ClickFocus);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* trackHost = new QWidget;
    m_tracks = new QVBoxLayout(trackHost);
    m_tracks->setContentsMargins(0, 0, 0, 0);
    m_tracks->setSpacing(1);
    scroll->setWidget(trackHost);
    scroll->setMinimumWidth(240);
    scroll->setMinimumHeight(120);
    left->addWidget(scroll, 1);
    row->addLayout(left, 2);
    auto* optionsRow = new QHBoxLayout;
    optionsRow->setSpacing(24);
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(0, 1);
    int gridRow = 0;
    auto option = [&](const QString& label, QWidget* control) {
        grid->addWidget(makeLabel(label, 12, QFont::Medium, "2"), gridRow, 0);
        grid->addWidget(control, gridRow, 1, Qt::AlignRight);
        ++gridRow;
    };
    auto* drums = new Toggle(m_options.skipPercussion);
    drums->setObjectName("midiSkipDrums");
    connect(drums, &QAbstractButton::toggled, this, [this](bool on) { m_options.skipPercussion = on; reconvert(); });
    option("Leave out drums (channel 10)", drums);
    auto* tolerance = new QSpinBox;
    tolerance->setObjectName("midiChordWindow");
    tolerance->setRange(0, 200);
    tolerance->setValue(m_options.chordToleranceMs);
    tolerance->setSuffix(" ms");
    tolerance->setButtonSymbols(QAbstractSpinBox::NoButtons);
    tolerance->setFixedWidth(90);
    tolerance->setToolTip("Notes that start within this time of each other become one [chord]. Each key still plays at its own "
                          "time from the file. Keep it small for fast music. A key struck again always starts a new note.");
    connect(tolerance, &QSpinBox::valueChanged, this, [this](int value) { m_options.chordToleranceMs = value; reconvert(); });
    option("Chord window", tolerance);
    auto* keys = KeyRange::make(m_options.keys);
    keys->setToolTip(KeyRange::help());
    connect(keys, &Dropdown::changed, this, [this, keys] { m_options.keys = KeyRange::chosen(keys); reconvert(); });
    option("Keys to import", keys);
    auto* range = new SegmentedControl({"Move by octaves", "Leave out"}, m_options.foldOutOfRange ? 0 : 1);
    range->setObjectName("midiOutOfRange");
    range->setToolTip("Notes outside the keys imported");
    connect(range, &SegmentedControl::changed, this, [this](int i) { m_options.foldOutOfRange = i == 0; reconvert(); });
    option("Notes out of range", range);
    auto* transpose = new QSpinBox;
    transpose->setObjectName("midiTranspose");
    transpose->setRange(-24, 24);
    transpose->setSuffix(" st");
    transpose->setButtonSymbols(QAbstractSpinBox::NoButtons);
    transpose->setFixedWidth(90);
    transpose->setToolTip("Shift every note by semitones before converting");
    connect(transpose, &QSpinBox::valueChanged, this, [this](int value) { m_options.transpose = value; reconvert(); });
    option("Transpose", transpose);
    auto* bars = new Toggle(m_options.lineBreakPerBar);
    bars->setObjectName("midiLinePerBar");
    connect(bars, &QAbstractButton::toggled, this, [this](bool on) { m_options.lineBreakPerBar = on; reconvert(); });
    option("A line per bar", bars);
    auto* brackets = new BracketOptions(m_options.brackets, true);
    connect(brackets, &BracketOptions::changed, this, [this, tolerance](const Midi::Brackets& b) {
        m_options.brackets = b;
        tolerance->setEnabled(b.chords);
        reconvert();
    });
    tolerance->setEnabled(m_options.brackets.chords);
    optionsRow->addLayout(grid, 3);
    optionsRow->addWidget(brackets, 2, Qt::AlignTop);

    auto* right = new QVBoxLayout;
    right->setSpacing(6);
    right->addWidget(new SectionLabel("Preview", SectionLabel::Strip));
    m_preview = new SheetEditor;
    m_preview->setObjectName("midiPreview");
    m_preview->setViewer(true);
    m_preview->followOctaveMarks([guard = QPointer<MidiImportView>(this), preview = m_preview] {
        if (!guard || guard->m_preview != preview) return QVector<QPair<int, int>>{};
        return OctaveMarks::forStored(preview->toPlainText(), guard->m_conversion.timing, OctaveMarks::Context::current());
    });
    m_preview->setMinimumHeight(160);
    right->addWidget(m_preview, 1);
    m_stats = makeLabel("", 12, QFont::Medium, "2", true);
    m_stats->setObjectName("midiStats");
    right->addWidget(m_stats);
    m_warnings = makeLabel("", 12, QFont::Normal, "3", true);
    m_warnings->setObjectName("midiWarnings");
    right->addWidget(m_warnings);
    row->addLayout(right, 3);
    v->addLayout(row, 1);
    v->addWidget(new SectionLabel("Options", SectionLabel::Strip));
    v->addLayout(optionsRow);

    auto* nameRow = new QHBoxLayout;
    nameRow->addWidget(makeLabel("Name", 12, QFont::Medium, "2"));
    m_name = new QLineEdit(SheetStore::instance().uniqueName(QFileInfo(m_path).completeBaseName()));
    m_name->setObjectName("midiSheetName");
    m_name->setAccessibleName("Name");
    m_name->setMaxLength(80);
    nameRow->addWidget(m_name, 1);
    v->addLayout(nameRow);
    auto* actions = new QHBoxLayout;
    actions->addWidget(makeLabel("Timing, lengths and velocities stay with the sheet. Automatic playback follows them.", 12, QFont::Normal, "3", true), 1);
    m_cancel = new Button(m_cancelText, {}, Button::Ghost);
    m_cancel->setObjectName("midiCancel");
    connect(m_cancel, &QAbstractButton::clicked, this, &MidiImportView::cancelRequested);
    auto* import = new Button("Import", "upload", Button::Secondary);
    import->setObjectName("midiImport");
    connect(import, &QAbstractButton::clicked, this, [this] {
        m_loadAfter = false;
        const QString id = importSheet(m_name->text());
        if (!id.isEmpty()) emit imported(id, false);
    });
    auto* load = new Button("Import and play", "play", Button::Primary);
    load->setObjectName("midiImportPlay");
    load->setToolTip("Import, then load it into the Autoplayer in Automatic mode");
    connect(load, &QAbstractButton::clicked, this, [this] {
        m_loadAfter = true;
        const QString id = importSheet(m_name->text());
        if (!id.isEmpty()) emit imported(id, true);
    });
    actions->addWidget(m_cancel);
    actions->addWidget(import);
    actions->addWidget(load);
    v->addLayout(actions);
    rebuildTracks();
    reconvert();
}

void MidiImportView::rebuildTracks() {
    Library::clearLayout(m_tracks);
    for (const auto& t : m_file.tracks) {
        auto* row = new TrackRow(t, m_options.tracks.contains(t.index));
        row->setEnabled(t.notes > 0);
        connect(row, &QAbstractButton::toggled, this, [this, i = t.index](bool on) {
            if (on) m_options.tracks.insert(i); else m_options.tracks.remove(i);
            if (m_options.tracks.isEmpty()) m_options.tracks.insert(-1);
            else m_options.tracks.remove(-1);
            reconvert();
        });
        m_tracks->addWidget(row);
    }
    m_tracks->addStretch();
}

void MidiImportView::reconvert() {
    if (!m_ok) return;
    m_conversion = Midi::convert(m_file, m_options, QFileInfo(m_path).fileName());
    if (m_preview) {
        m_preview->setPlainText(m_conversion.text);
        m_stats->setText(m_conversion.events
                             ? QStringLiteral("%1 notes → %2 sheet notes (%3 chords%4) · %5 s").arg(m_conversion.notes).arg(m_conversion.events)
                                   .arg(m_conversion.chords).arg(m_conversion.runs ? QStringLiteral(", %1 in { }").arg(m_conversion.runs) : QString())
                                   .arg(m_conversion.seconds, 0, 'f', 1)
                             : QStringLiteral("Nothing to import with these tracks"));
        QStringList notes = m_conversion.warnings;
        if (m_conversion.pedals > 0)
            notes.prepend(m_conversion.pedals == 1 ? QStringLiteral("The sustain pedal is kept, pressed once") : QStringLiteral("The sustain pedal is kept, pressed %1 times").arg(m_conversion.pedals));
        m_warnings->setText(notes.isEmpty() ? QString() : QStringLiteral("• ") + notes.join(QStringLiteral("\n• ")));
    }
    QSettings& s = Paths::settings();
    s.setValue("midi/skipPercussion", m_options.skipPercussion);
    s.setValue("midi/chordWindowMs", m_options.chordToleranceMs);
    s.setValue("midi/fold", m_options.foldOutOfRange);
    s.setValue("midi/keys", m_options.keys);
    s.setValue("midi/lineBreakPerBar", m_options.lineBreakPerBar);
    m_options.brackets.save(QStringLiteral("midi"));
    emit converted();
}

void MidiImportView::setName(const QString& name) {
    if (m_name && !name.simplified().isEmpty()) m_name->setText(SheetStore::instance().uniqueName(name.simplified().left(80)));
}

QString MidiImportView::importSheet(const QString& wanted) {
    if (!m_ok || m_conversion.events == 0) { notifyError("Choose at least one track with notes"); return {}; }
    auto& store = SheetStore::instance();
    const QString typed = wanted.simplified().isEmpty() && m_name ? m_name->text().simplified() : wanted.simplified();
    const QString name = store.uniqueName(typed.isEmpty() ? QFileInfo(m_path).completeBaseName() : typed);
    QString err;
    const QString id = MidiImport::makeSheet(name, m_conversion, m_options.keys, &err);
    if (id.isEmpty()) { notifyError(err); return {}; }
    m_importedId = id;
    toast(QStringLiteral("Imported “%1” from MIDI").arg(name), "upload");
    return id;
}

MidiImportDialog::MidiImportDialog(const QString& path, QWidget* parent) : QDialog(parent) {
    setWindowTitle("Import MIDI");
    const QScreen* screen = parent && parent->screen() ? parent->screen() : QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 800);
    setMinimumSize(std::min(720, avail.width() - 40), std::min(520, avail.height() - 40));
    resize(std::min(900, int(avail.width() * 0.9)), std::min(680, int(avail.height() * 0.88)));
    applyNativeTitleBar(this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 18, 22, 18);
    m_view = new MidiImportView;
    v->addWidget(m_view);
    m_ok = m_view->load(path, &m_error);
    connect(m_view, &MidiImportView::imported, this, &QDialog::accept);
    connect(m_view, &MidiImportView::cancelRequested, this, &QDialog::reject);
}
