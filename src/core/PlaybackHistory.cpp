#include "PlaybackHistory.h"
#include "Preferences.h"
#include "Paths.h"
#include "SheetStore.h"

#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

namespace {
QString filePath() { return QDir(Paths::dataDir()).filePath(QStringLiteral("history.json")); }

QJsonObject toJson(const PlaybackSession& s) {
    return QJsonObject{{"id", s.id}, {"sheetId", s.sheetId}, {"sheetName", s.sheetName},
                       {"started", s.started.toString(Qt::ISODate)}, {"ended", s.ended.toString(Qt::ISODate)},
                       {"activeMs", double(s.activeMs)}, {"notesPlayed", s.notesPlayed}, {"total", s.total},
                       {"furthest", s.furthest}, {"completed", s.completed}, {"loops", s.loops},
                       {"profileId", s.profileId}, {"profileName", s.profileName}, {"transpose", s.transpose},
                       {"octave", s.octave}, {"target", s.target}, {"sectionLoop", s.sectionLoop}, {"draft", s.draft},
                       {"mode", s.mode}, {"humanizer", s.humanizer}, {"intervals", [&s] {
                           QJsonArray a;
                           for (int v : s.intervalsMs) a.append(v);
                           return a;
                       }()}};
}

PlaybackSession fromJson(const QJsonObject& o) {
    PlaybackSession s;
    s.id = o.value("id").toString();
    s.sheetId = o.value("sheetId").toString();
    s.sheetName = o.value("sheetName").toString();
    s.started = QDateTime::fromString(o.value("started").toString(), Qt::ISODate);
    s.ended = QDateTime::fromString(o.value("ended").toString(), Qt::ISODate);
    s.activeMs = qint64(o.value("activeMs").toDouble());
    s.notesPlayed = o.value("notesPlayed").toInt();
    s.total = o.value("total").toInt();
    s.furthest = o.value("furthest").toInt();
    s.completed = o.value("completed").toBool();
    s.loops = o.value("loops").toInt();
    s.profileId = o.value("profileId").toString();
    s.profileName = o.value("profileName").toString();
    s.transpose = o.value("transpose").toInt();
    s.octave = o.value("octave").toInt();
    s.target = o.value("target").toString();
    s.sectionLoop = o.value("sectionLoop").toBool();
    s.draft = o.value("draft").toBool();
    s.mode = o.value("mode").toString("Manual");
    s.humanizer = o.value("humanizer").toString();
    for (const QJsonValue& v : o.value("intervals").toArray())
        if (s.intervalsMs.size() < PlaybackSession::kMaxIntervals) s.intervalsMs << std::max(0, v.toInt());
    return s;
}
} // namespace

PlaybackHistory& PlaybackHistory::instance() {
    static PlaybackHistory h;
    return h;
}

PlaybackHistory::PlaybackHistory() {
    reload();
    applyRetention();
    m_retention.setInterval(60 * 60 * 1000);
    connect(&m_retention, &QTimer::timeout, this, &PlaybackHistory::applyRetention);
    m_retention.start();
    // A shorter retention takes effect as soon as it's chosen (Settings asks first).
    connect(&Preferences::instance(), &Preferences::changed, this, &PlaybackHistory::applyRetention);
}

int PlaybackHistory::olderThan(int days, const QDateTime& now) const {
    if (days <= 0) return 0;
    const QDateTime cutoff = now.addDays(-days);
    int n = 0;
    for (const auto& s : m_items) n += (s.ended.isValid() ? s.ended : s.started) < cutoff;
    return n;
}

int PlaybackHistory::prune(int days, const QDateTime& now) {
    if (days <= 0) return 0;
    const QDateTime cutoff = now.addDays(-days);
    const auto before = m_items.size();
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(),
                                 [&](const PlaybackSession& s) { return (s.ended.isValid() ? s.ended : s.started) < cutoff; }),
                  m_items.end());
    const int removed = int(before - m_items.size());
    if (removed) {
        save();
        emit changed();
    }
    return removed;
}

void PlaybackHistory::applyRetention() { prune(Preferences::instance().historyRetentionDays()); }

void PlaybackHistory::reload() {
    m_items.clear();
    QFile f(filePath());
    if (f.open(QIODevice::ReadOnly)) {
        for (const QJsonValue& v : QJsonDocument::fromJson(f.readAll()).array()) {
            PlaybackSession s = fromJson(v.toObject());
            if (!s.id.isEmpty() && s.started.isValid() && s.notesPlayed > 0) m_items << s;
        }
    }
    std::sort(m_items.begin(), m_items.end(), [](const auto& a, const auto& b) { return a.started > b.started; });
    emit changed();
}

bool PlaybackHistory::save() const {
    QJsonArray arr;
    for (const auto& s : m_items) arr.append(toJson(s));
    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
    return f.commit();
}

void PlaybackHistory::add(const PlaybackSession& session) {
    if (session.notesPlayed <= 0) return;   // nothing was played: not a session
    PlaybackSession s = session;
    if (s.id.isEmpty()) s.id = QUuid::createUuid().toString(QUuid::Id128).left(12);
    m_items.prepend(s);
    std::stable_sort(m_items.begin(), m_items.end(), [](const auto& a, const auto& b) { return a.started > b.started; });
    while (m_items.size() > kMaxSessions) m_items.removeLast();
    save();
    emit changed();
    applyRetention();
}

bool PlaybackHistory::remove(const QString& id) {
    const auto before = m_items.size();
    m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [&](const auto& s) { return s.id == id; }), m_items.end());
    if (m_items.size() == before) return false;
    save();
    emit changed();
    return true;
}

void PlaybackHistory::clear() {
    if (m_items.isEmpty()) return;
    m_items.clear();
    save();
    emit changed();
}

qint64 PlaybackHistory::totalActiveMs() const {
    qint64 t = 0;
    for (const auto& s : m_items) t += s.activeMs;
    return t;
}

QVector<QPair<QString, int>> PlaybackHistory::mostPlayed(int limit) const {
    // Grouped by sheet id (a renamed sheet stays one entry); shown with its current name.
    QHash<QString, int> count;
    QHash<QString, QString> name;
    QHash<QString, QDateTime> last;
    for (const auto& s : m_items) {
        const QString key = s.sheetId.isEmpty() ? QStringLiteral("name:") + s.sheetName : s.sheetId;
        ++count[key];
        if (!name.contains(key)) {
            const SheetEntry* e = SheetStore::instance().find(s.sheetId);
            name[key] = e ? e->name : s.sheetName;
            last[key] = s.started;
        }
    }
    QVector<QPair<QString, int>> out;
    QStringList keys = count.keys();
    std::sort(keys.begin(), keys.end(), [&](const QString& a, const QString& b) {
        return count[a] != count[b] ? count[a] > count[b] : last[a] > last[b];
    });
    for (const QString& k : keys) {
        if (out.size() >= limit) break;
        out.push_back({name[k], count[k]});
    }
    return out;
}

const PlaybackSession* PlaybackHistory::lastFor(const QString& sheetId) const {
    for (const auto& s : m_items)
        if (s.sheetId == sheetId) return &s;
    return nullptr;
}

const PlaybackSession* PlaybackHistory::lastCompletedFor(const QString& sheetId) const {
    for (const auto& s : m_items)
        if (s.sheetId == sheetId && s.completed && !s.draft) return &s;
    return nullptr;
}

QString PlaybackHistory::formatDuration(qint64 ms) {
    const qint64 secs = std::max<qint64>(0, ms / 1000);
    if (secs < 60) return QStringLiteral("%1s").arg(secs);
    if (secs < 3600) return QStringLiteral("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QLatin1Char('0'));
    const qint64 mins = secs / 60;
    return mins % 60 ? QStringLiteral("%1 h %2 min").arg(mins / 60).arg(mins % 60) : QStringLiteral("%1 h").arg(mins / 60);
}
