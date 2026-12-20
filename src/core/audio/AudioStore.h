#pragma once
#include "Transcription.h"

#include <QObject>

namespace Audio {

class Store : public QObject {
    Q_OBJECT
public:
    static Store& instance();
    static Store& video();
    QString folder() const;
    QString folderOf(const QString& id) const;
    const QVector<Record>& all() const { return m_records; }
    const Record* find(const QString& id) const;
    QString newId() const;
    void put(const Record& r);
    bool remove(const QString& id);
    int clear();
    bool saveTranscription(const QString& id, const Transcription& t);
    bool loadTranscription(const QString& id, Transcription* t, QString* error = nullptr) const;
    bool saveAnalysis(const QString& id, const Activations& a, const Waveform& w);
    bool loadAnalysis(const QString& id, Activations* a, Waveform* w, QString* error = nullptr) const;
    bool saveHeard(const QString& id, const Heard& h, const QString& name = QStringLiteral("heard.bin"));
    bool loadHeard(const QString& id, Heard* h, const QString& name = QStringLiteral("heard.bin")) const;
    bool saveDetails(const QString& id, const QJsonObject& o);
    QJsonObject loadDetails(const QString& id) const;
    QString midiPath(const QString& id) const;
    bool saveMidi(const QString& id, const QByteArray& midi);
    void reload();

signals:
    void changed();

private:
    Store(const QString& folder, QChar letter);
    const QString m_folder;
    const QChar m_letter;
    void save();
    void removeLeftovers();
    void dropFiles(const Record& gone);
    QVector<Record> m_records;
};

QString fingerprint(const QString& path);

}
