#include "ScoreImportView.h"
#include "ScoreRoll.h"
#include "core/Bus.h"
#include "core/Notation.h"
#include "core/OctaveMarks.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "core/library/MuseScoreLink.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/library/BracketOptions.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/library/MidiImportDialog.h"

#include <QDesktopServices>
#include <QLineEdit>
#include <QPainter>
#include <QSettings>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

using namespace Transcribe;

namespace {
Midi::Options savedSheetOptions() {
    QSettings& s = Paths::settings();
    Midi::Options o;
    o.keys = s.value("score/keys", 61).toInt();
    if (!Midi::Options::keyChoices().contains(o.keys)) o.keys = 61;
    o.foldOutOfRange = s.value("score/fold", true).toBool();
    o.lineBreakPerBar = s.value("score/lineBreakPerBar", true).toBool();
    o.brackets = Midi::Brackets::load(QStringLiteral("score"));
    return o;
}

QStringList partNames(const QVector<ScorePart>& parts) {
    QStringList out;
    for (int i = 0; i < parts.size(); ++i) {
        int same = 0, nth = 0;
        for (int k = 0; k < parts.size(); ++k) {
            if (parts[k].name.compare(parts[i].name, Qt::CaseInsensitive)) continue;
            ++same;
            if (k <= i) ++nth;
        }
        const bool hands = same == 2 && parts.size() == 2 && parts[0].keyboard && parts[1].keyboard && parts[0].staves == 1 && parts[1].staves == 1;
        out << (same < 2 ? parts[i].name : hands ? QStringLiteral("%1, %2 staff").arg(parts[i].name, i ? QStringLiteral("lower") : QStringLiteral("upper"))
                                                 : QStringLiteral("%1 %2").arg(parts[i].name).arg(nth));
    }
    return out;
}

QString swatch(const QColor& c, const QString& name) {
    return QStringLiteral("<span style='color:%1'>■</span>&nbsp;%2").arg(c.name(), name);
}
}

ScoreSteps::ScoreSteps(QWidget* parent) : QWidget(parent) {
    setFixedHeight(kCell);
    setObjectName("scoreSteps");
    m_move.setInterval(33);
    connect(&m_move, &QTimer::timeout, this, [this] {
        m_phase = (m_phase + 3) % 130;
        update();
    });
}

void ScoreSteps::reset(bool download) {
    for (Cell& c : m_cells) c = Cell{};
    m_download = download;
    changed();
}

void ScoreSteps::begin(ScoreStep step) {
    for (int i = int(step); i < kScoreSteps; ++i) {
        m_cells[i].state = i == int(step) ? State::Running : m_cells[i].state == State::Failed ? State::Waiting : m_cells[i].state;
        m_cells[i].fraction = -1;
    }
    m_phase = 0;
    changed();
}

void ScoreSteps::done(ScoreStep step, const QString& detail) {
    m_cells[int(step)] = Cell{State::Done, detail, -1};
    changed();
}

void ScoreSteps::fail(ScoreStep step) {
    m_cells[int(step)] = Cell{State::Failed, {}, -1};
    for (int i = int(step) + 1; i < kScoreSteps; ++i) m_cells[i] = Cell{};
    changed();
}

void ScoreSteps::setReceived(qint64 bytes, qint64 total) {
    Cell& c = m_cells[int(ScoreStep::File)];
    if (c.state != State::Running) return;
    c.fraction = total > 0 ? std::clamp(double(bytes) / double(total), 0.0, 1.0) : -1;
    c.detail = total > 0 ? QStringLiteral("%1 of %2").arg(sizeText(bytes), sizeText(total)) : sizeText(bytes);
    update();
}

void ScoreSteps::changed() {
    const bool moving = Theme::motion() && std::any_of(std::begin(m_cells), std::end(m_cells), [](const Cell& c) { return c.state == State::Running; });
    if (moving != m_move.isActive()) moving ? m_move.start() : m_move.stop();
    update();
}

void ScoreSteps::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    m_columns = width() < 600 ? 2 : 4;
    setFixedHeight(m_columns == 2 ? 2 * kCell : kCell);
}

void ScoreSteps::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Card, t.bg, t.border);
    const QString names[] = {m_download ? QStringLiteral("Download") : QStringLiteral("File"), QStringLiteral("Score"), QStringLiteral("Played"), QStringLiteral("Sheet")};
    const QString doing[] = {m_download ? QStringLiteral("Connecting") : QStringLiteral("Opening"), QStringLiteral("Reading the notes"),
                             QStringLiteral("Following the repeats"), QStringLiteral("Writing the keys")};
    const double w = double(width()) / m_columns;
    for (int i = 0; i < kScoreSteps; ++i) {
        const Cell& c = m_cells[i];
        const QRectF cell((i % m_columns) * w, (i / m_columns) * kCell, w, kCell);
        if (i % m_columns) p.fillRect(QRectF(std::round(cell.left()), cell.top() + 1, 1, cell.height() - 2), t.border);
        if (i / m_columns) p.fillRect(QRectF(cell.left() + 1, cell.top(), cell.width() - 1, 1), t.border);
        const double x = cell.left() + 14, room = cell.width() - 26;
        p.setFont(uiFont(11, QFont::Medium));
        p.setPen(t.text3);
        p.drawText(QRectF(x, cell.top() + 9, room, 15), Qt::AlignLeft | Qt::AlignVCenter, names[i]);
        const double after = x + p.fontMetrics().horizontalAdvance(names[i]) + 6;
        if (c.state == State::Done) Icons::draw(p, "check", t.text3, after, cell.top() + 11, 11, 2.2);
        if (c.state == State::Failed) Icons::draw(p, "x", t.danger, after, cell.top() + 11, 11, 2.4);
        QString value = c.detail;
        QColor ink = t.text;
        if (c.state == State::Waiting) { value = QStringLiteral("Waiting"); ink = t.text3; }
        else if (c.state == State::Failed) { value = QStringLiteral("Stopped here"); ink = t.danger; }
        else if (c.state == State::Running) { if (value.isEmpty() || c.fraction < 0) value = doing[i]; ink = t.text2; }
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(ink);
        p.drawText(QRectF(x, cell.top() + 25, room, 18), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(value, Qt::ElideRight, int(room)));
        if (c.state != State::Running) continue;
        const QRectF line(cell.left() + 1, cell.bottom() - 2.5, cell.width() - 2, 2);
        if (c.fraction >= 0) p.fillRect(QRectF(line.left(), line.top(), line.width() * c.fraction, line.height()), t.accent);
        else if (!Theme::motion()) p.fillRect(line, withAlpha(t.accent, 0.45));
        else {
            const double from = line.left() + line.width() * (m_phase - 30) / 100.0;
            p.fillRect(QRectF(from, line.top(), line.width() * 0.3, line.height()).intersected(line), t.accent);
        }
    }
}

ScoreImportView::ScoreImportView(QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);

    auto* head = new QHBoxLayout;
    head->setSpacing(12);
    auto* words = new QVBoxLayout;
    words->setSpacing(2);
    m_title = makeLabel({}, 18, QFont::DemiBold, "1", true, true);
    m_title->setObjectName("scoreTitle");
    m_line = makeLabel({}, 12, QFont::Normal, "2", true);
    m_line->setObjectName("scoreLine");
    words->addWidget(m_title);
    words->addWidget(m_line);
    head->addLayout(words, 1);
    m_page = new Button(QStringLiteral("Its page"), "arrow-up-right", Button::Ghost, true);
    m_page->setObjectName("scorePage");
    connect(m_page, &QAbstractButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl(m_source.page)); });
    head->addWidget(m_page, 0, Qt::AlignTop);
    v->addLayout(head);

    m_steps = new ScoreSteps;
    v->addWidget(m_steps);

    m_problem = new QWidget;
    m_problem->setObjectName("scoreProblem");
    auto* ph = new QHBoxLayout(m_problem);
    ph->setContentsMargins(2, 0, 0, 0);
    ph->setSpacing(8);
    ph->addWidget(new IconView("info", 15, "danger"), 0, Qt::AlignTop);
    m_problemText = makeLabel({}, 13, QFont::Normal, "1", true);
    m_problemText->setObjectName("scoreProblemText");
    ph->addWidget(m_problemText, 1);
    v->addWidget(m_problem);

    m_work = new ResponsiveRow(860, 14);
    m_work->box()->addWidget(buildPreview(), 1);
    m_work->addSide(buildSettings(), 0, Qt::AlignTop);
    v->addWidget(m_work, 1);

    m_notes = makeLabel({}, 12, QFont::Normal, "3", true);
    m_notes->setObjectName("scoreNotes");
    v->addWidget(m_notes);

    auto* actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch(1);
    m_close = new Button(QStringLiteral("Close"), {}, Button::Ghost);
    m_close->setObjectName("scoreClose");
    connect(m_close, &QAbstractButton::clicked, this, [this] {
        listen(false);
        m_job.cancel();
        emit closeRequested();
    });
    m_save = new Button(QStringLiteral("Save to library"), "library", Button::Secondary);
    m_save->setObjectName("scoreSave");
    connect(m_save, &QAbstractButton::clicked, this, [this] { saveSoon(false); });
    m_savePlay = new Button(QStringLiteral("Save and play"), "play", Button::Primary);
    m_savePlay->setObjectName("scoreSavePlay");
    m_savePlay->setToolTip(QStringLiteral("Save the sheet, then load it into the Autoplayer in Automatic mode"));
    connect(m_savePlay, &QAbstractButton::clicked, this, [this] { saveSoon(true); });
    actions->addWidget(m_close);
    actions->addWidget(m_save);
    actions->addWidget(m_savePlay);
    v->addLayout(actions);

    connect(&m_job, &ScoreJob::stepStarted, m_steps, &ScoreSteps::begin);
    connect(&m_job, &ScoreJob::stepDone, m_steps, &ScoreSteps::done);
    connect(&m_job, &ScoreJob::received, m_steps, &ScoreSteps::setReceived);
    connect(&m_job, &ScoreJob::finished, this, [this](bool ok) {
        const std::optional<bool> waiting = std::exchange(m_saveWaits, std::nullopt);
        refresh();
        emit settled(ok);
        if (ok && waiting) saveSoon(*waiting);
    });
    connect(&m_preview, &Preview::positionChanged, this, [this](double s) {
        m_roll->setPlayhead(writtenQuarters(m_score, m_heard, s));
        showTime(s);
    });
    connect(&m_preview, &Preview::stopped, this, [this] {
        m_roll->setPlayhead(-1);
        m_listen->setIconName("play");
        m_listen->setToolTip(QStringLiteral("Listen to it"));
        showTime(0);
    });
    clear();
}

ScoreImportView::~ScoreImportView() { m_preview.stop(); }

QWidget* ScoreImportView::buildPreview() {
    auto* card = new Card(QMargins(1, 1, 1, 1), false, 0);
    card->setObjectName("scorePreview");
    QHBoxLayout* extras = card->addHead(QStringLiteral("Preview"));
    extras->addSpacing(6);
    m_listen = new IconButton("play", QStringLiteral("Listen to it"), 26, 14);
    m_listen->setObjectName("scoreListen");
    connect(m_listen, &QAbstractButton::clicked, this, [this] { listen(!listening()); });
    extras->addWidget(m_listen);
    m_time = makeLabel({}, 12, QFont::Medium, "2");
    m_time->setObjectName("scoreTime");
    extras->addWidget(m_time);
    extras->addStretch(1);
    auto* shown = new SegmentedControl({QStringLiteral("Notes"), QStringLiteral("Sheet")}, 0);
    shown->setObjectName("scoreShown");
    shown->setAccessibleName(QStringLiteral("Preview as notes or as a sheet"));
    extras->addWidget(shown);

    m_views = new QStackedWidget;
    m_roll = new ScoreRoll;
    m_roll->setPlain(true);
    m_roll->setMinimumHeight(300);
    connect(m_roll, &ScoreRoll::noteClicked, this, [this](int id) {
        const Note* n = m_score.find(id);
        if (n && !listening()) m_preview.audition(n->midi, n->velocity);
    });
    m_views->addWidget(m_roll);
    m_text = new SheetEditor;
    m_text->setObjectName("scoreSheetText");
    m_text->setAccessibleName(QStringLiteral("The finished sheet"));
    m_text->setViewer(true);
    m_text->followOctaveMarks([this] { return OctaveMarks::forStored(m_text->toPlainText(), result().sheet.timing, OctaveMarks::Context::current()); });
    m_views->addWidget(m_text);
    connect(shown, &SegmentedControl::changed, this, [this](int i) {
        m_views->setCurrentIndex(i);
        refreshText();
    });
    card->body()->addWidget(m_views, 1);

    auto* legend = makeLabel(swatch(ScoreRoll::handColor(Hand::Right), QStringLiteral("Right hand")) + QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;")
                                 + swatch(ScoreRoll::handColor(Hand::Left), QStringLiteral("Left hand")),
                             11, QFont::Normal, "3");
    legend->setTextFormat(Qt::RichText);
    legend->setContentsMargins(13, 6, 13, 7);
    card->body()->addWidget(legend);
    return card;
}

QWidget* ScoreImportView::buildSettings() {
    auto* side = new QWidget;
    side->setFixedWidth(316);
    auto* v = new QVBoxLayout(side);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);

    auto* box = new Card(QMargins(1, 1, 1, 1), false, 0);
    m_parts = new FieldGroup(QStringLiteral("Instruments"));
    m_parts->setObjectName("scoreParts");
    box->body()->addWidget(m_parts);
    m_partList = new QWidget;
    auto* list = new QVBoxLayout(m_partList);
    list->setContentsMargins(0, 0, 0, 0);
    list->setSpacing(2);
    m_parts->addPlain(m_partList);

    auto* sheet = new FieldGroup(QStringLiteral("Sheet"));
    box->body()->addWidget(sheet);
    m_name = new QLineEdit;
    m_name->setObjectName("scoreName");
    m_name->setMaxLength(80);
    m_name->setPlaceholderText(QStringLiteral("Name"));
    sheet->addRow(QStringLiteral("Name"), {}, m_name, {}, true);

    auto* repeats = new Toggle(Paths::settings().value("score/repeats", true).toBool());
    repeats->setObjectName("scoreRepeats");
    connect(repeats, &QAbstractButton::toggled, this, [this](bool on) {
        Paths::settings().setValue("score/repeats", on);
        change([on](ScoreRequest& r) { r.repeats = on; });
    });
    m_repeats = sheet->addRow(QStringLiteral("Play the repeats"), {}, repeats, QStringLiteral("Repeat signs, endings, D.C., D.S. and codas are written out in the order they are played. Off: each measure once."));

    const Midi::Options o = savedSheetOptions();
    auto* keys = KeyRange::make(o.keys);
    connect(keys, &Dropdown::changed, this, [this, keys] {
        const int n = KeyRange::chosen(keys);
        Paths::settings().setValue("score/keys", n);
        change([n](ScoreRequest& r) { r.sheet.keys = n; });
    });
    sheet->addRow(QStringLiteral("Keys"), {}, keys, KeyRange::help());
    auto* range = new SegmentedControl({QStringLiteral("Move by octaves"), QStringLiteral("Leave out")}, o.foldOutOfRange ? 0 : 1);
    range->setObjectName("scoreRange");
    connect(range, &SegmentedControl::changed, this, [this](int i) {
        Paths::settings().setValue("score/fold", i == 0);
        change([i](ScoreRequest& r) { r.sheet.foldOutOfRange = i == 0; });
    });
    sheet->addRow(QStringLiteral("Notes beyond them"), {}, range);
    m_transpose = new NumberField(-24, 24, 0, QStringLiteral(" st"));
    m_transpose->setObjectName("scoreTranspose");
    m_transpose->setSigned(true);
    connect(m_transpose, &NumberField::valueChanged, this, [this](int st) { change([st](ScoreRequest& r) { r.sheet.transpose = st; }); });
    sheet->addRow(QStringLiteral("Transpose"), {}, m_transpose, QStringLiteral("Moves every note by semitones"));
    auto* lines = new Toggle(o.lineBreakPerBar);
    lines->setObjectName("scoreLines");
    connect(lines, &QAbstractButton::toggled, this, [this](bool on) {
        Paths::settings().setValue("score/lineBreakPerBar", on);
        change([on](ScoreRequest& r) { r.sheet.lineBreakPerBar = on; });
    });
    sheet->addRow(QStringLiteral("A line per measure"), {}, lines, QStringLiteral("The sheet starts a new line at every bar line of the score"));
    auto* brackets = new BracketOptions(o.brackets, true);
    connect(brackets, &BracketOptions::changed, this, [this](const Midi::Brackets& b) {
        b.save(QStringLiteral("score"));
        change([b](ScoreRequest& r) { r.sheet.brackets = b; });
    });
    sheet->addPlain(brackets);
    v->addWidget(box);
    v->addStretch(1);
    return side;
}

void ScoreImportView::setCloseText(const QString& text) { m_close->setText(text); }

void ScoreImportView::setName(const QString& name) {
    if (const QString n = name.simplified().left(80); !n.isEmpty()) m_name->setText(SheetStore::instance().uniqueName(n));
}

void ScoreImportView::saveSoon(bool play) {
    if (busy()) { m_saveWaits = play; return; }
    if (const QString id = save(); !id.isEmpty()) emit saved(id, play);
}

void ScoreImportView::clear() {
    listen(false);
    m_job.clear();
    m_saveWaits.reset();
    m_open = false;
    m_score = {};
    m_roll->setScore(nullptr);
    m_shownText.clear();
    m_text->clear();
    m_name->clear();
    m_transpose->setValue(0, false);
    m_steps->reset(false);
    refresh();
}

ScoreRequest ScoreImportView::defaultRequest() {
    ScoreRequest r;
    r.repeats = Paths::settings().value("score/repeats", true).toBool();
    r.sheet = savedSheetOptions();
    return r;
}

void ScoreImportView::open(const Source& source) {
    ScoreRequest r = defaultRequest();
    r.path = source.path;
    r.url = source.url;
    r.name = source.name;
    begin(source, r);
}

void ScoreImportView::openLink(const QString& url) {
    ScoreRequest r = defaultRequest();
    r.libreScoreInput = url;
    r.mayOpenBrowser = true;
    begin({{}, {}, {}, {}, QStringLiteral("MuseScore"), url}, r);
}

void ScoreImportView::begin(const Source& source, ScoreRequest request) {
    clear();
    m_source = source;
    m_steps->reset(source.path.isEmpty());
    m_job.start(request);
    m_repeats->setVisible(!fromLink());
    refresh();
}

void ScoreImportView::change(const std::function<void(ScoreRequest&)>& edit) {
    if (!m_open) return;
    m_job.change(edit);
}

void ScoreImportView::setParts(const QList<int>& parts) {
    if (!parts.isEmpty()) change([parts](ScoreRequest& r) { r.parts = parts; });
}

bool ScoreImportView::ready() const { return m_open && !busy() && result().ok && result().sheet.events > 0; }

QString ScoreImportView::problem() const { return m_problem->isHidden() ? QString() : m_problemText->text(); }

void ScoreImportView::refresh() {
    const ScoreResult& r = result();
    const bool first = !m_open && r.ok;
    const bool failed = !busy() && !r.ok && !r.error.isEmpty();
    if (first) m_open = true;
    if (r.ok) {
        const bool playing = listening();
        if (playing) listen(false);
        m_score = r.score;
        m_roll->setScore(&m_score);
        m_heard = heard();
        if (first) setName(m_source.name.isEmpty() ? r.score.title : m_source.name);
        refreshParts();
        refreshText();
        showTime(0);
    }
    if (failed) m_steps->fail(r.reached);
    const QString file = QFileInfo(m_source.path).fileName();
    m_title->setText(!m_source.name.isEmpty() ? m_source.name : m_open ? r.score.title : file);
    QStringList about;
    const QString author = !m_source.author.isEmpty() ? m_source.author : m_open ? r.facts.composer : QString();
    for (const QString& t : {author, m_source.from.isEmpty() && m_open ? file : m_source.from}) if (!t.isEmpty()) about << t;
    m_line->setText(about.join(QStringLiteral(" · ")));
    m_line->setVisible(!about.isEmpty());
    m_page->setVisible(!m_source.page.isEmpty());

    m_problem->setVisible(failed || (m_open && r.ok && r.sheet.events == 0));
    m_problemText->setText(failed ? r.error : QStringLiteral("None of the notes fit the keys kept. Choose more keys, or move the notes by octaves."));
    m_work->setVisible(m_open);
    QStringList notes = r.ok && r.sheet.events ? r.sheet.warnings : QStringList();
    m_notes->setText(notes.join(QStringLiteral(". ")));
    m_notes->setVisible(m_open && !notes.isEmpty());
    m_save->setVisible(m_open);
    m_savePlay->setVisible(m_open);
    m_save->setEnabled(ready());
    m_savePlay->setEnabled(ready());
}

void ScoreImportView::refreshParts() {
    const QVector<ScorePart>& parts = result().facts.parts;
    const QStringList names = partNames(parts);
    if (m_partBoxes.size() != parts.size()) {
        Library::clearLayout(m_partList->layout());
        m_partBoxes.clear();
        for (int i = 0; i < parts.size(); ++i) {
            auto* box = new CheckBox(names[i], parts[i].chosen);
            box->setObjectName("scorePart");
            connect(box, &QAbstractButton::toggled, this, [this, box] {
                QList<int> chosen;
                for (int k = 0; k < m_partBoxes.size(); ++k) if (m_partBoxes[k]->isChecked()) chosen << k;
                if (chosen.isEmpty()) {
                    box->setCheckedSilently(true);
                    notifyInfo(QStringLiteral("At least one instrument has to stay"), "piano");
                    return;
                }
                setParts(chosen);
            });
            m_partBoxes << box;
            m_partList->layout()->addWidget(box);
        }
    }
    for (int i = 0; i < parts.size(); ++i) {
        const ScorePart& p = parts[i];
        m_partBoxes[i]->setCheckedSilently(p.chosen);
        m_partBoxes[i]->setDetail(p.drums ? QStringLiteral("Drums") : p.notes ? QStringLiteral("%L1 notes").arg(p.notes) : QStringLiteral("No notes"));
        m_partBoxes[i]->setEnabled(!p.drums && p.notes > 0);
    }
    m_parts->setVisible(!parts.isEmpty());
}

void ScoreImportView::refreshText() {
    if (m_views->currentIndex() != 1 || m_shownText == result().sheet.text) return;
    m_shownText = result().sheet.text;
    m_text->setPlainText(m_shownText);
}

void ScoreImportView::showTime(double seconds) {
    m_time->setText(QStringLiteral("%1 / %2").arg(lengthText(seconds), lengthText(m_heard.totalSeconds())));
}

Performance ScoreImportView::heard() const {
    Performance p = result().played;
    const Midi::Options& o = m_job.request().sheet;
    const auto [low, high] = Midi::Options::keyRange(o.keys);
    QVector<PerformedNote> kept;
    kept.reserve(p.notes.size());
    for (PerformedNote n : std::as_const(p.notes)) {
        n.midi += o.transpose;
        if (n.midi < low || n.midi > high) {
            if (!o.foldOutOfRange) continue;
            n.midi = Notation::foldMidi(n.midi, low, high);
        }
        kept << n;
    }
    p.notes = kept;
    return p;
}

void ScoreImportView::listen(bool on) {
    if (!on) { m_preview.stop(); return; }
    if (!m_open || m_heard.notes.isEmpty()) return;
    double from = 0;
    if (const int id = m_roll->selected())
        for (const PerformedNote& n : std::as_const(m_heard.notes))
            if (n.noteId == id) { from = std::max(0.0, m_heard.seconds(n.start) - 0.05); break; }
    QString why;
    if (!m_preview.play(m_heard, from, &why)) { notifyError(why); return; }
    m_listen->setIconName("stop");
    m_listen->setToolTip(QStringLiteral("Stop"));
}

QString ScoreImportView::save(const QString& wanted) {
    if (!ready()) return {};
    listen(false);
    const ScoreResult& r = result();
    QString name = wanted.simplified().isEmpty() ? m_name->text().simplified() : wanted.simplified();
    if (name.isEmpty()) name = r.score.title;
    QString why;
    auto& store = SheetStore::instance();
    if (fromLink()) {
        QString file;
        const QString id = MuseScoreLink::save(m_job, name.left(80), &file, &why);
        if (id.isEmpty()) { notifyError(why); return {}; }
        toast(QStringLiteral("“%1” is in your library").arg(store.find(id)->name), "library");
        return id;
    }
    const QString id = MidiImport::makeSheet(name.left(80), r.sheet, m_job.request().sheet.keys, &why);
    if (id.isEmpty()) { notifyError(why); return {}; }
    const SheetEntry* e = store.find(id);
    SheetMeta meta;
    meta.name = e->name;
    meta.author = m_source.author.isEmpty() ? r.facts.composer : m_source.author;
    meta.description = m_source.from;
    if (!m_source.page.isEmpty()) meta.description += QStringLiteral("\n") + m_source.page;
    if (!meta.author.isEmpty() || !meta.description.isEmpty()) store.setMeta(id, meta);
    toast(QStringLiteral("“%1” is in your library").arg(meta.name), "library");
    return id;
}
