#pragma once
#include "Autoplayer.h"
#include "Input.h"
#include "Keys.h"
#include "MidiDevices.h"
#include "NaturalInput.h"
#include "Notation.h"
#include "PlaybackThread.h"
#include "Preferences.h"

#include <QMutex>
#include <algorithm>
#include <bitset>
#include <utility>

struct Autoplayer::Played {
    enum Kind { Note, Same, Blocked, Ended } kind = Note;
    int index = 0;
    qint64 atUs = 0;
    qint64 tailUs = 0;
    quint32 vk = 0;
    int extraMs = 0, lengthMs = 0;
};

struct Autoplayer::Engine {
    static constexpr int kInstantMs = 1;

    struct Stroke { int atMs = 0; QString keys; QVector<int> each, notes, vel; };
    struct Take {
        QVector<Stroke> strokes;
        int hold = 0, strikes = 1, pressMs = 0;
        int lengthMs = 0;
        bool keepMin = false;
    };
    struct Note { int gapMs = 0; Take manual, automatic; };
    using Notes = QVector<Note>;
    std::shared_ptr<const Notes> made;

    using Vks = std::bitset<256>;
    struct Live {
        bool session = false, active = false;
        Mode mode = Mode::Automatic;
        bool systemWide = true;
        QString exe;
        std::function<bool()> testFocused;
        bool consumeTrigger = false, holdToRun = false, instant = false, anyKeys = false, ignoreWrong = false;
        Vks trigger, pause, restart, previous, bound, listened;
        Vks fast;
        Vks holds;
        QSet<QChar> back;
        bool fullKeyboard = false;
        bool smartTranspose = false, midiToKeys = false, midiFree = false;
        bool consumeStart = false, startable = false;
        Vks start;
        bool sustain = false, sustainInverted = false;
        Preferences::SustainMode sustainMode = Preferences::SustainMode::Pedal;
        quint32 pedalVk = 0;
        int sustainCutoffMs = 4000;
    };

    struct Program {
        std::shared_ptr<const Notes> notes;
        Run run = Run::None;
        int index = 0;
        qint64 dueUs = 0, untilUs = 0;
        int everyMs = 0;
        int baseDelayMs = 0;
        quint32 whileVk = 0;
        bool loopOn = false, whole = false;
        int loopFirst = 0, loopLast = 0, loopCount = 0, loopsDone = 0;
    };

    explicit Engine(Autoplayer* a) : ap(a) {}
    Autoplayer* ap;
    KeySender& sender = KeySender::instance();

    QMutex mutex;
    QVector<Played> played;
    struct Back { quint32 vk; QChar key; qint64 at; bool ignorable; };
    QVector<Back> backs;
    std::atomic<int> held{0};
    std::atomic<bool> frozen{false};
    TimingStats stats;
    double lateSum = 0;

    Live live;
    Program prog;
    bool running = false, fast = false;
    qint64 remainingUs = 0;
    QSet<quint32> down, back;
    struct Held {
        quint64 generation = 0;
        qint64 notBeforeUs = 0;
        QString keys;
        QVector<qint64> eachUs;
    };
    QHash<quint32, QVector<Held>> noteHolds;
    QHash<quint32, QVector<quint64>> ties;

    static constexpr int kLiftMs = 40, kRepedalGapMs = 120;
    struct Pedal {
        bool session = false, down = false, opensChord = false;
        qint64 lastUs = -1, ringUntilUs = 0, liftEndsUs = 0;
        quint64 repedal = 0;
        QVector<quint64> held;
    } pedal;
    bool pedalWanted() const {
        return live.sustain && live.active && (live.mode != Mode::Natural || live.sustainMode == Preferences::SustainMode::Always);
    }
    void pedalSync() {
        const auto mode = live.sustainMode;
        const bool key = pedal.session && (mode == Preferences::SustainMode::Always
                                           || (mode == Preferences::SustainMode::Pedal ? pedal.down != live.sustainInverted : pedal.down));
        const quint32 want = key ? live.pedalVk : 0;
        if (sender.pedalKey() != want) sender.setPedal(want);
        if (MidiDevices* const midi = MidiDevices::made()) {
            const bool ring = !pedal.session || mode == Preferences::SustainMode::Always || pedal.down;
            if (midi->pedal.exchange(ring) && !ring) midi->endSustain();
        }
    }
    void pedalLetGo() {
        const QVector<quint64> gens = std::exchange(pedal.held, {});
        for (const quint64 gen : gens) sender.releaseHeld(gen);
    }
    void pedalLift() {
        pedalLetGo();
        pedal.down = false;
        pedal.ringUntilUs = 0;
        pedalSync();
    }
    void pedalLive() {
        const bool on = pedalWanted();
        if (on && !pedal.session) {
            pedal.session = true;
            pedal.down = live.sustainMode == Preferences::SustainMode::Always;
            pedal.lastUs = -1;
            pedal.ringUntilUs = 0;
        } else if (!on && pedal.session) {
            pedalLetGo();
            pedal.session = pedal.down = false;
            pedal.lastUs = -1;
            pedal.ringUntilUs = 0;
        } else if (on && live.sustainMode != Preferences::SustainMode::Hold) {
            pedalLetGo();
            if (live.sustainMode == Preferences::SustainMode::Always) pedal.down = true;
        }
        pedalSync();
    }
    int pedalStrike(const QString& keys, int hold, const QVector<int>& each) {
        if (!pedal.session || live.sustainMode == Preferences::SustainMode::Always) {
            if (pedal.session) pedalSync();
            return hold;
        }
        const qint64 now = PlaybackThread::nowUs();
        const bool chord = std::exchange(pedal.opensChord, false) || keys.size() >= 2;
        if (pedal.down && chord && (pedal.lastUs < 0 || now - pedal.lastUs >= kRepedalGapMs * 1000LL)) {
            pedalLift();
            pedal.liftEndsUs = now + kLiftMs * 1000LL;
            const quint64 r = ++pedal.repedal;
            PlaybackThread::instance().at(now + kLiftMs * 1000LL, PlaybackThread::Release, [this, r] {
                if (!pedal.session || pedal.repedal != r || pedal.down) return;
                pedal.down = true;
                pedalSync();
            });
            if (live.sustainMode == Preferences::SustainMode::Pedal && hold >= 0) hold = std::max(hold, kLiftMs + 25);
        } else if (now >= pedal.liftEndsUs) {
            pedal.down = true;
        }
        pedal.lastUs = now;
        int longest = std::max(0, hold);
        for (const int ms : each) longest = std::max(longest, ms);
        pedal.ringUntilUs = std::max(pedal.ringUntilUs, now + longest * 1000LL);
        const qint64 liftAt = pedal.ringUntilUs + qint64(std::max(1, live.sustainCutoffMs)) * 1000LL;
        PlaybackThread::instance().at(liftAt, PlaybackThread::Release, [this, liftAt] {
            if (!pedal.session || !pedal.down || pedal.ringUntilUs + qint64(std::max(1, live.sustainCutoffMs)) * 1000LL > liftAt) return;
            pedalLift();
        });
        pedalSync();
        return hold;
    }
    bool pedalHolds() const { return pedal.session && live.sustainMode == Preferences::SustainMode::Hold; }
    void pressHeld(const Stroke& k) {
        quint64 gen = 0;
        if (sender.press(k.keys, -1, &gen, {}, k.notes, k.vel) > 0) pedal.held << gen;
    }

    template <typename Add> void tell(Add add) {
        bool first;
        {
            QMutexLocker lock(&mutex);
            first = played.isEmpty() && backs.isEmpty();
            add();
        }
        if (first) QMetaObject::invokeMethod(ap, &Autoplayer::drain, Qt::QueuedConnection);
    }
    void tell(const Played& p) { tell([&] { played << p; }); }

    bool focused() const {
        if (live.testFocused) return live.testFocused();
        if (Windows::foregroundIsSelf() && !ap->allowSelfTarget) return false;
        if (live.systemWide) return true;
        return !live.exe.isEmpty() && Windows::foregroundExe().compare(live.exe, Qt::CaseInsensitive) == 0;
    }
    bool reach(bool byKey) const {
        if (live.midiFree) return !byKey || !Windows::foregroundIsSelf() || ap->allowSelfTarget;
        return focused();
    }
    bool route() const { return live.midiFree || focused(); }

    void strike(const Stroke& k, int hold, quint32 holdVk, int strikes, bool keepMin) {
        const QString& keys = k.keys;
        QVector<int> each = k.each;
        const qint64 now = PlaybackThread::nowUs();
        if (live.instant) { hold = kInstantMs; holdVk = 0; each.clear(); }
        hold = pedalStrike(keys, hold, each);
        if (holdVk && down.contains(holdVk)) {
            quint64 gen = 0;
            if (sender.press(keys, -1, &gen, {}, k.notes, k.vel) > 0) {
                Held h{gen, now + (keepMin ? hold : 0) * 1000LL, {}, {}};
                if (keepMin && each.size() == keys.size()) {
                    h.keys = keys;
                    for (int ms : each) h.eachUs << now + ms * 1000LL;
                }
                noteHolds[holdVk].push_back(h);
                ++held;
            }
            return;
        }
        if (pedalHolds()) {
            pressHeld(k);
            for (int r = 1; r < strikes; ++r)
                PlaybackThread::instance().at(now + r * (hold + 15) * 1000LL, PlaybackThread::Stroke,
                                              [this, k] { if (route() && pedalHolds()) pressHeld(k); });
            return;
        }
        sender.press(keys, hold, nullptr, each, k.notes, k.vel);
        for (int r = 1; r < strikes; ++r)
            PlaybackThread::instance().at(now + r * (hold + 15) * 1000LL, PlaybackThread::Stroke,
                                          [this, k, hold, each] { if (route()) sender.press(k.keys, hold, nullptr, each, k.notes, k.vel); });
    }

    qint64 play(const Take& t, qint64 baseUs, int extraMs, quint32 holdVk) {
        const qint64 now = PlaybackThread::nowUs();
        qint64 last = now;
        int keysInTake = 0, first = 0;
        for (int i = 0; i < t.strokes.size(); ++i) {
            keysInTake += int(t.strokes[i].keys.size());
            if (t.strokes[i].atMs < t.strokes[first].atMs) first = i;
        }
        for (int i = 0; i < t.strokes.size(); ++i) {
            const Stroke& k = t.strokes[i];
            const bool opens = i == first && keysInTake >= 2;
            const qint64 due = baseUs + (extraMs + k.atMs) * 1000LL;
            last = std::max(last, due);
            if (due <= now) {
                pedal.opensChord = opens;
                strike(k, t.hold, holdVk, t.strikes, t.keepMin);
                continue;
            }
            PlaybackThread::instance().at(due, PlaybackThread::Stroke,
                [this, k, hold = t.hold, holdVk, n = t.strikes, keep = t.keepMin, opens] {
                    if (!route()) return;
                    pedal.opensChord = opens;
                    strike(k, hold, holdVk, n, keep);
                });
        }
        return last + (t.strikes - 1) * (t.hold + 15) * 1000LL;
    }

    bool step(bool* jumped) {
        *jumped = false;
        ++prog.index;
        if (prog.loopOn && prog.index == prog.loopLast + 1 && (prog.loopCount == 0 || prog.loopsDone < prog.loopCount - 1)) {
            ++prog.loopsDone;
            prog.index = prog.loopFirst;
            *jumped = true;
        } else if (prog.index >= prog.notes->size() && prog.whole) {
            prog.index = 0;
            *jumped = true;
        }
        return prog.index < prog.notes->size();
    }

    void schedule() {
        PlaybackThread::instance().at(prog.dueUs, PlaybackThread::Program, [this] { tick(); });
    }

    void tick() {
        if (!running) return;
        const qint64 now = PlaybackThread::nowUs();
        Played p;
        p.index = prog.index;
        if ((prog.whileVk && !down.contains(prog.whileVk)) || (prog.untilUs > 0 && now >= prog.untilUs)) {
            running = false;
            p.kind = Played::Ended;
            tell(p);
            return;
        }
        const bool automatic = prog.run == Run::Automatic;
        if (!(automatic ? route() : reach(true))) {
            running = false;
            p.kind = Played::Blocked;
            tell(p);
            return;
        }
        const qint64 late = now - prog.dueUs;
        {
            QMutexLocker lock(&mutex);
            ++stats.notes;
            stats.worstMs = std::max(stats.worstMs, late / 1000.0);
            lateSum += late / 1000.0;
            stats.averageMs = lateSum / stats.notes;
        }
        if (late > 500000) prog.dueUs = now;
        const auto notes = prog.notes;
        const Take& take = automatic ? notes->at(prog.index).automatic : notes->at(prog.index).manual;
        const bool same = prog.run == Run::RepeatSame;
        p.kind = same ? Played::Same : Played::Note;
        p.extraMs = automatic || same ? 0 : take.pressMs;
        p.lengthMs = take.lengthMs;
        p.atUs = prog.dueUs;
        p.tailUs = play(take, prog.dueUs, p.extraMs, 0);
        bool jumped = false;
        if (!same && !step(&jumped)) running = false;
        if (running) {
            int gap = prog.everyMs > 0 ? prog.everyMs : notes->at(prog.index).gapMs;
            if (jumped && gap <= 0) gap = prog.baseDelayMs;
            if (!automatic) gap = std::max(1, gap);
            prog.dueUs += gap * 1000LL;
            schedule();
        }
        tell(p);
    }

    void freeze(bool quiet) {
        remainingUs = std::max<qint64>(0, prog.dueUs - PlaybackThread::nowUs());
        running = false;
        frozen = true;
        PlaybackThread::instance().cancel(PlaybackThread::Program);
        if (quiet) silence();
    }
    void silence() {
        PlaybackThread::instance().cancel(PlaybackThread::Stroke);
        noteHolds.clear();
        ties.clear();
        held = 0;
        sender.releaseAll();
    }

    void letGo(quint32 vk) {
        const qint64 now = PlaybackThread::nowUs();
        const QVector<Held> notes = noteHolds.take(vk);
        for (const Held& n : notes) {
            for (int k = 0; k < n.eachUs.size(); ++k) {
                const QString key = n.keys.mid(k, 1);
                if (n.eachUs[k] <= now) sender.releaseHeld(n.generation, key);
                else PlaybackThread::instance().at(n.eachUs[k], PlaybackThread::Release, [this, gen = n.generation, key] { sender.releaseHeld(gen, key); });
            }
            if (!n.eachUs.isEmpty()) continue;
            if (n.notBeforeUs <= now) sender.releaseHeld(n.generation);
            else PlaybackThread::instance().at(n.notBeforeUs, PlaybackThread::Release, [this, gen = n.generation] { sender.releaseHeld(gen); });
        }
        held -= int(notes.size());
        const QVector<quint64> tied = ties.take(vk);
        for (const quint64 gen : tied) sender.releaseHeld(gen);
    }

    struct MidiKey { QChar key; quint64 generation = 0; };
    QHash<int, MidiKey> midiDown;
    Vks startKept;
    static QChar keyForNote(int note) {
        return MidiDevices::bridges(note) ? Notation::keyAt(note - Notation::kMidiOffset) : QChar();
    }
    bool yoursDown(QChar key) const {
        const QChar b = NaturalInput::base(key);
        for (const quint32 vk : down)
            if (vk < 256 && NaturalInput::keyFor(vk, false) == b) return true;
        return false;
    }
    void midiNote(int note, int velocity, bool isDown, qint64 at) {
        if (!isDown) { midiUp(note); return; }
        if (midiDown.contains(note)) midiUp(note);
        if (!live.midiToKeys || !focused()) return;
        const QChar key = keyForNote(note);
        if (key.isNull()) {
            if (MidiDevices* const midi = MidiDevices::made()) midi->reportOutsideBridge(note);
            return;
        }
        const quint32 vk = Keys::kMidiNote + quint32(note);
        MidiKey m{key, 0};
        down.insert(vk);
        if (live.back.contains(key)) {
            tell([&] { backs << Back{vk, key, at, live.ignoreWrong}; });
        } else if (!yoursDown(key)) {
            quint64 gen = 0;
            const int keyNote = Notation::kMidiOffset + Notation::pitchOf(key);
            const QVector<int> notes{Notation::outputNote(note, keyNote, live.fullKeyboard, live.smartTranspose)};
            const MidiDevices* const midi = MidiDevices::made();
            const int vel = midi && midi->speedVelocity.load() ? -1 : std::clamp(velocity, 1, 127);
            if (sender.press(QString(key), -1, &gen, {}, notes, {vel}, true) > 0) m.generation = gen;
        }
        midiDown.insert(note, m);
        QMetaObject::invokeMethod(ap, [a = ap, vk, at] { a->onPressed(vk, false, 0, at); }, Qt::QueuedConnection);
    }
    void midiUp(int note) {
        const auto it = midiDown.find(note);
        if (it == midiDown.end()) return;
        const quint64 gen = it->generation;
        midiDown.erase(it);
        const quint32 vk = Keys::kMidiNote + quint32(note);
        down.remove(vk);
        if (gen) sender.releaseHeld(gen);
        letGo(vk);
        QMetaObject::invokeMethod(ap, [a = ap, vk] { a->onReleased(vk); }, Qt::QueuedConnection);
    }
    void midiAllUp() {
        const QList<int> notes = midiDown.keys();
        for (const int n : notes) midiUp(n);
    }

    bool consume(quint32 vk, quint32 mods, bool isDown, bool repeat) {
        if (vk > 255) return false;
        if (isDown && !repeat) back.remove(vk);
        if (back.contains(vk)) {
            if (!isDown) back.remove(vk);
            return true;
        }
        if (live.start[vk]) {
            if (isDown && !repeat) startKept[vk] = live.consumeStart && (live.session || live.startable) && focused();
            const bool kept = startKept[vk];
            if (!isDown) startKept[vk] = false;
            return kept;
        }
        if (!live.session) return false;
        const bool plain = !(mods & (NaturalInput::Ctrl | NaturalInput::Alt | NaturalInput::Win));
        if (live.mode == Mode::Natural && isDown && !repeat && live.active && plain && !live.back.isEmpty() && !live.bound[vk] && focused()) {
            const QChar key = NaturalInput::keyFor(vk, mods & NaturalInput::Shift);
            if (!key.isNull() && live.back.contains(key)) {
                back.insert(vk);
                tell([&] { backs << Back{vk, key, KeyListener::nowMs(), live.ignoreWrong}; });
                return true;
            }
        }
        if (!live.consumeTrigger || !focused()) return false;
        if (!live.active) return live.pause[vk];
        if (live.mode != Mode::Manual) return live.trigger[vk] || live.restart[vk] || live.previous[vk] || live.pause[vk];
        if (live.bound[vk]) return true;
        return live.anyKeys && plain && live.listened[vk];
    }

    void act(quint32 vk, bool isDown, bool repeat) {
        if (vk > 255) return;
        if (!isDown) {
            down.remove(vk);
            letGo(vk);
            if (!running) return;
            if (vk == prog.whileVk) freeze(false);
            else if (prog.run == Run::Automatic && live.holdToRun && live.pause[vk]) freeze(true);
            return;
        }
        if (repeat) return;
        down.insert(vk);
        if (!live.active) return;
        if (running && prog.run == Run::Automatic) {
            if ((live.trigger[vk] || live.restart[vk] || live.previous[vk] || live.pause[vk]) && reach(true)) freeze(true);
            return;
        }
        if (!fast || !live.fast[vk] || prog.index >= prog.notes->size() || !reach(true)) return;
        const auto notes = prog.notes;
        const Take& take = notes->at(prog.index).manual;
        Played p;
        p.index = prog.index;
        p.vk = vk;
        p.atUs = PlaybackThread::nowUs();
        p.extraMs = take.pressMs;
        p.lengthMs = take.lengthMs;
        p.tailUs = play(take, p.atUs, take.pressMs, live.holds[vk] ? vk : 0);
        bool jumped = false;
        if (!step(&jumped)) fast = false;
        tell(p);
    }
};
