#pragma once
#include "MusicXml.h"
#include "Score.h"
#include "TempoMarks.h"
#include "Timeline.h"
#include "Validate.h"
#include "core/Midi.h"           // Brackets

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

// Transcribe's settings and its history of transcriptions.
namespace Transcribe {

struct Settings {
    // ---- Recognition
    int detail = 0;                  // pages read at: 0 auto (300 dpi; finer for small print), 300 or 400
    enum class Scans { Auto, Always, Never };
    Scans scans = Scans::Auto;       // cleaning up scanned pages before reading them
    QString pages;                   // pages to read ("1-3, 5"); empty: all
    int sensitivity = 1;             // review: 0 relaxed, 1 normal, 2 strict
    // ---- Musical interpretation
    bool grandStaff = true;          // two staves are one piano: right and left hand
    bool handsBySplit = false;       // hands by pitch around the split point instead of by staff
    int splitMidi = 60;              // C4
    bool topNoteOnly = false;        // chords: only their top note
    bool accidentalsLastMeasure = true;
    bool useScoreTempo = true;
    int defaultBpm = 100;            // when the score gives no tempo
    bool useTimeSignatures = true;
    bool repeats = true;             // play repeats and their endings
    bool keepGrace = false;
    // ---- Output
    bool saveMidi = true;            // also a MIDI file in the folder below, named after the piece
    QString midiFolder;              // empty: Documents\shhh transcriptions
    bool trackPerHand = true;
    bool pedal = true;
    bool foldOutOfRange = true;      // shhh sheets: notes past C2–C7 move by octaves (else left out)
    int transpose = 0;               // shhh sheets: semitones up (+) or down (-), -24…24
    bool nameFromTitle = true;       // the sheet's name: the title read on the page, else the file name
    Midi::Brackets brackets;         // shhh sheets: what goes in [ ] and { }

    static Settings load();
    void save() const;
    ReadOptions readOptions() const;
    ValidateOptions validateOptions() const;
    MidiOptions midiOptions(const QString& title) const;
    QString midiFolderOrDefault() const;
    // "1-3, 5" → 0-based page indices within `pageCount`; empty text: every page.
    static QList<int> parsePages(const QString& text, int pageCount, QString* error = nullptr);
};

struct PageNote {
    int page = 0;                    // 0-based, of the PDF
    QString summary;                 // "2 piano systems (4 staves)"
    QStringList problems;            // in plain words
    QStringList done;                // what preparation did
    double skew = 0;                 // degrees straightened (boxes are turned back by it for the preview)
    double aspect = 0;               // height / width of the page as drawn (0: unknown)
    bool unreadable = false;
    QVector<TempoMark> tempoMarks;   // printed tempo marks found on it (as the recognizer saw the page)
};

// One transcription: the PDF it came from (referred to, not copied), what was read, where it went.
struct Record {
    QString id;
    QString title;
    QString pdfPath, pdfName, pdfHash;
    qint64 pdfSize = 0;
    int pdfPages = 0;
    QList<int> pages;                // read (0-based)
    QDateTime created, modified;
    QString engine;
    QString status;                  // "recognized", "reviewed", "converted", "failed", "cancelled"
    QString error;
    QString sheetId;                 // the shhh sheet it became
    QString midiExport;              // the MIDI file saved alongside (Settings › Output)
    int notes = 0, high = 0, medium = 0, low = 0;
    QVector<PageNote> pageNotes;
    QList<int> sheetPages;           // the engine's pages (sheets) in order → PDF pages (0-based)
    // The recognizer misread the time signature (`meterRead`, "7/8") and the pages were read again
    // without it: the meter its measures hold (`meter`, "12/8") is used.
    QString meter, meterRead;
    QJsonObject toJson() const;
    static Record fromJson(const QJsonObject& o);
};

class TranscriptionStore : public QObject {
    Q_OBJECT
public:
    static TranscriptionStore& instance();
    QString folder() const;                          // data\transcriptions
    QString folderOf(const QString& id) const;       // its own folder
    const QVector<Record>& all() const { return m_records; }   // newest first
    const Record* find(const QString& id) const;
    QString newId() const;
    void put(const Record& r);                       // add or update
    bool remove(const QString& id);                  // the record and its folder (the PDF is never touched)
    bool saveScore(const QString& id, const Score& score);
    bool loadScore(const QString& id, Score* score, QString* error = nullptr) const;
    QString midiPath(const QString& id) const;       // the MIDI kept with it
    bool saveMidi(const QString& id, const QByteArray& midi);
    // Transcription data (.shhhtranscription): its record and score, to keep editing later or elsewhere.
    QByteArray exportData(const QString& id) const;
    QString importData(const QByteArray& data, QString* error);   // returns the new id
    void reload();

signals:
    void changed();

private:
    TranscriptionStore();
    void save();
    void removeLeftovers();          // work folders of transcriptions that never finished
    QVector<Record> m_records;
};

QString sha256Of(const QString& path);
// Deletes a folder and what's in it; what can't go yet (a file another program still has open,
// as a virus scanner may for a moment) is tried again over the next few seconds.
void removeFolder(const QString& path);

} // namespace Transcribe
