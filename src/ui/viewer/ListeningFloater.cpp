#include "ListeningFloater.h"
#include "Floaters.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Midi.h"
#include "core/SheetStore.h"
#include "core/audio/AudioMidi.h"
#include "core/audio/Listen.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/pages/Pages.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using Audio::LiveListener;
using State = LiveListener::State;
using Hearing = LiveListener::Hearing;

namespace {
constexpr double kShown = 12;
constexpr int kLowest = 33, kHighest = 96;

void tint(QWidget* w, const char* tone) {
    if (w->property("tone").toString() == QLatin1String(tone)) return;
    w->setProperty("tone", tone);
    w->style()->unpolish(w);
    w->style()->polish(w);
}

QString counted(int n) { return QStringLiteral("%1 note%2").arg(QLocale().toString(n)).arg(n == 1 ? "" : "s"); }

class Trace : public QWidget {
public:
    explicit Trace(LiveListener* listener) : m_listener(listener) {
        setObjectName("listeningTrace");
        setAccessibleName(QStringLiteral("The sound of the last seconds"));
        setFixedHeight(64);
        m_tick.setInterval(Theme::motion() ? 33 : 120);
        connect(&m_tick, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        connect(listener, &LiveListener::stateChanged, this, [this] { settle(); });
        connect(listener, &LiveListener::textChanged, this, qOverload<>(&QWidget::update));
        connect(&Theme::instance(), &Theme::changed, this, [this] {
            m_tick.setInterval(Theme::motion() ? 33 : 120);
            update();
        });
    }
protected:
    void showEvent(QShowEvent*) override { settle(); }
    void hideEvent(QHideEvent*) override { m_tick.stop(); }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        roundRect(p, r, Corner::Group, t.bg, t.border);
        const LiveListener::Trace now = m_listener->trace(kShown);
        const bool live = m_listener->state() == State::Listening;
        const QRectF in = r.adjusted(1, 1, -1, -1);
        const double right = in.right() - 10, perSecond = (right - in.left()) / kShown, middle = in.center().y();
        p.save();
        p.setClipRect(in);
        p.setPen(QPen(withAlpha(t.text, 0.07), 1));
        for (double s = std::floor(now.now / 3) * 3; s > now.now - kShown; s -= 3) {
            const double x = std::round(right - (now.now - s) * perSecond) + 0.5;
            p.drawLine(QPointF(x, in.top()), QPointF(x, in.bottom()));
        }
        if (now.levels.size() > 1) {
            QPainterPath above, below;
            const double step = LiveListener::kLevelStep * perSecond;
            const qsizetype n = now.levels.size();
            for (qsizetype i = 0; i < n; ++i) {
                const double x = right - (n - 1 - i) * step, h = 0.75 + now.levels[i] * (in.height() / 2 - 5);
                if (!i) { above.moveTo(x, middle - h); below.moveTo(x, middle + h); }
                above.lineTo(x, middle - h);
                below.lineTo(x, middle + h);
            }
            above.connectPath(below.toReversed());
            above.closeSubpath();
            p.fillPath(above, withAlpha(t.text, live ? 0.13 : 0.08));
        } else p.fillRect(QRectF(in.left(), middle - 0.5, right - in.left(), 1), withAlpha(t.text, 0.12));
        p.setPen(Qt::NoPen);
        for (const Audio::Note& note : now.notes) {
            const double x = right - (now.now - note.start) * perSecond, w = std::max(3.0, note.length() * perSecond - 1);
            const double high = double(std::clamp(note.midi, kLowest, kHighest) - kLowest) / (kHighest - kLowest);
            const QRectF bar(x, in.bottom() - 7 - high * (in.height() - 13), std::min(w, right - x), 3);
            const double age = std::clamp((now.now - note.start) / kShown, 0.0, 1.0);
            p.setBrush(live ? withAlpha(t.accent, 1.0 - 0.45 * age) : withAlpha(t.accent, 0.5));
            p.drawRoundedRect(bar, 1, 1);
        }
        if (live) p.fillRect(QRectF(right, in.top(), 1, in.height()), withAlpha(t.accent, 0.7));
        p.restore();
    }
private:
    void settle() {
        if (isVisible() && m_listener->state() == State::Listening) m_tick.start();
        else m_tick.stop();
        update();
    }
    LiveListener* m_listener;
    QTimer m_tick;
};

}

class ListeningPaper : public QWidget {
public:
    ListeningPaper() {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(4, 3, 2, 3);
        m_sheet = new SheetEditor;
        m_sheet->setObjectName("listeningSheet");
        m_sheet->setAccessibleName(QStringLiteral("Heard notes"));
        m_sheet->setProperty("bare", true);
        m_sheet->setViewer(true);
        m_sheet->setNumbers(false);
        m_sheet->setUndoRedoEnabled(false);
        m_sheet->setFocusPolicy(Qt::NoFocus);
        m_sheet->setFont(sheetFont(13));
        m_sheet->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_sheet->setMinimumHeight(54);
        m_sheet->setPlaceholderText(QStringLiteral("Play some piano on this PC, in a video, a player or a game. The notes show up here as shhh hears them."));
        v->addWidget(m_sheet);
        m_dry.setSingleShot(true);
        m_dry.setInterval(1300);
        connect(&m_dry, &QTimer::timeout, this, [this] { m_sheet->setIssueMarks({}); });
        connect(&Theme::instance(), &Theme::changed, this, qOverload<>(&QWidget::update));
    }
    void write(const QString& text, bool fresh) {
        if (text == m_text) return;
        const qsizetype both = std::min(m_text.size(), text.size());
        qsizetype same = 0;
        while (same < both && m_text[same] == text[same]) ++same;
        QScrollBar* bar = m_sheet->verticalScrollBar();
        const bool follow = bar->value() >= bar->maximum() - 2;
        const int stay = bar->value();
        QTextCursor c(m_sheet->document());
        c.setPosition(int(same));
        c.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
        c.insertText(text.mid(same));
        m_text = text;
        if (fresh && same < text.size()) {
            QTextEdit::ExtraSelection mark;
            mark.cursor = QTextCursor(m_sheet->document());
            mark.cursor.setPosition(int(same));
            mark.cursor.movePosition(QTextCursor::End, QTextCursor::KeepAnchor);
            mark.format.setForeground(Theme::p().accent);
            mark.format.setFontWeight(QFont::DemiBold);
            m_sheet->setIssueMarks({mark});
            m_dry.start();
        } else m_sheet->setIssueMarks({});
        bar->setValue(follow ? bar->maximum() : std::min(stay, bar->maximum()));
    }
    void top() { m_sheet->verticalScrollBar()->setValue(0); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Paper, t.dark ? mix(t.sheet, Qt::black, 0.18) : t.sheet, t.border);
    }
private:
    SheetEditor* m_sheet;
    QTimer m_dry;
    QString m_text;
};

ListeningPanel::ListeningPanel(FloaterWindow* w) : m_window(w) {
    setObjectName("listeningPanel");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    v->addWidget(new Trace(&m_listener));

    auto* line = new QHBoxLayout;
    line->setSpacing(10);
    m_status = new ElidedLabel;
    m_status->setObjectName("listeningStatus");
    m_status->setElideMode(Qt::ElideRight);
    m_status->setFont(uiFont(12, QFont::DemiBold));
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    line->addWidget(m_status, 1);
    m_count = makeLabel({}, 12, QFont::Normal, "3");
    m_count->setObjectName("listeningCount");
    line->addWidget(m_count);
    v->addLayout(line);
    m_progress = new TranscribeUi::ProgressLine;
    m_progress->setObjectName("listeningProgress");
    v->addWidget(m_progress);
    m_problem = makeLabel({}, 12, QFont::Normal, "2", true);
    m_problem->setObjectName("listeningProblem");
    v->addWidget(m_problem);

    m_paper = new ListeningPaper;
    v->addWidget(m_paper, 1);

    m_piano = new CheckBox(QStringLiteral("Piano Check"), m_listener.pianoCheck());
    m_piano->setObjectName("listeningPianoCheck");
    m_piano->setFocusPolicy(Qt::NoFocus);
    m_piano->setToolTip(QStringLiteral("Leaves out what doesn't sound like a piano, such as voices, strings and drums.\nYou can switch it at any time. It also applies to the notes already heard."));
    m_piano->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_piano->setFixedWidth(m_piano->sizeHint().width() + 4);
    connect(m_piano, &QAbstractButton::toggled, this, [this](bool on) { m_listener.setPianoCheck(on); });
    m_above = new QHBoxLayout;
    v->addLayout(m_above);

    auto* row = new QHBoxLayout;
    m_row = row;
    row->setSpacing(6);
    m_start = button(row, QStringLiteral("Start listening"), "listen", Button::Primary, "listeningStart", [this] { start(); });
    m_pause = button(row, QStringLiteral("Pause"), "pause", Button::Secondary, "listeningPause", [this] {
        if (m_listener.state() == State::Paused) m_listener.resume();
        else m_listener.pause();
    });
    m_stop = button(row, QStringLiteral("Stop"), "stop", Button::Primary, "listeningStop", [this] { m_listener.stop(); });
    row->addSpacing(4);
    row->addWidget(m_piano);
    m_save = button(row, QStringLiteral("Save to library"), "library", Button::Primary, "listeningSave", [this] { save(); });
    m_load = button(row, QStringLiteral("Load in Autoplayer"), "play", Button::Tinted, "listeningLoad", [this] { load(); });
    m_load->setToolTip(QStringLiteral("Opens the notes in the Autoplayer. They play when you press Start there."));
    m_hear = new IconButton("sound", QStringLiteral("Listen to the notes"), 28, 15);
    m_hear->setObjectName("listeningHear");
    m_hear->setFocusPolicy(Qt::NoFocus);
    connect(m_hear, &QAbstractButton::clicked, this, [this] { hear(!m_preview.playing()); });
    row->addWidget(m_hear);
    row->addStretch(1);
    m_skip = new Button(QStringLiteral("Skip the check"), {}, Button::Ghost, true);
    m_skip->setObjectName("listeningSkip");
    m_skip->setFocusPolicy(Qt::NoFocus);
    m_skip->setToolTip(QStringLiteral("Keep the notes as they were heard while it played"));
    connect(m_skip, &QAbstractButton::clicked, this, [this] { m_listener.skipCheck(); });
    row->addWidget(m_skip);
    m_again = new IconButton("refresh", QStringLiteral("Listen to something new"), 28, 15);
    m_again->setObjectName("listeningAgain");
    m_again->setFocusPolicy(Qt::NoFocus);
    connect(m_again, &QAbstractButton::clicked, this, [this] { if (settled()) start(); });
    row->addWidget(m_again);
    m_steps << Step{m_again, QStringLiteral("Listen again"), "refresh"};
    v->addLayout(row);

    m_tick.setInterval(200);
    connect(&m_tick, &QTimer::timeout, this, [this] { say(); });
    connect(&m_listener, &LiveListener::stateChanged, this, [this] { changed(); });
    connect(&m_listener, &LiveListener::checkChanged, this, [this] { refresh(); });
    connect(&m_listener, &LiveListener::textChanged, this, [this] {
        m_paper->write(m_listener.text(), m_listener.listening());
        say();
    });
    connect(&m_preview, &Transcribe::Preview::stopped, this, [this] { refresh(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { refresh(); });
    w->canClose = [this] { return settled(); };
    refresh();
}

ListeningPanel::~ListeningPanel() { m_preview.stop(); }

ListeningPanel* ListeningPanel::of(const FloaterWindow* w) { return w ? w->findChild<ListeningPanel*>() : nullptr; }

ListeningPanel* ListeningPanel::current() {
    ListeningPanel* found = nullptr;
    for (FloaterWindow* w : FloaterManager::instance().openFloaters()) {
        ListeningPanel* p = of(w);
        if (p && (!found || p->m_listener.listening() || !found->m_listener.listening())) found = p;
    }
    return found;
}

ListeningPanel* ListeningPanel::present() {
    ListeningPanel* p = current();
    if (!p) return of(FloaterManager::instance().open(QStringLiteral("listening")));
    p->m_window->present();
    return p;
}

QString ListeningPanel::status() const { return m_status->text(); }
QString ListeningPanel::count() const { return m_count->text(); }
QString ListeningPanel::problem() const { return m_problem->text(); }
bool ListeningPanel::idle() const { return m_listener.state() == State::Idle; }

Button* ListeningPanel::button(QHBoxLayout* row, const QString& text, const QString& icon, int look, const char* name, const std::function<void()>& go) {
    auto* b = new Button(text, icon, Button::Variant(look), true);
    b->setObjectName(name);
    b->setFocusPolicy(Qt::NoFocus);
    connect(b, &QAbstractButton::clicked, this, go);
    row->addWidget(b);
    m_steps << Step{b, {}, icon};
    return b;
}

void ListeningPanel::start() {
    hear(false);
    m_name.clear();
    m_loaded.clear();
    m_listener.start(nullptr);
}

void ListeningPanel::changed() {
    const State s = m_listener.state();
    if (m_listener.listening() || s == State::Finishing) m_tick.start();
    else m_tick.stop();
    if (s == State::Done) m_paper->top();
    refresh();
    if (s == State::Done && m_closing) {
        m_closing = false;
        if (!m_listener.unsaved() || save()) m_window->close();
    }
}

void ListeningPanel::refresh() {
    const State s = m_listener.state();
    const bool live = m_listener.listening(), busy = s == State::Finishing, some = s == State::Done && m_listener.notes() > 0;
    const bool kept = some && SheetStore::instance().find(m_listener.savedSheet());
    m_start->setVisible(!live && !busy && !some);
    m_start->setText(s == State::Failed ? QStringLiteral("Try again") : QStringLiteral("Start listening"));
    m_pause->setVisible(live);
    m_pause->setEnabled(s != State::Starting);
    m_pause->setText(s == State::Paused ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    setIcon(m_pause, s == State::Paused ? "play" : "pause");
    m_stop->setVisible(live || (busy && !m_listener.checking()));
    m_stop->setEnabled(s == State::Listening || s == State::Paused);
    m_save->setVisible(some);
    m_save->setEnabled(!kept);
    m_save->setText(kept ? QStringLiteral("Saved") : QStringLiteral("Save to library"));
    m_save->setToolTip(kept ? QStringLiteral("It's in your library") : QStringLiteral("Make a sheet of the notes, under a name you choose"));
    setIcon(m_save, kept ? "check" : "library");
    m_load->setVisible(some);
    m_hear->setVisible(some);
    m_hear->setIconName(m_preview.playing() ? "stop" : "sound");
    m_hear->setToolTip(m_preview.playing() ? QStringLiteral("Stop") : QStringLiteral("Listen to the notes"));
    m_skip->setVisible(busy && m_listener.checking());
    m_again->setVisible(some);
    m_progress->setVisible(busy);
    m_piano->setCheckedSilently(m_listener.pianoCheck());
    placePiano();
    say();
    emit refreshed();
}

void ListeningPanel::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (m_row) placePiano();
}

void ListeningPanel::placePiano() {
    int need = m_piano->width() + 16;
    for (const Button* b : {m_start, m_pause, m_stop, m_skip})
        if (!b->isHidden()) need += b->sizeHint().width() + m_row->spacing();
    const bool above = !m_save->isHidden() || need > m_window->width() - 14;
    const bool now = m_above->indexOf(m_piano) >= 0;
    if (above == now) return;
    (now ? m_above : m_row)->removeWidget(m_piano);
    if (above) m_above->addWidget(m_piano, 1, Qt::AlignLeft);
    else m_row->insertWidget(m_row->indexOf(m_stop) + 2, m_piano);
}

void ListeningPanel::setIcon(Button* b, const QString& icon) {
    b->setIconName(icon);
    for (Step& s : m_steps) if (s.button == b) s.icon = icon;
}

void ListeningPanel::say() {
    const State s = m_listener.state();
    const int n = m_listener.notes();
    QString text, problem, left;
    const char* tone = "2";
    switch (s) {
    case State::Idle: text = QStringLiteral("Ready to listen"); break;
    case State::Starting: text = QStringLiteral("Getting ready"); break;
    case State::Listening:
        switch (m_listener.hearing()) {
        case Hearing::Quiet: text = QStringLiteral("Waiting for sound"); break;
        case Hearing::Sound: text = QStringLiteral("Hearing sound"); break;
        case Hearing::Other: text = QStringLiteral("No piano in this sound"); break;
        case Hearing::Piano: text = QStringLiteral("Hearing a piano"); tone = "1"; break;
        }
        break;
    case State::Paused: text = QStringLiteral("Paused"); break;
    case State::Finishing:
        text = QStringLiteral("Finalizing transcription");
        if (m_listener.checking()) {
            text += QStringLiteral(", %1%").arg(int(m_listener.checkedPart() * 100));
            left = m_listener.checkLeft();
        }
        m_progress->setValue(m_listener.checkedPart());
        break;
    case State::Failed: text = QStringLiteral("Couldn't listen"); problem = m_listener.error(); break;
    case State::Done:
        tone = "1";
        if (!n) text = QStringLiteral("No piano notes were heard");
        else if (const SheetEntry* e = SheetStore::instance().find(m_listener.savedSheet())) text = QStringLiteral("Saved as “%1”").arg(e->name);
        else text = QStringLiteral("Transcription completed");
        problem = m_listener.remark();
        break;
    }
    QStringList count;
    if (!left.isEmpty()) count << left;
    else if (s != State::Idle && s != State::Failed) {
        if (n) count << counted(n);
        count << Audio::clockText(m_listener.seconds());
    }
    const QString counts = count.join(QStringLiteral(" · "));
    const bool other = text != m_status->text() || counts != m_count->text() || problem != m_problem->text();
    if (text != m_status->text()) m_status->setFullText(text);
    tint(m_status, tone);
    m_count->setText(counts);
    m_problem->setText(problem);
    m_problem->setVisible(!problem.isEmpty());
    if (other) emit said();
}

QString ListeningPanel::usualName() const {
    return QStringLiteral("Heard on %1").arg(QLocale().toString(m_listener.begun(), QStringLiteral("d MMMM, H:mm")));
}

bool ListeningPanel::inAutoplayer() const {
    const auto& ap = Autoplayer::instance();
    return !m_loaded.isEmpty() && ap.hasDraft() && ap.text() == m_loaded;
}

bool ListeningPanel::save() {
    if (!m_listener.unsaved()) return true;
    const QString usual = SheetStore::instance().uniqueName(usualName());
    const auto name = Library::askText(m_window, QStringLiteral("Save to library"), QStringLiteral("Sheet name"), m_name.isEmpty() ? usual : m_name, QStringLiteral("Save"));
    if (!name) return false;
    m_name = name->isEmpty() ? usual : *name;
    const Transcribe::SheetConversion c = m_listener.save(m_name);
    if (!c.ok) { notifyError(c.error); return false; }
    if (inAutoplayer()) Autoplayer::instance().keepDraftAs(c.sheetId);
    if (c.replaced) toast(QStringLiteral("These notes are in your library already, as “%1”").arg(c.name), "library");
    else {
        QStringList more;
        if (c.folded) more << QStringLiteral("%1 moved by octaves to fit").arg(counted(c.folded));
        if (c.dropped) more << QStringLiteral("%1 left out, outside the keys you chose").arg(counted(c.dropped));
        toast(QStringLiteral("Saved as the sheet “%1”%2").arg(c.name, more.isEmpty() ? QString() : QStringLiteral(" · ") + more.join(QStringLiteral(" · "))), "library");
    }
    refresh();
    return true;
}

void ListeningPanel::load() {
    hear(false);
    if (const QString id = m_listener.savedSheet(); SheetStore::instance().find(id)) {
        if (!Library::loadIntoAutoplayer(id, m_window, false)) return;
    } else {
        const Midi::Conversion c = m_listener.sheet();
        if (c.text.isEmpty()) { notifyError(QStringLiteral("There are no notes to load")); return; }
        if (!Library::loadUnsavedIntoAutoplayer(m_name.isEmpty() ? usualName() : m_name, c.text, c.timing, m_window)) return;
        m_loaded = Autoplayer::instance().text();
    }
    emit Bus::instance().showAutoplayer();
}

void ListeningPanel::hear(bool on) {
    if (!on) { m_preview.stop(); refresh(); return; }
    QString why;
    const Audio::Transcription t = m_listener.transcription();
    if (t.isEmpty()) return;
    if (!m_preview.play(Audio::performance(t), std::max(0.0, t.notes.first().start - 0.1), &why)) notifyError(why);
    refresh();
}

bool ListeningPanel::settled() {
    if (m_closing) return false;
    const bool live = m_listener.listening() && m_listener.notes() > 0;
    if (!live && (!m_listener.unsaved() || inAutoplayer())) return true;
    if (live) m_listener.pause();
    const int answer = Library::choose(m_window, QStringLiteral("Unsaved notes"), QStringLiteral("Save the notes shhh heard?"),
                                       QStringLiteral("%1 in %2").arg(counted(m_listener.notes()), Audio::clockText(m_listener.seconds())),
                                       {{QStringLiteral("Save"), "library"}, {QStringLiteral("Throw away"), {}, {}, true}, {QStringLiteral("Cancel")}}, 0);
    if (answer == 1) { m_listener.clear(); return true; }
    if (answer != 0) {
        if (live) m_listener.resume();
        return false;
    }
    if (m_listener.state() == State::Done) return save();
    m_closing = true;
    m_listener.stop();
    return false;
}

void buildListeningFloater(FloaterWindow* w, QVBoxLayout* body) { body->addWidget(new ListeningPanel(w), 1); }

Audio::LiveListener* listenerOf(const FloaterWindow* w) {
    ListeningPanel* p = ListeningPanel::of(w);
    return p ? p->listener() : nullptr;
}

void listeningFloaterOptions(FloaterWindow* w, Menu& menu) {
    ListeningPanel* p = ListeningPanel::of(w);
    if (!p) return;
    const QString text = p->listener()->text();
    menu.add(QStringLiteral("Copy the notes as text"), "copy", {}, [text] {
        QGuiApplication::clipboard()->setText(text);
        toast(QStringLiteral("Notes copied"), "copy");
    })->setEnabled(!text.isEmpty());
}

bool listeningFloatersHaveUnsavedNotes() {
    for (FloaterWindow* w : FloaterManager::instance().openFloaters())
        if (ListeningPanel* p = ListeningPanel::of(w); p && p->listener()->unsaved()) return true;
    return false;
}
