#include "Autoplayer.h"
#include "AutoplayerEngine.h"
#include "DelayProfiles.h"
#include "Humanizer.h"
#include "Input.h"
#include "Keys.h"
#include "PlaybackThread.h"
#include "SheetStore.h"
#include "SheetDocument.h"

#include <QMap>
#include <QRandomGenerator>
#include <algorithm>

using Action = Preferences::Action;

namespace {
constexpr int kLeadInMs = 250;   // automatic: after a jump, a moment before the note plays
constexpr int kRestartMs = 60;   // automatic: restarting goes straight on, after only the key release
constexpr int kInstantMs = 1;    // Instant press (see Engine)
constexpr int kQueueGapMs = 1200; // automatic: the pause between one queued sheet and the next
}

Autoplayer& Autoplayer::instance() {
    static Autoplayer a;
    return a;
}

Autoplayer::~Autoplayer() {
    // The playback thread outlives this: nothing of it may still call back here.
    KeyListener& kl = KeyListener::instance();
    PlaybackThread::instance().run([this, &kl] {
        kl.consume = nullptr;
        kl.act = nullptr;
        m_engine->running = m_engine->fast = false;
        PlaybackThread::instance().cancel(PlaybackThread::Program);
        m_engine->silence();
        PlaybackThread::instance().cancel(PlaybackThread::Release);
    });
}

// ------------------------------------------------- the programme handed to the playback thread
int Autoplayer::notesHeld() const { return m_engine->held; }

Autoplayer::TimingStats Autoplayer::timingStats() const {
    QMutexLocker lock(&m_engine->mutex);
    return m_engine->stats;
}

void Autoplayer::halt() {
    if (m_launched) {
        m_launched = false;
        qint64 due = -1;
        PlaybackThread::instance().run([&] {
            Engine& e = *m_engine;
            if (e.frozen) due = PlaybackThread::nowUs() + e.remainingUs;
            else if (e.running) due = e.prog.dueUs;
            e.running = e.fast = false;
            e.frozen = false;
            PlaybackThread::instance().cancel(PlaybackThread::Program);
        });
        if (due >= 0) m_dueUs = due;
    }
    drain();
}

// How every note goes in both modes, from the plan in use: made once for each plan.
void Autoplayer::makeTakes() {
    if (m_engine->made) return;
    auto notes = std::make_shared<Engine::Notes>();
    const Preferences& p = Preferences::instance();
    const int strikes = std::max(1, p.repeat());
    const int count = std::min(total(), int(m_plan.notes.size()));
    notes->reserve(count);
    for (int i = 0; i < count; ++i) {
        const Notation::Event& e = m_sheet.events[i];
        auto take = [&](const Timing::Perf& perf) {
            Engine::Take t;
            // Keys that sound at the same moment are pressed together, so chords stay one press.
            QMap<int, Engine::Stroke> at;
            for (int s = 0; s < e.steps.size(); ++s) {
                // Natural playing: a missed note plays nothing; a slip plays a key next to the right one.
                if (perf.miss == 1) break;
                const QString& keys = e.steps[s].keys;
                for (int k = 0; k < keys.size(); ++k) {
                    Engine::Stroke& stroke = at[perf.stepOffsetMs.value(s) + perf.keyOffsetMs.value(s).value(k)];
                    stroke.keys += (perf.miss == 2 && s == 0 && keys[k] == perf.wrongFrom) ? perf.wrongTo : keys[k];
                    stroke.each << perf.holdOf(s, k);
                }
            }
            for (auto it = at.begin(); it != at.end(); ++it) {
                it->atMs = it.key();
                if (it->each.count(perf.holdMs) == it->each.size()) it->each.clear();   // all as long as the note
                t.strokes << it.value();
            }
            t.hold = perf.holdMs;
            t.strikes = perf.strikes > 0 ? perf.strikes : strikes;
            t.pressMs = perf.pressMs;
            t.lengthMs = perf.endMs();
            t.keepMin = perf.ownLength || p.holdNoteKeepsLength();
            return t;
        };
        const Timing::NotePlan& n = m_plan.notes[i];
        *notes << Engine::Note{n.gapMs, take(n.manual), take(n.automatic)};
    }
    m_engine->made = notes;
}

void Autoplayer::launch() {
    publish();
    if (m_state != State::Active || m_mode == Mode::Natural) return;
    const bool timed = m_run != Run::None && (m_position < total() || m_run == Run::RepeatSame);
    // Manual: the trigger key plays the next note the moment it goes down. (Not while the same
    // note repeats: the programme is on that one.)
    const bool atOnce = m_mode == Mode::Manual && m_position < total() && m_run != Run::RepeatSame;
    if (!timed && !atOnce) return;
    makeTakes();
    Engine::Program p;
    p.notes = m_engine->made;
    p.run = timed ? m_run : Run::None;
    p.index = m_run == Run::RepeatSame ? m_lastPlayed : m_position;
    if (p.index < 0 || p.index >= p.notes->size()) return;
    p.dueUs = m_dueUs;
    p.untilUs = timed ? m_runUntilUs : 0;
    p.baseDelayMs = HumanizerStore::instance().automatic().baseDelayMs;
    if (m_run == Run::RepeatNext || m_run == Run::RepeatSame) p.everyMs = std::max(1, Preferences::instance().keyRepeater().intervalMs);
    if (timed && m_run != Run::Automatic) p.whileVk = m_run == Run::HoldPlay ? m_holdPlayKey : m_holdKey;
    p.loopOn = loopEnabled();
    p.loopFirst = m_loopFirst;
    p.loopLast = m_loopLast;
    p.loopCount = m_loopCount;
    p.loopsDone = m_loopsDone;
    p.whole = Preferences::instance().loop();
    const bool keyHeld = p.whileVk && m_held.contains(p.whileVk);
    m_launched = true;
    PlaybackThread::instance().post([this, p, timed, atOnce, keyHeld] {
        Engine& e = *m_engine;
        PlaybackThread::instance().cancel(PlaybackThread::Program);
        e.prog = p;
        e.running = timed;
        e.fast = atOnce;
        if (keyHeld) e.down.insert(p.whileVk);
        if (timed) e.schedule();
    });
}

void Autoplayer::publish() {
    const Preferences& p = Preferences::instance();
    Engine::Live l;
    l.session = inSession();
    l.active = m_state == State::Active;
    l.mode = m_mode;
    l.systemWide = p.targetMode() == Preferences::TargetMode::SystemWide;
    l.exe = p.targetExe();
    l.title = p.targetTitle();
    l.background = playsInBackground();
    l.testWindow = testBackgroundWindow;
    l.instant = p.instantPress();
    if (l.session) {
        l.consumeTrigger = p.consumeTrigger();
        l.holdToRun = p.holdToRun();
        l.anyKeys = anyKeysActive();
        l.ignoreWrong = p.naturalMode().ignoreWrong;
        auto keys = [&p](Action a) {
            Engine::Vks v;
            for (const quint32 vk : p.keys(a)) if (vk < 256) v.set(vk);
            return v;
        };
        l.trigger = keys(Action::Trigger);
        l.pause = keys(Action::Pause);
        l.restart = keys(Action::Restart);
        l.previous = keys(Action::Previous);
        for (quint32 vk = 1; vk < 256; ++vk) {
            l.bound[vk] = p.isAnyBound(vk);
            if (l.anyKeys) l.listened[vk] = anyKeyListened(vk);
            // Holding the trigger holds the note — unless the Key Repeater makes this key repeat
            // when held, which you turned on for it.
            l.holds[vk] = l.trigger[vk] && p.holdNote() && !p.repeatsOnHold(vk);
        }
        l.fast = l.trigger & ~(l.pause | l.restart | l.previous);
        if (m_mode == Mode::Natural && l.active) {
            const NaturalMode& nm = p.naturalMode();
            if (nm.assist.enabled || nm.forceCase || nm.ignoreWrong)
                for (int pitch = 0; pitch < Notation::keyCount(); ++pitch)
                    if (const QChar key = Notation::keyAt(pitch); holdsBack(key)) l.back.insert(key);
        }
    }
    // Waited for (a moment: that thread never waits for this one), so that once playing starts, pauses or
    // resumes, the very next key is already taken for what it means now.
    PlaybackThread::instance().run([this, &l] { m_engine->live = l; });
}

void Autoplayer::drain() {
    for (;;) {   // one at a time: what follows from a note may come back here
        Played p;
        QVector<Engine::Back> backs;
        bool any = false;
        {
            QMutexLocker lock(&m_engine->mutex);
            backs.swap(m_engine->backs);
            if (!m_engine->played.isEmpty()) {
                p = m_engine->played.takeFirst();
                any = true;
                if (!m_engine->played.isEmpty()) QMetaObject::invokeMethod(this, &Autoplayer::drain, Qt::QueuedConnection);
            }
        }
        for (const auto& b : std::as_const(backs)) m_heldBack.insert(b.vk, HeldBack{b.key, b.at, -1, false, b.ignorable});
        if (!any) return;
        played(p);
    }
}

void Autoplayer::signalNote(int index, int extraDelayMs, int lengthMs) {
    const quint64 session = m_session;
    if (extraDelayMs <= 0) emit noteStarted(index);
    else QTimer::singleShot(extraDelayMs, this, [this, index, session] { if (session == m_session) emit noteStarted(index); });
    QTimer::singleShot(extraDelayMs + lengthMs, this, [this, index] { emit noteCompleted(index); });
}

// The playback thread played a note (or had to stop): everything that follows from it.
void Autoplayer::played(const Played& r) {
    if (r.vk) ++m_playedAtOnce[r.vk];
    if (m_state != State::Active) return;
    const quint64 session = m_session;
    if (r.kind == Played::Blocked || r.kind == Played::Ended) {
        if (m_run == Run::HoldPlay) { stopHoldPlay(); return; }
        if (m_run != Run::Automatic) { stopRepeat(); return; }
        m_run = Run::None;
        if (r.kind == Played::Ended) return;
        // Notes must only reach the game: wait, paused, until it's back in front (or, playing in
        // the background, until its window is open again).
        const bool resumes = Preferences::instance().autoResume();
        if (!r.error.isEmpty()) interrupt(QStringLiteral("Paused — %1").arg(r.error));
        else interrupt(Windows::foregroundIsSelf() ? (resumes ? QStringLiteral("Paused — switch to your piano game")
                                                              : QStringLiteral("Paused — switch to your piano game and press Resume"))
                                                   : QStringLiteral("Paused — %1 isn't the focused window").arg(Preferences::instance().targetExe()));
        return;
    }
    m_tailUs = std::max(m_tailUs, r.tailUs);
    if (r.background && !m_bgAnnounced) {
        // Said once a session: these are window messages, which not every app reads.
        m_bgAnnounced = true;
        emit notice(QStringLiteral("Playing in the background into %1 — if it doesn't respond, it doesn't accept background keys: keep it in front")
                        .arg(Preferences::instance().targetExe()));
    }
    signalNote(r.index, r.extraMs, r.lengthMs);
    if (r.kind == Played::Same || session != m_session) return;
    if (!r.error.isEmpty()) {
        // Windows refused them (or the window closed this moment): stop here, saying why.
        m_run = Run::None;
        pause();
        emit notice(QStringLiteral("Paused — %1: %2").arg(Preferences::instance().targetExe(), r.error));
        return;
    }
    noteInterval(r.atUs);
    m_lastPlayed = r.index;
    m_position = r.index + 1;
    const int next = m_position;
    if (m_recording) {
        ++m_record.notesPlayed;
        m_record.furthest = std::max(m_record.furthest, m_position);
        if (m_position >= total()) m_record.completed = true;
    }
    emit progressChanged(m_position, total());
    if (session != m_session || m_position != next) return;   // whoever heard of it moved on
    afterPlayed();
    if (session == m_session && m_state == State::Active && m_position >= total()) {
        stopHoldPlay();
        stopRepeat();
    }
}

void Autoplayer::tie(quint32 vk, quint64 generation) {
    PlaybackThread::instance().run([&] { if (m_engine->down.contains(vk)) m_engine->ties[vk] << generation; });
}

Autoplayer::Autoplayer() : m_engine(std::make_unique<Engine>(this)) {
    KeyListener& kl = KeyListener::instance();
    connect(&kl, &KeyListener::pressed, this, &Autoplayer::onPressed);
    connect(&kl, &KeyListener::released, this, &Autoplayer::onReleased);
    // Inside the keyboard hook, on the playback thread: whether our hotkeys are kept from the
    // focused app, and what they do at once. Both go by what publish() and launch() gave it.
    PlaybackThread::instance().run([this, &kl] {
        kl.consume = [this](quint32 vk, quint32 mods, bool down, bool repeat) {
            auto& thread = PlaybackThread::instance();
            if (thread.onThread()) return m_engine->consume(vk, mods, down, repeat);
            bool kept = false;
            thread.run([&] { kept = m_engine->consume(vk, mods, down, repeat); });
            drain();
            return kept;
        };
        kl.act = [this](quint32 vk, bool down, bool repeat) { m_engine->act(vk, down, repeat); };
    });

    // Keys you press yourself (Natural, any keys): grouped into attempts — keys pressed
    // together are one — and each attempt judged against the note you're on.
    m_groupTimer.setSingleShot(true);
    m_groupTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_groupTimer, &QTimer::timeout, this, [this] {
        m_grouper.expire(KeyListener::nowMs());
        armGroupTimer();
    });
    m_grouper.complete = [this](const QVector<NaturalInput::Press>& keys) {
        if (m_mode == Mode::Natural) {
            const QString expected = expectedKeys();
            if (expected.isEmpty()) return true;
            const NaturalMode& nm = Preferences::instance().naturalMode();
            QString pressed = m_have;
            for (const auto& k : keys) pressed += k.key;
            // A chord with both cases of a key: one of them stands for both.
            if (nm.chordCase)
                for (const QChar e : expected)
                    for (const QChar k : pressed)
                        if (k != e && NaturalInput::base(k) == NaturalInput::base(e) && expected.contains(k)) { pressed += e; break; }
            return NaturalInput::compare(expected, pressed, nm.anyCaseMatches()).complete();
        }
        return int(keys.size()) >= expectedCount();   // any keys: as many keys as the note has
    };
    m_grouper.startsNext = [this](const NaturalInput::Press& press) {
        // Any keys: a key pressed just after a full press is part of it. Natural: a key of the
        // next note is the next note, played quickly — anything else was part of the chord.
        if (m_mode != Mode::Natural) return false;
        const bool ignoreCase = Preferences::instance().naturalMode().anyCaseMatches();
        for (const QChar e : expectedKeys()) if (NaturalInput::same(press.key, e, ignoreCase)) return true;
        return false;
    };
    m_grouper.resolved = [this](const QVector<NaturalInput::Press>& keys) { attempt(keys); };
    m_grouper.absorbed = [this](const NaturalInput::Press& press) {
        // Joined an attempt already judged: nothing assisted it — as played, or (a wrong key,
        // ignoring wrong notes) not at all.
        const bool drop = m_heldBack.value(press.vk).ignorable;
        settleHeldBack({press}, drop);
        if (m_heard.kind == Heard::None) return;
        ++m_heard.count;
        m_heard.pressed += m_mode == Mode::Natural ? QString(press.key) : QStringLiteral(" ") + Keys::name(press.vk);
        emit heard(m_heard);
    };

    // Auto Resume: while paused by the target losing focus, watch for it to be back in front,
    // and once it has stayed there a moment, carry on (once: resuming ends the watch).
    m_resumeWatch.setInterval(150);
    connect(&m_resumeWatch, &QTimer::timeout, this, [this] {
        if (m_state != State::Paused || !m_interrupted) { m_resumeWatch.stop(); m_backSince.invalidate(); return; }
        if (!Preferences::instance().autoResume() || !targetReachable()) { m_backSince.invalidate(); return; }
        if (!m_backSince.isValid()) { m_backSince.start(); return; }
        if (m_backSince.elapsed() < resumeGraceMs) return;
        m_resumeWatch.stop();
        m_backSince.invalidate();
        QString err;
        const QString target = Preferences::instance().targetMode() == Preferences::TargetMode::SystemWide
                                   ? QStringLiteral("your game") : Preferences::instance().targetExe();
        if (resume(&err)) emit notice(QStringLiteral("Resumed — %1 is back in front").arg(target));
        else emit notice(QStringLiteral("Couldn't resume: %1").arg(err));
    });
    m_countdownTimer.setInterval(1000);
    connect(&m_countdownTimer, &QTimer::timeout, this, [this] {
        if (m_state != State::Active) { m_countdownTimer.stop(); return; }
        --m_countdown;
        emit countdownChanged(m_countdown);
        if (m_countdown > 0) return;
        m_countdownTimer.stop();
        scheduleFrom(m_position, 0);
    });
    m_scheduleTimer.setInterval(1000);
    connect(&m_scheduleTimer, &QTimer::timeout, this, [this] {
        if (m_scheduleLeft <= 0) { m_scheduleTimer.stop(); return; }
        --m_scheduleLeft;
        emit scheduleChanged(m_scheduleLeft);
        if (m_scheduleLeft > 0) return;
        m_scheduleTimer.stop();
        QString err;
        if (!begin(&err, false, 0)) emit notice(QStringLiteral("The scheduled start didn't happen: %1").arg(err));
    });

    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] {
        QStringList q = queue();
        const bool gone = m_queuePlayed.removeIf([](const QString& id) { return !SheetStore::instance().find(id); }) > 0;
        if (q.removeIf([](const QString& id) { return !SheetStore::instance().find(id); })) {
            Preferences::instance().setQueue(q);
            emit queueChanged();
        } else if (gone) emit queueChanged();
        const SheetEntry* e = SheetStore::instance().find(m_sheetId);
        if (e) {
            if (e->name != m_sheetName && !m_draft) {
                m_sheetName = e->name;
                m_record.sheetName = e->name;
                emit sheetChanged();
            }
            return;
        }
        if (m_draft) { m_sheetId.clear(); return; } // keep the user's unsaved edits
        if (!m_sheetId.isEmpty()) {
            unload();
            if (!SheetStore::instance().all().isEmpty()) loadSheet(SheetStore::instance().all().first().id);
        }
    });

    // Octave / transpose changes apply to the next note played; key hold time changes durations.
    m_shift = Preferences::instance().pitchShift();
    m_keepInRange = Preferences::instance().keepInRange();
    m_mode = Preferences::instance().playbackMode();
    m_takeKey = std::make_tuple(Preferences::instance().repeat(), Preferences::instance().holdNoteKeepsLength(), Preferences::instance().loop());
    connect(&Preferences::instance(), &Preferences::changed, this, [this] {
        const Preferences& p = Preferences::instance();
        if (p.playbackMode() != m_mode) setMode(p.playbackMode());
        static int hold = p.holdMs();
        if ((p.speedPercent() != m_planSpeed || p.originalTiming() != m_original || p.chordKeyLengths() != m_keyLengths)
            && p.pitchShift() == m_shift) rebuildPlan();   // applies live
        if (!(p.natural() == m_natural)) { m_natural = p.natural(); if (p.pitchShift() == m_shift) rebuildPlan(); }   // natural playing, live
        if (p.pitchShift() != m_shift || p.keepInRange() != m_keepInRange) {
            m_shift = p.pitchShift();
            m_keepInRange = p.keepInRange();
            hold = p.holdMs();
            rebuild();
            emit sheetChanged();
        } else if (p.holdMs() != hold) {   // note lengths follow the key hold time
            hold = p.holdMs();
            rebuildPlan();
        }
        // What a note takes besides the plan, and looping the sheet: from the next note on.
        if (const auto key = std::make_tuple(p.repeat(), p.holdNoteKeepsLength(), p.loop()); key != m_takeKey) {
            Edit edit(this);
            m_takeKey = key;
            m_engine->made.reset();
        } else {
            publish();
        }
    });
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, &Autoplayer::rebuildPlan);
    connect(&DelayStore::instance(), &DelayStore::changed, this, &Autoplayer::rebuildPlan);
    connect(&SheetStateStore::instance(), &SheetStateStore::changed, this, [this](const QString& id) {
        if (id == m_sheetId) rebuildPlan();
    });

    // The repeat key's interval used to be a Manual Humanizer setting: it carries over once.
    if (Preferences::instance().repeaterIsNew()) {
        KeyRepeater r = Preferences::instance().keyRepeater();
        const int old = HumanizerStore::instance().manual().repeatIntervalMs;
        if (old != r.intervalMs && old >= 20) { r.intervalMs = old; Preferences::instance().setKeyRepeater(r); }
    }

    m_planSpeed = Preferences::instance().speedPercent();
    m_seed = QRandomGenerator::global()->generate64() | 1;
    if (Preferences::instance().reopenLastSheet()) {
        const QString last = Preferences::instance().lastSheet();
        if (!loadSheet(last) && !SheetStore::instance().all().isEmpty())
            loadSheet(SheetStore::instance().all().first().id);
    }
}

bool Autoplayer::targetFocused() const {
    if (Windows::foregroundIsSelf() && !allowSelfTarget) return false; // never type into shhh itself
    const Preferences& p = Preferences::instance();
    if (p.targetMode() == Preferences::TargetMode::SystemWide) return true;
    return !p.targetExe().isEmpty() && Windows::foregroundExe().compare(p.targetExe(), Qt::CaseInsensitive) == 0;
}

bool Autoplayer::playsInBackground() const {
    const Preferences& p = Preferences::instance();
    return m_mode == Mode::Automatic && p.targetMode() == Preferences::TargetMode::Window && p.backgroundTarget()
        && !p.targetExe().isEmpty();
}

bool Autoplayer::targetReachable() const {
    if (targetFocused()) return true;
    if (!playsInBackground()) return false;
    const Preferences& p = Preferences::instance();
    return (testBackgroundWindow ? testBackgroundWindow() : Windows::findTarget(p.targetExe(), p.targetTitle())) != 0;
}

// Paused by the target going away rather than by you: Auto Resume may carry on.
void Autoplayer::interrupt(const QString& why) {
    pause();
    if (m_state != State::Paused) return;   // (the last note only: the sheet finished)
    m_interrupted = true;
    m_backSince.invalidate();
    m_resumeWatch.start();
    const bool resumes = Preferences::instance().autoResume();
    emit notice(why + (resumes ? QStringLiteral(" · it plays on when you're back") : QString()));
}

void Autoplayer::setState(State s) {
    if (s == m_state) return;
    Edit edit(this);
    if (s != State::Paused) {   // playing again, stopped or finished: no longer waiting to resume
        m_interrupted = false;
        m_resumeWatch.stop();
    }
    if (s != State::Active) KeySender::instance().setBackgroundWindow(0);   // background playing only while playing
    if (m_state == State::Active) accumulate();
    m_state = s;
    if (s == State::Active) m_activeClock.start();
    PlaybackThread::instance().setPlaying(s == State::Active);
    publish();
    // The hook stays while paused, so the pause key can resume — and after the last note while
    // its trigger key still holds it, so letting go of the key is heard and lets the note go.
    if ((s == State::Stopped || s == State::Finished) && notesHeld() == 0) KeyListener::instance().uninstall();
    emit stateChanged(s);
}

void Autoplayer::setMode(Mode m) {
    if (m == m_mode) return;
    Edit edit(this);
    if (inSession()) stop();
    m_mode = m;
    // A start scheduled for the mode before doesn't carry over to one that has no scheduling.
    if (scheduled() && !schedulingAllowed()) {
        cancelSchedule();
        emit notice(QStringLiteral("Scheduled start cancelled — %1 starts when you press Start").arg(Preferences::modeName(m)));
    }
    clearAttempt();
    resetStatuses(0, total() - 1);
    m_heard = Heard{};
    Preferences::instance().setPlaybackMode(m);
    emit modeChanged(m);
}

void Autoplayer::accumulate() {
    if (m_activeClock.isValid()) m_activeMs += m_activeClock.elapsed();
    m_activeClock.invalidate();
}

qint64 Autoplayer::elapsedMs() const {
    return m_activeMs + (m_state == State::Active && m_activeClock.isValid() ? m_activeClock.elapsed() : 0);
}

// ------------------------------------------------------------- history
void Autoplayer::beginRecord() {
    m_recording = true;
    m_activeMs = 0;
    m_activeClock.invalidate();
    m_record = PlaybackSession{};
    m_record.sheetId = m_sheetId;
    m_record.sheetName = m_sheetName;
    m_record.started = QDateTime::currentDateTime();
    m_record.total = total();
    m_record.draft = m_draft;
    m_lastNoteUs = -1;
}

// The time since the previous note played, kept with the session; a pause, a jump or a
// restart starts counting again, so only real gaps between notes are kept.
void Autoplayer::noteInterval(qint64 atUs) {
    if (!m_recording) return;
    if (m_lastNoteUs >= 0 && m_record.intervalsMs.size() < PlaybackSession::kMaxIntervals) {
        const qint64 ms = std::max<qint64>(0, (atUs - m_lastNoteUs + 500) / 1000);
        if (ms < 60000) m_record.intervalsMs << int(ms);
    }
    m_lastNoteUs = atUs;
}

void Autoplayer::endRecord() {
    if (!m_recording) return;
    m_recording = false;
    if (m_state == State::Active) accumulate();
    const Preferences& p = Preferences::instance();
    const PlaybackProfile profile = p.activeProfile();
    m_record.ended = QDateTime::currentDateTime();
    m_record.activeMs = m_activeMs;
    m_record.total = total();
    m_record.profileId = profile.id;
    m_record.profileName = profile.name;
    m_record.mode = Preferences::modeName(m_mode);
    m_record.humanizer = m_mode == Mode::Automatic ? HumanizerStore::instance().automatic().name
                         : m_mode == Mode::Natural ? QString()   // you play it: no timing configuration
                                                   : HumanizerStore::instance().manual().name;
    m_record.transpose = p.transpose();
    m_record.octave = p.octave();
    m_record.target = p.targetMode() == Preferences::TargetMode::Window ? p.targetExe() : QStringLiteral("System-wide");
    m_activeMs = 0;
    if (m_record.notesPlayed <= 0) return;   // listened, but nothing was played
    if (!p.historyEnabled()) return;          // Settings › History: not recording new sessions
    PlaybackHistory::instance().add(m_record);
    emit sessionFinished(m_record);
}

void Autoplayer::rememberPosition() {
    if (m_sheetId.isEmpty() || m_draft) return;
    SheetState s = SheetStateStore::instance().get(m_sheetId);
    const int pos = m_position > 0 && m_position < total() ? m_position : 0;
    if (s.lastPosition == pos) return;
    s.lastPosition = pos;
    SheetStateStore::instance().set(m_sheetId, s);
}

int Autoplayer::lastPosition() const {
    if (m_sheetId.isEmpty()) return 0;
    const int p = SheetStateStore::instance().get(m_sheetId).lastPosition;
    return p > 0 && p < total() ? p : 0;
}

// ---------------------------------------------------------------- sheet
void Autoplayer::rebuild() {
    // One parse feeds the playable events, the shifted text the Full view shows and the
    // timing plan, so they can never disagree.
    const SheetEntry* e = m_draft ? nullptr : SheetStore::instance().find(m_sheetId);
    const SheetPlan::Prepared prep = SheetPlan::prepare(m_text, e ? e->timing : QJsonObject{}, m_shift);
    bool statuses = false, loop = false, planned = false;
    {
        Edit edit(this);
        m_sheet = prep.played;
        m_dropped = prep.dropped;
        m_folded = prep.folded;
        m_display = prep.display;
        m_source = prep.source;
        m_sourceIndex = prep.sourceIndex;
        m_engine->made.reset();
        m_position = std::min(m_position, total());
        if (m_status.size() != total()) {
            m_status = QVector<NoteStatus>(total(), NoteStatus::Pending);
            clearAttempt();
            statuses = true;
        }
        if (!hasLoop() && (m_loopFirst >= 0 || m_loopLast >= 0)) {
            m_loopFirst = m_loopLast = -1;
            m_loopOn = false;
            loop = true;
        }
        if (inSession() && total() == 0) stop();
        if (m_planHold > 0) m_planPending = true;   // made once, when released
        else { usePlan(makePlan()); planned = true; }
    }
    if (statuses) emit statusChanged(-1);
    if (loop) emit loopChanged();
    if (planned) emit planChanged();
    emit progressChanged(m_position, total());
}

void Autoplayer::releasePlan() {
    if (m_planHold > 0 && --m_planHold == 0 && m_planPending) {
        m_planPending = false;
        rebuildPlan();
    }
}

void Autoplayer::rebuildPlan() {
    if (m_planHold > 0) { m_planPending = true; return; }   // made once, when released
    const Timing::Plan plan = makePlan();   // (what's playing plays on meanwhile)
    {
        Edit edit(this);
        usePlan(plan);
    }
    emit planChanged();
}

Timing::Plan Autoplayer::makePlan() const {
    SheetPlan::Prepared prep;
    prep.played = m_sheet;
    prep.source = m_source;
    prep.sourceIndex = m_sourceIndex;
    const SheetState st = SheetStateStore::instance().get(m_sheetId);
    DelayProfile manual, automatic;
    if (const DelayProfile* d = DelayStore::instance().find(st.manualDelays)) manual = *d;
    if (const DelayProfile* d = DelayStore::instance().find(st.autoDelays)) automatic = *d;
    Timing::Input in = SheetPlan::input(prep, m_text, manual, automatic, st.labels, m_seed);
    in.sheet = &m_sheet;
    return Timing::resolve(in);
}

// Inside an Edit. A running automatic session follows the new timing from the next note on; the
// wait already under way stretches or shrinks with a new speed.
void Autoplayer::usePlan(const Timing::Plan& plan) {
    const int oldSpeed = m_planSpeed;
    m_planSpeed = Preferences::instance().speedPercent();
    m_original = Preferences::instance().originalTiming();
    m_keyLengths = Preferences::instance().chordKeyLengths();
    m_plan = plan;
    m_engine->made.reset();
    if (m_run == Run::Automatic) {
        const qint64 now = PlaybackThread::nowUs();
        qint64 left = std::max<qint64>(0, m_dueUs - now);
        if (oldSpeed != m_planSpeed) left = left * oldSpeed / m_planSpeed;
        m_dueUs = now + std::min<qint64>(left, m_plan.notes.value(m_position).gapMs * 1000LL);
    }
    if (m_state == State::Paused && m_remainingMs > 0 && oldSpeed != m_planSpeed) m_remainingMs = m_remainingMs * oldSpeed / m_planSpeed;
}

qint64 Autoplayer::estimateMs(const QString& sheetId) const {
    // The loaded sheet: the plan it plays by — exactly what the Autoplayer shows.
    if (!sheetId.isEmpty() && sheetId == m_sheetId && !m_draft) return m_sheet.playable() ? m_plan.totalMs : -1;
    const SheetEntry* e = SheetStore::instance().find(sheetId);
    if (!e) return -1;
    // Another sheet: planned the same way, with the settings in use now.
    const SheetPlan::Prepared prep = SheetPlan::prepare(e->text, e->timing, m_shift);
    if (!prep.played.playable()) return -1;
    const SheetState st = SheetStateStore::instance().get(sheetId);
    DelayProfile manual, automatic;
    if (const DelayProfile* d = DelayStore::instance().find(st.manualDelays)) manual = *d;
    if (const DelayProfile* d = DelayStore::instance().find(st.autoDelays)) automatic = *d;
    Timing::Input in = SheetPlan::input(prep, e->text, manual, automatic, st.labels, m_seed);
    in.sheet = &prep.played;
    return Timing::resolve(in).totalMs;
}

QString Autoplayer::formatEstimate(qint64 ms) {
    if (ms < 0) return {};
    const qint64 s = (ms + 500) / 1000;
    if (s < 60) return QStringLiteral("%1 s").arg(std::max<qint64>(1, s));
    if (s < 3600) return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
}

void Autoplayer::newVariation() {
    m_seed = QRandomGenerator::global()->generate64() | 1;
    rebuildPlan();
}

QStringList Autoplayer::noteIds() const {
    QStringList ids;
    for (const auto& n : m_plan.notes) ids << n.id;
    return ids;
}

bool Autoplayer::loadSheet(const QString& id, QString* error) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e) {
        if (error) *error = QStringLiteral("That sheet no longer exists");
        return false;
    }
    Edit edit(this);
    if (m_state != State::Stopped) stop();
    m_sheetId = e->id;
    m_sheetName = e->name;
    m_text = e->text;
    m_draft = false;
    m_position = 0;
    m_lastPlayed = -1;
    m_loopFirst = m_loopLast = -1;
    m_loopOn = false;
    m_loopCount = 0;
    m_status.clear();
    m_stats = NaturalStats{};
    m_heard = Heard{};
    rebuild();
    Preferences::instance().setLastSheet(m_sheetId);
    SheetStore::instance().markOpened(m_sheetId);
    emit loopChanged();
    emit sheetChanged();
    return true;
}

void Autoplayer::unload() {
    Edit edit(this);
    if (m_state != State::Stopped) stop();
    m_sheetId.clear();
    m_sheetName.clear();
    m_text.clear();
    m_draft = false;
    m_position = 0;
    m_lastPlayed = -1;
    m_loopFirst = m_loopLast = -1;
    m_loopOn = false;
    m_status.clear();
    m_stats = NaturalStats{};
    m_heard = Heard{};
    rebuild();
    emit loopChanged();
    emit sheetChanged();
}

void Autoplayer::setDraft(const QString& name, const QString& text) {
    Edit edit(this);
    if (m_state != State::Stopped) stop();
    m_sheetName = name.simplified().isEmpty() ? QStringLiteral("Untitled sheet") : name.simplified();
    m_text = Notation::sanitize(text); // same rules as every other way a sheet gets in
    const SheetEntry* e = SheetStore::instance().find(m_sheetId);
    m_draft = !e || e->text != m_text || e->name != m_sheetName;
    m_position = 0;
    m_lastPlayed = -1;
    m_status.clear();
    m_stats = NaturalStats{};
    m_heard = Heard{};
    rebuild();
    emit sheetChanged();
}

void Autoplayer::reloadIfCurrent(const QString& id) {
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e || id != m_sheetId || m_draft) return;
    if (e->name == m_sheetName && e->text == m_text) {
        rebuild();   // the timing stored with it may have changed
        return;
    }
    m_sheetName = e->name;
    m_text = e->text;
    rebuild();
    emit sheetChanged();
}

int Autoplayer::eventAt(int textPos) const {
    if (textPos < 0) return -1;
    const auto& ev = m_sheet.events;
    auto it = std::upper_bound(ev.begin(), ev.end(), textPos, [](int pos, const Notation::Event& e) { return pos < e.start; });
    if (it == ev.begin()) return -1;
    --it;
    return textPos < it->start + it->length ? int(it - ev.begin()) : -1;
}

// -------------------------------------------------------------- session
bool Autoplayer::canStart(QString* error) const {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (m_text.trimmed().isEmpty()) return fail(QStringLiteral("Choose or paste a piano sheet first"));
    if (const int errors = m_sheet.errorCount())
        return fail(QStringLiteral("Fix %1 notation error%2 in “%3” first").arg(errors).arg(errors == 1 ? "" : "s", m_sheetName));
    if (m_sheet.events.isEmpty()) return fail(QStringLiteral("“%1” has no playable notes").arg(m_sheetName));
    const Preferences& p = Preferences::instance();
    if (p.targetMode() == Preferences::TargetMode::Window && p.targetExe().isEmpty())
        return fail(QStringLiteral("Choose the window that should receive the notes, or switch to System-wide"));
    return true;
}

bool Autoplayer::start(QString* error) {
    if (m_state == State::Active) return true;
    if (m_state == State::Paused) return resume(error);
    // With a start delay, Start schedules; pressing Start again while it counts down starts now.
    // (Automatic only waits when scheduling is on for it.)
    const int delay = schedulingAllowed() ? Preferences::instance().startDelaySec() : 0;
    if (delay > 0 && !scheduled()) return scheduleStart(delay, error);
    return begin(error, true, 0);
}

bool Autoplayer::startNow(QString* error) {
    if (m_state == State::Active) return true;
    if (m_state == State::Paused) return resume(error);
    return begin(error, true, 0);
}

bool Autoplayer::begin(QString* error, bool countdown, int leadMs) {
    cancelSchedule();
    if (!canStart(error)) return false;
    if (!KeyListener::instance().install()) {
        if (error) *error = QStringLiteral("Couldn't listen for the keyboard");
        return false;
    }
    Edit edit(this);
    ++m_session;
    m_tailUs = 0;
    m_run = Run::None;
    m_finishing = false;
    m_bgAnnounced = false;
    PlaybackThread::instance().post([this] {
        m_engine->bgWindow = 0;
        m_engine->down.clear();
        QMutexLocker lock(&m_engine->mutex);
        m_engine->stats = TimingStats{};
        m_engine->lateSum = 0;
    });
    // A finished sheet starts over; otherwise playback continues from the chosen note.
    if (m_state == State::Finished || m_position >= total()) m_position = 0;
    m_loopsDone = 0;
    m_lastPlayed = -1;
    m_held.clear();
    // Natural: the notes from here on are still to play; from the top, a fresh count.
    clearAttempt();
    m_grouper.clearDown();
    resetStatuses(m_position, total() - 1);
    if (m_position == 0) m_stats = NaturalStats{};
    m_heard = Heard{};
    beginRecord();
    setState(State::Active);
    emit progressChanged(m_position, total());
    if (m_mode == Mode::Automatic) {
        // Started by hand with "the pause key starts playback": wait for that key, no countdown.
        // Hold to play: always wait for the key — notes only play while it's held.
        if (Preferences::instance().holdToRun() || (countdown && Preferences::instance().pauseKeyStarts())) setArmed(true);
        else beginAutomatic(countdown, leadMs);
    }
    return true;
}

void Autoplayer::setArmed(bool on) {
    if (on == m_armed) return;
    m_armed = on;
    emit armedChanged(on);
}

// Scheduling belongs to Automatic (on by default, its toggle beside the controls): a countdown,
// the start delay and Schedule. Manual and Natural start the moment you press Start.
bool Autoplayer::schedulingAllowed() const {
    return m_mode == Mode::Automatic && Preferences::instance().autoScheduling();
}

double Autoplayer::writtenBpm() const {
    QVector<int> gaps;
    for (int i = 1; i < m_plan.notes.size(); ++i)
        if (m_plan.notes[i].baseGapMs > 0) gaps << m_plan.notes[i].baseGapMs;
    if (gaps.isEmpty()) return 0;
    std::sort(gaps.begin(), gaps.end());
    // The most common gap: the median is robust to rests and runs.
    const double beat = gaps[gaps.size() / 2];
    return beat > 0 ? 60000.0 / beat : 0;
}

int Autoplayer::bpm() const {
    const double base = writtenBpm();
    return base > 0 ? int(std::lround(base * Preferences::instance().speedPercent() / 100.0)) : 0;
}

void Autoplayer::setBpm(int bpm) {
    const double base = writtenBpm();
    if (base <= 0 || bpm <= 0) return;
    Preferences::instance().setSpeedPercent(std::clamp(int(std::lround(bpm * 100.0 / base)), Preferences::kSpeedMin, Preferences::kSpeedMax));
}

bool Autoplayer::running() const {
    return m_mode == Mode::Automatic && m_state == State::Active && m_countdown == 0 && !m_armed;
}

void Autoplayer::beginAutomatic(bool countdown, int leadMs) {
    m_remainingMs = -1;
    m_countdown = countdown && Preferences::instance().autoScheduling() ? Preferences::instance().autoCountdownSec() : 0;
    if (m_countdown > 0) {
        emit countdownChanged(m_countdown);
        m_countdownTimer.start();
        return;
    }
    scheduleFrom(m_position, leadMs);
}

bool Autoplayer::scheduleStart(int seconds, QString* error) {
    if (inSession()) {
        if (error) *error = QStringLiteral("Already playing — stop first to schedule a start");
        return false;
    }
    if (!schedulingAllowed()) {
        if (error) *error = m_mode == Mode::Natural ? QStringLiteral("Natural playback isn't scheduled — press Start, then play the sheet yourself")
                          : m_mode == Mode::Manual ? QStringLiteral("Scheduling is for Automatic playback — Manual starts when you press Start")
                                                   : QStringLiteral("Scheduling is off — tick Scheduling beside the Autoplayer's controls to turn it on");
        return false;
    }
    // Zero (or less) is no schedule at all: nothing starts by itself.
    if (seconds <= 0) {
        if (error) *error = QStringLiteral("Choose how long to wait first");
        return false;
    }
    if (!canStart(error)) return false;
    m_scheduleLeft = std::min(seconds, Preferences::kStartDelayMax);
    m_scheduleTimer.start();
    emit scheduleChanged(m_scheduleLeft);
    return true;
}

void Autoplayer::cancelSchedule() {
    if (m_scheduleLeft <= 0 && !m_scheduleTimer.isActive()) return;
    m_scheduleTimer.stop();
    m_scheduleLeft = 0;
    emit scheduleChanged(0);
}

// ---------------------------------------------------------------- queue
QStringList Autoplayer::queue() const { return Preferences::instance().queue(); }

void Autoplayer::enqueue(const QString& sheetId) {
    if (!SheetStore::instance().find(sheetId)) return;
    QStringList q = queue();
    q << sheetId;
    Preferences::instance().setQueue(q);
    emit queueChanged();
}

void Autoplayer::removeFromQueue(int index) {
    QStringList q = queue();
    if (index < 0 || index >= q.size()) return;
    q.removeAt(index);
    Preferences::instance().setQueue(q);
    emit queueChanged();
}

void Autoplayer::moveInQueue(int from, int to) {
    QStringList q = queue();
    if (from < 0 || from >= q.size() || to < 0 || to >= q.size() || from == to) return;
    q.move(from, to);
    Preferences::instance().setQueue(q);
    emit queueChanged();
}

void Autoplayer::clearQueue() {
    if (queue().isEmpty() && m_queuePlayed.isEmpty()) return;
    m_queuePlayed.clear();
    Preferences::instance().setQueue({});
    emit queueChanged();
}

void Autoplayer::rememberQueued() {
    if (m_sheetId.isEmpty() || m_draft) return;
    if (m_queuePlayed.isEmpty() || m_queuePlayed.last() != m_sheetId) m_queuePlayed << m_sheetId;
    while (m_queuePlayed.size() > 200) m_queuePlayed.removeFirst();
}

bool Autoplayer::queueAdvances() const { return Preferences::instance().queueAdvances(); }

void Autoplayer::setQueueAdvances(bool on) {
    if (on == queueAdvances()) return;
    Preferences::instance().setQueueAdvances(on);
    emit queueChanged();
    // Turned back on with a finished sheet and more waiting: on to the next now.
    if (on && m_state == State::Finished && !queue().isEmpty())
        QTimer::singleShot(0, this, [this] { if (m_state == State::Finished && queueAdvances()) advanceFromQueue(); });
}

bool Autoplayer::playPreviousInQueue(QString* error) {
    QString err;
    while (!m_queuePlayed.isEmpty()) {
        const QString id = m_queuePlayed.takeLast();
        if (!SheetStore::instance().find(id)) continue;   // deleted since: the one before it
        // This sheet goes back to the front of the queue, to come again after the previous one.
        QStringList q = queue();
        if (!m_sheetId.isEmpty() && !m_draft && SheetStore::instance().find(m_sheetId)) q.prepend(m_sheetId);
        Preferences::instance().setQueue(q);
        emit queueChanged();
        if (!loadSheet(id, &err)) continue;
        if (begin(&err, true, 0)) return true;
        emit notice(QStringLiteral("Couldn't start “%1”: %2").arg(m_sheetName, err));
        if (error) *error = err;
        return false;
    }
    if (error) *error = err.isEmpty() ? QStringLiteral("Nothing played before this in the queue") : err;
    return false;
}

bool Autoplayer::playNextInQueue(QString* error) {
    QStringList q = queue();
    QString err;
    if (!q.isEmpty()) rememberQueued();
    while (!q.isEmpty()) {
        const QString id = q.takeFirst();
        Preferences::instance().setQueue(q);
        emit queueChanged();
        if (!loadSheet(id, &err)) continue;
        if (begin(&err, true, 0)) return true;
        emit notice(QStringLiteral("Skipped “%1” in the queue: %2").arg(m_sheetName, err));
    }
    if (error) *error = err.isEmpty() ? QStringLiteral("The queue is empty") : err;
    return false;
}

// When a sheet finishes, the next queued one follows without stopping: in Manual the next
// trigger press plays its first note; Automatic carries on after a short pause.
void Autoplayer::advanceFromQueue() {
    if (m_state != State::Finished || !queueAdvances()) return;
    const QString finished = m_sheetName;
    QStringList q = queue();
    if (!q.isEmpty()) rememberQueued();
    while (!q.isEmpty()) {
        const QString id = q.takeFirst();
        Preferences::instance().setQueue(q);
        emit queueChanged();
        QString err;
        if (!loadSheet(id, &err)) continue;
        if (begin(&err, false, kQueueGapMs)) {
            emit notice(QStringLiteral("“%1” finished — now “%2”").arg(finished, m_sheetName));
            return;
        }
        emit notice(QStringLiteral("Skipped “%1” in the queue: %2").arg(m_sheetName, err));
    }
}

// Inside an Edit.
void Autoplayer::cancelPending() {
    m_lastNoteUs = -1;
    ++m_session; // cancels scheduled run notes, chord spreads, repeats and press delays
    m_tailUs = 0;
    m_finishing = false;
    stopRepeat();
    stopHoldPlay();
    PlaybackThread::instance().run([this] { m_engine->silence(); });
    KeySender::instance().flush();
    m_assistTied.clear();   // (released with everything else just now)
}

void Autoplayer::stop() {
    cancelSchedule();
    Edit edit(this);
    m_run = Run::None;
    m_countdownTimer.stop();
    const bool counting = m_countdown > 0;
    m_countdown = 0;
    if (counting) emit countdownChanged(0);
    setArmed(false);
    cancelPending();
    clearAttempt();
    rememberPosition();
    endRecord();
    m_position = 0;
    m_held.clear();
    setState(State::Stopped);
    emit progressChanged(m_position, total());
}

void Autoplayer::pause() {
    // Paused by the target losing focus: pausing now keeps it paused — Auto Resume won't undo it.
    if (m_state == State::Paused && m_interrupted) {
        m_interrupted = false;
        m_resumeWatch.stop();
        emit stateChanged(m_state);
        emit notice(QStringLiteral("Staying paused — press Resume to play on"));
        return;
    }
    if (m_state != State::Active) return;
    Edit edit(this);
    if (m_state != State::Active) return;   // (a note played just now ended the sheet)
    if (m_finishing) {   // only the last note was still sounding: the sheet is done
        cancelPending();
        finishSheet();
        return;
    }
    if (m_mode == Mode::Automatic) {
        m_remainingMs = m_run == Run::Automatic ? std::max<qint64>(0, (m_dueUs - PlaybackThread::nowUs() + 500) / 1000) : -1;
        m_run = Run::None;
        m_countdownTimer.stop();
    }
    cancelPending();
    clearAttempt();
    m_held.clear();
    setState(State::Paused);   // trigger keys reach the game normally; the pause key resumes
}

bool Autoplayer::resume(QString* error) {
    if (m_state != State::Paused) return m_state == State::Active;
    if (!KeyListener::instance().install()) {
        if (error) *error = QStringLiteral("Couldn't listen for the keyboard");
        return false;
    }
    Edit edit(this);
    m_held.clear();
    setState(State::Active);
    if (m_mode == Mode::Automatic) {
        if (m_countdown > 0) { m_countdownTimer.start(); return true; }
        if (m_armed) return true;   // still waiting for the pause key
        // Hold to play: carrying on waits for the key to be held again.
        if (Preferences::instance().holdToRun()) { setArmed(true); return true; }
        scheduleFrom(m_position, int(std::max<qint64>(150, m_remainingMs >= 0 ? m_remainingMs : kLeadInMs)));
    }
    return true;
}

void Autoplayer::restart() {
    Edit edit(this);
    // A finished sheet plays again from the top.
    if (m_state == State::Finished) {
        m_position = 0;
        m_lastPlayed = -1;
        setState(State::Stopped);
        emit progressChanged(m_position, total());
        start();
        return;
    }
    cancelPending();   // releases held keys and ends any repeating, so nothing carries over
    m_position = loopEnabled() ? m_loopFirst : 0;
    m_lastPlayed = -1;
    m_loopsDone = 0;
    m_held.clear();
    clearAttempt();
    resetStatuses(m_position, total() - 1);
    emit progressChanged(m_position, total());
    // Automatic goes straight on from the top: no countdown, no lead-in.
    if (running()) scheduleFrom(m_position, kRestartMs);
}

bool Autoplayer::seek(int index) {
    if (index < 0 || index >= total()) return false;
    Edit edit(this);
    cancelPending();   // anything still sounding from the old position must not continue
    m_position = index;
    // Natural: from the chosen note on, the notes are still to play.
    clearAttempt();
    resetStatuses(index, total() - 1);
    if (m_state == State::Finished) setState(State::Stopped);
    emit progressChanged(m_position, total());
    // Automatic playback carries on from the chosen note, without starting over.
    if (running()) scheduleFrom(index, kLeadInMs);
    return true;
}

void Autoplayer::stepBack() {
    if (total() == 0) return;
    seek(std::max(0, m_position - 1));
}

void Autoplayer::previousNote() {
    if (total() == 0) return;
    Edit edit(this);
    if (!Preferences::instance().previousPlays() || m_state != State::Active || m_mode == Mode::Natural
        || (m_mode == Mode::Automatic && !running())) {
        stepBack();
        return;
    }
    // The current note is the one just played; previous is the one before it.
    const int current = m_lastPlayed >= 0 && m_lastPlayed == m_position - 1 ? m_lastPlayed : std::min(m_position, total() - 1);
    if (current <= 0 && m_lastPlayed < 0) { seek(0); return; }   // nothing before the first note
    const int target = std::max(0, current - 1);
    cancelPending();   // whatever is still sounding stops first
    if (m_mode == Mode::Automatic) {
        // Back to it, play it now, and carry on from there.
        scheduleFrom(target, 0);
        emit progressChanged(m_position, total());
        return;
    }
    perform(target, 0);
    m_lastPlayed = target;
    m_position = target + 1;
    if (m_recording) ++m_record.notesPlayed;
    emit progressChanged(m_position, total());
    afterPlayed();
}

// ---------------------------------------------------------------- loop
void Autoplayer::setLoop(int first, int last) {
    if (total() == 0) return;
    Edit edit(this);
    if (first > last) std::swap(first, last);
    first = std::clamp(first, 0, total() - 1);
    last = std::clamp(last, 0, total() - 1);
    if (first == m_loopFirst && last == m_loopLast && m_loopOn) return;
    m_loopFirst = first;
    m_loopLast = last;
    m_loopOn = true;
    m_loopsDone = 0;
    emit loopChanged();
}

void Autoplayer::setLoopStart(int index) {
    if (total() == 0) return;
    setLoop(index, hasLoop() ? std::max(m_loopLast, index) : total() - 1);
}

void Autoplayer::setLoopEnd(int index) {
    if (total() == 0) return;
    setLoop(hasLoop() ? std::min(m_loopFirst, index) : 0, index);
}

void Autoplayer::setLoopEnabled(bool on) {
    Edit edit(this);
    if (on && !hasLoop()) {
        if (total() == 0) return;
        setLoop(std::min(m_position, total() - 1), total() - 1);   // from the next note to the end
        return;
    }
    if (on == m_loopOn) return;
    m_loopOn = on;
    m_loopsDone = 0;
    emit loopChanged();
}

void Autoplayer::setLoopCount(int count) {
    Edit edit(this);
    count = std::clamp(count, 0, 999);
    if (count == m_loopCount) return;
    m_loopCount = count;
    m_loopsDone = 0;
    emit loopChanged();
}

void Autoplayer::clearLoop() {
    Edit edit(this);
    if (m_loopFirst < 0 && !m_loopOn) return;
    m_loopFirst = m_loopLast = -1;
    m_loopOn = false;
    m_loopsDone = 0;
    emit loopChanged();
}

// ---------------------------------------------------------------- input
void Autoplayer::onPressed(quint32 vk, bool repeat, quint32 mods, qint64 at) {
    drain();   // the notes played before it
    // A trigger key whose note the playback thread played the moment it went down.
    if (!repeat)
        if (const auto it = m_playedAtOnce.find(vk); it != m_playedAtOnce.end()) {
            if (--it.value() <= 0) m_playedAtOnce.erase(it);
            m_held.insert(vk);
            const Preferences& p = Preferences::instance();
            if (m_state == State::Active && p.repeatsOnHold(vk)) startHold(vk, p.keyRepeater().hold == KeyRepeater::Hold::SameNote, at);
            return;
        }
    // One that stopped the notes: what it does is decided before they may go on.
    if (m_engine->frozen) { Edit edit(this); keyPressed(vk, repeat, mods, at); }
    else keyPressed(vk, repeat, mods, at);
}

void Autoplayer::keyPressed(quint32 vk, bool repeat, quint32 mods, qint64 at) {
    if (!inSession()) { sendOn(vk); return; }   // a key held back just as the session ended
    const Preferences& p = Preferences::instance();
    const bool pauseKey = p.isBound(Action::Pause, vk);
    const bool trigger = p.isTrigger(vk), restartKey = p.isRestart(vk);
    const bool repeatKey = p.isBound(Action::Repeat, vk), previousKey = p.isBound(Action::Previous, vk);
    if (!pauseKey && !trigger && !restartKey && !repeatKey && !previousKey) {
        // Your own keys: Natural playing, or Manual listening to any keys.
        const bool counted = !repeat && m_state == State::Active && listensToKeys() && targetFocused() && notePress(vk, mods, at);
        if (!counted && !repeat) sendOn(vk);   // held back, but nothing will judge it: it plays as pressed
        return;
    }
    // Holding a key must not skip notes: only a fresh press counts.
    if (repeat || m_held.contains(vk)) return;
    m_held.insert(vk);
    if (!targetFocused()) {
        if (!trigger || m_state != State::Active || m_mode != Mode::Manual) return;
        if (Windows::foregroundIsSelf() && typingHere && typingHere()) return;   // typing in shhh: not a missed note
        emit notice(Windows::foregroundIsSelf()
                        ? QStringLiteral("Switch to your piano game, then press %1").arg(Keys::name(vk))
                        : QStringLiteral("Ignored — %1 isn't the focused window").arg(p.targetExe()));
        return;
    }
    if (pauseKey && m_mode == Mode::Automatic && p.holdToRun()) {
        // Hold to play: the key down plays (from where it stopped); letting go stops (onReleased).
        if (m_state == State::Paused && !resume()) return;
        if (m_state == State::Active && m_armed) {
            setArmed(false);
            const int lead = m_remainingMs > 0 ? int(m_remainingMs) : 0;
            m_remainingMs = -1;
            scheduleFrom(m_position, lead);
            emit notice(QStringLiteral("Playing from note %1 while %2 is held").arg(m_position + 1).arg(Keys::name(vk)));
        }
        return;
    }
    if (pauseKey && m_mode == Mode::Manual && p.manualHoldToPlay()) {
        // Hold to play (Manual): the key down plays on from the next note, in the notes' own
        // time; letting go stops (onReleased). The pause key doesn't pause here — Pause does.
        if (m_state == State::Paused && !resume()) return;
        if (m_state != State::Active) return;
        if (m_position >= total()) { emit notice(QStringLiteral("Played to the end — Restart to play it again")); return; }
        startHoldPlay(vk);
        return;
    }
    if (pauseKey) {
        if (m_state == State::Active && m_armed) {
            // The pause key begins armed Automatic playback, at once.
            setArmed(false);
            m_remainingMs = -1;
            scheduleFrom(m_position, 0);
            emit notice(QStringLiteral("Playing from note %1").arg(m_position + 1));
            return;
        }
        if (m_state == State::Active) { pause(); emit notice(QStringLiteral("Paused at note %1").arg(m_position + 1)); }
        else if (resume()) emit notice(m_armed ? QStringLiteral("Ready — press %1 again to start").arg(Keys::name(vk))
                                               : QStringLiteral("Playing again from note %1").arg(m_position + 1));
        return;
    }
    if (m_state != State::Active) return;
    if (restartKey) {
        restart();
        emit notice(loopEnabled() ? QStringLiteral("Back to the start of the loop")
                                  : QStringLiteral("Back to the start of “%1”").arg(m_sheetName));
        return;
    }
    if (previousKey) { previousNote(); return; }
    if (m_mode == Mode::Natural) {
        // The trigger key passes over the note you're on; the repeat key is left to the game.
        if (trigger) {
            QString why;
            if (skip(&why)) emit notice(QStringLiteral("Skipped note %1").arg(m_position));
            else if (!why.isEmpty()) emit notice(why);
        }
        return;
    }
    if (m_mode == Mode::Automatic) {
        // Pressing a trigger key again ends Automatic playback; the repeat key is left to the game.
        if (trigger) {
            stop();
            emit notice(QStringLiteral("Stopped — %1 ends Automatic playback").arg(Keys::name(vk)));
        }
        return;
    }
    if (trigger) {
        // Holding the trigger holds the note: that takes priority over repeating when held.
        // Holding the trigger holds the note — unless the Key Repeater makes this key repeat
        // when held, which you turned on for it.
        if (p.holdNote() && !p.repeatsOnHold(vk)) {
            playNext(vk);
            return;
        }
        advance();
        if (p.repeatsOnHold(vk)) startHold(vk, p.keyRepeater().hold == KeyRepeater::Hold::SameNote, at);
    } else if (repeatKey) {
        if (m_lastPlayed < 0) { emit notice(QStringLiteral("Play a note first; the repeat key strikes it again")); return; }
        repeatCurrent();
        const KeyRepeater& r = p.keyRepeater();
        if (r.enabled && r.bracket) startHold(vk, true, at);
    }
}

// Key Repeater: while the key stays down, after the pause before repeating, at its interval.
void Autoplayer::startHold(quint32 vk, bool sameNote, qint64 at) {
    const KeyRepeater& r = Preferences::instance().keyRepeater();
    Edit edit(this);
    if (m_state != State::Active || m_holdPlayKey) return;
    m_holdKey = vk;
    m_run = sameNote ? Run::RepeatSame : Run::RepeatNext;
    m_dueUs = (at + std::max(1, r.initialDelayMs)) * 1000;
    m_runUntilUs = r.maxDurationMs > 0 ? (at + r.maxDurationMs) * 1000 : 0;
}

void Autoplayer::onReleased(quint32 vk) {
    drain();
    if (m_engine->frozen) { Edit edit(this); keyReleased(vk); }
    else keyReleased(vk);
}

void Autoplayer::keyReleased(quint32 vk) {
    m_held.remove(vk);
    m_grouper.release(vk);   // pressed again, it counts again
    // Note Assist's held-back keys: one already judged is done with; one not yet judged is
    // remembered as a tap; one sent on comes up now.
    if (auto it = m_heldBack.find(vk); it != m_heldBack.end()) {
        if (it->judged) m_heldBack.erase(it);
        else it->heldMs = int(std::max<qint64>(0, KeyListener::nowMs() - it->downAt));
    }
    if (auto it = m_replayed.find(vk); it != m_replayed.end()) {
        KeySender::instance().releaseHeld(it.value());
        m_replayed.erase(it);
    }
    if (auto it = m_assistTied.find(vk); it != m_assistTied.end()) {
        for (const quint64 gen : it.value()) KeySender::instance().releaseHeld(gen);
        m_assistTied.erase(it);
    }
    // Hold to play: letting go of the key stops the notes at once; holding it again carries on.
    const Preferences& p = Preferences::instance();
    if (m_mode == Mode::Automatic && p.holdToRun() && p.isBound(Action::Pause, vk) && m_state == State::Active && !m_armed
        && m_countdown == 0) {
        const bool last = m_finishing;
        pause();
        if (!last && m_state == State::Paused)
            emit notice(QStringLiteral("Stopped at note %1 — hold %2 to carry on").arg(m_position + 1).arg(Keys::name(vk)));
    }
    if (vk == m_holdKey) stopRepeat();
    if (vk == m_holdPlayKey && m_holdPlayKey) {
        stopHoldPlay();
        if (m_state == State::Active && m_mode == Mode::Manual && m_position < total())
            emit notice(QStringLiteral("Stopped at note %1 — hold %2 to play on").arg(m_position + 1).arg(Keys::name(vk)));
    }
    releaseNote(vk);
}

// ------------------------------------------------- hold to play (Manual)
void Autoplayer::startHoldPlay(quint32 vk) {
    Edit edit(this);
    stopRepeat();
    m_holdPlayKey = vk;
    m_run = Run::HoldPlay;
    m_dueUs = PlaybackThread::nowUs();
    m_runUntilUs = 0;
    emit notice(QStringLiteral("Playing on from note %1 while %2 is held").arg(m_position + 1).arg(Keys::name(vk)));
    emit holdPlayChanged(true);
}

void Autoplayer::stopHoldPlay() {
    if (!m_holdPlayKey) return;
    Edit edit(this);
    if (m_run == Run::HoldPlay) m_run = Run::None;
    m_holdPlayKey = 0;
    emit holdPlayChanged(false);
}

// The trigger key that held a note came up (the playback thread let the note go already, when it
// heard the key itself).
void Autoplayer::releaseNote(quint32 vk) {
    PlaybackThread::instance().run([this, vk] {
        m_engine->down.remove(vk);
        m_engine->letGo(vk);
    });
    KeySender::instance().flush();
    // The sheet ended while the key was held: now nothing is left to listen for.
    if (notesHeld() == 0 && (m_state == State::Finished || m_state == State::Stopped)) KeyListener::instance().uninstall();
}

void Autoplayer::stopRepeat() {
    if (!m_holdKey) return;
    Edit edit(this);
    if (m_run == Run::RepeatNext || m_run == Run::RepeatSame) m_run = Run::None;
    m_holdKey = 0;
}

void Autoplayer::repeatCurrent() {
    if (m_state != State::Active || m_mode == Mode::Natural || m_lastPlayed < 0 || m_lastPlayed >= total()) return;
    perform(m_lastPlayed, 0);
}

void Autoplayer::advance() { playNext(0); }

void Autoplayer::playNext(quint32 holdVk) {
    // Only Manual plays a note for a press: Automatic plays on its own, Natural never plays.
    if (m_mode != Mode::Manual || m_state != State::Active) return;
    Edit edit(this);
    if (m_state != State::Active || m_position >= total()) return;
    const int i = m_position;
    const qint64 now = PlaybackThread::nowUs();
    perform(i, m_plan.notes[i].manual.pressMs, holdVk);
    noteInterval(now);
    m_lastPlayed = i;
    ++m_position;
    if (m_recording) {
        ++m_record.notesPlayed;
        m_record.furthest = std::max(m_record.furthest, m_position);
        if (m_position >= total()) m_record.completed = true;
    }
    emit progressChanged(m_position, total());
    afterPlayed();
}

void Autoplayer::afterPlayed() {
    if (loopEnabled() && m_position == m_loopLast + 1 && (m_loopCount == 0 || m_loopsDone < m_loopCount - 1)) {
        ++m_loopsDone;
        m_position = m_loopFirst;
        if (m_mode == Mode::Natural) { publish(); resetStatuses(m_loopFirst, m_loopLast); }
        if (m_recording) { ++m_record.loops; m_record.sectionLoop = true; }
        emit progressChanged(m_position, total());
        emit notice(m_loopCount ? QStringLiteral("Looping notes %1–%2 (%3 of %4)").arg(m_loopFirst + 1).arg(m_loopLast + 1)
                                      .arg(m_loopsDone + 1).arg(m_loopCount)
                                : QStringLiteral("Looping notes %1–%2").arg(m_loopFirst + 1).arg(m_loopLast + 1));
        return;
    }
    if (m_position >= total()) {
        if (Preferences::instance().loop()) {
            m_position = 0;
            if (m_mode == Mode::Natural) { publish(); resetStatuses(0, total() - 1); }
            if (m_recording) ++m_record.loops;
            emit progressChanged(m_position, total());
            emit notice(QStringLiteral("Looping “%1” from the start").arg(m_sheetName));
        } else {
            if (m_run == Run::Automatic) m_run = Run::None;
            m_position = total();
            // Humanized chords and runs press their keys over time: the sheet only finishes
            // once every key of the last notes has been pressed.
            const qint64 left = (m_tailUs - PlaybackThread::nowUs() + 999) / 1000;
            if (left <= 0) { finishSheet(); return; }
            m_finishing = true;
            const quint64 session = m_session;
            QTimer::singleShot(int(left) + 5, Qt::PreciseTimer, this, [this, session] {
                if (session == m_session && m_finishing && m_state == State::Active) finishSheet();
            });
        }
    }
}

void Autoplayer::finishSheet() {
    Edit edit(this);
    m_finishing = false;
    stopHoldPlay();   // (a key still held plays nothing more: the sheet is over)
    stopRepeat();
    m_run = Run::None;
    endRecord();
    m_position = total();
    rememberPosition();
    setState(State::Finished);
    emit sheetCompleted();
    if (!queue().isEmpty()) {
        if (!queueAdvances()) emit notice(QStringLiteral("Finished — the queue waits (%1 up next): press Next to go on").arg(queue().size()));
        else QTimer::singleShot(0, this, [this] { if (m_state == State::Finished) advanceFromQueue(); });
    }
}

void Autoplayer::perform(int index, int extraDelayMs, quint32 holdVk) {
    makeTakes();
    const auto notes = m_engine->made;
    if (index < 0 || index >= notes->size()) return;
    const Engine::Take& take = notes->at(index).manual;
    const bool keyHeld = holdVk && m_held.contains(holdVk);
    PlaybackThread::instance().run([&] {
        if (keyHeld) m_engine->down.insert(holdVk);
        KeySender::instance().setBackgroundWindow(0);
        m_tailUs = std::max(m_tailUs, m_engine->play(take, PlaybackThread::nowUs(), extraDelayMs, holdVk));
    });
    KeySender::instance().flush();
    signalNote(index, extraDelayMs, take.lengthMs);
}

// ------------------------------------------------------------ automatic
void Autoplayer::scheduleFrom(int index, int delayMs) {
    Edit edit(this);
    m_position = index;
    m_run = Run::Automatic;
    m_runUntilUs = 0;
    m_dueUs = PlaybackThread::nowUs() + std::max(0, delayMs) * 1000LL;
}

// ------------------------------------------------------ natural input
bool Autoplayer::anyKeysActive() const {
    return m_mode == Mode::Manual && Preferences::instance().anyKeys().enabled;
}

bool Autoplayer::listensToKeys() const { return m_mode == Mode::Natural || anyKeysActive(); }

// The keys playing with any keys listens to: never one bound to an action, never a modifier.
bool Autoplayer::anyKeyListened(quint32 vk) {
    const Preferences& p = Preferences::instance();
    if (p.isAnyBound(vk) || Keys::isModifier(vk)) return false;
    const AnyKeyInput& a = p.anyKeys();
    switch (a.keys) {
    case AnyKeyInput::KeySet::Piano: return Keys::isNoteKey(vk);
    case AnyKeyInput::KeySet::Letters: return vk >= 'A' && vk <= 'Z';
    case AnyKeyInput::KeySet::Custom: {
        const QChar c = NaturalInput::keyFor(vk, false);
        return !c.isNull() && a.custom.contains(c.toLower());
    }
    }
    return false;
}

bool Autoplayer::notePress(quint32 vk, quint32 mods, qint64 at) {
    // Shortcuts (Ctrl, Alt, Windows) are left alone.
    if (mods & (NaturalInput::Ctrl | NaturalInput::Alt | NaturalInput::Win)) return false;
    NaturalInput::Press press{vk, {}, at};
    if (m_mode == Mode::Natural) {
        press.key = NaturalInput::keyFor(vk, mods & NaturalInput::Shift);
        if (press.key.isNull() || !Notation::isNote(press.key)) return false;   // not a piano key: not playing
        m_grouper.windowMs = Preferences::instance().naturalMode().chordWindowMs;
    } else {
        if (!anyKeyListened(vk)) return false;
        press.key = NaturalInput::keyFor(vk, false);
        m_grouper.windowMs = Preferences::instance().anyKeys().chordWindowMs;
        m_held.insert(vk);   // holding it can hold the note it plays (released in onReleased)
    }
    m_grouper.press(press);
    armGroupTimer();
    return true;
}

void Autoplayer::armGroupTimer() {
    const qint64 due = m_grouper.deadline();
    if (due < 0) { m_groupTimer.stop(); return; }
    m_groupTimer.start(int(std::max<qint64>(0, due - KeyListener::nowMs())) + 1);
}

void Autoplayer::clearAttempt() {
    dropHeldBack();
    m_grouper.reset();
    m_groupTimer.stop();
    m_have.clear();
    m_stepWrong = false;
    m_step = 0;
    m_eventStatus = NoteStatus::Pending;
    if (m_mode == Mode::Natural) publish();
}

void Autoplayer::resetStatuses(int from, int to) {
    if (m_status.size() != total()) m_status = QVector<NoteStatus>(total(), NoteStatus::Pending);
    from = std::max(0, from);
    to = std::min(int(m_status.size()) - 1, to);
    bool changed = false;
    for (int i = from; i <= to; ++i) {
        changed |= m_status[i] != NoteStatus::Pending;
        m_status[i] = NoteStatus::Pending;
    }
    if (changed) emit statusChanged(-1);
}

Autoplayer::NoteStatus Autoplayer::noteStatus(int index) const {
    if (index < 0 || index >= m_status.size()) return NoteStatus::Pending;
    // The note you're on: wrong after a wrong attempt, until it's right.
    if (index == m_position && inSession() && m_mode == Mode::Natural) return m_stepWrong ? NoteStatus::Wrong : NoteStatus::Pending;
    return m_status[index];
}

void Autoplayer::setHeard(const Heard& h) {
    m_heard = h;
    emit heard(m_heard);
}

QString Autoplayer::expectedKeys(int ahead) const {
    int e = m_position, step = m_step;
    for (int k = 0; k < ahead; ++k) {
        if (e >= total()) return {};
        if (++step >= m_sheet.events[e].steps.size()) { ++e; step = 0; }
    }
    if (e < 0 || e >= total()) return {};
    const Notation::Event& ev = m_sheet.events[e];
    return step < ev.steps.size() ? ev.steps[step].keys : QString();
}

int Autoplayer::expectedCount() const {
    if (m_position < 0 || m_position >= total() || m_sheet.events[m_position].steps.isEmpty()) return 1;
    QString unique;
    for (const QChar c : m_sheet.events[m_position].steps.first().keys) if (!unique.contains(c)) unique += c;
    return std::max(1, int(unique.size()));
}

void Autoplayer::attempt(const QVector<NaturalInput::Press>& keys) {
    if (m_state != State::Active || keys.isEmpty() || m_position >= total()) { settleHeldBack(keys, false); return; }
    if (m_mode == Mode::Natural) {
        m_attemptAssisted = false;
        naturalAttempt(keys);
        settleHeldBack(keys, m_attemptAssisted);
    } else if (anyKeysActive()) anyKeyAttempt(keys);
}

// Would Note Assist put this key right for the note you're on? The same rules it judges by: it
// helps with this kind of note, and the key will be played for — every key, when your right
// keys don't play themselves; a right key in the wrong case, when either case counts (the
// sheet's case plays instead); a wrong key within the tolerance of a key of the note not played
// yet (any wrong key, with Any wrong key). A key of the next notes goes through: you may be
// playing ahead.
bool Autoplayer::assistHolds(QChar key) const {
    const NaturalMode& nm = Preferences::instance().naturalMode();
    if (!nm.assist.enabled) return false;
    const QString expected = expectedKeys();
    QString unique;
    for (const QChar c : expected) if (!unique.contains(c)) unique += c;
    if (unique.isEmpty()) return false;
    if (unique.size() > 1 ? nm.assist.scope == NaturalMode::Assist::Notes : nm.assist.scope == NaturalMode::Assist::Chords) return false;
    if (!nm.assist.ownKeys) return true;                                   // Note Assist plays every note
    for (const QChar e : unique) if (key == e) return false;                // the right key: it plays as you press it
    if (nm.ignoreCase)
        for (const QChar e : unique)
            if (NaturalInput::same(key, e, true)) return !m_have.contains(e);   // right, in the wrong case: the sheet's case plays
    // Always the right note: every other key is held — a key of the next notes too (played
    // ahead in full it goes on as you played it; otherwise it's put right like any wrong key).
    if (nm.assist.enforce) return true;
    if (!nm.assist.missed) return false;
    for (int k = 1; k <= nm.followAhead; ++k) {
        const QString next = expectedKeys(k);
        if (next.isEmpty()) break;
        for (const QChar c : next) if (NaturalInput::same(key, c, nm.ignoreCase)) return false;
    }
    const int reach = nm.assist.anyKey ? Notation::keyCount() : nm.assist.tolerance;
    if (reach <= 0) return false;
    for (const QChar e : unique) {
        if (m_have.contains(e)) continue;
        const int d = NaturalInput::distance(key, e);
        if (d >= 1 && d <= reach) return true;
    }
    return false;
}

void Autoplayer::playInPlaceOf(const QString& keys, quint32 vk) {
    if (keys.isEmpty()) return;
    const Preferences& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    const auto it = m_heldBack.constFind(vk);
    if (prefs.instantPress()) { sender.press(keys, kInstantMs); return; }
    if (it != m_heldBack.constEnd() && it->heldMs < 0) {
        // Your key is still down: the right one stays down with it, until you let go.
        if (const auto old = m_replayed.constFind(vk); old != m_replayed.constEnd()) sender.releaseHeld(old.value());
        quint64 gen = 0;
        if (sender.press(keys, -1, &gen) > 0) { m_replayed.insert(vk, gen); tie(vk, gen); }
        return;
    }
    // A tap, already over: as long as your tap was.
    sender.press(keys, it != m_heldBack.constEnd() ? std::max(kInstantMs, it->heldMs) : prefs.holdMs());
}

void Autoplayer::playWith(const QString& keys, const QVector<NaturalInput::Press>& attempt) {
    if (keys.isEmpty()) return;
    const Preferences& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    if (!prefs.instantPress())
        for (const NaturalInput::Press& press : attempt) {
            if (!m_grouper.isDown(press.vk)) continue;
            // Held with a key of yours that's still down: they come up together.
            quint64 gen = 0;
            if (sender.press(keys, -1, &gen) > 0) {
                if (m_heldBack.contains(press.vk)) {
                    if (const auto old = m_replayed.constFind(press.vk); old != m_replayed.constEnd()) m_assistTied[press.vk] << old.value();
                    m_replayed.insert(press.vk, gen);
                } else {
                    m_assistTied[press.vk] << gen;
                }
                tie(press.vk, gen);
            }
            return;
        }
    sender.press(keys, prefs.instantPress() ? kInstantMs : prefs.holdMs());
}

void Autoplayer::settleHeldBack(const QVector<NaturalInput::Press>& keys, bool assisted) {
    for (const NaturalInput::Press& press : keys) {
        auto it = m_heldBack.find(press.vk);
        if (it == m_heldBack.end() || it->judged) continue;
        if (assisted) {
            // Put right by Note Assist: the wrong key never reaches the game.
            if (it->heldMs >= 0) m_heldBack.erase(it);
            else it->judged = true;   // its release stays out too
            continue;
        }
        sendOn(press.vk);
    }
}

// A held-back key Note Assist didn't put right reaches the game after all, as you played it: a
// tap as long as your tap, a key still down held until you let go of it.
void Autoplayer::sendOn(quint32 vk) {
    const auto it = m_heldBack.find(vk);
    if (it == m_heldBack.end()) return;
    const QString key(it->key);
    if (it->heldMs >= 0) {
        KeySender::instance().press(key, std::max(kInstantMs, it->heldMs));
    } else {
        quint64 gen = 0;
        if (KeySender::instance().press(key, -1, &gen) > 0) { m_replayed.insert(vk, gen); tie(vk, gen); }
    }
    m_heldBack.erase(it);
}

// The attempt is dropped (another note, a restart, the end): keys not judged yet are sent on —
// nothing you played is lost; those already put right stay out until you let go of them.
void Autoplayer::dropHeldBack() {
    const QList<quint32> pending = m_heldBack.keys();
    for (quint32 vk : pending) {
        const HeldBack h = m_heldBack.value(vk);
        if (h.judged) continue;
        if (h.ignorable) keepBack(vk);   // ignoring wrong notes: never played
        else sendOn(vk);
    }
}

// Playing with any keys: a press of one or more keys together plays the next note.
void Autoplayer::anyKeyAttempt(const QVector<NaturalInput::Press>& keys) {
    const Preferences& p = Preferences::instance();
    Heard h;
    h.index = m_position;
    h.count = int(keys.size());
    h.expected = m_sheet.events[m_position].display();
    QStringList names;
    for (const auto& k : keys) names << Keys::name(k.vk);
    h.pressed = names.join(' ');
    const int need = expectedCount();
    if (h.count < need && p.anyKeys().needAll) {
        h.kind = Heard::Ignored;
        setHeard(h);
        emit notice(QStringLiteral("%1 of %2 keys — press %2 together to play %3").arg(h.count).arg(need).arg(h.expected));
        return;
    }
    h.kind = Heard::Played;
    setHeard(h);
    // Holding the first key holds the note (as holding the trigger does).
    const quint32 holdVk = keys.first().vk;
    playNext(p.holdNote() && m_held.contains(holdVk) ? holdVk : 0);
}

// Every reason a key waits for its attempt to be judged (see assistHolds): Note Assist; the
// right key in the wrong case when the sheet's case is forced (of this note, or of the next
// ones when playing ahead); and, ignoring wrong notes, every key that isn't exactly the note's —
// a wrong one is then dropped, a key of the next notes played in full goes on.
bool Autoplayer::holdsBack(QChar key) const {
    if (assistHolds(key)) return true;
    const NaturalMode& nm = Preferences::instance().naturalMode();
    if (!nm.forceCase && !nm.ignoreWrong) return false;
    const QString expected = expectedKeys();
    if (expected.isEmpty() || expected.contains(key)) return false;   // exactly right: it plays as you press it
    auto twinIn = [key](const QString& keys) {
        for (const QChar e : keys) if (e != key && NaturalInput::same(e, key, true)) return true;
        return false;
    };
    if (nm.forceCase) {
        if (twinIn(expected)) return true;
        for (int k = 1; k <= nm.followAhead; ++k) {
            const QString next = expectedKeys(k);
            if (next.isEmpty()) break;
            if (!next.contains(key) && twinIn(next)) return true;
        }
    }
    if (nm.ignoreWrong) {
        if (nm.ignoreCase && !nm.forceCase && twinIn(expected)) return false;   // either case counts: it's right, as pressed
        return true;
    }
    return false;
}

void Autoplayer::keepBack(quint32 vk) {
    auto it = m_heldBack.find(vk);
    if (it == m_heldBack.end()) return;
    if (it->heldMs >= 0) m_heldBack.erase(it);
    else it->judged = true;   // its release stays out too
}

QString Autoplayer::fixCase(const QVector<NaturalInput::Press>& keys, const QString& expected, const QString& among) {
    QString played;
    if (!targetFocused()) return played;
    for (const auto& k : keys) {
        if (!m_heldBack.contains(k.vk) || m_heldBack.value(k.vk).judged || expected.contains(k.key)) continue;
        for (const QChar e : among)
            if (e != k.key && NaturalInput::same(e, k.key, true) && !played.contains(e)) {
                playInPlaceOf(QString(e), k.vk);
                keepBack(k.vk);
                played += e;
                break;
            }
    }
    return played;
}

// Ignoring wrong notes: what you pressed doesn't count, and nothing of it reaches the game.
void Autoplayer::ignoredAttempt(const QVector<NaturalInput::Press>& keys, const QString& expected) {
    QString pressed;
    for (const auto& k : keys) {
        if (!pressed.contains(k.key)) pressed += k.key;
        keepBack(k.vk);
    }
    Heard h;
    h.kind = Heard::Ignored;
    h.index = m_position;
    h.count = int(keys.size());
    h.pressed = pressed;
    h.expected = expected;
    setHeard(h);
}

// Natural: an attempt at the note you're on — right, part of a chord, nearly right (Note
// Assist), one of the next notes (you skipped ahead), or wrong.
void Autoplayer::naturalAttempt(const QVector<NaturalInput::Press>& attemptKeys) {
    const Preferences& prefs = Preferences::instance();
    const NaturalMode& nm = prefs.naturalMode();
    const bool anyCase = nm.anyCaseMatches();
    const QString expected = expectedKeys();
    if (expected.isEmpty()) return;
    const int index = m_position;
    auto fits = [anyCase](QChar key, const QString& keys) {
        for (const QChar e : keys) if (NaturalInput::same(key, e, anyCase)) return true;
        return false;
    };
    // Note Assist helps with this note: it puts wrong keys right, so they aren't ignored first.
    QString unique;
    for (const QChar c : expected) if (!unique.contains(c)) unique += c;
    const bool assistCovers = nm.assist.enabled && (unique.size() > 1 ? nm.assist.scope != NaturalMode::Assist::Notes
                                                                      : nm.assist.scope != NaturalMode::Assist::Chords);
    const bool ignoring = nm.ignoreWrong && !assistCovers;
    // Ignoring wrong notes: keys that are neither this note's nor the next notes' are dropped
    // before anything else — they never play and never count.
    QVector<NaturalInput::Press> keys = attemptKeys;
    if (ignoring) {
        QVector<NaturalInput::Press> kept, dropped;
        for (const auto& k : attemptKeys) {
            bool ok = fits(k.key, expected);
            for (int a = 1; a <= nm.followAhead && !ok; ++a) {
                const QString next = expectedKeys(a);
                if (next.isEmpty()) break;
                ok = fits(k.key, next);
            }
            (ok ? kept : dropped) << k;
        }
        if (kept.isEmpty()) { ignoredAttempt(attemptKeys, expected); return; }
        for (const auto& k : dropped) keepBack(k.vk);
        keys = kept;
    }
    // What the attempt is: the keys pressed (each once) and, for a chord with both cases of a
    // key, the other case of one pressed (it stands for both).
    QString pressed, twins;
    NaturalInput::Result r, mine;
    bool newHits = false, extras = false;
    auto evaluate = [&] {
        pressed.clear();
        twins.clear();
        for (const auto& k : keys) if (!pressed.contains(k.key)) pressed += k.key;
        if (nm.chordCase)
            for (const QChar e : expected)
                if (!pressed.contains(e) && !m_have.contains(e) && !twins.contains(e))
                    for (const QChar k : pressed)
                        if (k != e && NaturalInput::base(k) == NaturalInput::base(e) && expected.contains(k)) { twins += e; break; }
        r = NaturalInput::compare(expected, m_have + pressed + twins, anyCase);
        mine = NaturalInput::compare(expected, pressed + twins, anyCase);
        newHits = r.hit.size() > m_have.size();
        extras = nm.extraWrong && !mine.extra.isEmpty();   // keys that aren't in it make it wrong
    };
    evaluate();
    Heard h;
    h.index = index;
    h.count = int(keys.size());
    h.pressed = pressed;
    h.expected = expected;
    const bool focused = targetFocused();
    // Keys of yours held back in this attempt (vk → the key it typed).
    auto heldNow = [&] {
        QVector<NaturalInput::Press> held;
        for (const auto& k : keys) if (m_heldBack.contains(k.vk) && !m_heldBack.value(k.vk).judged) held << k;
        return held;
    };
    QVector<NaturalInput::Press> held = heldNow();
    if (r.complete() && !extras) {
        // Right. A key held back — the wrong case (either case counting, or the case forced), or
        // any key when your right keys don't play themselves — has the sheet's own key play in
        // its place; a wrong key held back with them is left out (the note is right without it).
        QString inPlace, usedFor;
        bool caseForced = false;
        for (const auto& k : keys)   // a key you pressed yourself, exactly right, is played already
            if (!m_heldBack.contains(k.vk) && expected.contains(k.key) && !usedFor.contains(k.key)) usedFor += k.key;
        usedFor += twins;
        for (const auto& k : held) {
            QChar right;
            for (const QChar e : expected)
                if (NaturalInput::same(k.key, e, true) && !usedFor.contains(e)) { right = e; break; }
            if (right.isNull()) continue;
            usedFor += right;
            if (focused) playInPlaceOf(QString(right), k.vk);
            inPlace += right;
            caseForced |= nm.forceCase && right != k.key;
        }
        if (focused) playWith(twins, keys);   // the other case of a chord's key, with yours
        m_attemptAssisted = !held.isEmpty() && focused;   // (out of focus: they're sent on as you played them)
        // The case put right (Force Correct Case): not the same note as the sheet's — assisted.
        h.kind = caseForced ? Heard::Assisted : Heard::Correct;
        h.assisted = inPlace;
        h.caseForced = caseForced;
        setHeard(h);
        finishStep(caseForced ? NoteStatus::Assisted : NoteStatus::Correct);
        return;
    }
    // Nothing of this note: one of the next ones, played in full, means you went on ahead (before
    // Note Assist, which would take those keys for wrong ones).
    if (!newHits) {
        for (int k = 1; k <= nm.followAhead; ++k) {
            const QString next = expectedKeys(k);
            if (next.isEmpty()) break;
            const NaturalInput::Result ahead = NaturalInput::compare(next, pressed, anyCase);
            if (!ahead.complete() || (nm.extraWrong && !ahead.extra.isEmpty())) continue;
            if (nm.forceCase) fixCase(keys, next, next);   // the next note's own case plays
            h.kind = Heard::Ahead;
            h.expected = next;
            setHeard(h);
            for (int j = 0; j < k && m_state == State::Active; ++j) {
                const int before = m_position;
                finishStep(NoteStatus::Skipped);
                if (m_position < before) return;   // a loop went back: the rest no longer applies
            }
            if (m_state == State::Active) finishStep(NoteStatus::Correct);
            return;
        }
    }
    // Ignoring wrong notes: keys kept for the next notes didn't make one of them — they're
    // dropped too, and the attempt is what's left of this note.
    if (ignoring) {
        QVector<NaturalInput::Press> own, rest;
        for (const auto& k : keys) (fits(k.key, expected) ? own : rest) << k;
        if (own.isEmpty()) { ignoredAttempt(keys, expected); return; }
        if (!rest.isEmpty()) {
            for (const auto& k : rest) keepBack(k.vk);
            keys = own;
            evaluate();
            held = heldNow();
            h.count = int(keys.size());
            h.pressed = pressed;
            if (r.complete()) {   // what's left is the note: right after all
                naturalAttempt(keys);
                return;
            }
        }
    }
    // Note Assist: close enough, and shhh plays what's missing — once, in place of the wrong keys
    // you pressed (for as long as you hold them), and never a key you pressed right. Always the
    // right note (enforce): any attempt — every wrong key is put right.
    NaturalInput::AssistSettings as;
    as.enabled = nm.assist.enabled;
    as.strength = nm.assist.strength;
    as.tolerance = nm.assist.tolerance;
    as.anyKey = nm.assist.anyKey;
    as.notes = nm.assist.scope != NaturalMode::Assist::Chords;
    as.chords = nm.assist.scope != NaturalMode::Assist::Notes;
    as.partial = nm.assist.partial;
    as.missed = nm.assist.missed;
    as.intensity = nm.assist.intensity;
    as.enforce = nm.assist.enforce;
    QString standsFor;
    const QString help = focused ? NaturalInput::assist(expected, r, as, &standsFor) : QString();
    if (!help.isEmpty()) {
        QString added;   // keys of a chord nothing of yours stands for
        for (int i = 0; i < help.size(); ++i) {
            const QChar from = i < standsFor.size() ? standsFor.at(i) : QChar();
            quint32 vk = 0;
            if (!from.isNull())
                for (const auto& k : keys) if (k.key == from) { vk = k.vk; break; }
            if (vk && m_heldBack.contains(vk)) playInPlaceOf(QString(help[i]), vk);
            else added += help[i];
        }
        // Keys of yours held back that turn out right (every key, when your right keys don't play
        // themselves): they play too, as the sheet has them.
        QString usedHit;
        for (const auto& k : held)
            for (const QChar e : r.hit)
                if (NaturalInput::same(k.key, e, true) && !help.contains(e) && !usedHit.contains(e) && !twins.contains(e)) {
                    usedHit += e;
                    playInPlaceOf(QString(e), k.vk);
                    break;
                }
        playWith(added + twins, keys);
        m_attemptAssisted = true;
        h.kind = Heard::Assisted;
        h.assisted = help;
        setHeard(h);
        finishStep(NoteStatus::Assisted);
        return;
    }
    if (newHits && !extras) {
        // Part of the chord: wait for the rest, or count it wrong and move on. Keys of yours held
        // back in the wrong case have the sheet's case play now; the other case of a key (a chord
        // with both) plays with yours.
        QString fixed;
        if (nm.forceCase || nm.ignoreCase) fixed = fixCase(keys, expected, expected);
        if (nm.ignoreWrong)   // a wrong key with them (Note Assist didn't put it right) never plays
            for (const auto& k : heldNow()) if (!fits(k.key, expected)) keepBack(k.vk);
        if (focused) playWith(twins, keys);
        if (nm.wrong == NaturalMode::Wrong::MoveOn) {
            h.kind = Heard::Wrong;
            setHeard(h);
            ++m_stats.mistakes;
            finishStep(NoteStatus::Wrong);
            return;
        }
        m_have = r.hit;
        publish();   // the keys it still waits for
        h.kind = Heard::Partial;
        h.assisted = fixed;
        h.caseForced = !fixed.isEmpty() && nm.forceCase;
        setHeard(h);
        emit statusChanged(index);
        return;
    }
    // Ignoring wrong notes: nothing new of this note (a key of it again) — it doesn't count.
    if (nm.ignoreWrong) { ignoredAttempt(keys, expected); return; }
    // Wrong: the note turns red, and waits for you — or is marked and passed.
    h.kind = Heard::Wrong;
    setHeard(h);
    ++m_stats.mistakes;
    if (extras) { m_have.clear(); publish(); }   // play it again, without the keys that don't belong
    if (nm.wrong == NaturalMode::Wrong::MoveOn) { finishStep(NoteStatus::Wrong); return; }
    m_stepWrong = true;
    emit statusChanged(index);
}

void Autoplayer::finishStep(NoteStatus status) {
    if (m_position < 0 || m_position >= total()) return;
    const int index = m_position;
    const Notation::Event& e = m_sheet.events[index];
    // A note's status is the worst of its steps: wrong, skipped, assisted, then right.
    auto rank = [](NoteStatus s) {
        switch (s) {
        case NoteStatus::Pending: return 0;
        case NoteStatus::Correct: return 1;
        case NoteStatus::Assisted: return 2;
        case NoteStatus::Skipped: return 3;
        case NoteStatus::Wrong: return 4;
        }
        return 0;
    };
    if (rank(status) > rank(m_eventStatus)) m_eventStatus = status;
    m_have.clear();
    m_stepWrong = false;
    if (status == NoteStatus::Skipped && m_step + 1 < e.steps.size()) m_step = int(e.steps.size()) - 1;   // the whole note
    if (++m_step < e.steps.size()) { publish(); emit statusChanged(index); return; }   // the next step of the {run}
    const NoteStatus done = m_eventStatus;
    m_step = 0;
    m_eventStatus = NoteStatus::Pending;
    if (m_status.size() != total()) m_status = QVector<NoteStatus>(total(), NoteStatus::Pending);
    m_status[index] = done;
    switch (done) {
    case NoteStatus::Correct: ++m_stats.correct; break;
    case NoteStatus::Wrong: ++m_stats.wrong; break;
    case NoteStatus::Assisted: ++m_stats.assisted; break;
    case NoteStatus::Skipped: ++m_stats.skipped; break;
    case NoteStatus::Pending: break;
    }
    const bool played = done != NoteStatus::Skipped;
    if (played) noteInterval(PlaybackThread::nowUs());
    m_lastPlayed = index;
    ++m_position;
    publish();
    if (m_recording) {
        if (played) ++m_record.notesPlayed;
        m_record.furthest = std::max(m_record.furthest, m_position);
        if (m_position >= total()) m_record.completed = true;
    }
    if (done == NoteStatus::Correct || done == NoteStatus::Assisted) emit noteStarted(index);   // the keyboards light it
    emit statusChanged(index);
    emit progressChanged(m_position, total());
    afterPlayed();
}

bool Autoplayer::skip(QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (m_mode != Mode::Natural) return fail(QStringLiteral("Skipping is for Natural playback"));
    if (m_state != State::Active) return fail(QStringLiteral("Start first, then skip the notes you want to pass over"));
    if (!Preferences::instance().naturalMode().allowSkip)
        return fail(QStringLiteral("Skipping is off — turn it on in Note Configuration › Natural"));
    if (m_position >= total()) return fail({});
    m_grouper.reset();   // an attempt in progress is dropped with the note
    m_groupTimer.stop();
    dropHeldBack();
    Heard h;
    h.kind = Heard::Skipped;
    h.index = m_position;
    h.expected = m_sheet.events[m_position].display();
    setHeard(h);
    finishStep(NoteStatus::Skipped);
    return true;
}
