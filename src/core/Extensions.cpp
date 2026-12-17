#include "Extensions.h"
#include "Paths.h"

#include <QColor>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

Extensions& Extensions::instance() {
    static Extensions e;
    return e;
}

Extensions::Extensions() { reload(); }

QString Extensions::folder() const { return Paths::sub(QStringLiteral("extensions")); }

QHash<QString, QString> Extensions::permissionDescriptions() {
    return {
        {"themes", "Add color themes (Settings → Themes & Appearance)"},
        {"commands", "Add commands to the command palette (Ctrl+K)"},
        {"sheets.read", "Find sheets in your library by name, to open them from its commands"},
        {"sheets.add", "Offer sheets you can add to your library (you choose which)"},
        {"playback", "Start and pause the autoplayer from its commands"},
    };
}

QHash<QString, QString> Extensions::actions() {
    return {
        {"navigate", "commands"},        // argument: page key
        {"setTheme", "commands"},        // argument: theme name
        {"setProfile", "commands"},      // argument: playback profile name
        {"loadSheet", "sheets.read"},    // argument: sheet name
        {"startPlayback", "playback"},
        {"pausePlayback", "playback"},
    };
}

ExtensionInfo Extensions::load(const QString& dir) const {
    ExtensionInfo x;
    x.folder = dir;
    QFile f(QDir(dir).filePath(QStringLiteral("extension.json")));
    if (f.size() > 1024 * 1024) { x.problem = QStringLiteral("The manifest is too large"); return x; }
    if (!f.open(QIODevice::ReadOnly)) { x.problem = QStringLiteral("No extension.json"); return x; }
    QJsonParseError err{};
    const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !d.isObject()) {
        x.problem = QStringLiteral("extension.json isn't valid JSON (%1)").arg(err.errorString());
        return x;
    }
    const QJsonObject o = d.object();
    x.id = o.value("id").toString().trimmed();
    x.name = o.value("name").toString().simplified().left(60);
    x.version = o.value("version").toString().simplified().left(20);
    x.author = o.value("author").toString().simplified().left(60);
    x.description = o.value("description").toString().simplified().left(300);
    if (!QRegularExpression(QStringLiteral("^[A-Za-z0-9._-]{2,64}$")).match(x.id).hasMatch()) {
        x.problem = QStringLiteral("The id must be 2–64 letters, digits, dots, dashes or underscores");
        return x;
    }
    if (x.name.isEmpty()) x.name = x.id;
    const auto known = permissionDescriptions();
    for (const QJsonValue& v : o.value("permissions").toArray()) {
        const QString p = v.toString();
        if (!known.contains(p)) { x.problem = QStringLiteral("Asks for an unknown permission “%1”").arg(p); return x; }
        if (!x.permissions.contains(p)) x.permissions << p;
    }
    const QJsonObject c = o.value("contributes").toObject();
    auto needs = [&](const QString& perm, const QString& what) {
        if (x.permissions.contains(perm)) return true;
        x.problem = QStringLiteral("Contributes %1 without the “%2” permission").arg(what, perm);
        return false;
    };
    const QStringList colorKeys = {"bg", "sheet", "panel", "raised", "hover", "border", "borderStrong", "text",
                                   "text2", "text3", "accent", "success", "warning", "danger", "info", "menu", "selection"};
    for (const QJsonValue& v : c.value("themes").toArray()) {
        if (!needs("themes", "themes")) return x;
        const QJsonObject t = v.toObject();
        const QString name = t.value("name").toString().simplified().left(40);
        const QJsonObject colors = t.value("colors").toObject();
        if (name.isEmpty()) { x.problem = QStringLiteral("A theme has no name"); return x; }
        QJsonObject clean;
        for (const QString& k : colorKeys) {
            if (!colors.contains(k)) continue;
            const QColor col = QColor::fromString(colors.value(k).toString());
            if (!col.isValid()) { x.problem = QStringLiteral("Theme “%1” has an invalid color for %2").arg(name, k); return x; }
            clean[k] = col.name();
        }
        x.themes.append(QJsonObject{{"name", name}, {"dark", t.value("dark").toBool(true)}, {"colors", clean},
                                    {"extension", x.id}});
    }
    const auto acts = actions();
    for (const QJsonValue& v : c.value("commands").toArray()) {
        if (!needs("commands", "commands")) return x;
        const QJsonObject cmd = v.toObject();
        ExtensionCommand ec{x.id, cmd.value("title").toString().simplified().left(60),
                            cmd.value("action").toString(), cmd.value("argument").toString().left(120)};
        if (ec.title.isEmpty() || !acts.contains(ec.action)) {
            x.problem = QStringLiteral("Command “%1” uses an action shhh doesn't offer").arg(ec.title);
            return x;
        }
        if (!needs(acts.value(ec.action), QStringLiteral("the “%1” action").arg(ec.action))) return x;
        x.commands << ec;
    }
    for (const QJsonValue& v : c.value("sheets").toArray()) {
        if (!needs("sheets.add", "sheets")) return x;
        const QJsonObject s = v.toObject();
        ExtensionSheet es{x.id, s.value("name").toString().simplified().left(80), s.value("text").toString().left(512 * 1024)};
        if (es.name.isEmpty() || es.text.trimmed().isEmpty()) { x.problem = QStringLiteral("A sheet has no name or notes"); return x; }
        x.sheets << es;
    }
    for (auto it = c.begin(); it != c.end(); ++it)
        if (it.key() != "themes" && it.key() != "commands" && it.key() != "sheets") x.ignored << it.key();
    x.valid = true;
    return x;
}

void Extensions::reload() {
    m_items.clear();
    const QDir root(folder());
    for (const QFileInfo& fi : root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        ExtensionInfo x = load(fi.absoluteFilePath());
        if (x.id.isEmpty()) x.id = fi.fileName();
        if (x.valid) {
            const QStringList granted = Paths::settings().value(QStringLiteral("extensions/%1/granted").arg(x.id)).toStringList();
            const bool on = Paths::settings().value(QStringLiteral("extensions/%1/enabled").arg(x.id), false).toBool();
            // Enabled only if every permission it now asks for was granted (an update asking for more turns it off).
            bool all = true;
            for (const QString& p : x.permissions) all &= granted.contains(p);
            x.enabled = on && all;
        }
        bool duplicate = false;
        for (const auto& other : m_items) duplicate |= other.id == x.id;
        if (duplicate) { x.valid = false; x.enabled = false; x.problem = QStringLiteral("Another extension uses the same id"); }
        m_items << x;
    }
    emit changed();
}

const ExtensionInfo* Extensions::find(const QString& id) const {
    for (const auto& x : m_items)
        if (x.id == id) return &x;
    return nullptr;
}

bool Extensions::setEnabled(const QString& id, bool on, QString* error) {
    for (auto& x : m_items) {
        if (x.id != id) continue;
        if (on && !x.valid) { if (error) *error = x.problem; return false; }
        x.enabled = on;
        Paths::settings().setValue(QStringLiteral("extensions/%1/enabled").arg(id), on);
        Paths::settings().setValue(QStringLiteral("extensions/%1/granted").arg(id), on ? x.permissions : QStringList());
        emit changed();
        return true;
    }
    if (error) *error = QStringLiteral("Extension not found");
    return false;
}

QVector<ExtensionCommand> Extensions::commands() const {
    QVector<ExtensionCommand> out;
    for (const auto& x : m_items) if (x.enabled) out += x.commands;
    return out;
}

QVector<ExtensionSheet> Extensions::sheets() const {
    QVector<ExtensionSheet> out;
    for (const auto& x : m_items) if (x.enabled) out += x.sheets;
    return out;
}

QJsonArray Extensions::themes() const {
    QJsonArray out;
    for (const auto& x : m_items)
        if (x.enabled) for (const QJsonValue& t : x.themes) out.append(t);
    return out;
}
