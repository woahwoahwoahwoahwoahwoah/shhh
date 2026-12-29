#pragma once
#include "SystemSound.h"
#include "Transcription.h"
#include "core/transcribe/Job.h"

#include <QJsonObject>
#include <QObject>
#include <QVector>
#include <functional>
#include <memory>
#include <optional>

class QThread;

namespace Midi { struct Conversion; }

namespace Audio {

class LiveListener : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Listening, Paused, Finishing, Done, Failed };
    enum class Hearing { Quiet, Sound, Other, Piano };
    static constexpr double kLongest = 30 * 60;
    static constexpr double kLevelStep = 1024.0 / SoundSource::kRate;

    struct Trace {
        double now = 0;
        QVector<float> levels;
        QVector<Note> notes;
    };

    struct Diagnostics {
        qint64 received = 0, kept = 0, silent = 0, paused = 0, lost = 0;
        qint64 heardQuickly = 0, heardCarefully = 0;
        SoundSource::Trouble device;
        float loudest = 0;
        int quickPasses = 0, carefulPasses = 0;
        double quickMs = 0, quickWorstMs = 0, carefulMs = 0, carefulWorstMs = 0;
        double behind = 0, behindWorst = 0, backlogWorst = 0;
        int starts = 0, ends = 0, together = 0, mostAtOnce = 0;
        int unsure = 0, foreign = 0, joined = 0;
        double sure = 0;
        bool verified = false, pianoCheck = true;
        QJsonObject toJson() const;
    };

    explicit LiveListener(QObject* parent = nullptr);
    ~LiveListener() override;

    static std::function<std::unique_ptr<SoundSource>()> source;
    static std::optional<double> pace;
    static double alongside();
    bool pianoCheck() const { return m_pianoCheck; }
    void setPianoCheck(bool on);

    bool start(QString* error);
    void pause();
    void resume();
    void stop();
    void skipCheck();
    void clear();

    State state() const { return m_state; }
    bool listening() const { return m_state == State::Listening || m_state == State::Paused || m_state == State::Starting; }
    Hearing hearing() const;
    double seconds() const;
    int notes() const;
    QString text() const;
    QString error() const { return m_error; }
    QString remark() const;
    bool checking() const { return m_checking; }
    bool checked() const { return m_checked; }
    double checkedPart() const;
    QString checkLeft() const;
    Trace trace(double span) const;
    Transcription transcription() const;
    Diagnostics diagnostics() const;
    static QString diagnosticsFile();

    QDateTime begun() const;
    Midi::Conversion sheet() const;
    Transcribe::SheetConversion save(const QString& name);
    QString savedSheet() const { return m_saved; }
    QString sameSheet() const;
    bool unsaved() const;

signals:
    void stateChanged();
    void textChanged();
    void checkChanged();

private:
    struct Take;
    void capture(Take& t);
    void recognize(Take& t);
    void check(Take& t);
    bool follow(Take& t, QString* error);
    bool compose(Take& t, bool now = false);
    void finish(Take& t, bool checked);
    void run(const QString& name, const std::function<void()>& work, int priority);
    void post(const Take& t, const std::function<void()>& what);
    void set(State s);
    void drop();
    void end();

    std::shared_ptr<Take> m_take;
    QVector<QThread*> m_threads;
    State m_state = State::Idle;
    QString m_error, m_saved;
    bool m_checking = false, m_checked = false, m_pianoCheck = true;
};

}
