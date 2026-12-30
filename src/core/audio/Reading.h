#pragma once
#include "AudioStore.h"
#include "Transcription.h"
#include "core/transcribe/Steps.h"
#include "core/youtube/Shelf.h"

#include <QElapsedTimer>
#include <QVector>
#include <atomic>
#include <functional>

namespace Audio {

class Reading : public Transcribe::Steps {
    Q_OBJECT
public:
    QString path() const { return m_path; }
    bool isAgain() const { return m_again; }
    void followDraft(bool on) { m_watched = on; }
    QString draft() const;
    int draftNotes() const;

    const Record& record() const { return m_record; }
    const Transcription& transcription() const { return m_result; }
    const Activations& activations() const { return m_activations; }
    const Waveform& waveform() const { return m_waveform; }

protected:
    Reading(Store& store, const QVector<StepInfo>& steps, const QString& threadName, QObject* parent);
    bool begin(const QString& path, const Settings& settings, QString* error, const QString& again = {});
    void ended() override;
    void succeed(Transcription&& t);
    bool keep(int step, const Transcription& t);
    bool wantsDraft() const;
    void showDraft(const std::function<QVector<Note>()>& find);

    Store& m_store;
    QString m_path;
    Settings m_settings;
    Record m_record;
    Transcription m_result;
    Activations m_activations;
    Waveform m_waveform;

private:
    bool m_again = false;
    YouTube::Shelf::Hold m_hold;
    std::atomic_bool m_watched{false};
    QString m_draft;
    int m_draftNotes = 0;
    QElapsedTimer m_drafted;
    qint64 m_draftWait = 0;
};

QString beatText(const Beats& b);
QString sizeText(qint64 bytes);

}
