#pragma once
#include "AudioStore.h"
#include "Transcription.h"
#include "core/transcribe/Job.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QObject>
#include <QVector>
#include <atomic>
#include <functional>

class QThread;

namespace Audio {

class Reading : public QObject {
    Q_OBJECT
public:
    struct StepInfo { QString title; double weight; };
    ~Reading() override;

    void cancel();
    bool running() const { return m_running; }
    bool succeeded() const { return m_ok; }

    int steps() const { return int(m_steps.size()); }
    QString title(int step) const { return m_steps.value(step).title; }
    Transcribe::StageState state(int step) const;
    QString detail(int step) const;
    double progress() const;
    QString error() const;
    qint64 elapsedMs() const { return m_clock.isValid() ? (m_running ? m_clock.elapsed() : m_elapsed) : 0; }
    QString path() const { return m_path; }
    bool isAgain() const { return m_again; }
    void followDraft(bool on) { m_watched = on; }
    QString draft() const;
    int draftNotes() const;

    const Record& record() const { return m_record; }
    const Transcription& transcription() const { return m_result; }
    const Activations& activations() const { return m_activations; }
    const Waveform& waveform() const { return m_waveform; }

signals:
    void changed();
    void finished(bool ok);

protected:
    Reading(Store& store, const QVector<StepInfo>& steps, const QString& threadName, QObject* parent);
    void stop();
    bool begin(const QString& path, const Settings& settings, QString* error, const QString& again = {});
    virtual void work() = 0;
    void set(int step, Transcribe::StageState st, const QString& detail = {});
    void part(int step, double done, const QString& detail);
    void fail(int step, const QString& why);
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
    std::atomic_bool m_cancel{false};

private:
    void notify(bool now = false);
    void complete();
    QVector<StepInfo> m_steps;
    QString m_threadName;
    mutable QMutex m_lock;
    QVector<Transcribe::StageState> m_states;
    QStringList m_details;
    QVector<double> m_parts;
    QString m_error;
    std::atomic_bool m_running{false};
    bool m_ok = false;
    bool m_again = false;
    QThread* m_thread = nullptr;
    QElapsedTimer m_clock;
    qint64 m_elapsed = 0;
    QElapsedTimer m_lastNotify;
    std::atomic_bool m_watched{false};
    QString m_draft;
    int m_draftNotes = 0;
    QElapsedTimer m_drafted;
    qint64 m_draftWait = 0;
};

QString beatText(const Beats& b);
QString sizeText(qint64 bytes);

}
