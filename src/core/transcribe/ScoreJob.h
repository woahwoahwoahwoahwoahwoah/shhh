#pragma once
#include "ScoreFile.h"
#include "Timeline.h"
#include "core/Http.h"
#include "core/Midi.h"

#include <QObject>
#include <functional>
#include <memory>

class QThread;

namespace Transcribe {

enum class ScoreStep { File, Notes, Order, Sheet };
constexpr int kScoreSteps = 4;

struct ScoreRequest {
    QString path, url, name;
    QList<int> parts;
    bool repeats = true;
    Midi::Options sheet;
    QString libreScoreInput;
    bool mayOpenBrowser = false;
};

struct ScoreResult {
    bool ok = false;
    ScoreStep reached = ScoreStep::File;
    QString error;
    Score score;
    ScoreFacts facts;
    Performance played;
    QByteArray midi;
    Midi::File file;
    QVector<qint64> barTicks;
    QSet<int> tracks;
    Midi::Conversion sheet;
    QString sourceFile;
};

class ScoreJob : public QObject {
    Q_OBJECT
public:
    explicit ScoreJob(QObject* parent = nullptr);
    ~ScoreJob() override;

    void start(const ScoreRequest& request);
    void clear();
    void change(const std::function<void(ScoreRequest&)>& edit);
    void cancel();
    bool running() const { return m_run != nullptr; }
    const ScoreRequest& request() const { return m_request; }
    const ScoreResult& result() const { return *m_result; }
    const QByteArray& sourceData() const { return m_bytes; }
    QString stepDetail(ScoreStep step) const { return m_details[int(step)]; }

    static std::function<Http::Response(const Http::Request&)> fetch;
    static std::function<QString(const QString& input, const Http::Cancel& stop, const std::function<void(QString)>& progress,
                                 QByteArray* bytes, QString* fileName)> runLibreScore;

signals:
    void stepStarted(Transcribe::ScoreStep step);
    void stepDone(Transcribe::ScoreStep step, const QString& detail);
    void cliOutput(const QString& line);
    void received(qint64 bytes, qint64 total);
    void finished(bool ok);

private:
    struct Run;
    void launch(ScoreStep from);
    void work(const std::shared_ptr<Run>& run);
    void post(const std::shared_ptr<Run>& run, const std::function<void()>& what);
    ScoreRequest m_request;
    std::shared_ptr<const ScoreResult> m_result;
    QByteArray m_bytes;
    std::shared_ptr<Run> m_run;
    QVector<QThread*> m_threads;
    QString m_details[kScoreSteps];
};

QString lengthText(double seconds);
QString sizeText(qint64 bytes);

}
