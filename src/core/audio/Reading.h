#pragma once
#include "AudioStore.h"
#include "Transcription.h"
#include "core/transcribe/Job.h"   // StageState

#include <QElapsedTimer>
#include <QMutex>
#include <QObject>
#include <QVector>
#include <atomic>

class QThread;

// One recording or video being read, on a thread of its own so shhh stays responsive: its steps,
// how far it is, what came of it. What's done in each step is the reader's own (Audio::Job,
// Video::Job). Cancel stops it within a moment, and nothing is kept; a failure is kept in the
// history with what went wrong.
namespace Audio {

class Reading : public QObject {
    Q_OBJECT
public:
    struct StepInfo { QString title; double weight; };   // its share of the whole time
    ~Reading() override;

    void cancel();
    bool running() const { return m_running; }
    bool succeeded() const { return m_ok; }

    int steps() const { return int(m_steps.size()); }
    QString title(int step) const { return m_steps.value(step).title; }
    Transcribe::StageState state(int step) const;
    QString detail(int step) const;
    double progress() const;                 // 0–1
    QString error() const;                   // "Cancelled" when it was
    qint64 elapsedMs() const { return m_clock.isValid() ? (m_running ? m_clock.elapsed() : m_elapsed) : 0; }
    QString path() const { return m_path; }
    bool isAgain() const { return m_again; } // reading anew what's in the history already

    // When it succeeded.
    const Record& record() const { return m_record; }
    const Transcription& transcription() const { return m_result; }
    const Activations& activations() const { return m_activations; }
    const Waveform& waveform() const { return m_waveform; }

signals:
    void changed();
    void finished(bool ok);

protected:
    Reading(Store& store, const QVector<StepInfo>& steps, const QString& threadName, QObject* parent);
    // Every reader's destructor calls it first: its thread uses the reader's own members.
    void stop();
    // A record for `path`, and off it goes. `again`: the reading it replaces (kept as it is if this one
    // doesn't succeed); empty: a new one.
    bool begin(const QString& path, const Settings& settings, QString* error, const QString& again = {});
    virtual void work() = 0;                 // on the worker thread; returns early when cancelled or after fail()
    void set(int step, Transcribe::StageState st, const QString& detail = {});
    void part(int step, double done, const QString& detail);   // how far within a running step (0–1)
    void fail(int step, const QString& why);
    void succeed(Transcription&& t);         // the last thing a successful work() does
    // The MIDI written, read back and kept with the reading (and where Output says). False: failed, and said.
    bool keep(int step, const Transcription& t);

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
    void complete();                         // back on shhh's thread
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
};

// "90 BPM · 4 beats a bar", or that there's no steady beat.
QString beatText(const Beats& b);
QString sizeText(qint64 bytes);              // "3.4 MB"

} // namespace Audio
