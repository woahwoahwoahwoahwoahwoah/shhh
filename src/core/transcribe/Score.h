#pragma once
#include <QJsonObject>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

// Transcribe's intermediate representation of a piano score: what was recognized on the page,
// as music — notes with their written spelling and sounding pitch, where they start inside
// their measure, how long they sound, which staff and hand they belong to, how sure the
// recognition is, and where they're printed. Corrections are made here; MIDI and the shhh
// sheet are generated from it. Time is exact (fractions of a quarter note), never rounded.
namespace Transcribe {

// An exact time or duration in quarter notes: num/den, always reduced, den > 0.
struct Frac {
    qint64 num = 0, den = 1;
    Frac() = default;
    Frac(qint64 n, qint64 d = 1);
    double value() const { return double(num) / double(den); }
    Frac operator+(const Frac& o) const;
    Frac operator-(const Frac& o) const;
    Frac operator*(const Frac& o) const;
    Frac operator/(const Frac& o) const;
    Frac& operator+=(const Frac& o) { return *this = *this + o; }
    Frac& operator-=(const Frac& o) { return *this = *this - o; }
    bool operator==(const Frac& o) const { return num == o.num && den == o.den; }
    bool operator!=(const Frac& o) const { return !(*this == o); }
    bool operator<(const Frac& o) const;
    bool operator<=(const Frac& o) const { return !(o < *this); }
    bool operator>(const Frac& o) const { return o < *this; }
    bool operator>=(const Frac& o) const { return !(*this < o); }
    QString toString() const;                 // "3/2"
    static Frac fromString(const QString& s); // "3/2", "2", "0.5" (as written by toString)
};

enum class Hand { Unknown, Right, Left };
enum class Confidence { High, Medium, Low };
QString handName(Hand h);
QString confidenceName(Confidence c);

// A printed accidental: none, or a sign that sets the alteration (-2 … 2; 0 is a natural).
constexpr int kNoAccidental = 99;

struct Note {
    int id = 0;                  // stable within the score: corrections and links refer to it
    // Written spelling and sounding pitch.
    QChar step = QLatin1Char('C');
    int octave = 4;
    int alter = 0;               // sounding alteration: key signature and accidentals applied
    int accidental = kNoAccidental;   // the sign printed before the note, if any
    int midi = 60;               // sounding MIDI pitch
    // Time, inside the measure it starts in.
    int measure = 0;             // index into Score::measures
    Frac offset;                 // from the start of the measure, in quarters
    Frac duration;               // how long it sounds (tied notes joined), in quarters
    QString type;                // written value of its first part: "quarter", "eighth"…
    int dots = 0;
    int tieParts = 1;            // written notes joined by ties into this one
    bool grace = false;
    int staff = 1;               // 1 = upper (treble), 2 = lower (bass), 3… more staves
    int voice = 1;
    Hand hand = Hand::Unknown;
    int velocity = 80;
    // Recognition.
    double engineScore = -1;     // the engine's own confidence for the note head, 0–1 (-1: not given)
    Confidence confidence = Confidence::High;
    QStringList doubts;          // why it may be wrong, in plain words
    QStringList readDoubts;      // found while reading it (a tie with nothing on one side): kept by every check
    int page = -1;               // where it's printed: page (0-based, of the PDF) and box in page fractions
    QRectF box;
    bool edited = false;         // changed in review
    bool added = false;          // added in review
    QString name() const;        // "E♭5"
};

struct Rest {
    int measure = 0;
    Frac offset, duration;
    int staff = 1;
    int page = -1;
    QRectF box;
};

// A note head the recognizer saw on the page but couldn't fit into the rhythm: where it's printed, and
// the line or space it sits on (its letter and octave, by the clef of the notes around it).
struct LooseHead {
    int staff = 1;
    QChar step;                  // null: the staff's clef couldn't be told
    int octave = 4;
    int kind = 0;                // 0 filled (a quarter or shorter), 1 hollow (a half), 2 a whole note
    double grade = -1;           // the engine's confidence for it, 0–1
    bool sureStaff = true;       // every note around it agrees on the clef
    int accidental = kNoAccidental;   // the sign printed before it, if any
    int page = -1;
    QRectF box;                  // page fractions
};

struct Measure {
    QString number;              // as printed ("1", "12", "X1" for a pickup)
    Frac length;                 // as filled by its notes and rests (the longest staff)
    Frac expected;               // as its time signature says
    int beats = 4, beatType = 4;
    int fifths = 0;              // key signature: sharps (+) or flats (-)
    int page = -1, system = -1;  // where it's printed
    bool implicit = false;       // a pickup or a measure that doesn't count
    bool repeatStart = false;    // |:
    int repeatEnd = 0;           // :| played this many times in all (0: no repeat)
    QList<int> endings;          // a volta bracket over it: the passes it's played on
    QRectF box;                  // its place on the page (page fractions), when known
    int unplacedHeads = 0;       // note heads the recognizer saw in it but couldn't fit into its rhythm
    QVector<LooseHead> loose;    // …and those heads themselves (Advanced Auto-Check suggests them)
};

struct Tempo {
    int measure = 0;
    Frac offset;
    double bpm = 100;            // quarter notes per minute
    QString source;              // "score" (a mark on the page), "text" (its number, the note it counts unread),
                                 // "words" ("Allegro"), "setting" (none on the page), "you"
};

// What else was read: dynamics, pedal, hairpins, articulation, words. Kept for review and
// (pedal, dynamics) for the MIDI; never for the shhh sheet's timing.
struct Marking {
    int measure = 0;
    Frac offset;
    int staff = 1;
    QString kind;                // "dynamics", "pedal", "wedge", "words", "articulation", "repeat"
    QString text;                // "f", "start", "crescendo", "Allegro", "staccato"…
};

struct Issue {
    int measure = -1;            // -1: the whole score
    int staff = 0;               // 0: every staff
    Confidence level = Confidence::Medium;
    QString text;
};

struct Score {
    QString title;
    QString engine;              // "Audiveris 5.11.0"
    int pages = 0;               // pages read
    QVector<Measure> measures;
    QVector<Note> notes;         // in time order: measure, offset, staff, pitch
    QVector<Rest> rests;
    QVector<Tempo> tempos;       // in time order; the first applies from the start
    QVector<Marking> markings;
    QVector<Issue> issues;       // from validation
    int nextId = 1;

    bool isEmpty() const { return notes.isEmpty(); }
    int indexOf(int noteId) const;
    const Note* find(int noteId) const;
    Note* find(int noteId);
    void sort();                 // notes back in time order (after an edit)
    Frac measureStart(int measure) const;   // as written: the measures one after another
    QJsonObject toJson() const;
    static Score fromJson(const QJsonObject& o);
    static constexpr int kFormat = 1;
};

// The sounding pitch of a spelling: C4 = 60.
int midiOf(QChar step, int alter, int octave);
// A spelling for a MIDI pitch, sharps or flats as the key suggests.
void spell(int midi, int fifths, QChar* step, int* alter, int* octave);
// "♯", "♭", "♮", "𝄪", "𝄫" (empty for kNoAccidental).
QString accidentalSign(int accidental);
// The written value of a duration in quarters: "quarter", "eighth"… and dots; false when it isn't one.
bool noteValue(const Frac& quarters, QString* type, int* dots);
Frac durationOf(const QString& type, int dots);   // the reverse ("half" + 1 dot = 3)

} // namespace Transcribe
