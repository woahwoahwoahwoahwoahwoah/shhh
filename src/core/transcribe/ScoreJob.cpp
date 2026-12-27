#include "ScoreJob.h"
#include "MidiScore.h"
#include "core/library/LibreScoreCli.h"

#include <QFile>
#include <QFileInfo>
#include <QThread>
#include <QUrl>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace Transcribe {

namespace {
constexpr qint64 kLargest = 64 * 1024 * 1024;

QString counted(int n, const char* one, const char* many) {
    return QStringLiteral("%L1 %2").arg(n).arg(QLatin1String(n == 1 ? one : many));
}

QString whyNot(const Http::Response& r, const QString& host) {
    if (!r.error.isEmpty()) return r.error;
    if (r.status == 404 || r.status == 410) return QStringLiteral("This score isn't there any more");
    if (r.status == 403 || r.status == 451) return QStringLiteral("%1 doesn't give this score out").arg(host);
    if (r.status == 429) return QStringLiteral("%1 is busy. Try again in a minute").arg(host);
    if (r.status != 200) return QStringLiteral("%1 answered with error %2").arg(host).arg(r.status);
    if (r.truncated) return QStringLiteral("The file is larger than 64 MB");
    if (r.body.isEmpty()) return QStringLiteral("%1 sent an empty file").arg(host);
    return {};
}
}

std::function<Http::Response(const Http::Request&)> ScoreJob::fetch = [](const Http::Request& r) { return Http::get(r); };
std::function<QString(const QString&, const Http::Cancel&, const std::function<void(QString)>&, QByteArray*, QString*)> ScoreJob::runLibreScore = LibreScore::exportMidi;

QString lengthText(double seconds) {
    const int s = std::max(0, int(std::lround(seconds)));
    if (s >= 3600) return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString sizeText(qint64 bytes) {
    if (bytes < 1024 * 1024) return QStringLiteral("%1 KB").arg(std::max<qint64>(1, (bytes + 512) / 1024));
    return QStringLiteral("%1 MB").arg(double(bytes) / (1024 * 1024), 0, 'f', 1);
}

struct ScoreJob::Run {
    Http::Cancel stop;
    ScoreRequest request;
    ScoreStep from = ScoreStep::File;
    QByteArray bytes;
    ScoreResult result;
};

ScoreJob::ScoreJob(QObject* parent) : QObject(parent), m_result(std::make_shared<ScoreResult>()) {}

ScoreJob::~ScoreJob() {
    if (m_run) m_run->stop.cancel();
    m_run.reset();
    for (QThread* t : std::as_const(m_threads)) {
        t->wait();
        delete t;
    }
}

void ScoreJob::start(const ScoreRequest& request) {
    clear();
    m_request = request;
    launch(ScoreStep::File);
}

void ScoreJob::clear() {
    cancel();
    m_request = {};
    m_result = std::make_shared<ScoreResult>();
    m_bytes.clear();
    for (QString& d : m_details) d.clear();
}

void ScoreJob::change(const std::function<void(ScoreRequest&)>& edit) {
    const ScoreRequest before = m_request;
    edit(m_request);
    ScoreStep from = ScoreStep::Sheet;
    if (m_request.parts != before.parts) from = ScoreStep::Notes;
    else if (m_request.repeats != before.repeats) from = ScoreStep::Order;
    if (m_run) from = std::min(from, m_run->from);
    if (from > ScoreStep::File && m_bytes.isEmpty()) from = ScoreStep::File;
    if (from == ScoreStep::Sheet && m_result->file.notes.isEmpty()) from = ScoreStep::Order;
    if (from == ScoreStep::Order && m_result->score.notes.isEmpty()) from = ScoreStep::Notes;
    launch(from);
}

void ScoreJob::cancel() {
    if (!m_run) return;
    m_run->stop.cancel();
    m_run.reset();
}

void ScoreJob::launch(ScoreStep from) {
    cancel();
    auto run = std::make_shared<Run>();
    run->request = m_request;
    run->from = from;
    run->bytes = m_bytes;
    if (from > ScoreStep::File) run->result = *m_result;
    run->result.ok = false;
    run->result.error.clear();
    m_run = run;
    QThread* thread = QThread::create([this, run] { work(run); });
    m_threads << thread;
    connect(thread, &QThread::finished, this, [this, thread] {
        m_threads.removeOne(thread);
        thread->deleteLater();
    });
    thread->start();
}

void ScoreJob::post(const std::shared_ptr<Run>& run, const std::function<void()>& what) {
    QMetaObject::invokeMethod(this, [this, run, what] { if (m_run == run) what(); }, Qt::QueuedConnection);
}

void ScoreJob::work(const std::shared_ptr<Run>& run) {
    ScoreResult& r = run->result;
    const ScoreRequest& q = run->request;
    auto begin = [&](ScoreStep s) {
        r.reached = s;
        post(run, [this, s] { emit stepStarted(s); });
        return !run->stop.cancelled();
    };
    auto done = [&](ScoreStep s, const QString& detail) {
        post(run, [this, s, detail] { m_details[int(s)] = detail; emit stepDone(s, detail); });
        return !run->stop.cancelled();
    };
    auto end = [&](const QString& error) {
        r.ok = error.isEmpty();
        r.error = error;
        post(run, [this, run] {
            m_bytes = run->bytes;
            m_result = std::make_shared<ScoreResult>(std::move(run->result));
            m_run.reset();
            emit finished(m_result->ok);
        });
    };

    const bool libreScore = !q.libreScoreInput.isEmpty();
    if (run->from <= ScoreStep::File) {
        if (!begin(ScoreStep::File)) return;
        if (libreScore) {
            if (LibreScore::needsBrowser(q.libreScoreInput) && !q.mayOpenBrowser) return end(LibreScore::noPermission());
            auto output = [this, run](const QString& line) { post(run, [this, line] { emit cliOutput(line); }); };
            const QString error = runLibreScore(q.libreScoreInput, run->stop, output, &run->bytes, &r.sourceFile);
            if (run->stop.cancelled()) return;
            if (!error.isEmpty()) return end(error);
        } else if (!q.url.isEmpty()) {
            Http::Request get;
            if (!Http::splitUrl(q.url, &get.host, &get.pathAndQuery)) return end(QStringLiteral("The address of this score is damaged"));
            get.maxBytes = kLargest;
            get.timeoutMs = 20000;
            get.cancel = &run->stop;
            get.progress = [this, run](qint64 got, qint64 total) { post(run, [this, got, total] { emit received(got, total); }); };
            const Http::Response answer = fetch(get);
            if (run->stop.cancelled()) return;
            if (const QString why = whyNot(answer, get.host); !why.isEmpty()) return end(why);
            run->bytes = answer.body;
        } else {
            QFile f(q.path);
            const QString file = QFileInfo(q.path).fileName();
            if (!f.exists()) return end(QStringLiteral("%1 isn't there any more").arg(file));
            if (!f.open(QIODevice::ReadOnly)) return end(QStringLiteral("%1 couldn't be opened").arg(file));
            if (f.size() > kLargest) return end(QStringLiteral("The file is larger than 64 MB"));
            run->bytes = f.readAll();
            if (f.error() != QFile::NoError || run->bytes.size() != f.size()) return end(QStringLiteral("Could not read the whole file"));
        }
        if (!done(ScoreStep::File, sizeText(run->bytes.size()))) return;
    }

    if (libreScore && run->from <= ScoreStep::Notes) {
        if (!begin(ScoreStep::Notes)) return;
        QString why;
        if (!Midi::parse(run->bytes, &r.file, &why)) return end(QStringLiteral("Invalid LibreScore output. %1").arg(why));
        // The general MIDI reader tolerates a missing final track for local files.
        if (r.file.tracks.size() != qFromBigEndian<quint16>(run->bytes.constData() + 10))
            return end(QStringLiteral("LibreScore returned an incomplete MIDI file. Try the download again."));
        const MidiScore read = scoreFromMidi(r.file, q.parts);
        r.score = read.score;
        r.facts = read.facts;
        r.tracks = read.tracks;
        r.barTicks = read.barTicks;
        r.midi = run->bytes;
        r.score.title = titleFromFile(r.sourceFile);
        const QString suffix = QStringLiteral(" - Full score");
        if (r.score.title.endsWith(suffix)) r.score.title.chop(suffix.size());
        // A sequence name may be present on the conductor track. A track
        // containing notes is often just named after the instrument.
        const auto& first = r.file.tracks.first();
        if (first.notes == 0 && first.name != "Track 1" && first.name != "Conductor" && first.name != "Tempo")
            r.score.title = first.name;
        if (r.score.title.isEmpty()) r.score.title = r.sourceFile;
        if (!done(ScoreStep::Notes, QStringLiteral("%1, %2").arg(r.facts.format, counted(int(r.score.measures.size()), "measure", "measures")))) return;
    } else if (run->from <= ScoreStep::Notes) {
        if (!begin(ScoreStep::Notes)) return;
        ReadOptions o;
        o.parts = q.parts;
        Score score;
        ScoreFacts facts;
        QString why;
        const bool ok = readScoreData(run->bytes, o, &score, &facts, &why);
        r.score = score;
        if (!facts.parts.isEmpty()) r.facts = facts;
        if (!ok) return end(why.isEmpty() ? QStringLiteral("The score couldn't be read") : why);
        if (r.score.title.isEmpty()) r.score.title = !q.name.isEmpty() ? q.name : titleFromFile(q.path);
        if (!done(ScoreStep::Notes, QStringLiteral("%1, %2").arg(r.facts.format, counted(int(r.score.measures.size()), "measure", "measures")))) return;
    }

    if (libreScore && run->from <= ScoreStep::Order) {
        if (!begin(ScoreStep::Order)) return;
        r.played = perform(r.score, false);
        if (r.played.notes.isEmpty()) return end(QStringLiteral("There are no notes to play in this score"));
        if (!done(ScoreStep::Order, lengthText(r.played.totalSeconds()))) return;
    } else if (run->from <= ScoreStep::Order) {
        if (!begin(ScoreStep::Order)) return;
        r.played = perform(r.score, q.repeats);
        if (r.played.notes.isEmpty()) return end(QStringLiteral("There are no notes to play in this score"));
        MidiOptions o;
        o.title = r.score.title;
        int ppq = 480;
        r.midi = toMidi(r.score, r.played, o, &ppq);
        QString why;
        if (!Midi::parse(r.midi, &r.file, &why)) return end(QStringLiteral("The notes couldn't be put in time: %1").arg(why));
        r.file.warnings.clear();
        r.barTicks.clear();
        for (const Frac& at : std::as_const(r.played.orderStart)) r.barTicks << qRound64(at.value() * ppq);
        const int more = int(r.played.order.size() - r.score.measures.size());
        const QString length = lengthText(r.played.totalSeconds());
        if (!done(ScoreStep::Order, more > 0 ? QStringLiteral("%1, %2 measures repeated").arg(length).arg(more) : length)) return;
    }

    if (!begin(ScoreStep::Sheet)) return;
    Midi::Options o = q.sheet;
    o.tracks = libreScore ? r.tracks : QSet<int>();
    o.barTicks = r.barTicks;
    const QString source = libreScore ? r.sourceFile : !q.path.isEmpty() ? QFileInfo(q.path).fileName() : q.name.isEmpty() ? QUrl(q.url).fileName() : q.name;
    r.sheet = Midi::convert(r.file, o, source);
    if (!done(ScoreStep::Sheet, QStringLiteral("%1, %2").arg(counted(r.sheet.notes, "note", "notes"), counted(r.sheet.chords, "chord", "chords")))) return;
    end({});
}

}
