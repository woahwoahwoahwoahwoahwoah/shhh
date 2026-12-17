#include "YouTubeCard.h"
#include "core/Paths.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QRegularExpression>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using TranscribeUi::label;

namespace {
QString clock(double s) {
    const int whole = int(std::max(0.0, s));
    return whole >= 3600 ? QStringLiteral("%1:%2:%3").arg(whole / 3600).arg((whole / 60) % 60, 2, 10, QLatin1Char('0')).arg(whole % 60, 2, 10, QLatin1Char('0'))
                         : QStringLiteral("%1:%2").arg(whole / 60).arg(whole % 60, 2, 10, QLatin1Char('0'));
}

// A file name of the video's title.
QString fileNameFor(const YouTube::Info& i) {
    QString n = i.title;
    n.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")), QStringLiteral(" "));
    n = n.simplified().left(90).trimmed();
    while (n.endsWith(QLatin1Char('.'))) n.chop(1);
    return n.isEmpty() ? QStringLiteral("YouTube ") + i.link.id : n;
}
} // namespace

QString YouTubeCard::folder() { return Paths::sub(QStringLiteral("audio-heard")); }

YouTubeCard::YouTubeCard(QWidget* parent) : QWidget(parent) {
    setObjectName("youTubeCard");
    openLink = [](const QUrl& u) { return QDesktopServices::openUrl(u); };
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* card = new Card(QMargins(18, 16, 18, 16), false, 10);
    outer->addWidget(card);
    auto* head = new QHBoxLayout;
    head->setSpacing(14);
    head->addWidget(new IconTile("play", 36, 18), 0, Qt::AlignTop);
    auto* words = new QVBoxLayout;
    words->setSpacing(3);
    words->addWidget(label(QStringLiteral("From a YouTube link"), 14, QFont::DemiBold));
    words->addWidget(label(QStringLiteral("shhh plays the video in your browser and listens to this PC while it does, then reads what it heard like any "
                                          "recording. YouTube doesn't allow downloading, so it takes as long as the video. Other sounds would be "
                                          "heard too: keep them quiet meanwhile."), 12, QFont::Normal, "2", true));
    head->addLayout(words, 1);
    card->body()->addLayout(head);

    // The link.
    m_entry = new QWidget;
    auto* row = new QHBoxLayout(m_entry);
    row->setContentsMargins(0, 2, 0, 0);
    row->setSpacing(8);
    m_edit = new QLineEdit;
    m_edit->setObjectName("youTubeLink");
    m_edit->setPlaceholderText(QStringLiteral("https://www.youtube.com/watch?v=…"));
    m_edit->setAccessibleName(QStringLiteral("YouTube link"));
    m_edit->setClearButtonEnabled(true);
    m_edit->setMinimumWidth(120);
    m_edit->setMinimumHeight(34);
    row->addWidget(m_edit, 1);
    m_go = new Button(QStringLiteral("Listen to it"), "waveform", Button::Primary);
    m_go->setObjectName("youTubeGo");
    row->addWidget(m_go);
    card->body()->addWidget(m_entry);
    auto* under = new QHBoxLayout;
    under->setSpacing(10);
    m_message = label({}, 12, QFont::Normal, "2", true);
    m_message->setObjectName("youTubeMessage");
    under->addWidget(m_message, 1);
    m_anyway = new Button(QStringLiteral("Try it anyway"), "play", Button::Ghost, true);
    m_anyway->setObjectName("youTubeAnyway");
    m_anyway->setToolTip(QStringLiteral("Opens it in your browser: it may play there if you're signed in and allowed to see it"));
    under->addWidget(m_anyway, 0, Qt::AlignTop);
    card->body()->addLayout(under);

    // While it plays.
    m_live = new QWidget;
    auto* lv = new QVBoxLayout(m_live);
    lv->setContentsMargins(0, 4, 0, 0);
    lv->setSpacing(8);
    auto* top = new QHBoxLayout;
    top->setSpacing(12);
    m_title = label({}, 13, QFont::DemiBold, "1", true);
    m_title->setObjectName("youTubeTitle");
    top->addWidget(m_title, 1);
    m_time = label({}, 13, QFont::DemiBold);
    m_time->setObjectName("youTubeTime");
    top->addWidget(m_time, 0, Qt::AlignTop);
    lv->addLayout(top);
    m_level = new TranscribeUi::ProgressLine;
    m_level->setToolTip(QStringLiteral("How loud the PC's sound is now"));
    lv->addWidget(m_level);
    m_state = label({}, 12, QFont::Normal, "2", true);
    m_state->setObjectName("youTubeState");
    lv->addWidget(m_state);
    auto* buttons = new ChipFlow;
    buttons->setSpacing(8, 8);
    m_finish = new Button(QStringLiteral("Finish and read"), "check", Button::Primary, true);
    m_finish->setObjectName("youTubeFinish");
    m_finish->setToolTip(QStringLiteral("Stop listening now and find the notes in what was heard"));
    m_again = new Button(QStringLiteral("Start over"), "refresh", Button::Secondary, true);
    m_again->setObjectName("youTubeAgain");
    m_again->setToolTip(QStringLiteral("Drop what was heard so far: after an ad, say, as the video itself begins"));
    m_open = new Button(QStringLiteral("Open the video again"), "arrow-up-right", Button::Ghost, true);
    m_cancel = new Button(QStringLiteral("Cancel"), "x", Button::Ghost, true);
    m_cancel->setObjectName("youTubeCancel");
    for (Button* b : {m_finish, m_again, m_open, m_cancel}) buttons->add(b);
    lv->addWidget(buttons);
    card->body()->addWidget(m_live);

    connect(m_go, &QAbstractButton::clicked, this, &YouTubeCard::begin);
    connect(m_edit, &QLineEdit::returnPressed, this, &YouTubeCard::begin);
    // A link that can't be one is said a moment after typing stops — not while it's being typed.
    m_typing.setSingleShot(true);
    m_typing.setInterval(450);
    connect(m_edit, &QLineEdit::textChanged, this, [this] { m_anyway->hide(); say({}, false); m_typing.start(); });
    connect(&m_typing, &QTimer::timeout, this, [this] {
        if (m_stage != Stage::Entry || m_edit->text().trimmed().isEmpty()) return;
        QString why;
        if (!YouTube::parse(m_edit->text(), &why).isValid()) say(why, true);
    });
    connect(m_anyway, &QAbstractButton::clicked, this, [this] { listen(m_info); });
    connect(m_finish, &QAbstractButton::clicked, this, [this] { m_listener.finish(); });
    connect(m_again, &QAbstractButton::clicked, this, [this] { m_listener.startOver(); refresh(); });
    connect(m_open, &QAbstractButton::clicked, this, [this] { if (openLink) openLink(m_info.link.watchUrl()); });
    connect(m_cancel, &QAbstractButton::clicked, this, &YouTubeCard::stop);
    connect(&m_listener, &Audio::SoundListener::changed, this, &YouTubeCard::refresh);
    connect(&m_listener, &Audio::SoundListener::finished, this, &YouTubeCard::done);
    m_tick.setInterval(66);
    connect(&m_tick, &QTimer::timeout, this, &YouTubeCard::refresh);
    m_anyway->hide();
    show(Stage::Entry);
}

YouTubeCard::~YouTubeCard() { m_listener.disconnect(this); m_listener.cancel(); }

QString YouTubeCard::message() const { return m_message->isHidden() ? QString() : m_message->text(); }

void YouTubeCard::say(const QString& text, bool problem) {
    m_message->setText(problem && !text.isEmpty() && !text.endsWith(QLatin1Char('.')) ? text + QLatin1Char('.') : text);
    m_message->setProperty("tone", problem ? "1" : "2");
    m_message->style()->unpolish(m_message);
    m_message->style()->polish(m_message);
    m_message->setVisible(!text.isEmpty());
}

void YouTubeCard::showProblem(const QString& text) { show(Stage::Entry); say(text, true); }

void YouTubeCard::show(Stage s) {
    m_stage = s;
    m_entry->setVisible(s != Stage::Listening);
    m_live->setVisible(s == Stage::Listening);
    m_edit->setEnabled(s == Stage::Entry);
    m_go->setEnabled(s == Stage::Entry);
    if (s != Stage::Entry) m_anyway->hide();
    if (s == Stage::Listening) m_tick.start(); else m_tick.stop();
    refresh();
}

void YouTubeCard::setLink(const QString& text) {
    if (m_stage != Stage::Entry) return;
    m_edit->setText(text.trimmed());
    m_edit->setFocus();
}

void YouTubeCard::begin() {
    if (m_stage != Stage::Entry) return;
    m_typing.stop();
    m_anyway->hide();
    QString why;
    const YouTube::Link link = YouTube::parse(m_edit->text(), &why);
    if (!link.isValid()) { say(why, true); m_edit->setFocus(); return; }
    if (blocked) if (const QString b = blocked(); !b.isEmpty()) { say(b, true); return; }
    show(Stage::LookingUp);
    say(QStringLiteral("Looking the video up on YouTube…"), false);
    const int mine = ++m_lookup;
    YouTube::lookUp(link, this, [this, mine](const YouTube::Info& info) { if (mine == m_lookup && m_stage == Stage::LookingUp) found(info); });
}

void YouTubeCard::found(const YouTube::Info& info) {
    m_info = info;
    if (info.found()) { listen(info); return; }
    show(Stage::Entry);
    say(info.problem, true);
    m_anyway->setVisible(info.status == YouTube::Info::Status::Private);
}

void YouTubeCard::listen(const YouTube::Info& info) {
    m_info = info;
    const QString base = QDir(folder()).filePath(fileNameFor(info));
    QString path = base + QStringLiteral(".wav");
    for (int n = 2; QFile::exists(path); ++n) path = QStringLiteral("%1 (%2).wav").arg(base).arg(n);
    emit listeningStarted();
    QString err;
    if (!m_listener.start(path, &err)) { show(Stage::Entry); say(err, true); return; }
    m_title->setText(info.channel.isEmpty() ? fileNameFor(info) : QStringLiteral("%1 — %2").arg(info.title, info.channel));
    say({}, false);
    show(Stage::Listening);
    // Listening first, then the video: its first note isn't missed.
    if (!openLink || !openLink(info.link.watchUrl()))
        say(QStringLiteral("Your browser couldn't be opened. Open the video there yourself: %1").arg(info.link.watchUrl().toString()), true);
}

void YouTubeCard::stop() {
    ++m_lookup;
    m_listener.cancel();
    say({}, false);
    show(Stage::Entry);
}

void YouTubeCard::refresh() {
    if (m_stage != Stage::Listening) return;
    const bool hearing = m_listener.state() == Audio::SoundListener::State::Hearing;
    const double level = m_listener.level();   // in decibels along the bar: −60 … 0
    m_level->setValue(level <= 0.001 ? 0.0 : std::clamp(1.0 + 20.0 * std::log10(level) / 60.0, 0.0, 1.0));
    auto set = [](QLabel* l, const QString& t) { if (l->text() != t) l->setText(t); };
    set(m_time, hearing ? clock(m_listener.seconds()) : QString());
    const double quiet = m_listener.quietFor();
    if (!hearing) set(m_state, quiet < 25 ? QStringLiteral("Waiting for the video to start. Press play in your browser if it doesn't by itself.")
                                          : QStringLiteral("Nothing heard yet. Is the video playing, and not muted? It must play through this PC's main sound output."));
    else if (quiet >= 2) set(m_state, QStringLiteral("It's quiet: done in %1 s, unless the music goes on.").arg(int(std::ceil(std::max(0.0, Audio::SoundListener::kEndQuiet - quiet)))));
    else set(m_state, QStringLiteral("Listening. It stops by itself when the video ends. Was that an ad? Choose Start over as the video begins."));
    m_finish->setEnabled(hearing && m_listener.seconds() >= Audio::SoundListener::kLeast);
    m_again->setEnabled(hearing);
}

void YouTubeCard::done(bool ok) {
    const QString path = m_listener.path(), error = m_listener.error();
    show(Stage::Entry);
    if (!ok) { say(error, true); return; }
    say({}, false);
    m_edit->clear();
    m_typing.stop();
    emit heard(path, m_info.title);
}
