#include "PianoKeyboard.h"
#include "ViewerStyle.h"
#include "core/MidiDevices.h"
#include "core/Preferences.h"
#include "core/Autoplayer.h"
#include "core/Input.h"
#include "core/NaturalInput.h"
#include "core/Bus.h"
#include "core/Notation.h"
#include "core/Paths.h"
#include "core/SheetDocument.h"
#include "core/transcribe/Preview.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"

#include <QLinearGradient>
#include <QPaintEvent>
#include <QPainter>
#include <QSet>
#include <algorithm>
#include <climits>
#include <cmath>

namespace {
constexpr int kFrameMs = 16;
constexpr double kLookAheadMs = 2600;
constexpr double kHeldInMs = 120;
constexpr double kBeamInMs = 80;
constexpr double kGlideMs = 900;
constexpr double kGlideDecayMs = 55;
constexpr int kUsualHeight = 216;
constexpr int kMostBursts = 28;

SyntaxRole roleOf(const Notation::Event& e, const Notation::Step& s) {
    return e.run ? SyntaxRole::RunNote : s.keys.size() > 1 ? SyntaxRole::ChordNote : SyntaxRole::Note;
}
}

SoundingKeys& SoundingKeys::instance() {
    static SoundingKeys s;
    return s;
}

SoundingKeys::SoundingKeys() {
    m_clock.start();
    m_tick.setInterval(kFrameMs);
    m_tick.setTimerType(Qt::PreciseTimer);
    connect(&m_tick, &QTimer::timeout, this, &SoundingKeys::recompute);
    m_wake.setSingleShot(true);
    m_wake.setTimerType(Qt::PreciseTimer);
    connect(&m_wake, &QTimer::timeout, this, &SoundingKeys::recompute);
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::noteStarted, this, &SoundingKeys::started);
    auto& sender = KeySender::instance();
    connect(&sender, &KeySender::pressedKeys, this, [this](const QString& keys) { keysDown(keys, 0); });
    connect(&sender, &KeySender::releasedKey, this, [this](QChar key) {
        const int pitch = Notation::pitchOf(key);
        if (pitch >= 0) keyUp(pitch, 0);
    });
    auto& kl = KeyListener::instance();
    connect(&kl, &KeyListener::pressed, this, [this](quint32 vk, bool repeat, quint32 mods, qint64) {
        const auto& ap = Autoplayer::instance();
        if (repeat || m_physical.contains(vk) || !ap.natural() || !ap.active() || !ap.targetFocused() || ap.heldBack(vk)) return;
        if (mods & (NaturalInput::Ctrl | NaturalInput::Alt | NaturalInput::Win)) return;
        const QChar key = NaturalInput::keyFor(vk, mods & NaturalInput::Shift);
        if (key.isNull() || !Notation::isNote(key)) return;
        keysDown(QString(key), vk);
    });
    connect(&kl, &KeyListener::released, this, [this](quint32 vk) {
        const auto it = m_physical.find(vk);
        if (it == m_physical.end()) return;
        const int pitch = it.value();
        keyUp(pitch, vk);
    });
    connect(&ap, &Autoplayer::stateChanged, this, [this] {
        const auto state = Autoplayer::instance().state();
        if (state == Autoplayer::State::Active) return;
        if (state == Autoplayer::State::Finished) { recompute(); return; }
        m_lastIndex = -1;
        releaseAll();
    });
    connect(&ap, &Autoplayer::sheetChanged, this, &SoundingKeys::clear);
    connect(&PianoLooks::instance(), &PianoLooks::changed, this, &SoundingKeys::recompute);
}

void SoundingKeys::hold(bool on) {
    if (on == held()) return;
    if (on) {
        m_heldAt = nowMs();
        m_tick.stop();
        m_wake.stop();
        return;
    }
    m_skipped = m_clock.elapsed() - m_heldAt;
    m_heldAt = -1;
    m_lastTick = nowMs();
    recompute();
}

void SoundingKeys::clear() {
    hold(false);
    m_history.clear();
    m_level.clear();
    m_role.clear();
    m_noteOf.clear();
    m_physical.clear();
    m_lastIndex = -1;
    m_sustainIndex = -1;
    m_started.clear();
    m_tick.stop();
    m_wake.stop();
    m_active.clear();
    emit changed();
}

int SoundingKeys::sustainFor(int index, int pitch) const {
    const auto& ap = Autoplayer::instance();
    const Timing::Plan& plan = ap.plan();
    if (index < 0 || index >= plan.notes.size() || index >= ap.sheet().events.size()) return 0;
    const Notation::Event& e = ap.sheet().events[index];
    if (!plan.notes[index].keyDurationMs.isEmpty())
        for (int s = 0; s < e.steps.size(); ++s)
            for (int k = 0; k < e.steps[s].keys.size(); ++k)
                if (Notation::pitchOf(e.steps[s].keys[k]) == pitch) return std::max(kMinLitMs, PianoKeys::keySoundingMs(plan, e, index, s, k));
    const int ms = std::max(kMinLitMs, PianoKeys::soundingMs(plan, index));
    const int steps = int(e.steps.size());
    return steps > 1 ? std::max(kMinLitMs, ms / steps) : ms;
}

void SoundingKeys::started(int index) {
    const auto& ap = Autoplayer::instance();
    if (index < 0 || index >= ap.total() || index >= ap.sheet().events.size()) return;
    if (index != m_lastIndex + 1) m_started.clear();
    m_lastIndex = index;
    m_lastAt = nowMs();
    m_sustainIndex = index;
    for (auto it = m_started.begin(); it != m_started.end();) it = it->until < m_lastAt ? m_started.erase(it) : std::next(it);
    const Timing::Plan& plan = ap.plan();
    const int spread = index < plan.notes.size() ? plan.notes[index].automatic.lengthMs() : 0;
    m_started.insert(index, {m_lastAt, m_lastAt + PianoKeys::soundingMs(plan, index) + spread + 250});
    const Notation::Event& e = ap.sheet().events[index];
    const int role = int(e.run ? SyntaxRole::RunNote
                               : (!e.steps.isEmpty() && e.steps.first().keys.size() > 1 ? SyntaxRole::ChordNote : SyntaxRole::Note));
    const qint64 now = nowMs();
    for (const Notation::Step& step : e.steps)
        for (const QChar c : step.keys) {
            const int pitch = Notation::pitchOf(c);
            if (pitch < 0) continue;
            m_noteOf.insert(pitch, {index, role});
            for (int i = int(m_history.size()) - 1; i >= 0; --i) {
                Press& pr = m_history[i];
                if (pr.pitch != pitch) continue;
                if ((pr.index < index || pr.vk == 0) && now - pr.down <= (pr.vk ? 600 : 40)) {
                    pr.index = index;
                    pr.role = role;
                    m_role.insert(pitch, role);
                    if (pr.vk == 0) pr.sustain = pr.down + sustainFor(index, pitch);
                }
                break;
            }
        }
    recompute();
    emit changed();
}

void SoundingKeys::keysDown(const QString& keys, quint32 vk) {
    const qint64 now = nowMs();
    for (const QChar c : keys) {
        const int pitch = Notation::pitchOf(c);
        if (pitch < 0) continue;
        const auto note = m_noteOf.value(pitch, {-1, int(SyntaxRole::Note)});
        const qint64 sustain = vk == 0 && note.first >= 0 && note.first == m_sustainIndex ? now + sustainFor(m_sustainIndex, pitch) : 0;
        m_history.push_back({pitch, note.second, note.first, now, -1, vk, sustain});
        m_role.insert(pitch, note.second);
        if (vk) m_physical.insert(vk, pitch);
    }
    recompute();
}

void SoundingKeys::keyUp(int pitch, quint32 vk) {
    if (vk && vk != kPreviewSource) m_physical.remove(vk);
    const qint64 now = nowMs();
    for (int i = int(m_history.size()) - 1; i >= 0; --i) {
        Press& pr = m_history[i];
        if (pr.pitch == pitch && pr.up < 0 && pr.vk == vk) { pr.up = now; break; }
    }
    recompute();
}

void SoundingKeys::releaseAll() {
    const qint64 now = nowMs();
    for (Press& pr : m_history) {
        if (pr.up < 0) pr.up = now;
        pr.sustain = std::min(pr.sustain, now);
    }
    m_physical.clear();
    m_sustainIndex = -1;
    m_started.clear();
    recompute();
}

void SoundingKeys::previewNote(int index) { started(index); }

void SoundingKeys::previewDown(int pitch) {
    if (pitch < 0 || pitch >= Notation::keyCount()) return;
    const auto note = m_noteOf.value(pitch, {-1, int(SyntaxRole::Note)});
    m_history.push_back({pitch, note.second, note.first, nowMs(), -1, kPreviewSource, 0});
    m_role.insert(pitch, note.second);
    recompute();
}

void SoundingKeys::previewUp(int pitch) { keyUp(pitch, kPreviewSource); }

void SoundingKeys::previewEnded() {
    const qint64 now = nowMs();
    for (Press& pr : m_history)
        if (pr.vk == kPreviewSource && pr.up < 0) pr.up = now;
    m_lastIndex = -1;
    m_sustainIndex = -1;
    m_started.clear();
    recompute();
}

bool SoundingKeys::heldBy(int pitch, int index) const {
    for (int i = int(m_history.size()) - 1; i >= 0; --i) {
        const Press& pr = m_history[i];
        if (pr.pitch == pitch && pr.up < 0) return pr.index == index;
    }
    return false;
}

bool SoundingKeys::ringing() const {
    const qint64 now = nowMs();
    return std::any_of(m_started.cbegin(), m_started.cend(), [now](const Started& s) { return s.until > now; });
}

bool SoundingKeys::playedWithin(qint64 ms) const {
    const qint64 now = nowMs();
    for (int i = int(m_history.size()) - 1; i >= 0; --i)
        if (m_history[i].up < 0 || now - m_history[i].up < ms) return true;
    return false;
}

qint64 SoundingKeys::litUntil(const Press& pr, int keyHold) {
    if (pr.up < 0) return LLONG_MAX;
    return std::max<qint64>(pr.down + kMinLitMs, keyHold == PianoLook::KeyDown ? 0 : pr.sustain);
}

void SoundingKeys::recompute() {
    const qint64 now = nowMs();
    const double dt = m_tick.isActive() ? std::clamp(double(now - m_lastTick), 0.0, 100.0) : double(kFrameMs);
    m_lastTick = now;
    if (m_history.size() > 48 && now - m_lastPrune >= 250) {
        m_lastPrune = now;
        qint64 keepMs = 1200;
        for (int i = 0; i < PianoLook::kStyles; ++i) {
            const PianoLook& look = PianoLooks::instance().look(i);
            if (look.motion == PianoLook::Ascending) keepMs = std::max(keepMs, qint64(kLookAheadMs * 100.0 / std::max(1, look.fallSpeed)) + 400);
        }
        m_history.removeIf([&](const Press& pr) { return pr.up >= 0 && now - std::max(pr.up, pr.sustain) > keepMs; });
    }
    QHash<int, int> next;
    qint64 nextLetGo = -1;
    const PianoLook& look = PianoLook::current();
    for (const Press& pr : m_history) {
        const qint64 until = litUntil(pr, look.keyHold);
        if (now >= until) continue;
        if (pr.up >= 0) nextLetGo = nextLetGo < 0 ? until : std::min(nextLetGo, until);
        next.insert(pr.pitch, pr.role);
    }
    const bool smooth = Theme::motion();
    const double releaseMs = std::max(1, look.releaseMs);
    for (auto it = next.begin(); it != next.end(); ++it) {
        m_role.insert(it.key(), it.value());
        if (!m_level.contains(it.key())) m_level.insert(it.key(), 0.0);
    }
    bool moving = false, changedLevels = false;
    for (auto it = m_level.begin(); it != m_level.end();) {
        const bool down = next.contains(it.key());
        double v = smooth ? it.value() + (down ? dt / kPressMs : -dt / releaseMs) : (down ? 1.0 : 0.0);
        v = std::clamp(v, 0.0, 1.0);
        if (!down && v <= 0.0) { it = m_level.erase(it); changedLevels = true; continue; }
        changedLevels |= v != it.value();
        moving |= down ? v < 1.0 : true;
        it.value() = v;
        ++it;
    }
    const bool changedKeys = next != m_active;
    m_active = next;
    if (held()) {
        m_tick.stop();
        m_wake.stop();
    } else if (moving) {
        if (!m_tick.isActive()) m_tick.start();
        m_wake.stop();
    } else {
        m_tick.stop();
        if (nextLetGo >= 0) m_wake.start(int(std::max<qint64>(1, nextLetGo - now + 1)));
        else m_wake.stop();
    }
    if (changedKeys || changedLevels || moving) emit changed();
}

PianoPreview& PianoPreview::instance() {
    static PianoPreview p;
    return p;
}

PianoPreview::PianoPreview() {
    m_sound = Paths::settings().value("piano/previewSound", false).toBool();
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &PianoPreview::tick);
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, [this] { if (Autoplayer::instance().inSession()) stop(); });
    connect(&ap, &Autoplayer::sheetChanged, this, &PianoPreview::stop);
    connect(&ap, &Autoplayer::planChanged, this, [this] {
        if (!m_playing) return;
        const int at = m_position;
        const bool still = m_paused;
        stop();
        if (at < Autoplayer::instance().total() && start(at) && still) pause();
    });
}

double PianoPreview::nowMs() const { return moving() ? m_fromMs + double(m_clock.elapsed()) : m_fromMs; }

void PianoPreview::pause() {
    if (!moving()) return;
    m_fromMs = nowMs();
    m_paused = true;
    m_timer.stop();
    silence();
    SoundingKeys::instance().hold(true);
    emit changed();
}

void PianoPreview::resume() {
    if (!m_playing || !m_paused) return;
    m_paused = false;
    m_clock.start();
    SoundingKeys::instance().hold(false);
    emit changed();
    tick();
}

void PianoPreview::silence() {
    if (m_out) for (const int midi : std::as_const(m_soundDown)) m_out->noteOff(midi);
    m_soundDown.clear();
}

bool PianoPreview::start(int fromIndex, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    auto& ap = Autoplayer::instance();
    if (ap.inSession()) return fail(QStringLiteral("Stop playback first: the pianos are showing it already"));
    const Timing::Plan& plan = ap.plan();
    const auto& events = ap.sheet().events;
    if (plan.notes.isEmpty() || events.isEmpty()) return fail(QStringLiteral("Load a sheet to play it here"));
    stop();
    const int total = int(std::min(plan.notes.size(), events.size()));
    int from = fromIndex >= 0 ? fromIndex : (ap.state() == Autoplayer::State::Finished ? 0 : ap.position());
    if (from < 0 || from >= total) from = 0;
    m_events.clear();
    for (int k = from; k < total; ++k) {
        const Timing::NotePlan& n = plan.notes[k];
        const Notation::Event& e = events[k];
        m_events.push_back({double(n.startMs), 1, -1, k});
        for (int s = 0; s < e.steps.size(); ++s) {
            const int stepAt = n.automatic.stepOffsetMs.value(s);
            for (int j = 0; j < e.steps[s].keys.size(); ++j) {
                const int pitch = Notation::pitchOf(e.steps[s].keys[j]);
                if (pitch < 0) continue;
                const double at = double(n.startMs + stepAt + n.automatic.keyOffsetMs.value(s).value(j));
                m_events.push_back({at, 2, pitch, k});
                m_events.push_back({at + std::max(40.0, PianoKeys::keySoundingMs(plan, e, k, s, j) * 0.95), 0, pitch, k});
            }
        }
    }
    std::stable_sort(m_events.begin(), m_events.end(), [](const Ev& a, const Ev& b) { return a.at != b.at ? a.at < b.at : a.kind < b.kind; });
    m_fromMs = double(plan.notes[from].startMs);
    m_endMs = m_events.isEmpty() ? m_fromMs : m_events.last().at;
    if (m_sound) {
        if (!m_out) m_out = new Transcribe::Preview(this);
        QString why;
        if (!m_out->openOutput(&why) && error) *error = why + QStringLiteral(". The sheet plays here without sound");
    }
    m_next = 0;
    m_position = from;
    m_playing = true;
    m_clock.start();
    emit changed();
    emit positionChanged(m_position);
    tick();
    return true;
}

void PianoPreview::tick() {
    if (!moving()) return;
    const double now = nowMs();
    auto& sk = SoundingKeys::instance();
    const bool heard = m_sound && m_out && m_out->outputOpen();
    while (m_next < m_events.size() && m_events[m_next].at <= now) {
        const Ev e = m_events[m_next++];
        if (e.kind == 1) {
            m_position = e.index + 1;
            sk.previewNote(e.index);
            emit positionChanged(m_position);
        } else if (e.kind == 2) {
            sk.previewDown(e.pitch);
            if (heard) {
                const int midi = e.pitch + 36;
                if (m_soundDown.contains(midi)) m_out->noteOff(midi);
                m_out->noteOn(midi, 92);
                m_soundDown.insert(midi);
            }
        } else {
            sk.previewUp(e.pitch);
            if (heard && m_soundDown.remove(e.pitch + 36)) m_out->noteOff(e.pitch + 36);
        }
    }
    if (m_next >= m_events.size()) { stop(); return; }
    m_timer.start(int(std::max(0.0, m_events[m_next].at - nowMs())));
}

void PianoPreview::stop() {
    if (!m_playing) return;
    m_timer.stop();
    m_fromMs = nowMs();
    m_playing = m_paused = false;
    silence();
    if (m_out) m_out->closeOutput();
    SoundingKeys::instance().hold(false);
    SoundingKeys::instance().previewEnded();
    emit changed();
}

void PianoPreview::setSound(bool on) {
    if (on == m_sound) return;
    m_sound = on;
    Paths::settings().setValue("piano/previewSound", on);
    if (!m_playing) return;
    if (on) {
        if (!m_out) m_out = new Transcribe::Preview(this);
        m_out->openOutput();
    } else if (m_out) {
        silence();
        m_out->closeOutput();
    }
}

namespace PianoKeys {
int soundingMs(const Timing::Plan& plan, int i) {
    if (i < 0 || i >= plan.notes.size()) return 0;
    const auto& n = plan.notes[i];
    if (n.customHold || plan.sourceTiming) return n.durationMs;
    const int next = i + 1 < plan.notes.size() ? int(plan.notes[i + 1].startMs - n.startMs) : 400;
    const int drawn = std::max(std::min(int(next * 0.85), 1200), std::max(60, n.automatic.lengthMs() + 60));
    return n.automatic.ownLength ? std::max(drawn, n.durationMs) : drawn;
}

int keySoundingMs(const Timing::Plan& plan, const Notation::Event& e, int i, int step, int key) {
    if (i < 0 || i >= plan.notes.size()) return 0;
    const auto& n = plan.notes[i];
    if (const int own = n.keyDurationMs.value(step).value(key, -1); own >= 0) return own;
    const int whole = soundingMs(plan, i);
    return e.steps.size() > 1 ? std::max(40, n.automatic.stepOffsetMs.value(step + 1, whole) - n.automatic.stepOffsetMs.value(step)) : whole;
}

void paintVertical(QPainter& p, const QRectF& area, int lo, int hi, const std::function<QRectF(int)>& rowFor, bool playing, bool facingRight) {
    if (hi < lo || area.width() < 6 || !rowFor) return;
    const ViewerStyle& style = ViewerStyle::current();
    const Faces c = faces(style.keyColors, style.whiteKeyColor, style.blackKeyColor);
    const SoundingKeys& sk = SoundingKeys::instance();
    const bool showKeys = style.keyLabels == ViewerStyle::NotesAndKeys || style.keyLabels == ViewerStyle::KeyLetters;
    const bool showNotes = style.keyLabels == ViewerStyle::NotesAndKeys || style.keyLabels == ViewerStyle::NoteNames;
    auto litColor = [&](int pitch, const QColor& key) {
        return visibleOn(style.keyHighlight == ViewerStyle::NoteColors ? SyntaxColors::instance().color(SyntaxRole(sk.role(pitch))) : style.keyLightOrTheme(), key);
    };
    auto inkFor = [](const QColor& bg) {
        static const QColor dark(0x1C, 0x1C, 0x20);
        return Theme::contrast(bg, dark) >= Theme::contrast(bg, Qt::white) ? dark : QColor(Qt::white);
    };
    p.save();
    p.setOpacity(p.opacity() * style.keyboardOpacity / 100.0);
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(area);
    p.fillRect(area, c.bed);
    const double bw = area.width() * 0.6;
    for (int pitch = lo; pitch <= hi; ++pitch) {
        const QRectF row = rowFor(pitch);
        const QRectF r(area.left(), row.top(), area.width(), row.height());
        const double lv = playing ? sk.level(pitch) : 0.0;
        if (!Notation::isSharp(pitch)) {
            const QColor face = lv > 0 ? mix(c.white, litColor(pitch, c.white), 0.45 * lv) : c.white;
            QLinearGradient g(facingRight ? r.topLeft() : r.topRight(), facingRight ? r.topRight() : r.topLeft());
            g.setColorAt(0, mix(face, Qt::black, 0.10));
            g.setColorAt(0.25, face);
            g.setColorAt(1, mix(face, Qt::black, 0.05));
            p.fillRect(r, g);
            if (lv > 0) {
                QLinearGradient light(facingRight ? r.topRight() : r.topLeft(), facingRight ? r.topLeft() : r.topRight());
                light.setColorAt(0, withAlpha(litColor(pitch, c.white), 0.55 * lv));
                light.setColorAt(0.6, withAlpha(litColor(pitch, c.white), 0.0));
                p.fillRect(r, light);
            }
        }
        if (pitch % 12 == 0 || pitch % 12 == 5) p.fillRect(QRectF(r.left(), r.bottom() - 0.5, r.width(), 1), withAlpha(c.line, 0.9));
    }
    for (int pitch = lo; pitch <= hi; ++pitch) {
        if (!Notation::isSharp(pitch)) continue;
        const QRectF row = rowFor(pitch);
        const double lv = playing ? sk.level(pitch) : 0.0;
        const double kw = bw - 1.5 * lv;
        const QRectF k(facingRight ? area.left() : area.right() - kw, row.top() + 0.5, kw, std::max(1.0, row.height() - 1));
        p.fillRect(k.translated(facingRight ? 1.2 : -1.2, 1.2), withAlpha(Qt::black, 0.35));
        const QColor face = lv > 0 ? mix(c.black, litColor(pitch, c.black), 0.62 * lv) : c.black;
        QLinearGradient g(facingRight ? k.topLeft() : k.topRight(), facingRight ? k.topRight() : k.topLeft());
        g.setColorAt(0, mix(face, Qt::white, 0.08));
        g.setColorAt(0.85, face);
        g.setColorAt(0.86, mix(face, Qt::white, 0.18 + 0.12 * lv));
        g.setColorAt(1, mix(face, Qt::white, 0.08));
        p.fillRect(k, g);
    }
    for (int pitch = lo; pitch <= hi; ++pitch) {
        const QRectF row = rowFor(pitch);
        if (row.height() < 8) break;
        const bool black = Notation::isSharp(pitch);
        const double lv = playing ? sk.level(pitch) : 0.0;
        const QColor bg = black ? (lv > 0 ? mix(c.black, litColor(pitch, c.black), 0.62 * lv) : c.black)
                                : (lv > 0 ? mix(c.white, litColor(pitch, c.white), 0.45 * lv) : c.white);
        const QColor ink = inkFor(bg);
        const int px = int(std::clamp(row.height() * 0.72, 7.0, 11.0));
        const double keyFront = facingRight ? (black ? area.left() + bw - 3 : area.right() - 4) : (black ? area.right() - bw + 3 : area.left() + 4);
        double at = keyFront;
        if (showKeys) {
            p.setFont(sheetFont(px));
            p.setPen(withAlpha(ink, 0.9));
            const QString key(Notation::keyAt(pitch));
            const double kw = QFontMetricsF(p.font()).horizontalAdvance(key);
            p.drawText(QRectF(facingRight ? at - kw : at, row.top(), kw + 1, row.height()), Qt::AlignVCenter | (facingRight ? Qt::AlignRight : Qt::AlignLeft), key);
            at += facingRight ? -(kw + 4) : kw + 4;
        }
        if (showNotes && !black) {
            p.setFont(uiFont(px - 1, QFont::Medium));
            const QString name = Notation::noteName(pitch);
            const double room = facingRight ? at - area.left() - 2 : area.right() - at - 2;
            if (room >= QFontMetricsF(p.font()).horizontalAdvance(name)) {
                p.setPen(withAlpha(ink, pitch % 12 == 0 ? 0.75 : 0.45));
                p.drawText(facingRight ? QRectF(area.left() + 2, row.top(), room, row.height()) : QRectF(at, row.top(), room, row.height()),
                           Qt::AlignVCenter | (facingRight ? Qt::AlignRight : Qt::AlignLeft), name);
            }
        }
    }
    p.fillRect(QRectF(facingRight ? area.right() - 1 : area.left(), area.top(), 1, area.height()), withAlpha(c.line, 0.9));
    p.restore();
}

double playbackNowMs(const Timing::Plan& plan, bool shown, double endMs) {
    const auto& notes = plan.notes;
    if (notes.isEmpty()) return 0;
    const auto& ap = Autoplayer::instance();
    const int count = int(notes.size());
    const int pos = !shown ? 0 : ap.state() == Autoplayer::State::Finished ? count : std::clamp(ap.position(), 0, count);
    const double next = pos < count ? notes[pos].startMs : endMs;
    const int last = SoundingKeys::instance().lastIndex();
    if (shown && (ap.active() || ap.state() == Autoplayer::State::Finished) && last >= 0 && last < count && last == pos - 1)
        return std::min(next, notes[last].startMs + double(SoundingKeys::instance().sinceLastMs()));
    return next;
}
}

PianoKeyboard::PianoKeyboard(QWidget* parent) : QWidget(parent), m_doc(&SheetDocument::live()) {
    setObjectName("pianoKeyboard");
    setAccessibleName("Piano keyboard with falling notes");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_wall.start();
    m_frame.setInterval(kFrameMs);
    m_frame.setTimerType(Qt::PreciseTimer);
    connect(&m_frame, &QTimer::timeout, this, [this] {
        if (m_lightsOnly) update(lightsRect());
        else update();
        syncFrames();
    });
    applyStyle();
    auto& ap = Autoplayer::instance();
    connect(&SoundingKeys::instance(), &SoundingKeys::changed, this, &PianoKeyboard::keysChanged);
    connect(&ap, &Autoplayer::progressChanged, this, [this] {
        if (!onScreen() || m_frozen) return;
        syncFrames();
        if (!m_frame.isActive() || m_lightsOnly) update();
    });
    connect(&ap, &Autoplayer::stateChanged, this, [this] { if (onScreen()) { update(); syncFrames(); } });
    connect(&ap, &Autoplayer::planChanged, this, &PianoKeyboard::rangeChanged);
    connect(&ap, &Autoplayer::sheetChanged, this, [this] { setFrozen(false); rangeChanged(); });
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, &PianoKeyboard::marksChanged);
    connect(&Preferences::instance(), &Preferences::changed, this, &PianoKeyboard::rangeChanged);
    setDocument(nullptr);
    connect(&PianoPreview::instance(), &PianoPreview::changed, this, [this] { if (onScreen()) { update(); syncFrames(); } });
    connect(&Theme::instance(), &Theme::changed, this, &PianoKeyboard::applyStyle);
    connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, qOverload<>(&QWidget::update));
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, &PianoKeyboard::applyStyle);
    connect(&PianoLooks::instance(), &PianoLooks::changed, this, &PianoKeyboard::applyStyle);
}

const PianoLook& PianoKeyboard::look() const {
    const PianoLooks& looks = PianoLooks::instance();
    return looks.look(m_style < 0 ? looks.chosen() : m_style);
}

void PianoKeyboard::setStyleChoice(int style) {
    if (style >= PianoLook::kStyles) style = -1;
    if (style == m_style) return;
    m_style = style;
    applyStyle();
}

void PianoKeyboard::setDocument(SheetDocument* doc) {
    disconnect(m_docChanged);
    disconnect(m_docReloaded);
    m_doc = doc ? doc : &SheetDocument::live();
    m_docChanged = connect(m_doc, &SheetDocument::changed, this, &PianoKeyboard::rangeChanged);
    m_docReloaded = connect(m_doc, &SheetDocument::reloaded, this, &PianoKeyboard::rangeChanged);
    rangeChanged();
}

void PianoKeyboard::setFrozen(bool on) {
    if (on == m_frozen) return;
    if (on) {
        m_still = moment();
        m_stillTotal = m_doc ? m_doc->plan().totalMs : 0;
    }
    m_frozen = on;
    update();
    syncFrames();
}

void PianoKeyboard::marksChanged() {
    if (OctaveMarks::Context::current() != m_octave) rangeChanged();
}

void PianoKeyboard::rangeChanged() {
    m_octave = OctaveMarks::Context::current();
    m_rangeStale = true;
    m_endStale = true;
    m_easedAt = -1;
    m_glide = 0;
    if (m_frozen && m_doc && m_stillTotal > 0 && m_doc->plan().totalMs != m_stillTotal) {
        m_still.now *= double(m_doc->plan().totalMs) / double(m_stillTotal);
        m_stillTotal = m_doc->plan().totalMs;
    }
    update();
}

void PianoKeyboard::applyStyle() {
    const PianoLook& l = look();
    m_painter.invalidate();
    setAttribute(Qt::WA_OpaquePaintEvent, PianoPainter::laneColor(l).alpha() == 255 && l.keyOpacity >= 100);
    if (!m_fill) setFixedHeight(kUsualHeight + (l.noteStrip ? PianoPainter::kStripPx : 0));
    update();
    syncFrames();
}

void PianoKeyboard::setFill(bool on) {
    m_fill = on;
    if (on) {
        setMinimumHeight(90);
        setMaximumHeight(QWIDGETSIZE_MAX);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    } else setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    applyStyle();
}

QSize PianoKeyboard::sizeHint() const { return {600, kUsualHeight + (look().noteStrip ? PianoPainter::kStripPx : 0)}; }

void PianoKeyboard::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    m_easedAt = -1;
    m_glide = 0;
    syncFrames();
}

void PianoKeyboard::hideEvent(QHideEvent* e) { QWidget::hideEvent(e); m_frame.stop(); }

void PianoKeyboard::changeEvent(QEvent* e) {
    QWidget::changeEvent(e);
    if (e->type() == QEvent::DevicePixelRatioChange) m_painter.invalidate();
}

bool PianoKeyboard::onScreen() const { return isVisible() && !(window() && window()->isMinimized()); }

bool PianoKeyboard::playbackShown() const {
    if (!m_doc) return false;
    if (m_doc->isLive()) return true;
    const auto& ap = Autoplayer::instance();
    return !m_doc->dirty() && !m_doc->sheetId().isEmpty() && m_doc->sheetId() == ap.sheetId() && !ap.hasDraft()
        && ap.total() == m_doc->sheet().events.size();
}

PianoLayout PianoKeyboard::layout() const {
    if (m_rangeStale) {
        m_rangeStale = false;
        int lo = 0, hi = Notation::keyCount() - 1;
        if (m_doc) {
            const OctaveMarks::Context octave = OctaveMarks::Context::current();
            for (const Notation::Event& e : m_doc->sheet().events)
                for (const Notation::Step& s : e.steps)
                    for (int k = 0; k < s.keys.size(); ++k)
                        if (const int o = OctaveMarks::offset(s, k, octave)) {
                            const int pitch = Notation::pitchOf(s.keys[k]) + 12 * o;
                            lo = std::min(lo, pitch);
                            hi = std::max(hi, pitch);
                        }
        }
        m_rangeLo = lo;
        m_rangeHi = hi;
        m_layout.width = -1;
    }
    if (m_layout.width != width()) m_layout = PianoLayout::make(m_rangeLo, m_rangeHi, 0, width());
    return m_layout;
}

QRectF PianoKeyboard::stripRect() const {
    if (!look().noteStrip || height() < PianoPainter::kStripPx * 3) return {};
    return QRectF(0, height() - PianoPainter::kStripPx, width(), PianoPainter::kStripPx);
}

QRectF PianoKeyboard::keysRect() const {
    const double bottom = height() - stripRect().height();
    const double keyH = std::min(bottom, PianoPainter::keyHeight(look(), layout(), bottom));
    return QRectF(0, bottom - keyH, width(), keyH);
}

double PianoKeyboard::aheadMs() const { return kLookAheadMs * 100.0 / std::max(1, look().fallSpeed); }

double PianoKeyboard::pxPerMs() const { return std::max(1.0, keysRect().top()) / aheadMs(); }

int PianoKeyboard::noteDurationMs(int i) const { return PianoKeys::soundingMs(m_doc->plan(), i); }

double PianoKeyboard::nowMs() const {
    if (m_frozen) return m_still.now;
    if (!m_doc || m_doc->plan().notes.isEmpty()) return 0;
    if (PianoPreview::instance().playing() && m_doc->isLive()) return PianoPreview::instance().nowMs();
    return PianoKeys::playbackNowMs(m_doc->plan(), playbackShown(), notesEndMs());
}

double PianoKeyboard::notesEndMs() const {
    if (m_endStale) {
        m_endStale = false;
        const auto& notes = m_doc->plan().notes;
        m_endMs = 0;
        for (int i = 0; i < notes.size(); ++i) m_endMs = std::max(m_endMs, double(notes[i].startMs + noteDurationMs(i)));
        m_endMs += 200;
    }
    return m_endMs;
}

int PianoKeyboard::shownPosition() const {
    if (!playbackShown() || !m_doc) return -1;
    if (PianoPreview::instance().playing() && m_doc->isLive()) return PianoPreview::instance().position();
    const auto& ap = Autoplayer::instance();
    return ap.state() == Autoplayer::State::Finished ? int(m_doc->plan().notes.size()) : ap.position();
}

bool PianoKeyboard::notesMoving() const {
    if (!m_doc) return false;
    const auto& ap = Autoplayer::instance();
    if (playbackShown() && !m_doc->plan().notes.isEmpty()) {
        if (PianoPreview::instance().moving() && m_doc->isLive()) return true;
        if (shownPosition() > 0 && SoundingKeys::instance().ringing()) return true;
        if (ap.active()) {
            const auto& notes = m_doc->plan().notes;
            const int pos = std::clamp(ap.position(), 0, int(notes.size()));
            const double next = pos < notes.size() ? notes[pos].startMs : notes.last().startMs + 1000;
            const bool running = ap.automatic() && !ap.armed() && ap.countdown() == 0;
            if (running || nowMs() < next - 0.5) return true;
        }
    }
    return look().motion == PianoLook::Ascending && playbackShown() && SoundingKeys::instance().playedWithin(qint64(aheadMs()) + 200);
}

bool PianoKeyboard::lightsMoving() const {
    if (!playbackShown() || !Theme::motion()) return false;
    const PianoLook& l = look();
    const SoundingKeys& sk = SoundingKeys::instance();
    const qint64 now = sk.nowMs();
    const double tail = std::max(double(l.releaseMs), PianoPainter::beamTailMs(l)) + 2 * kFrameMs;
    for (const SoundingKeys::Press& pr : sk.history()) {
        const double since = double(now - pr.down);
        if (since < kBeamInMs + kFrameMs || (l.sparks && since < PianoPainter::kSparkMs)) return true;
        const qint64 until = SoundingKeys::litUntil(pr, l.keyHold);
        if (until != LLONG_MAX && double(now) < double(until) + tail) return true;
    }
    return false;
}

bool PianoKeyboard::settling() const {
    return m_glide != 0 || (m_easedAt >= 0 && Theme::motion() && m_wall.elapsed() - m_shownFrom < look().fadeInMs + kFrameMs && look().fadeIn);
}

void PianoKeyboard::syncFrames() {
    const bool still = m_frozen || SoundingKeys::instance().held();
    const bool notes = onScreen() && ((!still && notesMoving()) || settling());
    m_lightsOnly = !notes && onScreen() && !still && lightsMoving();
    if (notes || m_lightsOnly) {
        if (!m_frame.isActive()) m_frame.start();
    } else m_frame.stop();
}

QRect PianoKeyboard::lightsRect() const {
    const double top = keysRect().top(), above = PianoPainter::reach(look(), layout(), top);
    return QRectF(0, top - above, width(), height() - top + above).toAlignedRect();
}

void PianoKeyboard::keysChanged() {
    if (!onScreen() || m_frozen) return;
    syncFrames();
    if (m_frame.isActive() && !m_lightsOnly) return;
    const QList<int> lit = SoundingKeys::instance().active().keys();
    const QSet<int> now(lit.begin(), lit.end());
    if (now != m_litShown) {
        m_litShown = now;
        update();
    } else update(lightsRect());
}

PianoKeyboard::Moment PianoKeyboard::moment() const {
    if (m_frozen) return m_still;
    const SoundingKeys& sk = SoundingKeys::instance();
    Moment m;
    m.now = nowMs();
    m.position = shownPosition();
    m.playing = playbackShown();
    m.clock = sk.nowMs();
    m.lastIndex = sk.lastIndex();
    m.started = sk.startedNotes();
    m.history = sk.history();
    return m;
}

PianoKeyboard::Frame PianoKeyboard::frame() const {
    Frame f;
    f.layout = layout();
    f.hit = keysRect().top();
    f.scale = pxPerMs();
    f.octave = OctaveMarks::Context::current();
    f.at = moment();
    return f;
}

void PianoKeyboard::ease(Frame& f) {
    const PianoLook& l = look();
    const qint64 wall = m_wall.elapsed();
    if (m_frozen || !Theme::motion()) {
        m_glide = 0;
        m_easedAt = -1;
        return;
    }
    if (m_easedAt >= 0) {
        const double since = double(wall - m_easedAt), step = f.at.now - m_easedNow;
        if (step < -1 || step > since + 12) {
            const double off = step < 0 ? step : step - since;
            if (since < 120 && std::abs(off) < kGlideMs) {
                m_glide += off;
                m_glideFrom = off > 0 ? std::max(0, m_easedPosition) : 0;
            } else {
                m_glide = 0;
                m_shownFrom = wall;
            }
        }
        m_glide *= std::exp(-since / kGlideDecayMs);
        if (std::abs(m_glide) < 0.4) m_glide = 0;
        if (l.fadeIn) f.shown = std::clamp(double(wall - m_shownFrom + kFrameMs) / std::max(1, l.fadeInMs), 0.0, 1.0);
    }
    m_easedAt = wall;
    m_easedNow = f.at.now;
    m_easedPosition = f.at.position;
    f.glide = m_glide;
    f.glideFrom = m_glideFrom;
}

QRectF PianoKeyboard::noteRect(int index, int step, int key) const { return barFor(index, step, key, frame()).rect; }

PianoKeyboard::Bar PianoKeyboard::barFor(int index, int step, int key, const Frame& f) const {
    if (!m_doc || index < 0 || index >= m_doc->plan().notes.size() || index >= m_doc->sheet().events.size()) return {};
    const auto& n = m_doc->plan().notes[index];
    const Notation::Event& e = m_doc->sheet().events[index];
    if (step >= e.steps.size() || key >= e.steps[step].keys.size()) return {};
    const int keyPitch = Notation::pitchOf(e.steps[step].keys[key]);
    if (keyPitch < 0) return {};
    const int pitch = keyPitch + 12 * OctaveMarks::offset(e.steps[step], key, f.octave);
    auto bar = [&](double top, double bottom, double held) {
        const QRectF whole = PianoPainter::noteColumn(look(), f.layout, pitch, top, bottom);
        return Bar{whole.intersected(QRectF(0, 0, width(), f.hit)), top, bottom, held, true};
    };
    const double length = std::max(6.0 / f.scale, double(PianoKeys::keySoundingMs(m_doc->plan(), e, index, step, key)));
    const double offset = n.automatic.stepOffsetMs.value(step) + n.automatic.keyOffsetMs.value(step).value(key);
    const double glide = index >= f.glideFrom ? f.glide : 0;
    double ahead = 0;
    if (const int pos = f.at.position; index < pos) {
        const auto started = f.at.started.constFind(index);
        const bool sounds = started != f.at.started.cend() && f.at.lastIndex == pos - 1;
        ahead = sounds ? offset - double(f.at.clock - started->at) + glide : -length;
        if (ahead <= -length) {
            const bool held = std::any_of(f.at.history.crbegin(), f.at.history.crend(), [&](const SoundingKeys::Press& pr) {
                return pr.pitch == keyPitch && pr.up < 0 && pr.index == index;
            });
            if (!f.at.playing || !held) return {};
            return bar(f.hit - PianoPainter::kHeldPx, f.hit, sounds ? std::clamp((-ahead - length) / kHeldInMs, 0.01, 1.0) : 1.0);
        }
    } else ahead = n.startMs + offset - f.at.now + glide;
    const double bottom = f.hit - ahead * f.scale;
    return bar(bottom - length * f.scale, bottom, 0);
}

PianoPainter::Scene PianoKeyboard::sceneFor(const Frame& f) const {
    PianoPainter::Scene out;
    const PianoLook& l = look();
    const Moment& at = f.at;
    out.layout = f.layout;
    out.keys = keysRect();
    out.strip = stripRect();
    out.lane = QRectF(0, 0, width(), out.keys.top());
    out.fadePx = l.fadeIn ? std::min(l.fadeInMs * f.scale, out.lane.height() * 0.5) : 0;
    out.shown = f.shown;
    const auto& sounding = Autoplayer::instance().sheet().events;
    auto shifted = [&](const SoundingKeys::Press& pr) {
        return pr.index >= 0 && pr.index < sounding.size() ? pr.pitch + 12 * OctaveMarks::offsetForPitch(sounding[pr.index], pr.pitch, f.octave) : pr.pitch;
    };

    if (at.playing) {
        const bool smooth = Theme::motion();
        const double tail = smooth ? PianoPainter::beamTailMs(l) : 0.0;
        for (const SoundingKeys::Press& pr : at.history) {
            const qint64 until = SoundingKeys::litUntil(pr, l.keyHold);
            const bool down = at.clock < until;
            const double since = double(at.clock - pr.down), gone = down ? 0.0 : double(at.clock - until);
            const bool sparking = smooth && l.sparks && since < PianoPainter::kSparkMs;
            if (!down && !sparking && gone > std::max(double(l.releaseMs), tail)) continue;
            const int pitch = shifted(pr);
            if (!f.layout.contains(pitch)) continue;
            const QColor note = PianoPainter::noteColor(l, pitch, SyntaxRole(pr.role));
            if (sparking) {
                out.bursts << PianoPainter::Burst{pitch, since, quint32(pr.down * 31 + pitch), note};
                if (out.bursts.size() > kMostBursts) out.bursts.removeFirst();
            }
            const double held = down ? since : double(until - pr.down);
            const double risen = smooth ? std::clamp(held / SoundingKeys::kPressMs, 0.0, 1.0) : 1.0;
            const double level = down ? risen : smooth ? std::clamp(risen - gone / std::max(1, l.releaseMs), 0.0, 1.0) : 0.0;
            const double lit = smooth ? std::clamp(held / kBeamInMs, 0.0, 1.0) : 1.0;
            const double beam = !l.beams ? 0.0 : down ? lit : tail > 0 && gone < tail ? lit * (1 - gone / tail) * (1 - gone / tail) : 0.0;
            if (!down && level <= 0 && beam <= 0) continue;
            PianoPainter::Key& key = out.lit[pitch];
            if (down || !key.down) {
                key.color = PianoPainter::keyLight(l, pitch, note);
                key.age = since;
            }
            key.down |= down;
            key.level = std::max(key.level, level);
            key.beam = std::max(key.beam, beam);
        }
    }

    const double hit = out.lane.bottom();
    if (l.motion == PianoLook::Ascending) {
        if (!at.playing) return out;
        for (const SoundingKeys::Press& pr : at.history) {
            const int pitch = shifted(pr);
            if (!f.layout.contains(pitch)) continue;
            PianoPainter::Note n;
            n.pitch = pitch;
            n.bottom = hit - (pr.up < 0 ? 0.0 : double(at.clock - pr.up) * f.scale);
            if (n.bottom <= -40) continue;
            n.top = std::min(n.bottom - 4.0, hit - double(at.clock - pr.down) * f.scale);
            n.color = PianoPainter::noteColor(l, pitch, SyntaxRole(pr.role));
            n.key = Notation::keyAt(pr.pitch);
            n.octave = (pitch - pr.pitch) / 12;
            if (pr.up >= 0) n.alpha = 0.45 + 0.55 * std::clamp(n.bottom / hit, 0.0, 1.0);
            out.notes << n;
        }
        return out;
    }
    if (!m_doc || m_doc->plan().notes.isEmpty()) return out;
    const auto& plan = m_doc->plan();
    const auto& events = m_doc->sheet().events;
    const double until = at.now + (out.lane.height() + 24) / f.scale + std::abs(f.glide);
    const int pos = at.position;
    QVector<int> inView;
    if (pos > 0) {
        QSet<int> ringing;
        for (auto it = at.started.cbegin(); it != at.started.cend(); ++it) if (it.key() < pos) ringing.insert(it.key());
        for (const SoundingKeys::Press& pr : at.history) if (pr.up < 0 && pr.index >= 0 && pr.index < pos) ringing.insert(pr.index);
        inView = QVector<int>(ringing.cbegin(), ringing.cend());
        std::sort(inView.begin(), inView.end());
    }
    for (int i = std::max(0, pos); i < plan.notes.size() && plan.notes[i].startMs <= until; ++i) inView << i;
    for (const int i : std::as_const(inView)) {
        if (i >= events.size() || i >= plan.notes.size()) break;
        const Notation::Event& e = events[i];
        for (int s = 0; s < e.steps.size(); ++s)
            for (int k = 0; k < e.steps[s].keys.size(); ++k) {
                const int keyPitch = Notation::pitchOf(e.steps[s].keys[k]);
                if (keyPitch < 0) continue;
                const Bar bar = barFor(i, s, k, f);
                if (!bar.any || bar.top >= hit || bar.bottom < -40) continue;
                PianoPainter::Note n;
                n.octave = OctaveMarks::offset(e.steps[s], k, f.octave);
                n.pitch = keyPitch + 12 * n.octave;
                n.top = bar.top;
                n.bottom = bar.bottom;
                n.held = bar.held;
                n.color = PianoPainter::noteColor(l, n.pitch, roleOf(e, e.steps[s]));
                n.key = e.steps[s].keys[k];
                out.notes << n;
            }
    }
    return out;
}

PianoPainter::Scene PianoKeyboard::scene() const { return sceneFor(frame()); }

void PianoKeyboard::paintEvent(QPaintEvent* ev) {
    QPainter p(this);
    Frame f = frame();
    ease(f);
    m_painter.paint(p, look(), sceneFor(f), QRectF(ev->rect()));
    if (settling() && (!m_frame.isActive() || m_lightsOnly)) syncFrames();
}
