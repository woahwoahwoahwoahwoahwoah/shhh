#include "Presets.h"
#include "Humanizer.h"
#include "Paths.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

namespace {
QString filePath() { return QDir(Paths::dataDir()).filePath(QStringLiteral("presets.json")); }

QString manualName(const QString& id) {
    for (const auto& m : HumanizerStore::instance().manualProfiles()) if (m.id == id) return m.name;
    return {};
}
QString autoName(const QString& id) {
    for (const auto& a : HumanizerStore::instance().autoProfiles()) if (a.id == id) return a.name;
    return {};
}
bool profileExists(const QString& id) {
    for (const auto& p : Preferences::instance().profiles()) if (p.id == id) return true;
    return false;
}
} // namespace

// ------------------------------------------------------------ PlaybackPreset
QJsonObject PlaybackPreset::toJson() const {
    return {{"id", id}, {"name", name}, {"mode", Preferences::modeKey(mode)},
            {"speed", speed}, {"manualHumanizer", manualHumanizer}, {"autoHumanizer", autoHumanizer},
            {"playbackProfile", playbackProfile}, {"transpose", transpose}, {"octave", octave},
            {"loopSheet", loopSheet}, {"startDelaySec", startDelaySec}, {"category", category},
            {"modified", modified.toString(Qt::ISODate)}};
}

PlaybackPreset PlaybackPreset::fromJson(const QJsonObject& o) {
    PlaybackPreset p;
    p.id = o.value("id").toString();
    p.name = o.value("name").toString().simplified().left(50);
    p.mode = Preferences::modeFromKey(o.value("mode").toString());
    p.speed = std::clamp(o.value("speed").toInt(100), Preferences::kSpeedMin, Preferences::kSpeedMax);
    p.manualHumanizer = o.value("manualHumanizer").toString();
    p.autoHumanizer = o.value("autoHumanizer").toString();
    p.playbackProfile = o.value("playbackProfile").toString();
    p.transpose = std::clamp(o.value("transpose").toInt(), Preferences::kTransposeMin, Preferences::kTransposeMax);
    p.octave = std::clamp(o.value("octave").toInt(), Preferences::kOctaveMin, Preferences::kOctaveMax);
    p.loopSheet = o.value("loopSheet").toBool();
    p.startDelaySec = std::clamp(o.value("startDelaySec").toInt(), 0, Preferences::kStartDelayMax);
    p.category = o.value("category").toString().simplified().left(40);
    p.modified = QDateTime::fromString(o.value("modified").toString(), Qt::ISODate);
    return p;
}

QString PlaybackPreset::summary() const {
    const bool automatic = mode == Preferences::PlaybackMode::Automatic;
    QStringList parts{Preferences::modeName(mode), QStringLiteral("%1%").arg(speed)};
    const QString humanizer = automatic ? autoName(autoHumanizer) : mode == Preferences::PlaybackMode::Natural ? QString() : manualName(manualHumanizer);
    if (!humanizer.isEmpty()) parts << humanizer;
    for (const auto& p : Preferences::instance().profiles())
        if (p.id == playbackProfile) parts << p.name;
    if (transpose) parts << QStringLiteral("transpose %1%2").arg(transpose > 0 ? "+" : "").arg(transpose);
    if (octave) parts << QStringLiteral("octave %1%2").arg(octave > 0 ? "+" : "").arg(octave);
    if (loopSheet) parts << QStringLiteral("loops");
    if (startDelaySec) parts << QStringLiteral("starts after %1 s").arg(startDelaySec);
    return parts.join(QStringLiteral(" · "));
}

// ------------------------------------------------------------ PresetStore
PresetStore& PresetStore::instance() {
    static PresetStore s;
    return s;
}

PresetStore::PresetStore() { reload(); }

void PresetStore::reload() {
    m_items.clear();
    QFile f(filePath());
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        for (const QJsonValue& v : root.value("presets").toArray()) {
            const PlaybackPreset p = PlaybackPreset::fromJson(v.toObject());
            if (!p.id.isEmpty() && !p.name.isEmpty() && !find(p.id)) m_items << p;
        }
    }
    emit changed();
}

bool PresetStore::write() const {
    QJsonArray arr;
    for (const auto& p : m_items) arr.append(p.toJson());
    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(QJsonObject{{"format", "shhh-presets"}, {"version", kVersion}, {"presets", arr}}).toJson(QJsonDocument::Compact));
    return f.commit();
}

const PlaybackPreset* PresetStore::find(const QString& id) const {
    for (const auto& p : m_items) if (p.id == id) return &p;
    return nullptr;
}

PlaybackPreset PresetStore::capture(const QString& name) {
    const Preferences& pr = Preferences::instance();
    PlaybackPreset p;
    p.name = name;
    p.mode = pr.playbackMode();
    p.speed = pr.speedPercent();
    p.manualHumanizer = HumanizerStore::instance().activeManualId();
    p.autoHumanizer = HumanizerStore::instance().activeAutoId();
    p.playbackProfile = pr.activeProfileId();
    p.transpose = pr.transpose();
    p.octave = pr.octave();
    p.loopSheet = pr.loop();
    p.startDelaySec = pr.startDelaySec();
    return p;
}

QString PresetStore::uniqueName(const QString& base) const {
    const QString stem = base.simplified().isEmpty() ? QStringLiteral("Preset") : base.simplified().left(44);
    auto taken = [this](const QString& n) {
        return std::any_of(m_items.begin(), m_items.end(), [&](const PlaybackPreset& p) { return p.name.compare(n, Qt::CaseInsensitive) == 0; });
    };
    if (!taken(stem)) return stem;
    for (int i = 2;; ++i)
        if (const QString n = QStringLiteral("%1 %2").arg(stem).arg(i); !taken(n)) return n;
}

QString PresetStore::add(const PlaybackPreset& from) {
    PlaybackPreset p = from;
    p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    p.name = uniqueName(p.name);
    p.modified = QDateTime::currentDateTime();
    m_items << p;
    write();
    emit changed();
    return p.id;
}

bool PresetStore::update(const PlaybackPreset& p) {
    for (auto& it : m_items) {
        if (it.id != p.id) continue;
        const QString name = it.name, category = it.category;
        it = p;
        it.name = name;   // renaming goes through rename()
        it.category = category;
        it.modified = QDateTime::currentDateTime();
        write();
        emit changed();
        return true;
    }
    return false;
}

bool PresetStore::rename(const QString& id, const QString& name, QString* error) {
    const QString clean = name.simplified().left(50);
    if (clean.isEmpty()) { if (error) *error = QStringLiteral("Give the preset a name"); return false; }
    for (const auto& p : m_items)
        if (p.id != id && p.name.compare(clean, Qt::CaseInsensitive) == 0) {
            if (error) *error = QStringLiteral("There's already a preset called “%1”").arg(clean);
            return false;
        }
    for (auto& p : m_items) {
        if (p.id != id) continue;
        p.name = clean;
        p.modified = QDateTime::currentDateTime();
        write();
        emit changed();
        return true;
    }
    if (error) *error = QStringLiteral("That preset no longer exists");
    return false;
}

QStringList PresetStore::categories() const {
    QStringList out;
    for (const auto& p : m_items)
        if (!p.category.isEmpty() && !out.contains(p.category, Qt::CaseInsensitive)) out << p.category;
    std::sort(out.begin(), out.end(), [](const QString& a, const QString& b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return out;
}

bool PresetStore::setCategory(const QString& id, const QString& category) {
    QString clean = category.simplified().left(40);
    // The same folder whatever the capitals: an existing name is reused as written.
    for (const QString& c : categories())
        if (c.compare(clean, Qt::CaseInsensitive) == 0) clean = c;
    for (auto& p : m_items) {
        if (p.id != id) continue;
        if (p.category == clean) return true;
        p.category = clean;
        write();
        emit changed();
        return true;
    }
    return false;
}

int PresetStore::renameCategory(const QString& from, const QString& to) {
    const QString clean = to.simplified().left(40);
    int n = 0;
    for (auto& p : m_items)
        if (!from.isEmpty() && p.category.compare(from, Qt::CaseInsensitive) == 0 && p.category != clean) { p.category = clean; ++n; }
    if (n) { write(); emit changed(); }
    return n;
}

bool PresetStore::remove(const QString& id) {
    const auto n = m_items.removeIf([&](const PlaybackPreset& p) { return p.id == id; });
    if (!n) return false;
    write();
    emit changed();
    return true;
}

QStringList PresetStore::apply(const QString& id) {
    const PlaybackPreset* found = find(id);
    if (!found) return {QStringLiteral("the preset no longer exists")};
    const PlaybackPreset p = *found;   // applying emits signals that may reach this store
    QStringList missing;
    HumanizerStore& h = HumanizerStore::instance();
    if (!manualName(p.manualHumanizer).isEmpty()) h.setActiveManual(p.manualHumanizer);
    else missing << QStringLiteral("its Manual Configuration profile");
    if (!autoName(p.autoHumanizer).isEmpty()) h.setActiveAuto(p.autoHumanizer);
    else missing << QStringLiteral("its Automatic Configuration profile");
    Preferences& pr = Preferences::instance();
    if (profileExists(p.playbackProfile)) pr.setActiveProfile(p.playbackProfile);
    else missing << QStringLiteral("its playback profile");
    pr.setSpeedPercent(p.speed);
    pr.setTranspose(p.transpose);
    pr.setOctave(p.octave);
    pr.setLoop(p.loopSheet);
    pr.setStartDelaySec(p.startDelaySec);
    pr.setPlaybackMode(p.mode);
    return missing;
}

bool PresetStore::matches(const PlaybackPreset& p) {
    const PlaybackPreset now = capture();
    return p.mode == now.mode && p.speed == now.speed && p.transpose == now.transpose && p.octave == now.octave
        && p.loopSheet == now.loopSheet && p.startDelaySec == now.startDelaySec
        && (p.playbackProfile == now.playbackProfile || !profileExists(p.playbackProfile))
        && (p.manualHumanizer == now.manualHumanizer || manualName(p.manualHumanizer).isEmpty())
        && (p.autoHumanizer == now.autoHumanizer || autoName(p.autoHumanizer).isEmpty());
}

QString PresetStore::matching() const {
    for (const auto& p : m_items) if (matches(p)) return p.id;
    return {};
}
