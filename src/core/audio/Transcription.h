#pragma once
#include "core/Midi.h"
#include "core/transcribe/Score.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <algorithm>

namespace Audio {

using Transcribe::Confidence;

constexpr int kSampleRate = 22050;
constexpr int kHop = 256;
constexpr int kKeys = 88;
constexpr int kLowestMidi = 21;
constexpr int kHighestMidi = 108;
constexpr double kFrameRate = double(kSampleRate) / kHop;
inline double frameTime(double frame) { return frame / kFrameRate; }
constexpr double kMaxSeconds = 2 * 3600;

struct Activations {
    int frames = 0;
    QByteArray note, onset;
    bool isEmpty() const { return frames <= 0; }
    const quint8* noteRow(int f) const { return reinterpret_cast<const quint8*>(note.constData()) + qsizetype(f) * kKeys; }
    const quint8* onsetRow(int f) const { return reinterpret_cast<const quint8*>(onset.constData()) + qsizetype(f) * kKeys; }
};

struct Waveform {
    static constexpr int kBlock = 128;
    QByteArray peaks;
    qint64 samples = 0;
    int blocks() const { return int(peaks.size() / 2); }
    double seconds() const { return double(samples) / kSampleRate; }
    double blockSeconds() const { return double(kBlock) / kSampleRate; }
    double loudest() const;
    double clippedShare() const;
};

enum class Engine { Advanced, Legacy, Off };
QString engineTitle(Engine e);

struct Settings {
    QString group = QStringLiteral("audioReader");
    Engine engine = Engine::Advanced;
    int detection = 50;
    int sustain = 50;
    int shortestMs = 70;
    int shortestSureMs = 20;
    bool attackless = false;
    int lowest = kLowestMidi, highest = kHighestMidi;
    int review = 1;
    int bpm = 0;
    int beatsPerBar = 0;
    bool followBeat = true;
    bool saveMidi = true;
    QString midiFolder;
    int keys = 61;
    bool foldOutOfRange = true;
    int transpose = 0;
    Midi::Brackets brackets;
    int togetherMs = 10;

    double onsetThreshold() const { return 0.8 - 0.006 * std::clamp(detection, 0, 100); }
    double frameThreshold() const { return 0.5 - 0.004 * std::clamp(sustain, 0, 100); }
    int shortestFrames() const;
    QString midiFolderOrDefault() const;
    QJsonObject toJson() const;
    static Settings fromJson(const QJsonObject& o, const Settings& defaults);
    static Settings load(const QString& group = QStringLiteral("audioReader"));
    void save() const;
};

struct Pedal {
    int control = 64;
    double start = 0, end = 0;
};

struct Note {
    int id = 0;
    int midi = 60;
    double start = 0, end = 0;
    int velocity = 80;
    double attack = 0;
    double strength = 0;
    Confidence confidence = Confidence::High;
    QStringList doubts;
    bool edited = false;
    bool added = false;
    QVector<double> again;
    double second = -1;
    double seen = -1;
    int hand = -1;
    double length() const { return end - start; }
    QString name() const;
};

struct Beats {
    QVector<double> times;
    double bpm = 0;
    double confidence = 0;
    int beatsPerBar = 4;
    int downbeat = 0;
    QString source;
    bool steady() const { return times.size() >= 4 && confidence >= kSteady; }
    bool isEmpty() const { return times.size() < 2; }
    double beatAt(double seconds) const;
    double timeOfBeat(double beat) const;
    double snap(double seconds, int division) const;
    int barAt(double seconds) const;
    double barStart(int bar) const;
    QJsonObject toJson() const;
    static Beats fromJson(const QJsonObject& o);
    static constexpr double kSteady = 0.3;
};

struct Heard {
    QVector<Note> notes;
    QVector<Pedal> pedals;
    bool isEmpty() const { return notes.isEmpty(); }
    QByteArray pack() const;
    static bool unpack(const QByteArray& data, Heard* out);
};

struct Transcription {
    QString source;
    QVector<Pedal> pedals;
    QVector<Note> notes;
    Beats beats;
    double duration = 0;
    int nextId = 1;
    QStringList remarks;
    QStringList limits;
    int leftShort = 0;
    int leftAttackless = 0;
    int heldAsOne = 0;
    int leftUnsure = 0;
    int leftUnseen = 0;
    bool isEmpty() const { return notes.isEmpty(); }
    bool fromVideo() const { return source.startsWith(QLatin1String("video")); }
    int indexOf(int id) const;
    const Note* find(int id) const;
    Note* find(int id);
    void sort();
    int count(Confidence c) const;
    QJsonObject toJson() const;
    static Transcription fromJson(const QJsonObject& o);
};

QString noteName(int midi);

struct Record {
    QString id;
    QString title;
    QString sourcePath, sourceName, sourceHash;
    QString link;
    qint64 sourceSize = 0;
    double seconds = 0;
    QString format;
    QDateTime created, modified;
    QString engine;
    QString status;
    QString error;
    QString sheetId;
    QString midiExport;
    int notes = 0, high = 0, medium = 0, low = 0;
    double bpm = 0;
    QJsonObject toJson() const;
    static Record fromJson(const QJsonObject& o);
};

QByteArray packAnalysis(const Activations& a, const Waveform& w);
bool unpackAnalysis(const QByteArray& data, Activations* a, Waveform* w);

}
