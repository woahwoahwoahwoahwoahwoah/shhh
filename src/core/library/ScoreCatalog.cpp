#include "ScoreCatalog.h"
#include "SheetExtract.h"
#include "SheetLibrary.h"
#include "core/Paths.h"
#include "core/SheetStore.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>
#include <algorithm>

std::function<Http::Response(const Http::Request&)> ScoreCatalog::fetch = [](const Http::Request& r) { return Http::get(r); };

namespace {
constexpr quint32 kMagic = 0x53434f52;
constexpr qint32 kVersion = 1;
constexpr qint64 kLargestList = 24 * 1024 * 1024;

QDataStream& operator<<(QDataStream& d, const ScoreListing& s) {
    return d << s.id << s.title << s.work << s.composer << s.key << s.words << s.url << s.page << qint32(s.notes) << quint8(s.players) << s.haystack;
}

QDataStream& operator>>(QDataStream& d, ScoreListing& s) {
    qint32 notes = 0;
    quint8 players = 0;
    d >> s.id >> s.title >> s.work >> s.composer >> s.key >> s.words >> s.url >> s.page >> notes >> players >> s.haystack;
    s.notes = notes;
    s.players = ScoreListing::Players(std::min<quint8>(players, 2));
    return d;
}

QString whyNot(const Http::Response& r) {
    if (!r.error.isEmpty()) return r.error;
    if (r.status != 200) return QStringLiteral("it answered with error %1").arg(r.status);
    if (r.truncated) return QStringLiteral("the list is larger than expected");
    return {};
}
}

struct ScoreCatalog::Saved {
    QVector<QVector<ScoreListing>> lists;
    QVector<Shelf> shelves;
};

struct ScoreCatalog::Run {
    Http::Cancel stop;
    QString file;
    bool load = false;
    bool everything = false;
    bool mayFetch = true;
    Saved data;
};

ScoreCatalog& ScoreCatalog::instance() {
    static ScoreCatalog c;
    return c;
}

ScoreCatalog::ScoreCatalog() {
    const int n = int(ScoreLists::sources().size());
    m_lists.resize(n);
    m_shelves.resize(n);
    QFile f(QDir(folder()).filePath(QStringLiteral("made.json")));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        for (auto it = o.begin(); it != o.end(); ++it) m_sheets.insert(it.key(), it.value().toString());
    }
    if (qApp) connect(qApp, &QCoreApplication::aboutToQuit, this, &ScoreCatalog::shutdown);
}

QString ScoreCatalog::folder() const { return QDir(Paths::dataDir()).filePath(QStringLiteral("score-lists")); }

bool ScoreCatalog::load(const QString& file, Saved* out) {
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QDataStream d(&f);
    d.setVersion(QDataStream::Qt_6_5);
    quint32 magic = 0;
    qint32 version = 0, count = 0;
    d >> magic >> version >> count;
    if (magic != kMagic || version != kVersion || count < 0 || count > 64) return false;
    for (int i = 0; i < count; ++i) {
        QString id;
        QDateTime fetched;
        qint32 n = 0;
        d >> id >> fetched >> n;
        if (d.status() != QDataStream::Ok || n < 0 || n > 200000) return false;
        QVector<ScoreListing> list;
        list.reserve(n);
        for (int k = 0; k < n && d.status() == QDataStream::Ok; ++k) {
            ScoreListing s;
            d >> s;
            list << s;
        }
        if (d.status() != QDataStream::Ok) return false;
        for (int s = 0; s < ScoreLists::sources().size(); ++s) {
            if (ScoreLists::sources()[s].id != id) continue;
            for (ScoreListing& e : list) e.source = s;
            out->lists[s] = list;
            out->shelves[s].fetched = fetched;
            out->shelves[s].scores = n;
        }
    }
    return true;
}

bool ScoreCatalog::save(const QString& file, const Saved& data) {
    QDir().mkpath(QFileInfo(file).absolutePath());
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return false;
    QDataStream d(&f);
    d.setVersion(QDataStream::Qt_6_5);
    d << kMagic << kVersion << qint32(data.lists.size());
    for (int i = 0; i < data.lists.size(); ++i) {
        d << ScoreLists::sources()[i].id << data.shelves[i].fetched << qint32(data.lists[i].size());
        for (const ScoreListing& s : data.lists[i]) d << s;
    }
    return d.status() == QDataStream::Ok && f.commit();
}

void ScoreCatalog::open(bool download) {
    if (m_run) {
        m_wanted |= download;
        return;
    }
    download = download && !m_stopped && SheetLibrary::instance().autoRefresh();
    const QDateTime now = QDateTime::currentDateTime();
    const bool old = std::any_of(m_shelves.cbegin(), m_shelves.cend(), [&](const Shelf& s) { return !s.fetched.isValid() || s.fetched.daysTo(now) >= kFreshDays; });
    if (!m_loaded || (old && download)) launch(false, download);
}

void ScoreCatalog::refresh() {
    m_stopped = false;
    if (!m_run) launch(true, true);
}

void ScoreCatalog::cancel() {
    if (!m_run) return;
    m_run->stop.cancel();
    m_run.reset();
    m_stopped = true;
    m_fetching = false;
    emit progressChanged();
}

void ScoreCatalog::launch(bool everything, bool download) {
    if (m_thread) {
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
    }
    auto run = std::make_shared<Run>();
    run->file = QDir(folder()).filePath(QStringLiteral("lists.bin"));
    run->load = !m_loaded;
    run->everything = everything;
    run->mayFetch = download;
    run->data.lists = m_lists;
    run->data.shelves = m_shelves;
    m_run = run;
    m_wanted = false;
    m_read = 0;
    m_thread = QThread::create([this, run] { work(run); });
    m_thread->start(QThread::LowPriority);
    emit progressChanged();
}

void ScoreCatalog::post(const std::shared_ptr<Run>& run, const std::function<void()>& what) {
    QMetaObject::invokeMethod(this, [this, run, what] { if (m_run == run) what(); }, Qt::QueuedConnection);
}

void ScoreCatalog::work(const std::shared_ptr<Run>& run) {
    Saved& data = run->data;
    auto show = [&] {
        const Saved copy = data;
        post(run, [this, copy] {
            m_lists = copy.lists;
            m_shelves = copy.shelves;
            adopt();
        });
    };
    if (run->load) {
        load(run->file, &data);
        post(run, [this] { m_loaded = true; });
        show();
    }
    const QDateTime now = QDateTime::currentDateTime();
    QVector<int> wanted;
    for (int i = 0; i < data.shelves.size(); ++i)
        if (run->everything || !data.shelves[i].fetched.isValid() || data.shelves[i].fetched.daysTo(now) >= kFreshDays) wanted << i;
    if (!run->mayFetch) wanted.clear();
    int good = 0;
    if (!wanted.isEmpty()) {
        const int already = int(data.shelves.size() - wanted.size());
        post(run, [this, already] {
            m_fetching = true;
            m_read = already;
            emit progressChanged();
        });
    }
    for (int i : std::as_const(wanted)) {
        if (run->stop.cancelled()) return;
        Http::Request get;
        Http::splitUrl(ScoreLists::sources()[i].list, &get.host, &get.pathAndQuery);
        get.maxBytes = kLargestList;
        get.timeoutMs = 20000;
        get.cancel = &run->stop;
        const Http::Response answer = fetch(get);
        if (run->stop.cancelled()) return;
        QString why = whyNot(answer);
        if (why.isEmpty()) {
            const QVector<ScoreListing> list = ScoreLists::read(i, answer.body);
            if (list.isEmpty()) why = QStringLiteral("the list couldn't be read");
            else {
                data.lists[i] = list;
                data.shelves[i].fetched = now;
                data.shelves[i].scores = int(list.size());
                ++good;
            }
        }
        data.shelves[i].error = why;
        show();
        post(run, [this] {
            ++m_read;
            emit progressChanged();
        });
    }
    if (good) save(run->file, data);
    const bool ok = wanted.isEmpty() || good > 0;
    post(run, [this, ok] {
        m_run.reset();
        m_fetching = false;
        emit progressChanged();
        emit finished(ok);
        if (m_wanted) open();
    });
}

void ScoreCatalog::adopt() {
    m_scores.clear();
    m_byId.clear();
    for (const auto& list : std::as_const(m_lists)) m_scores += list;
    m_byId.reserve(m_scores.size());
    for (int i = 0; i < m_scores.size(); ++i) m_byId.insert(m_scores[i].id, i);
    emit changed();
}

const ScoreListing* ScoreCatalog::find(const QString& id) const {
    const int i = m_byId.value(id, -1);
    return i < 0 ? nullptr : &m_scores[i];
}

QVector<int> ScoreCatalog::query(const Query& q) const {
    struct Hit {
        int index, score;
    };
    const SearchTerms terms(q.text);
    QVector<Hit> hits;
    for (int i = 0; i < m_scores.size(); ++i) {
        const ScoreListing& s = m_scores[i];
        if (q.source >= 0 && s.source != q.source) continue;
        if (q.players >= 0 && int(s.players) != q.players) continue;
        if (!q.composer.isEmpty() && s.composer != q.composer) continue;
        bool all = true;
        const int score = terms.empty() ? 0 : terms.score(s.haystack, &all);
        if (all) hits.push_back({i, score});
    }
    auto surname = [](const QString& name) { return name.section(QLatin1Char(' '), -1); };
    std::sort(hits.begin(), hits.end(), [&](const Hit& a, const Hit& b) {
        const ScoreListing &x = m_scores[a.index], &y = m_scores[b.index];
        if (q.sort == Sort::Title) {
            if (const int c = x.title.localeAwareCompare(y.title); c) return c < 0;
        } else if (q.sort == Sort::Composer) {
            if (const int c = surname(x.composer).localeAwareCompare(surname(y.composer)); c) return c < 0;
            if (x.composer != y.composer) return x.composer < y.composer;
        } else {
            if (a.score != b.score) return a.score > b.score;
            if (x.players != y.players) return x.players < y.players;
        }
        return a.index < b.index;
    });
    QVector<int> out;
    out.reserve(hits.size());
    for (const Hit& h : std::as_const(hits)) out << h.index;
    return out;
}

QVector<QPair<QString, int>> ScoreCatalog::composers(const Query& q) const {
    Query all = q;
    all.composer.clear();
    all.sort = Sort::Best;
    QHash<QString, int> counts;
    for (int i : query(all)) if (!m_scores[i].composer.isEmpty()) ++counts[m_scores[i].composer];
    QVector<QPair<QString, int>> out;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) out << qMakePair(it.key(), it.value());
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
    return out;
}

QDateTime ScoreCatalog::checked() const {
    QDateTime oldest;
    for (const Shelf& s : m_shelves) if (s.fetched.isValid() && (!oldest.isValid() || s.fetched < oldest)) oldest = s.fetched;
    return oldest;
}

QString ScoreCatalog::trouble() const {
    for (const Shelf& s : m_shelves) if (!s.error.isEmpty()) return s.error;
    return {};
}

QString ScoreCatalog::sheetFor(const QString& id) const {
    const QString sheet = m_sheets.value(id);
    return !sheet.isEmpty() && SheetStore::instance().find(sheet) ? sheet : QString();
}

void ScoreCatalog::noteSheet(const QString& id, const QString& sheet) {
    m_sheets.insert(id, sheet);
    QDir().mkpath(folder());
    QJsonObject o;
    for (auto it = m_sheets.cbegin(); it != m_sheets.cend(); ++it) o.insert(it.key(), it.value());
    QSaveFile f(QDir(folder()).filePath(QStringLiteral("made.json")));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        f.commit();
    }
    emit changed();
}

bool ScoreCatalog::waitIdle(int ms) {
    QElapsedTimer t;
    t.start();
    while (m_run && t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (m_run) QThread::msleep(5);
    }
    QCoreApplication::processEvents();
    return !m_run;
}

void ScoreCatalog::shutdown() {
    if (m_run) m_run->stop.cancel();
    m_run.reset();
    if (!m_thread) return;
    m_thread->wait(15000);
    if (m_thread->isFinished()) delete m_thread;
    m_thread = nullptr;
}

void ScoreCatalog::forget() {
    shutdown();
    m_loaded = m_fetching = m_stopped = false;
    m_read = 0;
    m_sheets.clear();
    for (auto& l : m_lists) l.clear();
    for (Shelf& s : m_shelves) s = Shelf{};
    adopt();
}
