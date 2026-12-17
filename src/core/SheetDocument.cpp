#include "SheetDocument.h"
#include "Autoplayer.h"
#include "Humanizer.h"
#include "Preferences.h"

#include <QHash>
#include <QJsonDocument>

// ================================================================ SheetPlan
namespace SheetPlan {

Prepared prepare(const QString& text, const QJsonObject& timing, int shift) {
    Prepared p;
    p.parsed = Notation::parse(text);
    const bool keep = Preferences::instance().keepInRange();
    p.played = Notation::transpose(p.parsed, shift, &p.dropped, keep, &p.folded);
    p.display = Notation::transposeText(text, p.parsed, shift, keep);
    p.source = Timing::sourceFor(timing, text, int(p.parsed.events.size()));
    // Played events keep their source span, which maps them back to the original notation.
    QHash<int, int> byStart;
    for (int i = 0; i < p.parsed.events.size(); ++i) byStart.insert(p.parsed.events[i].start, i);
    for (const auto& ev : p.played.events) p.sourceIndex << byStart.value(ev.start, -1);
    return p;
}

QVector<Timing::Section> sections(const QVector<NoteLabel>& labels, const QStringList& ids) {
    QVector<Timing::Section> out;
    auto indexOf = [&](const QString& id, int hint) {
        if (hint >= 0 && hint < ids.size() && ids[hint] == id) return hint;
        const int i = int(ids.indexOf(id));
        return i >= 0 ? i : (hint >= 0 && hint < ids.size() ? hint : -1);
    };
    const HumanizerStore& hs = HumanizerStore::instance();
    for (const NoteLabel& l : labels) {
        if (!l.section() || (l.manualHumanizer.isEmpty() && l.autoHumanizer.isEmpty())) continue;
        Timing::Section s;
        s.first = indexOf(l.noteId, l.index);
        s.last = indexOf(l.endNoteId, l.endIndex);
        if (s.first < 0 || s.last < s.first) continue;
        if (const ManualProfile* m = hs.findManual(l.manualHumanizer)) { s.hasManual = true; s.manual = *m; }
        if (const AutoProfile* a = hs.findAuto(l.autoHumanizer)) { s.hasAuto = true; s.automatic = *a; }
        if (s.hasManual || s.hasAuto) out << s;
    }
    return out;
}

Timing::Input input(const Prepared& p, const QString& text, const DelayProfile& manual, const DelayProfile& automatic,
                    const QVector<NoteLabel>& labels, quint64 seed) {
    const Preferences& prefs = Preferences::instance();
    Timing::Input in;
    in.text = text;
    in.sheet = &p.played;
    in.source = p.source;
    in.sourceIndex = p.sourceIndex;
    in.manual = HumanizerStore::instance().manual();
    in.automatic = HumanizerStore::instance().automatic();
    in.manualDelays = manual;
    in.autoDelays = automatic;
    in.seed = seed;
    in.holdMs = prefs.holdMs();
    in.speedPercent = prefs.speedPercent();
    in.original = prefs.originalTiming();
    in.natural = prefs.natural();
    in.keyLengths = prefs.chordKeyLengths();
    in.sections = sections(labels, Timing::noteIds(text, p.played));
    return in;
}
} // namespace SheetPlan

// ============================================================ SheetDocument
namespace {
QJsonObject withoutStamp(const DelayProfile& p) {
    QJsonObject o = p.toJson();
    o.remove("modified");
    return o;
}
bool sameProfile(const DelayProfile& a, const DelayProfile& b) { return withoutStamp(a) == withoutStamp(b); }

DelayProfile storedProfile(const QString& id) {
    if (const DelayProfile* p = DelayStore::instance().find(id)) return *p;
    return {};
}
} // namespace

SheetDocument& SheetDocument::live() {
    static SheetDocument d(true, nullptr);
    return d;
}

SheetDocument::SheetDocument(QObject* parent) : SheetDocument(false, parent) {}

SheetDocument::SheetDocument(bool live, QObject* parent) : QObject(parent), m_live(live) {
    auto& ap = Autoplayer::instance();
    if (m_live) {
        // While an edit is committed the changes it causes are announced once, at its end.
        connect(&ap, &Autoplayer::planChanged, this, [this] { invalidate(); if (!m_committing) emit changed(); });
        connect(&ap, &Autoplayer::sheetChanged, this, [this] {
            invalidate();
            if (m_committing) return;
            emit reloaded();
            emit changed();
        });
        auto refresh = [this] { if (!m_committing) { invalidate(); emit changed(); } };
        connect(&DelayStore::instance(), &DelayStore::changed, this, refresh);
        connect(&SheetStateStore::instance(), &SheetStateStore::changed, this, refresh);
        connect(&SheetStore::instance(), &SheetStore::changed, this, refresh);
        return;
    }
    // A draft follows the Humanizer and playback settings like everything else.
    connect(&ap, &Autoplayer::planChanged, this, [this] { if (!m_sheetId.isEmpty() || !m_state.text.isEmpty()) rebuild(); });
    load();
}

void SheetDocument::invalidate() { m_valid = false; }

QString SheetDocument::sheetId() const {
    if (!m_live) return m_sheetId;
    const auto& ap = Autoplayer::instance();
    return ap.hasDraft() ? QString() : ap.sheetId();
}

QString SheetDocument::name() const { return m_live ? Autoplayer::instance().sheetName() : m_name; }

const DocState& SheetDocument::state() const {
    if (!m_live || m_valid) return m_state;
    const auto& ap = Autoplayer::instance();
    DocState s;
    s.text = ap.text();
    const QString id = sheetId();
    if (const SheetEntry* e = id.isEmpty() ? nullptr : SheetStore::instance().find(id)) s.timing = e->timing;
    s.state = SheetStateStore::instance().get(ap.sheetId());
    s.manual = storedProfile(s.state.manualDelays);
    s.automatic = storedProfile(s.state.autoDelays);
    m_state = s;
    m_valid = true;
    return m_state;
}

const Notation::Sheet& SheetDocument::sheet() const { return m_live ? Autoplayer::instance().sheet() : m_prep.played; }
const Timing::Plan& SheetDocument::plan() const { return m_live ? Autoplayer::instance().plan() : m_plan; }

QStringList SheetDocument::noteIds() const {
    QStringList ids;
    for (const auto& n : plan().notes) ids << n.id;
    return ids;
}

bool SheetDocument::editable(QString* why) const {
    auto fail = [&](const QString& m) { if (why) *why = m; return false; };
    if (!m_live) return m_state.text.trimmed().isEmpty() ? fail(QStringLiteral("Load a sheet first")) : true;
    const auto& ap = Autoplayer::instance();
    if (ap.text().trimmed().isEmpty()) return fail(QStringLiteral("Load a sheet first"));
    if (ap.hasDraft() || !SheetStore::instance().find(ap.sheetId()))
        return fail(QStringLiteral("Save the sheet to your library to edit its notes here — or open it in the Sheet Editor"));
    return true;
}

// Writes a state into a library sheet: only what differs, creating note settings profiles
// when notes get settings for the first time.
bool SheetDocument::writeToLibrary(const QString& sheetId, const QString& name, const DocState& s, const DocState*, QString* error) {
    const SheetEntry* e = SheetStore::instance().find(sheetId);
    if (!e) { if (error) *error = QStringLiteral("That sheet no longer exists"); return false; }
    if (e->text != s.text && !SheetStore::instance().update(sheetId, e->name, s.text, error)) return false;
    if (SheetStore::instance().find(sheetId)->timing != s.timing) SheetStore::instance().setTiming(sheetId, s.timing);
    SheetState st = s.state;
    auto keep = [&](DelayProfile p, bool automatic) -> QString {
        if (p.id.isEmpty() && p.notes.isEmpty() && p.groups.isEmpty()) return {};
        if (p.id.isEmpty() || !DelayStore::instance().find(p.id)) {
            const QString nid = DelayStore::instance().create(QStringLiteral("%1 — %2").arg(name, automatic ? "Automatic" : "Manual"));
            p.name = DelayStore::instance().find(nid)->name;
            p.id = nid;
        }
        if (!sameProfile(p, storedProfile(p.id))) DelayStore::instance().save(p);
        return p.id;
    };
    if (!s.manual.id.isEmpty() && s.manual.id == s.automatic.id && DelayStore::instance().find(s.manual.id)) {
        // One profile used by both modes: keep whichever copy changed.
        const DelayProfile stored = storedProfile(s.manual.id);
        DelayStore::instance().save(!sameProfile(s.automatic, stored) ? s.automatic : s.manual);
        st.manualDelays = st.autoDelays = s.manual.id;
    } else {
        st.manualDelays = keep(s.manual, false);
        st.autoDelays = keep(s.automatic, true);
    }
    SheetStateStore::instance().set(sheetId, st);
    return true;
}

bool SheetDocument::commit(const DocState& s, QString* error) {
    if (!m_live) {
        m_state = s;
        // The working copy's profiles name themselves after the sheet when first saved.
        const bool was = m_dirty;
        m_dirty = true;
        rebuild();
        if (!was) emit dirtyChanged(true);
        return true;
    }
    QString why;
    if (!editable(&why)) { if (error) *error = why; return false; }
    const QString id = sheetId();
    m_committing = true;
    // The sheet, its settings and its note settings are written one after another: the plan is
    // made once for all of them, and the change announced once.
    auto& ap = Autoplayer::instance();
    ap.holdPlan();
    const bool ok = writeToLibrary(id, name(), s, &state(), error);
    ap.reloadIfCurrent(id);
    ap.releasePlan();
    m_committing = false;
    invalidate();
    emit changed();
    return ok;
}

DocState SheetDocument::remapped(const DocState& from, const NoteEdit::Result& r) {
    DocState s = from;
    s.text = r.text;
    s.timing = NoteEdit::remapTiming(from.timing, r);
    const QStringList oldIds = NoteEdit::idsFor(r.oldText, r.shift), newIds = NoteEdit::idsFor(r.text, r.shift);
    s.manual = NoteEdit::remapProfile(from.manual, oldIds, newIds, r.map);
    s.automatic = NoteEdit::remapProfile(from.automatic, oldIds, newIds, r.map);
    s.state = NoteEdit::remapState(from.state, newIds, r.map);
    return s;
}

bool SheetDocument::applyEdit(const NoteEdit::Result& r, QString* error) {
    if (!r.ok) { if (error) *error = r.error.isEmpty() ? QStringLiteral("Nothing to change") : r.error; return false; }
    if (state().text != r.oldText) { if (error) *error = QStringLiteral("The sheet changed meanwhile; try again"); return false; }
    auto& ap = Autoplayer::instance();
    const int position = m_live ? ap.position() : -1;
    if (!commit(remapped(state(), r), error)) return false;
    if (m_live && position > 0) {
        const int to = NoteEdit::mapForward(r.map, position, ap.total());
        if (to < ap.total() && to != ap.position()) ap.seek(to);
    }
    return true;
}

DocState SheetDocument::withProfile(bool automatic, const DelayProfile& p) const {
    DocState s = state();
    (automatic ? s.automatic : s.manual) = p;
    return s;
}

// ------------------------------------------------------------------ drafts
void SheetDocument::rebuild() {
    m_prep = SheetPlan::prepare(m_state.text, m_state.timing, Preferences::instance().pitchShift());
    m_plan = Timing::resolve(SheetPlan::input(m_prep, m_state.text, m_state.manual, m_state.automatic, m_state.state.labels,
                                              Autoplayer::instance().seed()));
    emit changed();
}

bool SheetDocument::outOfDate() const {
    if (m_live || m_sheetId.isEmpty()) return false;
    const SheetEntry* e = SheetStore::instance().find(m_sheetId);
    return !e || e->text != m_loadedText;
}

void SheetDocument::load() {
    if (m_live) return;
    const SheetDocument& source = live();
    const auto& ap = Autoplayer::instance();
    m_sheetId = source.sheetId();
    m_name = ap.sheetName();
    m_state = source.state();
    m_origin = m_state;
    const SheetEntry* e = m_sheetId.isEmpty() ? nullptr : SheetStore::instance().find(m_sheetId);
    m_loadedText = e ? e->text : QString();
    const bool was = m_dirty;
    m_dirty = false;
    rebuild();
    if (was) emit dirtyChanged(false);
    emit reloaded();
}

void SheetDocument::loadSheet(const QString& sheetId, const QString& text) {
    if (m_live) return;
    const SheetEntry* e = sheetId.isEmpty() ? nullptr : SheetStore::instance().find(sheetId);
    m_sheetId = e ? sheetId : QString();
    m_name = e ? e->name : QString();
    DocState s;
    s.text = text;
    if (e) {
        s.timing = e->timing;
        s.state = SheetStateStore::instance().get(sheetId);
        s.manual = storedProfile(s.state.manualDelays);
        s.automatic = storedProfile(s.state.autoDelays);
    }
    m_state = s;
    m_origin = s;
    m_loadedText = e ? e->text : QString();
    const bool was = m_dirty;
    m_dirty = false;
    rebuild();
    if (was) emit dirtyChanged(false);
    emit reloaded();
}

void SheetDocument::setText(const QString& text) {
    if (m_live || text == m_state.text) return;
    m_state.text = text;
    const bool was = m_dirty;
    m_dirty = true;
    rebuild();
    if (!was) emit dirtyChanged(true);
    emit reloaded();   // positions changed under any selection or undo step: start fresh
}

void SheetDocument::setSheetId(const QString& sheetId) {
    if (m_live) return;
    m_sheetId = sheetId;
    if (const SheetEntry* e = SheetStore::instance().find(sheetId)) m_name = e->name;
}

bool SheetDocument::save(QString* error) {
    if (m_live) return true;
    if (m_sheetId.isEmpty() || !SheetStore::instance().find(m_sheetId)) {
        if (error) *error = QStringLiteral("This sheet isn't in your library — use Save as");
        return false;
    }
    if (!writeToLibrary(m_sheetId, m_name, m_state, nullptr, error)) return false;
    Autoplayer::instance().reloadIfCurrent(m_sheetId);
    m_state = live().sheetId() == m_sheetId ? live().state() : m_state;
    m_origin = m_state;
    m_loadedText = m_state.text;
    m_dirty = false;
    rebuild();
    emit dirtyChanged(false);
    return true;
}

QString SheetDocument::saveAs(const SheetMeta& meta, QString* error) {
    if (m_live) return {};
    const QString name = SheetStore::instance().uniqueName(meta.name.simplified().isEmpty() ? m_name : meta.name.simplified());
    const QString id = SheetStore::instance().create(name, m_state.text, error);
    if (id.isEmpty()) return {};
    SheetMeta m = meta;
    m.name = name;
    SheetStore::instance().setMeta(id, m);
    // The copy gets note settings profiles of its own, so editing one sheet never changes the other.
    DocState s = m_state;
    s.manual.id.clear();
    s.automatic.id.clear();
    s.state.lastPosition = 0;
    if (!writeToLibrary(id, name, s, nullptr, error)) return {};
    m_sheetId = id;
    m_name = name;
    const SheetState st = SheetStateStore::instance().get(id);
    m_state.state = st;
    m_state.manual = storedProfile(st.manualDelays);
    m_state.automatic = storedProfile(st.autoDelays);
    m_state.timing = SheetStore::instance().find(id)->timing;
    m_origin = m_state;
    m_loadedText = m_state.text;
    m_dirty = false;
    rebuild();
    emit dirtyChanged(false);
    return id;
}
