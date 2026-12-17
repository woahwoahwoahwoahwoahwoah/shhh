#include "WorkspaceStore.h"
#include "Paths.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

namespace {
QString filePath() { return QDir(Paths::dataDir()).filePath(QStringLiteral("workspace.json")); }
}

WorkspaceStore& WorkspaceStore::instance() {
    static WorkspaceStore s;
    return s;
}

WorkspaceStore::WorkspaceStore() { reload(); }

void WorkspaceStore::reload() {
    m_layouts.clear();
    m_session = {};
    QFile f(filePath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        if (root.value("format").toString() == QLatin1String("shhh-workspace") && root.value("version").toInt() <= kVersion) {
            for (const QJsonValue& v : root.value("layouts").toArray()) {
                const QJsonObject o = v.toObject();
                SavedLayout l{o.value("name").toString().simplified().left(40), QDateTime::fromString(o.value("saved").toString(), Qt::ISODate),
                              o.value("layout").toObject()};
                if (!l.name.isEmpty() && !find(l.name) && m_layouts.size() < kMaxLayouts) m_layouts << l;
            }
            m_session = root.value("session").toObject();
        }
    }
    emit changed();
}

bool WorkspaceStore::write() const {
    QJsonArray layouts;
    for (const SavedLayout& l : m_layouts)
        layouts.append(QJsonObject{{"name", l.name}, {"saved", l.saved.toString(Qt::ISODate)}, {"layout", l.layout}});
    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{"format", "shhh-workspace"}, {"version", kVersion}, {"layouts", layouts}, {"session", m_session}})
                .toJson(QJsonDocument::Compact));
    return f.commit();
}

const SavedLayout* WorkspaceStore::find(const QString& name) const {
    for (const SavedLayout& l : m_layouts)
        if (l.name.compare(name.simplified(), Qt::CaseInsensitive) == 0) return &l;
    return nullptr;
}

QString WorkspaceStore::uniqueName(const QString& base) const {
    const QString stem = base.simplified().isEmpty() ? QStringLiteral("Layout") : base.simplified().left(34);
    if (!find(stem)) return stem;
    for (int i = 2;; ++i)
        if (const QString n = QStringLiteral("%1 %2").arg(stem).arg(i); !find(n)) return n;
}

QString WorkspaceStore::saveLayout(const QString& name, const QJsonObject& layout, QString* error) {
    const QString clean = name.simplified().left(40);
    if (clean.isEmpty()) { if (error) *error = QStringLiteral("Give the layout a name"); return {}; }
    for (SavedLayout& l : m_layouts) {
        if (l.name.compare(clean, Qt::CaseInsensitive) != 0) continue;
        l.layout = layout;
        l.saved = QDateTime::currentDateTime();
        write();
        emit changed();
        return l.name;
    }
    if (m_layouts.size() >= kMaxLayouts) {
        if (error) *error = QStringLiteral("You can keep up to %1 layouts — delete one first").arg(kMaxLayouts);
        return {};
    }
    m_layouts << SavedLayout{clean, QDateTime::currentDateTime(), layout};
    write();
    emit changed();
    return clean;
}

bool WorkspaceStore::renameLayout(const QString& from, const QString& to, QString* error) {
    const QString clean = to.simplified().left(40);
    if (clean.isEmpty()) { if (error) *error = QStringLiteral("Give the layout a name"); return false; }
    const SavedLayout* other = find(clean);
    if (other && other->name.compare(from, Qt::CaseInsensitive) != 0) {
        if (error) *error = QStringLiteral("There's already a layout called “%1”").arg(other->name);
        return false;
    }
    for (SavedLayout& l : m_layouts) {
        if (l.name.compare(from, Qt::CaseInsensitive) != 0) continue;
        l.name = clean;
        write();
        emit changed();
        return true;
    }
    if (error) *error = QStringLiteral("That layout no longer exists");
    return false;
}

bool WorkspaceStore::removeLayout(const QString& name) {
    const auto n = m_layouts.removeIf([&](const SavedLayout& l) { return l.name.compare(name, Qt::CaseInsensitive) == 0; });
    if (!n) return false;
    write();
    emit changed();
    return true;
}

void WorkspaceStore::setSession(const QJsonObject& session) {
    if (session == m_session) return;
    m_session = session;
    write();
}
