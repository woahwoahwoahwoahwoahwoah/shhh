#include "ReaderPage.h"
#include "AudioRoll.h"
#include "YouTubeRow.h"
#include "core/Bus.h"
#include "core/Midi.h"
#include "core/Paths.h"
#include "core/OctaveMarks.h"
#include "core/SheetStore.h"
#include "core/audio/Analysis.h"
#include "core/audio/AudioMidi.h"
#include "core/audio/Decoder.h"
#include "core/audio/Playback.h"
#include "core/audio/Reading.h"
#include "core/youtube/Renewal.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Access.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/BracketOptions.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/transcribe/CheckPanel.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QClipboard>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QSaveFile>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QStackedWidget>
#include <QThread>
#include <QUndoCommand>
#include <QUndoStack>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace Audio;
using Transcribe::StageState;
using TranscribeUi::CheckPanel;
using TranscribeUi::label;
using TranscribeUi::Suggestion;

namespace {
QString clock(double s, bool tenths = true) {
    s = std::max(0.0, s);
    const int whole = int(std::floor(s + (tenths ? 0 : 0.5)));
    QString out = whole >= 3600 ? QStringLiteral("%1:%2:%3").arg(whole / 3600).arg((whole / 60) % 60, 2, 10, QLatin1Char('0')).arg(whole % 60, 2, 10, QLatin1Char('0'))
                                : QStringLiteral("%1:%2").arg(whole / 60).arg(whole % 60, 2, 10, QLatin1Char('0'));
    if (tenths) out += QStringLiteral(".%1").arg(std::min(9, int((s - std::floor(s)) * 10)));
    return out;
}

class Snapshot : public QUndoCommand {
public:
    Snapshot(const QString& what, Transcription before, Transcription after, std::function<void(const Transcription&)> apply)
        : QUndoCommand(what), m_before(std::move(before)), m_after(std::move(after)), m_apply(std::move(apply)) {}
    void undo() override { m_apply(m_before); }
    void redo() override { m_apply(m_after); }
private:
    Transcription m_before, m_after;
    std::function<void(const Transcription&)> m_apply;
};

struct GridChoice { const char* name; int division; const char* what; };
const QVector<GridChoice>& grids() {
    static const QVector<GridChoice> g = {
        {"Free", 0, "Anywhere, to the hundredth of a second"},
        {"Beats", 1, "Whole beats"},
        {"8ths", 2, "Half a beat"},
        {"Triplets", 3, "A third of a beat"},
        {"16ths", 4, "A quarter of a beat"},
        {"16th triplets", 6, "A sixth of a beat"},
        {"32nds", 8, "An eighth of a beat"}};
    return g;
}

QString statusWord(const QString& s) {
    if (s == QLatin1String("converted")) return QStringLiteral("Sheet made");
    if (s == QLatin1String("reviewed")) return QStringLiteral("Checked");
    if (s == QLatin1String("analyzed")) return QStringLiteral("Read");
    if (s == QLatin1String("failed")) return QStringLiteral("Failed");
    return s;
}
Tag::Tone statusTone(const QString& s) {
    if (s == QLatin1String("converted")) return Tag::Success;
    if (s == QLatin1String("failed")) return Tag::Danger;
    if (s == QLatin1String("reviewed")) return Tag::Info;
    return Tag::Neutral;
}

QStringList keyNames() {
    QStringList names;
    for (int m = kLowestMidi; m <= kHighestMidi; ++m) names << noteName(m);
    return names;
}

bool unsure(const Note& n) { return !n.edited && !n.added && n.confidence != Confidence::High; }
}

ReaderPage::ReaderPage(const Kind& kind) : Page(kind.id, kind.title, kind.subtitle, 1440), m_kind(kind) {
    m_settings = Settings::load(m_kind.group);
    m_undo = new QUndoStack(this);
    m_save.setSingleShot(true);
    m_save.setInterval(600);
    connect(&m_save, &QTimer::timeout, this, &ReaderPage::saveNow);
    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(350);
    connect(&m_previewTimer, &QTimer::timeout, this, &ReaderPage::updateSheetPreview);
    m_clock.setInterval(500);
    connect(&m_clock, &QTimer::timeout, this, [this] {
        if (const auto* now = working(); now && m_progressElapsed) m_progressElapsed->setText(clock(now->elapsedMs() / 1000.0, false));
    });
    m_playback = new Playback(this);
    m_playback->setVolume(std::clamp(Paths::settings().value(settingKey("volume"), 90).toInt(), 0, 100) / 100.0);
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
}

void ReaderPage::build() {
    m_views = {buildStart(), buildProgress(), buildReview()};
    if (QWidget* setup = buildSetup()) m_views << setup;
    for (QWidget* view : m_views) body()->addWidget(view);

    connect(&m_kind.store, &Store::changed, this, [this] { rebuildHistory(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { if (m_view == View::Review) refreshConverted(); });
    connect(m_undo, &QUndoStack::indexChanged, this, [this] { refreshTools(); });

    connect(m_playback, &Playback::ready, this, [this] {
        if (m_view == View::Setup) return;
        m_sourceMissing = false;
        m_sourceNote->hide();
        m_locate->hide();
        refreshTools();
    });
    connect(m_playback, &Playback::failed, this, [this](const QString& why) {
        if (m_view == View::Setup) return;
        m_sourceMissing = true;
        m_sourceNote->setText(say(QStringLiteral("%1. The notes can still be heard. To hear the recording, show shhh where it is.")).arg(why));
        m_sourceNote->show();
        m_locate->show();
        if (m_hear != Hear::Notes) setHear(Hear::Notes);
        refreshTools();
    });
    connect(m_playback, &Playback::positionChanged, this, [this](double s) {
        if (m_view != View::Review || m_hear == Hear::Notes) return;
        m_roll->setPlayhead(s, m_playback->playing());
        refreshTime();
        if (m_hear == Hear::Both && m_playback->playing() && m_preview.playing() && std::abs(m_preview.position() - s) > 0.12)
            m_preview.play(performance(m_t), s);
    });
    connect(m_playback, &Playback::playingChanged, this, [this](bool on) {
        if (!on && m_hear == Hear::Both) m_preview.stop();
        refreshTools();
    });
    connect(m_playback, &Playback::looped, this, [this](double a) {
        if (m_hear == Hear::Both && !m_t.notes.isEmpty()) m_preview.play(performance(m_t), a);
    });
    connect(&m_preview, &Transcribe::Preview::positionChanged, this, [this](double s) {
        if (m_hear != Hear::Notes) return;
        if (m_until > 0 && s >= m_until) {
            const bool loop = m_loop->isChecked() && m_roll->hasSection() && std::abs(m_until - m_roll->sectionEnd()) < 1e-6;
            if (loop) { m_preview.play(performance(m_t), m_roll->sectionStart()); return; }
            const double end = m_until;
            m_until = -1;
            m_preview.stop();
            m_roll->setPlayhead(end, false);
            refreshTime();
            return;
        }
        m_roll->setPlayhead(s, true);
        refreshTime();
    });
    connect(&m_preview, &Transcribe::Preview::stopped, this, [this] { refreshTools(); });
    connect(&YouTube::Renewal::instance(), &YouTube::Renewal::changed, this, &ReaderPage::renew);

    rebuildHistory();
    refreshReady();
    showView(View::Start);
    finish();
}

ReaderPage::~ReaderPage() {
    cancelCheck();
    m_preview.stop();
    if (m_playback) m_playback->close();
    saveNow();
}

void ReaderPage::activated() {
    refreshReady();
    rebuildHistory();
}

QString ReaderPage::say(QString text) const {
    if (m_kind.thing == QLatin1String("recording")) return text;
    QString capital = m_kind.thing;
    capital[0] = capital[0].toUpper();
    return text.replace(QLatin1String("recording"), m_kind.thing).replace(QLatin1String("Recording"), capital);
}

void ReaderPage::showView(View v) {
    m_view = v;
    for (int i = 0; i < m_views.size(); ++i) m_views[i]->setVisible(i == int(v));
    if (m_settingsBox) {
        QVBoxLayout* slot = v == View::Review ? m_reviewSlot : m_startSlot;
        if (slot->indexOf(m_settingsBox) < 0) {
            (slot == m_reviewSlot ? m_startSlot : m_reviewSlot)->removeWidget(m_settingsBox);
            slot->insertWidget(0, m_settingsBox);
            m_settingsBox->show();
        }
        if (m_head) {
            QVBoxLayout* at = v == View::Review ? m_reviewSlot : v == View::Setup && m_setupSlot ? m_setupSlot : m_headSlot;
            if (at != m_headAt) {
                (m_headAt ? m_headAt : m_headSlot)->removeWidget(m_head);
                at->insertWidget(0, m_head);
                m_head->show();
                m_headAt = at;
            }
        }
        if (auto* hint = m_settingsBox->findChild<QLabel*>(named("SettingsHint"))) hint->setVisible(v == View::Review);
    }
    verticalScrollBar()->setValue(0);
    QTimer::singleShot(0, this, [this] { verticalScrollBar()->setValue(0); });
    emit readingChanged();
}

QWidget* ReaderPage::buildSettings() {
    auto* w = new QWidget;
    w->setObjectName(named("Settings"));
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    auto save = [this] { m_settings.save(); };

    auto* hint = label(QStringLiteral("Changes to Finding notes and Beat apply when you analyze again: the notes are found again from what "
                                      "was heard, in a moment. Your corrections are replaced, and Undo brings them back."),
                       12, QFont::Normal, "3", true);
    hint->setObjectName(named("SettingsHint"));
    hint->hide();
    v->addWidget(hint);

    addFinding(v);

    auto* beat = new ::Panel("activity", QStringLiteral("Beat"), QStringLiteral("Tempo and bars: the grid notes snap to, and bars in the MIDI and the sheet"));
    beat->setObjectName(named("Beat"));
    {
        auto* bpm = new NumberField(30, 300, m_settings.bpm > 0 ? m_settings.bpm : 120, QStringLiteral(" BPM"), 1);
        bpm->setEnabled(m_settings.bpm > 0);
        auto* how = new SegmentedControl({"Find it", "Set it"}, m_settings.bpm > 0 ? 1 : 0);
        connect(how, &SegmentedControl::changed, this, [this, save, bpm](int i) {
            bpm->setEnabled(i == 1);
            m_settings.bpm = i == 1 ? bpm->value() : 0;
            save();
        });
        connect(bpm, &NumberField::valueChanged, this, [this, save, how](int value) { if (how->index() == 1) { m_settings.bpm = value; save(); } });
        auto* tempo = new QWidget;
        auto* th = new QHBoxLayout(tempo);
        th->setContentsMargins(0, 0, 0, 0);
        th->setSpacing(8);
        th->addWidget(how);
        th->addWidget(bpm);
        beat->body()->addWidget(new ControlRow(QStringLiteral("Tempo"), QStringLiteral("Found in the music, or the one you know it has"), tempo,
            Help{QStringLiteral("The tempo is found from how regularly notes start. Then each beat is placed where the notes fall."),
                 {}, QStringLiteral("Set it: when the tempo found is twice or half what you hear, or the music has no steady beat."), {}}));
        QStringList bars{QStringLiteral("Find it")};
        for (int n = 2; n <= 7; ++n) bars << QString::number(n);
        auto* per = new Dropdown(bars, m_settings.beatsPerBar ? QString::number(m_settings.beatsPerBar) : QStringLiteral("Find it"));
        connect(per, &Dropdown::changed, this, [this, save, per] { m_settings.beatsPerBar = per->currentIndex() <= 0 ? 0 : per->currentIndex() + 1; save(); });
        beat->body()->addWidget(new ControlRow(QStringLiteral("Beats a bar"), QStringLiteral("3 for a waltz, 4 for most music"), per,
            Help{QStringLiteral("Bars start where the low notes fall, as they usually do on the first beat."), {}, {},
                 QStringLiteral("Found: 3 or 4. Set it for anything else.")}));
    }
    v->addWidget(beat);

    auto* out = new ::Panel("save", QStringLiteral("Output"), QStringLiteral("The MIDI file and the shhh sheet"));
    out->setObjectName(named("Output"));
    {
        auto* saveMidi = new Toggle(m_settings.saveMidi);
        connect(saveMidi, &QAbstractButton::toggled, this, [this, save](bool on) { m_settings.saveMidi = on; save(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Save a MIDI file"), say(QStringLiteral("Each recording read also as a .mid file, named after it")), saveMidi,
            Help{QStringLiteral("After reading, a copy of the MIDI is saved in the folder below."), QStringLiteral("Off: the MIDI stays with the reading. Export it from there when you want it."), {}, {}}));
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
            Help{QStringLiteral("A file there already is never replaced: a number is added instead."), {}, {}, {}}));
        auto* tempo = new SegmentedControl({"Follow the beat", "One tempo"}, m_settings.followBeat ? 0 : 1);
        connect(tempo, &SegmentedControl::changed, this, [this, save](int i) { m_settings.followBeat = i == 0; save(); schedulePreview(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("MIDI tempo"), QStringLiteral("How bars in the MIDI and the sheet line up with the music"), tempo,
            Help{QStringLiteral("Every note keeps its time as played either way."),
                 QStringLiteral("One tempo: the MIDI has one steady tempo. Bars drift when the playing speeds up or slows down."),
                 QStringLiteral("Follow the beat: the tempo changes with every beat found, so every bar starts where it's heard."),
                 QStringLiteral("Without a steady beat, one tempo is used.")}));
        auto* keys = KeyRange::make(m_settings.keys);
        connect(keys, &Dropdown::changed, this, [this, save, keys] { m_settings.keys = KeyRange::chosen(keys); save(); schedulePreview(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Keys to import"), KeyRange::summary(), keys,
            Help{KeyRange::help(), {}, {}, QStringLiteral("The MIDI file itself keeps every note.")}));
        auto* range = new Dropdown({"Move by octaves", "Leave out"}, m_settings.foldOutOfRange ? "Move by octaves" : "Leave out");
        range->setDescriptions({"A note outside the keys imported moves by whole octaves until it fits", "A note outside the keys imported isn't in the sheet"});
        connect(range, &Dropdown::changed, this, [this, save, range] { m_settings.foldOutOfRange = range->currentIndex() == 0; save(); schedulePreview(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Notes outside the keys"), QStringLiteral("Notes lower or higher than the keys imported, as when importing a MIDI file"), range,
            Help{QStringLiteral("A piano has 88 keys, a game piano 61."), {}, {}, QStringLiteral("The MIDI file itself keeps every note.")}));
        auto* transpose = new NumberField(-24, 24, m_settings.transpose, QStringLiteral(" semitones"), 1);
        connect(transpose, &NumberField::valueChanged, this, [this, save](int value) { m_settings.transpose = value; save(); schedulePreview(); });
        out->body()->addWidget(new ControlRow(QStringLiteral("Transpose the sheet"), QStringLiteral("Move the sheet up or down, as when importing a MIDI file"), transpose,
            Help{QStringLiteral("Every note of the shhh sheet moves by this many semitones (12 is an octave)."),
                 QStringLiteral("Down: lower."), QStringLiteral("Up: higher."), QStringLiteral("The MIDI file and the notes here aren't transposed.")}));
        auto* brackets = new BracketOptions(m_settings.brackets);
        connect(brackets, &BracketOptions::changed, this, [this, save](const Midi::Brackets& b) { m_settings.brackets = b; save(); schedulePreview(); });
        out->body()->addWidget(brackets);
    }
    v->addWidget(out);
    for (::Panel* p : {beat, out}) p->setExpanded(false, false);
    return w;
}

void ReaderPage::rebuildHistory() {
    if (!m_historyList) return;
    Library::clearLayout(m_historyList);
    const auto& all = m_kind.store.all();
    m_historyClear->setVisible(!all.isEmpty());
    if (all.isEmpty()) {
        m_historyList->addWidget(label(say(QStringLiteral("Nothing read yet. Recordings you read are kept here to open again, export or "
                                                      "turn into sheets. The recordings themselves aren't copied.")), 12, QFont::Normal, "3", true));
        return;
    }
    for (const Record& r : all) {
        auto* row = new QWidget;
        row->setObjectName(named("Row"));
        auto* h = new QHBoxLayout(row);
        h->setContentsMargins(4, 8, 4, 8);
        h->setSpacing(12);
        h->addWidget(new IconTile(r.status == QLatin1String("failed") ? QStringLiteral("x") : m_kind.icon, 34, 16));
        auto* t = new QVBoxLayout;
        t->setSpacing(2);
        t->addWidget(label(nameFor(r), 13, QFont::DemiBold, nullptr, true));
        QStringList meta{r.link.isEmpty() ? r.sourceName : QStringLiteral("YouTube")};
        if (r.seconds > 0) meta << clock(r.seconds, false);
        meta << Library::relativeTime(r.modified.isValid() ? r.modified : r.created);
        if (r.notes) meta << QStringLiteral("%1 notes").arg(r.notes);
        if (r.bpm > 0 && r.status != QLatin1String("failed")) meta << QStringLiteral("%1 BPM").arg(std::lround(r.bpm));
        if (r.status == QLatin1String("failed") && !r.error.isEmpty()) meta << r.error;
        auto* sub = label(meta.join(QStringLiteral(" · ")), 12, QFont::Normal, "3", true);
        sub->setToolTip(r.link.isEmpty() ? QDir::toNativeSeparators(r.sourcePath) : r.link);
        t->addWidget(sub);
        h->addLayout(t, 1);
        h->addWidget(new Tag(statusWord(r.status), statusTone(r.status)));
        const QString id = r.id;
        const QString source = r.sourcePath, link = r.link;
        const bool there = sourceIsThere(r);
        const auto readAgain = [this, source, link, there](QString* err) { return there ? startFile(source, err) : startLink(link, err); };
        if (r.status == QLatin1String("failed")) {
            auto* again = new Button(QStringLiteral("Try again"), "refresh", Button::Secondary, true);
            again->setEnabled(there || !link.isEmpty());
            again->setToolTip(again->isEnabled() ? say(QStringLiteral("Read the recording again")) : say(QStringLiteral("The recording isn't there anymore")));
            connect(again, &QAbstractButton::clicked, this, [this, readAgain, id] {
                QString err;
                if (readAgain(&err)) m_kind.store.remove(id);
                else notifyError(err);
            });
            h->addWidget(again);
        } else {
            auto* open = new Button(QStringLiteral("Open"), "eye", Button::Secondary, true);
            open->setObjectName(named("Open"));
            connect(open, &QAbstractButton::clicked, this, [this, id] {
                QString err;
                if (!openRecord(id, &err)) notifyError(err);
            });
            h->addWidget(open);
        }
        auto* more = new IconButton("more", QStringLiteral("More"), 30, 16);
        const QString sheetId = r.sheetId;
        const QString name = nameFor(r);
        const bool hasMidi = QFileInfo::exists(m_kind.store.midiPath(id));
        connect(more, &QAbstractButton::clicked, this, [this, more, id, sheetId, name, hasMidi, link, there, readAgain] {
            Menu m(this);
            if (hasMidi)
                m.add(QStringLiteral("Export MIDI…"), "download", {}, [this, id, name] {
                    const QString path = QFileDialog::getSaveFileName(window(), QStringLiteral("Export MIDI"), QDir(m_settings.midiFolderOrDefault()).filePath(name + QStringLiteral(".mid")),
                                                                      QStringLiteral("MIDI files (*.mid)"));
                    if (path.isEmpty()) return;
                    QFile::remove(path);
                    if (QFile::copy(m_kind.store.midiPath(id), path)) toast(QStringLiteral("MIDI saved"), "download");
                    else notifyError(QStringLiteral("The MIDI file couldn't be saved there"));
                });
            if (!sheetId.isEmpty() && SheetStore::instance().find(sheetId))
                m.add(QStringLiteral("Open its sheet"), "sheets", {}, [sheetId] { navigateTo("sheets"); emit Bus::instance().openSheet(sheetId); });
            if (there || !link.isEmpty())
                m.add(say(QStringLiteral("Read the recording again")), "refresh", {}, [this, readAgain] {
                    QString err;
                    if (!readAgain(&err)) notifyError(err);
                });
            if (!link.isEmpty())
                m.add(QStringLiteral("Copy its YouTube link"), "link", {}, [link] {
                    QGuiApplication::clipboard()->setText(link);
                    toast(QStringLiteral("Link copied"), "link");
                });
            m.addSeparator();
            m.add(QStringLiteral("Delete"), "trash", {}, [this, id, name, link] {
                if (!Library::confirm(this, QStringLiteral("Delete reading"), QStringLiteral("Delete “%1”?").arg(name),
                                      link.isEmpty() ? say(QStringLiteral("Its notes, corrections and MIDI go. The recording and any sheet made from it stay."))
                                                     : QStringLiteral("Its notes, corrections, MIDI and the sound from YouTube go. Any sheet made from it stays."), QStringLiteral("Delete")))
                    return;
                if (m_recordId == id) closeReview();
                m_kind.store.remove(id);
            }, true);
            m.popupBelow(more, true);
        });
        h->addWidget(more);
        m_historyList->addWidget(row);
    }
}

QWidget* ReaderPage::buildProgress() {
    auto* card = new Card(QMargins(0, 4, 0, 0), false, 14);
    card->setClear();
    auto* head = new QHBoxLayout;
    head->setSpacing(14);
    head->addWidget(new IconTile(m_kind.icon, 40, 20), 0, Qt::AlignTop);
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
    m_progressBar = new TranscribeUi::ProgressLine;
    bar->addWidget(m_progressBar, 1);
    m_progressPercent = label(QStringLiteral("0%"), 12, QFont::DemiBold, "2");
    m_progressPercent->setMinimumWidth(40);
    m_progressPercent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    bar->addWidget(m_progressPercent);
    card->body()->addLayout(bar);
    card->body()->addSpacing(4);
    m_stageBox = new QVBoxLayout;
    m_stageBox->setSpacing(card->body()->spacing());
    card->body()->addLayout(m_stageBox);
    m_progressError = label({}, 13, QFont::Normal, nullptr, true);
    m_progressError->setObjectName(named("Error"));
    m_progressError->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_progressError->hide();
    card->body()->addWidget(m_progressError);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    m_back = new Button(QStringLiteral("Back"), "chevron-left", Button::Ghost);
    m_retry = new Button(QStringLiteral("Try again"), "refresh", Button::Primary);
    m_retry->setToolTip(say(QStringLiteral("Read the recording again")));
    m_renew = new Button({}, "download", Button::Primary);
    m_renew->setObjectName(named("Renew"));
    m_renew->setToolTip(QStringLiteral("yt-dlp gets the videos from YouTube. A newer one may know what YouTube has changed. It comes from its page on GitHub, and its checksum is compared"));
    m_report = new Button(QStringLiteral("Show details"), {}, Button::Ghost);
    m_report->setObjectName(named("Report"));
    m_report->setToolTip(QStringLiteral("The messages of the download, for finding out what went wrong"));
    m_cancel = new Button(QStringLiteral("Cancel"), "x", Button::Link);
    m_cancel->setObjectName(named("Cancel"));
    m_cancel->setToolTip(QStringLiteral("Stop reading: nothing is kept"));
    buttons->addWidget(m_back);
    buttons->addWidget(m_report);
    buttons->addWidget(m_retry);
    buttons->addWidget(m_renew);
    buttons->addWidget(m_cancel);
    card->body()->addLayout(buttons);
    connect(m_cancel, &QAbstractButton::clicked, this, &ReaderPage::stopWorking);
    connect(m_renew, &QAbstractButton::clicked, this, &ReaderPage::getNewerTool);
    connect(m_report, &QAbstractButton::clicked, this, [this] { YouTubeRow::showReport(this); });
    connect(m_retry, &QAbstractButton::clicked, this, [this] { if (QString err; !tryAgain(&err) && !err.isEmpty()) notifyError(err); });
    connect(m_back, &QAbstractButton::clicked, this, &ReaderPage::leaveProgress);
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->addWidget(card);
    v->addStretch(1);
    return w;
}

Transcribe::Steps* ReaderPage::working() const {
    if (m_fetch && (m_fetch->running() || !m_job)) return m_fetch.data();
    return m_job.data();
}

QString ReaderPage::workingOn() const {
    if (working() == m_fetch && m_fetch) return m_fetch->videoTitle().isEmpty() ? m_fetch->link().address() : m_fetch->videoTitle();
    return m_job ? QFileInfo(m_job->path()).fileName() : QString();
}

bool ReaderPage::tryAgain(QString* error) {
    auto* last = working();
    if (!last || last->running()) return false;
    if (last == m_fetch) return !m_fetch->succeeded() && startFetch(m_fetch->link(), m_fetchFor, error);
    const QString failedId = m_job->isAgain() ? QString() : m_job->record().id;
    if (!retry(error)) return false;
    if (!failedId.isEmpty()) m_kind.store.remove(failedId);
    return true;
}

void ReaderPage::leaveProgress() {
    const auto* now = working();
    if (m_view != View::Progress || m_renewing || (now && now->running())) return;
    forgetFetch();
    showView(comeBackTo());
    rebuildHistory();
}

void ReaderPage::stopWorking() {
    if (m_renewing) YouTube::Renewal::instance().cancel();
    else if (auto* now = working()) now->cancel();
}

bool ReaderPage::againMayHelp() const {
    const auto* now = working();
    if (!now || now->running() || now->succeeded() || m_renewing || now->error() == QLatin1String("Cancelled")) return false;
    return now != m_fetch || (m_fetch->newer().isEmpty() && m_fetch->trouble().againMayHelp);
}

QString ReaderPage::newerTool() const {
    const auto* now = working();
    return now && now == m_fetch && !now->running() && !now->succeeded() && !m_renewing ? m_fetch->newer() : QString();
}

void ReaderPage::getNewerTool() {
    auto& r = YouTube::Renewal::instance();
    m_renewing = true;
    r.get();
    if (r.busy()) return;
    m_renewing = false;
    r.look();
}

QString ReaderPage::whyFailed() const {
    const auto* now = working();
    if (!now) return {};
    if (now != m_fetch) return now->error();
    if (m_fetch->newer().isEmpty()) return m_fetch->error();
    if (m_renewFailed) return QStringLiteral("%1 The newer yt-dlp couldn't be fetched either: %2").arg(m_fetch->error(), YouTube::Renewal::instance().problem());
    return QStringLiteral("%1 A newer yt-dlp is out, the part of shhh that gets videos from YouTube. It may help.").arg(m_fetch->error());
}

void ReaderPage::onJobChanged() {
    auto* now = working();
    if (!now) return;
    const bool fetch = now == m_fetch;
    for (int i = 0; i < now->steps() && i < m_stageRows.size(); ++i) m_stageRows[i]->set(now->state(i), now->detail(i));
    const double p = now->progress();
    m_progressBar->setValue(p);
    m_progressPercent->setText(QStringLiteral("%1%").arg(int(std::floor(p * 100))));
    const bool running = now->running(), failed = !running && !now->succeeded() && now->error() != QLatin1String("Cancelled");
    if (fetch) m_progressTitle->setText(m_fetch->videoTitle().isEmpty() ? QStringLiteral("Getting a video from YouTube") : QStringLiteral("Downloading “%1”").arg(m_fetch->videoTitle()));
    const QString newer = newerTool();
    m_cancel->setVisible(running || m_renewing);
    m_cancel->setToolTip(m_renewing ? QStringLiteral("Stop getting the newer yt-dlp") : fetch ? QStringLiteral("Stop the download. Nothing is kept") : QStringLiteral("Stop reading: nothing is kept"));
    m_retry->setVisible(againMayHelp());
    m_retry->setToolTip(fetch ? QStringLiteral("Download it again") : say(QStringLiteral("Read the recording again")));
    m_renew->setVisible(!newer.isEmpty());
    if (!newer.isEmpty()) m_renew->setText(QStringLiteral("Get yt-dlp %1 and try again").arg(newer));
    m_report->setVisible(fetch && failed);
    m_back->setVisible(!running && !m_renewing);
    emit readingChanged();
}

void ReaderPage::renew() {
    if (!m_renewing) return;
    const auto& r = YouTube::Renewal::instance();
    using State = YouTube::Renewal::State;
    if (m_view != View::Progress || !m_fetch || m_fetch->running()) { m_renewing = false; return; }
    if (r.state() == State::Getting) {
        m_progressBar->setFailed(false);
        m_progressBar->setValue(r.part());
        m_progressPercent->setText(QStringLiteral("%1%").arg(int(std::floor(r.part() * 100))));
        m_progressTitle->setText(QStringLiteral("Getting yt-dlp %1").arg(r.newerVersion()));
        m_progressError->hide();
        for (Button* b : {m_retry, m_renew, m_back, m_report}) b->hide();
        m_cancel->show();
        emit readingChanged();
        return;
    }
    m_renewing = false;
    if (r.state() == State::Done) {
        toast(QStringLiteral("yt-dlp %1 is ready").arg(r.version()), "download");
        if (QString err; !startFetch(m_fetch->link(), m_fetchFor, &err)) notifyError(err);
        return;
    }
    m_renewFailed = r.state() == State::Failed;
    onJobChanged();
    showFailure(QStringLiteral("It couldn't be downloaded."), whyFailed());
}

void ReaderPage::showFailure(const QString& headline, const QString& why) {
    m_progressBar->setFailed(true);
    m_progressError->setText(QStringLiteral("<b>%1</b> %2").arg(headline, why.toHtmlEscaped()));
    m_progressError->setTextFormat(Qt::RichText);
    m_progressError->show();
}

void ReaderPage::onJobFinished(bool ok) {
    m_clock.stop();
    if (!m_job) return;
    onJobChanged();
    refreshReady();
    if (ok && finishedEmpty()) return;
    if (ok) {
        const bool again = m_job->isAgain() && m_recordId == m_job->record().id;
        const Transcription before = m_t;
        load(m_job->record(), m_job->transcription(), m_job->activations(), m_job->waveform());
        if (again) m_undo->push(new Snapshot(QStringLiteral("Read again"), before, m_t, [this](const Transcription& s) { setFromHistory(s); }));
        m_job->deleteLater();
        const int marked = m_t.count(Confidence::Medium) + m_t.count(Confidence::Low);
        if (m_t.notes.isEmpty()) notifyWarning(say(QStringLiteral("No notes were found in it. See About this recording for why")));
        else if (marked > m_t.notes.size() / 3) notifyWarning(QStringLiteral("Found %1 notes. %2 are unsure and marked").arg(m_t.notes.size()).arg(marked));
        else toast(marked ? QStringLiteral("Found %1 notes. The %2 to check are marked").arg(m_t.notes.size()).arg(marked)
                          : QStringLiteral("Found %1 notes").arg(m_t.notes.size()), m_kind.icon);
        if (m_check->automatic() && !m_t.notes.isEmpty()) if (QString err; !checkNotes(&err)) m_check->setProblem(err);
        return;
    }
    if (m_job->error() == QLatin1String("Cancelled")) {
        showView(comeBackTo());
        toast(m_recordId.isEmpty() ? QStringLiteral("Cancelled. Nothing was kept") : QStringLiteral("Cancelled. The notes are as they were"), "x");
        return;
    }
    showFailure(QStringLiteral("It couldn't be read."), m_job->error());
    emit readingChanged();
}

void ReaderPage::onFetchFinished(bool ok) {
    m_clock.stop();
    if (!m_fetch) return;
    onJobChanged();
    refreshReady();
    if (!ok && m_fetch->error() == QLatin1String("Cancelled")) {
        showView(comeBackTo());
        toast(m_fetchFor.isEmpty() ? QStringLiteral("Cancelled. Nothing was kept") : QStringLiteral("Cancelled. The notes are as they were"), "x");
        forgetFetch();
        return;
    }
    if (!ok) {
        showFailure(QStringLiteral("It couldn't be downloaded."), whyFailed());
        emit readingChanged();
        return;
    }
    const YouTube::Media media = m_fetch->media();
    forgetFetch();
    if (m_linkRow) m_linkRow->setText({});
    QString err;
    if (!m_fetchFor.isEmpty()) {
        const Record* found = m_kind.store.find(m_fetchFor);
        if (!found) { YouTube::Shelf::drop(media.path); showView(View::Start); return; }
        Record r = *found;
        const QString before = r.sourcePath;
        r.sourcePath = media.path;
        r.sourceName = QFileInfo(media.path).fileName();
        m_playback->close();
        m_kind.store.put(r);
        YouTube::Shelf::dropUnused(before);
        if (!openRecord(r.id, &err)) { showView(View::Start); notifyError(err); return; }
        toast(QStringLiteral("The video is here again"), m_kind.icon);
        return;
    }
    if (startFile(media.path, &err)) {
        if (m_kind.videos) toast(QStringLiteral("Downloaded “%1”. Check where the keys are, then read it").arg(media.title), "download");
        return;
    }
    YouTube::Shelf::dropUnused(media.path);
    showFailure(QStringLiteral("It couldn't be read."), err);
    m_back->show();
    emit readingChanged();
}

QWidget* ReaderPage::buildReview() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);

    auto* top = new Card(QMargins(20, 16, 20, 16), false, 10);
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(12);
        row->addWidget(new IconTile(m_kind.icon, 40, 20), 0, Qt::AlignTop);
        auto* t = new QVBoxLayout;
        t->setSpacing(2);
        m_title = label({}, 18, QFont::DemiBold, nullptr, true);
        m_title->setObjectName(named("Title"));
        m_meta = label({}, 12, QFont::Normal, "3", true);
        t->addWidget(m_title);
        t->addWidget(m_meta);
        row->addLayout(t, 1);
        auto* close = new Button(QStringLiteral("Close"), "x", Button::Ghost);
        close->setToolTip(QStringLiteral("Back to the start (corrections are saved)"));
        connect(close, &QAbstractButton::clicked, this, &ReaderPage::closeReview);
        row->addWidget(close, 0, Qt::AlignTop);
        top->body()->addLayout(row);
        auto* tags = new ChipFlow;
        tags->setSpacing(6, 6);
        m_tagNotes = new Tag({}, Tag::Neutral);
        m_tagSure = new Tag({}, Tag::Success, true);
        m_tagCheck = new Tag({}, Tag::Warning, true);
        m_tagDoubt = new Tag({}, Tag::Danger, true);
        m_tagBeat = new Tag({}, Tag::Info);
        m_tagSure->setToolTip(QStringLiteral("Heard clearly"));
        m_tagCheck->setToolTip(QStringLiteral("Worth a look: amber"));
        m_tagDoubt->setToolTip(QStringLiteral("Probably wrong: red"));
        for (Tag* tag : {m_tagNotes, m_tagSure, m_tagCheck, m_tagDoubt, m_tagBeat}) tags->add(tag);
        m_deleteDoubtful = new Button(QStringLiteral("Delete doubtful"), "trash", Button::Ghost, true);
        m_deleteDoubtful->setObjectName(named("DeleteDoubtful"));
        connect(m_deleteDoubtful, &QAbstractButton::clicked, this, &ReaderPage::deleteDoubtful);
        tags->add(m_deleteDoubtful);
        top->body()->addWidget(tags);
        auto* actions = new QHBoxLayout;
        actions->setSpacing(8);
        m_reanalyze = new Button(QStringLiteral("Analyze again"), "refresh");
        m_reanalyze->setObjectName(named("Reanalyze"));
        m_reanalyze->setToolTip(say(QStringLiteral("Find the notes again with the Finding notes and Beat settings below, from what was found in the recording "
                                               "(it isn't read again). Your corrections are replaced: Undo brings them back.")));
        connect(m_reanalyze, &QAbstractButton::clicked, this, [this] {
            QString err;
            if (!reanalyze(&err)) notifyError(err);
            else toast(QStringLiteral("Found %1 notes with the current settings").arg(m_t.notes.size()), "refresh");
        });
        auto* exportButton = new Button(QStringLiteral("Export"), "download");
        connect(exportButton, &QAbstractButton::clicked, this, [this, exportButton] {
            Menu m(this);
            m.add(QStringLiteral("MIDI file…"), "midi", {}, [this] { exportFrom(window()); });
            m.popupBelow(exportButton);
        });
        m_convert = new Button(QStringLiteral("Load"), "sheets", Button::Primary);
        m_convert->setObjectName(named("Convert"));
        m_convert->setToolTip(QStringLiteral("Load it as a shhh sheet, through shhh's MIDI import: the same timing, key mapping and range as importing a .mid file"));
        connect(m_convert, &QAbstractButton::clicked, this, &ReaderPage::convert);
        actions->addWidget(m_reanalyze);
        actions->addWidget(exportButton);
        actions->addWidget(m_convert);
        actions->addStretch(1);
        top->body()->addLayout(actions);
    }
    v->addWidget(top);

    m_converted = new Card(QMargins(18, 12, 18, 12), false, 8);
    m_converted->setObjectName(named("Converted"));
    {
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

    m_limitsCard = new Card(QMargins(18, 14, 18, 14), false, 6);
    m_limitsCard->setObjectName(named("Limits"));
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(12);
        row->addWidget(new IconTile("info", 30, 16), 0, Qt::AlignTop);
        auto* t = new QVBoxLayout;
        t->setSpacing(4);
        t->addWidget(label(say(QStringLiteral("About this recording")), 13, QFont::DemiBold));
        m_limitsText = label({}, 12, QFont::Normal, "2", true);
        m_limitsText->setTextFormat(Qt::RichText);
        t->addWidget(m_limitsText);
        row->addLayout(t, 1);
        m_limitsCard->body()->addLayout(row);
    }
    v->addWidget(m_limitsCard);

    if (QWidget* aside = buildAside()) v->addWidget(aside);
    v->addWidget(buildWorkspace());

    m_check = new CheckPanel(m_kind.prefix,
        say(QStringLiteral("Goes back to the recording and measures it: which keys' overtones really start at each moment, and when. It compares that with the notes "
                       "to find missing notes, wrong pitches, starts that are off and chords that were split. It only suggests. You decide.")));
    m_check->setAutomatic(Paths::settings().value(settingKey("autoCheck"), false).toBool());
    connect(m_check, &CheckPanel::automaticChanged, this, [this](bool on) { Paths::settings().setValue(settingKey("autoCheck"), on); });
    connect(m_check, &CheckPanel::check, this, [this] { QString err; if (!checkNotes(&err)) m_check->setProblem(err); });
    connect(m_check, &CheckPanel::cancel, this, [this] { cancelCheck(); m_findings.clear(); m_check->reset(); });
    connect(m_check, &CheckPanel::lookAt, this, &ReaderPage::showFinding);
    connect(m_check, &CheckPanel::apply, this, [this](int id) { applyFindings({id}); });
    connect(m_check, &CheckPanel::skip, this, [this](int id) { m_skipped.insert(id); m_roll->setGhosts({}); refreshFindings(); });
    connect(m_check, &CheckPanel::applyLikely, this, [this] {
        QList<int> ids;
        for (const Finding& f : findings()) if (f.likely()) ids << f.id;
        const int count = int(ids.size());
        if (applyFindings(ids)) toast(QStringLiteral("Applied %1 suggestion%2. Undo brings the notes back").arg(count).arg(count == 1 ? "" : "s"), "check");
    });
    v->addWidget(m_check);

    auto* lower = new ResponsiveRow(1000, 14);
    auto* settingsHolder = new QWidget;
    settingsHolder->setMinimumWidth(360);
    m_reviewSlot = new QVBoxLayout(settingsHolder);
    m_reviewSlot->setContentsMargins(0, 0, 0, 0);
    m_reviewSlot->addStretch(1);
    lower->box()->addWidget(settingsHolder, 2);
    auto* sheetCard = new Card(QMargins(16, 14, 16, 14), false, 8);
    sheetCard->setObjectName(named("SheetPreview"));
    {
        auto* head = new QHBoxLayout;
        head->addWidget(label(QStringLiteral("The sheet it makes"), 13, QFont::DemiBold));
        head->addStretch(1);
        m_sheetInfo = label({}, 12, QFont::Normal, "3");
        head->addWidget(m_sheetInfo);
        sheetCard->body()->addLayout(head);
        m_sheetView = new SheetEditor;
        m_sheetView->setViewer(true);
        m_sheetView->setObjectName(named("SheetText"));
        m_sheetView->setAccessibleName(QStringLiteral("The sheet it makes"));
        m_sheetView->setMinimumHeight(240);
        m_sheetView->setMaximumHeight(380);
        m_sheetView->followOctaveMarks([this] { return OctaveMarks::forStored(m_sheetView->toPlainText(), m_sheetTiming, OctaveMarks::Context::current()); });
        sheetCard->body()->addWidget(m_sheetView, 1);
        sheetCard->body()->addWidget(label(QStringLiteral("As Load will make it: shhh's MIDI import, with the Output settings. It follows every correction."),
                                           11, QFont::Normal, "3", true));
    }
    sheetCard->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    lower->box()->addWidget(sheetCard, 3, Qt::AlignTop);
    v->addWidget(lower);

    auto* undo = new QShortcut(QKeySequence::Undo, w, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(undo, &QShortcut::activated, this, &ReaderPage::undo);
    auto* redo = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Y")), w, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(redo, &QShortcut::activated, this, &ReaderPage::redo);
    auto* redo2 = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Z")), w, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(redo2, &QShortcut::activated, this, &ReaderPage::redo);
    return w;
}

QWidget* ReaderPage::buildWorkspace() {
    auto* card = new Card(QMargins(14, 12, 14, 12), false, 10);
    card->setObjectName(named("Workspace"));
    auto* row = new ResponsiveRow(900, 14);
    auto* main = new QWidget;
    auto* mv = new QVBoxLayout(main);
    mv->setContentsMargins(0, 0, 0, 0);
    mv->setSpacing(8);

    {
        auto* bar = new EndsRow;
        auto* t = bar->left();
        m_toStart = new IconButton("skip-back", QStringLiteral("To the start (Home)"), 32, 16);
        connect(m_toStart, &QAbstractButton::clicked, this, [this] { seek(m_roll->hasSection() ? m_roll->sectionStart() : 0); });
        m_playButton = new IconButton("play", QStringLiteral("Play (Space)"), 40, 20);
        m_playButton->setObjectName(named("Play"));
        connect(m_playButton, &QAbstractButton::clicked, this, [this] { playing() ? pause() : play(); });
        m_time = label(QStringLiteral("0:00.0 / 0:00.0"), 14, QFont::DemiBold);
        m_time->setObjectName(named("Time"));
        QFont tf = m_time->font();
        tf.setFeature(QFont::Tag("tnum"), 1);
        m_time->setFont(tf);
        m_time->setMinimumWidth(124);
        t->addWidget(m_toStart);
        t->addWidget(m_playButton);
        t->addWidget(m_time);
        t = bar->right();
        t->addWidget(label(QStringLiteral("Hear"), 12, QFont::Normal, "2"));
        m_hearControl = new SegmentedControl({say(QStringLiteral("Recording")), QStringLiteral("Both"), QStringLiteral("Notes")}, 0);
        m_hearControl->setObjectName(named("Hear"));
        m_hearControl->setAccessibleName(QStringLiteral("What to hear"));
        m_hearControl->setToolTip(say(QStringLiteral("The recording itself, the notes found (through Windows' MIDI synthesizer), or both together to compare")));
        connect(m_hearControl, &SegmentedControl::changed, this, [this](int i) { setHear(Hear(i)); });
        t->addWidget(m_hearControl);
        t->addSpacing(6);
        auto* volumeIcon = new IconView("sound", 16, "3");
        volumeIcon->setToolTip(say(QStringLiteral("The recording's volume")));
        t->addWidget(volumeIcon);
        m_volume = new Slider(0, 100, int(std::lround(m_playback->volume() * 100)), 0);
        m_volume->setFixedWidth(90);
        m_volume->setAccessibleName(say(QStringLiteral("The recording's volume")));
        m_volume->setToolTip(say(QStringLiteral("The recording's volume")));
        connect(m_volume, &Slider::valueChanged, this, [this](int v) { m_playback->setVolume(v / 100.0); });
        connect(m_volume, &Slider::committed, this, [this](int v) { Paths::settings().setValue(settingKey("volume"), v); });
        t->addWidget(m_volume);
        mv->addWidget(bar);
    }
    {
        auto* bar = new EndsRow;
        auto* t = bar->left();
        m_loop = new Toggle(false);
        m_loop->setObjectName(named("Loop"));
        m_loop->setAccessibleName(QStringLiteral("Loop the section"));
        m_loop->setToolTip(QStringLiteral("Play the marked section over and over"));
        connect(m_loop, &QAbstractButton::toggled, this, [this](bool on) {
            if (m_roll->hasSection()) m_playback->setSection(m_roll->sectionStart(), m_roll->sectionEnd(), on);
        });
        t->addWidget(m_loop);
        t->addWidget(label(QStringLiteral("Loop"), 12, QFont::Normal, "2"));
        m_playSection = new Button(QStringLiteral("Play section"), "repeat", Button::Ghost, true);
        m_playSection->setObjectName(named("PlaySection"));
        m_playSection->setToolTip(QStringLiteral("Drag across the waveform to mark a section (double-click: a bar)"));
        connect(m_playSection, &QAbstractButton::clicked, this, [this] {
            if (!m_roll->hasSection()) return;
            pause();
            m_roll->setPlayhead(m_roll->sectionStart(), false);
            play();
        });
        t->addWidget(m_playSection);
        t = bar->right();
        m_heard = new Toggle(Paths::settings().value(settingKey("showHeard"), true).toBool());
        m_heard->setObjectName(named("Heard"));
        m_heard->setAccessibleName(m_kind.videos ? QStringLiteral("What was seen") : QStringLiteral("What was heard"));
        m_heard->setToolTip(m_kind.videos ? QStringLiteral("Show how brightly keys were seen lit (and heard, where its sound was listened to), faintly, behind the notes")
                                           : QStringLiteral("Show what the note model heard, faintly, behind the notes: where a note was missed or added, it shows"));
        connect(m_heard, &QAbstractButton::toggled, this, [this](bool on) { m_roll->setShowHeard(on); Paths::settings().setValue(settingKey("showHeard"), on); });
        m_heardLabel = label(m_kind.videos ? QStringLiteral("What was seen") : QStringLiteral("What was heard"), 12, QFont::Normal, "2");
        t->addWidget(m_heardLabel);
        t->addWidget(m_heard);
        t->addSpacing(8);
        auto* out = new IconButton("minus", QStringLiteral("Zoom out (−)"), 30, 16);
        auto* fit = new IconButton("fit", say(QStringLiteral("The whole recording")), 30, 16);
        auto* in = new IconButton("plus", QStringLiteral("Zoom in (+)"), 30, 16);
        connect(out, &QAbstractButton::clicked, this, [this] { m_roll->zoomBy(1 / 1.6); });
        connect(fit, &QAbstractButton::clicked, this, [this] { m_roll->fit(); });
        connect(in, &QAbstractButton::clicked, this, [this] { m_roll->zoomBy(1.6); });
        t->addWidget(out);
        t->addWidget(fit);
        t->addWidget(in);
        mv->addWidget(bar);
    }
    {
        auto* s = new QHBoxLayout;
        s->setSpacing(8);
        m_sourceNote = label({}, 12, QFont::Normal, "2", true);
        m_sourceNote->setObjectName(named("SourceNote"));
        m_sourceNote->hide();
        m_locate = new Button(say(QStringLiteral("Locate recording…")), "folder", Button::Secondary, true);
        m_locate->setToolTip(say(QStringLiteral("The recording moved: show shhh where it is now")));
        m_locate->hide();
        connect(m_locate, &QAbstractButton::clicked, this, [this] {
            const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Where is %1?").arg(m_record.sourceName), QString(), mediaFilter());
            if (path.isEmpty()) return;
            QString err;
            if (!locateSource(path, &err)) notifyError(err);
        });
        s->addWidget(m_sourceNote, 1);
        s->addWidget(m_locate);
        mv->addLayout(s);
    }
    m_roll = new AudioRoll;
    m_roll->setObjectName(named("Roll"));
    m_roll->setMinimumHeight(470);
    m_roll->setGrid(4);
    m_roll->setShowHeard(m_heard->isChecked());
    mv->addWidget(m_roll, 1);
    connect(m_roll, &AudioRoll::seekRequested, this, [this](double s) { seek(s); });
    connect(m_roll, &AudioRoll::playheadMoved, this, [this] { refreshTime(); });
    connect(m_roll, &AudioRoll::sectionChanged, this, [this](double a, double b) {
        m_playback->setSection(a, b, m_loop->isChecked());
        refreshTools();
    });
    connect(m_roll, &AudioRoll::selectionChanged, this, [this] { refreshInspector(); refreshTools(); });
    connect(m_roll, &AudioRoll::playRequested, this, [this] { playing() ? pause() : play(); });
    connect(m_roll, &AudioRoll::auditionRequested, this, [this](int midi) { m_preview.audition(midi); });
    connect(m_roll, &AudioRoll::contextMenuRequested, this, &ReaderPage::showContextMenu);
    connect(m_roll, &AudioRoll::editRequested, this, &ReaderPage::editSelected);
    connect(m_roll, &AudioRoll::moveRequested, this, [this](const QList<int>& ids, double dt, int semitones) {
        edit(ids.size() == 1 ? QStringLiteral("Move note") : QStringLiteral("Move notes"), [&](Transcription* t) {
            bool any = false;
            for (int id : ids)
                if (Note* n = t->find(id)) {
                    const double len = n->length();
                    n->start = std::max(0.0, n->start + dt);
                    n->end = n->start + len;
                    n->midi = std::clamp(n->midi + semitones, kLowestMidi, kHighestMidi);
                    n->edited = true;
                    any = true;
                }
            t->sort();
            return any;
        });
    });
    connect(m_roll, &AudioRoll::resizeRequested, this, [this](int id, double start, double end) {
        edit(QStringLiteral("Change length"), [&](Transcription* t) {
            Note* n = t->find(id);
            if (!n || end - start < 0.01) return false;
            n->start = std::max(0.0, start);
            n->end = std::max(n->start + 0.01, end);
            n->edited = true;
            t->sort();
            return true;
        });
    });
    connect(m_roll, &AudioRoll::addRequested, this, [this](double start, double end, int midi) {
        int added = 0;
        if (edit(QStringLiteral("Add note"), [&](Transcription* t) {
                Note n;
                n.id = t->nextId++;
                n.midi = std::clamp(midi, kLowestMidi, kHighestMidi);
                n.start = std::max(0.0, start);
                n.end = std::max(n.start + 0.02, end);
                n.velocity = 80;
                n.attack = n.strength = 1;
                n.added = true;
                added = n.id;
                t->notes << n;
                t->sort();
                return true;
            })) {
            select({added});
            m_preview.audition(midi);
        }
    });
    {
        auto* bar = new EndsRow(6);
        auto* e = bar->left();
        m_tool = new SegmentedControl({"Select", "Draw"}, 0);
        m_tool->setObjectName(named("Tool"));
        m_tool->setAccessibleName(QStringLiteral("Tool"));
        m_tool->setToolTip(QStringLiteral("Select: click and drag notes (double-click an empty spot adds one). Draw: drag on an empty spot to add a note"));
        connect(m_tool, &SegmentedControl::changed, this, [this](int i) { m_roll->setTool(i == 1 ? AudioRoll::Tool::Draw : AudioRoll::Tool::Select); });
        e->addWidget(m_tool);
        e->addSpacing(8);
        e->addWidget(label(QStringLiteral("Grid"), 12, QFont::Normal, "2"));
        QStringList names, tips;
        for (const GridChoice& g : grids()) { names << QString::fromLatin1(g.name); tips << QString::fromLatin1(g.what); }
        const int savedGrid = Paths::settings().value(settingKey("grid"), 4).toInt();
        QString current = QStringLiteral("16ths");
        for (const GridChoice& g : grids()) if (g.division == savedGrid) current = QString::fromLatin1(g.name);
        m_grid = new Dropdown(names, current);
        m_grid->setObjectName(named("Grid"));
        m_grid->setAccessibleName(QStringLiteral("Grid"));
        m_grid->setDescriptions(tips);
        m_grid->setToolTip(QStringLiteral("What notes snap to when they're moved, resized or added (hold Alt for none), and what Snap to grid uses"));
        connect(m_grid, &Dropdown::changed, this, [this] {
            const int division = grids().value(m_grid->currentIndex()).division;
            m_roll->setGrid(division);
            Paths::settings().setValue(settingKey("grid"), division);
            refreshTools();
        });
        m_roll->setGrid(grids().value(m_grid->currentIndex()).division);
        e->addWidget(m_grid);
        e->addSpacing(8);
        auto tool = [&](IconButton*& b, const QString& icon, const QString& tip, const QString& name, std::function<void()> fn) {
            b = new IconButton(icon, tip, 32, 16);
            b->setObjectName(name);
            connect(b, &QAbstractButton::clicked, this, fn);
            e->addWidget(b);
        };
        tool(m_chordButton, "chord", QStringLiteral("Make a chord: the selected notes start together (C)"), named("Chord"), [this] { editSelected(QStringLiteral("chord"), 0); });
        tool(m_mergeButton, "merge", QStringLiteral("Merge: notes of one pitch become one note (M)"), named("Merge"), [this] { editSelected(QStringLiteral("merge"), 0); });
        tool(m_splitButton, "scissors", QStringLiteral("Split at the playhead (S)"), named("Split"), [this] { editSelected(QStringLiteral("split"), 0); });
        tool(m_snapButton, "magnet", QStringLiteral("Snap to grid: the selected notes' starts and ends onto the grid (Q)"), named("Snap"), [this] { editSelected(QStringLiteral("snap"), 0); });
        tool(m_deleteButton, "trash", QStringLiteral("Delete (Delete)"), named("Delete"), [this] { editSelected(QStringLiteral("delete"), 0); });
        e = bar->right();
        m_undoButton = new IconButton("undo", QStringLiteral("Nothing to undo"), 32, 16);
        m_redoButton = new IconButton("redo", QStringLiteral("Nothing to redo"), 32, 16);
        m_undoButton->setObjectName(named("Undo"));
        m_redoButton->setObjectName(named("Redo"));
        connect(m_undoButton, &QAbstractButton::clicked, this, &ReaderPage::undo);
        connect(m_redoButton, &QAbstractButton::clicked, this, &ReaderPage::redo);
        e->addWidget(m_undoButton);
        e->addWidget(m_redoButton);
        mv->addWidget(bar);
        const Palette& p = Theme::p();
        auto* legend = label(QStringLiteral("<span style='color:%1'>■</span> sure &nbsp; <span style='color:%2'>□</span> check it &nbsp; "
                                            "<span style='color:%3'>□</span> doubtful &nbsp; · dot: checked, changed or added by you &nbsp; "
                                            "· shading: what was %4 &nbsp; · Ctrl+wheel zooms, Shift+wheel moves through the keys")
                                 .arg(p.accent.name(), p.warning.name(), p.danger.name(), m_kind.videos ? QStringLiteral("seen or heard") : QStringLiteral("heard")),
                             11, QFont::Normal, "3", true);
        legend->setTextFormat(Qt::RichText);
        mv->addWidget(legend);
    }
    row->box()->addWidget(main, 1);
    auto* side = buildInspector();
    side->setMinimumWidth(280);
    side->setMaximumWidth(310);
    connect(row, &ResponsiveRow::directionChanged, side, [side](bool horizontal) { side->setMaximumWidth(horizontal ? 310 : QWIDGETSIZE_MAX); });
    row->box()->addWidget(side, 0);
    card->body()->addWidget(row);

    struct Key { const char* seq; const char* kind; };
    for (const Key& k : {Key{"C", "chord"}, Key{"M", "merge"}, Key{"S", "split"}, Key{"Q", "snap"}, Key{"Return", "ok"}, Key{"N", "next"}}) {
        auto* sc = new QShortcut(QKeySequence(QString::fromLatin1(k.seq)), m_roll, nullptr, nullptr, Qt::WidgetShortcut);
        const QString kind = QString::fromLatin1(k.kind);
        connect(sc, &QShortcut::activated, this, [this, kind] {
            if (kind == QLatin1String("next")) selectNextToCheck();
            else editSelected(kind, 0);
        });
    }
    return card;
}

QWidget* ReaderPage::buildInspector() {
    auto* card = new Card(QMargins(14, 12, 14, 12), false, 8);
    card->setObjectName(named("Inspector"));
    m_inspector = new QStackedWidget;
    {
        auto* none = new QWidget;
        auto* v = new QVBoxLayout(none);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(8);
        v->addWidget(label(QStringLiteral("Check the notes"), 14, QFont::DemiBold));
        v->addWidget(label(say(QStringLiteral("Click a note to see how surely it was found and correct it. Amber notes are worth a look. Red ones "
                                          "are probably wrong. Mark a section on the waveform and hear the recording and the notes together.")),
                           12, QFont::Normal, "2", true));
        m_toCheck = label({}, 12, QFont::DemiBold, "2");
        m_toCheck->setObjectName(named("ToCheck"));
        v->addWidget(m_toCheck);
        auto* next = new Button(QStringLiteral("Next to check"), "chevron-right", Button::Primary, true);
        next->setObjectName(named("NextToCheck"));
        next->setToolTip(QStringLiteral("The next note marked unsure (N)"));
        connect(next, &QAbstractButton::clicked, this, &ReaderPage::selectNextToCheck);
        v->addWidget(next, 0, Qt::AlignLeft);
        v->addSpacing(4);
        m_overview = label({}, 12, QFont::Normal, "3", true);
        m_overview->setTextFormat(Qt::RichText);
        m_overview->setObjectName(named("Overview"));
        v->addWidget(m_overview);
        v->addStretch(1);
        m_inspector->addWidget(none);
    }
    {
        auto* one = new QWidget;
        auto* v = new QVBoxLayout(one);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(8);
        auto* head = new QHBoxLayout;
        m_noteTitle = label({}, 18, QFont::DemiBold);
        m_noteTitle->setObjectName(named("NoteTitle"));
        head->addWidget(m_noteTitle);
        head->addStretch(1);
        m_noteTag = new Tag({}, Tag::Neutral, true);
        head->addWidget(m_noteTag);
        v->addLayout(head);
        m_noteWhere = label({}, 12, QFont::Normal, "2", true);
        v->addWidget(m_noteWhere);
        m_noteHeard = label({}, 12, QFont::Normal, "3", true);
        v->addWidget(m_noteHeard);
        m_noteDoubts = label({}, 12, QFont::Normal, nullptr, true);
        m_noteDoubts->setTextFormat(Qt::RichText);
        m_noteDoubts->setObjectName(named("NoteDoubts"));
        v->addWidget(m_noteDoubts);
        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(8);
        grid->setVerticalSpacing(6);
        int r = 0;
        auto steps = [this](const QString& downTip, const QString& upTip, const QString& kind) {
            auto* box = new QWidget;
            auto* h = new QHBoxLayout(box);
            h->setContentsMargins(0, 0, 0, 0);
            h->setSpacing(4);
            auto* down = new IconButton("minus", downTip, 30, 14);
            auto* up = new IconButton("plus", upTip, 30, 14);
            connect(down, &QAbstractButton::clicked, this, [this, kind] { editSelected(kind, -1); });
            connect(up, &QAbstractButton::clicked, this, [this, kind] { editSelected(kind, 1); });
            h->addWidget(down);
            h->addWidget(up);
            h->addStretch(1);
            return box;
        };
        auto rowLabel = [&](const QString& s) { grid->addWidget(label(s, 12, QFont::Normal, "2"), r, 0); };
        rowLabel(QStringLiteral("Pitch"));
        grid->addWidget(steps(QStringLiteral("A semitone lower (↓)"), QStringLiteral("A semitone higher (↑)"), QStringLiteral("pitch")), r++, 1);
        rowLabel(QStringLiteral("Octave"));
        grid->addWidget(steps(QStringLiteral("An octave lower (Shift+↓)"), QStringLiteral("An octave higher (Shift+↑)"), QStringLiteral("octave")), r++, 1);
        rowLabel(QStringLiteral("Timing"));
        grid->addWidget(steps(QStringLiteral("Earlier, by the grid (←)"), QStringLiteral("Later, by the grid (→)"), QStringLiteral("move")), r++, 1);
        rowLabel(QStringLiteral("Length"));
        grid->addWidget(steps(QStringLiteral("Shorter, by the grid (Shift+←)"), QStringLiteral("Longer, by the grid (Shift+→)"), QStringLiteral("length")), r++, 1);
        rowLabel(QStringLiteral("Velocity"));
        m_noteVelocity = new NumberField(1, 127, 80, {}, 5);
        nameControl(m_noteVelocity, QStringLiteral("Velocity"));
        m_noteVelocity->setToolTip(QStringLiteral("How hard it's played (1 to 127): its loudness in the MIDI"));
        connect(m_noteVelocity, &NumberField::valueChanged, this, [this](int value) {
            if (m_building) return;
            const QList<int> ids = m_roll->selection();
            edit(QStringLiteral("Change velocity"), [&](Transcription* t) {
                bool any = false;
                for (int id : ids) if (Note* n = t->find(id); n && n->velocity != value) { n->velocity = value; n->edited = true; any = true; }
                return any;
            });
        });
        grid->addWidget(m_noteVelocity, r++, 1);
        grid->setColumnStretch(1, 1);
        v->addLayout(grid);
        m_noteOk = new Button(QStringLiteral("Looks right"), "check", Button::Secondary, true);
        m_noteOk->setObjectName(named("LooksRight"));
        m_noteOk->setToolTip(QStringLiteral("Mark it as checked: it no longer counts as unsure (Enter)"));
        connect(m_noteOk, &QAbstractButton::clicked, this, [this] { editSelected(QStringLiteral("ok"), 0); });
        auto* next = new Button(QStringLiteral("Next"), "chevron-right", Button::Ghost, true);
        next->setToolTip(QStringLiteral("The next note to check (N)"));
        connect(next, &QAbstractButton::clicked, this, &ReaderPage::selectNextToCheck);
        auto* hear = new Button(QStringLiteral("Hear it"), "play", Button::Ghost, true);
        hear->setObjectName(named("HearIt"));
        hear->setToolTip(say(QStringLiteral("Play the recording around this note (or the notes, in Notes)")));
        connect(hear, &QAbstractButton::clicked, this, [this] { playAround(m_roll->current()); });
        auto* remove = new Button(QStringLiteral("Delete"), "trash", Button::Danger, true);
        remove->setToolTip(QStringLiteral("Remove this note (Delete)"));
        connect(remove, &QAbstractButton::clicked, this, [this] { editSelected(QStringLiteral("delete"), 0); });
        auto* first = new QHBoxLayout;
        first->setSpacing(6);
        first->addWidget(m_noteOk);
        first->addWidget(next);
        first->addStretch(1);
        auto* second = new QHBoxLayout;
        second->setSpacing(6);
        second->addWidget(hear);
        second->addStretch(1);
        second->addWidget(remove);
        v->addLayout(first);
        v->addLayout(second);
        v->addStretch(1);
        m_inspector->addWidget(one);
    }
    {
        auto* many = new QWidget;
        auto* v = new QVBoxLayout(many);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(8);
        m_manyTitle = label({}, 16, QFont::DemiBold);
        m_manyTitle->setObjectName(named("ManyTitle"));
        v->addWidget(m_manyTitle);
        m_manyWhere = label({}, 12, QFont::Normal, "2", true);
        v->addWidget(m_manyWhere);
        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(6);
        grid->setVerticalSpacing(6);
        grid->setColumnStretch(2, 1);
        auto add = [&](int r, int c, const QString& text, const QString& icon, const QString& tip, const QString& kind, Button::Variant variant = Button::Secondary) {
            auto* b = new Button(text, icon, variant, true);
            b->setToolTip(tip);
            connect(b, &QAbstractButton::clicked, this, [this, kind] {
                if (kind == QLatin1String("hear")) {
                    const QList<int> ids = m_roll->selection();
                    double a = 1e18, b2 = 0;
                    for (int id : ids) if (const Note* n = m_t.find(id)) { a = std::min(a, n->start); b2 = std::max(b2, n->end); }
                    if (b2 > a) {
                        pause();
                        m_roll->setSection(std::max(0.0, a - 0.3), b2 + 0.3);
                        m_playback->setSection(m_roll->sectionStart(), m_roll->sectionEnd(), m_loop->isChecked());
                        m_roll->setPlayhead(m_roll->sectionStart(), false);
                        play();
                    }
                    return;
                }
                editSelected(kind, 0);
            });
            grid->addWidget(b, r, c);
            return b;
        };
        add(0, 0, QStringLiteral("Make a chord"), "chord", QStringLiteral("They start together (C)"), QStringLiteral("chord"));
        m_manyMerge = add(0, 1, QStringLiteral("Merge"), "merge", QStringLiteral("Notes of one pitch become one note (M)"), QStringLiteral("merge"));
        add(1, 0, QStringLiteral("Snap to grid"), "magnet", QStringLiteral("Starts and ends onto the grid (Q)"), QStringLiteral("snap"));
        m_manyOk = add(1, 1, QStringLiteral("Looks right"), "check", QStringLiteral("Mark them all as checked (Enter)"), QStringLiteral("ok"));
        add(2, 0, QStringLiteral("Hear them"), "play", QStringLiteral("Mark them as the section and play it"), QStringLiteral("hear"));
        add(2, 1, QStringLiteral("Delete"), "trash", QStringLiteral("Remove them (Delete)"), QStringLiteral("delete"), Button::Danger);
        v->addLayout(grid);
        v->addStretch(1);
        m_inspector->addWidget(many);
    }
    auto fitPages = [this](int current) {
        for (int i = 0; i < m_inspector->count(); ++i)
            m_inspector->widget(i)->setSizePolicy(QSizePolicy::Preferred, i == current ? QSizePolicy::Preferred : QSizePolicy::Ignored);
        m_inspector->updateGeometry();
    };
    connect(m_inspector, &QStackedWidget::currentChanged, this, fitPages);
    fitPages(0);
    card->body()->addWidget(m_inspector);
    card->body()->addStretch(1);
    return card;
}

bool ReaderPage::openRecord(const QString& id, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    const Record* r = m_kind.store.find(id);
    if (!r) return fail(QStringLiteral("That reading isn't there anymore"));
    Transcription t;
    QString err;
    if (!m_kind.store.loadTranscription(id, &t, &err)) return fail(err);
    Activations a;
    Waveform w;
    if (!m_kind.store.loadAnalysis(id, &a, &w, &err)) { a = Activations{}; w = Waveform{}; notifyWarning(err); }
    load(*r, t, a, w);
    return true;
}

void ReaderPage::load(const Record& r, const Transcription& t, const Activations& a, const Waveform& w) {
    pause();
    saveNow();
    m_recordId = r.id;
    m_record = r;
    m_t = t;
    m_act = a;
    m_wave = w;
    m_undo->clear();
    m_dirty = false;
    m_sourceMissing = false;
    m_sourceNote->hide();
    m_locate->hide();
    m_roll->setData(&m_t, &m_wave, &m_act);
    m_roll->setPlayhead(0, false);
    m_playback->open(r.sourcePath);
    m_reanalyze->setEnabled(canFindAgain());
    loaded();
    forgetCheck();
    showView(View::Review);
    changed(false);
    updateSheetPreview();
    m_roll->setFocus();
}

void ReaderPage::closeReview() {
    pause();
    saveNow();
    m_playback->close();
    closing();
    m_recordId.clear();
    m_record = Record{};
    m_t = Transcription{};
    m_act = Activations{};
    m_wave = Waveform{};
    m_undo->clear();
    forgetCheck();
    m_roll->setData(&m_t, &m_wave, &m_act);
    showView(View::Start);
    rebuildHistory();
}

bool ReaderPage::edit(const QString& what, const std::function<bool(Transcription*)>& change) {
    if (m_view != View::Review || m_recordId.isEmpty()) return false;
    Transcription after = m_t;
    if (!change(&after)) return false;
    assess(&after, m_settings);
    after.limits = limitations(after, m_wave, m_settings);
    m_undo->push(new Snapshot(what, m_t, after, [this](const Transcription& s) { setFromHistory(s); }));
    return true;
}

void ReaderPage::setFromHistory(const Transcription& t) {
    m_t = t;
    m_roll->refresh();
    changed(true);
}

bool ReaderPage::canUndo() const { return m_undo->canUndo(); }
bool ReaderPage::canRedo() const { return m_undo->canRedo(); }

void ReaderPage::undo() { if (m_view == View::Review) m_undo->undo(); }
void ReaderPage::redo() { if (m_view == View::Review) m_undo->redo(); }

void ReaderPage::changed(bool save) {
    if (save) {
        m_dirty = true;
        m_save.start();
    }
    m_roll->refresh();
    refreshHeader();
    refreshInspector();
    refreshTools();
    refreshConverted();
    refreshTime();
    refreshFindings();
    schedulePreview();
    emit readingChanged();
}

void ReaderPage::saveNow() {
    m_save.stop();
    if (!m_dirty || m_recordId.isEmpty()) return;
    m_dirty = false;
    auto& store = m_kind.store;
    store.saveTranscription(m_recordId, m_t);
    MidiOptions o;
    o.followBeat = m_settings.followBeat;
    o.title = nameFor(m_record);
    o.pedals = true;
    store.saveMidi(m_recordId, toMidi(m_t, o));
    const Record* current = store.find(m_recordId);
    Record r = current ? *current : m_record;
    r.notes = int(m_t.notes.size());
    r.high = m_t.count(Confidence::High);
    r.medium = m_t.count(Confidence::Medium);
    r.low = m_t.count(Confidence::Low);
    r.bpm = m_t.beats.bpm;
    if (r.status != QLatin1String("converted")) r.status = QStringLiteral("reviewed");
    r.modified = QDateTime::currentDateTime();
    m_record = r;
    store.put(r);
}

bool ReaderPage::reanalyze(QString* error) {
    if (m_recordId.isEmpty()) { if (error) *error = say(QStringLiteral("No recording is open")); return false; }
    if (!canFindAgain()) { if (error) *error = say(QStringLiteral("What was found in the recording is missing: read it again")); return false; }
    const Transcription fresh = findAgain();
    m_undo->push(new Snapshot(QStringLiteral("Analyze again"), m_t, fresh, [this](const Transcription& s) { setFromHistory(s); }));
    m_roll->setSelection({}, false);
    return true;
}

void ReaderPage::exportFrom(QWidget* host) {
    const QString path = QFileDialog::getSaveFileName(host, QStringLiteral("Export MIDI"),
                                                      QDir(m_settings.midiFolderOrDefault()).filePath(nameFor(m_record) + QStringLiteral(".mid")),
                                                      QStringLiteral("MIDI files (*.mid)"));
    if (path.isEmpty()) return;
    QString err;
    if (exportMidiTo(path, &err)) toast(QStringLiteral("MIDI saved: %1").arg(QFileInfo(path).fileName()), "download");
    else notifyError(err);
}

bool ReaderPage::exportMidiTo(const QString& path, QString* error) {
    if (m_t.notes.isEmpty()) { if (error) *error = QStringLiteral("There are no notes to export"); return false; }
    MidiOptions o;
    o.followBeat = m_settings.followBeat;
    o.title = nameFor(m_record);
    o.pedals = true;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(toMidi(m_t, o)) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("The MIDI file couldn't be saved there");
        return false;
    }
    return true;
}

Transcribe::SheetConversion ReaderPage::makeSheet(bool replaceExisting, bool leaveOutDoubtful) {
    saveNow();
    Transcription t = m_t;
    if (leaveOutDoubtful) t.notes.removeIf([](const Note& n) { return unsure(n) && n.confidence == Confidence::Low; });
    const Transcribe::SheetConversion c = toSheet(t, m_record, m_settings, replaceExisting ? m_record.sheetId : QString());
    if (c.ok) {
        auto& store = m_kind.store;
        const Record* current = store.find(m_recordId);
        Record r = current ? *current : m_record;
        r.sheetId = c.sheetId;
        r.status = QStringLiteral("converted");
        r.modified = QDateTime::currentDateTime();
        m_record = r;
        store.put(r);
        refreshConverted();
    }
    return c;
}

void ReaderPage::deleteDoubtful() {
    int doubtful = 0, checked = 0;
    for (const Note& n : m_t.notes) {
        if (n.confidence != Confidence::Low) continue;
        if (unsure(n)) ++doubtful; else ++checked;
    }
    if (!doubtful) return;
    if (!Library::confirm(this, QStringLiteral("Delete doubtful notes"),
                          QStringLiteral("Delete the %1 doubtful note%2?").arg(doubtful).arg(doubtful == 1 ? "" : "s"),
                          QStringLiteral("Only notes marked doubtful (red) go%1. Undo brings them back.")
                              .arg(checked ? QStringLiteral(", and the %1 you checked, changed or added stay").arg(checked) : QString()),
                          QStringLiteral("Delete them")))
        return;
    const int before = int(m_t.notes.size());
    if (!edit(QStringLiteral("Delete doubtful notes"), [](Transcription* t) {
            return t->notes.removeIf([](const Note& n) { return unsure(n) && n.confidence == Confidence::Low; }) > 0;
        }))
        return;
    toast(QStringLiteral("Deleted %1 doubtful note%2").arg(before - int(m_t.notes.size())).arg(before - int(m_t.notes.size()) == 1 ? "" : "s"), "trash");
}

int ReaderPage::doubtful() const {
    int count = 0;
    for (const Note& n : m_t.notes) count += unsure(n) && n.confidence == Confidence::Low;
    return count;
}

void ReaderPage::convert() { convertFrom(this, m_convert, [this] { selectNextToCheck(); }); }

void ReaderPage::convertFrom(QWidget* host, QWidget* anchor, const std::function<void()>& check, const std::function<void(const QString&)>& made, bool loads) {
    const int doubtful = this->doubtful();
    bool leaveOut = false;
    if (doubtful) {
        const int answer = Library::choose(host, QStringLiteral("Doubtful notes"),
                                           QStringLiteral("%1 note%2 still marked doubtful.").arg(doubtful).arg(doubtful == 1 ? " is" : "s are"),
                                           QStringLiteral("They were heard only faintly, or may be overtones or other sounds. Put them in the sheet anyway, or leave them out?"),
                                           {{QStringLiteral("Keep them")}, {QStringLiteral("Leave them out"), {}, {}, true}, {QStringLiteral("Check them first")}}, 2);
        if (answer == 2 || answer < 0) {
            if (check) check();
            return;
        }
        leaveOut = answer == 1;
    }
    auto run = [this, leaveOut, made, loads](bool replace) {
        const Transcribe::SheetConversion c = makeSheet(replace, leaveOut);
        if (!c.ok) { notifyError(c.error); return; }
        QString extra;
        if (c.folded) extra = QStringLiteral(" · %1 moved by octaves to fit").arg(c.folded);
        if (c.dropped) extra += QStringLiteral(" · %1 outside the keys left out").arg(c.dropped);
        if (!loads || !extra.isEmpty())
            toast(QStringLiteral("%1 “%2”%3").arg(c.replaced ? QStringLiteral("Updated") : QStringLiteral("Saved as sheet"), c.name, extra), "sheets");
        if (made) made(c.sheetId);
    };
    const SheetEntry* existing = m_record.sheetId.isEmpty() ? nullptr : SheetStore::instance().find(m_record.sheetId);
    if (!existing) { run(false); return; }
    Menu m(host);
    if (loads) m.addChoice(QStringLiteral("Load “%1”").arg(existing->name), QStringLiteral("As it is in your library now"), false, [made, id = existing->id] { if (made) made(id); });
    m.addChoice(QStringLiteral("Update “%1”").arg(existing->name), QStringLiteral("Its notes become these (a version of it is kept)"), false, [run] { run(true); });
    m.addChoice(QStringLiteral("Make a new sheet"), QStringLiteral("“%1” stays as it is").arg(existing->name), false, [run] { run(false); });
    m.popupBelow(anchor, true);
}

bool ReaderPage::checkNotes(QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (m_view != View::Review || m_recordId.isEmpty()) return fail(say(QStringLiteral("No recording is open")));
    if (m_act.isEmpty()) return fail(say(QStringLiteral("What was found in the recording is missing: read it again")));
    const QString path = m_record.sourcePath;
    if (!QFileInfo(path).isFile()) return fail(say(QStringLiteral("The recording isn't at %1 anymore, and it's needed to check against. Locate it above")).arg(QDir::toNativeSeparators(path)));
    cancelCheck();
    m_findings.clear();
    m_skipped.clear();
    m_roll->setGhosts({});
    m_check->setChecking(0);
    const auto cancel = std::make_shared<std::atomic_bool>(false);
    m_checkCancel = cancel;
    const QPointer<ReaderPage> page(this);
    auto* thread = QThread::create([page, cancel, path, t = m_t, a = m_act, s = m_settings] {
        auto tell = [page, cancel, last = std::make_shared<double>(-1)](double v) {
            if (v - *last < 0.01 && v < 1) return;
            *last = v;
            QMetaObject::invokeMethod(qApp, [page, cancel, v] { if (page && page->m_checkCancel == cancel) page->m_check->setChecking(v); }, Qt::QueuedConnection);
        };
        QVector<qint16> sound;
        sound.reserve(qsizetype(t.duration * kSampleRate) + kSampleRate);
        QString problem;
        SourceInfo info;
        const bool heard = decode(path, [&](const float* x, qint64 n) {
            for (qint64 i = 0; i < n; ++i) sound << qint16(std::lround(std::clamp(x[i], -1.0f, 1.0f) * 32767.0f));
            tell(0.3 * std::min(1.0, double(sound.size()) / std::max(1.0, t.duration * kSampleRate)));
            return !cancel->load();
        }, cancel.get(), &info, &problem);
        QVector<Finding> found;
        if (heard && !cancel->load()) found = Audio::checkNotes(t, a, sound, s, cancel.get(), [&](double v) { tell(0.3 + 0.7 * v); });
        QMetaObject::invokeMethod(qApp, [page, cancel, heard, problem, found] {
            if (!page || page->m_checkCancel != cancel) return;
            page->m_checkCancel.reset();
            if (!heard) { page->m_check->setProblem(page->say(QStringLiteral("The recording couldn't be opened to check against: %1")).arg(problem)); return; }
            page->m_findings = found;
            page->refreshFindings();
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
    return true;
}

void ReaderPage::cancelCheck() {
    if (m_checkCancel) m_checkCancel->store(true);
    m_checkCancel.reset();
}

void ReaderPage::forgetCheck() {
    cancelCheck();
    m_findings.clear();
    m_skipped.clear();
    m_roll->setGhosts({});
    m_check->reset();
}

QVector<Finding> ReaderPage::findings() const {
    QVector<Finding> out;
    for (const Finding& f : m_findings) if (!m_skipped.contains(f.id) && stillApplies(m_t, f)) out << f;
    return out;
}

void ReaderPage::refreshFindings() {
    if (checking() || (m_findings.isEmpty() && m_check->state() != CheckPanel::State::Checking)) return;
    static const QStringList kinds{QStringLiteral("Missing note"), QStringLiteral("Pitch"), QStringLiteral("Extra note"),
                                   QStringLiteral("Timing"), QStringLiteral("Chord"), QStringLiteral("Right")};
    QVector<Suggestion> all;
    for (const Finding& f : findings()) all << Suggestion{f.id, f.likely(), kinds.value(int(f.kind)), f.title, f.why, f.fix, clock(f.at)};
    m_check->setResults(all);
}

void ReaderPage::showFinding(int id) {
    for (const Finding& f : m_findings) {
        if (f.id != id) continue;
        QList<int> ids;
        QVector<AudioRoll::Ghost> ghosts;
        double from = f.at, to = f.at + 0.4;
        for (const Finding::Change& c : f.changes) {
            if (c.id && m_t.find(c.id)) ids << c.id;
            if (!c.remove && (!c.id || c.midi != c.wasMidi || c.start != c.wasStart || c.end != c.wasEnd)) ghosts << AudioRoll::Ghost{c.midi, c.start, c.end};
            if (f.kind != Finding::Kind::Right) { from = std::min(from, c.start); to = std::max(to, std::min(c.end, c.start + 1.5)); }
        }
        m_roll->setSelection(ids, true);
        m_roll->setGhosts(ghosts);
        m_roll->reveal(f.at);
        ensureWidgetVisible(m_roll, 0, 40);
        pause();
        const double a = std::max(0.0, from - 0.4), b = to + 0.3;
        m_roll->setPlayhead(a, false);
        if (m_playback->isReady() && m_hear != Hear::Notes) {
            m_playback->setSection(a, b, false);
            m_playback->seek(a);
            m_playback->play();
        }
        refreshTools();
        return;
    }
}

bool ReaderPage::applyFindings(const QList<int>& ids) {
    QVector<Finding> chosen;
    for (const Finding& f : findings()) if (ids.contains(f.id)) chosen << f;
    if (chosen.isEmpty()) return false;
    m_roll->setGhosts({});
    return edit(chosen.size() == 1 ? chosen.first().fix : QStringLiteral("Apply %1 suggestions").arg(chosen.size()), [&chosen](Transcription* t) {
        bool any = false;
        for (const Finding& f : chosen) any |= applyFinding(t, f);
        return any;
    });
}

bool ReaderPage::locateSource(const QString& path, QString* error) {
    const QFileInfo fi(path);
    if (!fi.isFile()) { if (error) *error = QStringLiteral("%1 isn't there").arg(fi.fileName()); return false; }
    if (!m_record.sourceHash.isEmpty() && fingerprint(path) != m_record.sourceHash
        && !Library::confirm(this, say(QStringLiteral("Another recording?")), say(QStringLiteral("“%1” isn't the recording that was read.")).arg(fi.fileName()),
                             QStringLiteral("Its sound differs from the one the notes came from, so they may not line up. Use it anyway?"), QStringLiteral("Use it")))
        return false;
    auto& store = m_kind.store;
    const Record* current = store.find(m_recordId);
    Record r = current ? *current : m_record;
    r.sourcePath = fi.absoluteFilePath();
    r.sourceName = fi.fileName();
    r.modified = QDateTime::currentDateTime();
    m_record = r;
    store.put(r);
    m_sourceMissing = false;
    m_sourceNote->hide();
    m_locate->hide();
    m_playback->open(r.sourcePath);
    return true;
}

void ReaderPage::select(const QList<int>& ids) { m_roll->setSelection(ids, true); }

void ReaderPage::selectNextToCheck() {
    if (m_t.notes.isEmpty()) return;
    const Note* current = m_t.find(m_roll->current());
    const double after = current ? current->start : -1;
    const int currentId = current ? current->id : 0;
    const Note* first = nullptr;
    const Note* next = nullptr;
    for (const Note& n : m_t.notes) {
        if (!unsure(n)) continue;
        if (!first) first = &n;
        if (!next && (n.start > after + 1e-9 || (std::abs(n.start - after) <= 1e-9 && n.id > currentId && current))) next = &n;
    }
    const Note* pick = next ? next : first;
    if (!pick) {
        toast(QStringLiteral("Nothing left to check"), "check");
        return;
    }
    select({pick->id});
    if (!playing()) m_roll->setPlayhead(std::max(0.0, pick->start - 0.3), false);
    m_roll->setFocus();
}

void ReaderPage::editSelected(const QString& kind, int amount) {
    const QList<int> ids = m_roll->selection();
    if (ids.isEmpty()) return;
    if (kind == QLatin1String("pitch") || kind == QLatin1String("octave")) {
        const int by = kind == QLatin1String("octave") ? 12 * amount : amount;
        int sound = 0;
        if (edit(kind == QLatin1String("octave") ? QStringLiteral("Change octave") : QStringLiteral("Change pitch"), [&](Transcription* t) {
                bool any = false;
                for (int id : ids)
                    if (Note* n = t->find(id)) {
                        const int to = n->midi + by;
                        if (to < kLowestMidi || to > kHighestMidi) continue;
                        n->midi = to;
                        n->edited = true;
                        sound = to;
                        any = true;
                    }
                return any;
            }) && ids.size() == 1)
            m_preview.audition(sound);
    } else if (kind == QLatin1String("move") || kind == QLatin1String("length")) {
        const bool length = kind == QLatin1String("length");
        edit(length ? QStringLiteral("Change length") : QStringLiteral("Move note"), [&](Transcription* t) {
            bool any = false;
            for (int id : ids)
                if (Note* n = t->find(id)) {
                    if (length) {
                        const double end = n->end + amount * m_roll->gridStep(n->end);
                        if (end - n->start < 0.02) continue;
                        n->end = end;
                    } else {
                        const double step = m_roll->gridStep(n->start);
                        const double start = n->start + amount * step;
                        if (start < 0) continue;
                        const double len = n->length();
                        n->start = m_roll->grid() > 0 ? m_roll->snap(start) : start;
                        n->end = n->start + len;
                    }
                    n->edited = true;
                    any = true;
                }
            t->sort();
            return any;
        });
    } else if (kind == QLatin1String("delete")) {
        int nextId = 0;
        double lastStart = -1;
        for (int id : ids) if (const Note* n = m_t.find(id)) lastStart = std::max(lastStart, n->start);
        for (const Note& n : m_t.notes) if (!ids.contains(n.id) && n.start > lastStart) { nextId = n.id; break; }
        if (edit(ids.size() == 1 ? QStringLiteral("Delete note") : QStringLiteral("Delete notes"), [&](Transcription* t) {
                const qsizetype before = t->notes.size();
                t->notes.removeIf([&](const Note& n) { return ids.contains(n.id); });
                return t->notes.size() != before;
            }))
            m_roll->setSelection(nextId ? QList<int>{nextId} : QList<int>{}, false);
    } else if (kind == QLatin1String("ok")) {
        const bool single = ids.size() == 1;
        if (edit(single ? QStringLiteral("Mark as checked") : QStringLiteral("Mark notes as checked"), [&](Transcription* t) {
                bool any = false;
                for (int id : ids) if (Note* n = t->find(id); n && !n->edited && !n->added) { n->edited = true; any = true; }
                return any;
            }) && single)
            selectNextToCheck();
    } else if (kind == QLatin1String("chord")) {
        if (ids.size() < 2) return;
        edit(QStringLiteral("Make a chord"), [&](Transcription* t) {
            double first = 1e18, sum = 0;
            int count = 0;
            for (int id : ids) if (const Note* n = t->find(id)) { first = std::min(first, n->start); sum += n->start; ++count; }
            if (count < 2) return false;
            const double at = m_roll->grid() > 0 ? m_roll->snap(sum / count) : first;
            for (int id : ids)
                if (Note* n = t->find(id)) {
                    const double len = n->length();
                    n->start = at;
                    n->end = std::max(n->end, at + std::min(len, 0.05));
                    if (n->end <= n->start + 0.01) n->end = n->start + len;
                    n->edited = true;
                }
            t->sort();
            return true;
        });
    } else if (kind == QLatin1String("merge")) {
        edit(QStringLiteral("Merge notes"), [&](Transcription* t) {
            QHash<int, QList<int>> byPitch;
            for (int id : ids) if (const Note* n = t->find(id)) byPitch[n->midi] << id;
            bool any = false;
            for (auto it = byPitch.begin(); it != byPitch.end(); ++it) {
                if (it->size() < 2) continue;
                Note* keep = nullptr;
                double start = 1e18, end = 0;
                int velocity = 0;
                for (int id : *it) {
                    Note* n = t->find(id);
                    start = std::min(start, n->start);
                    end = std::max(end, n->end);
                    velocity = std::max(velocity, n->velocity);
                    if (!keep || n->start < keep->start) keep = n;
                }
                const int keepId = keep->id;
                keep->start = start;
                keep->end = end;
                keep->velocity = velocity;
                keep->edited = true;
                t->notes.removeIf([&](const Note& n) { return it->contains(n.id) && n.id != keepId; });
                any = true;
            }
            t->sort();
            return any;
        });
    } else if (kind == QLatin1String("split")) {
        const double at = m_roll->playhead();
        edit(QStringLiteral("Split notes"), [&](Transcription* t) {
            bool any = false;
            const QVector<Note> notes = t->notes;
            for (const Note& n : notes) {
                if (!ids.contains(n.id) || at <= n.start + 0.01 || at >= n.end - 0.01) continue;
                Note* first = t->find(n.id);
                first->end = at;
                first->edited = true;
                Note second = n;
                second.id = t->nextId++;
                second.start = at;
                second.edited = true;
                second.added = false;
                t->notes << second;
                any = true;
            }
            t->sort();
            return any;
        });
    } else if (kind == QLatin1String("snap")) {
        if (m_roll->grid() <= 0) { notifyWarning(QStringLiteral("Choose a grid first (it's Free now)")); return; }
        const int division = m_roll->grid();
        edit(QStringLiteral("Snap to grid"), [&](Transcription* t) { return quantize(t, ids, division, 1.0) > 0; });
    }
}

void ReaderPage::showContextMenu(const QPoint& global) {
    const QList<int> ids = m_roll->selection();
    Menu m(this);
    if (!ids.isEmpty()) {
        m.add(QStringLiteral("Hear it"), "play", {}, [this] { playAround(m_roll->current()); });
        m.add(QStringLiteral("Looks right"), "check", QStringLiteral("Enter"), [this] { editSelected(QStringLiteral("ok"), 0); });
        m.addSeparator();
        if (ids.size() > 1) m.add(QStringLiteral("Make a chord"), "chord", QStringLiteral("C"), [this] { editSelected(QStringLiteral("chord"), 0); });
        if (m_mergeButton->isEnabled()) m.add(QStringLiteral("Merge"), "merge", QStringLiteral("M"), [this] { editSelected(QStringLiteral("merge"), 0); });
        if (m_splitButton->isEnabled()) m.add(QStringLiteral("Split at the playhead"), "scissors", QStringLiteral("S"), [this] { editSelected(QStringLiteral("split"), 0); });
        if (m_roll->grid() > 0) m.add(QStringLiteral("Snap to grid"), "magnet", QStringLiteral("Q"), [this] { editSelected(QStringLiteral("snap"), 0); });
        m.addSeparator();
        m.add(QStringLiteral("Delete"), "trash", QStringLiteral("Del"), [this] { editSelected(QStringLiteral("delete"), 0); }, true);
    } else {
        m.add(QStringLiteral("Select all"), "check", QStringLiteral("Ctrl+A"), [this] { m_roll->selectAll(); });
        m.add(QStringLiteral("Next to check"), "chevron-right", QStringLiteral("N"), [this] { selectNextToCheck(); });
    }
    m.exec(global);
}

void ReaderPage::setHear(Hear h) {
    pause();
    m_hear = h;
    if (m_hearControl->index() != int(h)) m_hearControl->setIndex(int(h), false);
    refreshTools();
}

bool ReaderPage::playing() const { return m_playback->playing() || m_preview.playing(); }

double ReaderPage::position() const {
    if (m_hear != Hear::Notes && m_playback->isReady()) return m_playback->position();
    return m_preview.playing() ? m_preview.position() : std::max(0.0, m_roll->playhead());
}

double ReaderPage::length() const { return std::max(m_t.duration, m_playback ? m_playback->duration() : 0.0); }

void ReaderPage::play() {
    if (m_recordId.isEmpty()) return;
    if (m_hear != Hear::Notes && !m_playback->isReady()) {
        if (m_sourceMissing) setHear(Hear::Notes);
        else { toast(say(QStringLiteral("The recording is still loading")), "clock"); return; }
    }
    const bool section = m_roll->hasSection();
    const double a = section ? m_roll->sectionStart() : 0, b = section ? m_roll->sectionEnd() : -1;
    double from = std::max(0.0, m_roll->playhead());
    const double end = section ? b : std::max(m_t.duration, m_playback->duration());
    if ((section && (from < a - 1e-3 || from >= b - 0.01)) || (!section && end > 0 && from >= end - 0.05)) from = a;
    m_until = -1;
    if (m_hear == Hear::Notes) {
        if (m_t.notes.isEmpty()) { notifyWarning(QStringLiteral("There are no notes to play")); return; }
        QString err;
        m_until = section ? b : -1;
        if (!m_preview.play(performance(m_t), from, &err)) { notifyError(err); return; }
    } else {
        m_playback->setSection(a, b, section && m_loop->isChecked());
        m_playback->seek(from);
        m_playback->play();
        if (m_hear == Hear::Both && !m_t.notes.isEmpty()) {
            QString err;
            if (!m_preview.play(performance(m_t), from, &err)) notifyWarning(err);
        }
    }
    refreshTools();
}

void ReaderPage::pause() {
    m_playback->pause();
    m_preview.stop();
    m_until = -1;
    refreshTools();
}

void ReaderPage::seek(double seconds) {
    const bool was = playing();
    seconds = std::max(0.0, seconds);
    m_roll->setPlayhead(seconds, false);
    if (m_playback->isReady()) m_playback->seek(seconds);
    if (was) {
        if (m_hear == Hear::Notes || m_hear == Hear::Both) m_preview.play(performance(m_t), seconds);
    }
    refreshTime();
    refreshTools();
}

void ReaderPage::playAround(int noteId) {
    const Note* n = m_t.find(noteId);
    if (!n) return;
    const double a = std::max(0.0, n->start - 0.35), b = n->end + 0.35;
    pause();
    m_roll->setPlayhead(a, false);
    if (m_hear == Hear::Notes || !m_playback->isReady()) {
        QString err;
        if (!m_preview.play(performance(m_t), a, &err)) { notifyError(err); return; }
        if (m_hear != Hear::Notes) setHear(Hear::Notes);
        m_until = b;
    } else {
        m_playback->setSection(a, b, false);
        m_playback->seek(a);
        m_playback->play();
        if (m_hear == Hear::Both) m_preview.play(performance(m_t), a);
    }
    refreshTools();
}

QString ReaderPage::where(double s) const {
    const Beats& b = m_t.beats;
    if (b.isEmpty()) return clock(s);
    const double beat = b.beatAt(s) - b.downbeat;
    const int per = std::max(1, b.beatsPerBar);
    const int bar = int(std::floor(beat / per)) + 1;
    const double inBar = beat - (bar - 1) * per + 1;
    return QStringLiteral("Bar %1, beat %2 · %3").arg(bar).arg(QString::number(std::round(inBar * 100) / 100, 'g', 4), clock(s));
}

void ReaderPage::refreshHeader() {
    m_title->setText(nameFor(m_record));
    QStringList meta;
    meta << clock(m_t.duration > 0 ? m_t.duration : m_record.seconds, false);
    if (!m_record.link.isEmpty()) meta << QStringLiteral("from YouTube");
    if (!m_record.format.isEmpty()) meta << m_record.format;
    if (!m_record.engine.isEmpty()) meta << m_record.engine;
    meta << QStringLiteral("read %1").arg(Library::relativeTime(m_record.created));
    m_meta->setText(meta.join(QStringLiteral(" · ")));
    m_meta->setToolTip(m_record.link.isEmpty() ? QDir::toNativeSeparators(m_record.sourcePath) : m_record.link);
    const int high = m_t.count(Confidence::High), medium = m_t.count(Confidence::Medium), low = m_t.count(Confidence::Low);
    int checked = 0;
    for (const Note& n : m_t.notes) checked += n.edited || n.added;
    m_tagNotes->setText(QStringLiteral("%1 notes%2").arg(m_t.notes.size()).arg(checked ? QStringLiteral(" · %1 checked by you").arg(checked) : QString()));
    m_tagSure->setText(QStringLiteral("%1 sure").arg(high));
    m_tagCheck->setText(QStringLiteral("%1 to check").arg(medium));
    m_tagDoubt->setText(QStringLiteral("%1 doubtful").arg(low));
    m_tagCheck->setVisible(medium > 0);
    m_tagDoubt->setVisible(low > 0);
    int deletable = 0;
    for (const Note& n : m_t.notes) deletable += unsure(n) && n.confidence == Confidence::Low;
    m_deleteDoubtful->setVisible(deletable > 0);
    m_deleteDoubtful->setToolTip(QStringLiteral("Delete the %1 doubtful note%2 you haven't checked (red). Undo brings them back")
                                     .arg(deletable).arg(deletable == 1 ? "" : "s"));
    const Beats& b = m_t.beats;
    if (b.source == QLatin1String("you")) {
        m_tagBeat->setText(QStringLiteral("%1 BPM (yours) · %2 a bar").arg(std::lround(b.bpm)).arg(b.beatsPerBar));
        m_tagBeat->setTone(Tag::Info);
    } else if (b.steady()) {
        m_tagBeat->setText(QStringLiteral("%1 BPM · %2 a bar").arg(std::lround(b.bpm)).arg(b.beatsPerBar));
        m_tagBeat->setTone(Tag::Info);
    } else {
        m_tagBeat->setText(b.bpm > 0 ? QStringLiteral("No steady beat (about %1 BPM)").arg(std::lround(b.bpm)) : QStringLiteral("No beat found"));
        m_tagBeat->setTone(Tag::Neutral);
    }
    m_tagBeat->setToolTip(QStringLiteral("The beat found: the grid, and the bars in the MIDI and the sheet. Set the tempo under Beat if it's wrong"));
    m_limitsCard->setVisible(!m_t.limits.isEmpty());
    QString html;
    for (const QString& l : m_t.limits) html += QStringLiteral("• %1<br>").arg(l.toHtmlEscaped());
    if (html.endsWith(QLatin1String("<br>"))) html.chop(4);
    m_limitsText->setText(html);
}

void ReaderPage::refreshInspector() {
    m_building = true;
    const QList<int> ids = m_roll->selection();
    int toCheck = 0;
    for (const Note& n : m_t.notes) toCheck += unsure(n);
    if (ids.isEmpty()) {
        m_inspector->setCurrentIndex(0);
        m_toCheck->setText(toCheck ? QStringLiteral("%1 note%2 to check").arg(toCheck).arg(toCheck == 1 ? "" : "s") : QStringLiteral("Nothing marked to check"));
        QStringList lines;
        const Beats& b = m_t.beats;
        if (b.steady() || b.source == QLatin1String("you"))
            lines << QStringLiteral("<b>Beat</b>: %1 BPM, %2 beats a bar%3").arg(std::lround(b.bpm)).arg(b.beatsPerBar)
                         .arg(b.source == QLatin1String("you") ? QStringLiteral(" (your tempo)") : QStringLiteral(" · %1 steady").arg(QStringLiteral("%1%").arg(std::lround(b.confidence * 100))));
        else
            lines << QStringLiteral("<b>Beat</b>: none steady enough to count on. Timing is kept as played.");
        QStringList left;
        if (m_t.leftShort) left << QStringLiteral("%1 sound%2 too short to be notes").arg(m_t.leftShort).arg(m_t.leftShort == 1 ? "" : "s");
        if (m_t.leftUnsure) left << QStringLiteral("%1 note%2 the engine wasn't sure enough of").arg(m_t.leftUnsure).arg(m_t.leftUnsure == 1 ? "" : "s");
        if (m_t.leftUnseen) left << QStringLiteral("%1 sound%2 whose key was seen unlit").arg(m_t.leftUnseen).arg(m_t.leftUnseen == 1 ? "" : "s");
        if (m_t.leftAttackless) left << QStringLiteral("%1 sound%2 without an attack").arg(m_t.leftAttackless).arg(m_t.leftAttackless == 1 ? "" : "s");
        if (m_t.heldAsOne)
            lines << QStringLiteral("<b>Held notes</b>: %1 faint new start%2 on a key still sounding %3 kept as one held note. Each such note says where, "
                                    "so you can split it there if the key was played again").arg(m_t.heldAsOne).arg(m_t.heldAsOne == 1 ? "" : "s")
                         .arg(m_t.heldAsOne == 1 ? "is" : "are");
        if (!left.isEmpty()) lines << QStringLiteral("<b>Left out</b>: %1 (see Finding notes)").arg(left.join(QStringLiteral(", ")));
        lines << QStringLiteral("<b>Keys</b>: Space plays, ↑ ↓ pitch, ← → timing, Shift+← → length, Delete, Enter: looks right, N: next");
        m_overview->setText(lines.join(QStringLiteral("<br><br>")));
    } else if (ids.size() == 1) {
        m_inspector->setCurrentIndex(1);
        const Note* n = m_t.find(ids.first());
        if (n) {
            m_noteTitle->setText(n->name());
            if (n->added) { m_noteTag->setText(QStringLiteral("Added by you")); m_noteTag->setTone(Tag::Accent); }
            else if (n->edited) { m_noteTag->setText(QStringLiteral("Checked by you")); m_noteTag->setTone(Tag::Info); }
            else if (n->confidence == Confidence::High) { m_noteTag->setText(QStringLiteral("Sure")); m_noteTag->setTone(Tag::Success); }
            else if (n->confidence == Confidence::Medium) { m_noteTag->setText(QStringLiteral("Check it")); m_noteTag->setTone(Tag::Warning); }
            else { m_noteTag->setText(QStringLiteral("Doubtful")); m_noteTag->setTone(Tag::Danger); }
            const double spb = m_t.beats.isEmpty() ? 0 : m_t.beats.timeOfBeat(m_t.beats.beatAt(n->start) + 1) - n->start;
            m_noteWhere->setText(QStringLiteral("%1 · %2 s%3").arg(where(n->start)).arg(n->length(), 0, 'f', 2)
                                     .arg(spb > 0 ? QStringLiteral(" (%1 beats)").arg(QString::number(n->length() / spb, 'f', 2)) : QString()));
            m_noteHeard->setText(foundText(*n));
            QString doubts;
            const QColor c = n->confidence == Confidence::Low ? Theme::p().danger : Theme::p().warning;
            for (const QString& d : n->doubts) doubts += QStringLiteral("<span style='color:%1'>•</span> %2<br>").arg(c.name(), d.toHtmlEscaped());
            if (doubts.endsWith(QLatin1String("<br>"))) doubts.chop(4);
            m_noteDoubts->setText(doubts);
            m_noteDoubts->setVisible(!doubts.isEmpty());
            m_noteVelocity->setValue(n->velocity, false);
            m_noteOk->setEnabled(!n->edited && !n->added);
        }
    } else {
        m_inspector->setCurrentIndex(2);
        double a = 1e18, b = 0;
        int lo = 127, hi = 0, open = 0;
        QSet<int> pitches;
        bool shared = false;
        for (int id : ids)
            if (const Note* n = m_t.find(id)) {
                a = std::min(a, n->start);
                b = std::max(b, n->end);
                lo = std::min(lo, n->midi);
                hi = std::max(hi, n->midi);
                open += unsure(*n);
                if (pitches.contains(n->midi)) shared = true;
                pitches.insert(n->midi);
            }
        m_manyTitle->setText(QStringLiteral("%1 notes selected").arg(ids.size()));
        m_manyWhere->setText(QStringLiteral("%1 to %2 · %3%4").arg(clock(a), clock(b), lo == hi ? noteName(lo) : QStringLiteral("%1 to %2").arg(noteName(lo), noteName(hi)))
                                 .arg(open ? QStringLiteral(" · %1 to check").arg(open) : QString()));
        m_manyOk->setEnabled(open > 0);
        m_manyMerge->setEnabled(shared);
    }
    m_building = false;
}

void ReaderPage::refreshTools() {
    if (!m_roll) return;
    const bool on = playing();
    m_playButton->setIconName(on ? "pause" : "play");
    m_playButton->setToolTip(on ? QStringLiteral("Pause (Space)") : QStringLiteral("Play (Space)"));
    m_playSection->setEnabled(m_roll->hasSection());
    const QList<int> ids = m_roll->selection();
    bool shared = false, spans = false;
    QSet<int> pitches;
    const double at = m_roll->playhead();
    for (int id : ids)
        if (const Note* n = m_t.find(id)) {
            if (pitches.contains(n->midi)) shared = true;
            pitches.insert(n->midi);
            spans |= at > n->start + 0.01 && at < n->end - 0.01;
        }
    m_chordButton->setEnabled(ids.size() >= 2);
    m_mergeButton->setEnabled(shared);
    m_splitButton->setEnabled(spans);
    m_snapButton->setEnabled(!ids.isEmpty() && m_roll->grid() > 0);
    m_deleteButton->setEnabled(!ids.isEmpty());
    m_undoButton->setEnabled(m_undo->canUndo());
    m_redoButton->setEnabled(m_undo->canRedo());
    m_undoButton->setToolTip(m_undo->canUndo() ? QStringLiteral("Undo: %1 (Ctrl+Z)").arg(m_undo->undoText()) : QStringLiteral("Nothing to undo"));
    m_redoButton->setToolTip(m_undo->canRedo() ? QStringLiteral("Redo: %1 (Ctrl+Y)").arg(m_undo->redoText()) : QStringLiteral("Nothing to redo"));
    emit readingChanged();
}

void ReaderPage::refreshConverted() {
    const SheetEntry* e = m_record.sheetId.isEmpty() ? nullptr : SheetStore::instance().find(m_record.sheetId);
    m_converted->setVisible(e != nullptr);
    if (e) m_convertedText->setText(QStringLiteral("Made into the sheet <b>%1</b>. Load again to update it.").arg(e->name.toHtmlEscaped()));
    m_convert->setToolTip(e ? QStringLiteral("Update “%1”, or make a new sheet").arg(e->name)
                            : QStringLiteral("Load it as a shhh sheet, through shhh's MIDI import: the same timing, key mapping and range as importing a .mid file"));
    emit readingChanged();
}

void ReaderPage::refreshTime() {
    const double total = std::max(m_t.duration, m_playback ? m_playback->duration() : 0.0);
    moved(std::max(0.0, m_roll->playhead()));
    m_time->setText(QStringLiteral("%1 / %2").arg(clock(std::max(0.0, m_roll->playhead())), clock(total)));
}

void ReaderPage::schedulePreview() {
    if (m_view == View::Review) m_previewTimer.start();
}

QString ReaderPage::sheetText() const {
    return written(m_t, m_record, m_settings).text;
}

bool ReaderPage::sheetIsCurrent() const {
    const SheetEntry* saved = m_record.sheetId.isEmpty() ? nullptr : SheetStore::instance().find(m_record.sheetId);
    if (!saved) return false;
    const QString text = saved->text.trimmed();
    if (sheetText().trimmed() == text) return true;
    if (!doubtful()) return false;
    Transcription sure = m_t;
    sure.notes.removeIf([](const Note& n) { return unsure(n) && n.confidence == Confidence::Low; });
    return written(sure, m_record, m_settings).text.trimmed() == text;
}

void ReaderPage::updateSheetPreview() {
    m_previewTimer.stop();
    if (m_t.notes.isEmpty()) {
        m_sheetView->setPlainText(QString());
        m_sheetInfo->setText(QStringLiteral("No notes yet"));
        return;
    }
    const Midi::Conversion c = written(m_t, m_record, m_settings);
    const int scroll = m_sheetView->verticalScrollBar()->value();
    m_sheetTiming = c.timing;
    m_sheetView->setPlainText(c.text);
    m_sheetView->verticalScrollBar()->setValue(scroll);
    QStringList info{QStringLiteral("%1 notes · %2 lines").arg(c.notes).arg(c.text.count(QLatin1Char('\n')) + 1)};
    if (c.chords) info << QStringLiteral("%1 chord%2").arg(c.chords).arg(c.chords == 1 ? "" : "s");
    if (c.runs) info << QStringLiteral("%1 group%2").arg(c.runs).arg(c.runs == 1 ? "" : "s");
    if (c.folded) info << QStringLiteral("%1 moved by octaves").arg(c.folded);
    if (c.dropped) info << QStringLiteral("%1 outside the keys").arg(c.dropped);
    m_sheetInfo->setText(info.join(QStringLiteral(" · ")));
}

QWidget* ReaderPage::buildHistory() {
    m_historyPanel = new ::Panel("history", say(QStringLiteral("Recordings read")), QStringLiteral("Open one to check it, export it or make it a sheet"));
    m_historyPanel->setObjectName(named("History"));
    m_historyPanel->setAiry();
    m_historyClear = new Button(QStringLiteral("Clear"), "trash", Button::Ghost, true);
    m_historyClear->setObjectName(named("Clear"));
    m_historyClear->setToolTip(say(QStringLiteral("Delete every recording's reading in this list")));
    connect(m_historyClear, &QAbstractButton::clicked, this, [this] {
        const int n = int(m_kind.store.all().size());
        if (!Library::confirm(this, say(QStringLiteral("Clear recordings read")), n == 1 ? QStringLiteral("Delete the reading in this list?") : QStringLiteral("Delete all %1 readings?").arg(n),
                              std::any_of(m_kind.store.all().cbegin(), m_kind.store.all().cend(), [](const Record& r) { return !r.link.isEmpty(); })
                                  ? QStringLiteral("Their notes, corrections and MIDI go, and the sound of those from YouTube. This can't be undone. Your own files and any sheets made from them stay.")
                                  : say(QStringLiteral("Their notes, corrections and MIDI go, and this can't be undone. The recordings and any sheets made from them stay.")), QStringLiteral("Clear")))
            return;
        if (!m_recordId.isEmpty()) closeReview();
        m_kind.store.clear();
        toast(say(QStringLiteral("Recordings read cleared")), "trash");
    });
    m_historyPanel->addHeaderWidget(m_historyClear);
    m_historyList = new QVBoxLayout;
    m_historyList->setSpacing(2);
    m_historyPanel->body()->addLayout(m_historyList);
    return m_historyPanel;
}

QWidget* ReaderPage::unsureRow() {
    auto* review = new SegmentedControl({"Relaxed", "Normal", "Strict"}, m_settings.review);
    connect(review, &SegmentedControl::changed, this, [this](int i) {
        m_settings.review = i;
        m_settings.save();
        if (m_view == View::Review) { assess(&m_t, m_settings); m_t.limits = limitations(m_t, m_wave, m_settings); changed(false); }
    });
    return new ControlRow(QStringLiteral("Marking unsure notes"), QStringLiteral("How unsure a note must be before it's marked for you"), review,
        Help{m_kind.videos ? QStringLiteral("Every note gets a confidence from how clearly its key was seen lit, and whether it was heard too.")
                           : QStringLiteral("Every note gets a confidence from how clearly it was heard, and whether it may be an overtone, a note held on or a very short one."),
             QStringLiteral("Relaxed: only notes that are clearly in doubt are marked."),
             QStringLiteral("Strict: anything less than clear is marked: more to look at, less missed."), QStringLiteral("Applies at once.")});
}

QString ReaderPage::busy() const {
    if (m_fetch && (m_fetch->running() || m_renewing)) return QStringLiteral("A video is being downloaded already. Wait for it, or cancel it.");
    return m_job && m_job->running() ? say(QStringLiteral("A recording is being read already: wait for it, or cancel it")) : QString();
}

void ReaderPage::showWork(const Transcribe::Steps* work, const QString& about) {
    QStringList titles;
    for (int i = 0; i < work->steps(); ++i) titles << work->title(i);
    if (titles != m_stageTitles) {
        qDeleteAll(m_stageRows);
        m_stageRows.clear();
        m_stageTitles = titles;
        for (int i = 0; i < titles.size(); ++i) {
            auto* row = new TranscribeUi::StageRow(titles[i]);
            row->setObjectName(named("Step") + QString::number(i + 1));
            m_stageRows << row;
            m_stageBox->addWidget(row);
        }
    }
    m_progressSub->setText(about);
    m_progressError->hide();
    m_progressBar->setFailed(false);
    m_progressElapsed->setText(QStringLiteral("0:00"));
    m_clock.start();
    showView(View::Progress);
    onJobChanged();
}

void ReaderPage::forgetFetch() {
    if (m_fetch) m_fetch->deleteLater();
    m_fetch = nullptr;
}

void ReaderPage::follow(Reading* job) {
    forgetFetch();
    if (m_job) m_job->deleteLater();
    m_job = job;
    connect(job, &Transcribe::Steps::changed, this, &ReaderPage::onJobChanged);
    connect(job, &Transcribe::Steps::finished, this, &ReaderPage::onJobFinished);
    const QFileInfo fi(job->path());
    const YouTube::Media from = YouTube::Shelf::at(job->path());
    m_progressTitle->setText(QStringLiteral("Reading “%1”").arg(from.address.isEmpty() ? fi.fileName() : from.title));
    showWork(job, from.address.isEmpty() ? QDir::toNativeSeparators(fi.absoluteFilePath()) : from.address);
}

static QString elsewhere() { return QStringLiteral("Another video is being downloaded already. Wait for it, or cancel it."); }

bool ReaderPage::startLink(const QString& text, QString* error) {
    const auto no = [error](const QString& why) { if (error) *error = why; return false; };
    const YouTube::Link link = YouTube::Link::read(text);
    if (!link.valid()) return no(link.why);
    if (const QString why = busy(); !why.isEmpty()) return no(why);
    if (YouTube::Fetch::current()) return no(elsewhere());
    if (QString why; !canStart(&why)) return no(why);
    beforeFetch();
    if (!recordId().isEmpty()) closeReview();
    return startFetch(link, {}, error);
}

bool ReaderPage::getAgain(QString* error) {
    const auto no = [error](const QString& why) { if (error) *error = why; return false; };
    if (recordId().isEmpty() || record().link.isEmpty()) return no(say(QStringLiteral("No recording is open")));
    if (const QString why = busy(); !why.isEmpty()) return no(why);
    if (YouTube::Fetch::current()) return no(elsewhere());
    pause();
    cancelCheck();
    saveNow();
    return startFetch(YouTube::Link::read(record().link), recordId(), error);
}

bool ReaderPage::startFetch(const YouTube::Link& link, const QString& forRecord, QString* error) {
    auto* fetch = new YouTube::Fetch(m_kind.videos ? YouTube::Want::Video : YouTube::Want::Sound, this);
    if (!fetch->start(link, error)) { delete fetch; return false; }
    if (m_job) m_job->deleteLater();
    m_job = nullptr;
    forgetFetch();
    m_fetch = fetch;
    m_fetchFor = forRecord;
    m_renewing = m_renewFailed = false;
    connect(fetch, &Transcribe::Steps::changed, this, &ReaderPage::onJobChanged);
    connect(fetch, &Transcribe::Steps::finished, this, &ReaderPage::onFetchFinished);
    showWork(fetch, link.address());
    return true;
}

void ReaderPage::askForLink() {
    beforeFetch();
    if (m_view == View::Review) closeReview();
    if (m_view == View::Start && m_linkRow) m_linkRow->takeFocus();
}

bool ReaderPage::sourceIsThere(const Record& r) const {
    const QFileInfo fi(r.sourcePath);
    return fi.isFile() && (!m_kind.videos || isVideoExtension(fi.suffix()));
}

bool ReaderPage::retry(QString* error) { return m_job && startFile(m_job->path(), error); }

bool ReaderPage::canFindAgain() const { return !m_act.isEmpty(); }

QString ReaderPage::foundText(const Note& n) const {
    if (n.added) return say(QStringLiteral("Added by you: not from the recording"));
    const auto percent = [](double v) { return QStringLiteral("%1%").arg(std::lround(std::clamp(v, 0.0, 1.0) * 100)); };
    if (m_t.source.isEmpty())
        return n.attack > 0 ? QStringLiteral("Heard: its start %1 clearly, its sound %2").arg(percent(n.attack), percent(n.strength))
                            : QStringLiteral("Heard: no attack, its sound %1").arg(percent(n.strength));
    QStringList parts;
    if (n.seen >= 0) parts << QStringLiteral("Seen: its key lit %1 clearly").arg(percent(n.seen));
    if (n.attack > 0)
        parts << (m_t.fromVideo() ? QStringLiteral("Heard: its start %1 clearly").arg(percent(n.attack))
                                  : QStringLiteral("Heard: %1 sure it was struck here, %2 that it sounded exactly this long").arg(percent(n.attack), percent(n.strength)));
    else if (m_t.source == QLatin1String("video+sound") && n.seen >= 0) parts << QStringLiteral("not heard clearly");
    if (!m_t.fromVideo() && n.second >= 0) parts << QStringLiteral("the Legacy engine heard its start %1 clearly").arg(percent(n.second));
    return parts.join(QStringLiteral(" · "));
}

bool ReaderPage::takes(const QMimeData* m) const { return !fileIn(m).isEmpty() || !linkIn(m).isEmpty(); }

void ReaderPage::drop(const QMimeData* m) {
    QString err;
    const QString file = fileIn(m);
    if (!(file.isEmpty() ? startLink(linkIn(m), &err) : startFile(file, &err))) notifyError(err);
}

QString ReaderPage::linkIn(const QMimeData* m) const {
    if (!m) return {};
    QStringList texts;
    for (const QUrl& u : m->urls()) if (!u.isLocalFile()) texts << u.toString(QUrl::FullyEncoded);
    if (m->hasText()) texts << m->text().section(QLatin1Char('\n'), 0, 0);
    for (const QString& t : texts) if (YouTube::Link::read(t).valid()) return t;
    return {};
}

QString ReaderPage::fileIn(const QMimeData* m) const {
    if (!m || !m->hasUrls()) return {};
    for (const QUrl& u : m->urls()) {
        const QString suffix = QFileInfo(u.toLocalFile()).suffix().toLower();
        if (u.isLocalFile() && (m_kind.videos ? isVideoExtension(suffix) : mediaExtensions().contains(suffix))) return u.toLocalFile();
    }
    return {};
}

void ReaderPage::dragEnterEvent(QDragEnterEvent* e) {
    if (m_view == View::Progress || !takes(e->mimeData())) return;
    e->acceptProposedAction();
    if (m_view == View::Start && m_dropZone) m_dropZone->setHot(true);
}

void ReaderPage::dragLeaveEvent(QDragLeaveEvent* e) {
    if (m_dropZone) m_dropZone->setHot(false);
    QScrollArea::dragLeaveEvent(e);
}

void ReaderPage::dropEvent(QDropEvent* e) {
    if (m_dropZone) m_dropZone->setHot(false);
    if (m_view == View::Progress || !takes(e->mimeData())) return;
    e->acceptProposedAction();
    drop(e->mimeData());
}
