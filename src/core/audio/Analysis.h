#pragma once
#include "Transcription.h"

namespace Audio {

struct Found {
    QVector<Note> notes;
    int leftShort = 0;
    int leftAttackless = 0;
    int heldAsOne = 0;
};

Found findNotes(const Activations& a, const Settings& s);

void assess(Transcription* t, const Settings& s);

Beats findBeats(const Activations& a, const QVector<Note>& notes, const Settings& s, double duration);

QStringList limitations(const Transcription& t, const Waveform& w, const Settings& s);

Transcription analyze(const Activations& a, const Waveform& w, const Settings& s);

struct Limits {
    double probable, asked, backed;
    explicit Limits(int detection);
    bool likely(double attack, double weighed) const { return attack > probable && weighed > backed; }
    bool passes(double attack, double weighed) const { return likely(attack, weighed) && attack >= asked; }
};
Found choose(const Heard& heard, const Activations& second, const Settings& s, int* leftUnsure = nullptr);
Transcription refine(const Heard& heard, const Activations& second, const Waveform& w, const Settings& s, double duration);

Activations synthesize(const QVector<Note>& notes, double duration);

double startHeard(const Activations& a, int midi, double at, double within = 0.06);

struct Echo { double onset = 0, sound = 0, before = 0; bool known = false; };
Echo echoOf(const Activations& a, const Note& n);

QVector<double> weigh(QVector<Note>* notes, const Activations& second, const QVector<double>& struck = {});

}
