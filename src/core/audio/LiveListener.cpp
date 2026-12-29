#include "LiveListener.h"
#include "AdvancedEngine.h"
#include "Analysis.h"
#include "AudioMidi.h"
#include "Listen.h"
#include "NoteModel.h"
#include "PianoCheck.h"
#include "SoundTape.h"
#include "core/FullSpeed.h"
#include "core/Midi.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "core/Timing.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMutex>
#include <QSaveFile>
#include <QThread>
#include <QWaitCondition>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <limits>
#include <utility>
#include <vector>

namespace Audio {

namespace {
constexpr int kWideRate = SoundSource::kRate;
constexpr int kStep = kWideRate * 2 / 5;
constexpr float kSilence = 0.0001f;
constexpr double kLeadIn = 0.2;
constexpr double kPatience = 8.0;
constexpr double kPauseGap = 0.35;
constexpr int kRegion = int(16 * kFrameRate);
constexpr int kSettled = int(4 * kFrameRate);
constexpr int kNewest = 6;
constexpr int kProgress = 20;
constexpr double kSame = 0.05;
constexpr double kAgain = 0.006;
constexpr double kOverlap = 0.07;
constexpr double kTogether = 0.03;
constexpr int kLevelBlock = 1024;
constexpr int kLevels = int(60 / LiveListener::kLevelStep);

constexpr double kFirstLook = 6.0;
constexpr double kLeastStep = 2.0, kMostStep = AdvancedEngine::kStep;
constexpr double kBeyond = AdvancedEngine::kBeyond;
constexpr double kUnsureEdge = 0.15;
constexpr double kMostBusy = 0.6;
constexpr double kLull = 1.5;
constexpr double kKept = 20.0;
constexpr int kTakesNoted = 20;

struct Judged {
    Note note;
    NoteTraits traits;
    double struck = 0;
    double sure = 0, falls = 0;
    bool careful = false, taken = false;
};

struct Chunk {
    std::vector<float> stereo;
    qint64 at = 0;
    bool cut = false;
    qint64 frames() const { return qint64(stereo.size()) / 2; }
};

struct Place { qint64 take = 0, captured = 0; };

struct Tally { int unsure = 0, foreign = 0, joined = 0; };

float levelOf(double squares, int count) {
    const double db = 10 * std::log10(squares / std::max(1, count) + 1e-9);
    return float(std::clamp((db + 54) / 48, 0.0, 1.0));
}

void order(QVector<Judged>& list) {
    std::stable_sort(list.begin(), list.end(), [](const Judged& a, const Judged& b) {
        return a.note.start != b.note.start ? a.note.start < b.note.start : a.note.midi < b.note.midi;
    });
}

double fallsAt(const Activations& a, const Note& n) {
    constexpr double kFallen = 0.8;
    constexpr int kPeakWithin = 14, kGrace = 3, kFor = 3;
    const int key = n.midi - kLowestMidi, first = int(std::lround(n.start * kFrameRate)), last = std::min(a.frames, int(std::lround(n.end * kFrameRate)));
    if (key < 0 || key >= kKeys || first < 0) return n.end;
    int top = 0, below = 0;
    for (int f = first; f < std::min(last, first + kPeakWithin); ++f) top = std::max(top, int(a.noteRow(f)[key]));
    for (int f = first + kGrace; f < last; ++f) {
        below = a.noteRow(f)[key] < kFallen * top ? below + 1 : 0;
        if (below == kFor) return frameTime(f - kFor + 1);
    }
    return n.end;
}

void weighCareful(QVector<Judged>& list, const Activations& a) {
    QVector<Note> notes;
    QVector<double> struck;
    for (const Judged& j : std::as_const(list)) {
        notes << j.note;
        struck << j.struck;
    }
    const QVector<double> sure = weigh(&notes, a, struck);
    for (int i = 0; i < list.size(); ++i) {
        list[i].note.second = notes[i].second;
        list[i].sure = sure[i];
    }
}

void weighQuick(QVector<Judged>& list, const Activations& a) {
    for (int i = 0; i < list.size(); ++i) {
        Judged& j = list[i];
        const Note& n = j.note;
        PianoCheck::Quick q;
        q.attack = n.attack;
        q.strength = n.strength;
        const auto look = [&](const Note& other) {
            if (other.end < n.start + 0.01 || !PianoCheck::overtoneOf(n.midi, other.midi)) return;
            q.overtone = std::max(q.overtone, other.strength / std::max(0.05, n.strength) * (std::abs(other.start - n.start) < 0.05 ? 1.0 : 0.5));
        };
        bool met = false;
        for (int k = i - 1; k >= 0 && list[k].note.start > n.start - 6; --k) {
            look(list[k].note);
            if (!met && list[k].note.midi == n.midi) {
                met = true;
                q.again = n.start - list[k].note.end < 0.03;
            }
        }
        for (int k = i + 1; k < list.size() && list[k].note.start < n.start + 0.05; ++k) look(list[k].note);
        const Echo e = echoOf(a, n);
        q.grew = e.sound - e.before;
        j.sure = PianoCheck::sureQuick(q, j.traits);
    }
}

struct Second { int index; double at; bool alone; int around = 0, aloneAround = 0; };

QVector<Second> compared(const QVector<Judged>& quick, const QVector<Judged>& careful, double until, double least, double span) {
    QHash<int, QVector<QPair<double, double>>> known;
    for (const Judged& j : careful) if (j.sure > PianoCheck::kPlausible) known[j.note.midi] << qMakePair(j.note.start, j.note.end);
    QVector<Second> out;
    for (int i = 0; i < quick.size(); ++i) {
        const Note& n = quick[i].note;
        if (quick[i].sure <= least || n.start >= until) continue;
        const auto same = known.constFind(n.midi);
        bool found = false;
        if (same != known.constEnd())
            for (auto it = std::upper_bound(same->cbegin(), same->cend(), n.start + kOverlap, [](double at, const QPair<double, double>& k) { return at < k.first; }); it != same->cbegin() && !found;) {
                --it;
                found = it->first >= n.start - kOverlap || it->second > n.start + 0.03;
                if (it->first < n.start - kOverlap) break;
            }
        out << Second{i, n.start, !found};
    }
    int from = 0, to = 0, alone = 0;
    for (Second& s : out) {
        while (to < out.size() && out[to].at <= s.at + span) alone += out[to++].alone;
        while (out[from].at < s.at - span) alone -= out[from++].alone;
        s.around = to - from;
        s.aloneAround = alone;
    }
    return out;
}

QVector<Judged> overheard(const QVector<Judged>& quick, const QVector<Judged>& careful, double until, bool pianoCheck) {
    constexpr double kSureOf = 2.5, kStruckOf = 0.5, kSpan = 15, kUsualShare = 0.05, kUsual = 1.5, kMostShare = 0.5;
    QVector<Judged> out;
    for (const Second& s : compared(quick, careful, until, kSureOf, kSpan))
        if (s.alone && (!pianoCheck || quick[s.index].struck > kStruckOf) && s.aloneAround > kUsual + kUsualShare * s.around && s.aloneAround < kMostShare * s.around) out << quick[s.index];
    return out;
}

QVector<QPair<double, double>> otherInstruments(const QVector<Judged>& quick, const QVector<Judged>& careful, double until) {
    constexpr double kSpan = 6, kEvery = -1e9;
    constexpr int kFewest = 4;
    QVector<QPair<double, double>> out;
    for (const Second& s : compared(quick, careful, until, kEvery, kSpan)) {
        if (s.around < kFewest || 2 * s.aloneAround <= s.around) continue;
        const double from = s.at - 0.1, to = quick[s.index].note.end;
        if (!out.isEmpty() && from <= out.last().second + 1) out.last().second = std::max(out.last().second, to);
        else out << qMakePair(from, to);
    }
    return out;
}

QVector<Note> chosen(const QVector<Judged>& list, const Settings& s, bool pianoCheck, Tally* tally) {
    const Limits limits(s.detection);
    const double least = PianoCheck::kQuick.least + (50 - s.detection) * 0.03;
    const auto likely = [&](const Judged& j) { return j.careful ? limits.passes(j.note.attack, j.sure) : j.taken || j.sure > least; };
    QVector<PianoCheck::Vote> votes;
    QVector<double> around;
    if (pianoCheck) {
        votes.reserve(list.size());
        for (const Judged& j : list) votes.append({j.note.start, j.struck, j.sure});
        around = PianoCheck::surroundings(votes);
    }
    QVector<Note> out;
    QHash<int, int> last;
    for (int i = 0; i < list.size(); ++i) {
        const Note& n = list[i].note;
        const int before = last.value(n.midi, -1);
        if (!likely(list[i])) {
            ++tally->unsure;
            if (before >= 0 && out[before].end >= n.start - 0.03 && out[before].end < n.end) {
                out[before].end = n.end;
                ++tally->joined;
            }
            continue;
        }
        if (pianoCheck && PianoCheck::foreign(votes[i], around[i], list[i].careful ? PianoCheck::kCareful : PianoCheck::kQuick)) {
            ++tally->foreign;
            continue;
        }
        if (before >= 0) out[before].end = std::min(out[before].end, n.start);
        last.insert(n.midi, int(out.size()));
        out << n;
    }
    for (int i = 0; i < out.size(); ++i) out[i].id = i + 1;
    return out;
}
}

struct LiveListener::Take {
    Settings settings;
    Record record;
    std::atomic_bool cancel{false}, halt{false}, ended{false}, paused{false};
    std::atomic_bool opened{false}, loaded{false}, pianoCheck{true};
    quint64 id = 0;

    mutable QMutex lock;
    QWaitCondition more;
    std::deque<Chunk> incoming;
    bool closed = false;
    qint64 waiting = 0;
    qint64 captured = 0;
    qint64 loudAt = -1, soundSince = -1;
    QVector<float> levels;

    SoundTape tape;
    double lastLoud = 0;
    QVector<Place> places;
    Activations so;
    int frames = 0;
    bool settled = false, following = false, finished = false;
    QVector<Judged> quick, careful;
    double carefulTo = 0, looked = 0;
    bool verified = false;
    QVector<Pedal> pedals;

    Transcription result;
    QVector<Note> shown;
    QString text;
    QString remark;
    QElapsedTimer pass;
    double passTo = 0, passCost = 0;
    Diagnostics facts;

    QMutex composing;
    QElapsedTimer written;
    qint64 rest = 0;
    bool stale = false;

    Judged judge(const Note& note) const {
        const double from = std::max(0.0, note.start - 0.25);
        const qint64 first = qint64(from * kSampleRate);
        const int want = int((std::min(note.end, note.start + PianoCheck::kLook) + 0.1 - from) * kSampleRate) + 1;
        std::vector<float> x(static_cast<size_t>(want));
        qint64 have = 0;
        {
            QMutexLocker l(&lock);
            halve(tape, first, want, x.data());
            have = tape.size() / 2 - first;
        }
        const double origin = double(first) / kSampleRate;
        std::vector<float> led;
        const float* data = x.data();
        qint64 count = std::clamp<qint64>(have, 0, want);
        double at = origin;
        if (note.start - origin < 0.24) {
            const size_t lead = size_t(0.25 * kSampleRate);
            led.assign(lead, 0.f);
            led.insert(led.end(), x.begin(), x.begin() + count);
            data = led.data();
            count += qint64(lead);
            at -= double(lead) / kSampleRate;
        }
        Judged j;
        j.note = note;
        j.traits = PianoCheck::measure(data, count, at, note);
        j.struck = PianoCheck::struck(j.traits);
        return j;
    }

    static bool watched(const Judged& j, const Note& n) { return j.traits.heard >= std::min(PianoCheck::kLook, n.length()) - 0.06; }

    double seconds() const { return double(tape.size()) / kWideRate; }
    double lastWorth() const { return lastLoud + kBeyond; }
    double passDone() const { return pass.isValid() && passCost > 0 ? std::min(0.95, pass.elapsed() / 1000.0 / passCost) : 0.0; }

    double capturedAt(double takeSeconds) const {
        const qint64 s = qint64(takeSeconds * kWideRate);
        qint64 at = s;
        for (const Place& p : places) {
            if (p.take > s) break;
            at = p.captured + (s - p.take);
        }
        return double(at) / kWideRate;
    }
};

std::function<std::unique_ptr<SoundSource>()> LiveListener::source;
std::optional<double> LiveListener::pace;

double LiveListener::alongside() {
    if (pace) return *pace;
    const int threads = QThread::idealThreadCount();
    return !AdvancedEngine::quick() ? 0.0 : threads >= 8 ? 0.5 : threads >= 4 ? 0.35 : 0.25;
}

LiveListener::LiveListener(QObject* parent) : QObject(parent) {
    if (auto* app = QCoreApplication::instance()) connect(app, &QCoreApplication::aboutToQuit, this, &LiveListener::end);
}

LiveListener::~LiveListener() { end(); }

void LiveListener::end() {
    drop();
    for (QThread* t : std::exchange(m_threads, {})) {
        t->disconnect(this);
        t->wait();
        delete t;
    }
}

void LiveListener::run(const QString& name, const std::function<void()>& work, int priority) {
    QThread* t = QThread::create(work);
    t->setObjectName(name);
    m_threads << t;
    connect(t, &QThread::finished, this, [this, t] {
        if (!m_threads.removeOne(t)) return;
        t->wait();
        t->deleteLater();
    });
    t->start(QThread::Priority(priority));
}

void LiveListener::post(const Take& t, const std::function<void()>& what) {
    QMetaObject::invokeMethod(this, [this, id = t.id, what] { if (m_take && m_take->id == id) what(); }, Qt::QueuedConnection);
}

void LiveListener::set(State s) {
    if (m_state == s) return;
    m_state = s;
    emit stateChanged();
}

void LiveListener::drop() {
    if (!m_take) return;
    m_take->cancel = m_take->halt = m_take->ended = true;
    {
        QMutexLocker l(&m_take->lock);
        m_take->more.wakeAll();
    }
    m_take.reset();
}

bool LiveListener::start(QString* error) {
    QString why;
    if (!NoteModel::available(&why)) {
        if (error) *error = why;
        m_error = why;
        set(State::Failed);
        return false;
    }
    drop();
    m_error.clear();
    m_saved.clear();
    m_checking = m_checked = false;
    static quint64 takes = 0;
    auto take = std::make_shared<Take>();
    take->id = ++takes;
    take->settings = Settings::load();
    take->record.created = QDateTime::currentDateTime();
    take->record.sourceName = QStringLiteral("Listening");
    take->following = take->settings.engine == Engine::Advanced && AdvancedEngine::available();
    take->pianoCheck = m_pianoCheck;
    m_take = take;
    m_state = State::Idle;
    set(State::Starting);
    emit textChanged();
    run(QStringLiteral("Listening: sound"), [this, take] { capture(*take); }, QThread::HighestPriority);
    run(QStringLiteral("Listening: notes"), [this, take] { recognize(*take); }, QThread::NormalPriority);
    if (take->following) run(QStringLiteral("Listening: check"), [this, take] { check(*take); }, QThread::LowestPriority);
    return true;
}

void LiveListener::pause() {
    if (!m_take || m_state != State::Listening) return;
    m_take->paused = true;
    set(State::Paused);
}

void LiveListener::resume() {
    if (!m_take || m_state != State::Paused) return;
    m_take->paused = false;
    set(State::Listening);
}

void LiveListener::stop() {
    if (!m_take || !listening()) return;
    m_take->ended = true;
    {
        QMutexLocker l(&m_take->lock);
        m_take->more.wakeAll();
    }
    set(State::Finishing);
}

void LiveListener::skipCheck() {
    if (!m_take || !m_checking) return;
    m_take->halt = true;
    QMutexLocker l(&m_take->lock);
    m_take->more.wakeAll();
}

void LiveListener::setPianoCheck(bool on) {
    if (m_pianoCheck == on) return;
    m_pianoCheck = on;
    if (m_take && m_state != State::Failed) {
        m_take->pianoCheck = on;
        run(QStringLiteral("Listening: piano check"), [this, take = m_take] {
            if (!compose(*take, true)) return;
            post(*take, [this] {
                if (m_state != State::Done) return;
                m_saved.clear();
                emit stateChanged();
            });
        }, QThread::NormalPriority);
    }
    emit stateChanged();
}

void LiveListener::clear() {
    drop();
    m_error.clear();
    m_saved.clear();
    m_checking = m_checked = false;
    set(State::Idle);
    emit textChanged();
}

LiveListener::Hearing LiveListener::hearing() const {
    if (!m_take) return Hearing::Quiet;
    QMutexLocker l(&m_take->lock);
    const Take& t = *m_take;
    const auto ago = [&t](qint64 at) { return at < 0 ? 1e9 : double(t.captured - at) / kWideRate; };
    if (ago(t.loudAt) > 1.2) return Hearing::Quiet;
    if (!t.shown.isEmpty() && double(t.captured) / kWideRate - t.capturedAt(t.shown.last().end) < 3.0) return Hearing::Piano;
    return ago(t.soundSince) > 5.0 ? Hearing::Other : Hearing::Sound;
}

double LiveListener::seconds() const {
    if (!m_take) return 0;
    QMutexLocker l(&m_take->lock);
    return m_state == State::Done ? m_take->result.duration : m_take->seconds();
}

int LiveListener::notes() const {
    if (!m_take) return 0;
    QMutexLocker l(&m_take->lock);
    return int(m_take->shown.size());
}

QString LiveListener::text() const {
    if (!m_take) return {};
    QMutexLocker l(&m_take->lock);
    return m_take->text;
}

QString LiveListener::remark() const {
    if (!m_take) return {};
    QMutexLocker l(&m_take->lock);
    return m_take->remark;
}

double LiveListener::checkedPart() const {
    if (!m_take) return 0;
    QMutexLocker l(&m_take->lock);
    const Take& t = *m_take;
    if (t.verified) return 1;
    const double all = std::max(0.1, t.lastWorth()), done = std::min(t.looked, all), next = std::max(done, std::min(t.passTo, all));
    return std::clamp((done + (next - done) * t.passDone()) / all, 0.0, 0.99);
}

QString LiveListener::checkLeft() const {
    if (!m_take) return {};
    QMutexLocker l(&m_take->lock);
    const Take& t = *m_take;
    if (t.verified || t.passCost <= 0 || !t.pass.isValid()) return {};
    const double later = std::ceil(std::max(0.0, t.lastWorth() - t.passTo) / kMostStep - 0.001);
    return leftText(t.passCost * (1 - t.passDone() + later));
}

LiveListener::Trace LiveListener::trace(double span) const {
    Trace out;
    if (!m_take) return out;
    QMutexLocker l(&m_take->lock);
    const Take& t = *m_take;
    out.now = double(t.captured) / kWideRate;
    out.levels = t.levels.mid(std::max<qsizetype>(0, t.levels.size() - qsizetype(std::min(span, 120.0) / kLevelStep) - 1));
    for (int i = int(t.shown.size()) - 1; i >= 0; --i) {
        Note n = t.shown[i];
        const double at = t.capturedAt(n.start);
        if (at < out.now - span - 8) break;
        const double length = n.length();
        n.start = at;
        n.end = at + length;
        if (n.end >= out.now - span) out.notes << n;
    }
    return out;
}

Transcription LiveListener::transcription() const {
    if (!m_take) return {};
    QMutexLocker l(&m_take->lock);
    return m_take->result;
}

LiveListener::Diagnostics LiveListener::diagnostics() const {
    if (!m_take) return {};
    QMutexLocker l(&m_take->lock);
    return m_take->facts;
}

QDateTime LiveListener::begun() const { return m_take ? m_take->record.created : QDateTime(); }

bool LiveListener::unsaved() const { return m_take && notes() > 0 && !SheetStore::instance().find(m_saved); }

Midi::Conversion LiveListener::sheet() const {
    return m_take && m_state == State::Done ? written(transcription(), m_take->record, m_take->settings) : Midi::Conversion{};
}

QString LiveListener::sameSheet() const {
    const Midi::Conversion c = sheet();
    if (c.text.isEmpty()) return {};
    const QString text = Notation::sanitize(c.text);
    for (const SheetEntry& e : SheetStore::instance().all())
        if (e.text == text && e.timing.value(QStringLiteral("events")) == c.timing.value(QStringLiteral("events"))) return e.id;
    return {};
}

Transcribe::SheetConversion LiveListener::save(const QString& name) {
    Transcribe::SheetConversion c;
    if (!m_take || m_state != State::Done || notes() == 0) {
        c.error = QStringLiteral("There are no notes to make a sheet of");
        return c;
    }
    auto& store = SheetStore::instance();
    if (const SheetEntry* had = store.find(sameSheet())) {
        c.ok = c.replaced = true;
        c.sheetId = had->id;
        c.name = had->name;
        c.notes = notes();
    } else {
        Record r = m_take->record;
        r.title = name;
        const Transcription t = transcription();
        c = toSheet(t, r, m_take->settings);
        const SheetEntry* made = c.ok ? store.find(c.sheetId) : nullptr;
        if (made && !Timing::sourceFor(made->timing, made->text, int(Notation::parse(made->text).events.size())).valid) {
            store.remove(c.sheetId);
            c = {};
            c.error = QStringLiteral("The sheet couldn't be saved with its timing. Is there room left on the disk? The notes are still here.");
        } else if (made) {
            SheetMeta meta{made->name, QStringLiteral("Heard on this PC on %1: %2 notes in %3.").arg(QLocale().toString(r.created, QStringLiteral("d MMMM yyyy, H:mm")),
                                                                                             QLocale().toString(t.notes.size()), clockText(t.duration)),
                           made->author, made->tags};
            store.setMeta(c.sheetId, meta);
        }
    }
    if (c.ok) {
        m_saved = c.sheetId;
        emit stateChanged();
    }
    return c;
}

void LiveListener::capture(Take& t) {
    const auto fail = [&](const QString& why) {
        t.cancel = t.halt = t.ended = true;
        {
            QMutexLocker l(&t.lock);
            t.closed = true;
            t.more.wakeAll();
        }
        post(t, [this, why] {
            m_error = why;
            set(State::Failed);
        });
    };
    std::unique_ptr<SoundSource> in = source ? source() : systemSound();
    QString why = QStringLiteral("shhh can only listen to the sound of a PC with Windows.");
    if (!in || !in->open(&why)) { fail(why); return; }
    t.opened = true;
    if (t.loaded) post(t, [this] { if (m_state == State::Starting) set(State::Listening); });
    std::vector<float> stereo;
    bool cut = false;
    double squares = 0;
    int counted = 0;
    while (!t.cancel) {
        const bool last = t.ended;
        stereo.clear();
        const bool open = in->read(&stereo, last ? 0 : 40, &why);
        if (!open) {
            t.ended = true;
            {
                QMutexLocker l(&t.lock);
                t.remark = why;
            }
            post(t, [this] { if (listening()) set(State::Finishing); });
        }
        const qint64 frames = qint64(stereo.size()) / 2;
        if (frames > 0) {
            QMutexLocker l(&t.lock);
            t.facts.received += frames;
            t.facts.device = in->trouble();
            if (t.paused) {
                t.facts.paused += frames;
                cut = true;
            } else {
                Chunk c;
                c.cut = std::exchange(cut, false);
                c.at = t.captured;
                for (qint64 i = 0; i < frames; ++i) {
                    const float left = stereo[size_t(2 * i)], right = stereo[size_t(2 * i + 1)], loud = std::max(std::abs(left), std::abs(right));
                    t.facts.loudest = std::max(t.facts.loudest, loud);
                    if (loud > kSilence) {
                        if (t.loudAt < 0 || c.at + i - t.loudAt > kWideRate * 3 / 2) t.soundSince = c.at + i;
                        t.loudAt = c.at + i;
                    }
                    squares += 0.5 * (double(left) * left + double(right) * right);
                    if (++counted == kLevelBlock) {
                        t.levels << levelOf(squares, counted);
                        squares = 0;
                        counted = 0;
                    }
                }
                if (t.levels.size() > 2 * kLevels) t.levels.remove(0, t.levels.size() - kLevels);
                c.stereo = stereo;
                t.captured += frames;
                t.waiting += frames;
                t.incoming.push_back(std::move(c));
                t.more.wakeAll();
            }
        }
        if (last || !open) break;
    }
    in->close();
    QMutexLocker l(&t.lock);
    t.closed = true;
    t.more.wakeAll();
}

void LiveListener::recognize(Take& t) {
    const auto fail = [&](const QString& why) {
        t.cancel = t.halt = t.ended = true;
        {
            QMutexLocker l(&t.lock);
            t.more.wakeAll();
        }
        post(t, [this, why] {
            m_error = why;
            set(State::Failed);
        });
    };
    NoteModel model;
    QString why;
    if (!model.load(&why)) { fail(why); return; }
    t.loaded = true;
    if (t.opened) post(t, [this] { if (m_state == State::Starting) set(State::Listening); });

    std::vector<float> window(NoteModel::kWindow), note(size_t(NoteModel::kFrames) * kKeys), onset(note.size());
    std::vector<float> before;
    bool started = false, resting = false;
    double quiet = 0;
    const size_t lead = 2 * size_t(kLeadIn * kWideRate);

    const auto keepSound = [&](const std::vector<float>& stereo, qint64 at) {
        const qint64 size = t.tape.size();
        if (t.places.isEmpty() || t.places.last().captured + (size - t.places.last().take) != at) t.places.append({size, at});
        t.tape.add(stereo.data(), qint64(stereo.size()) / 2);
        t.facts.kept += qint64(stereo.size()) / 2;
    };
    const auto place = [&](const Chunk& c) {
        QMutexLocker l(&t.lock);
        if (c.cut && started) {
            t.tape.fadeOut(kWideRate / 120);
            t.tape.addSilence(qint64(kPauseGap * kWideRate));
        }
        const bool loud = std::any_of(c.stereo.begin(), c.stereo.end(), [](float v) { return std::abs(v) > kSilence; });
        quiet = loud ? 0 : quiet + double(c.frames()) / kWideRate;
        if (!started || resting) {
            if (!loud) {
                before.insert(before.end(), c.stereo.begin(), c.stereo.end());
                if (before.size() > lead) {
                    t.facts.silent += qint64(before.size() - lead) / 2;
                    before.erase(before.begin(), before.end() - qptrdiff(lead));
                }
                return;
            }
            started = true;
            resting = false;
            if (!before.empty()) keepSound(before, c.at - qint64(before.size()) / 2);
            before.clear();
        }
        keepSound(c.stereo, c.at);
        if (loud) t.lastLoud = t.seconds();
        resting = quiet > kPatience;
    };

    const auto listen = [&](int first, int last) {
        const qint64 from = qint64(first) * kHop;
        halve(t.tape, from, NoteModel::kWindow, window.data());
        if (const float by = NoteModel::raise(t.tape.loudest(2 * from, 2 * NoteModel::kWindow)); by > 1) for (float& v : window) v *= by;
        if (!model.run(window.data(), 1, note.data(), onset.data(), &why)) return false;
        QMutexLocker l(&t.lock);
        const int done = std::max(0, t.frames);
        t.so.frames = last;
        t.so.note.resize(qsizetype(last) * kKeys);
        t.so.onset.resize(qsizetype(last) * kKeys);
        auto* n8 = reinterpret_cast<quint8*>(t.so.note.data());
        auto* o8 = reinterpret_cast<quint8*>(t.so.onset.data());
        for (int f = done; f < last; ++f)
            for (int k = 0; k < kKeys; ++k) {
                const size_t at = size_t(f - first) * kKeys + size_t(k);
                n8[qsizetype(f) * kKeys + k] = quint8(std::lround(std::clamp(note[at], 0.f, 1.f) * 255.f));
                o8[qsizetype(f) * kKeys + k] = quint8(std::lround(std::clamp(onset[at], 0.f, 1.f) * 255.f));
            }
        t.frames = std::min(last, first + NoteModel::kEdge + NoteModel::kUsable);
        return true;
    };

    const auto findRecent = [&](bool all) {
        Activations part;
        int from = 0, sure = 0;
        {
            QMutexLocker l(&t.lock);
            from = std::max(0, t.frames - kRegion);
            sure = all ? t.so.frames : t.frames - kNewest;
            part.frames = t.so.frames - from;
            part.note = t.so.note.mid(qsizetype(from) * kKeys);
            part.onset = t.so.onset.mid(qsizetype(from) * kKeys);
        }
        const double base = frameTime(from), after = from ? frameTime(from + kSettled) : -1, until = frameTime(sure);
        const QVector<Note> found = findNotes(part, t.settings).notes;
        QVector<Judged> old;
        {
            QMutexLocker l(&t.lock);
            old = t.quick;
        }
        QVector<Judged> now;
        for (const Judged& j : std::as_const(old)) if (j.note.start < after) now << j;
        const int kept = int(now.size());
        for (Note n : found) {
            const double falls = base + fallsAt(part, n);
            n.start += base;
            n.end += base;
            if (n.start < after || n.start >= until) continue;
            const Judged* known = nullptr;
            for (int i = int(old.size()) - 1; i >= 0 && old[i].note.start > n.start - 1; --i)
                if (old[i].note.midi == n.midi && std::abs(old[i].note.start - n.start) < kSame) known = &old[i];
            if (known && Take::watched(*known, n)) {
                Judged j = *known;
                j.note = n;
                now << j;
            } else now << t.judge(n);
            now.last().falls = falls;
        }
        order(now);
        QMutexLocker l(&t.lock);
        QVector<Judged> recent = now.mid(std::max(0, kept - 200));
        weighQuick(recent, t.so);
        for (int i = 0; i < recent.size(); ++i) if (recent[i].note.start >= after) now[int(now.size() - recent.size()) + i].sure = recent[i].sure;
        t.quick = now;
        return until;
    };

    QElapsedTimer cost;
    while (true) {
        std::deque<Chunk> fresh;
        bool ended = false;
        {
            QMutexLocker l(&t.lock);
            while (!t.cancel && !t.closed && t.waiting < kStep) t.more.wait(&t.lock, 200);
            if (t.cancel) return;
            ended = t.closed;
            fresh.swap(t.incoming);
            t.facts.backlogWorst = std::max(t.facts.backlogWorst, double(t.waiting) / kWideRate);
            t.waiting = 0;
        }
        cost.start();
        for (const Chunk& c : fresh) place(c);
        if (ended && !before.empty()) {
            QMutexLocker l(&t.lock);
            t.facts.silent += qint64(before.size()) / 2;
            before.clear();
        }
        const qint64 have = t.tape.size() / 2;
        bool heard = false;
        while (!t.cancel) {
            const int whole = int((have + kHop - 1) / kHop), ready = int(std::floor(double(have - NoteModel::kWindow) / kHop));
            int first = std::min(t.frames - NoteModel::kEdge, ready);
            if (ended) {
                if (t.frames >= whole) break;
                first = t.frames - NoteModel::kEdge;
            } else if (have < kHop || first + NoteModel::kEdge + NoteModel::kUsable < t.frames + kProgress) break;
            if (!listen(first, ended ? std::min(whole, first + NoteModel::kFrames) : first + NoteModel::kFrames)) break;
            heard = true;
            QMutexLocker l(&t.lock);
            ++t.facts.quickPasses;
            t.facts.heardQuickly = std::min<qint64>(t.tape.size(), qint64(t.frames) * kHop * 2);
        }
        if (t.cancel) return;
        if (!why.isEmpty()) { fail(why); return; }
        if (heard || ended) {
            const double until = findRecent(ended);
            compose(t);
            QMutexLocker l(&t.lock);
            const double ms = cost.nsecsElapsed() / 1e6, behind = double(t.captured) / kWideRate - t.capturedAt(until);
            t.facts.quickMs += ms;
            t.facts.quickWorstMs = std::max(t.facts.quickWorstMs, ms);
            if (!ended) {
                t.facts.behind += (behind - t.facts.behind) / t.facts.quickPasses;
                t.facts.behindWorst = std::max(t.facts.behindWorst, behind);
            }
        }
        if (ended) break;
        {
            QMutexLocker l(&t.lock);
            const double needed = t.following ? (alongside() > 0 ? t.looked - AdvancedEngine::kWindow : 0.0) : t.seconds();
            t.tape.forget(qint64((std::min(needed, t.seconds() - kKept)) * kWideRate));
        }
        if (have > qint64(kLongest * kSampleRate) && !t.ended) {
            t.ended = true;
            {
                QMutexLocker l(&t.lock);
                t.remark = QStringLiteral("Stopped after %1 minutes, the longest shhh listens in one go.").arg(int(kLongest / 60));
            }
            post(t, [this] { if (listening()) set(State::Finishing); });
        }
    }
    bool more = false;
    {
        QMutexLocker l(&t.lock);
        t.settled = true;
        more = t.following;
        t.more.wakeAll();
    }
    if (!more) { finish(t, false); return; }
    post(t, [this] {
        m_checking = m_state == State::Finishing;
        emit textChanged();
        emit checkChanged();
    });
}

void LiveListener::check(Take& t) {
    QString why;
    const bool ok = follow(t, &why);
    if (t.cancel) return;
    bool settled = false;
    {
        QMutexLocker l(&t.lock);
        t.following = false;
        settled = t.settled;
        if (!ok && !why.isEmpty())
            t.remark = QStringLiteral("The Shhh Audio Engine couldn't go over the notes, so they stay as they were heard while it played. %1").arg(why);
    }
    if (settled) finish(t, ok);
}

bool LiveListener::follow(Take& t, QString* why) {
    static std::atomic<double> usual{0};
    const FullSpeed fast;
    const double share = alongside();
    {
        QMutexLocker l(&t.lock);
        while (!t.halt && !t.settled && !(share > 0 && t.seconds() >= kFirstLook)) t.more.wait(&t.lock, 500);
        if (t.halt) return false;
        if (t.settled && t.tape.size() == 0) return true;
    }
    AdvancedEngine engine(&t.halt);
    if (!engine.load(why)) return false;
    std::vector<float> sound(size_t(2 * AdvancedEngine::kWindow * kWideRate));
    const qint64 width = qint64(sound.size()) / 2;
    double until = 0, cost = 0, step = kFirstLook;
    QElapsedTimer begun;
    while (true) {
        double from = 0, total = 0, last = 0;
        bool settled = false;
        {
            QMutexLocker l(&t.lock);
            const auto due = [&] {
                if (t.settled) return true;
                const bool rested = !begun.isValid() || begun.elapsed() / 1000.0 >= std::min(cost / std::max(0.01, share), std::max(kMostStep, cost / kMostBusy));
                const bool lull = t.seconds() - t.lastLoud > kLull && t.lastWorth() > until;
                return share > 0 && ((rested && t.seconds() - until >= step) || lull);
            };
            while (!t.halt && !due()) t.more.wait(&t.lock, 200);
            if (t.halt) return false;
            settled = t.settled;
            total = t.seconds();
            last = t.lastWorth();
            if (settled && until >= last - 0.01) {
                t.carefulTo = std::numeric_limits<double>::infinity();
                t.verified = true;
                return true;
            }
            const double to = std::min(until + kMostStep, settled ? last : total);
            const qint64 first = std::llround(to * kWideRate) - width;
            from = double(first) / kWideRate;
            t.tape.read(first, width, sound.data());
            t.passTo = to;
            t.passCost = cost > 0 ? cost : usual.load();
            t.pass.start();
        }
        if (settled) QThread::currentThread()->setPriority(QThread::NormalPriority);
        begun.start();
        if (!engine.listen(sound, 2, from, why)) return false;
        usual = cost = begun.nsecsElapsed() / 1e9;
        until = engine.until();
        step = std::clamp(cost / std::max(0.01, share), kLeastStep, kMostStep);
        const bool over = settled && until >= last - 0.01;

        QVector<Note> heard;
        QVector<Pedal> pedals;
        engine.take(&heard, &pedals);
        QVector<Judged> known, careful;
        {
            QMutexLocker l(&t.lock);
            known = t.careful;
        }
        careful.reserve(heard.size());
        for (Note n : std::as_const(heard)) {
            if (t.halt) return false;
            if (n.midi < t.settings.lowest || n.midi > t.settings.highest || n.length() < t.settings.shortestSureMs / 1000.0 || n.start >= total) continue;
            n.end = std::min(n.end, total);
            const Judged* same = nullptr;
            for (auto it = std::lower_bound(known.cbegin(), known.cend(), n.start - kAgain, [](const Judged& j, double at) { return j.note.start < at; });
                 it != known.cend() && it->note.start <= n.start + kAgain; ++it)
                if (it->note.midi == n.midi && Take::watched(*it, n)) same = &*it;
            Judged j = same ? *same : t.judge(n);
            j.note = n;
            j.careful = true;
            careful << j;
        }
        order(careful);
        {
            QMutexLocker l(&t.lock);
            const auto recent = std::lower_bound(careful.cbegin(), careful.cend(), from - 1, [](const Judged& j, double at) { return j.note.start < at; }) - careful.cbegin();
            QVector<Judged> weighed = careful.mid(recent);
            weighCareful(weighed, t.so);
            careful.resize(recent);
            careful << weighed;
            t.careful = careful;
            t.pedals = pedals;
            t.looked = until;
            t.carefulTo = over ? std::numeric_limits<double>::infinity() : until - kUnsureEdge;
            t.pass.invalidate();
            t.verified = over;
            ++t.facts.carefulPasses;
            t.facts.carefulMs += cost * 1000;
            t.facts.carefulWorstMs = std::max(t.facts.carefulWorstMs, cost * 1000);
            t.facts.heardCarefully = qint64(std::min(until, total) * kWideRate);
        }
        if (over) return true;
        compose(t);
        if (settled) post(t, [this] { emit checkChanged(); });
    }
}

void LiveListener::finish(Take& t, bool checked) {
    {
        QMutexLocker l(&t.lock);
        t.finished = true;
    }
    compose(t);
    Diagnostics facts;
    {
        QMutexLocker l(&t.lock);
        t.facts.lost = t.facts.received - t.facts.kept - t.facts.silent - t.facts.paused;
        t.facts.verified = checked;
        t.facts.pianoCheck = t.pianoCheck;
        t.facts.device.filled = std::round(t.facts.device.filled * 1000) / 1000;
        facts = t.facts;
    }
    if (facts.received > 0) {
        QJsonArray takes;
        if (QFile f(diagnosticsFile()); f.open(QIODevice::ReadOnly)) takes = QJsonDocument::fromJson(f.readAll()).array();
        QJsonObject o = facts.toJson();
        o.insert(QStringLiteral("started"), t.record.created.toString(Qt::ISODate));
        takes.prepend(o);
        while (takes.size() > kTakesNoted) takes.removeLast();
        if (QSaveFile f(diagnosticsFile()); f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(takes).toJson());
            f.commit();
        }
    }
    post(t, [this, checked] {
        m_checking = false;
        m_checked = checked;
        set(State::Done);
        emit textChanged();
        emit checkChanged();
    });
}

bool LiveListener::compose(Take& t, bool now) {
    QMutexLocker one(&t.composing);
    QVector<Judged> list;
    QVector<Pedal> pedals;
    const bool pianoCheck = t.pianoCheck;
    bool verified = false, final = false;
    double seconds = 0;
    {
        QMutexLocker l(&t.lock);
        verified = t.verified;
        final = t.finished;
        seconds = t.seconds();
        pedals = t.pedals;
        const auto others = pianoCheck ? QVector<QPair<double, double>>() : otherInstruments(t.quick, t.careful, t.carefulTo);
        const auto elsewhere = [&others](double at) {
            const auto it = std::upper_bound(others.cbegin(), others.cend(), at, [](double x, const QPair<double, double>& o) { return x < o.first; });
            return it != others.cbegin() && at <= std::prev(it)->second;
        };
        const bool goesOn = !others.isEmpty() && others.last().second > t.carefulTo - 3;
        for (const Judged& j : std::as_const(t.careful)) if (j.note.start < t.carefulTo && !elsewhere(j.note.start)) list << j;
        const auto checked = list.size();
        for (const Judged& j : overheard(t.quick, t.careful, t.carefulTo, pianoCheck)) if (!elsewhere(j.note.start)) list << j;
        for (Judged j : std::as_const(t.quick)) {
            const bool later = j.note.start >= t.carefulTo - kOverlap;
            j.taken = later ? goesOn : elsewhere(j.note.start);
            if (later ? verified : !j.taken) continue;
            if (!j.taken) j.note.end = std::min(j.note.end, j.falls);
            bool twice = false;
            for (qsizetype i = checked - 1; i >= 0 && list[i].note.start > j.note.start - 1; --i)
                twice |= list[i].note.midi == j.note.midi && std::abs(list[i].note.start - j.note.start) < kOverlap;
            if (!twice) list << j;
        }
    }
    order(list);
    Tally tally;
    Transcription out;
    out.notes = chosen(list, t.settings, pianoCheck, &tally);
    out.nextId = int(out.notes.size()) + 1;
    out.source = verified ? QStringLiteral("advanced") : QString();
    double end = 0;
    for (const Note& n : std::as_const(out.notes)) end = std::max(end, n.end);
    out.duration = final ? std::min(seconds, end + 0.5) : seconds;
    bool same = false;
    {
        QMutexLocker l(&t.lock);
        same = out.notes.size() == t.shown.size();
        for (int i = 0; same && i < out.notes.size(); ++i)
            same = out.notes[i].midi == t.shown[i].midi && std::abs(out.notes[i].start - t.shown[i].start) < 0.01 && std::abs(out.notes[i].end - t.shown[i].end) < 0.01;
        t.shown = out.notes;
        Diagnostics& f = t.facts;
        f.unsure = tally.unsure;
        f.foreign = tally.foreign;
        f.joined = tally.joined;
        f.starts = int(out.notes.size());
        f.ends = f.together = f.mostAtOnce = 0;
        f.sure = 0;
        QVector<double> sounding;
        for (int i = 0; i < out.notes.size(); ++i) {
            const Note& n = out.notes[i];
            f.ends += n.end < seconds;
            f.sure += (n.attack - f.sure) / (i + 1);
            f.together += (i > 0 && n.start - out.notes[i - 1].start < kTogether) || (i + 1 < out.notes.size() && out.notes[i + 1].start - n.start < kTogether);
            sounding.removeIf([&n](double e) { return e <= n.start; });
            sounding << n.end;
            f.mostAtOnce = std::max(f.mostAtOnce, int(sounding.size()));
        }
        if (same && !t.stale && !final) return false;
        t.stale = !final && !now && t.written.isValid() && t.written.elapsed() < t.rest;
        if (t.stale) return false;
    }
    if (final && !out.notes.isEmpty()) {
        out.beats = findBeats(verified ? synthesize(out.notes, out.duration) : t.so, out.notes, t.settings, out.duration);
        out.pedals = verified ? pedals : QVector<Pedal>();
        assess(&out, t.settings);
    }
    QElapsedTimer cost;
    cost.start();
    const QString text = out.notes.isEmpty() ? QString() : written(out, t.record, t.settings).text;
    {
        QMutexLocker l(&t.lock);
        t.text = text;
        t.result = out;
        t.rest = std::max<qint64>(300, cost.elapsed() * 8);
        t.written.start();
    }
    post(t, [this] { emit textChanged(); });
    return !same;
}

QString LiveListener::diagnosticsFile() { return QDir(Paths::dataDir()).filePath(QStringLiteral("listening.json")); }

QJsonObject LiveListener::Diagnostics::toJson() const {
    const auto seconds = [](qint64 frames) { return std::round(double(frames) / kWideRate * 1000) / 1000; };
    const auto rounded = [](double v) { return std::round(v * 1000) / 1000; };
    return QJsonObject{
        {"framesReceived", received}, {"framesRecognized", kept}, {"framesLost", lost},
        {"secondsSilent", seconds(silent)}, {"secondsPaused", seconds(paused)},
        {"secondsHeardQuickly", seconds(heardQuickly)}, {"secondsHeardExactly", seconds(heardCarefully)},
        {"deviceGaps", device.gaps}, {"deviceBreaks", device.breaks}, {"deviceReopened", device.reopened}, {"secondsFilled", device.filled}, {"deviceLag", rounded(device.lag)},
        {"loudest", rounded(loudest)},
        {"quickPasses", quickPasses}, {"quickMs", rounded(quickPasses ? quickMs / quickPasses : 0)}, {"quickWorstMs", rounded(quickWorstMs)},
        {"exactPasses", carefulPasses}, {"exactMs", rounded(carefulPasses ? carefulMs / carefulPasses : 0)}, {"exactWorstMs", rounded(carefulWorstMs)},
        {"secondsBehind", rounded(behind)}, {"secondsBehindWorst", rounded(behindWorst)}, {"secondsWaitingWorst", rounded(backlogWorst)},
        {"noteStarts", starts}, {"noteEnds", ends}, {"notesTogether", together}, {"mostAtOnce", mostAtOnce},
        {"leftOutUnsure", unsure}, {"leftOutForeign", foreign}, {"strikesJoined", joined}, {"confidence", rounded(sure)}, {"checked", verified}, {"pianoCheck", pianoCheck}};
}

}
