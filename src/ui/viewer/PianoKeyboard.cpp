#include "PianoKeyboard.h"
#include "RollView.h"
#include "ViewerStyle.h"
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
#include <QPainterPath>
#include <QSet>
#include <algorithm>
#include <climits>
#include <cmath>

namespace {
constexpr int kMinLitMs = 90;      // a key is lit at least this long, so even a short tap is seen
constexpr int kFrameMs = 16;       // animation frames (~60 a second), only while something moves
constexpr double kPressMs = 45;    // a key goes down this fast (it comes back up as gently as set)
constexpr double kLookAheadMs = 2600;   // the falling notes show this far ahead (at normal fall speed)
constexpr int kStripPx = 18;            // the names of the sounding notes, under the keys
constexpr double kHeldPx = 26;          // a note held past its length: a light this far up over its key
constexpr double kHeldInMs = 120;       // it comes up this fast, as the note's bar is gone
}

// ================================================================= PianoLayout
PianoLayout PianoLayout::make(int lo, int hi, double left, double width) {
    PianoLayout l;
    lo = std::clamp(lo, 0, Notation::keyCount() - 1);
    hi = std::clamp(hi, lo, Notation::keyCount() - 1);
    if (Notation::isSharp(lo) && lo > 0) --lo;                                   // whole keys at both ends
    if (Notation::isSharp(hi) && hi < Notation::keyCount() - 1) ++hi;
    l.lo = lo;
    l.hi = hi;
    l.left = left;
    l.width = width;
    int whites = 0;
    for (int p = lo; p <= hi; ++p) whites += !Notation::isSharp(p);
    l.whiteW = width / std::max(1, whites);
    l.blackW = l.whiteW * 0.58;
    l.m_x.resize(hi - lo + 1);
    double x = left;
    for (int p = lo; p <= hi; ++p) {
        if (Notation::isSharp(p)) {
            l.m_x[p - lo] = x - l.blackW / 2;   // centered on the line between the white keys around it
        } else {
            l.m_x[p - lo] = x;
            x += l.whiteW;
        }
    }
    return l;
}

double PianoLayout::x(int pitch) const { return contains(pitch) ? m_x[pitch - lo] : left; }
double PianoLayout::w(int pitch) const { return Notation::isSharp(pitch) ? blackW : whiteW; }

// ================================================================ SoundingKeys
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
    // The keys as they really go down and come up.
    auto& sender = KeySender::instance();
    connect(&sender, &KeySender::pressedKeys, this, [this](const QString& keys) { keysDown(keys, 0); });
    connect(&sender, &KeySender::releasedKey, this, [this](QChar key) {
        const int pitch = Notation::pitchOf(key);
        if (pitch >= 0) keyUp(pitch, 0);
    });
    // Natural playing: the keys you play yourself reach the game — lit while you hold them (a
    // key Note Assist holds back isn't, until shhh plays for it).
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
    // Stopping, pausing or another sheet lets every key go, as the Autoplayer does.
    connect(&ap, &Autoplayer::stateChanged, this, [this] {
        const auto state = Autoplayer::instance().state();
        if (state == Autoplayer::State::Active) return;
        // Played to the end: the last notes ring for their own length (their keys come up by themselves).
        if (state == Autoplayer::State::Finished) { recompute(); return; }
        m_lastIndex = -1;
        releaseAll();
    });
    connect(&ap, &Autoplayer::sheetChanged, this, &SoundingKeys::clear);
    // How long keys stay lit, and how they come back up, are set in the Piano Visualizer — and
    // apply at once, to the keys lit now too.
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, [this] {
        if (ViewerStyle::current().keyHold == ViewerStyle::KeyDown)
            for (Press& pr : m_history) pr.sustain = 0;
        recompute();
    });
}

void SoundingKeys::clear() {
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
    if (ViewerStyle::current().keyHold == ViewerStyle::KeyDown) return 0;
    const auto& ap = Autoplayer::instance();
    const Timing::Plan& plan = ap.plan();
    if (index < 0 || index >= plan.notes.size() || index >= ap.sheet().events.size()) return 0;
    const Notation::Event& e = ap.sheet().events[index];
    if (!plan.notes[index].keyDurationMs.isEmpty())   // each key its own length
        for (int s = 0; s < e.steps.size(); ++s)
            for (int k = 0; k < e.steps[s].keys.size(); ++k)
                if (Notation::pitchOf(e.steps[s].keys[k]) == pitch) return std::max(kMinLitMs, PianoKeys::keySoundingMs(plan, e, index, s, k));
    const int ms = std::max(kMinLitMs, PianoKeys::soundingMs(plan, index));
    const int steps = int(e.steps.size());
    // A {run}: each of its notes for its share, so the run reads note by note.
    return steps > 1 ? std::max(kMinLitMs, ms / steps) : ms;
}

// A note started: its keys belong to it — those it pressed a moment ago (they go down just
// before it's announced) and those still to come — and stay lit as long as it sounds.
void SoundingKeys::started(int index) {
    const auto& ap = Autoplayer::instance();
    if (index < 0 || index >= ap.total() || index >= ap.sheet().events.size()) return;
    if (index != m_lastIndex + 1) m_started.clear();   // from another place in the sheet
    m_lastIndex = index;
    m_lastAt = m_clock.elapsed();
    m_sustainIndex = index;
    for (auto it = m_started.begin(); it != m_started.end();) it = it->until < m_lastAt ? m_started.erase(it) : std::next(it);
    const Timing::Plan& plan = ap.plan();
    const int spread = index < plan.notes.size() ? plan.notes[index].automatic.lengthMs() : 0;
    m_started.insert(index, {m_lastAt, m_lastAt + PianoKeys::soundingMs(plan, index) + spread + 250});
    const Notation::Event& e = ap.sheet().events[index];
    const int role = int(e.run ? SyntaxRole::RunNote
                               : (!e.steps.isEmpty() && e.steps.first().keys.size() > 1 ? SyntaxRole::ChordNote : SyntaxRole::Note));
    const qint64 now = m_clock.elapsed();
    for (const Notation::Step& step : e.steps)
        for (const QChar c : step.keys) {
            const int pitch = Notation::pitchOf(c);
            if (pitch < 0) continue;
            m_noteOf.insert(pitch, {index, role});
            for (int i = int(m_history.size()) - 1; i >= 0; --i) {
                Press& pr = m_history[i];
                if (pr.pitch != pitch) continue;
                // Pressed for this note: just now (sent), or during your attempt at it (Natural).
                // (A key shhh sent a moment ago is this note's even when the same note plays again.)
                if ((pr.index < index || pr.vk == 0) && now - pr.down <= (pr.vk ? 600 : 40)) {
                    pr.index = index;
                    pr.role = role;
                    m_role.insert(pitch, role);
                    if (pr.vk == 0) pr.sustain = pr.down + sustainFor(index, pitch);
                }
                break;
            }
        }
    recompute();   // the keys show their note's role at once
    emit changed();
}

void SoundingKeys::keysDown(const QString& keys, quint32 vk) {
    const qint64 now = m_clock.elapsed();
    for (const QChar c : keys) {
        const int pitch = Notation::pitchOf(c);
        if (pitch < 0) continue;
        const auto note = m_noteOf.value(pitch, {-1, int(SyntaxRole::Note)});
        // A key of the note playing now (a run's next step, a chord's later key) sounds with it.
        const qint64 sustain = vk == 0 && note.first >= 0 && note.first == m_sustainIndex ? now + sustainFor(m_sustainIndex, pitch) : 0;
        m_history.push_back({pitch, note.second, note.first, now, -1, vk, sustain});
        m_role.insert(pitch, note.second);
        if (vk) m_physical.insert(vk, pitch);
    }
    recompute();
}

// The key came up: its open press from the same source (shhh's, or your key) ends — the
// latest one, so a key struck again ends only the press that's actually let go.
void SoundingKeys::keyUp(int pitch, quint32 vk) {
    if (vk && vk != kPreviewSource) m_physical.remove(vk);
    const qint64 now = m_clock.elapsed();
    for (int i = int(m_history.size()) - 1; i >= 0; --i) {
        Press& pr = m_history[i];
        if (pr.pitch == pitch && pr.up < 0 && pr.vk == vk) { pr.up = now; break; }
    }
    recompute();
}

void SoundingKeys::releaseAll() {
    const qint64 now = m_clock.elapsed();
    for (Press& pr : m_history) {
        if (pr.up < 0) pr.up = now;
        pr.sustain = std::min(pr.sustain, now);   // stopped: nothing goes on sounding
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
    m_history.push_back({pitch, note.second, note.first, m_clock.elapsed(), -1, kPreviewSource, 0});
    m_role.insert(pitch, note.second);
    recompute();
}

void SoundingKeys::previewUp(int pitch) { keyUp(pitch, kPreviewSource); }

void SoundingKeys::previewEnded() {
    const qint64 now = m_clock.elapsed();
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
    const qint64 now = m_clock.elapsed();
    return std::any_of(m_started.cbegin(), m_started.cend(), [now](const Started& s) { return s.until > now; });
}

bool SoundingKeys::playedWithin(qint64 ms) const {
    const qint64 now = m_clock.elapsed();
    for (int i = int(m_history.size()) - 1; i >= 0; --i)
        if (m_history[i].up < 0 || now - m_history[i].up < ms) return true;
    return false;
}

qint64 SoundingKeys::litUntil(const Press& pr) const {
    return pr.up < 0 ? LLONG_MAX : std::max(pr.down + kMinLitMs, pr.sustain);
}

void SoundingKeys::recompute() {
    const qint64 now = m_clock.elapsed();
    // A frame's worth when nothing was moving (the wake-up after a held key, a fresh press): the
    // time since the last frame would make a key jump.
    const double dt = m_tick.isActive() ? std::clamp(double(now - m_lastTick), 0.0, 100.0) : double(kFrameMs);
    m_lastTick = now;
    // The last few seconds are kept (for notes rising from the keys), no more — and never a key
    // still down, however many there are.
    constexpr qint64 kKeepMs = 15000;
    while (!m_history.isEmpty() && m_history.first().up >= 0 && now - std::max(m_history.first().up, m_history.first().sustain) > kKeepMs)
        m_history.removeFirst();
    if (m_history.size() > 4000) {
        int drop = int(m_history.size()) - 4000;
        for (int i = 0; i < m_history.size() && drop > 0;) {
            if (m_history[i].up >= 0 && now >= litUntil(m_history[i])) { m_history.remove(i); --drop; }
            else ++i;
        }
    }
    QHash<int, int> next;
    qint64 nextLetGo = -1;   // the soonest a lit key that's already up goes dark
    for (const Press& pr : m_history) {
        const qint64 until = litUntil(pr);
        if (now >= until) continue;
        if (pr.up >= 0) nextLetGo = nextLetGo < 0 ? until : std::min(nextLetGo, until);
        next.insert(pr.pitch, pr.role);
    }
    // Each key eases toward down (sounding) or up: quick to press, as gently as set to release
    // (at once with reduced motion).
    const bool smooth = Theme::motion();
    const double releaseMs = std::max(1, ViewerStyle::current().releaseMs);
    for (auto it = next.begin(); it != next.end(); ++it) {
        m_role.insert(it.key(), it.value());
        if (!m_level.contains(it.key())) m_level.insert(it.key(), 0.0);
    }
    // Moving: a key not yet where it's going (down, or all the way up) — even when no time has
    // passed since the last update (two keys let go at once must still ease up).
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
    if (moving) {
        if (!m_tick.isActive()) m_tick.start();
        m_wake.stop();
    } else {
        // Steady (keys fully down, or none): no frames — one wake-up when a lit key is due to go.
        m_tick.stop();
        if (nextLetGo >= 0) m_wake.start(int(std::max<qint64>(1, nextLetGo - now + 1)));
        else m_wake.stop();
    }
    if (changedKeys || changedLevels || moving) emit changed();
}

// ================================================================= PianoPreview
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
    // Playing for real takes over the pianos; another sheet ends the preview; new timing (a
    // tempo change) carries on from where it was.
    connect(&ap, &Autoplayer::stateChanged, this, [this] { if (Autoplayer::instance().inSession()) stop(); });
    connect(&ap, &Autoplayer::sheetChanged, this, &PianoPreview::stop);
    connect(&ap, &Autoplayer::planChanged, this, [this] {
        if (!m_playing) return;
        const int at = m_position;
        stop();
        if (at < Autoplayer::instance().total()) start(at);
    });
}

double PianoPreview::nowMs() const { return m_playing ? m_fromMs + double(m_clock.elapsed()) : m_fromMs; }

bool PianoPreview::start(int fromIndex, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    auto& ap = Autoplayer::instance();
    if (ap.inSession()) return fail(QStringLiteral("Stop playback first — the pianos are showing it already"));
    const Timing::Plan& plan = ap.plan();
    const auto& events = ap.sheet().events;
    if (plan.notes.isEmpty() || events.isEmpty()) return fail(QStringLiteral("Load a sheet to preview it"));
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
    // In time; at one moment a key comes up before it's struck again, and a note is announced
    // before its keys go down.
    std::stable_sort(m_events.begin(), m_events.end(), [](const Ev& a, const Ev& b) { return a.at != b.at ? a.at < b.at : a.kind < b.kind; });
    m_fromMs = double(plan.notes[from].startMs);
    m_endMs = m_events.isEmpty() ? m_fromMs : m_events.last().at;
    if (m_sound) {
        if (!m_out) m_out = new Transcribe::Preview(this);
        QString why;
        if (!m_out->openOutput(&why) && error) *error = why + QStringLiteral(" — the preview plays without sound");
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
    if (!m_playing) return;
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
                const int midi = e.pitch + 36;   // layout 0 = C2 = MIDI 36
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
    m_playing = false;
    if (m_out) {
        for (const int midi : std::as_const(m_soundDown)) m_out->noteOff(midi);
        m_out->closeOutput();
    }
    m_soundDown.clear();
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
        for (const int midi : std::as_const(m_soundDown)) m_out->noteOff(midi);
        m_soundDown.clear();
        m_out->closeOutput();
    }
}

// ================================================================== painting
namespace {
struct KeyColors { QColor white, black, line, bed; };

KeyColors keyColors(bool own = true) {
    const Palette& t = Theme::p();
    const ViewerStyle& st = ViewerStyle::current();
    KeyColors c;
    if (st.keyColors == ViewerStyle::Classic)
        c = {QColor(0xF6, 0xF3, 0xEA), QColor(0x19, 0x19, 0x1C), QColor(0x8F, 0x8B, 0x82), QColor(0x0E, 0x0E, 0x10)};
    // The theme's own light and dark, so the keyboard sits in any theme.
    else if (t.dark) c = {mix(t.text, t.panel, 0.10), mix(t.bg, Qt::black, 0.35), mix(t.borderStrong, t.text3, 0.4), mix(t.bg, Qt::black, 0.5)};
    else c = {mix(Qt::white, t.sheet, 0.4), mix(t.text, t.sheet, 0.10), t.borderHover, mix(t.text, t.sheet, 0.35)};
    if (!own) return c;
    // Colors of your own for the keys (the Piano Visualizer).
    if (st.whiteKeyColor.isValid()) c.white = st.whiteKeyColor;
    if (st.blackKeyColor.isValid()) c.black = st.blackKeyColor;
    // Neon: the keys go dark — their outlines carry the light.
    if (st.keyStyle == ViewerStyle::Neon) {
        c.bed = mix(t.bg, Qt::black, 0.6);
        c.white = mix(c.bed, st.whiteKeyColor.isValid() ? st.whiteKeyColor : QColor(Qt::white), 0.07);
        c.black = mix(c.bed, st.blackKeyColor.isValid() ? st.blackKeyColor : QColor(Qt::black), 0.4);
    }
    return c;
}

// A light that shows on a key of this color: moved away from the key's own lightness when it's
// too close to it to see (a pale light on ivory keys, a dark one on ebony).
QColor visibleOn(const QColor& light, const QColor& key) {
    constexpr double kMinContrast = 1.9;
    if (Theme::contrast(light, key) >= kMinContrast) return light;
    const bool lightKey = key.lightnessF() >= 0.5;
    QColor c = light.toHsl();
    for (int i = 0; i < 14 && Theme::contrast(c, key) < kMinContrast; ++i) {
        float h, sat, l, a;
        c.getHslF(&h, &sat, &l, &a);
        if (h < 0) h = 0;   // a grey (white, black) has no hue: any will do, its saturation is 0
        c.setHslF(h, sat, std::clamp(l + (lightKey ? -0.06f : 0.06f), 0.0f, 1.0f), a);
    }
    return c.toRgb();
}

// The light on a sounding key: the piano's key light (the theme's, or yours; the Piano floater's
// own if you gave it one) or its note's color — made to show on this key.
QColor litColor(int pitch, bool floater, const QColor& key) {
    const ViewerStyle& style = ViewerStyle::current();
    const QColor light = style.keyHighlight == ViewerStyle::NoteColors
        ? SyntaxColors::instance().color(SyntaxRole(SoundingKeys::instance().role(pitch)))
        : style.keyLightFor(floater);
    return visibleOn(light, key);
}

QColor inkOn(const QColor& bg) {
    return Theme::contrast(bg, QColor(0x1C, 0x1C, 0x20)) >= Theme::contrast(bg, Qt::white) ? QColor(0x1C, 0x1C, 0x20) : QColor(Qt::white);
}

// How strong the glow is: 1 at the default (60%), 0 with glow off.
double glowAmount() {
    const ViewerStyle& st = ViewerStyle::current();
    return st.glow ? st.glowIntensity / 60.0 : 0.0;
}

// The labels a key carries: its note (C4) and the computer key that plays it (t).
struct Labels { bool note = false, key = false; };
Labels labelsWanted() {
    switch (ViewerStyle::current().keyLabels) {
    case ViewerStyle::NotesAndKeys: return {true, true};
    case ViewerStyle::KeyLetters: return {false, true};
    case ViewerStyle::NoteNames: return {true, false};
    default: return {};
    }
}

// Everything one horizontal keyboard needs to draw its keys, worked out once per paint.
struct KeyPaint {
    const PianoLayout& L;
    QRectF area;
    KeyColors c;
    const ViewerStyle& st;
    Labels labels;
    double top = 0, h = 0, bh = 0, radius = 0, depth = 1, glow = 1;
    QFont mono;
    double namePx = 8;
    KeyPaint(const PianoLayout& layout, const QRectF& a) : L(layout), area(a), c(keyColors()), st(ViewerStyle::current()), labels(labelsWanted()) {
        const Palette& t = Theme::p();
        top = area.top() + 3;
        h = area.bottom() - top;
        bh = h * 0.62;
        radius = std::clamp(L.whiteW * 0.14, 1.5, 5.0) * t.radius * st.keyRoundness / 100.0;
        depth = st.pressDepth / 100.0;
        glow = glowAmount();
        mono = sheetFont(int(std::clamp(L.whiteW * 0.46, 7.0, 13.0)));
        namePx = std::clamp(L.whiteW * 0.30, 6.0, 10.0);
    }
    // The face a key shows, pressed `lv` (0 up … 1 down) and lit in `lit`.
    QColor face(bool black, double lv, const QColor& lit) const {
        const QColor base = black ? c.black : c.white;
        if (lv <= 0 || !lit.isValid()) return base;
        switch (st.keyStyle) {
        case ViewerStyle::Flat: return mix(base, lit, (black ? 0.7 : 0.55) * lv);
        case ViewerStyle::Neon: return mix(base, lit, 0.32 * lv * std::max(0.4, glow));
        case ViewerStyle::Minimal: return mix(base, lit, 0.8 * lv);
        default: return mix(base, lit, (black ? 0.62 : 0.42) * lv);
        }
    }
    QRectF whiteRect(int pitch, double lv) const {
        const double sink = 1.2 * lv * depth;
        return {L.x(pitch) + 0.6, top + sink, L.whiteW - 1.2, h - sink - 0.5};
    }
    QRectF blackRect(int pitch, double lv) const { return {L.x(pitch), top, L.blackW, bh - 1.5 * lv * depth}; }

    void bed(QPainter& p) const {
        const Palette& t = Theme::p();
        p.fillRect(area, c.bed);
        if (st.keyStyle == ViewerStyle::Minimal) p.fillRect(area, withAlpha(t.text, 0.02));
    }
    // The lip the keys sit under: a soft shadow over the top of the white keys.
    void lip(QPainter& p) const {
        if (st.keyStyle == ViewerStyle::Flat || st.keyStyle == ViewerStyle::Minimal) return;
        const Palette& t = Theme::p();
        QLinearGradient shade(QPointF(0, area.top()), QPointF(0, area.top() + 9));
        shade.setColorAt(0, withAlpha(Qt::black, t.dark ? 0.45 : 0.22));
        shade.setColorAt(1, withAlpha(Qt::black, 0.0));
        p.fillRect(QRectF(area.left(), area.top(), area.width(), 9), shade);
    }

    void white(QPainter& p, int pitch, double lv, const QColor& lit) const {
        const QRectF k = whiteRect(pitch, lv);
        const QColor f = face(false, lv, lit);
        QPainterPath body;
        body.addRoundedRect(k.adjusted(0, -radius, 0, 0), radius, radius);
        p.save();
        p.setClipRect(k.adjusted(-0.5, 0, 0.5, 0.5));
        switch (st.keyStyle) {
        case ViewerStyle::Realistic: {
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            g.setColorAt(0.0, mix(f, Qt::black, 0.07 + 0.08 * lv));
            g.setColorAt(0.18, f);
            g.setColorAt(0.86, mix(f, Qt::black, 0.04));
            g.setColorAt(1.0, mix(f, Qt::black, 0.16 - 0.08 * lv));   // the front edge, less of it when pressed
            p.fillPath(body, g);
            if (lv > 0 && lit.isValid()) {   // light from where the note landed
                QLinearGradient light(k.topLeft(), QPointF(k.left(), k.top() + k.height() * 0.6));
                light.setColorAt(0, withAlpha(lit, std::min(1.0, 0.55 * lv * std::max(0.35, glow))));
                light.setColorAt(1, withAlpha(lit, 0.0));
                p.fillPath(body, light);
            }
            p.setPen(QPen(withAlpha(c.line, 0.85), 1));
            break;
        }
        case ViewerStyle::Flat:
            p.fillPath(body, f);
            p.setPen(QPen(withAlpha(c.line, 0.7), 1));
            break;
        case ViewerStyle::Glass: {
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            g.setColorAt(0.0, withAlpha(f, 0.86));
            g.setColorAt(1.0, mix(f, Qt::black, 0.14));
            p.fillPath(body, g);
            if (lv > 0 && lit.isValid()) {   // the light seen through the key, strongest at its front
                QLinearGradient light(k.bottomLeft(), k.topLeft());
                light.setColorAt(0, withAlpha(lit, std::min(1.0, 0.7 * lv * std::max(0.35, glow))));
                light.setColorAt(1, withAlpha(lit, 0.08 * lv));
                p.fillPath(body, light);
            }
            QLinearGradient shine(k.topLeft(), QPointF(k.left(), k.top() + k.height() * 0.4));
            shine.setColorAt(0, withAlpha(Qt::white, 0.38));
            shine.setColorAt(1, withAlpha(Qt::white, 0.0));
            p.fillRect(QRectF(k.left() + 1.5, k.top(), k.width() - 3, k.height() * 0.4), shine);
            p.setPen(QPen(lv > 0 && lit.isValid() ? withAlpha(lit, 0.5 + 0.4 * lv) : withAlpha(c.line, 0.7), 1));
            break;
        }
        case ViewerStyle::Neon: {
            p.fillPath(body, f);
            const QColor edge = lit.isValid() && lv > 0 ? lit : ViewerStyle::current().keyLightFor(true);
            p.setPen(QPen(withAlpha(edge, lv > 0 ? std::min(1.0, 0.55 + 0.45 * lv) : 0.32), lv > 0 ? 1.6 : 1.0));
            break;
        }
        case ViewerStyle::Minimal:
            if (lv > 0 && lit.isValid()) p.fillPath(body, withAlpha(lit, std::min(1.0, 0.85 * lv)));
            p.setPen(QPen(withAlpha(Theme::p().text, Theme::p().dark ? 0.22 : 0.28), 1));
            break;
        }
        p.setBrush(Qt::NoBrush);
        p.drawPath(body);
        p.restore();
    }

    void black(QPainter& p, int pitch, double lv, const QColor& lit) const {
        const Palette& t = Theme::p();
        const QRectF k = blackRect(pitch, lv);
        const double r = radius * 0.8;
        const QColor f = face(true, lv, lit);
        QPainterPath body;
        body.addRoundedRect(k.adjusted(0, -r, 0, 0), r, r);
        p.save();
        p.setClipRect(QRectF(k.left() - 2, top, k.width() + 6, bh + 4));
        switch (st.keyStyle) {
        case ViewerStyle::Realistic: {
            p.fillPath(body.translated(1.4, 1.8 - lv), withAlpha(Qt::black, (t.dark ? 0.55 : 0.32) * (1.0 - 0.5 * lv)));   // its shadow
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            g.setColorAt(0.0, mix(f, Qt::white, 0.10));
            g.setColorAt(0.25, f);
            const double bevel = std::clamp(1.0 - (0.14 - 0.08 * lv), 0.8, 0.97);
            g.setColorAt(bevel - 0.01, mix(f, Qt::black, 0.15));
            g.setColorAt(bevel, mix(f, Qt::white, 0.20 + 0.15 * lv));   // the front bevel
            g.setColorAt(1.0, mix(f, Qt::white, 0.10));
            p.fillPath(body, g);
            if (lv > 0 && lit.isValid()) {
                QLinearGradient light(k.topLeft(), k.bottomLeft());
                light.setColorAt(0, withAlpha(lit, std::min(1.0, 0.6 * lv * std::max(0.35, glow))));
                light.setColorAt(0.7, withAlpha(lit, 0.0));
                p.fillPath(body, light);
            }
            p.setPen(QPen(withAlpha(Qt::white, 0.08), 1));
            p.drawLine(QPointF(k.left() + 1, k.top() + 1), QPointF(k.left() + 1, k.bottom() - 3));   // a sheen along its edge
            break;
        }
        case ViewerStyle::Flat:
            p.fillPath(body, f);
            break;
        case ViewerStyle::Glass: {
            p.fillPath(body.translated(1.0, 1.4), withAlpha(Qt::black, t.dark ? 0.4 : 0.22));
            QLinearGradient g(k.topLeft(), k.bottomLeft());
            g.setColorAt(0.0, mix(f, Qt::white, 0.06));
            g.setColorAt(1.0, mix(f, Qt::black, 0.2));
            p.fillPath(body, g);
            if (lv > 0 && lit.isValid()) {
                QLinearGradient light(k.bottomLeft(), k.topLeft());
                light.setColorAt(0, withAlpha(lit, std::min(1.0, 0.75 * lv * std::max(0.35, glow))));
                light.setColorAt(1, withAlpha(lit, 0.1 * lv));
                p.fillPath(body, light);
            }
            QLinearGradient shine(k.topLeft(), QPointF(k.left(), k.top() + k.height() * 0.35));
            shine.setColorAt(0, withAlpha(Qt::white, 0.24));
            shine.setColorAt(1, withAlpha(Qt::white, 0.0));
            p.fillRect(QRectF(k.left() + 1, k.top(), k.width() - 2, k.height() * 0.35), shine);
            break;
        }
        case ViewerStyle::Neon: {
            p.fillPath(body, f);
            const QColor edge = lit.isValid() && lv > 0 ? lit : ViewerStyle::current().keyLightFor(true);
            p.setPen(QPen(withAlpha(edge, lv > 0 ? std::min(1.0, 0.6 + 0.4 * lv) : 0.38), lv > 0 ? 1.6 : 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawPath(body);
            break;
        }
        case ViewerStyle::Minimal:
            p.fillPath(body, lv > 0 && lit.isValid() ? mix(withAlpha(t.text, 0.25), lit, std::min(1.0, 0.9 * lv)) : withAlpha(t.text, t.dark ? 0.22 : 0.3));
            break;
        }
        p.restore();
    }

    // The note (C4) and, in its own style, the key that plays it (t).
    void label(QPainter& p, int pitch, double lv, const QColor& lit) const {
        if (!labels.note && !labels.key) return;
        const bool isBlack = Notation::isSharp(pitch);
        const double kw = L.w(pitch);
        QColor bg = face(isBlack, lv, lit);
        if (st.keyStyle == ViewerStyle::Minimal && !(lv > 0 && lit.isValid())) bg = isBlack ? mix(c.bed, Theme::p().text, 0.25) : c.bed;
        const QColor ink = inkOn(bg);
        double y = (isBlack ? top + bh - 1.5 * lv * depth : area.bottom()) - (isBlack ? 0.16 * bh : 4.0);
        if (labels.note && !isBlack && kw >= 10) {
            const QFont f = uiFont(int(namePx), QFont::Medium);
            p.setFont(f);
            const QString name = Notation::noteName(pitch);
            if (QFontMetricsF(f).horizontalAdvance(name) <= kw - 1) {
                p.setPen(withAlpha(ink, pitch % 12 == 0 ? 0.8 : 0.5));   // the Cs a little stronger, to find octaves by
                p.drawText(QRectF(L.x(pitch), y - namePx - 1, kw, namePx + 2), Qt::AlignHCenter | Qt::AlignBottom, name);
            }
            y -= namePx + 3;
        }
        if (labels.key && kw >= 7) {
            p.setFont(isBlack ? sheetFont(int(std::clamp(kw * 0.6, 6.0, 11.0))) : mono);
            const QString key(Notation::keyAt(pitch));
            const QFontMetricsF fm(p.font());
            if (fm.horizontalAdvance(key) <= kw - 1) {
                const QRectF box(L.x(pitch) + (kw - std::max(fm.horizontalAdvance(key) + 6, 10.0)) / 2, y - fm.height(),
                                 std::max(fm.horizontalAdvance(key) + 6, 10.0), fm.height());
                if (!isBlack && box.width() < kw) {   // a small chip, so the key's letter reads apart from the note's name
                    p.setPen(Qt::NoPen);
                    p.setBrush(withAlpha(ink, 0.08));
                    p.drawRoundedRect(box, 3, 3);
                }
                p.setPen(withAlpha(ink, isBlack ? 0.85 : 0.9));
                p.drawText(box, Qt::AlignCenter, key);
            }
        }
    }
};
} // namespace

namespace PianoKeys {
QColor themeKeyColor(bool black) {
    const KeyColors c = keyColors(false);
    return black ? c.black : c.white;
}

int soundingMs(const Timing::Plan& plan, int i) {
    if (i < 0 || i >= plan.notes.size()) return 0;
    const auto& n = plan.notes[i];
    if (n.customHold || plan.sourceTiming) return n.durationMs;
    const int next = i + 1 < plan.notes.size() ? int(plan.notes[i + 1].startMs - n.startMs) : 400;
    const int drawn = std::max(std::min(int(next * 0.85), 1200), std::max(60, n.automatic.lengthMs() + 60));
    // A length given by Note Configuration (letting notes ring, a length of their own): all of it.
    return n.automatic.ownLength ? std::max(drawn, n.durationMs) : drawn;
}

int keySoundingMs(const Timing::Plan& plan, const Notation::Event& e, int i, int step, int key) {
    if (i < 0 || i >= plan.notes.size()) return 0;
    const auto& n = plan.notes[i];
    if (const int own = n.keyDurationMs.value(step).value(key, -1); own >= 0) return own;
    const int whole = soundingMs(plan, i);
    return e.steps.size() > 1 ? std::max(40, n.automatic.stepOffsetMs.value(step + 1, whole) - n.automatic.stepOffsetMs.value(step)) : whole;
}

void paintHorizontal(QPainter& p, const PianoLayout& L, const QRectF& area, bool playing, Cache* cache) {
    if (L.width < 8 || area.height() < 8) return;
    const SoundingKeys& sk = SoundingKeys::instance();
    const KeyPaint k(L, area);
    p.save();
    p.setOpacity(p.opacity() * k.st.keyboardOpacity / 100.0);
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(area.adjusted(-1, 0, 1, 1));
    auto level = [&](int pitch) { return playing ? sk.level(pitch) : 0.0; };
    auto lightOf = [&](int pitch, double lv) { return lv > 0 ? litColor(pitch, true, Notation::isSharp(pitch) ? k.c.black : k.c.white) : QColor(); };

    if (cache) {
        // The keys at rest, from their pictures (made again when anything they show changed).
        const qreal dpr = p.device() ? p.device()->devicePixelRatioF() : 1.0;
        const QSize size = area.size().toSize();
        if (cache->size != size || cache->dpr != dpr || cache->white.isNull()) {
            cache->size = size;
            cache->dpr = dpr;
            cache->white = QPixmap(size * dpr);
            cache->white.setDevicePixelRatio(dpr);
            cache->white.fill(Qt::transparent);
            cache->black = QPixmap(size * dpr);
            cache->black.setDevicePixelRatio(dpr);
            cache->black.fill(Qt::transparent);
            {
                QPainter w(&cache->white);
                w.setRenderHint(QPainter::Antialiasing);
                w.translate(-area.topLeft());
                k.bed(w);
                for (int pitch = L.lo; pitch <= L.hi; ++pitch) if (!Notation::isSharp(pitch)) k.white(w, pitch, 0, {});
                k.lip(w);
                for (int pitch = L.lo; pitch <= L.hi; ++pitch) if (!Notation::isSharp(pitch)) k.label(w, pitch, 0, {});
            }
            {
                QPainter b(&cache->black);
                b.setRenderHint(QPainter::Antialiasing);
                b.translate(-area.topLeft());
                for (int pitch = L.lo; pitch <= L.hi; ++pitch) if (Notation::isSharp(pitch)) { k.black(b, pitch, 0, {}); k.label(b, pitch, 0, {}); }
            }
        }
        p.drawPixmap(area.topLeft(), cache->white);
        // Over them, only what's lit: the white keys sounding (the lip's shadow back over them),
        // then the black keys at rest on their layer, then the black keys sounding.
        QPainterPath litWhites;
        for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
            if (Notation::isSharp(pitch)) continue;
            const double lv = level(pitch);
            if (lv <= 0) continue;
            const QColor lit = lightOf(pitch, lv);
            // The key's whole place first (it sinks, so its rest picture mustn't show above it).
            p.fillRect(QRectF(L.x(pitch), k.top, L.whiteW, k.h + 1), k.c.bed);
            k.white(p, pitch, lv, lit);
            k.label(p, pitch, lv, lit);
            litWhites.addRect(QRectF(L.x(pitch), area.top(), L.whiteW, 10));
        }
        if (!litWhites.isEmpty()) {
            p.save();
            p.setClipPath(litWhites, Qt::IntersectClip);
            k.lip(p);
            p.restore();
        }
        p.drawPixmap(area.topLeft(), cache->black);
        for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
            if (!Notation::isSharp(pitch)) continue;
            const double lv = level(pitch);
            if (lv <= 0) continue;
            const QColor lit = lightOf(pitch, lv);
            k.black(p, pitch, lv, lit);
            k.label(p, pitch, lv, lit);
        }
        p.restore();
        return;
    }
    // Without a cache: every key, each as it is now.
    k.bed(p);
    for (int pitch = L.lo; pitch <= L.hi; ++pitch) if (!Notation::isSharp(pitch)) k.white(p, pitch, level(pitch), lightOf(pitch, level(pitch)));
    k.lip(p);
    for (int pitch = L.lo; pitch <= L.hi; ++pitch) if (Notation::isSharp(pitch)) k.black(p, pitch, level(pitch), lightOf(pitch, level(pitch)));
    for (int pitch = L.lo; pitch <= L.hi; ++pitch) k.label(p, pitch, level(pitch), lightOf(pitch, level(pitch)));
    p.restore();
}

void paintNoteStrip(QPainter& p, const PianoLayout& L, const QRectF& strip, bool playing) {
    if (strip.height() < 6 || L.width < 8) return;
    const Palette& t = Theme::p();
    const KeyColors c = keyColors();
    const SoundingKeys& sk = SoundingKeys::instance();
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(strip);
    p.fillRect(strip, mix(c.bed, Qt::black, 0.25));
    // Where each octave starts, faintly, to find the notes by.
    const QFont small = uiFont(9, QFont::Medium);
    p.setFont(small);
    const QFontMetricsF fm(small);
    for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
        if (pitch % 12 != 0) continue;
        const double x = L.x(pitch);
        p.fillRect(QRectF(x, strip.top() + 3, 1, strip.height() - 6), withAlpha(t.text, 0.12));
        const QString name = Notation::noteName(pitch);
        if (L.whiteW * 2 >= fm.horizontalAdvance(name) + 4) {
            p.setPen(withAlpha(t.text, 0.28));
            p.drawText(QRectF(x + 3, strip.top(), L.whiteW * 2, strip.height()), Qt::AlignLeft | Qt::AlignVCenter, name);
        }
    }
    if (playing) {
        // The sounding notes, each named under its key (where two would overlap, the first is shown).
        QVector<int> lit;
        for (auto it = sk.active().begin(); it != sk.active().end(); ++it) if (L.contains(it.key())) lit << it.key();
        std::sort(lit.begin(), lit.end());
        const QFont bold = uiFont(10, QFont::DemiBold);
        const QFontMetricsF bm(bold);
        p.setFont(bold);
        double lastRight = -1e9;
        for (const int pitch : lit) {
            const QString name = Notation::noteName(pitch);
            const double w = bm.horizontalAdvance(name) + 8;
            const QRectF pill(L.center(pitch) - w / 2, strip.top() + 2, w, strip.height() - 4);
            if (pill.left() < lastRight + 2) continue;
            lastRight = pill.right();
            const QColor fill = litColor(pitch, true, c.bed);
            const double lv = sk.level(pitch);
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(fill, 0.35 + 0.6 * lv));
            p.drawRoundedRect(pill, pill.height() / 2, pill.height() / 2);
            p.setPen(inkOn(mix(c.bed, fill, 0.35 + 0.6 * lv)));
            p.drawText(pill, Qt::AlignCenter, name);
        }
    }
    p.restore();
}

void paintVertical(QPainter& p, const QRectF& area, int lo, int hi, const std::function<QRectF(int)>& rowFor, bool playing, bool facingRight) {
    if (hi < lo || area.width() < 6 || !rowFor) return;
    const ViewerStyle& style = ViewerStyle::current();
    const KeyColors c = keyColors();
    const SoundingKeys& sk = SoundingKeys::instance();
    const Labels labels = labelsWanted();
    const double glow = std::max(0.35, glowAmount());
    p.save();
    p.setOpacity(p.opacity() * style.keyboardOpacity / 100.0);
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(area);
    p.fillRect(area, c.bed);
    const double bw = area.width() * 0.6;
    // White keys under every row, a hairline between B|C and E|F; the keys face the notes (right).
    for (int pitch = lo; pitch <= hi; ++pitch) {
        const QRectF row = rowFor(pitch);
        const QRectF r(area.left(), row.top(), area.width(), row.height());
        const double lv = playing ? sk.level(pitch) : 0.0;
        if (!Notation::isSharp(pitch)) {
            const QColor face = lv > 0 ? mix(c.white, litColor(pitch, false, c.white), 0.45 * lv) : c.white;
            QLinearGradient g(facingRight ? r.topLeft() : r.topRight(), facingRight ? r.topRight() : r.topLeft());
            g.setColorAt(0, mix(face, Qt::black, 0.10));
            g.setColorAt(0.25, face);
            g.setColorAt(1, mix(face, Qt::black, 0.05));
            p.fillRect(r, g);
            if (lv > 0) {
                QLinearGradient light(facingRight ? r.topRight() : r.topLeft(), facingRight ? r.topLeft() : r.topRight());
                light.setColorAt(0, withAlpha(litColor(pitch, false, c.white), std::min(1.0, 0.55 * lv * glow)));
                light.setColorAt(0.6, withAlpha(litColor(pitch, false, c.white), 0.0));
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
        const QColor face = lv > 0 ? mix(c.black, litColor(pitch, false, c.black), 0.62 * lv) : c.black;
        QLinearGradient g(facingRight ? k.topLeft() : k.topRight(), facingRight ? k.topRight() : k.topLeft());
        g.setColorAt(0, mix(face, Qt::white, 0.08));
        g.setColorAt(0.85, face);
        g.setColorAt(0.86, mix(face, Qt::white, 0.18 + 0.12 * lv));   // the front bevel
        g.setColorAt(1, mix(face, Qt::white, 0.08));
        p.fillRect(k, g);
    }
    // Labels, toward the notes: the note's name, then the key that plays it.
    for (int pitch = lo; pitch <= hi; ++pitch) {
        const QRectF row = rowFor(pitch);
        if (row.height() < 8) break;
        const bool black = Notation::isSharp(pitch);
        const double lv = playing ? sk.level(pitch) : 0.0;
        const QColor bg = black ? (lv > 0 ? mix(c.black, litColor(pitch, false, c.black), 0.62 * lv) : c.black)
                                : (lv > 0 ? mix(c.white, litColor(pitch, false, c.white), 0.45 * lv) : c.white);
        const QColor ink = inkOn(bg);
        const int px = int(std::clamp(row.height() * 0.72, 7.0, 11.0));
        // Along the key from its front (by the notes): the key that plays it, then the note's name.
        const double keyFront = facingRight ? (black ? area.left() + bw - 3 : area.right() - 4) : (black ? area.right() - bw + 3 : area.left() + 4);
        double at = keyFront;
        if (labels.key) {
            p.setFont(sheetFont(px));
            p.setPen(withAlpha(ink, 0.9));
            const QString key(Notation::keyAt(pitch));
            const double kw = QFontMetricsF(p.font()).horizontalAdvance(key);
            p.drawText(QRectF(facingRight ? at - kw : at, row.top(), kw + 1, row.height()), Qt::AlignVCenter | (facingRight ? Qt::AlignRight : Qt::AlignLeft), key);
            at += facingRight ? -(kw + 4) : kw + 4;
        }
        if (labels.note && !black) {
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
    // (Finished: the last note plays on to its end.)
    if (shown && (ap.active() || ap.state() == Autoplayer::State::Finished) && last >= 0 && last < count && last == pos - 1)
        return std::min(next, notes[last].startMs + double(SoundingKeys::instance().sinceLastMs()));
    return next;
}
} // namespace PianoKeys

// =============================================================== PianoKeyboard
PianoKeyboard::PianoKeyboard(QWidget* parent) : QWidget(parent), m_doc(&SheetDocument::live()) {
    setObjectName("pianoKeyboard");
    setAccessibleName("Piano keyboard with falling notes");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_frame.setInterval(kFrameMs);
    m_frame.setTimerType(Qt::PreciseTimer);
    connect(&m_frame, &QTimer::timeout, this, [this] { update(); syncFrames(); });
    applyStyle();
    auto& ap = Autoplayer::instance();
    connect(&SoundingKeys::instance(), &SoundingKeys::changed, this, &PianoKeyboard::keysChanged);
    connect(&ap, &Autoplayer::progressChanged, this, [this] { if (onScreen()) { update(); syncFrames(); } });
    connect(&ap, &Autoplayer::stateChanged, this, [this] { if (onScreen()) { update(); syncFrames(); } });
    connect(&ap, &Autoplayer::planChanged, this, qOverload<>(&QWidget::update));
    auto& preview = PianoPreview::instance();
    connect(&preview, &PianoPreview::changed, this, [this] { if (onScreen()) { update(); syncFrames(); } });
    connect(&Theme::instance(), &Theme::changed, this, [this] { m_cache.invalidate(); update(); });
    connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, qOverload<>(&QWidget::update));
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, &PianoKeyboard::applyStyle);
}

void PianoKeyboard::setDocument(SheetDocument* doc) {
    m_doc = doc ? doc : &SheetDocument::live();
    update();
}

void PianoKeyboard::applyStyle() {
    const ViewerStyle& s = ViewerStyle::current();
    m_cache.invalidate();   // the keys at rest are drawn again, in the new style
    if (!m_fill) setFixedHeight(s.keyboardSize + s.fallHeight + (s.noteStrip ? kStripPx : 0));
    update();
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

QSize PianoKeyboard::sizeHint() const {
    const ViewerStyle& s = ViewerStyle::current();
    return {600, s.keyboardSize + s.fallHeight + (s.noteStrip ? kStripPx : 0)};
}

void PianoKeyboard::showEvent(QShowEvent* e) { QWidget::showEvent(e); syncFrames(); }
void PianoKeyboard::hideEvent(QHideEvent* e) { QWidget::hideEvent(e); m_frame.stop(); }

void PianoKeyboard::changeEvent(QEvent* e) {
    QWidget::changeEvent(e);
    if (e->type() == QEvent::DevicePixelRatioChange) m_cache.invalidate();
}

bool PianoKeyboard::onScreen() const { return isVisible() && !(window() && window()->isMinimized()); }

bool PianoKeyboard::playbackShown() const {
    if (!m_doc) return false;
    if (m_doc->isLive()) return true;
    const auto& ap = Autoplayer::instance();
    return !m_doc->dirty() && !m_doc->sheetId().isEmpty() && m_doc->sheetId() == ap.sheetId() && !ap.hasDraft()
        && ap.total() == m_doc->sheet().events.size();
}

PianoLayout PianoKeyboard::layout() const { return PianoLayout::make(0, Notation::keyCount() - 1, 0, width()); }

QRectF PianoKeyboard::stripRect() const {
    if (!ViewerStyle::current().noteStrip || height() < kStripPx * 3) return {};
    return QRectF(0, height() - kStripPx, width(), kStripPx);
}

QRectF PianoKeyboard::keysRect() const {
    const int size = ViewerStyle::current().keyboardSize;
    const double bottom = height() - stripRect().height();
    const int keyH = m_fill ? std::max(24, std::min(size, int(bottom * 0.45))) : std::min(int(bottom), size);
    return QRectF(0, bottom - keyH, width(), keyH);
}

double PianoKeyboard::pxPerMs() const {
    const double ahead = kLookAheadMs * 100.0 / std::max(1, ViewerStyle::current().fallSpeed);
    return std::max(1.0, keysRect().top()) / ahead;
}

// Text sheets have no lengths: a note is drawn up to most of the gap to the next one (as the
// note view draws it); a length of its own, or a MIDI file's, is drawn as it is.
int PianoKeyboard::noteDurationMs(int i) const { return PianoKeys::soundingMs(m_doc->plan(), i); }

// The moment at the keys, in the plan's time. A note just started moves it on from that note's
// start, in real time, up to the next note's: in Automatic the notes keep falling; in Manual the
// next one comes down and waits on its key until you press. Otherwise the next note sits on its
// key. The preview keeps its own time.
double PianoKeyboard::nowMs() const {
    if (!m_doc || m_doc->plan().notes.isEmpty()) return 0;
    if (PianoPreview::instance().playing() && m_doc->isLive()) return PianoPreview::instance().nowMs();
    return PianoKeys::playbackNowMs(m_doc->plan(), playbackShown(), notesEndMs());
}

// When the last of the notes has ended: not always the last one to start (a long note under it).
double PianoKeyboard::notesEndMs() const {
    const auto& notes = m_doc->plan().notes;
    double end = 0;
    for (int i = 0; i < notes.size(); ++i) end = std::max(end, double(notes[i].startMs + noteDurationMs(i)));
    return end + 200;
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
        if (PianoPreview::instance().playing() && m_doc->isLive()) return true;
        // Notes played go on into their keys, whatever the next one waits for; the last ones ring out.
        if (shownPosition() > 0 && SoundingKeys::instance().ringing()) return true;
        if (ap.active()) {
            const auto& notes = m_doc->plan().notes;
            const int pos = std::clamp(ap.position(), 0, int(notes.size()));
            const double next = pos < notes.size() ? notes[pos].startMs : notes.last().startMs + 1000;
            const bool running = ap.automatic() && !ap.armed() && ap.countdown() == 0;
            if (running || nowMs() < next - 0.5) return true;   // falling, or the next note still coming down
        }
    }
    // Ascending: the notes played keep rising until they're out of view.
    const double ahead = kLookAheadMs * 100.0 / std::max(1, ViewerStyle::current().fallSpeed);
    return ViewerStyle::current().pianoMotion == ViewerStyle::Ascending && playbackShown()
        && SoundingKeys::instance().playedWithin(qint64(ahead) + 200);
}

void PianoKeyboard::syncFrames() {
    const bool moving = onScreen() && notesMoving();
    if (moving && !m_frame.isActive()) m_frame.start();
    else if (!moving) m_frame.stop();
}

// Keys going down or up: while the notes move a frame comes anyway; otherwise only the keys,
// the glow above them and the names under them are drawn again.
void PianoKeyboard::keysChanged() {
    if (!onScreen()) return;
    syncFrames();
    if (m_frame.isActive()) return;
    // A key lit or let go: the notes going into it are edged in its light — all of them drawn again.
    const QList<int> lit = SoundingKeys::instance().active().keys();
    const QSet<int> now(lit.begin(), lit.end());
    if (now != m_litShown) {
        m_litShown = now;
        update();
        return;
    }
    const QRectF keys = keysRect();
    const double above = std::max<double>(ViewerStyle::current().glowSize, kHeldPx) + 4.0;
    update(QRectF(0, keys.top() - above, width(), height() - keys.top() + above).toAlignedRect());
}

QRectF PianoKeyboard::noteRect(int index, int step, int key) const { return barFor(index, step, key).rect; }

// A note still to come is where the sheet's time puts it: the next one waits on its key. One
// that's been played goes on into its key by the clock, from when it was really pressed — not by
// the sheet's time, which stands still while the next note waits for you — so nothing of it is
// left over its key once its length is over.
PianoKeyboard::Bar PianoKeyboard::barFor(int index, int step, int key) const {
    if (!m_doc || index < 0 || index >= m_doc->plan().notes.size() || index >= m_doc->sheet().events.size()) return {};
    const auto& n = m_doc->plan().notes[index];
    const Notation::Event& e = m_doc->sheet().events[index];
    if (step >= e.steps.size() || key >= e.steps[step].keys.size()) return {};
    const int pitch = Notation::pitchOf(e.steps[step].keys[key]);
    if (pitch < 0) return {};
    const PianoLayout L = layout();
    const double hit = keysRect().top(), scale = pxPerMs();
    const double inset = Notation::isSharp(pitch) ? 1.0 : 2.0;
    auto column = [&](double top, double bottom) {
        return QRectF(L.x(pitch) + inset, top, L.w(pitch) - 2 * inset, bottom - top).intersected(QRectF(0, 0, width(), hit));
    };
    const double length = std::max(6.0 / scale, double(PianoKeys::keySoundingMs(m_doc->plan(), e, index, step, key)));
    const double offset = n.automatic.stepOffsetMs.value(step) + n.automatic.keyOffsetMs.value(step).value(key);
    double ahead = 0;   // until it reaches its key (ms; less than 0: it's going into it)
    if (const int pos = shownPosition(); index < pos) {
        const SoundingKeys& sk = SoundingKeys::instance();
        const auto started = sk.startedNotes().constFind(index);
        const bool sounds = started != sk.startedNotes().cend() && sk.lastIndex() == pos - 1;
        ahead = sounds ? offset - double(sk.nowMs() - started->at) : -length;
        if (ahead <= -length) {   // over
            if (!playbackShown() || !sk.heldBy(pitch, index)) return {};
            return {column(hit - kHeldPx, hit), sounds ? std::clamp((-ahead - length) / kHeldInMs, 0.01, 1.0) : 1.0};
        }
    } else ahead = n.startMs + offset - nowMs();
    const double bottom = hit - ahead * scale;
    return {column(bottom - length * scale, bottom), 0};
}

void PianoKeyboard::paintEvent(QPaintEvent* ev) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const ViewerStyle& style = ViewerStyle::current();
    const PianoLayout L = layout();
    const QRectF keys = keysRect();
    const QRectF lane(0, 0, width(), keys.top());
    const bool playing = playbackShown();
    const QColor highlight = style.highlightOr(t.accent);
    const double glow = glowAmount();

    // Only the keys' part to draw (a key moved while the notes stood still): the lane's notes
    // far above them are left as they are.
    const bool keysOnly = ev->rect().top() > 0;
    if (lane.height() > 4) {
        const QRectF drawn = keysOnly ? lane.intersected(QRectF(ev->rect())) : lane;
        // The lane: a column for every key — black keys' a shade darker — and a line at every C.
        p.fillRect(drawn, style.background.isValid() ? style.background : t.sheet);
        for (int pitch = L.lo; pitch <= L.hi; ++pitch) {
            if (Notation::isSharp(pitch)) p.fillRect(QRectF(L.x(pitch), drawn.top(), L.blackW, drawn.height()), withAlpha(t.text, t.dark ? 0.03 : 0.035));
            if (pitch % 12 == 0 && pitch > L.lo) p.fillRect(QRectF(L.x(pitch) - 0.5, drawn.top(), 1, drawn.height()), withAlpha(t.border, 0.9));
        }
        const auto& plan = m_doc->plan();
        const auto& events = m_doc->sheet().events;
        const SoundingKeys& sk = SoundingKeys::instance();
        auto colorOf = [&](int pitch, Notation::Syntax kind) {
            if (style.coloring == ViewerStyle::ByPitch) return QColor::fromHsvF((pitch % 12) / 12.0, t.dark ? 0.45 : 0.6, t.dark ? 0.95 : 0.75);
            if (style.coloring == ViewerStyle::Single) return style.noteColor.isValid() ? style.noteColor : t.text;
            return syntaxColor(kind);
        };
        auto kindOf = [](int role) {
            return role == int(SyntaxRole::RunNote) ? Notation::Syntax::CurlyNote
                 : role == int(SyntaxRole::ChordNote) ? Notation::Syntax::SquareNote : Notation::Syntax::Note;
        };
        // A sounding key's light here (the Piano floater's key light, or its note's color).
        const QColor keyLight = style.keyLightFor(true);
        // A note's bar. One that has reached the keys goes into its key with a straight edge (the
        // lane ends at the keys, so the part already played is simply not there) — never a rounded
        // fragment sitting on the key.
        auto drawBar = [&](const QRectF& r, QColor fill, const QColor& edge, bool glowing, bool intoKey) {
            const double rr = std::min(4.0, r.width() / 3) * t.radius;
            const QRectF shape = intoKey ? r.adjusted(0, 0, 0, rr + 2) : r;   // past the clip: no corners at the bottom
            if (glowing && glow > 0) {
                p.setPen(Qt::NoPen);
                p.setBrush(withAlpha(highlight, std::min(1.0, 0.25 * glow)));
                p.drawRoundedRect(shape.adjusted(-2.5, -2.5, 2.5, 2.5), rr + 2, rr + 2);
            }
            QLinearGradient g(r.topLeft(), r.bottomLeft());
            g.setColorAt(0, mix(fill, Qt::white, 0.10));
            g.setColorAt(1, mix(fill, Qt::black, 0.12));
            p.setPen(edge.isValid() ? QPen(edge, 1.2) : QPen(withAlpha(Qt::black, 0.25), 1));
            p.setBrush(g);
            p.drawRoundedRect(shape, rr, rr);
        };
        auto column = [&](int pitch, double top, double bottom) {
            const double inset = Notation::isSharp(pitch) ? 1.0 : 2.0;
            return QRectF(L.x(pitch) + inset, top, L.w(pitch) - 2 * inset, bottom - top);
        };
        p.save();
        p.setClipRect(drawn);
        if (style.pianoMotion == ViewerStyle::Ascending) {
            // Ascending: every key played rises from its key as a bar as long as the key was
            // held — growing while it's still down, drifting up once it's let go.
            if (playing) {
                const qint64 now = sk.nowMs();
                const double scale = pxPerMs(), hit = lane.bottom();
                for (const SoundingKeys::Press& pr : sk.history()) {
                    if (!L.contains(pr.pitch)) continue;
                    const double bottom = hit - (pr.up < 0 ? 0.0 : double(now - pr.up) * scale);
                    if (bottom <= drawn.top()) continue;
                    const double top = std::min(bottom - 4.0, hit - double(now - pr.down) * scale);
                    QColor fill = colorOf(pr.pitch, kindOf(pr.role));
                    if (pr.up >= 0) fill = withAlpha(fill, 0.35 + 0.6 * std::clamp(bottom / hit, 0.0, 1.0));   // fading as it rises
                    drawBar(column(pr.pitch, top, bottom), fill, pr.up < 0 ? keyLight : QColor(), false, false);   // held: in the key light
                }
            }
        } else if (!plan.notes.isEmpty()) {
            const double now = nowMs(), scale = pxPerMs();
            const double until = now + lane.height() / scale;
            const double hit = lane.bottom();
            const int pos = shownPosition();
            // Every note still sounding at the keys — however long ago a long one started — then
            // those on their way to them, up to the first that starts beyond the top.
            QVector<int> inView;
            if (pos > 0) {
                QSet<int> sounding;
                for (auto it = sk.startedNotes().cbegin(); it != sk.startedNotes().cend(); ++it) if (it.key() < pos) sounding.insert(it.key());
                for (const SoundingKeys::Press& pr : sk.history()) if (pr.up < 0 && pr.index >= 0 && pr.index < pos) sounding.insert(pr.index);
                inView = QVector<int>(sounding.cbegin(), sounding.cend());
                std::sort(inView.begin(), inView.end());
            }
            for (int i = std::max(0, pos); i < plan.notes.size() && plan.notes[i].startMs <= until; ++i) inView << i;
            for (const int i : std::as_const(inView)) {
                if (i >= events.size() || i >= plan.notes.size()) break;
                const Notation::Event& e = events[i];
                const bool played = pos >= 0 && i < pos, next = i == pos;
                for (int s = 0; s < e.steps.size(); ++s)
                    for (int k = 0; k < e.steps[s].keys.size(); ++k) {
                        const int pitch = Notation::pitchOf(e.steps[s].keys[k]);
                        if (pitch < 0 || !L.contains(pitch)) continue;
                        // Its true length, from where it starts to where it ends: still to come above
                        // the keys, and once it's reached them the rest of it going into its key — one
                        // continuous bar, whatever the key does meanwhile (held, let go, struck again).
                        const Bar bar = barFor(i, s, k);
                        const QRectF& r = bar.rect;
                        if (r.isEmpty() || r.height() < 1 || !r.intersects(drawn)) continue;
                        const bool intoKey = r.bottom() >= hit - 0.5;
                        // Played and still in view: it's sounding — in full color, edged in the key's
                        // light while its key is lit.
                        const bool sounding = playing && played;
                        const QColor fill = colorOf(pitch, e.run ? Notation::Syntax::CurlyNote
                                                                 : e.steps[s].keys.size() > 1 ? Notation::Syntax::SquareNote : Notation::Syntax::Note);
                        if (bar.held > 0) {   // over, its key still down: light over the key, no piece of a note
                            QLinearGradient light(r.bottomLeft(), r.topLeft());
                            light.setColorAt(0, withAlpha(fill, 0.55 * bar.held));
                            light.setColorAt(1, withAlpha(fill, 0.0));
                            p.fillRect(r, light);
                            continue;
                        }
                        const QColor edge = sounding ? (sk.isActive(pitch) ? keyLight : QColor()) : next ? highlight : QColor();
                        drawBar(r, fill, edge, next && style.glowNotes && !intoKey, intoKey);   // the next note glows as it lands
                    }
            }
        }
        p.restore();
        // Where notes land: a glow over each key as it sounds, as strong and as far up as set.
        if (playing && glow > 0) {
            const double reach = std::min<double>(style.glowSize, lane.height());
            for (auto it = sk.active().begin(); it != sk.active().end(); ++it) {
                const int pitch = it.key();
                if (!L.contains(pitch)) continue;
                const double lv = sk.level(pitch);
                const QColor lit = style.keyHighlight == ViewerStyle::NoteColors ? SyntaxColors::instance().color(SyntaxRole(it.value())) : keyLight;
                QLinearGradient light(QPointF(0, lane.bottom()), QPointF(0, lane.bottom() - reach));
                light.setColorAt(0, withAlpha(lit, std::min(1.0, 0.45 * lv * glow)));
                light.setColorAt(1, withAlpha(lit, 0.0));
                // A little wider than the key, so the light spreads (more for Neon and Glass).
                const double spread = style.keyStyle == ViewerStyle::Neon || style.keyStyle == ViewerStyle::Glass ? L.whiteW * 0.25 : 0.0;
                p.fillRect(QRectF(L.x(pitch) - spread, lane.bottom() - reach, L.w(pitch) + 2 * spread, reach), light);
            }
        }
        p.fillRect(QRectF(0, lane.bottom() - 1, width(), 1), withAlpha(highlight, 0.35));   // the line notes land on
    }
    PianoKeys::paintHorizontal(p, L, keys, playing, &m_cache);
    const QRectF strip = stripRect();
    if (!strip.isEmpty()) PianoKeys::paintNoteStrip(p, L, strip, playing);
}
