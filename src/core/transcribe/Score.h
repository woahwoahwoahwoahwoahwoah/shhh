#pragma once
#include <QJsonObject>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVector>

namespace Transcribe {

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
    QString toString() const;
    static Frac fromString(const QString& s);
};

enum class Hand { Unknown, Right, Left };
enum class Confidence { High, Medium, Low };
QString handName(Hand h);
QString confidenceName(Confidence c);

constexpr int kNoAccidental = 99;

struct Note {
    int id = 0;
    QChar step = QLatin1Char('C');
    int octave = 4;
    int alter = 0;
    int accidental = kNoAccidental;
    int midi = 60;
    int measure = 0;
    Frac offset;
    Frac duration;
    QString type;
    int dots = 0;
    int tieParts = 1;
    bool grace = false;
    int staff = 1;
    int voice = 1;
    Hand hand = Hand::Unknown;
    int velocity = 80;
    double engineScore = -1;
    Confidence confidence = Confidence::High;
    QStringList doubts;
    QStringList readDoubts;
    int page = -1;
    QRectF box;
    bool edited = false;
    bool added = false;
    QString name() const;
};

struct Rest {
    int measure = 0;
    Frac offset, duration;
    int staff = 1;
    int page = -1;
    QRectF box;
};

struct LooseHead {
    int staff = 1;
    QChar step;
    int octave = 4;
    int kind = 0;
    double grade = -1;
    bool sureStaff = true;
    int accidental = kNoAccidental;
    int page = -1;
    QRectF box;
};

struct Measure {
    QString number;
    Frac length;
    Frac expected;
    int beats = 4, beatType = 4;
    int fifths = 0;
    int page = -1, system = -1;
    bool implicit = false;
    bool repeatStart = false;
    int repeatEnd = 0;
    QList<int> endings;
    QRectF box;
    int unplacedHeads = 0;
    QVector<LooseHead> loose;
};

struct Tempo {
    int measure = 0;
    Frac offset;
    double bpm = 100;
    QString source;
};

struct Marking {
    int measure = 0;
    Frac offset;
    int staff = 1;
    QString kind;
    QString text;
};

struct Issue {
    int measure = -1;
    int staff = 0;
    Confidence level = Confidence::Medium;
    QString text;
};

struct Score {
    QString title;
    QString engine;
    int pages = 0;
    QVector<Measure> measures;
    QVector<Note> notes;
    QVector<Rest> rests;
    QVector<Tempo> tempos;
    QVector<Marking> markings;
    QVector<Issue> issues;
    QVector<int> playOrder;
    int nextId = 1;

    bool isEmpty() const { return notes.isEmpty(); }
    int indexOf(int noteId) const;
    const Note* find(int noteId) const;
    Note* find(int noteId);
    void sort();
    Frac measureStart(int measure) const;
    QJsonObject toJson() const;
    static Score fromJson(const QJsonObject& o);
    static constexpr int kFormat = 1;
};

int midiOf(QChar step, int alter, int octave);
void spell(int midi, int fifths, QChar* step, int* alter, int* octave);
QString accidentalSign(int accidental);
bool noteValue(const Frac& quarters, QString* type, int* dots);
Frac durationOf(const QString& type, int dots);

}
