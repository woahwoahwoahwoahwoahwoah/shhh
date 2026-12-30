#include "CompactPages.h"
#include "core/Bus.h"
#include "core/Midi.h"
#include "core/OctaveMarks.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/SheetDocument.h"
#include "core/SheetStore.h"
#include "core/audio/AudioJob.h"
#include "core/audio/AudioMidi.h"
#include "core/library/SheetLibrary.h"
#include "core/youtube/Renewal.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/audio/AudioReaderPage.h"
#include "ui/audio/EngineChoice.h"
#include "ui/audio/YouTubeRow.h"
#include "ui/components/BindingEditor.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/TargetPicker.h"
#include "ui/library/LibraryList.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/pages/Pages.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr int kRecent = 20;

QString minutes(double seconds) {
    const int s = std::max(0, int(seconds));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

ElidedLabel* line(int px, QFont::Weight weight, const char* tone) {
    auto* l = new ElidedLabel;
    l->setFont(uiFont(px, weight));
    if (tone) l->setProperty("tone", tone);
    l->setElideMode(Qt::ElideRight);
    l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    return l;
}

qsizetype wholeNotes(const QString& text, qsizetype least) {
    int depth = 0;
    for (qsizetype i = 0; i < text.size(); ++i) {
        if (i >= least && depth == 0) return i;
        if (text[i] == u'[' || text[i] == u'{') ++depth;
        else if (depth > 0 && (text[i] == u']' || text[i] == u'}')) --depth;
    }
    return text.size();
}

class Caret : public QWidget {
public:
    explicit Caret(QWidget* parent) : QWidget(parent) {
        setObjectName("compactSheetCaret");
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::p().accent);
        p.drawRoundedRect(rect(), 1, 1);
    }
};
}

class SheetBox : public Card {
public:
    explicit SheetBox(const QString& waiting) : Card(QMargins(16, 12, 8, 10), false, 7) {
        auto* head = new QHBoxLayout;
        head->setContentsMargins(0, 0, 8, 0);
        head->setSpacing(8);
        head->addWidget(makeLabel("Sheet", 13, QFont::DemiBold, "1"));
        head->addStretch(1);
        m_info = makeLabel("", 11, QFont::Normal, "3");
        head->addWidget(m_info);
        body()->addLayout(head);
        m_sheet = new SheetEditor;
        m_sheet->setProperty("bare", true);
        m_sheet->setViewer(true);
        m_sheet->setNumbers(false);
        m_sheet->setUndoRedoEnabled(false);
        m_sheet->setFont(sheetFont(13));
        m_sheet->setPlaceholderText(waiting);
        m_sheet->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_sheet->setMinimumHeight(60);
        body()->addWidget(m_sheet, 1);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        m_caret = new Caret(m_sheet->viewport());
        m_caret->hide();
        m_write.setInterval(40);
        m_blink.setInterval(520);
        connect(&m_write, &QTimer::timeout, this, [this] { writeOn(); });
        connect(&m_blink, &QTimer::timeout, this, [this] { m_caret->setVisible(m_write.isActive() || !Theme::motion() || !m_caret->isVisible()); });
        connect(m_sheet->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { if (m_live) placeCaret(); });
    }

    SheetEditor* sheet() const { return m_sheet; }
    void setInfo(const QString& text) { m_info->setText(text); }

    void write(const QString& text) {
        if (!m_live) {
            m_live = true;
            m_blink.start();
            m_caret->show();
            placeCaret();
        }
        if (text == m_goal) return;
        m_goal = text;
        const qsizetype both = std::min(m_page.size(), text.size());
        qsizetype same = 0;
        while (same < both && m_page[same] == text[same]) ++same;
        if (same < m_page.size()) turn(same, wholeNotes(text, both));
        if (Theme::motion() && isVisible()) m_write.start();
        else turn(m_page.size(), text.size());
    }

    void show(const QString& text) {
        rest();
        if (m_page == text) return;
        m_sheet->setPlainText(text);
        m_page = m_goal = text;
    }

    void rest() {
        m_live = false;
        m_write.stop();
        m_blink.stop();
        m_caret->hide();
    }

private:
    void writeOn() {
        const qsizetype left = m_goal.size() - m_page.size();
        if (left <= 0) { m_write.stop(); return; }
        turn(m_page.size(), wholeNotes(m_goal, m_page.size() + std::max<qsizetype>(2, left / 30)));
    }

    void turn(qsizetype from, qsizetype to) {
        QScrollBar* bar = m_sheet->verticalScrollBar();
        const bool follow = bar->value() >= bar->maximum() - 1;
        QTextCursor c(m_sheet->document());
        c.setPosition(int(from));
        c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        c.insertText(m_goal.mid(from, to - from));
        m_page = m_goal.left(to);
        if (follow) bar->setValue(bar->maximum());
        placeCaret();
    }

    void placeCaret() {
        QTextCursor c(m_sheet->document());
        c.movePosition(QTextCursor::End);
        const QRect r = m_sheet->cursorRect(c);
        m_caret->setGeometry(r.left() + 1, r.top() + 1, 2, std::max(8, r.height() - 2));
    }

    SheetEditor* m_sheet;
    QLabel* m_info;
    Caret* m_caret;
    QTimer m_write, m_blink;
    QString m_page, m_goal;
    bool m_live = false;
};

CompactLibrary::CompactLibrary(LibraryPage* page, const std::function<void()>& played, QWidget* parent)
    : CompactPage(QStringLiteral("library"), QStringLiteral("Library"), parent), m_page(page) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(14, 12, 14, 10);
    const QString keep = QStringLiteral("compact/library/midiOnly");
    auto* midi = new Toggle(Paths::settings().value(keep, false).toBool());
    midi->setObjectName("compactLibraryMidiOnly");
    midi->setAccessibleName("MIDI only");
    midi->setToolTip("Show only the library's MIDI sheets");
    connect(midi, &QAbstractButton::toggled, this, [keep](bool on) { Paths::settings().setValue(keep, on); });
    LibraryList::Setup setup;
    setup.prefix = QStringLiteral("compactLibrary");
    setup.settings = QStringLiteral("compact/library/");
    setup.midiOnly = midi;
    setup.full = true;
    setup.loaded = played;
    setup.unread = [] { SheetLibrary::instance().refresh(false); };
    auto away = [this, played] {
        LibraryPage::Away a;
        a.host = window();
        a.loaded = played;
        a.browse = [this](int source) { m_list->showBoard(source); };
        return a;
    };
    setup.showCard = [this, away](const QString& card) { m_page->previewFor(card, away()); };
    setup.openMenu = [this, away](const QString& card, QWidget* anchor) { m_page->menuFor(card, anchor, away()); };
    m_list = new LibraryList(setup);
    v->addWidget(m_list);
    if (auto* area = m_list->findChild<QScrollArea*>()) new OverlayScrollBar(area, this);
}

void CompactLibrary::refresh() { SheetLibrary::instance().maybeRefresh(); }

CompactConfig::CompactConfig(QWidget* parent) : CompactPage(QStringLiteral("config"), QStringLiteral("Config"), parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
}

void CompactConfig::refresh() {
    if (!m_page) {
        m_page = new HumanizerPage(true);
        layout()->addWidget(m_page);
        m_page->show();
    }
    m_page->activated();
}

CompactTranscribe::CompactTranscribe(AudioReaderPage* reader, const std::function<void()>& played, QWidget* parent)
    : CompactPage(QStringLiteral("transcribe"), QStringLiteral("Transcribe"), parent), m_reader(reader), m_played(played) {
    setAcceptDrops(true);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    m_views = new QStackedWidget;
    m_views->setObjectName("compactTranscribeViews");
    m_views->addWidget(buildStart());
    m_views->addWidget(buildProgress());
    m_views->addWidget(buildResult());
    v->addWidget(m_views);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        showTime();
        if (m_views->currentIndex() == 2 && !m_reader->playing()) refresh();
    });
    connect(m_reader, &ReaderPage::readingChanged, this, [this] { if (isVisible()) refresh(); });
    connect(&m_reader->store(), &Audio::Store::changed, this, [this] { if (isVisible()) refresh(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { if (isVisible()) refresh(); });
}

QWidget* CompactTranscribe::buildStart() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(14, 12, 14, 10);
    v->setSpacing(10);
    m_drop = new TranscribeUi::DropZone;
    m_drop->setObjectName("compactReaderDrop");
    m_drop->setMinimumHeight(0);
    m_drop->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    auto* d = new QVBoxLayout(m_drop);
    d->setContentsMargins(16, 18, 16, 16);
    d->setSpacing(12);
    auto* say = makeLabel("Drop a piano recording here", 14, QFont::DemiBold, "1");
    say->setAlignment(Qt::AlignCenter);
    d->addWidget(say);
    m_choose = new Button("Choose a file", "upload", Button::Primary);
    m_choose->setObjectName("compactReaderChoose");
    connect(m_choose, &QAbstractButton::clicked, this, [this] { m_reader->chooseFileFrom(window()); });
    d->addWidget(m_choose, 0, Qt::AlignHCenter);
    auto* formats = makeLabel(AudioReaderPage::formatsLine(), 11, QFont::Normal, "3", true);
    formats->setObjectName("compactReaderFormats");
    formats->setAlignment(Qt::AlignCenter);
    d->addWidget(formats);
    d->addWidget(new Divider);
    m_link = new YouTubeRow(QStringLiteral("compact"), QStringLiteral("Read"), {}, QStringLiteral("Downloads the video's sound and reads it like a recording"));
    connect(m_link, &YouTubeRow::asked, this, [this](const QString& link) { if (QString err; !m_reader->startLink(link, &err)) notifyError(err); });
    d->addWidget(m_link);
    v->addWidget(m_drop);

    auto* engine = new QHBoxLayout;
    engine->setContentsMargins(2, 0, 0, 0);
    engine->setSpacing(10);
    engine->addWidget(makeLabel("Engine", 12, QFont::Medium, "2"));
    m_engine = new Dropdown({Audio::engineTitle(Audio::Engine::Advanced), Audio::engineTitle(Audio::Engine::Legacy)});
    m_engine->setObjectName("compactReaderEngine");
    m_engine->setAccessibleName("Engine");
    m_engine->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_engine, &Dropdown::changed, this, [this] {
        m_reader->setEngine(m_engine->currentIndex() == 1 ? Audio::Engine::Legacy : Audio::Engine::Advanced);
        refresh();
    });
    engine->addWidget(m_engine, 1);
    v->addLayout(engine);
    m_engineNote = makeLabel("", 11, QFont::Normal, "3", true);
    m_engineNote->setObjectName("compactReaderEngineNote");
    v->addWidget(m_engineNote);

    m_recentTitle = makeLabel("Recent", 12, QFont::DemiBold, "2");
    v->addWidget(m_recentTitle);
    auto* area = listArea(&m_recent);
    area->setObjectName("compactReaderRecent");
    m_recent->setContentsMargins(0, 0, 0, 0);
    v->addWidget(area, 1);
    new OverlayScrollBar(area, w);
    return w;
}

QWidget* CompactTranscribe::buildProgress() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(14, 12, 14, 14);
    v->setSpacing(10);
    auto* card = new Card(QMargins(16, 14, 12, 10), false, 9);
    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    m_file = line(14, QFont::DemiBold, "1");
    head->addWidget(m_file, 1);
    m_percent = makeLabel("0%", 13, QFont::DemiBold, "2");
    head->addWidget(m_percent);
    card->body()->addLayout(head);
    m_bar = new TranscribeUi::ProgressLine;
    m_bar->setFixedHeight(8);
    card->body()->addWidget(m_bar);
    auto* now = new QHBoxLayout;
    now->setSpacing(10);
    m_step = line(12, QFont::Normal, "2");
    m_step->setObjectName("compactReaderStep");
    now->addWidget(m_step, 1);
    m_elapsed = makeLabel("0:00", 12, QFont::Normal, "3");
    m_elapsed->setToolTip("Time so far");
    now->addWidget(m_elapsed);
    card->body()->addLayout(now);
    m_error = makeLabel("", 12, QFont::Normal, "2", true);
    m_error->setObjectName("compactReaderError");
    m_error->setTextInteractionFlags(Qt::TextSelectableByMouse);
    card->body()->addWidget(m_error);
    m_renew = new Button({}, "download", Button::Primary, true);
    m_renew->setObjectName("compactReaderRenew");
    m_renew->setToolTip("yt-dlp gets the videos from YouTube. A newer one may know what YouTube has changed. It comes from its page on GitHub, and its checksum is compared");
    connect(m_renew, &QAbstractButton::clicked, m_reader, &ReaderPage::getNewerTool);
    card->body()->addWidget(m_renew, 0, Qt::AlignLeft);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    m_leave = new Button("Back", "chevron-left", Button::Ghost, true);
    m_leave->setObjectName("compactReaderBack");
    connect(m_leave, &QAbstractButton::clicked, m_reader, &ReaderPage::leaveProgress);
    m_again = new Button("Try again", "refresh", Button::Primary, true);
    m_again->setObjectName("compactReaderAgain");
    connect(m_again, &QAbstractButton::clicked, this, [this] { if (QString err; !m_reader->tryAgain(&err) && !err.isEmpty()) notifyError(err); });
    m_cancel = new Button("Cancel", "x", Button::Secondary, true);
    m_cancel->setObjectName("compactReaderCancel");
    m_cancel->setToolTip("Stop reading: nothing is kept");
    connect(m_cancel, &QAbstractButton::clicked, m_reader, &ReaderPage::stopWorking);
    m_details = new Button("Show details", {}, Button::Ghost, true);
    m_details->setObjectName("compactReaderDetails");
    m_details->setToolTip("The messages of the download, for finding out what went wrong");
    connect(m_details, &QAbstractButton::clicked, this, [this] { YouTubeRow::showReport(window()); });
    buttons->addWidget(m_leave);
    buttons->addStretch(1);
    buttons->addWidget(m_details);
    buttons->addWidget(m_again);
    buttons->addWidget(m_cancel);
    card->body()->addLayout(buttons);
    v->addWidget(card);
    m_draft = new SheetBox("Your sheet is written here as shhh hears the notes.");
    m_draft->setObjectName("compactReaderDraft");
    m_draft->sheet()->setObjectName("compactReaderDraftText");
    v->addWidget(m_draft, 1);
    v->addStretch(0);
    return w;
}

QWidget* CompactTranscribe::buildResult() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(14, 10, 14, 14);
    v->setSpacing(10);
    auto* head = new QHBoxLayout;
    head->setContentsMargins(0, 0, 0, 0);
    head->setSpacing(8);
    auto* another = new IconButton("chevron-left", "Read another recording", 28, 16);
    another->setObjectName("compactReaderAnother");
    connect(another, &QAbstractButton::clicked, m_reader, &ReaderPage::closeReview);
    head->addWidget(another, 0, Qt::AlignVCenter);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(1);
    m_name = line(15, QFont::DemiBold, "1");
    m_name->setObjectName("compactReaderName");
    titles->addWidget(m_name);
    m_meta = line(12, QFont::Normal, "2");
    m_meta->setObjectName("compactReaderMeta");
    titles->addWidget(m_meta);
    head->addLayout(titles, 1);
    auto* more = new IconButton("more", "Export MIDI, edit the notes", 28, 16);
    more->setObjectName("compactReaderMore");
    connect(more, &QAbstractButton::clicked, this, [this, more] {
        Menu m(window());
        m.setObjectName("compactReaderMenu");
        m.add("Export MIDI…", "download", {}, [this] { m_reader->exportFrom(window()); });
        m.add("Edit notes in the full window", "pen", {}, [] { navigateTo("audio"); });
        m.popupBelow(more, true);
    });
    head->addWidget(more, 0, Qt::AlignVCenter);
    v->addLayout(head);

    auto* player = new Card(QMargins(10, 8, 14, 8), false, 0);
    player->setObjectName("compactReaderPlayer");
    auto* controls = new QHBoxLayout;
    controls->setSpacing(10);
    m_listen = new IconButton("play", "Listen to the notes", 32, 16);
    m_listen->setObjectName("compactReaderListen");
    connect(m_listen, &QAbstractButton::clicked, this, &CompactTranscribe::listen);
    controls->addWidget(m_listen);
    m_place = new Slider(0, 1000, 0);
    m_place->setObjectName("compactReaderPlace");
    m_place->setAccessibleName("Place in the sheet");
    connect(m_place, &Slider::valueChanged, this, [this](int at) {
        m_reader->seek(m_reader->length() * at / 1000.0);
        showTime();
    });
    controls->addWidget(m_place, 1);
    m_time = makeLabel("0:00", 12, QFont::Normal, "3");
    controls->addWidget(m_time);
    player->body()->addLayout(controls);
    v->addWidget(player);

    m_sheet = new SheetBox("No notes were found in this recording.");
    m_sheet->setObjectName("compactReaderSheet");
    m_sheet->sheet()->setObjectName("compactReaderSheetText");
    m_sheet->sheet()->followOctaveMarks([this] { return OctaveMarks::forStored(m_sheet->sheet()->toPlainText(), m_timing, OctaveMarks::Context::current()); });
    v->addWidget(m_sheet, 1);

    m_checkRow = new QWidget;
    auto* check = new QHBoxLayout(m_checkRow);
    check->setContentsMargins(2, 0, 0, 0);
    check->setSpacing(8);
    m_check = makeLabel("", 12, QFont::Normal, "2");
    m_check->setObjectName("compactReaderCheck");
    check->addWidget(m_check, 1);
    auto* look = new Button("Check them", {}, Button::Ghost, true);
    look->setObjectName("compactReaderEdit");
    look->setToolTip("Opens the full window's Audio Reader, where you can check and correct the notes");
    connect(look, &QAbstractButton::clicked, this, [] { navigateTo("audio"); });
    check->addWidget(look);
    v->addWidget(m_checkRow);

    auto* made = new QHBoxLayout;
    made->setSpacing(8);
    m_load = new Button("Load", "", Button::Primary);
    m_load->setObjectName("compactReaderLoad");
    m_load->setToolTip("Save it as a sheet, load it and open the Play tab");
    m_load->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_load, &QAbstractButton::clicked, this, &CompactTranscribe::load);
    made->addWidget(m_load, 2);
    m_save = new Button("Save", "sheets");
    m_save->setObjectName("compactReaderSave");
    m_save->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_save, &QAbstractButton::clicked, this, [this] {
        m_reader->convertFrom(window(), m_save, [] { navigateTo("audio"); }, [this](const QString&) { refresh(); });
    });
    made->addWidget(m_save, 1);
    v->addLayout(made);
    return w;
}

void CompactTranscribe::showEvent(QShowEvent* e) {
    m_reader->engineChoice()->refresh();
    CompactPage::showEvent(e);
}

void CompactTranscribe::hideEvent(QHideEvent* e) {
    CompactPage::hideEvent(e);
    m_tick.stop();
    if (auto* job = m_reader->reading()) job->followDraft(false);
    if (m_heardAs < 0 || m_reader->playing()) return;
    const auto before = ReaderPage::Hear(std::exchange(m_heardAs, -1));
    const double at = m_reader->position();
    m_reader->setHear(before);
    m_reader->seek(at);
}

void CompactTranscribe::refresh() {
    const auto view = m_reader->view();
    const bool progress = view == ReaderPage::View::Progress && m_reader->working();
    const bool result = view == ReaderPage::View::Review && !m_reader->recordId().isEmpty();
    const bool ticking = isVisible() && ((progress && (m_reader->working()->running() || m_reader->renewing())) || (result && m_reader->playing()));
    if (!ticking) m_tick.stop();
    else if (const int every = progress ? 500 : 60; !m_tick.isActive() || m_tick.interval() != every) m_tick.start(every);
    m_views->setCurrentIndex(progress ? 1 : result ? 2 : 0);
    if (progress) showProgress();
    else if (result) showResult();
    else showStart();
}

void CompactTranscribe::showStart() {
    QString why;
    const bool ready = m_reader->engineChoice()->ready(&why);
    m_choose->setEnabled(ready);
    m_choose->setToolTip(ready ? QStringLiteral("An audio file, or a video (its sound is used)") : why);
    m_link->setReady(ready, why);
    m_engine->setCurrent(Audio::engineTitle(m_reader->engineChoice()->engine()), false);
    m_engineNote->setVisible(!ready && !why.isEmpty());
    m_engineNote->setText(why);
    showRecent();
}

void CompactTranscribe::showRecent() {
    const auto& all = m_reader->store().all();
    QString key;
    for (const Audio::Record& r : all.mid(0, kRecent)) key += r.id + r.status + r.title + QString::number(r.notes) + QLatin1Char('|');
    m_recentTitle->setVisible(!all.isEmpty());
    if (key == m_recentShown) return;
    m_recentShown = key;
    Library::clearLayout(m_recent);
    for (const Audio::Record& r : all.mid(0, kRecent)) {
        const bool failed = r.status == QLatin1String("failed");
        QStringList meta;
        if (failed) meta << QStringLiteral("Couldn't be read");
        else if (r.notes) meta << QStringLiteral("%1 notes").arg(r.notes);
        if (r.seconds > 0) meta << minutes(r.seconds);
        meta << Library::relativeTime(r.modified.isValid() ? r.modified : r.created);
        auto* row = new PickRow(failed ? "refresh" : "sheets", Audio::nameFor(r), meta.join(QStringLiteral(" · ")));
        row->setObjectName(QStringLiteral("compactReading-") + r.id);
        row->setToolTip(failed ? QStringLiteral("Read it again. %1").arg(r.error) : QStringLiteral("Open “%1”").arg(Audio::nameFor(r)));
        connect(row, &QAbstractButton::clicked, this, [this, id = r.id, source = r.sourcePath, link = r.link, failed] {
            QString err;
            if (!failed) {
                if (!m_reader->openRecord(id, &err)) notifyError(err);
                return;
            }
            if (link.isEmpty() || QFileInfo(source).isFile() ? m_reader->startFile(source, &err) : m_reader->startLink(link, &err)) m_reader->store().remove(id);
            else notifyError(err);
        }, Qt::QueuedConnection);
        m_recent->addWidget(row);
    }
    m_recent->addStretch(1);
}

void CompactTranscribe::showProgress() {
    const auto* job = m_reader->working();
    auto* reading = m_reader->reading();
    const auto& tool = YouTube::Renewal::instance();
    const bool renewing = m_reader->renewing(), running = job->running() || renewing;
    if (reading) {
        reading->followDraft(running && isVisible());
        m_link->setText({});
    }
    const QString error = m_reader->whyFailed(), newer = m_reader->newerTool();
    const bool failed = !running && !job->succeeded();
    const double part = renewing ? tool.part() : job->progress();
    static_cast<ElidedLabel*>(m_file)->setFullText(renewing ? QStringLiteral("Getting yt-dlp %1").arg(tool.newerVersion()) : m_reader->workingOn());
    m_percent->setText(QStringLiteral("%1%").arg(int(std::floor(part * 100))));
    m_bar->setValue(part);
    m_bar->setFailed(failed && !error.isEmpty());
    int step = 0;
    for (int i = 0; i < job->steps(); ++i) {
        const auto state = job->state(i);
        if (state == Transcribe::StageState::Pending) continue;
        step = i;
        if (state == Transcribe::StageState::Running || state == Transcribe::StageState::Failed) break;
    }
    const QString detail = job->detail(step);
    static_cast<ElidedLabel*>(m_step)->setFullText(renewing ? QStringLiteral("Then the video is tried again") : detail.isEmpty() ? job->title(step) : job->title(step) + QStringLiteral(" · ") + detail);
    m_error->setVisible(failed && !error.isEmpty());
    m_error->setText((reading ? QStringLiteral("It couldn't be read. %1") : QStringLiteral("It couldn't be downloaded. %1")).arg(error));
    m_cancel->setVisible(running);
    m_cancel->setToolTip(renewing ? QStringLiteral("Stop getting the newer yt-dlp") : reading ? QStringLiteral("Stop reading: nothing is kept") : QStringLiteral("Stop the download. Nothing is kept"));
    m_again->setVisible(m_reader->againMayHelp());
    m_renew->setVisible(!newer.isEmpty());
    if (!newer.isEmpty()) m_renew->setText(QStringLiteral("Get yt-dlp %1 and try again").arg(newer));
    m_details->setVisible(failed && !reading);
    m_leave->setVisible(!running);
    m_draft->setVisible(!failed);
    if (running && !reading) {
        m_draft->write({});
        m_draft->setInfo(QStringLiteral("Downloading…"));
    } else if (running) {
        const int notes = reading->draftNotes();
        m_draft->write(reading->draft());
        m_draft->setInfo(notes ? QStringLiteral("%1 note%2 so far").arg(notes).arg(notes == 1 ? "" : "s") : QStringLiteral("Listening…"));
    } else {
        m_draft->rest();
    }
    showTime();
}

void CompactTranscribe::showResult() {
    const Audio::Record& r = m_reader->record();
    const auto& t = m_reader->transcription();
    static_cast<ElidedLabel*>(m_name)->setFullText(Audio::nameFor(r));
    QStringList meta{QStringLiteral("%1 note%2").arg(t.notes.size()).arg(t.notes.size() == 1 ? "" : "s"), minutes(m_reader->length())};
    if (r.bpm > 0) meta << QStringLiteral("%1 BPM").arg(std::lround(r.bpm));
    static_cast<ElidedLabel*>(m_meta)->setFullText(meta.join(QStringLiteral(" · ")));
    showSheet();
    const int unsure = m_reader->doubtful();
    m_checkRow->setVisible(unsure > 0);
    m_check->setText(QStringLiteral("%1 doubtful note%2").arg(unsure).arg(unsure == 1 ? "" : "s"));
    const bool playing = m_reader->playing();
    m_listen->setIconName(playing ? "pause" : "play");
    m_listen->setToolTip(playing ? "Pause" : "Listen to the notes");
    m_listen->setEnabled(!t.notes.isEmpty());
    m_place->setEnabled(!t.notes.isEmpty());
    m_load->setEnabled(!t.notes.isEmpty());
    m_save->setEnabled(!t.notes.isEmpty() && !m_kept);
    m_save->setText(m_kept ? "Saved" : "Save");
    m_save->setToolTip(m_kept ? "It's in your library" : "Keep it in your library, without loading it");
    showTime();
}

void CompactTranscribe::showSheet() {
    const auto& t = m_reader->transcription();
    const auto& set = m_reader->settings();
    size_t key = qHashMulti(0, m_reader->recordId(), t.notes.size(), set.followBeat, set.foldOutOfRange, set.keys, set.transpose, m_reader->record().sheetId);
    for (const Audio::Note& n : t.notes) key = qHashMulti(key, n.midi, n.start, n.end, n.velocity, int(n.confidence), n.edited);
    if (const SheetEntry* saved = SheetStore::instance().find(m_reader->record().sheetId)) key = qHashMulti(key, saved->text);
    if (key == m_sheetKey) return;
    m_sheetKey = key;
    const Midi::Conversion made = Audio::written(t, m_reader->record(), set);
    m_timing = made.timing;
    m_kept = m_reader->sheetIsCurrent();
    m_sheet->show(made.text);
    m_sheet->setInfo(t.notes.isEmpty() ? QString() : QStringLiteral("%1 keys").arg(set.keys));
    m_spots.clear();
    const SheetPlan::Prepared plan = SheetPlan::prepare(made.text, made.timing, 0);
    for (int i = 0; i < plan.played.events.size(); ++i) {
        const int from = plan.sourceIndex.value(i, -1);
        if (from < 0 || from >= plan.source.onsetUs.size()) continue;
        const auto& e = plan.played.events[i];
        m_spots.append({plan.source.onsetUs[from] / 1e6, e.start, e.length});
    }
    if (m_spots.isEmpty() || t.notes.isEmpty()) return;
    const auto first = std::min_element(t.notes.cbegin(), t.notes.cend(), [](const Audio::Note& a, const Audio::Note& b) { return a.start < b.start; });
    const double silence = first->start - m_spots.first().at;
    for (Spot& s : m_spots) s.at += silence;
}

void CompactTranscribe::showTime() {
    if (m_views->currentIndex() == 1) {
        if (const auto* job = m_reader->working()) m_elapsed->setText(minutes(double(job->elapsedMs()) / 1000.0));
        return;
    }
    if (m_views->currentIndex() != 2) return;
    const double total = m_reader->length(), at = m_reader->position();
    m_place->setValue(total > 0 ? int(std::lround(1000 * std::clamp(at / total, 0.0, 1.0))) : 0, false);
    m_time->setText(QStringLiteral("%1 / %2").arg(minutes(at), minutes(total)));
    const auto next = std::upper_bound(m_spots.cbegin(), m_spots.cend(), at + 0.02, [](double when, const Spot& s) { return when < s.at; });
    const bool on = m_reader->playing() && next != m_spots.cbegin();
    const int start = on ? std::prev(next)->start : -1;
    if (start == m_marked) return;
    m_marked = start;
    m_sheet->sheet()->setCurrentSpan(start, on ? std::prev(next)->length : 0);
}

void CompactTranscribe::listen() {
    if (m_reader->playing()) {
        m_reader->pause();
        refresh();
        return;
    }
    if (m_reader->hear() != ReaderPage::Hear::Notes) {
        const double at = m_reader->position();
        m_heardAs = int(m_reader->hear());
        m_reader->setHear(ReaderPage::Hear::Notes);
        m_reader->seek(at);
    }
    m_reader->play();
    refresh();
}

void CompactTranscribe::load() {
    if (m_reader->sheetIsCurrent()) { playSheet(m_reader->record().sheetId); return; }
    m_reader->convertFrom(window(), m_load, [] { navigateTo("audio"); }, [this](const QString& id) { playSheet(id); }, true);
}

void CompactTranscribe::playSheet(const QString& id) {
    m_reader->pause();
    refresh();
    if (Library::loadIntoAutoplayer(id, window(), false) && m_played) m_played();
}

void CompactTranscribe::dragEnterEvent(QDragEnterEvent* e) {
    if (m_views->currentIndex() == 1 || (!m_reader->takesFile(e->mimeData()) && m_reader->droppedLink(e->mimeData()).isEmpty())) return;
    m_drop->setHot(true);
    e->acceptProposedAction();
}

void CompactTranscribe::dragLeaveEvent(QDragLeaveEvent*) { m_drop->setHot(false); }

void CompactTranscribe::dropEvent(QDropEvent* e) {
    m_drop->setHot(false);
    const QString path = m_reader->droppedFile(e->mimeData()), link = m_reader->droppedLink(e->mimeData());
    if (path.isEmpty() && link.isEmpty()) return;
    e->acceptProposedAction();
    QTimer::singleShot(0, this, [this, path, link] { if (QString err; !(path.isEmpty() ? m_reader->startLink(link, &err) : m_reader->startFile(path, &err))) notifyError(err); });
}

CompactSettings::CompactSettings(QWidget* parent) : CompactPage(QStringLiteral("settings"), QStringLiteral("Settings"), parent) {
    auto* v = scrolled(QStringLiteral("compactSettingsScroll"));
    v->setSpacing(10);
    const auto& prefs = Preferences::instance();
    using A = Preferences::Action;
    auto* keys = new RowBox("Hotkeys");
    struct Key { const char* name; const char* text; const char* tip; A action; };
    static const Key all[] = {
        {"Start / Stop", "Starts playing, or stops it", "Starts the Autoplayer from any window, and stops it while it plays or counts down", A::Start},
        {"Trigger", "Plays the next note", "Each press plays the next note, chord or run", A::Trigger},
        {"Pause", "Pauses, then carries on", "Pauses playback and carries on from the same note", A::Pause},
        {"Restart", "Goes back to the first note", "Jumps back to the first note of the sheet, or of the loop", A::Restart},
        {"Repeat", "Plays the last note again", "Manual: strikes the note you just played again", A::Repeat},
        {"Previous", "Goes back one note", "Goes back to the note before the one just played", A::Previous},
    };
    for (const Key& k : all)
        keys->add(QString::fromLatin1(k.name), QString::fromLatin1(k.text), new BindingEditor(k.action, true), QString::fromLatin1(k.tip));
    v->addWidget(keys);

    auto* playing = new RowBox("Your game");
    m_everywhere = new Toggle(prefs.targetMode() == Preferences::TargetMode::SystemWide);
    m_everywhere->setObjectName("compactSystemWide");
    m_everywhere->setAccessibleName("System-wide");
    connect(m_everywhere, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setTargetMode(on ? Preferences::TargetMode::SystemWide : Preferences::TargetMode::Window);
        toast(on ? "Notes go to whichever window is focused" : "Notes go only to the target window", "target");
    });
    playing->add("System-wide", "Plays into whichever window is in front", m_everywhere,
                 "On: notes go to whichever window is focused. Off: they go only to the target window");
    m_target = new TargetPicker;
    m_target->setAccessibleName("Target window");
    m_targetRow = playing->add("Target window", "The only window notes are played into", m_target, {}, true);
    m_targetRow->setObjectName("compactTargetRow");
    m_autoResume = new Toggle(prefs.autoResume());
    m_autoResume->setObjectName("compactAutoResume");
    m_autoResume->setAccessibleName("Auto Resume");
    connect(m_autoResume, &QAbstractButton::toggled, this, [](bool on) {
        Preferences::instance().setAutoResume(on);
        toast(on ? "Playback paused by leaving the game plays on when you're back" : "Playback paused by leaving the game waits for Resume", "play");
    });
    playing->add("Auto Resume", "Plays on when you come back to the game", m_autoResume,
                 "Automatic: playback paused because you left the game's window plays on once you're back");
    v->addWidget(playing);

    auto* full = new Button("All settings", "settings", Button::Ghost, true);
    full->setObjectName("compactAllSettings");
    full->setToolTip("Opens the full window's Settings");
    connect(full, &QAbstractButton::clicked, this, [] { navigateTo("settings"); });
    v->addWidget(full, 0, Qt::AlignLeft);
    v->addStretch(1);
    connect(&Preferences::instance(), &Preferences::changed, this, &CompactSettings::refresh);
    refresh();
}

void CompactSettings::refresh() {
    const auto& prefs = Preferences::instance();
    const bool wide = prefs.targetMode() == Preferences::TargetMode::SystemWide;
    m_everywhere->setCheckedSilently(wide);
    m_targetRow->setVisible(!wide);
    m_autoResume->setCheckedSilently(prefs.autoResume());
}
