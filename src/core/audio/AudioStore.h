#pragma once
#include "Transcription.h"

#include <QObject>

// Audio Reader's history: every recording read, in data\audio-transcriptions\<id>\ — what the
// note model heard and the waveform (analysis.bin), the notes with your corrections
// (transcription.json) and the MIDI made from them. The recording itself is referred to,
// never copied (what shhh heard from a YouTube link it keeps itself, in data\audio-heard).
// Synthesia Video Reader's history is another of the same, in data\video-transcriptions.
namespace Audio {

class Store : public QObject {
    Q_OBJECT
public:
    static Store& instance();                                   // Audio Reader's
    static Store& video();                                      // Synthesia Video Reader's
    QString folder() const;
    QString folderOf(const QString& id) const;
    const QVector<Record>& all() const { return m_records; }   // newest first
    const Record* find(const QString& id) const;
    QString newId() const;
    void put(const Record& r);                                  // add or update
    bool remove(const QString& id);                             // the record and its folder (never the recording)
    bool saveTranscription(const QString& id, const Transcription& t);
    bool loadTranscription(const QString& id, Transcription* t, QString* error = nullptr) const;
    bool saveAnalysis(const QString& id, const Activations& a, const Waveform& w);
    bool loadAnalysis(const QString& id, Activations* a, Waveform* w, QString* error = nullptr) const;
    // What the Shhh Audio Engine, or a video's picture, first came up with (heard.bin); false: there's none.
    // Under another name: what was heard in a video, apart from what was seen.
    bool saveHeard(const QString& id, const Heard& h, const QString& name = QStringLiteral("heard.bin"));
    bool loadHeard(const QString& id, Heard* h, const QString& name = QStringLiteral("heard.bin")) const;
    // Anything else a reader keeps with a reading (a video's keyboard).
    bool saveDetails(const QString& id, const QJsonObject& o);
    QJsonObject loadDetails(const QString& id) const;
    QString midiPath(const QString& id) const;
    bool saveMidi(const QString& id, const QByteArray& midi);
    void reload();

signals:
    void changed();

private:
    Store(const QString& folder, QChar letter);
    const QString m_folder;                                     // within data
    const QChar m_letter;                                       // what its ids start with
    void save();
    void removeLeftovers();
    QVector<Record> m_records;
};

// Identifies a recording without reading all of it (a video can be gigabytes): its size and
// the SHA-256 of its first and last 4 MB.
QString fingerprint(const QString& path);

} // namespace Audio
