#include "RecordingDialogs.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "core/transcribe/Preview.h"
#include "core/transcribe/Timeline.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/viewer/Floaters.h"

#include <QApplication>
#include <QCloseEvent>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QSaveFile>
#include <QScrollArea>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

// ================================================================ helpers
namespace Recordings {
QString clock(qint64 ms) {
    const qint64 s = std::max<qint64>(0, ms) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString preciseClock(qint64 ms) {
    ms = std::max<qint64>(0, ms);
    return QStringLiteral("%1:%2.%3").arg(ms / 60000).arg((ms / 1000) % 60, 2, 10, QLatin1Char('0')).arg((ms / 100) % 10);
}

QString stateText() {
    const auto& r = Recorder::instance();
    switch (r.state()) {
    case Recorder::State::Idle: return QStringLiteral("Not recording");
    case Recorder::State::Recording: return QStringLiteral("Recording · %1 · %2 note%3").arg(clock(r.elapsedMs())).arg(r.noteCount()).arg(r.noteCount() == 1 ? "" : "s");
    case Recorder::State::Paused: return QStringLiteral("Paused · %1 · %2 note%3").arg(clock(r.elapsedMs())).arg(r.noteCount()).arg(r.noteCount() == 1 ? "" : "s");
    }
    return {};
}

void toggle(QWidget* from) {
    auto& r = Recorder::instance();
    if (r.busy()) { stopAndReview(from); return; }
    QString err;
    if (!r.start(&err)) { notifyError(err); return; }
    toast(QStringLiteral("Recording: everything shhh plays and your own piano keys"), "record");
}

void pauseOrResume() {
    auto& r = Recorder::instance();
    if (r.state() == Recorder::State::Recording) r.pause();
    else if (r.state() == Recorder::State::Paused) r.resume();
}

namespace {
const QDateTime& launched() { static const QDateTime t = QDateTime::currentDateTime(); return t; }
const bool launchedNow = (launched(), true);   // set as shhh starts, not on first use
}

bool unsaved(const Recording& r) { return r.sheetId.isEmpty() || !SheetStore::instance().find(r.sheetId); }

const Recording* latestUnsaved() {
    Q_UNUSED(launchedNow);
    const QVector<Recording>& all = RecordingStore::instance().all();   // newest first
    if (all.isEmpty()) return nullptr;
    const Recording& r = all.first();
    return r.created.isValid() && r.created >= launched().addSecs(-1) && unsaved(r) ? &r : nullptr;
}

bool saveSheet(QWidget* from, const QString& recordingId) {
    const Recording* found = RecordingStore::instance().find(recordingId);
    if (!found) return false;
    const Recording rec = *found;
    if (!unsaved(rec)) return false;
    const auto name = Library::askText(from, QStringLiteral("Save as sheet"), QStringLiteral("Sheet name"), rec.name, QStringLiteral("Save sheet"));
    if (!name) return false;
    const RecordingSheet s = makeSheet(rec, name->simplified().isEmpty() ? rec.name : name->simplified(),
                                       Paths::settings().value("recorder/chordWindowMs", 30).toInt(), Paths::settings().value("midi/fold", true).toBool());
    if (!s.ok) { notifyError(s.error); return false; }
    RecordingStore::instance().setSheet(rec.id, s.sheetId);
    toast(QStringLiteral("Saved as the sheet “%1”%2").arg(s.name, s.folded ? QStringLiteral(" · %1 notes moved by octaves to fit").arg(s.folded) : QString()), "sheets");
    return true;
}

bool showFloaterOnStart() { return Paths::settings().value("recorder/showFloater", true).toBool(); }
void setShowFloaterOnStart(bool on) { Paths::settings().setValue("recorder/showFloater", on); }

void showFloater() {
    auto& floaters = FloaterManager::instance();
    for (FloaterWindow* w : floaters.openFloaters())
        if (w->kindId() == QLatin1String("recorder")) {   // one is open: it comes into view, no second
            if (!w->isVisible()) w->present();
            return;
        }
    floaters.open(QStringLiteral("recorder"));
}

void stopAndReview(QWidget* from) {
    auto& r = Recorder::instance();
    if (!r.busy()) return;
    const Recording rec = r.stop();
    if (rec.notes.isEmpty()) { toast(QStringLiteral("Recording stopped: no notes were played"), "record"); return; }
    RecordingReview::showFor(from, rec, true);
}
} // namespace Recordings

// ======================================================= RecordingPreview
RecordingPreview::RecordingPreview(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(120);
    setMouseTracking(true);
    connect(&Theme::instance(), &Theme::changed, this, [this] { update(); });
}

void RecordingPreview::setRecording(const Recording& r) {
    m_rec = r;
    m_from = 0;
    m_to = r.duration;
    update();
}

void RecordingPreview::setTrim(qint64 from, qint64 to) {
    m_from = std::clamp<qint64>(from, 0, m_rec.duration);
    m_to = std::clamp<qint64>(to, m_from, m_rec.duration);
    update();
}

double RecordingPreview::xOf(qint64 ms) const {
    const double w = width() - 16.0;
    return 8.0 + (m_rec.duration > 0 ? w * double(ms) / double(m_rec.duration) : 0);
}

qint64 RecordingPreview::msAt(double x) const {
    const double w = std::max(1.0, width() - 16.0);
    return std::clamp<qint64>(qint64((x - 8.0) / w * double(m_rec.duration)), 0, m_rec.duration);
}

void RecordingPreview::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF area = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    roundRect(p, area, 10, t.raised, t.border);
    if (m_rec.notes.isEmpty() || m_rec.duration <= 0) {
        p.setPen(t.text3);
        p.setFont(uiFont(12));
        p.drawText(area, Qt::AlignCenter, QStringLiteral("No notes"));
        return;
    }
    int lo = 127, hi = 0;
    for (const RecordedNote& n : m_rec.notes) { lo = std::min(lo, n.pitch); hi = std::max(hi, n.pitch); }
    lo -= 2;
    hi += 2;
    const double top = 10, bottom = height() - 10.0;
    const double row = (bottom - top) / std::max(1, hi - lo + 1);
    for (const RecordedNote& n : m_rec.notes) {
        const double x = xOf(n.start), w = std::max(2.0, xOf(n.start + n.length) - x);
        const double y = top + (hi - n.pitch) * row;
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(n.byShhh ? t.accent : t.info, 0.9));
        p.drawRoundedRect(QRectF(x, y, w, std::max(2.0, row - 1)), 1.5, 1.5);
    }
    if (m_trimmable) {
        // What's left out, dimmed; the handles.
        const QColor shade = withAlpha(t.dark ? QColor(0, 0, 0) : QColor(255, 255, 255), 0.55);
        p.fillRect(QRectF(area.left(), area.top(), xOf(m_from) - area.left(), area.height()), shade);
        p.fillRect(QRectF(xOf(m_to), area.top(), area.right() - xOf(m_to), area.height()), shade);
        for (qint64 at : {m_from, m_to}) {
            const double x = xOf(at);
            p.fillRect(QRectF(x - 1, area.top() + 4, 2, area.height() - 8), t.text);
            p.setBrush(t.text);
            p.drawRoundedRect(QRectF(x - 4, area.center().y() - 10, 8, 20), 3, 3);
        }
    }
    if (m_playhead >= 0) p.fillRect(QRectF(xOf(m_playhead) - 0.75, area.top() + 2, 1.5, area.height() - 4), t.danger);
}

void RecordingPreview::mousePressEvent(QMouseEvent* e) {
    if (!m_trimmable || e->button() != Qt::LeftButton) return;
    const double x = e->position().x();
    if (std::abs(x - xOf(m_from)) <= 8) m_drag = 1;
    else if (std::abs(x - xOf(m_to)) <= 8) m_drag = 2;
}

void RecordingPreview::mouseMoveEvent(QMouseEvent* e) {
    const double x = e->position().x();
    if (m_trimmable) setCursor(std::abs(x - xOf(m_from)) <= 8 || std::abs(x - xOf(m_to)) <= 8 || m_drag ? Qt::SizeHorCursor : Qt::ArrowCursor);
    if (!m_drag) return;
    const qint64 at = msAt(x);
    if (m_drag == 1) m_from = std::min(at, m_to);
    else m_to = std::max(at, m_from);
    update();
    emit trimChanged(m_from, m_to);
}

void RecordingPreview::mouseReleaseEvent(QMouseEvent*) { m_drag = 0; }

// ========================================================== RecordingReview
RecordingReview::RecordingReview(const Recording& recording, bool isNew, QWidget* parent)
    : QDialog(parent), m_rec(recording), m_isNew(isNew) {
    setWindowTitle(isNew ? QStringLiteral("Recording finished") : recording.name);
    setAttribute(Qt::WA_DeleteOnClose);
    // shhh quitting with it open: the new recording is kept, never lost.
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { keepIfUnchosen(true); });
    resize(680, 470);
    applyNativeTitleBar(this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 18, 22, 18);
    v->setSpacing(12);
    auto* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(new IconTile("record", 40, 20), 0, Qt::AlignTop);
    auto* hv = new QVBoxLayout;
    hv->setSpacing(4);
    hv->addWidget(makeLabel(isNew ? QStringLiteral("Recording finished") : QStringLiteral("Recording"), 17, QFont::DemiBold));
    m_stats = makeLabel({}, 12, QFont::Normal, "3", true);
    hv->addWidget(m_stats);
    head->addLayout(hv, 1);
    v->addLayout(head);

    auto* nameRow = new QHBoxLayout;
    nameRow->addWidget(makeLabel(QStringLiteral("Name"), 12, QFont::Normal, "2"));
    m_name = new QLineEdit(recording.name);
    m_name->setObjectName("recordingName");
    m_name->setMaxLength(120);
    nameRow->addWidget(m_name, 1);
    v->addLayout(nameRow);

    m_preview = new RecordingPreview;
    m_preview->setObjectName("recordingPreview");
    m_preview->setRecording(recording);
    m_preview->setTrimmable(true);
    m_preview->setMinimumHeight(150);
    v->addWidget(m_preview, 1);
    auto* trimRow = new QHBoxLayout;
    trimRow->setSpacing(8);
    m_range = makeLabel({}, 12, QFont::Normal, "2");
    trimRow->addWidget(m_range, 1);
    auto* tight = new Button(QStringLiteral("Trim silence"), "scissors", Button::Ghost, true);
    tight->setToolTip(QStringLiteral("Keep from the first note to the end of the last"));
    auto* whole = new Button(QStringLiteral("Whole recording"), "undo", Button::Ghost, true);
    m_listen = new Button(QStringLiteral("Listen"), "play", Button::Secondary, true);
    m_listen->setToolTip(QStringLiteral("Hear the part kept, through Windows' MIDI synthesizer"));
    trimRow->addWidget(tight);
    trimRow->addWidget(whole);
    trimRow->addWidget(m_listen);
    v->addLayout(trimRow);
    connect(tight, &QAbstractButton::clicked, this, [this] {
        if (m_rec.notes.isEmpty()) return;
        qint64 end = 0;
        for (const RecordedNote& n : m_rec.notes) end = std::max(end, n.start + n.length);
        setTrim(m_rec.notes.first().start, end);
    });
    connect(whole, &QAbstractButton::clicked, this, [this] { setTrim(0, m_rec.duration); });
    connect(m_preview, &RecordingPreview::trimChanged, this, [this] { listen(false); refresh(); });
    connect(m_listen, &QAbstractButton::clicked, this, [this] { listen(!(m_player && m_player->playing())); });

    auto* sheetRow = new QHBoxLayout;
    sheetRow->addWidget(makeLabel(QStringLiteral("As a sheet, keys pressed within"), 12, QFont::Normal, "2"));
    m_chords = new Dropdown({"10 ms", "20 ms", "30 ms", "50 ms", "80 ms"}, QStringLiteral("%1 ms").arg(Paths::settings().value("recorder/chordWindowMs", 30).toInt()));
    m_chords->setDescriptions({"Only keys pressed together by shhh", "Very tight", "Chords you play by hand (recommended)", "Loose", "Very loose"});
    m_chords->setToolTip(QStringLiteral("Keys pressed this close together become one [chord] in the sheet; each still plays at its own time"));
    connect(m_chords, &Dropdown::changed, this, [](const QString& v) { Paths::settings().setValue("recorder/chordWindowMs", v.split(' ').first().toInt()); });
    sheetRow->addWidget(m_chords);
    sheetRow->addWidget(makeLabel(QStringLiteral("are a chord"), 12, QFont::Normal, "2"));
    sheetRow->addStretch(1);
    v->addLayout(sheetRow);

    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    auto* discardButton = new Button(isNew ? QStringLiteral("Discard") : QStringLiteral("Delete"), "trash", Button::Danger);
    discardButton->setObjectName("recordingDiscard");
    buttons->addWidget(discardButton);
    buttons->addStretch(1);
    auto* saveButton = new Button(QStringLiteral("Save"), "save");
    saveButton->setToolTip(QStringLiteral("Keep it in Recordings"));
    auto* editButton = new Button(QStringLiteral("Edit as sheet"), "pen");
    editButton->setToolTip(QStringLiteral("Keep it, make it a sheet and open that in Sheets to edit its notes"));
    auto* sheetButton = new Button(QStringLiteral("Save as sheet"), "sheets", Button::Primary);
    sheetButton->setToolTip(QStringLiteral("Keep it, and add it to your sheets — playable in the Autoplayer, editable like any sheet"));
    buttons->addWidget(saveButton);
    buttons->addWidget(editButton);
    buttons->addWidget(sheetButton);
    v->addLayout(buttons);
    connect(discardButton, &QAbstractButton::clicked, this, &RecordingReview::discard);
    connect(saveButton, &QAbstractButton::clicked, this, [this] {
        QString err;
        if (save(&err)) { toast(QStringLiteral("Saved to Recordings: “%1”").arg(m_rec.name), "record"); m_done = true; close(); }
        else notifyError(err);
    });
    auto asSheet = [this](bool open) {
        const RecordingSheet s = saveAsSheet(open);
        if (!s.ok) { notifyError(s.error); return; }
        toast(QStringLiteral("Saved as the sheet “%1”%2").arg(s.name, s.folded ? QStringLiteral(" · %1 notes moved by octaves to fit").arg(s.folded) : QString()), "sheets");
        m_done = true;
        close();
    };
    connect(sheetButton, &QAbstractButton::clicked, this, [asSheet] { asSheet(false); });
    connect(editButton, &QAbstractButton::clicked, this, [asSheet] { asSheet(true); });
    // A new recording starts trimmed to its notes.
    if (isNew && !recording.notes.isEmpty()) {
        qint64 end = 0;
        for (const RecordedNote& n : recording.notes) end = std::max(end, n.start + n.length);
        m_preview->setTrim(recording.notes.first().start, end);
    }
    refresh();
}

RecordingReview::~RecordingReview() {
    if (m_player) m_player->stop();
    keepIfUnchosen(true);
}

RecordingReview* RecordingReview::showFor(QWidget* parent, const Recording& recording, bool isNew) {
    auto* d = new RecordingReview(recording, isNew, parent);
    d->show();
    d->raise();
    return d;
}

void RecordingReview::setName(const QString& name) { m_name->setText(name); }

void RecordingReview::setTrim(qint64 from, qint64 to) {
    listen(false);
    m_preview->setTrim(from, to);
    refresh();
}

Recording RecordingReview::result() const {
    Recording r = m_rec.trimmed(m_preview->trimFrom(), m_preview->trimTo());
    const QString name = m_name->text().simplified();
    r.name = name.isEmpty() ? m_rec.name : name.left(120);
    return r;
}

void RecordingReview::refresh() {
    const Recording r = result();
    m_stats->setText(QStringLiteral("%1 · %2 note%3 · %4 chord%5 · %6 from shhh · %7 from your keys")
                         .arg(Recordings::preciseClock(m_rec.duration)).arg(m_rec.notes.size()).arg(m_rec.notes.size() == 1 ? "" : "s")
                         .arg(m_rec.chords(30)).arg(m_rec.chords(30) == 1 ? "" : "s").arg(m_rec.fromShhh()).arg(m_rec.fromKeys()));
    m_range->setText(QStringLiteral("Keeping %1 – %2 · %3 note%4").arg(Recordings::preciseClock(m_preview->trimFrom()), Recordings::preciseClock(m_preview->trimTo()))
                         .arg(r.notes.size()).arg(r.notes.size() == 1 ? "" : "s"));
}

void RecordingReview::listen(bool on) {
    if (!on) {
        if (m_player) m_player->stop();
        return;
    }
    if (!m_player) {
        m_player = new Transcribe::Preview(this);
        connect(m_player, &Transcribe::Preview::positionChanged, this, [this](double s) { m_preview->setPlayhead(m_preview->trimFrom() + qint64(s * 1000)); });
        connect(m_player, &Transcribe::Preview::stopped, this, [this] {
            m_preview->setPlayhead(-1);
            m_listen->setText(QStringLiteral("Listen"));
            m_listen->setIconName("play");
        });
    }
    QString err;
    if (!m_player->play(result().performance(), 0, &err)) { notifyError(err); return; }
    m_listen->setText(QStringLiteral("Stop"));
    m_listen->setIconName("stop");
}

bool RecordingReview::save(QString* error) {
    const Recording r = result();
    if (r.notes.isEmpty()) { if (error) *error = QStringLiteral("The part kept has no notes"); return false; }
    Recording keep = r;
    if (m_isNew) keep.name = RecordingStore::instance().uniqueName(keep.name);
    if (!RecordingStore::instance().save(keep, error)) return false;
    m_rec = keep;
    m_kept = true;
    return true;
}

RecordingSheet RecordingReview::saveAsSheet(bool openIt) {
    RecordingSheet out;
    if (!save(&out.error)) return out;
    const int window = m_chords->current().split(' ').first().toInt();
    out = makeSheet(m_rec, m_rec.name, window > 0 ? window : 30, Paths::settings().value("midi/fold", true).toBool());
    if (!out.ok) return out;
    m_sheetId = out.sheetId;
    RecordingStore::instance().setSheet(m_rec.id, out.sheetId);
    if (openIt) {
        emit Bus::instance().showMainWindow();
        navigateTo("sheets");
        emit Bus::instance().openSheet(out.sheetId);
    }
    return out;
}

void RecordingReview::discard() {
    if (m_isNew) {
        if (!m_rec.notes.isEmpty()
            && !Library::confirm(this, QStringLiteral("Discard recording"), QStringLiteral("Discard this recording?"),
                                 QStringLiteral("Its %1 notes are gone for good.").arg(m_rec.notes.size()), QStringLiteral("Discard")))
            return;
    } else {
        if (!Library::confirm(this, QStringLiteral("Delete recording"), QStringLiteral("Delete “%1”?").arg(m_rec.name),
                              QStringLiteral("A sheet made from it stays."), QStringLiteral("Delete")))
            return;
        RecordingStore::instance().remove(m_rec.id);
    }
    m_done = true;
    close();
}

void RecordingReview::reject() { close(); }   // Esc: as closing the window

// shhh closing (or the window it's over) with a new recording not yet kept: it's kept as it is.
void RecordingReview::keepIfUnchosen(bool quiet) {
    if (!m_isNew || m_done || m_kept || m_rec.notes.isEmpty()) return;
    m_done = true;
    QString err;
    if (save(&err) && !quiet) toast(QStringLiteral("Kept in Recordings: “%1”").arg(m_rec.name), "record");
}

void RecordingReview::closeEvent(QCloseEvent* e) {
    listen(false);
    // Closed without a choice: a new recording is kept, not lost.
    keepIfUnchosen();
    m_done = true;
    // Not QDialog's own close handling: it would call reject(), which closes (Esc goes there too).
    e->accept();
}

// =========================================================== RecordingsDialog
RecordingsDialog::RecordingsDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Recordings"));
    setAttribute(Qt::WA_DeleteOnClose);
    resize(620, 560);
    applyNativeTitleBar(this);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 18, 22, 18);
    v->setSpacing(12);
    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    head->addWidget(new IconTile("record", 40, 20));
    auto* hv = new QVBoxLayout;
    hv->setSpacing(2);
    hv->addWidget(makeLabel(QStringLiteral("Recordings"), 17, QFont::DemiBold));
    m_state = makeLabel({}, 12, QFont::Normal, "3");
    m_state->setObjectName("recordingsState");
    hv->addWidget(m_state);
    head->addLayout(hv, 1);
    m_pause = new Button(QStringLiteral("Pause"), "pause");
    m_record = new Button(QStringLiteral("Record"), "record", Button::Primary);
    m_record->setObjectName("recordingsRecord");
    head->addWidget(m_pause);
    head->addWidget(m_record);
    v->addLayout(head);
    connect(m_record, &QAbstractButton::clicked, this, [this] { Recordings::toggle(this); });
    connect(m_pause, &QAbstractButton::clicked, this, [] { Recordings::pauseOrResume(); });
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* inner = new QWidget;
    m_list = new QVBoxLayout(inner);
    m_list->setContentsMargins(0, 0, 4, 0);
    m_list->setSpacing(2);
    scroll->setWidget(inner);
    v->addWidget(scroll, 1);
    connect(&RecordingStore::instance(), &RecordingStore::changed, this, &RecordingsDialog::rebuild);
    connect(&SheetStore::instance(), &SheetStore::changed, this, &RecordingsDialog::rebuild);   // a sheet made or deleted
    connect(&Recorder::instance(), &Recorder::stateChanged, this, &RecordingsDialog::refreshRecorder);
    auto* tick = new QTimer(this);
    tick->setInterval(250);
    connect(tick, &QTimer::timeout, this, &RecordingsDialog::refreshRecorder);
    tick->start();
    rebuild();
    refreshRecorder();
}

RecordingsDialog* RecordingsDialog::showFor(QWidget* parent) {
    // One at a time: an open one comes forward.
    static QPointer<RecordingsDialog> open;
    if (open) { open->show(); open->raise(); open->activateWindow(); return open; }
    open = new RecordingsDialog(parent);
    open->show();
    return open;
}

void RecordingsDialog::refreshRecorder() {
    const auto& r = Recorder::instance();
    m_state->setText(Recordings::stateText());
    m_record->setText(r.busy() ? QStringLiteral("Stop") : QStringLiteral("Record"));
    m_record->setIconName(r.busy() ? "stop" : "record");
    m_pause->setVisible(r.busy());
    m_pause->setText(r.state() == Recorder::State::Paused ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    m_pause->setIconName(r.state() == Recorder::State::Paused ? "play" : "pause");
}

void RecordingsDialog::rebuild() {
    Library::clearLayout(m_list);
    const auto& all = RecordingStore::instance().all();
    if (all.isEmpty()) {
        m_list->addWidget(makeLabel(QStringLiteral("Nothing recorded yet. Press Record, play — with shhh or on your own keys — and Stop: "
                                                   "you choose then whether to keep it."), 12, QFont::Normal, "3", true));
    }
    for (const Recording& r : all) {
        auto* row = new QWidget;
        row->setObjectName("recordingRow");
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(4, 8, 4, 8);
        h->setSpacing(10);
        auto* t = new QVBoxLayout;
        t->setSpacing(2);
        const SheetEntry* sheet = r.sheetId.isEmpty() ? nullptr : SheetStore::instance().find(r.sheetId);
        {   // Its name, and whether it's a sheet yet — at a glance.
            auto* line = new QHBoxLayout;
            line->setSpacing(8);
            auto* name = new ElidedLabel;
            name->setElideMode(Qt::ElideRight);
            name->setFullText(r.name);
            name->setFont(uiFont(13, QFont::DemiBold));
            name->setMinimumWidth(40);
            line->addWidget(name, 1);
            auto* state = new Tag(sheet ? QStringLiteral("Sheet saved") : QStringLiteral("No sheet yet"), sheet ? Tag::Success : Tag::Warning, true);
            state->setObjectName(sheet ? "recordingSheetSaved" : "recordingUnsaved");
            state->setToolTip(sheet ? QStringLiteral("Made into the sheet “%1”").arg(sheet->name)
                                    : QStringLiteral("Kept in Recordings, not yet a sheet you can play or edit"));
            line->addWidget(state, 0, Qt::AlignVCenter);
            t->addLayout(line);
        }
        t->addWidget(makeLabel(QStringLiteral("%1 · %2 · %3 notes%4").arg(Library::relativeTime(r.created), Recordings::clock(r.duration)).arg(r.notes.size())
                                   .arg(sheet ? QStringLiteral(" · sheet “%1”").arg(sheet->name) : QString()), 12, QFont::Normal, "3", true));
        h->addLayout(t, 1);
        const QString id = r.id;
        auto* listen = new IconButton(m_playing == id ? "stop" : "play", m_playing == id ? QStringLiteral("Stop") : QStringLiteral("Listen"), 30, 16);
        connect(listen, &QAbstractButton::clicked, this, [this, id] {
            if (!m_player) {
                m_player = new Transcribe::Preview(this);
                connect(m_player, &Transcribe::Preview::stopped, this, [this] { m_playing.clear(); rebuild(); });
            }
            if (m_playing == id) { m_player->stop(); return; }
            const Recording* rr = RecordingStore::instance().find(id);
            QString err;
            if (!rr || !m_player->play(rr->performance(), 0, &err)) { if (!err.isEmpty()) notifyError(err); return; }
            m_playing = id;
            rebuild();
        });
        h->addWidget(listen);
        auto* open = new Button(QStringLiteral("Open"), "eye", Button::Secondary, true);
        open->setToolTip(QStringLiteral("See it, trim it, rename it, make it a sheet"));
        connect(open, &QAbstractButton::clicked, this, [this, id] {
            if (const Recording* rr = RecordingStore::instance().find(id)) RecordingReview::showFor(this, *rr, false);
        });
        h->addWidget(open);
        if (!sheet) {
            auto* save = new Button(QStringLiteral("Save sheet"), "sheets", Button::Primary, true);
            save->setObjectName("recordingSaveSheet");
            save->setToolTip(QStringLiteral("Make it a sheet — you name it — playable in the Autoplayer, editable like any sheet"));
            connect(save, &QAbstractButton::clicked, this, [this, id] { Recordings::saveSheet(this, id); });
            h->addWidget(save);
        }
        if (sheet) {
            auto* play = new Button(QStringLiteral("Play sheet"), "play", Button::Ghost, true);
            const QString sid = sheet->id;
            connect(play, &QAbstractButton::clicked, this, [this, sid] { Library::loadIntoAutoplayer(sid, this, false); toast(QStringLiteral("Loaded into the Autoplayer"), "play"); });
            h->addWidget(play);
        }
        auto* more = new IconButton("more", QStringLiteral("More"), 30, 16);
        const QString name = r.name, sheetId = sheet ? sheet->id : QString();
        connect(more, &QAbstractButton::clicked, this, [this, more, id, name, sheetId] {
            Menu m(this);
            m.add(QStringLiteral("Rename…"), "pen", {}, [this, id, name] {
                const auto n = Library::askText(this, QStringLiteral("Rename recording"), QStringLiteral("Name"), name, QStringLiteral("Rename"));
                QString err;
                if (n && !RecordingStore::instance().rename(id, *n, &err)) notifyError(err);
            });
            if (!sheetId.isEmpty())
                m.add(QStringLiteral("Open its sheet"), "sheets", {}, [sheetId] { emit Bus::instance().showMainWindow(); navigateTo("sheets"); emit Bus::instance().openSheet(sheetId); });
            m.add(QStringLiteral("Export MIDI…"), "download", {}, [this, id, name] {
                const Recording* rr = RecordingStore::instance().find(id);
                if (!rr) return;
                const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Export MIDI"),
                                                                  QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(name + QStringLiteral(".mid")),
                                                                  QStringLiteral("MIDI files (*.mid)"));
                if (path.isEmpty()) return;
                QSaveFile f(path);
                if (f.open(QIODevice::WriteOnly) && f.write(rr->toMidi()) > 0 && f.commit()) toast(QStringLiteral("MIDI saved"), "download");
                else notifyError(QStringLiteral("It couldn't be saved there"));
            });
            m.addSeparator();
            m.add(QStringLiteral("Delete"), "trash", {}, [this, id, name] {
                if (Library::confirm(this, QStringLiteral("Delete recording"), QStringLiteral("Delete “%1”?").arg(name),
                                     QStringLiteral("A sheet made from it stays."), QStringLiteral("Delete")))
                    RecordingStore::instance().remove(id);
            }, true);
            m.popupBelow(more, true);
        });
        h->addWidget(more);
        m_list->addWidget(row);
    }
    m_list->addStretch(1);
}
