#include "Recovery.h"
#include "Paths.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>

namespace {
QString safeKey(QString key) { return key.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_")); }
}

Recovery& Recovery::instance() {
    static Recovery r;
    return r;
}

QString Recovery::dir() const { return Paths::sub(QStringLiteral("recovery")); }

Recovery::Recovery() {
    const QDir d(dir());
    for (const QFileInfo& fi : d.entryInfoList({QStringLiteral("*.json")}, QDir::Files, QDir::Time)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        RecoveryDraft r;
        r.key = o.value("key").toString();
        r.sheetId = o.value("sheetId").toString();
        r.name = o.value("name").toString();
        r.text = o.value("text").toString();
        r.baseText = o.value("baseText").toString();
        r.source = o.value("source").toString();
        r.savedAt = QDateTime::fromString(o.value("savedAt").toString(), Qt::ISODate);
        f.close();
        // A copy identical to what was saved has nothing to recover.
        if (r.key.isEmpty() || r.text == r.baseText) { QFile::remove(fi.absoluteFilePath()); continue; }
        // Newest copy per editor wins.
        bool seen = false;
        for (const auto& p : m_pending) seen |= p.key == r.key;
        if (seen) { QFile::remove(fi.absoluteFilePath()); continue; }
        // Keep the pending copy under a different name so this run's editors can't overwrite it.
        const QString kept = d.filePath(QStringLiteral("pending-") + safeKey(r.key) + QStringLiteral(".json"));
        if (fi.absoluteFilePath() != kept) {
            QFile::remove(kept);
            if (!QFile::rename(fi.absoluteFilePath(), kept)) continue;
        }
        m_pending << r;
    }
}

void Recovery::stash(const RecoveryDraft& draft) {
    if (draft.key.isEmpty()) return;
    if (draft.text == draft.baseText) { drop(draft.key); return; }
    const QJsonObject o{{"key", draft.key}, {"sheetId", draft.sheetId}, {"name", draft.name}, {"text", draft.text},
                        {"baseText", draft.baseText}, {"source", draft.source},
                        {"savedAt", QDateTime::currentDateTime().toString(Qt::ISODate)}};
    QSaveFile f(QDir(dir()).filePath(safeKey(draft.key) + QStringLiteral(".json")));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
}

void Recovery::drop(const QString& key) {
    QFile::remove(QDir(dir()).filePath(safeKey(key) + QStringLiteral(".json")));
}

void Recovery::dropAll() {
    const QDir d(dir());
    for (const QFileInfo& fi : d.entryInfoList({QStringLiteral("*.json")}, QDir::Files))
        if (!fi.fileName().startsWith(QStringLiteral("pending-"))) QFile::remove(fi.absoluteFilePath());
}

QVector<RecoveryDraft> Recovery::pending() const { return m_pending; }

void Recovery::discardPending(const QString& key) {
    for (int i = 0; i < m_pending.size(); ++i) {
        if (m_pending[i].key != key) continue;
        QFile::remove(QDir(dir()).filePath(QStringLiteral("pending-") + safeKey(key) + QStringLiteral(".json")));
        m_pending.removeAt(i);
        return;
    }
}

void Recovery::discardAllPending() {
    const QStringList keys = [this] { QStringList k; for (const auto& r : m_pending) k << r.key; return k; }();
    for (const QString& k : keys) discardPending(k);
}
