#include "Humanizer.h"
#include "Notation.h"
#include "Paths.h"
#include "Preferences.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>

QStringList HumanizerRule::whenNames() {
    return {"a chord", "a run", "a single note", "after a bar line", "after a dash", "at the start of a line",
            "the same as the note before", "every Nth note", "at or above a pitch", "at or below a pitch",
            "the first note", "the original gap is at least"};
}
QStringList HumanizerRule::doNames() { return {"add", "scale to", "set to"}; }
QStringList HumanizerRule::targetNames() { return {"delay before the note", "press delay", "chord spread", "run spacing"}; }

bool HumanizerRule::needsParam(When w) {
    return w == When::EveryNth || w == When::Above || w == When::Below || w == When::LongGap;
}

QString HumanizerRule::describe() const {
    QString cond = whenNames().value(int(when));
    if (when == When::EveryNth) cond = QStringLiteral("every %1th note").arg(std::max(1, param));
    else if (when == When::Above) cond = QStringLiteral("at or above %1").arg(Notation::noteName(param));
    else if (when == When::Below) cond = QStringLiteral("at or below %1").arg(Notation::noteName(param));
    else if (when == When::LongGap) cond = QStringLiteral("the original gap is at least %1 ms").arg(param);
    const QString what = targetNames().value(int(target));
    const QString how = action == Do::Add ? QStringLiteral("add %1 ms to the %2").arg(value).arg(what)
                      : action == Do::Scale ? QStringLiteral("scale the %1 to %2%").arg(what).arg(value)
                                            : QStringLiteral("set the %1 to %2 ms").arg(what).arg(value);
    return QStringLiteral("When it's %1, %2").arg(cond, how);
}

QJsonObject HumanizerRule::toJson() const {
    return {{"when", int(when)}, {"param", param}, {"do", int(action)}, {"value", value}, {"target", int(target)}, {"enabled", enabled}};
}

HumanizerRule HumanizerRule::fromJson(const QJsonObject& o) {
    HumanizerRule r;
    r.when = When(std::clamp(o.value("when").toInt(), 0, int(When::LongGap)));
    r.param = std::clamp(o.value("param").toInt(), 0, 100000);
    r.action = Do(std::clamp(o.value("do").toInt(), 0, int(Do::Set)));
    r.value = std::clamp(o.value("value").toInt(), -10000, 10000);
    r.target = Target(std::clamp(o.value("target").toInt(), 0, int(Target::Run)));
    r.enabled = o.value("enabled").toBool(true);
    return r;
}

namespace {
QJsonArray rulesJson(const QVector<HumanizerRule>& rules) {
    QJsonArray a;
    for (const auto& r : rules) a.append(r.toJson());
    return a;
}
QVector<HumanizerRule> rulesFrom(const QJsonValue& v) {
    QVector<HumanizerRule> out;
    for (const QJsonValue& r : v.toArray()) if (out.size() < 64) out << HumanizerRule::fromJson(r.toObject());
    return out;
}
DelayPattern patternFrom(const QJsonObject& o, const char* key, const DelayPattern& fallback) {
    return o.contains(QLatin1String(key)) ? DelayPattern::parseOr(o.value(QLatin1String(key)).toString(), fallback) : fallback;
}
QString filePath() { return QDir(Paths::dataDir()).filePath(QStringLiteral("humanizer.json")); }
}

QString ManualProfile::bracketConfig() const {
    return QStringLiteral("<%1> [%2] {%3}").arg(press.toString(), roll.toString(), run.toString());
}

bool ManualProfile::applyBracketConfig(const QString& text, ManualProfile* p, QString* error, int* errorPos) {
    ManualProfile result = *p;
    int i = 0;
    auto fail = [&](int pos, const QString& msg) {
        if (error) *error = msg;
        if (errorPos) *errorPos = pos;
        return false;
    };
    bool seen[3] = {false, false, false};
    while (i < text.size()) {
        if (text[i].isSpace()) { ++i; continue; }
        const QChar open = text[i];
        const int kind = open == u'<' ? 0 : open == u'[' ? 1 : open == u'{' ? 2 : -1;
        if (kind < 0) return fail(i, QStringLiteral("Expected <press>, [chord] or {run}, not “%1”").arg(open));
        const QChar close = kind == 0 ? u'>' : kind == 1 ? u']' : u'}';
        const int end = int(text.indexOf(close, i + 1));
        if (end < 0) return fail(i, QStringLiteral("“%1” is never closed with “%2”").arg(open).arg(close));
        if (seen[kind]) return fail(i, QStringLiteral("“%1…%2” appears twice").arg(open).arg(close));
        seen[kind] = true;
        DelayPattern pattern;
        QString err;
        int pos = 0;
        if (!DelayPattern::parse(text.mid(i + 1, end - i - 1), &pattern, &err, &pos))
            return fail(i + 1 + pos, QStringLiteral("%1 %2: %3").arg(kind == 0 ? "Press delay" : kind == 1 ? "Chord spread" : "Run spacing",
                                                                     QStringLiteral("%1…%2").arg(open).arg(close), err));
        (kind == 0 ? result.press : kind == 1 ? result.roll : result.run) = pattern;
        i = end + 1;
    }
    *p = result;
    return true;
}

QJsonObject ManualProfile::toJson() const {
    return {{"id", id}, {"name", name}, {"basedOn", basedOn}, {"press", press.toString()}, {"roll", roll.toString()},
            {"run", run.toString()}, {"repeatIntervalMs", repeatIntervalMs}, {"repeatLimit", repeatLimit},
            {"variationMs", variationMs}, {"maxPressMs", maxPressMs}, {"rules", rulesJson(rules)},
            {"intensity", intensity}, {"consistentPatterns", consistentPatterns},
            {"lengthMode", lengthMode}, {"lengthMs", lengthMs}, {"lengthVariationMs", lengthVariationMs},
            {"chordVariationMs", chordVariationMs}, {"v", 3}};
}

ManualProfile ManualProfile::fromJson(const QJsonObject& o) {
    ManualProfile p;
    p.id = o.value("id").toString();
    p.name = o.value("name").toString().simplified().left(40);
    p.basedOn = o.value("basedOn").toString();
    p.press = patternFrom(o, "press", {});
    p.roll = patternFrom(o, "roll", {});
    p.run = patternFrom(o, "run", DelayPattern(100));
    p.repeatIntervalMs = std::clamp(o.value("repeatIntervalMs").toInt(120), 20, 2000);
    p.repeatLimit = std::clamp(o.value("repeatLimit").toInt(0), 0, 100);
    p.variationMs = std::clamp(o.value("variationMs").toInt(0), 0, 500);
    p.maxPressMs = std::clamp(o.value("maxPressMs").toInt(1000), 0, DelayPattern::kMaxMs);
    p.intensity = std::clamp(o.value("intensity").toInt(100), 0, 200);
    p.consistentPatterns = o.value("consistentPatterns").toBool(false);
    p.rules = rulesFrom(o.value("rules"));
    p.lengthMode = o.value("lengthMode").toInt(0);
    if (p.lengthMode != 0 && p.lengthMode != 1 && p.lengthMode != 3) p.lengthMode = 0;
    p.lengthMs = std::clamp(o.value("lengthMs").toInt(120), 10, 10000);
    p.lengthVariationMs = std::clamp(o.value("lengthVariationMs").toInt(0), 0, 1000);
    p.chordVariationMs = std::clamp(o.value("chordVariationMs").toInt(0), 0, 200);
    return p;
}

int ManualProfile::advancedCount() const {
    int n = 0;
    n += press.length() > 1 || press.randomized();
    n += roll.length() > 1 || roll.randomized();
    n += run.length() > 1 || run.randomized();
    n += repeatLimit != 0;
    n += maxPressMs != 1000;
    n += consistentPatterns;
    n += lengthMode != 0 || lengthVariationMs != 0;
    for (const auto& r : rules) n += r.enabled;
    return n;
}

QVector<NoteLength> noteLengthModes(bool automatic) {
    if (automatic) return {NoteLength::AsWritten, NoteLength::Profile, NoteLength::Fixed, NoteLength::UntilNext};
    return {NoteLength::Profile, NoteLength::AsWritten, NoteLength::Fixed};
}

QString noteLengthName(NoteLength mode) {
    switch (mode) {
    case NoteLength::Profile: return QStringLiteral("Key hold");
    case NoteLength::Fixed: return QStringLiteral("Fixed");
    case NoteLength::UntilNext: return QStringLiteral("Until the next note");
    case NoteLength::AsWritten: return QStringLiteral("As written");
    }
    return {};
}

QString noteLengthDescription(NoteLength mode) {
    switch (mode) {
    case NoteLength::Profile: return QStringLiteral("The playback profile's key hold (Settings › Playback): a short press.");
    case NoteLength::Fixed: return QStringLiteral("Every note is held for the length set here.");
    case NoteLength::UntilNext: return QStringLiteral("Each note is held until just before the next one starts: smooth, connected playing.");
    case NoteLength::AsWritten:
        return QStringLiteral("The length the sheet gives each note: an imported MIDI file's note lengths, else until the next note starts.");
    }
    return {};
}

QJsonObject AutoProfile::toJson() const {
    return {{"id", id}, {"name", name}, {"basedOn", basedOn}, {"baseDelayMs", baseDelayMs}, {"tempoPercent", tempoPercent},
            {"dashPauseMs", dashPauseMs}, {"barPauseMs", barPauseMs}, {"linePauseMs", linePauseMs},
            {"sequence", sequence.toString()}, {"run", run.toString()}, {"roll", roll.toString()},
            {"chordExtraMs", chordExtraMs}, {"runExtraMs", runExtraMs}, {"variationMs", variationMs},
            {"variationPercent", variationPercent}, {"minDelayMs", minDelayMs}, {"maxDelayMs", maxDelayMs},
            {"useSourceTiming", useSourceTiming}, {"countdownSec", countdownSec}, {"rules", rulesJson(rules)},
            {"intensity", intensity}, {"consistentPatterns", consistentPatterns},
            {"lengthMode", lengthMode}, {"lengthMs", lengthMs}, {"lengthVariationMs", lengthVariationMs},
            {"releaseGapMs", releaseGapMs}, {"chordVariationMs", chordVariationMs}, {"v", 3}, {"curve", [this] {
                QJsonArray a;
                for (const QPoint& p : curve) a.append(QJsonArray{p.x(), p.y()});
                return a;
            }()}};
}

AutoProfile AutoProfile::fromJson(const QJsonObject& o) {
    AutoProfile p;
    p.id = o.value("id").toString();
    p.name = o.value("name").toString().simplified().left(40);
    p.basedOn = o.value("basedOn").toString();
    p.baseDelayMs = std::clamp(o.value("baseDelayMs").toInt(300), 10, DelayPattern::kMaxMs);
    p.tempoPercent = std::clamp(o.value("tempoPercent").toInt(100), 25, 400);
    p.dashPauseMs = std::clamp(o.value("dashPauseMs").toInt(150), 0, DelayPattern::kMaxMs);
    p.barPauseMs = std::clamp(o.value("barPauseMs").toInt(0), 0, DelayPattern::kMaxMs);
    p.linePauseMs = std::clamp(o.value("linePauseMs").toInt(0), 0, DelayPattern::kMaxMs);
    if (o.value("v").toInt(1) < 2 && (!o.contains("linePauseMs") || p.linePauseMs == 200)) p.linePauseMs = 0;
    p.lengthMode = std::clamp(o.value("lengthMode").toInt(3), 0, 3);
    p.countdownSec = std::clamp(o.value("countdownSec").toInt(0), 0, 10);
    if (o.value("v").toInt(1) < 3) {
        if (!o.contains("lengthMode") || p.lengthMode == 0) p.lengthMode = 3;
        if (!o.contains("countdownSec") || p.countdownSec == 3) p.countdownSec = 0;
    }
    p.lengthMs = std::clamp(o.value("lengthMs").toInt(120), 10, 10000);
    p.lengthVariationMs = std::clamp(o.value("lengthVariationMs").toInt(0), 0, 1000);
    p.releaseGapMs = std::clamp(o.value("releaseGapMs").toInt(20), 0, 1000);
    p.chordVariationMs = std::clamp(o.value("chordVariationMs").toInt(0), 0, 200);
    p.sequence = patternFrom(o, "sequence", {});
    p.run = patternFrom(o, "run", DelayPattern(100));
    p.roll = patternFrom(o, "roll", {});
    p.chordExtraMs = std::clamp(o.value("chordExtraMs").toInt(0), -2000, 2000);
    p.runExtraMs = std::clamp(o.value("runExtraMs").toInt(0), -2000, 2000);
    p.variationMs = std::clamp(o.value("variationMs").toInt(0), 0, 1000);
    p.variationPercent = std::clamp(o.value("variationPercent").toInt(0), 0, 50);
    p.minDelayMs = std::clamp(o.value("minDelayMs").toInt(20), 0, DelayPattern::kMaxMs);
    p.maxDelayMs = std::clamp(o.value("maxDelayMs").toInt(5000), p.minDelayMs, 60000);
    p.useSourceTiming = o.value("useSourceTiming").toBool(true);

    p.intensity = std::clamp(o.value("intensity").toInt(100), 0, 200);
    p.consistentPatterns = o.value("consistentPatterns").toBool(false);
    QVector<QPoint> pts;
    for (const QJsonValue& v : o.value("curve").toArray()) {
        const QJsonArray a = v.toArray();
        if (a.size() == 2) pts << QPoint(a[0].toInt(), a[1].toInt(100));
    }
    p.curve = cleanCurve(pts);
    p.rules = rulesFrom(o.value("rules"));
    return p;
}

int AutoProfile::advancedCount() const {
    int n = 0;
    n += !sequence.isEmpty();
    n += run.length() > 1 || run.randomized() || run.maxValue() != 100;
    n += !roll.isEmpty();
    n += chordExtraMs != 0;
    n += runExtraMs != 0;
    n += variationPercent != 0;
    n += minDelayMs != 20 || maxDelayMs != 5000;
    n += barPauseMs != 0;
    n += !useSourceTiming;
    n += consistentPatterns;
    n += !curve.isEmpty();
    n += lengthMode != 3 || lengthVariationMs != 0;
    for (const auto& r : rules) n += r.enabled;
    return n;
}

QVector<QPoint> AutoProfile::cleanCurve(QVector<QPoint> points) {
    for (QPoint& p : points) p = QPoint(std::clamp(p.x(), 0, 100), std::clamp(p.y(), 25, 400));
    std::sort(points.begin(), points.end(), [](const QPoint& a, const QPoint& b) { return a.x() < b.x(); });
    QVector<QPoint> out;
    for (const QPoint& p : points) {
        if (!out.isEmpty() && out.last().x() == p.x()) out.last() = p;
        else out << p;
    }
    if (out.size() > 16) out.resize(16);
    if (std::all_of(out.begin(), out.end(), [](const QPoint& p) { return p.y() == 100; })) out.clear();
    return out;
}

double AutoProfile::curveAt(double t) const {
    if (curve.isEmpty()) return 100.0;
    const double x = std::clamp(t, 0.0, 1.0) * 100.0;
    if (x <= curve.first().x()) return curve.first().y();
    if (x >= curve.last().x()) return curve.last().y();
    for (int i = 1; i < curve.size(); ++i) {
        if (x > curve[i].x()) continue;
        const QPoint a = curve[i - 1], b = curve[i];
        const double f = b.x() == a.x() ? 1.0 : (x - a.x()) / double(b.x() - a.x());
        return a.y() + (b.y() - a.y()) * f;
    }
    return curve.last().y();
}

QStringList AutoProfile::curveNames() {
    return {"Flat", "Speed up", "Slow down", "Slow at both ends", "Faster in the middle"};
}

QVector<QPoint> AutoProfile::curvePreset(int index) {
    switch (index) {
    case 1: return {{0, 85}, {100, 125}};
    case 2: return {{0, 100}, {60, 100}, {100, 70}};
    case 3: return {{0, 80}, {20, 100}, {80, 100}, {100, 75}};
    case 4: return {{0, 100}, {50, 125}, {100, 100}};
    default: return {};
    }
}

QVector<ManualProfile> HumanizerStore::builtinManual() {
    QVector<ManualProfile> out;
    ManualProfile d;
    d.id = "manual-default"; d.name = "Default Manual"; d.builtin = true;
    out << d;
    ManualProfile b = d;
    b.id = "manual-brackets"; b.name = "Custom Brackets";
    b.press = DelayPattern::parseOr("0-12", {});
    b.roll = DelayPattern::parseOr("6-10", {});
    b.run = DelayPattern::parseOr("90;110", DelayPattern(100));
    out << b;
    ManualProfile p = d;
    p.id = "manual-precision"; p.name = "Precision Manual";
    p.repeatIntervalMs = 80;
    out << p;
    ManualProfile s = d;
    s.id = "manual-sequence"; s.name = "Advanced Sequence";
    s.press = DelayPattern::parseOr("0-20", {});
    s.roll = DelayPattern::parseOr("4;8", {});
    s.run = DelayPattern::parseOr("120;90;90;110", DelayPattern(100));
    s.rules = {HumanizerRule{HumanizerRule::When::Chord, 0, HumanizerRule::Do::Add, 4, HumanizerRule::Target::Roll, true},
               HumanizerRule{HumanizerRule::When::Repeated, 0, HumanizerRule::Do::Add, 10, HumanizerRule::Target::Press, true}};
    out << s;
    return out;
}

QVector<AutoProfile> HumanizerStore::builtinAuto() {
    QVector<AutoProfile> out;
    AutoProfile d;
    d.id = "auto-default"; d.name = "Default Automatic"; d.builtin = true;
    out << d;
    AutoProfile p = d;
    p.id = "auto-precision"; p.name = "Precision Timing";
    p.minDelayMs = 10;
    out << p;
    AutoProfile c = d;
    c.id = "auto-custom"; c.name = "Custom Delays";
    c.sequence = DelayPattern::parseOr("300;250;350", {});
    c.chordExtraMs = 50;
    out << c;
    AutoProfile r = d;
    r.id = "auto-random"; r.name = "Randomized Timing";
    r.variationMs = 40;
    r.roll = DelayPattern::parseOr("5-15", {});
    r.run = DelayPattern::parseOr("90-120", DelayPattern(100));
    out << r;
    AutoProfile e = d;
    e.id = "auto-experimental"; e.name = "Experimental";
    e.tempoPercent = 130;
    e.variationPercent = 12;
    e.rules = {HumanizerRule{HumanizerRule::When::AfterBar, 0, HumanizerRule::Do::Add, 120, HumanizerRule::Target::Gap, true},
               HumanizerRule{HumanizerRule::When::LongGap, 800, HumanizerRule::Do::Scale, 85, HumanizerRule::Target::Gap, true},
               HumanizerRule{HumanizerRule::When::Chord, 0, HumanizerRule::Do::Set, 12, HumanizerRule::Target::Roll, true}};
    out << e;
    return out;
}

HumanizerStore& HumanizerStore::instance() {
    static HumanizerStore s;
    return s;
}

HumanizerStore::HumanizerStore() { reload(); }

namespace {
template <typename P>
const P* findIn(const QVector<P>& all, const QString& id) {
    for (const P& p : all) if (p.id == id) return &p;
    return nullptr;
}

const QVector<ManualProfile>& shippedManual() {
    static const QVector<ManualProfile> all = HumanizerStore::builtinManual();
    return all;
}

const QVector<AutoProfile>& shippedAuto() {
    static const QVector<AutoProfile> all = HumanizerStore::builtinAuto();
    return all;
}

template <typename P>
bool putChange(QVector<P>& changed, const QVector<P>& shipped, P p) {
    const P* original = findIn(shipped, p.id);
    if (!original) return false;
    p.builtin = true;
    p.name = original->name;
    p.basedOn = original->basedOn;
    changed.removeIf([&p](const P& c) { return c.id == p.id; });
    if (p.toJson() != original->toJson()) changed << p;
    return true;
}
}

void HumanizerStore::reload() {
    m_manual.clear();
    m_auto.clear();
    m_manualChanged.clear();
    m_autoChanged.clear();
    QFile f(filePath());
    if (!f.exists()) {
        const PlaybackProfile old = Preferences::instance().activeProfile();
        if (old.runSpacingMs != 100) {
            ManualProfile p = builtinManual().first();
            p.id = newId("manual-custom-");
            p.builtin = false;
            p.basedOn = "manual-default";
            p.name = QStringLiteral("From %1").arg(old.name);
            p.run = DelayPattern(old.runSpacingMs);
            m_manual << p;
            m_activeManual = p.id;
            save();
        }
    }
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
        const QJsonObject manual = root.value("manual").toObject(), automatic = root.value("automatic").toObject();
        for (const QJsonValue& v : manual.value("profiles").toArray()) {
            ManualProfile p = ManualProfile::fromJson(v.toObject());
            if (p.id.startsWith("manual-custom-") && !p.name.isEmpty()) m_manual << p;
        }
        for (const QJsonValue& v : automatic.value("profiles").toArray()) {
            AutoProfile p = AutoProfile::fromJson(v.toObject());
            if (p.id.startsWith("auto-custom-") && !p.name.isEmpty()) m_auto << p;
        }
        for (const QJsonValue& v : manual.value("changed").toArray()) putChange(m_manualChanged, shippedManual(), ManualProfile::fromJson(v.toObject()));
        for (const QJsonValue& v : automatic.value("changed").toArray()) putChange(m_autoChanged, shippedAuto(), AutoProfile::fromJson(v.toObject()));
        m_activeManual = manual.value("active").toString(m_activeManual);
        m_activeAuto = automatic.value("active").toString(m_activeAuto);
    }
    if (!findManual(m_activeManual)) m_activeManual = "manual-default";
    if (!findAuto(m_activeAuto)) m_activeAuto = "auto-default";
    emit changed();
}

bool HumanizerStore::save() const {
    QJsonArray manual, automatic, manualChanged, autoChanged;
    for (const auto& p : m_manual) manual.append(p.toJson());
    for (const auto& p : m_auto) automatic.append(p.toJson());
    for (const auto& p : m_manualChanged) manualChanged.append(p.toJson());
    for (const auto& p : m_autoChanged) autoChanged.append(p.toJson());
    const QJsonObject root{{"format", "shhh-humanizer-store"}, {"version", kVersion},
                           {"manual", QJsonObject{{"active", m_activeManual}, {"profiles", manual}, {"changed", manualChanged}}},
                           {"automatic", QJsonObject{{"active", m_activeAuto}, {"profiles", automatic}, {"changed", autoChanged}}}};
    QSaveFile f(filePath());
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return f.commit();
}

QString HumanizerStore::newId(const char* prefix) const {
    return QString::fromLatin1(prefix) + QUuid::createUuid().toString(QUuid::Id128).left(8);
}

QVector<ManualProfile> HumanizerStore::manualProfiles() const { return builtinManual() + m_manual; }
QVector<AutoProfile> HumanizerStore::autoProfiles() const { return builtinAuto() + m_auto; }

const ManualProfile* HumanizerStore::findManual(const QString& id) const {
    for (const auto* all : {&m_manualChanged, &shippedManual(), &m_manual}) if (const ManualProfile* p = findIn(*all, id)) return p;
    return nullptr;
}

const AutoProfile* HumanizerStore::findAuto(const QString& id) const {
    for (const auto* all : {&m_autoChanged, &shippedAuto(), &m_auto}) if (const AutoProfile* p = findIn(*all, id)) return p;
    return nullptr;
}

ManualProfile HumanizerStore::manual() const { const auto* p = findManual(m_activeManual); return p ? *p : builtinManual().first(); }
AutoProfile HumanizerStore::automatic() const { const auto* p = findAuto(m_activeAuto); return p ? *p : builtinAuto().first(); }

void HumanizerStore::setActiveManual(const QString& id) {
    if (id == m_activeManual || !findManual(id)) return;
    m_activeManual = id;
    save();
    emit changed();
}

void HumanizerStore::setActiveAuto(const QString& id) {
    if (id == m_activeAuto || !findAuto(id)) return;
    m_activeAuto = id;
    save();
    emit changed();
}

template <typename P>
static QString uniqueIn(const QVector<P>& all, const QString& base) {
    auto taken = [&](const QString& n) {
        return std::any_of(all.begin(), all.end(), [&](const P& p) { return p.name.compare(n, Qt::CaseInsensitive) == 0; });
    };
    const QString stem = base.simplified().isEmpty() ? QStringLiteral("My profile") : base.simplified().left(34);
    QString name = stem;
    for (int n = 2; taken(name); ++n) name = QStringLiteral("%1 %2").arg(stem).arg(n);
    return name;
}

QString HumanizerStore::uniqueManualName(const QString& base) const { return uniqueIn(manualProfiles(), base); }
QString HumanizerStore::uniqueAutoName(const QString& base) const { return uniqueIn(autoProfiles(), base); }

QString HumanizerStore::saveManual(ManualProfile p) {
    p.name = p.name.simplified().left(40);
    for (auto& c : m_manual) {
        if (c.id != p.id) continue;
        p.builtin = false;
        c = p;
        save();
        emit changed();
        return p.id;
    }
    const ManualProfile* base = findManual(p.id);
    p.basedOn = base && base->builtin ? base->id : p.basedOn;
    p.id = newId("manual-custom-");
    p.builtin = false;
    p.name = uniqueManualName(base ? base->name + QStringLiteral(" (custom)") : p.name);
    m_manual << p;
    m_activeManual = p.id;
    save();
    emit changed();
    return p.id;
}

QString HumanizerStore::saveAuto(AutoProfile p) {
    p.name = p.name.simplified().left(40);
    for (auto& c : m_auto) {
        if (c.id != p.id) continue;
        p.builtin = false;
        c = p;
        save();
        emit changed();
        return p.id;
    }
    const AutoProfile* base = findAuto(p.id);
    p.basedOn = base && base->builtin ? base->id : p.basedOn;
    p.id = newId("auto-custom-");
    p.builtin = false;
    p.name = uniqueAutoName(base ? base->name + QStringLiteral(" (custom)") : p.name);
    m_auto << p;
    m_activeAuto = p.id;
    save();
    emit changed();
    return p.id;
}

void HumanizerStore::changeManual(ManualProfile p) {
    if (!putChange(m_manualChanged, shippedManual(), p)) { saveManual(std::move(p)); return; }
    save();
    emit changed();
}

void HumanizerStore::changeAuto(AutoProfile p) {
    if (!putChange(m_autoChanged, shippedAuto(), p)) { saveAuto(std::move(p)); return; }
    save();
    emit changed();
}

bool HumanizerStore::changedManual(const QString& id) const { return findIn(m_manualChanged, id); }
bool HumanizerStore::changedAuto(const QString& id) const { return findIn(m_autoChanged, id); }

QString HumanizerStore::saveManualAs(const QString& name) {
    ManualProfile p = manual();
    const QString from = p.id;
    if (p.builtin) p.basedOn = from;
    p.builtin = false;
    p.id = newId("manual-custom-");
    p.name = uniqueManualName(name);
    m_manualChanged.removeIf([&from](const ManualProfile& c) { return c.id == from; });
    m_manual << p;
    m_activeManual = p.id;
    save();
    emit changed();
    return p.id;
}

QString HumanizerStore::saveAutoAs(const QString& name) {
    AutoProfile p = automatic();
    const QString from = p.id;
    if (p.builtin) p.basedOn = from;
    p.builtin = false;
    p.id = newId("auto-custom-");
    p.name = uniqueAutoName(name);
    m_autoChanged.removeIf([&from](const AutoProfile& c) { return c.id == from; });
    m_auto << p;
    m_activeAuto = p.id;
    save();
    emit changed();
    return p.id;
}

QString HumanizerStore::duplicateManual(const QString& id, const QString& name) {
    const ManualProfile* src = findManual(id);
    if (!src) return {};
    ManualProfile p = *src;
    p.basedOn = src->builtin ? src->id : src->basedOn;
    p.id = newId("manual-custom-");
    p.builtin = false;
    p.name = uniqueManualName(name.isEmpty() ? src->name + QStringLiteral(" copy") : name);
    m_manual << p;
    save();
    emit changed();
    return p.id;
}

QString HumanizerStore::duplicateAuto(const QString& id, const QString& name) {
    const AutoProfile* src = findAuto(id);
    if (!src) return {};
    AutoProfile p = *src;
    p.basedOn = src->builtin ? src->id : src->basedOn;
    p.id = newId("auto-custom-");
    p.builtin = false;
    p.name = uniqueAutoName(name.isEmpty() ? src->name + QStringLiteral(" copy") : name);
    m_auto << p;
    save();
    emit changed();
    return p.id;
}

template <typename P>
static bool renameIn(QVector<P>& custom, const QVector<P>& all, const QString& id, const QString& name, QString* error) {
    const QString clean = name.simplified().left(40);
    if (clean.isEmpty()) { if (error) *error = QStringLiteral("Give the profile a name"); return false; }
    for (const P& p : all)
        if (p.id != id && p.name.compare(clean, Qt::CaseInsensitive) == 0) {
            if (error) *error = QStringLiteral("There's already a profile called “%1”").arg(clean);
            return false;
        }
    for (P& p : custom) if (p.id == id) { p.name = clean; return true; }
    if (error) *error = QStringLiteral("Built-in profiles keep their names. Duplicate one to rename it");
    return false;
}

bool HumanizerStore::renameManual(const QString& id, const QString& name, QString* error) {
    if (!renameIn(m_manual, manualProfiles(), id, name, error)) return false;
    save();
    emit changed();
    return true;
}

bool HumanizerStore::renameAuto(const QString& id, const QString& name, QString* error) {
    if (!renameIn(m_auto, autoProfiles(), id, name, error)) return false;
    save();
    emit changed();
    return true;
}

bool HumanizerStore::removeManual(const QString& id) {
    const auto before = m_manual.size();
    m_manual.erase(std::remove_if(m_manual.begin(), m_manual.end(), [&](const auto& p) { return p.id == id; }), m_manual.end());
    if (m_manual.size() == before) return false;
    if (m_activeManual == id) m_activeManual = "manual-default";
    save();
    emit changed();
    return true;
}

bool HumanizerStore::removeAuto(const QString& id) {
    const auto before = m_auto.size();
    m_auto.erase(std::remove_if(m_auto.begin(), m_auto.end(), [&](const auto& p) { return p.id == id; }), m_auto.end());
    if (m_auto.size() == before) return false;
    if (m_activeAuto == id) m_activeAuto = "auto-default";
    save();
    emit changed();
    return true;
}

bool HumanizerStore::resetManual(const QString& id) {
    if (m_manualChanged.removeIf([&id](const ManualProfile& c) { return c.id == id; })) {
        save();
        emit changed();
        return true;
    }
    for (auto& p : m_manual) {
        if (p.id != id) continue;
        const ManualProfile* base = findIn(shippedManual(), p.basedOn);
        ManualProfile fresh = base ? *base : builtinManual().first();
        fresh.id = p.id;
        fresh.name = p.name;
        fresh.basedOn = p.basedOn;
        fresh.builtin = false;
        p = fresh;
        save();
        emit changed();
        return true;
    }
    return false;
}

bool HumanizerStore::resetAuto(const QString& id) {
    if (m_autoChanged.removeIf([&id](const AutoProfile& c) { return c.id == id; })) {
        save();
        emit changed();
        return true;
    }
    for (auto& p : m_auto) {
        if (p.id != id) continue;
        const AutoProfile* base = findIn(shippedAuto(), p.basedOn);
        AutoProfile fresh = base ? *base : builtinAuto().first();
        fresh.id = p.id;
        fresh.name = p.name;
        fresh.basedOn = p.basedOn;
        fresh.builtin = false;
        p = fresh;
        save();
        emit changed();
        return true;
    }
    return false;
}

void HumanizerStore::restoreDefaults() {
    m_activeManual = "manual-default";
    m_activeAuto = "auto-default";
    m_manualChanged.removeIf([this](const ManualProfile& c) { return c.id == m_activeManual; });
    m_autoChanged.removeIf([this](const AutoProfile& c) { return c.id == m_activeAuto; });
    save();
    emit changed();
}

static bool writeProfileFile(const QString& path, const char* mode, const QJsonObject& profile, QString* error) {
    QSaveFile f(path);
    const QJsonObject o{{"format", "shhh-humanizer"}, {"version", HumanizerStore::kVersion}, {"mode", mode}, {"profile", profile}};
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(o).toJson(QJsonDocument::Indented)) < 0 || !f.commit()) {
        if (error) *error = QStringLiteral("Couldn't write the file");
        return false;
    }
    return true;
}

static bool readProfileFile(const QString& path, const char* mode, QJsonObject* profile, QString* error) {
    QFile f(path);
    if (f.size() > 1024 * 1024 || !f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("The file couldn't be read"); return false; }
    QJsonParseError pe{};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll(), &pe).object();
    if (pe.error != QJsonParseError::NoError || o.value("format").toString() != "shhh-humanizer") {
        if (error) *error = QStringLiteral("This isn't a shhh configuration profile");
        return false;
    }
    if (o.value("version").toInt() > HumanizerStore::kVersion) { if (error) *error = QStringLiteral("Made by a newer shhh"); return false; }
    if (o.value("mode").toString() != QLatin1String(mode)) {
        if (error) *error = QStringLiteral("This is a %1 configuration profile. Import it on the %1 side")
                                .arg(o.value("mode").toString() == "manual" ? "Manual" : "Automatic");
        return false;
    }
    *profile = o.value("profile").toObject();
    return true;
}

bool HumanizerStore::exportManual(const QString& id, const QString& path, QString* error) const {
    const ManualProfile* p = findManual(id);
    if (!p) { if (error) *error = QStringLiteral("Profile not found"); return false; }
    return writeProfileFile(path, "manual", p->toJson(), error);
}

bool HumanizerStore::exportAuto(const QString& id, const QString& path, QString* error) const {
    const AutoProfile* p = findAuto(id);
    if (!p) { if (error) *error = QStringLiteral("Profile not found"); return false; }
    return writeProfileFile(path, "automatic", p->toJson(), error);
}

QString HumanizerStore::importManual(const QString& path, QString* error) {
    QJsonObject o;
    if (!readProfileFile(path, "manual", &o, error)) return {};
    ManualProfile p = ManualProfile::fromJson(o);
    p.id = newId("manual-custom-");
    p.builtin = false;
    p.name = uniqueManualName(p.name.isEmpty() ? QStringLiteral("Imported") : p.name);
    m_manual << p;
    save();
    emit changed();
    return p.id;
}

QString HumanizerStore::importAuto(const QString& path, QString* error) {
    QJsonObject o;
    if (!readProfileFile(path, "automatic", &o, error)) return {};
    AutoProfile p = AutoProfile::fromJson(o);
    p.id = newId("auto-custom-");
    p.builtin = false;
    p.name = uniqueAutoName(p.name.isEmpty() ? QStringLiteral("Imported") : p.name);
    m_auto << p;
    save();
    emit changed();
    return p.id;
}
