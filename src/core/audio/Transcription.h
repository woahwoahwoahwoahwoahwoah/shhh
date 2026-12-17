#pragma once
#include "core/Midi.h"               // Brackets
#include "core/transcribe/Score.h"

#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <algorithm>

// Audio Reader's and Synthesia Video Reader's model of a recording read into notes: what the note
// model heard (per frame and key), the waveform, the notes found (in seconds, as played — never
// rounded to a grid unless you ask), the beat, and the settings that turned one into the other.
// Corrections are made on the notes; MIDI and the shhh sheet are generated from them.
namespace Audio {

using Transcribe::Confidence;

// What the note model hears and gives back.
constexpr int kSampleRate = 22050;          // mono audio at this rate
constexpr int kHop = 256;                   // one frame: 256 samples (11.6 ms)
constexpr int kKeys = 88;                   // the piano: A0 (MIDI 21) … C8 (MIDI 108)
constexpr int kLowestMidi = 21;
constexpr int kHighestMidi = 108;
constexpr double kFrameRate = double(kSampleRate) / kHop;   // 86.13 frames a second
inline double frameTime(double frame) { return frame / kFrameRate; }   // frame f is centered on sample 256·f
constexpr double kMaxSeconds = 2 * 3600;    // the longest recording read at once

// Per frame and key, how strongly the key sounds (note) and starts (onset), 0–255.
struct Activations {
    int frames = 0;
    QByteArray note, onset;                 // frames × kKeys, frame by frame
    bool isEmpty() const { return frames <= 0; }
    const quint8* noteRow(int f) const { return reinterpret_cast<const quint8*>(note.constData()) + qsizetype(f) * kKeys; }
    const quint8* onsetRow(int f) const { return reinterpret_cast<const quint8*>(onset.constData()) + qsizetype(f) * kKeys; }
};

// The recording drawn small: the lowest and highest sample of every block.
struct Waveform {
    static constexpr int kBlock = 128;      // samples (at kSampleRate) per pair: 172 a second
    QByteArray peaks;                       // (lowest, highest) per block, as -127…127
    qint64 samples = 0;                     // its length, at kSampleRate
    int blocks() const { return int(peaks.size() / 2); }
    double seconds() const { return double(samples) / kSampleRate; }
    double blockSeconds() const { return double(kBlock) / kSampleRate; }
    double loudest() const;                 // 0–1
    double clippedShare() const;            // blocks that reach full scale, 0–1
};

// Who hears the notes: the Shhh Audio Engine, the Legacy Audio Engine, or (a video only) nobody.
enum class Engine { Advanced, Legacy, Off };
QString engineTitle(Engine e);   // "Shhh Audio Engine"

// How notes are found in what the model heard, and what's made of them.
struct Settings {
    QString group = QStringLiteral("audioReader");   // where they're kept: Synthesia Video Reader has its own
    Engine engine = Engine::Advanced;
    // ---- Finding notes
    int detection = 50;          // 0 only clear starts … 100 every faint one (the start threshold)
    int sustain = 50;            // 0 notes end early … 100 notes held as long as they're heard
    int shortestMs = 70;         // shorter sounds are left out (by the Legacy engine)
    int shortestSureMs = 20;     // the same for notes the Shhh Audio Engine heard, or a video showed: short ones are real
    bool attackless = false;     // sounds heard without an attack: kept, marked doubtful (else left out)
    int lowest = kLowestMidi, highest = kHighestMidi;
    int review = 1;              // how unsure a note must be to be marked: 0 relaxed, 1 normal, 2 strict
    // ---- Beat
    int bpm = 0;                 // 0: found in the recording
    int beatsPerBar = 0;         // 0: found (3 or 4)
    // ---- Output
    bool followBeat = true;      // the MIDI's tempo follows the beat found, so its bars line up with the music
    bool saveMidi = true;        // also a MIDI file in the folder below, named after the recording
    QString midiFolder;          // empty: Documents\shhh transcriptions
    bool foldOutOfRange = true;  // shhh sheets: notes past C2–C7 move by octaves (else left out)
    int transpose = 0;           // shhh sheets: semitones, -24…24
    Midi::Brackets brackets;     // shhh sheets: what goes in [ ] and { }

    double onsetThreshold() const { return 0.8 - 0.006 * std::clamp(detection, 0, 100); }   // 50 → 0.5
    double frameThreshold() const { return 0.5 - 0.004 * std::clamp(sustain, 0, 100); }     // 50 → 0.3
    int shortestFrames() const;
    QString midiFolderOrDefault() const;
    QJsonObject toJson() const;  // what a reading was made with (kept with it)
    static Settings fromJson(const QJsonObject& o, const Settings& defaults);
    static Settings load(const QString& group = QStringLiteral("audioReader"));
    void save() const;
};

// The sustain (64), sostenuto (66) or soft (67) pedal held down.
struct Pedal {
    int control = 64;
    double start = 0, end = 0;
};

struct Note {
    int id = 0;                  // stable within the transcription
    int midi = 60;
    double start = 0, end = 0;   // seconds into the recording
    int velocity = 80;
    double attack = 0;           // how clearly its start was heard, 0–1 (0: no attack at all)
    double strength = 0;         // how clearly it sounded over its length, 0–1
    Confidence confidence = Confidence::High;
    QStringList doubts;          // why it may be wrong, in plain words
    bool edited = false;         // changed or checked by you
    bool added = false;          // added by you
    QVector<double> again;       // where a faint new start was heard while it sounded on (it may have been played again)
    double second = -1;          // how clearly the other engine heard its start too, 0–1 (-1: it wasn't asked)
    double seen = -1;            // how clearly its key was seen lit, 0–1 (-1: there was no picture to see it in)
    int hand = -1;               // a video's notes: the color it was lit in, 0… (from the lowest hand up); -2: heard, its key seen unlit
    double length() const { return end - start; }
    QString name() const;        // "C♯4"
};

// The beat: where each beat falls, and what that makes of the tempo and bars.
struct Beats {
    QVector<double> times;       // each beat, in seconds
    double bpm = 0;              // the tempo they make (0: none found)
    double confidence = 0;       // 0–1: how steady and clear the beat is
    int beatsPerBar = 4;
    int downbeat = 0;            // the beat a bar starts on (index into times)
    QString source;              // "found", "you" (a tempo you set), "none"
    bool steady() const { return times.size() >= 4 && confidence >= kSteady; }
    bool isEmpty() const { return times.size() < 2; }
    // Time and beats, through the beats found; before the first and after the last, their
    // spacing goes on. Without beats, `bpm` (or 120) from the start.
    double beatAt(double seconds) const;           // 2.5: halfway from the third beat to the fourth
    double timeOfBeat(double beat) const;
    double snap(double seconds, int division) const;   // the nearest 1/division of a beat
    int barAt(double seconds) const;               // 1 = the first bar from the downbeat (0, -1…: before it)
    double barStart(int bar) const;
    QJsonObject toJson() const;
    static Beats fromJson(const QJsonObject& o);
    static constexpr double kSteady = 0.3;
};

// What a reader first came up with, kept so notes can be found again with other settings: the
// Shhh Audio Engine's notes as it heard them, or a video's as its keys were seen.
struct Heard {
    QVector<Note> notes;
    QVector<Pedal> pedals;
    bool isEmpty() const { return notes.isEmpty(); }
    QByteArray pack() const;
    static bool unpack(const QByteArray& data, Heard* out);
};

struct Transcription {
    QString source;              // who read it: "" the Legacy engine, "advanced", "video" (its picture), "video+sound"
    QVector<Pedal> pedals;       // where pedals were held (written into an exported MIDI file; a sheet can't play them)
    QVector<Note> notes;         // by start, then pitch
    Beats beats;
    double duration = 0;         // seconds
    int nextId = 1;
    QStringList remarks;         // what this reading in particular came with (a video whose sound didn't fit it), in plain words
    QStringList limits;          // those, and what made the recording hard to read
    int leftShort = 0;           // sounds left out: shorter than the shortest note
    int leftAttackless = 0;      // sounds left out: heard without an attack
    int heldAsOne = 0;           // faint new starts on a key still sounding, heard as one held note
    int leftUnsure = 0;          // notes left out: the engine itself wasn't sure enough of them (see Detection)
    int leftUnseen = 0;          // a video's: sounds left out because their key was seen unlit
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

QString noteName(int midi);      // "C♯4" (sharps)

// One recording read, in Audio Reader's history.
struct Record {
    QString id;
    QString title;               // the file's name without its extension
    QString sourcePath, sourceName, sourceHash;
    qint64 sourceSize = 0;
    double seconds = 0;
    QString format;              // "MP3 · 44.1 kHz · stereo"
    QDateTime created, modified;
    QString engine;              // "Basic Pitch · ONNX Runtime 1.32.0"
    QString status;              // "analyzed", "reviewed", "converted", "failed"
    QString error;
    QString sheetId;             // the shhh sheet it became
    QString midiExport;          // the MIDI file saved alongside (Settings › Output)
    int notes = 0, high = 0, medium = 0, low = 0;
    double bpm = 0;
    QJsonObject toJson() const;
    static Record fromJson(const QJsonObject& o);
};

// Model output and waveform in one compact file (analysis.bin).
QByteArray packAnalysis(const Activations& a, const Waveform& w);
bool unpackAnalysis(const QByteArray& data, Activations* a, Waveform* w);

} // namespace Audio
