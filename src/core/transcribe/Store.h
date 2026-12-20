#pragma once
#include "MusicXml.h"
#include "Score.h"
#include "TempoMarks.h"
#include "Timeline.h"
#include "Validate.h"
#include "core/Midi.h"

#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace Transcribe {

struct Settings {
    int detail = 0;
    enum class Scans { Auto, Always, Never };
    Scans scans = Scans::Auto;
    QString pages;
    int sensitivity = 1;
    bool grandStaff = true;
    bool handsBySplit = false;
    int splitMidi = 60;
    bool topNoteOnly = false;
    bool accidentalsLastMeasure = true;
    bool useScoreTempo = true;
    int defaultBpm = 100;
    bool useTimeSignatures = true;
    bool repeats = true;
    bool keepGrace = false;
    bool saveMidi = true;
    QString midiFolder;
    bool trackPerHand = true;
    bool pedal = true;
    int keys = 61;
    bool foldOutOfRange = true;
    int transpose = 0;
    bool nameFromTitle = true;
    Midi::Brackets brackets;

    static Settings load();
    void save() const;
    ReadOptions readOptions() const;
    ValidateOptions validateOptions() const;
    MidiOptions midiOptions(const QString& title) const;
    QString midiFolderOrDefault() const;
    static QList<int> parsePages(const QString& text, int pageCount, QString* error = nullptr);
};

struct PageNote {
    int page = 0;
    QString summary;
    QStringList problems;
    QStringList done;
    double skew = 0;
    double aspect = 0;
    bool unreadable = false;
    QVector<TempoMark> tempoMarks;
};

struct Record {
    QString id;
    QString title;
    QString pdfPath, pdfName, pdfHash;
    qint64 pdfSize = 0;
    int pdfPages = 0;
    QList<int> pages;
    QDateTime created, modified;
    QString engine;
    QString status;
    QString error;
    QString sheetId;
    QString midiExport;
    int notes = 0, high = 0, medium = 0, low = 0;
    QVector<PageNote> pageNotes;
    QList<int> sheetPages;
    QString meter, meterRead;
    QJsonObject toJson() const;
    static Record fromJson(const QJsonObject& o);
};

class TranscriptionStore : public QObject {
    Q_OBJECT
public:
    static TranscriptionStore& instance();
    QString folder() const;
    QString folderOf(const QString& id) const;
    const QVector<Record>& all() const { return m_records; }
    const Record* find(const QString& id) const;
    QString newId() const;
    void put(const Record& r);
    bool remove(const QString& id);
    int clear();
    bool saveScore(const QString& id, const Score& score);
    bool loadScore(const QString& id, Score* score, QString* error = nullptr) const;
    QString midiPath(const QString& id) const;
    bool saveMidi(const QString& id, const QByteArray& midi);
    QByteArray exportData(const QString& id) const;
    QString importData(const QByteArray& data, QString* error);
    void reload();

signals:
    void changed();

private:
    TranscriptionStore();
    void save();
    void removeLeftovers();
    void dropFiles(const QString& id);
    QVector<Record> m_records;
};

QString sha256Of(const QString& path);
void removeFolder(const QString& path);

}
