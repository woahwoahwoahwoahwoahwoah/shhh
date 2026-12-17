#include "ScoreEdit.h"
#include "MusicXml.h"

#include <algorithm>

namespace Transcribe {

namespace {
// The alteration a note of this letter and octave would have at `offset` in the measure, with no
// sign of its own: the last sign before it on the staff, else the key signature.
int contextAlter(const Score& s, const Note& n, int ignoreId) {
    const int fifths = s.measures.value(n.measure).fifths;
    int alter = keyAlter(n.step, fifths);
    Frac at(-1);
    for (const Note& o : s.notes) {
        if (o.id == ignoreId || o.measure != n.measure || o.staff != n.staff || o.accidental == kNoAccidental) continue;
        if (o.step != n.step || o.octave != n.octave || !(o.offset < n.offset)) continue;
        if (at < o.offset) { at = o.offset; alter = o.accidental; }
    }
    return alter;
}

void touched(Note& n) {
    if (!n.added) n.edited = true;
}

Hand handForStaff(int staff) { return staff == 1 ? Hand::Right : staff == 2 ? Hand::Left : Hand::Unknown; }

void respell(Score& s, Note& n, int midi) {
    QChar step;
    int alter = 0, octave = 4;
    spell(midi, s.measures.value(n.measure).fifths, &step, &alter, &octave);
    n.step = step;
    n.octave = octave;
    n.alter = alter;
    n.midi = midi;
    n.accidental = alter == contextAlter(s, n, n.id) ? kNoAccidental : alter;
}
} // namespace

bool setPitch(Score* score, int noteId, int midi) {
    if (!score || midi < 21 || midi > 108) return false;
    Note* n = score->find(noteId);
    if (!n) return false;
    if (n->midi == midi) return true;
    respell(*score, *n, midi);
    touched(*n);
    score->sort();
    return true;
}

bool moveOctave(Score* score, int noteId, int octaves) {
    if (!score) return false;
    Note* n = score->find(noteId);
    if (!n || octaves == 0) return n != nullptr;
    const int midi = n->midi + 12 * octaves;
    if (midi < 21 || midi > 108) return false;
    n->octave += octaves;
    n->midi = midi;
    touched(*n);
    score->sort();
    return true;
}

bool setAlteration(Score* score, int noteId, int alter) {
    if (!score || alter < -2 || alter > 2) return false;
    Note* n = score->find(noteId);
    if (!n) return false;
    const int midi = midiOf(n->step, alter, n->octave);
    if (midi < 21 || midi > 108) return false;
    n->alter = alter;
    n->accidental = alter;
    n->midi = midi;
    touched(*n);
    // The sign holds for the same letter and octave later in the measure, until another sign.
    const Note at = *n;
    QVector<int> later;
    for (int i = 0; i < score->notes.size(); ++i) {
        const Note& o = score->notes[i];
        if (o.id != at.id && o.measure == at.measure && o.staff == at.staff && o.step == at.step && o.octave == at.octave && at.offset < o.offset)
            later << i;
    }
    std::sort(later.begin(), later.end(), [score](int a, int b) { return score->notes[a].offset < score->notes[b].offset; });
    for (int i : later) {
        Note& o = score->notes[i];
        if (o.accidental != kNoAccidental) break;
        if (o.alter == alter) continue;
        o.alter = alter;
        o.midi = midiOf(o.step, alter, o.octave);
        touched(o);
    }
    score->sort();
    return true;
}

bool setDuration(Score* score, int noteId, const Frac& quarters) {
    if (!score || !(Frac() < quarters) || Frac(16) < quarters) return false;
    Note* n = score->find(noteId);
    if (!n) return false;
    n->duration = quarters;
    QString type;
    int dots = 0;
    if (noteValue(quarters, &type, &dots)) { n->type = type; n->dots = dots; }
    n->tieParts = 1;
    touched(*n);
    return true;
}

bool setStart(Score* score, int noteId, int measure, const Frac& offset) {
    if (!score || measure < 0 || measure >= score->measures.size() || offset < Frac()) return false;
    const Measure& m = score->measures[measure];
    const Frac length = Frac() < m.length ? m.length : m.expected;
    if (!(offset < length)) return false;
    Note* n = score->find(noteId);
    if (!n) return false;
    const bool newMeasure = n->measure != measure;
    n->measure = measure;
    n->offset = offset;
    if (newMeasure) respell(*score, *n, n->midi);   // the key there may differ
    n->page = newMeasure ? -1 : n->page;            // no longer where it was printed
    touched(*n);
    score->sort();
    return true;
}

bool setStaff(Score* score, int noteId, int staff) {
    if (!score || staff < 1 || staff > 2) return false;
    Note* n = score->find(noteId);
    if (!n) return false;
    n->staff = staff;
    n->hand = handForStaff(staff);
    touched(*n);
    score->sort();
    return true;
}

bool setHand(Score* score, int noteId, Hand hand) {
    if (!score || hand == Hand::Unknown) return false;
    Note* n = score->find(noteId);
    if (!n) return false;
    n->hand = hand;
    touched(*n);
    return true;
}

bool removeNote(Score* score, int noteId) {
    if (!score) return false;
    const int i = score->indexOf(noteId);
    if (i < 0) return false;
    score->notes.removeAt(i);
    return true;
}

int addNote(Score* score, int measure, const Frac& offset, int midi, const Frac& duration, int staff) {
    if (!score || measure < 0 || measure >= score->measures.size() || midi < 21 || midi > 108 || staff < 1 || staff > 2) return 0;
    if (offset < Frac() || !(Frac() < duration) || Frac(16) < duration) return 0;
    const Measure& m = score->measures[measure];
    const Frac length = Frac() < m.length ? m.length : m.expected;
    if (!(offset < length)) return 0;
    Note n;
    n.id = score->nextId++;
    n.measure = measure;
    n.offset = offset;
    n.duration = duration;
    n.staff = staff;
    n.voice = staff == 1 ? 1 : 5;
    n.hand = handForStaff(staff);
    n.added = true;
    n.engineScore = -1;
    // As loud as the notes around it.
    int sum = 0, count = 0;
    for (const Note& o : score->notes) if (o.measure == measure && o.staff == staff) { sum += o.velocity; ++count; }
    n.velocity = count ? sum / count : 80;
    QString type;
    int dots = 0;
    if (noteValue(duration, &type, &dots)) { n.type = type; n.dots = dots; }
    respell(*score, n, midi);
    score->notes << n;
    score->sort();
    return n.id;
}

bool setTempo(Score* score, int measure, double bpm) {
    if (!score || measure < 0 || measure >= std::max(1, int(score->measures.size())) || bpm < 20 || bpm > 400) return false;
    for (Tempo& t : score->tempos)
        if (t.measure == measure && t.offset == Frac()) { t.bpm = bpm; t.source = QStringLiteral("you"); return true; }
    if (score->tempos.isEmpty() || measure == 0) {
        // The first tempo applies from the start.
        if (!score->tempos.isEmpty() && score->tempos.first().measure == 0 && score->tempos.first().offset == Frac()) return false;
        score->tempos.prepend(Tempo{0, Frac(), bpm, QStringLiteral("you")});
        return true;
    }
    score->tempos << Tempo{measure, Frac(), bpm, QStringLiteral("you")};
    std::stable_sort(score->tempos.begin(), score->tempos.end(), [](const Tempo& a, const Tempo& b) {
        return a.measure != b.measure ? a.measure < b.measure : a.offset < b.offset;
    });
    return true;
}

bool removeTempo(Score* score, int index) {
    if (!score || index <= 0 || index >= score->tempos.size()) return false;
    score->tempos.removeAt(index);
    return true;
}

} // namespace Transcribe
