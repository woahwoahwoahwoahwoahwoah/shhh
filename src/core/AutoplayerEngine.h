#pragma once
// The playback thread's side of the Autoplayer (included by Autoplayer.cpp only): plays the
// programme it was given, decides inside the keyboard hook which keys are kept from the game,
// and does at once what a key means. See the note on threads in Autoplayer.h.
#include "Autoplayer.h"
#include "Input.h"
#include "NaturalInput.h"
#include "PlaybackThread.h"

#include <QMutex>
#include <algorithm>
#include <bitset>

// A note played there, told to the main thread.
struct Autoplayer::Played {
    enum Kind { Note, Same, Blocked, Ended } kind = Note;
    int index = 0;
    qint64 atUs = 0;         // when it was due (or its trigger key pressed)
    qint64 tailUs = 0;       // when its last key goes down
    quint32 vk = 0;          // the trigger key it was played for at once
    int extraMs = 0, lengthMs = 0;
    bool background = false;
    QString error;           // Blocked: why; Note: Windows refused its keys
};

struct Autoplayer::Engine {
    static constexpr int kInstantMs = 1;   // Instant press: the keys come up right after going down

    // How a note goes in one mode: its keys by when they go down (keys that sound at the same
    // moment together, so a chord stays one press).
    // `each`: how long each of them stays down, when they differ (empty: the note's length).
    struct Stroke { int atMs = 0; QString keys; QVector<int> each; };
    struct Take {
        QVector<Stroke> strokes;
        int hold = 0, strikes = 1, pressMs = 0;
        int lengthMs = 0;        // until its last key comes up
        // Held with the trigger: never shorter than a length a Humanizer or the note sets (or the
        // note's own key hold, with "never shorter than the note's own length").
        bool keepMin = false;
    };
    struct Note { int gapMs = 0; Take manual, automatic; };
    using Notes = QVector<Note>;
    std::shared_ptr<const Notes> made;     // main thread: from the plan in use (null: to be made)

    // What the keyboard hook and every key press go by, as published by the main thread.
    using Vks = std::bitset<256>;
    struct Live {
        bool session = false, active = false;
        Mode mode = Mode::Automatic;
        bool systemWide = true, background = false;
        QString exe, title;
        std::function<quintptr()> testWindow;
        bool consumeTrigger = false, holdToRun = false, instant = false, anyKeys = false, ignoreWrong = false;
        Vks trigger, pause, restart, previous, bound, listened;
        Vks fast;          // trigger keys that play a note (and nothing that comes before that)
        Vks holds;         // of those: holding them holds the note
        QSet<QChar> back;  // Natural: the keys held back until their attempt is judged
    };

    // Played by itself, note after note.
    struct Program {
        std::shared_ptr<const Notes> notes;
        Run run = Run::None;
        int index = 0;
        qint64 dueUs = 0, untilUs = 0;
        int everyMs = 0;                   // Key Repeater: the same time between all
        int baseDelayMs = 0;
        quint32 whileVk = 0;               // only while this key is down
        bool loopOn = false, whole = false;
        int loopFirst = 0, loopLast = 0, loopCount = 0, loopsDone = 0;
    };

    explicit Engine(Autoplayer* a) : ap(a) {}
    Autoplayer* ap;
    KeySender& sender = KeySender::instance();

    // ---- told to the main thread
    QMutex mutex;
    QVector<Played> played;
    struct Back { quint32 vk; QChar key; qint64 at; bool ignorable; };
    QVector<Back> backs;
    std::atomic<int> held{0};              // notes held by trigger keys still down
    std::atomic<bool> frozen{false};       // a key stopped the notes: the main thread decides what it meant
    TimingStats stats;                     // (under the mutex)
    double lateSum = 0;

    // ---- the playback thread's own
    Live live;
    Program prog;
    bool running = false, fast = false;
    qint64 remainingUs = 0;
    quintptr bgWindow = 0;
    QString routeError;
    QSet<quint32> down, back;              // keys down; keys kept from the game until they come up
    struct Held {
        quint64 generation = 0;
        qint64 notBeforeUs = 0;
        QString keys;              // keys that each have a time of their own before which they stay down
        QVector<qint64> eachUs;
    };
    QHash<quint32, QVector<Held>> noteHolds;       // notes held by trigger keys
    QHash<quint32, QVector<quint64>> ties;         // Note Assist's, held by a key of yours

    // Adds to what the main thread is to hear of, and has it look (once for everything waiting).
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
        if (Windows::foregroundIsSelf() && !ap->allowSelfTarget) return false;   // never into shhh itself
        if (live.systemWide) return true;
        return !live.exe.isEmpty() && Windows::foregroundExe().compare(live.exe, Qt::CaseInsensitive) == 0;
    }
    // Where notes go now: the focused target (as typed), or its window in the background. False:
    // nowhere they should go (and why in routeError, when the window isn't there).
    bool route() {
        routeError.clear();
        sender.setBackgroundWindow(0);
        if (focused()) return true;
        if (!live.background) return false;
        const quintptr w = live.testWindow ? live.testWindow() : Windows::findTarget(live.exe, live.title, bgWindow);
        if (!w) {
            routeError = QStringLiteral("%1 isn't open").arg(live.exe);
            return false;
        }
        bgWindow = w;
        sender.setBackgroundWindow(w);
        return true;
    }

    void strike(const QString& keys, int hold, quint32 holdVk, int strikes, bool keepMin, QVector<int> each) {
        const qint64 now = PlaybackThread::nowUs();
        // Instant press: every key goes down and straight back up, whatever its length (the
        // timing between notes stays as planned).
        if (live.instant) { hold = kInstantMs; holdVk = 0; each.clear(); }
        // Held with the trigger key: down until it comes up (a key pressed after it already
        // came up — the later keys of a spread chord or a run — plays its normal length).
        if (holdVk && down.contains(holdVk)) {
            quint64 gen = 0;
            if (sender.press(keys, -1, &gen) > 0) {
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
        sender.press(keys, hold, nullptr, each);
        // Strike the same keys again, each after the previous release (playback profile).
        for (int r = 1; r < strikes; ++r)
            PlaybackThread::instance().at(now + r * (hold + 15) * 1000LL, PlaybackThread::Stroke,
                                          [this, keys, hold, each] { if (route()) sender.press(keys, hold, nullptr, each); });
    }

    // Plays a note: run steps and chord keys at their offsets from `baseUs`, after `extraMs`.
    // Returns when its last key (repeats included) goes down.
    qint64 play(const Take& t, qint64 baseUs, int extraMs, quint32 holdVk) {
        const qint64 now = PlaybackThread::nowUs();
        qint64 last = now;
        for (const Stroke& k : t.strokes) {
            const qint64 due = baseUs + (extraMs + k.atMs) * 1000LL;
            last = std::max(last, due);
            if (due <= now) { strike(k.keys, t.hold, holdVk, t.strikes, t.keepMin, k.each); continue; }
            // Nothing scheduled plays after a stop, pause or jump (it's cancelled), or into the wrong window.
            PlaybackThread::instance().at(due, PlaybackThread::Stroke,
                [this, keys = k.keys, each = k.each, hold = t.hold, holdVk, n = t.strikes, keep = t.keepMin] {
                    if (route()) strike(keys, hold, holdVk, n, keep, each);
                });
        }
        return last + (t.strikes - 1) * (t.hold + 15) * 1000LL;
    }

    // To the note after this one, as Autoplayer::afterPlayed goes. `jumped`: a loop went back.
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
        if (!(automatic ? route() : focused())) {
            running = false;
            p.kind = Played::Blocked;
            if (automatic) p.error = routeError;
            tell(p);
            return;
        }
        if (!automatic) sender.setBackgroundWindow(0);
        const qint64 late = now - prog.dueUs;
        {
            QMutexLocker lock(&mutex);
            ++stats.notes;
            stats.worstMs = std::max(stats.worstMs, late / 1000.0);
            lateSum += late / 1000.0;
            stats.averageMs = lateSum / stats.notes;
        }
        // The computer slept, or stood still: carry on from here, not all the missed notes at once.
        if (late > 500000) prog.dueUs = now;
        const auto notes = prog.notes;
        const Take& take = automatic ? notes->at(prog.index).automatic : notes->at(prog.index).manual;
        const bool same = prog.run == Run::RepeatSame;
        p.kind = same ? Played::Same : Played::Note;
        p.extraMs = automatic || same ? 0 : take.pressMs;
        p.lengthMs = take.lengthMs;
        p.atUs = prog.dueUs;
        p.tailUs = play(take, prog.dueUs, p.extraMs, 0);
        if (automatic && sender.backgroundWindow()) {
            p.background = true;
            p.error = sender.lastError();
        }
        bool jumped = false;
        if (!p.error.isEmpty()) running = false;             // refused, or the window closed this moment
        else if (!same && !step(&jumped)) running = false;   // the end
        if (running) {
            // The next note is due one planned gap after this one was due — not after it was really
            // sent, so small delays don't add up. A loop jump starts its first note after that
            // note's own gap (or the base delay when it's the sheet's first note).
            int gap = prog.everyMs > 0 ? prog.everyMs : notes->at(prog.index).gapMs;
            if (jumped && gap <= 0) gap = prog.baseDelayMs;
            if (!automatic) gap = std::max(1, gap);
            prog.dueUs += gap * 1000LL;
            schedule();
        }
        tell(p);
    }

    // A key means the notes should stop: they do, here and now. What it means beyond that (pause,
    // stop, restart) the main thread sees to; the time left to the next note is kept for it.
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

    // The trigger key that held a note came up: its keys go up too — at once, or once the note
    // has had its own length when held notes keep it (each key of a chord its own, when they
    // differ). And what Note Assist plays for a key of yours.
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

    // ---- called inside the keyboard hook
    // Whether a key is kept from the focused app.
    bool consume(quint32 vk, quint32 mods, bool isDown, bool repeat) {
        if (vk > 255) return false;
        // A key held back stays back — its auto-repeats and its release too (shhh sends its own
        // release for one it sent on), even once the session has ended.
        if (isDown && !repeat) back.remove(vk);   // (its release was never seen)
        if (back.contains(vk)) {
            if (!isDown) back.remove(vk);
            return true;
        }
        if (!live.session) return false;
        const bool plain = !(mods & (NaturalInput::Ctrl | NaturalInput::Alt | NaturalInput::Win));
        // A key Note Assist would put right: held back until its attempt is judged, so the wrong
        // key and the right one never both reach the game.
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
        // The repeat key belongs to Manual mode: in the others it passes through. In Natural your
        // piano keys always reach the game — that's how you play.
        if (live.mode != Mode::Manual) return live.trigger[vk] || live.restart[vk] || live.previous[vk] || live.pause[vk];
        if (live.bound[vk]) return true;
        // Playing with any keys: the keys it listens to stand in for the trigger (shortcuts never do).
        return live.anyKeys && plain && live.listened[vk];
    }

    // What a key does at once, before the main thread even hears of it.
    void act(quint32 vk, bool isDown, bool repeat) {
        if (vk > 255) return;
        if (!isDown) {
            down.remove(vk);
            letGo(vk);
            if (!running) return;
            if (vk == prog.whileVk) freeze(false);   // Hold to play, Key Repeater: no more notes
            else if (prog.run == Run::Automatic && live.holdToRun && live.pause[vk]) freeze(true);
            return;
        }
        if (repeat) return;
        down.insert(vk);
        if (!live.active) return;
        if (running && prog.run == Run::Automatic) {
            if ((live.trigger[vk] || live.restart[vk] || live.previous[vk] || live.pause[vk]) && focused()) freeze(true);
            return;
        }
        if (!fast || !live.fast[vk] || prog.index >= prog.notes->size() || !focused()) return;
        // Manual: the trigger key plays the next note.
        sender.setBackgroundWindow(0);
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
