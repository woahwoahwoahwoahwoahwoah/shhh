#include "Settings.h"
#include "core/Paths.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace Humanize {

namespace {
struct Reader {
    const QJsonObject o;
    bool flag(const char* key, bool otherwise) const { return o.value(QLatin1String(key)).toBool(otherwise); }
    int number(const char* key, int otherwise, int least, int most) const { return std::clamp(o.value(QLatin1String(key)).toInt(otherwise), least, most); }
    Reader in(const char* key) const { return {o.value(QLatin1String(key)).toObject()}; }
};
const QString kSettings = QStringLiteral("humanization/settings"), kLevel = QStringLiteral("humanization/level"), kEvery = QStringLiteral("humanization/everySheet");
const QString kConfigs = QStringLiteral("humanization/configs"), kLoaded = QStringLiteral("humanization/config"), kFormat = QStringLiteral("shhh-humanization");
constexpr int kFileVersion = 1, kLongestName = 40;
}

QStringList Settings::parts() const {
    QStringList p;
    if (pedal.on) p << QStringLiteral("pedal");
    if (velocity.on) p << QStringLiteral("velocity");
    if (random.on && random.drift.on) p << QStringLiteral("drift");
    if (random.on && random.starts.on) p << QStringLiteral("starts");
    if (random.on && random.durations.on) p << QStringLiteral("durations");
    return p;
}

QStringList Settings::partNames() const { return namesOf(parts()); }

QStringList Settings::namesOf(const QStringList& parts) {
    QStringList names;
    for (const QString& p : parts)
        if (p == QLatin1String("pedal") || p == QLatin1String("velocity") || p == QLatin1String("drift") || p == QLatin1String("starts") || p == QLatin1String("durations")) names << p;
    return names;
}

QString Settings::joined(const QStringList& names) {
    if (names.size() < 2) return names.value(0);
    return names.mid(0, names.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ") + names.last();
}

int Settings::beyond(bool advanced) const {
    const Settings d;
    int n = 0;
    if (advanced) {
        n += pedal.timingMs != d.pedal.timingMs;
        n += pedal.shortestMs != d.pedal.shortestMs;
        n += velocity.contrast != d.velocity.contrast;
        n += velocity.loudness != d.velocity.loudness;
        n += velocity.smoothing != d.velocity.smoothing;
        n += velocity.evenChords != d.velocity.evenChords;
        n += random.drift.stepMs != d.random.drift.stepMs;
        n += random.starts.shiftMs != d.random.starts.shiftMs;
        n += random.durations.shiftMs != d.random.durations.shiftMs;
        n += random.durations.scale != d.random.durations.scale;
        return n;
    }
    n += pedal.steadiness != d.pedal.steadiness;
    n += pedal.decide != d.pedal.decide;
    n += velocity.softest != d.velocity.softest;
    n += velocity.loudest != d.velocity.loudest;
    n += random.power != d.random.power;
    n += random.gapMs != d.random.gapMs;
    n += random.legato != d.random.legato;
    n += random.samePitch != d.random.samePitch;
    n += pianist != d.pianist;
    return n;
}

QJsonObject Settings::toJson() const {
    return {{"pedal", QJsonObject{{"on", pedal.on}, {"amount", pedal.amount}, {"timingMs", pedal.timingMs}, {"shortestMs", pedal.shortestMs},
                                  {"steadiness", pedal.steadiness}, {"decide", pedal.decide == Decide::WhenSure ? "sure" : "piece"}}},
            {"velocity", QJsonObject{{"on", velocity.on}, {"strength", velocity.strength}, {"contrast", velocity.contrast}, {"loudness", velocity.loudness},
                                     {"smoothing", velocity.smoothing}, {"evenChords", velocity.evenChords}, {"softest", velocity.softest}, {"loudest", velocity.loudest}}},
            {"random", QJsonObject{{"on", random.on},
                                   {"drift", QJsonObject{{"on", random.drift.on}, {"amountMs", random.drift.amountMs}, {"stepMs", random.drift.stepMs}, {"seed", random.drift.seed}}},
                                   {"starts", QJsonObject{{"on", random.starts.on}, {"amountMs", random.starts.amountMs}, {"shiftMs", random.starts.shiftMs}, {"seed", random.starts.seed}}},
                                   {"durations", QJsonObject{{"on", random.durations.on}, {"amountMs", random.durations.amountMs}, {"shiftMs", random.durations.shiftMs},
                                                             {"scale", random.durations.scale}, {"seed", random.durations.seed}}},
                                   {"power", random.power}, {"gapMs", random.gapMs}, {"legato", random.legato}, {"samePitch", random.samePitch}}},
            {"pianist", pianist}};
}

Settings Settings::fromJson(const QJsonObject& o) {
    Settings s;
    const Reader all{o}, p = all.in("pedal"), v = all.in("velocity"), r = all.in("random"), d = r.in("drift"), b = r.in("starts"), l = r.in("durations");
    s.pedal.on = p.flag("on", s.pedal.on);
    s.pedal.amount = p.number("amount", s.pedal.amount, PedalSettings::kAmountMin, PedalSettings::kAmountMax);
    s.pedal.timingMs = p.number("timingMs", s.pedal.timingMs, -PedalSettings::kTiming, PedalSettings::kTiming);
    s.pedal.shortestMs = p.number("shortestMs", s.pedal.shortestMs, 0, PedalSettings::kShortest);
    s.pedal.steadiness = p.number("steadiness", s.pedal.steadiness, 0, 100);
    s.pedal.decide = p.o.value("decide").toString() == QLatin1String("sure") ? Decide::WhenSure : Decide::ForPiece;
    s.velocity.on = v.flag("on", s.velocity.on);
    s.velocity.strength = v.number("strength", s.velocity.strength, 0, 100);
    s.velocity.contrast = v.number("contrast", s.velocity.contrast, 0, VelocitySettings::kContrast);
    s.velocity.loudness = v.number("loudness", s.velocity.loudness, -VelocitySettings::kLoudness, VelocitySettings::kLoudness);
    s.velocity.smoothing = v.number("smoothing", s.velocity.smoothing, 0, 100);
    s.velocity.evenChords = v.flag("evenChords", s.velocity.evenChords);
    s.velocity.softest = v.number("softest", s.velocity.softest, 1, 127);
    s.velocity.loudest = v.number("loudest", s.velocity.loudest, 1, 127);
    if (s.velocity.loudest < s.velocity.softest) std::swap(s.velocity.softest, s.velocity.loudest);
    constexpr int most = RandomSettings::kMost, seeds = RandomSettings::kSeeds - 1;
    s.random.on = r.flag("on", s.random.on);
    s.random.drift = {d.flag("on", s.random.drift.on), d.number("amountMs", s.random.drift.amountMs, 0, most),
                      d.number("stepMs", s.random.drift.stepMs, RandomSettings::kStepMin, RandomSettings::kStepMax), d.number("seed", 0, 0, seeds)};
    s.random.starts = {b.flag("on", s.random.starts.on), b.number("amountMs", s.random.starts.amountMs, 0, most), b.number("shiftMs", 0, -most, most), b.number("seed", 0, 0, seeds)};
    s.random.durations = {l.flag("on", s.random.durations.on), l.number("amountMs", s.random.durations.amountMs, 0, most), l.number("shiftMs", 0, -most, most),
                          l.number("scale", 100, 0, 200), l.number("seed", 0, 0, seeds)};
    s.random.power = r.number("power", s.random.power, 0, RandomSettings::kPowerMax);
    s.random.gapMs = r.number("gapMs", s.random.gapMs, -1, most);
    s.random.legato = r.flag("legato", s.random.legato);
    s.random.samePitch = r.flag("samePitch", s.random.samePitch);
    const int pianist = o.value("pianist").toInt(s.pianist);
    s.pianist = pianist >= 5 && pianist <= 7 ? pianist : 6;
    return s;
}

SettingsStore& SettingsStore::instance() {
    static SettingsStore s;
    return s;
}

void SettingsStore::reload() {
    const QSettings& s = Paths::settings();
    m_now = Settings::fromJson(QJsonDocument::fromJson(s.value(kSettings).toString().toUtf8()).object());
    m_level = Level(std::clamp(s.value(kLevel, 0).toInt(), 0, 2));
    m_everySheet = s.value(kEvery, false).toBool();
    emit changed();
}

void SettingsStore::set(const Settings& s) {
    const Settings clean = Settings::fromJson(s.toJson());
    if (clean == m_now) return;
    m_now = clean;
    Paths::settings().setValue(kSettings, QString::fromUtf8(QJsonDocument(m_now.toJson()).toJson(QJsonDocument::Compact)));
    emit changed();
}

void SettingsStore::change(const std::function<void(Settings&)>& how) {
    Settings s = m_now;
    how(s);
    set(s);
}

void SettingsStore::setLevel(Level level) {
    if (level == m_level) return;
    m_level = level;
    Paths::settings().setValue(kLevel, int(level));
    emit changed();
}

void SettingsStore::setEverySheet(bool on) {
    if (on == m_everySheet) return;
    m_everySheet = on;
    Paths::settings().setValue(kEvery, on);
    emit changed();
}

ConfigStore& ConfigStore::instance() {
    static ConfigStore s;
    return s;
}

void ConfigStore::reload() {
    m_all.clear();
    const QSettings& s = Paths::settings();
    for (const QJsonValue& v : QJsonDocument::fromJson(s.value(kConfigs).toString().toUtf8()).array()) {
        const QJsonObject o = v.toObject();
        const Saved c{o.value("id").toString(), o.value("name").toString().simplified().left(kLongestName), Settings::fromJson(o.value("settings").toObject())};
        if (!c.id.isEmpty() && !c.name.isEmpty() && !find(c.id)) m_all << c;
    }
    m_loaded = s.value(kLoaded).toString();
    if (!find(m_loaded)) m_loaded.clear();
    emit listChanged();
}

void ConfigStore::keep() {
    QJsonArray all;
    for (const Saved& c : m_all) all.append(QJsonObject{{"id", c.id}, {"name", c.name}, {"settings", c.settings.toJson()}});
    QSettings& s = Paths::settings();
    s.setValue(kConfigs, QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
    s.setValue(kLoaded, m_loaded);
    emit listChanged();
}

const Saved* ConfigStore::find(const QString& id) const {
    for (const Saved& c : m_all) if (c.id == id) return &c;
    return nullptr;
}

QString ConfigStore::loadedName() const {
    const Saved* c = find(m_loaded);
    return c ? c->name : defaultName();
}

bool ConfigStore::changed() const {
    const Saved* c = find(m_loaded);
    return SettingsStore::instance().now() != (c ? c->settings : Settings());
}

bool ConfigStore::load(const QString& id) {
    const Saved* c = find(id);
    if (!c && !id.isEmpty()) return false;
    const Settings wanted = c ? c->settings : Settings();
    follow(id);
    SettingsStore::instance().set(wanted);
    return true;
}

void ConfigStore::follow(const QString& id) {
    if (id == m_loaded || (!id.isEmpty() && !find(id))) return;
    m_loaded = id;
    keep();
}

QString ConfigStore::add(const QString& name, const Settings& s) {
    const Saved c{QUuid::createUuid().toString(QUuid::Id128).left(12), uniqueName(name), s};
    m_all << c;
    m_loaded = c.id;
    keep();
    return c.id;
}

QString ConfigStore::save(const QString& name) { return add(name, SettingsStore::instance().now()); }

bool ConfigStore::update() {
    for (Saved& c : m_all) {
        if (c.id != m_loaded) continue;
        c.settings = SettingsStore::instance().now();
        keep();
        return true;
    }
    return false;
}

bool ConfigStore::taken(const QString& name, const QString& except) const {
    if (name.compare(defaultName(), Qt::CaseInsensitive) == 0) return true;
    return std::any_of(m_all.cbegin(), m_all.cend(), [&](const Saved& c) { return c.id != except && c.name.compare(name, Qt::CaseInsensitive) == 0; });
}

QString ConfigStore::uniqueName(const QString& base) const {
    const QString clean = base.simplified().left(kLongestName - 4), stem = clean.isEmpty() ? QStringLiteral("My config") : clean;
    QString name = stem;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(stem).arg(n);
    return name;
}

bool ConfigStore::rename(const QString& id, const QString& name, QString* error) {
    const QString clean = name.simplified().left(kLongestName);
    const auto fail = [error](const QString& why) { if (error) *error = why; return false; };
    if (clean.isEmpty()) return fail(QStringLiteral("Give the config a name"));
    if (taken(clean, id)) return fail(QStringLiteral("There's already a config called “%1”").arg(clean));
    for (Saved& c : m_all) {
        if (c.id != id) continue;
        c.name = clean;
        keep();
        return true;
    }
    return fail(QStringLiteral("That config no longer exists"));
}

bool ConfigStore::remove(const QString& id) {
    if (!m_all.removeIf([&id](const Saved& c) { return c.id == id; })) return false;
    if (m_loaded == id) m_loaded.clear();
    keep();
    return true;
}

bool ConfigStore::writeTo(const QString& path, QString* error) const {
    QSaveFile f(path);
    const QJsonObject o{{"format", kFormat}, {"version", kFileVersion}, {"name", loadedName()}, {"settings", SettingsStore::instance().now().toJson()}};
    if (f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(o).toJson(QJsonDocument::Indented)) > 0 && f.commit()) return true;
    if (error) *error = QStringLiteral("Couldn't write the file");
    return false;
}

QString ConfigStore::readFrom(const QString& path, QString* error) {
    const auto fail = [error](const QString& why) { if (error) *error = why; return QString(); };
    QFile f(path);
    if (f.size() > 1024 * 1024 || !f.open(QIODevice::ReadOnly)) return fail(QStringLiteral("The file couldn't be read"));
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    const QString format = o.value("format").toString();
    if (format == QLatin1String("shhh-humanizer")) return fail(QStringLiteral("This is a Note Configuration profile. Import it on the Note Configuration page"));
    if (format != kFormat || !o.value("settings").isObject()) return fail(QStringLiteral("This isn't a shhh humanization config"));
    if (o.value("version").toInt() > kFileVersion) return fail(QStringLiteral("Made by a newer shhh"));
    const Settings s = Settings::fromJson(o.value("settings").toObject());
    const QString name = o.value("name").toString();
    const QString id = add(name.isEmpty() || name.compare(defaultName(), Qt::CaseInsensitive) == 0 ? QStringLiteral("Imported") : name, s);
    SettingsStore::instance().set(s);
    return id;
}

}
