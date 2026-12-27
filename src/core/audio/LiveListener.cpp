#include "LiveListener.h"
#include "AdvancedEngine.h"
#include "Analysis.h"
#include "AudioMidi.h"
#include "Listen.h"
#include "NoteModel.h"
#include "PianoCheck.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <utility>
#include <vector>

namespace Audio {

namespace {
constexpr int kWideRate = SoundSource::kRate;
constexpr int kStep = kWideRate * 2 / 5;
constexpr float kSilence = 0.0016f;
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
constexpr int kLevelBlock = 1024;
constexpr int kLevels = int(60 / LiveListener::kLevelStep);

struct Judged {
    Note note;
    double score = 0;
    double heard = 0;
    bool weak = false;
};

struct Chunk {
    std::vector<float> mono;
    qint64 at = 0;
    bool cut = false;
};

struct Place { qint64 take = 0, captured = 0; };

const std::vector<float>& halfBand() {
    static const std::vector<float> taps = [] {
        constexpr int reach = 24;
        std::vector<float> h(2 * reach + 1);
        double sum = 0;
        for (int i = -reach; i <= reach; ++i) {
            const double x = i / 2.0, sinc = i ? std::sin(M_PI * x) / (M_PI * x) : 1.0;
            const double u = double(i) / (reach + 1), w = 0.42 + 0.5 * std::cos(M_PI * u) + 0.08 * std::cos(2 * M_PI * u);
            sum += h[size_t(i + reach)] = float(sinc * w);
        }
        for (float& v : h) v = float(v / sum);
        return h;
    }();
    return taps;
}

float levelOf(double squares, int count) {
    const double db = 10 * std::log10(squares / std::max(1, count) + 1e-9);
    return float(std::clamp((db + 54) / 48, 0.0, 1.0));
}

void order(QVector<Judged>& list) {
    std::stable_sort(list.begin(), list.end(), [](const Judged& a, const Judged& b) {
        return a.note.start != b.note.start ? a.note.start < b.note.start : a.note.midi < b.note.midi;
    });
}

QVector<Note> pianoOnly(const QVector<Judged>& list, bool final) {
    QVector<PianoCheck::Vote> votes;
    votes.reserve(list.size());
    for (const Judged& j : list) votes.append({j.note.start, j.note.midi, j.score, j.heard});
    const QVector<bool> keep = PianoCheck::keep(votes, final ? PianoCheck::kOpen : PianoCheck::kOpenLive);
    QVector<Note> out;
    for (int i = 0; i < list.size(); ++i) if (keep[i] && !list[i].weak) out << list[i].note;
    for (int i = 0; i < out.size(); ++i) out[i].id = i + 1;
    return out;
}
}

struct LiveListener::Take {
    Settings settings;
    Record record;
    std::atomic_bool cancel{false}, halt{false}, ended{false}, paused{false};
    std::atomic_bool opened{false}, loaded{false}, over{false};
    quint64 id = 0;

    mutable QMutex lock;
    QWaitCondition more;
    std::deque<Chunk> incoming;
    qint64 waiting = 0;
    qint64 captured = 0;
    qint64 loudAt = -1, soundSince = -1;
    QVector<float> levels;
    qint64 levelCount = 0;

    std::vector<qint16> sound;
    QVector<Place> places;
    Activations so;
    int frames = 0;
    bool settled = false;
    QVector<Judged> quick, careful;
    double carefulTo = 0;
    bool verified = false;
    QVector<Pedal> pedals;

    Transcription result;
    QVector<Note> shown;
    QString text;
    QString remark;
    double part = 0;
    QElapsedTimer checkClock;

    QMutex composing;
    QElapsedTimer written;
    qint64 rest = 0;
    bool stale = false;

    void lower(qint64 from, int count, float* out) const {
        const std::vector<float>& h = halfBand();
        const int reach = int(h.size() / 2);
        std::vector<qint16> raw(size_t(count) * 2 + size_t(reach) * 2 + 1, 0);
        const qint64 first = from * 2 - reach;
        {
            QMutexLocker l(&lock);
            const qint64 a = std::max<qint64>(0, first), b = std::min<qint64>(qint64(sound.size()), first + qint64(raw.size()));
            if (b > a) std::copy(sound.begin() + a, sound.begin() + b, raw.begin() + (a - first));
        }
        std::vector<float> x(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) x[i] = raw[i] / 32767.f;
        for (int i = 0; i < count; ++i) {
            const float* v = x.data() + i * 2 + reach;
            float sum = h[size_t(reach)] * v[0];
            for (int k = 1; k <= reach; k += 2) sum += h[size_t(reach + k)] * (v[k] + v[-k]);
            out[i] = sum;
        }
    }

    Judged judge(const Note& note, double attack) const {
        const double from = std::max(0.0, note.start - 0.25);
        const qint64 first = qint64(from * kSampleRate);
        std::vector<float> x(size_t((std::min(note.end, note.start + PianoCheck::kLook) + 0.1 - from) * kSampleRate) + 1);
        lower(first, int(x.size()), x.data());
        qint64 have = 0;
        {
            QMutexLocker l(&lock);
            have = qint64(sound.size()) / 2 - first;
        }
        Note asked = note;
        asked.attack = attack;
        const double origin = double(first) / kSampleRate;
        std::vector<float> led;
        const float* data = x.data();
        qint64 count = std::clamp<qint64>(have, 0, qint64(x.size()));
        double at = origin;
        if (note.start - origin < 0.24) {
            const size_t lead = size_t(0.25 * kSampleRate);
            led.assign(lead, 0.f);
            led.insert(led.end(), x.begin(), x.begin() + count);
            data = led.data();
            count += qint64(lead);
            at -= double(lead) / kSampleRate;
        }
        const NoteTraits traits = PianoCheck::measure(data, count, at, asked);
        return {note, PianoCheck::score(traits), traits.heard};
    }

    double seconds() const { return double(sound.size()) / kWideRate; }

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

double LiveListener::alongside() { return pace.value_or(QThread::idealThreadCount() >= 8 ? 0.6 : 0.0); }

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
    m_take = take;
    m_state = State::Idle;
    set(State::Starting);
    emit textChanged();
    run(QStringLiteral("Listening: sound"), [this, take] { capture(*take); }, QThread::HighestPriority);
    run(QStringLiteral("Listening: notes"), [this, take] { recognize(*take); }, QThread::NormalPriority);
    if (take->settings.engine == Engine::Advanced && AdvancedEngine::available())
        run(QStringLiteral("Listening: check"), [this, take] { check(*take); }, QThread::LowestPriority);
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
    {
        QMutexLocker l(&m_take->lock);
        m_take->more.wakeAll();
    }
    m_checking = false;
    emit checkChanged();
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
    return m_take->settled ? m_take->result.duration : m_take->seconds();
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
    return m_take->part;
}

QString LiveListener::checkLeft() const {
    if (!m_take) return {};
    QMutexLocker l(&m_take->lock);
    return m_take->checkClock.isValid() ? timeLeft(m_take->checkClock.elapsed() / 1000.0, m_take->part) : QString();
}

LiveListener::Trace LiveListener::trace(double span) const {
    Trace out;
    if (!m_take) return out;
    QMutexLocker l(&m_take->lock);
    const Take& t = *m_take;
    out.now = double(t.captured) / kWideRate;
    out.levels = t.levels.mid(std::max<qsizetype>(0, t.levels.size() - qsizetype(span / kLevelStep) - 1));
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

bool LiveListener::unsaved() const { return m_take && m_saved.isEmpty() && notes() > 0; }

Transcribe::SheetConversion LiveListener::save(const QString& name) {
    if (!m_take || m_state != State::Done) {
        Transcribe::SheetConversion c;
        c.error = QStringLiteral("There are no notes to make a sheet of");
        return c;
    }
    skipCheck();
    Record r = m_take->record;
    r.title = name;
    const Transcribe::SheetConversion c = toSheet(transcription(), r, m_take->settings);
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
    while (!t.cancel && !t.ended) {
        stereo.clear();
        if (!in->read(&stereo, 40, &why)) {
            t.ended = true;
            QMutexLocker l(&t.lock);
            t.remark = why;
            t.more.wakeAll();
            l.unlock();
            post(t, [this] { if (listening()) set(State::Finishing); });
            break;
        }
        if (stereo.empty()) continue;
        if (t.paused) { cut = true; continue; }
        Chunk c;
        c.mono.resize(stereo.size() / 2);
        c.cut = cut;
        cut = false;
        for (size_t i = 0; i < c.mono.size(); ++i) c.mono[i] = 0.5f * (stereo[2 * i] + stereo[2 * i + 1]);
        QMutexLocker l(&t.lock);
        c.at = t.captured;
        for (size_t i = 0; i < c.mono.size(); ++i) {
            const float v = c.mono[i];
            if (std::abs(v) > kSilence) {
                if (t.loudAt < 0 || c.at + qint64(i) - t.loudAt > kWideRate * 3 / 2) t.soundSince = c.at + qint64(i);
                t.loudAt = c.at + qint64(i);
            }
            squares += double(v) * v;
            if (++counted == kLevelBlock) {
                t.levels << levelOf(squares, counted);
                squares = 0;
                counted = 0;
            }
        }
        if (t.levels.size() > 2 * kLevels) t.levels.remove(0, t.levels.size() - kLevels);
        t.captured += qint64(c.mono.size());
        t.waiting += qint64(c.mono.size());
        t.incoming.push_back(std::move(c));
        t.more.wakeAll();
    }
    in->close();
}

void LiveListener::recognize(Take& t) {
    NoteModel model;
    QString why;
    if (!model.load(&why)) {
        t.cancel = t.halt = t.ended = true;
        post(t, [this, why] {
            m_error = why;
            set(State::Failed);
        });
        return;
    }
    t.loaded = true;
    if (t.opened) post(t, [this] { if (m_state == State::Starting) set(State::Listening); });

    std::vector<float> window(NoteModel::kWindow), note(size_t(NoteModel::kFrames) * kKeys), onset(note.size());
    std::deque<float> before;
    bool started = false, resting = false;
    double quiet = 0;
    const size_t lead = size_t(kLeadIn * kWideRate);

    const auto keepSound = [&](const std::vector<float>& mono, qint64 at) {
        const qint64 size = qint64(t.sound.size());
        if (t.places.isEmpty() || t.places.last().captured + (size - t.places.last().take) != at) t.places.append({size, at});
        for (const float v : mono) t.sound.push_back(qint16(std::lround(std::clamp(v, -1.f, 1.f) * 32767.f)));
    };
    const auto place = [&](const Chunk& c) {
        QMutexLocker l(&t.lock);
        if (c.cut && started) {
            const int fade = std::min<int>(kWideRate / 120, int(t.sound.size()));
            for (int i = 0; i < fade; ++i) {
                qint16& v = t.sound[t.sound.size() - 1 - size_t(i)];
                v = qint16(v * i / fade);
            }
            t.sound.insert(t.sound.end(), size_t(kPauseGap * kWideRate), qint16(0));
        }
        bool loud = false;
        for (const float v : c.mono) loud |= std::abs(v) > kSilence;
        quiet = loud ? 0 : quiet + double(c.mono.size()) / kWideRate;
        if (!started || resting) {
            if (!loud) {
                before.insert(before.end(), c.mono.begin(), c.mono.end());
                while (before.size() > lead) before.pop_front();
                return;
            }
            started = true;
            resting = false;
            if (!before.empty()) keepSound(std::vector<float>(before.begin(), before.end()), c.at - qint64(before.size()));
            before.clear();
        }
        keepSound(c.mono, c.at);
        resting = quiet > kPatience;
    };

    const auto listen = [&](int first, int last) {
        t.lower(qint64(first) * kHop, NoteModel::kWindow, window.data());
        if (!model.run(window.data(), 1, note.data(), onset.data(), &why)) return false;
        QMutexLocker l(&t.lock);
        const int from = std::max(0, t.frames);
        t.so.frames = last;
        t.so.note.resize(qsizetype(last) * kKeys);
        t.so.onset.resize(qsizetype(last) * kKeys);
        auto* n8 = reinterpret_cast<quint8*>(t.so.note.data());
        auto* o8 = reinterpret_cast<quint8*>(t.so.onset.data());
        for (int f = from; f < last; ++f)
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
        Transcription found;
        found.notes = findNotes(part, t.settings).notes;
        assess(&found, t.settings);
        QVector<Judged> old;
        {
            QMutexLocker l(&t.lock);
            old = t.quick;
        }
        QVector<Judged> now;
        for (const Judged& j : std::as_const(old)) if (j.note.start < after) now << j;
        for (Note n : std::as_const(found.notes)) {
            n.start += base;
            n.end += base;
            if (n.start < after || n.start >= until) continue;
            const Judged* known = nullptr;
            for (int i = int(old.size()) - 1; i >= 0 && old[i].note.start > n.start - 1; --i)
                if (old[i].note.midi == n.midi && std::abs(old[i].note.start - n.start) < kSame) known = &old[i];
            if (known && known->heard >= std::min(PianoCheck::kLook, n.length()) - 0.06) now.append({n, known->score, known->heard});
            else now << t.judge(n, n.attack);
            now.last().weak = n.confidence == Confidence::Low;
        }
        order(now);
        QMutexLocker l(&t.lock);
        t.quick = now;
    };

    while (true) {
        std::deque<Chunk> fresh;
        bool ended = false;
        {
            QMutexLocker l(&t.lock);
            while (!t.cancel && !t.ended && t.waiting < kStep) t.more.wait(&t.lock, 200);
            if (t.cancel) return;
            ended = t.ended;
            fresh.swap(t.incoming);
            t.waiting = 0;
        }
        for (const Chunk& c : fresh) place(c);
        qint64 have = 0;
        {
            QMutexLocker l(&t.lock);
            have = qint64(t.sound.size()) / 2;
        }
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
        }
        if (t.cancel) return;
        if (!why.isEmpty()) {
            post(t, [this, why] {
                m_error = why;
                set(State::Failed);
            });
            t.cancel = t.halt = t.ended = true;
            return;
        }
        if (heard || ended) {
            findRecent(ended);
            compose(t, ended);
        }
        if (ended) break;
        if (have > qint64(kLongest * kSampleRate)) {
            t.ended = true;
            QMutexLocker l(&t.lock);
            t.remark = QStringLiteral("Stopped after %1 minutes, the longest shhh listens in one go.").arg(int(kLongest / 60));
        }
    }
    const bool more = !t.halt && t.settings.engine == Engine::Advanced && AdvancedEngine::available();
    {
        QMutexLocker l(&t.lock);
        t.settled = true;
        t.more.wakeAll();
    }
    post(t, [this, more] {
        m_checking = more && notes() > 0 && !m_take->over;
        set(State::Done);
        emit textChanged();
        emit checkChanged();
    });
}

void LiveListener::check(Take& t) {
    const auto enough = [&t] {
        if (t.settled) return true;
        return alongside() > 0 && t.sound.size() > size_t(16 * kWideRate);
    };
    {
        QMutexLocker l(&t.lock);
        while (!t.halt && !enough()) t.more.wait(&t.lock, 500);
        if (t.halt) return;
        if (t.settled && t.shown.isEmpty()) return;
        t.checkClock.start();
    }
    const auto give = [&] {
        t.over = true;
        post(t, [this] {
            m_checking = false;
            emit checkChanged();
        });
    };
    const auto weigh = [&t](const Note& n, const std::function<double()>& attack) {
        for (auto it = std::lower_bound(t.careful.cbegin(), t.careful.cend(), n.start - kAgain, [](const Judged& j, double at) { return j.note.start < at; });
             it != t.careful.cend() && it->note.start <= n.start + kAgain; ++it)
            if (it->note.midi == n.midi && it->heard >= std::min(PianoCheck::kLook, n.length()) - 0.06) return Judged{n, it->score, it->heard};
        const double struck = attack();
        return t.judge(n, struck > 0 ? struck : 0.6);
    };
    AdvancedEngine engine(&t.halt);
    QString why;
    if (!engine.load(&why)) { give(); return; }
    std::vector<float> mono;
    qint64 fed = 0;
    bool slow = false;
    while (!t.halt) {
        bool settled = false;
        {
            QMutexLocker l(&t.lock);
            while (!t.halt && !t.settled && (slow || qint64(t.sound.size()) - fed < kWideRate)) t.more.wait(&t.lock, 500);
            if (t.halt) return;
            settled = t.settled;
            const qint64 until = std::min<qint64>(qint64(t.sound.size()), fed + 2 * kWideRate);
            mono.resize(size_t(until - fed));
            for (qint64 i = fed; i < until; ++i) mono[size_t(i - fed)] = t.sound[size_t(i)] / 32767.f;
        }
        if (mono.empty()) {
            if (settled) break;
            continue;
        }
        const double before = engine.heard();
        QElapsedTimer cost;
        cost.start();
        if (!engine.add(mono.data(), qint64(mono.size()), 1, &why)) { if (!t.halt) give(); return; }
        fed += qint64(mono.size());
        const double heard = engine.heard();
        if (heard > before) {
            if (!settled) {
                QVector<Judged> careful;
                for (const Note& n : engine.soFar()) {
                    if (t.halt) return;
                    careful << weigh(n, [&] {
                        QMutexLocker l(&t.lock);
                        return startHeard(t.so, n.midi, n.start);
                    });
                }
                order(careful);
                {
                    QMutexLocker l(&t.lock);
                    t.careful = careful;
                    t.carefulTo = heard;
                }
                compose(t, false);
                slow = cost.elapsed() / 1000.0 > alongside() * (heard - before);
            }
        }
        {
            QMutexLocker l(&t.lock);
            t.part = std::clamp(heard / std::max(0.1, t.seconds()), 0.0, 0.98);
        }
        if (settled) post(t, [this] { emit checkChanged(); });
    }
    if (t.halt) return;
    Heard heard;
    if (!engine.finish(&heard.notes, &heard.pedals, &why)) { if (!t.halt) give(); return; }
    QVector<Judged> careful;
    const Found chosen = choose(heard, t.so, t.settings);
    for (const Note& n : chosen.notes) {
        if (t.halt) return;
        careful << weigh(n, [&n] { return n.second; });
    }
    order(careful);
    if (t.halt) return;
    {
        QMutexLocker l(&t.lock);
        t.careful = careful;
        t.pedals = heard.pedals;
        t.verified = true;
        t.part = 1;
    }
    compose(t, true);
    t.over = true;
    post(t, [this] {
        m_checking = false;
        m_checked = true;
        emit checkChanged();
    });
}

void LiveListener::compose(Take& t, bool final) {
    QMutexLocker one(&t.composing);
    QVector<Judged> list;
    bool verified = false;
    double seconds = 0;
    {
        QMutexLocker l(&t.lock);
        verified = t.verified;
        seconds = t.seconds();
        if (verified) list = t.careful;
        else {
            for (const Judged& j : std::as_const(t.careful)) if (j.note.start < t.carefulTo) list << j;
            const auto checked = list.size();
            for (const Judged& j : std::as_const(t.quick)) {
                if (j.note.start < t.carefulTo - kOverlap) continue;
                bool twice = false;
                for (qsizetype i = checked - 1; i >= 0 && list[i].note.start > j.note.start - 1; --i)
                    twice |= list[i].note.midi == j.note.midi && std::abs(list[i].note.start - j.note.start) < kOverlap;
                if (!twice) list << j;
            }
        }
    }
    order(list);
    Transcription out;
    out.notes = pianoOnly(list, final);
    out.nextId = int(out.notes.size()) + 1;
    out.source = verified ? QStringLiteral("advanced") : QString();
    double end = 0;
    for (const Note& n : std::as_const(out.notes)) end = std::max(end, n.end);
    out.duration = final ? std::min(seconds, end + 0.5) : seconds;
    {
        QMutexLocker l(&t.lock);
        bool same = !final && out.notes.size() == t.shown.size();
        for (int i = 0; same && i < out.notes.size(); ++i)
            same = out.notes[i].midi == t.shown[i].midi && std::abs(out.notes[i].start - t.shown[i].start) < 0.01 && std::abs(out.notes[i].end - t.shown[i].end) < 0.01;
        t.shown = out.notes;
        if (same && !t.stale) return;
        t.stale = !final && t.written.isValid() && t.written.elapsed() < t.rest;
        if (t.stale) return;
    }
    if (final && !out.notes.isEmpty()) {
        out.beats = findBeats(verified ? synthesize(out.notes, out.duration) : t.so, out.notes, t.settings, out.duration);
        out.pedals = verified ? t.pedals : QVector<Pedal>();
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
}

}
