#include "OctaveMarks.h"
#include "MidiDevices.h"
#include "Preferences.h"
#include "SheetDocument.h"
#include "SheetStore.h"
#include "Autoplayer.h"

namespace OctaveMarks {

Context Context::current() {
    Context c;
    c.midiOut = MidiDevices::instance().outputStatus() == MidiDevices::Status::Connected;
    c.fullKeyboard = Autoplayer::instance().fullKeyboard();
    c.smart = Preferences::instance().smartTranspose();
    return c;
}

Context Context::forSheet(const QString& id) {
    Context c = current();
    const SheetEntry* e = id.isEmpty() ? nullptr : SheetStore::instance().find(id);
    c.fullKeyboard = Preferences::instance().fullKeyboard() || (e && e->keys88);
    return c;
}

int offset(int truePitch, int keyNote, const Context& c) {
    if (truePitch < 0 || keyNote < 0 || truePitch == keyNote) return 0;
    const int heard = c.midiOut ? Notation::outputNote(truePitch, keyNote, c.fullKeyboard, c.smart) : c.smart ? keyNote : truePitch;
    return Notation::octaveOffset(heard, keyNote);
}

int offset(const Notation::Step& s, int k, const Context& c) {
    if (k < 0 || k >= s.keys.size()) return 0;
    const int p = Notation::pitchOf(s.keys[k]);
    if (p < 0) return 0;
    return offset(Notation::midiOf(s, k), Notation::kMidiOffset + p, c);
}

int offsetForPitch(const Notation::Event& e, int pitch, const Context& c) {
    for (const Notation::Step& s : e.steps)
        for (int k = 0; k < s.keys.size(); ++k)
            if (Notation::pitchOf(s.keys[k]) == pitch) return offset(s, k, c);
    return 0;
}

QVector<int> perKey(const Notation::Event& e, const Context& c) {
    QVector<int> out;
    for (const Notation::Step& s : e.steps)
        for (int k = 0; k < s.keys.size(); ++k) out << offset(s, k, c);
    return out;
}

QVector<QPair<int, int>> inText(const Notation::Sheet& played, const QString& display, const Context& c) {
    QVector<QPair<int, int>> out;
    for (const Notation::Event& e : played.events) {
        QVector<QPair<QChar, int>> keys;
        bool any = false;
        for (const Notation::Step& s : e.steps)
            for (int k = 0; k < s.keys.size(); ++k) {
                const int o = offset(s, k, c);
                any |= o != 0;
                keys.push_back({s.keys[k], o});
            }
        if (!any) continue;
        const int from = std::max(0, e.start), to = std::min<int>(e.start + e.length, int(display.size()));
        int j = 0;
        for (int at = from; at < to && j < keys.size(); ++at) {
            const QChar ch = display[at];
            if (!Notation::isNote(ch) || ch != keys[j].first) continue;
            if (keys[j].second != 0) out.push_back({at, keys[j].second});
            ++j;
        }
    }
    return out;
}

QVector<QPair<int, int>> forStored(const QString& text, const QJsonObject& timing, const Context& c) {
    if (timing.isEmpty() || text.trimmed().isEmpty()) return {};
    const SheetPlan::Prepared p = SheetPlan::prepare(text, SheetPlan::withMutedTracks(timing, {}), 0);
    if (!p.source.valid) return {};
    return inText(p.played, text, c);
}

QString label(int offset) {
    if (offset == 0) return {};
    return offset > 0 ? QStringLiteral("+%1").arg(offset) : QStringLiteral("(\u2212%1)").arg(-offset);
}

}
