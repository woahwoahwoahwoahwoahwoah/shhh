#include "Transcription.h"
#include "core/Paths.h"

#include <QCborArray>
#include <QCborMap>
#include <QCborValue>
#include <QDataStream>
#include <QDir>
#include <QJsonArray>
#include <QStandardPaths>
#include <cmath>

namespace Audio {

// ---------------------------------------------------------------- waveform
double Waveform::loudest() const {
    int peak = 0;
    for (char c : peaks) peak = std::max(peak, std::abs(int(qint8(c))));
    return peak / 127.0;
}

double Waveform::clippedShare() const {
    if (blocks() == 0) return 0;
    int clipped = 0;
    for (int b = 0; b < blocks(); ++b)
        if (qint8(peaks[2 * b]) <= -126 || qint8(peaks[2 * b + 1]) >= 126) ++clipped;
    return double(clipped) / blocks();
}

// ---------------------------------------------------------------- settings
QString engineTitle(Engine e) {
    switch (e) {
    case Engine::Advanced: return QStringLiteral("Shhh Audio Engine");
    case Engine::Legacy: return QStringLiteral("Legacy Audio Engine");
    case Engine::Off: return QStringLiteral("No sound");
    }
    return {};
}
static QString engineKey(Engine e) { return e == Engine::Legacy ? QStringLiteral("legacy") : e == Engine::Off ? QStringLiteral("off") : QStringLiteral("advanced"); }
static Engine engineOf(const QString& s, Engine fallback) {
    return s == QLatin1String("legacy") ? Engine::Legacy : s == QLatin1String("off") ? Engine::Off : s == QLatin1String("advanced") ? Engine::Advanced : fallback;
}

int Settings::shortestFrames() const { return std::max(1, int(std::lround(std::clamp(shortestMs, 20, 1000) / 1000.0 * kFrameRate))); }

QString Settings::midiFolderOrDefault() const {
    if (!midiFolder.isEmpty()) return midiFolder;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(QStringLiteral("shhh transcriptions"));
}

QJsonObject Settings::toJson() const {
    return QJsonObject{{"engine", engineKey(engine)}, {"detection", detection}, {"sustain", sustain}, {"shortestMs", shortestMs}, {"shortestSureMs", shortestSureMs}, {"attackless", attackless},
                       {"lowest", lowest}, {"highest", highest}, {"review", review}, {"bpm", bpm}, {"beatsPerBar", beatsPerBar}};
}

static void clampSettings(Settings* s) {
    s->detection = std::clamp(s->detection, 0, 100);
    s->sustain = std::clamp(s->sustain, 0, 100);
    s->shortestMs = std::clamp(s->shortestMs, 30, 1000);
    s->shortestSureMs = std::clamp(s->shortestSureMs, 10, 1000);
    s->lowest = std::clamp(s->lowest, kLowestMidi, kHighestMidi);
    s->highest = std::clamp(s->highest, s->lowest, kHighestMidi);
    s->review = std::clamp(s->review, 0, 2);
    if (s->bpm) s->bpm = std::clamp(s->bpm, 30, 300);
    if (s->beatsPerBar) s->beatsPerBar = std::clamp(s->beatsPerBar, 2, 7);
    s->transpose = std::clamp(s->transpose, -24, 24);
}

Settings Settings::fromJson(const QJsonObject& o, const Settings& d) {
    Settings s = d;
    s.engine = engineOf(o.value("engine").toString(), d.engine);
    s.shortestSureMs = o.value("shortestSureMs").toInt(d.shortestSureMs);
    s.detection = o.value("detection").toInt(d.detection);
    s.sustain = o.value("sustain").toInt(d.sustain);
    s.shortestMs = o.value("shortestMs").toInt(d.shortestMs);
    s.attackless = o.value("attackless").toBool(d.attackless);
    s.lowest = o.value("lowest").toInt(d.lowest);
    s.highest = o.value("highest").toInt(d.highest);
    s.review = o.value("review").toInt(d.review);
    s.bpm = o.value("bpm").toInt(d.bpm);
    s.beatsPerBar = o.value("beatsPerBar").toInt(d.beatsPerBar);
    clampSettings(&s);
    return s;
}

Settings Settings::load(const QString& group) {
    QSettings& q = Paths::settings();
    const auto key = [&group](const char* name) { return group + QLatin1Char('/') + QLatin1String(name); };
    Settings s;
    s.group = group;
    s.engine = engineOf(q.value(key("engine")).toString(), Engine::Advanced);
    if (group == QLatin1String("audioReader") && s.engine == Engine::Off) s.engine = Engine::Advanced;   // (only a video can be read without its sound)
    s.shortestSureMs = q.value(key("shortestSureMs"), 20).toInt();
    s.detection = q.value(key("detection"), 50).toInt();
    s.sustain = q.value(key("sustain"), 50).toInt();
    s.shortestMs = q.value(key("shortestMs"), 70).toInt();
    // The first default (120 ms) left out real fast notes: it's 70 ms now, unless you chose another.
    if (q.value(key("version"), 1).toInt() < 2 && s.shortestMs == 120) s.shortestMs = 70;
    s.attackless = q.value(key("attackless"), false).toBool();
    s.lowest = q.value(key("lowest"), kLowestMidi).toInt();
    s.highest = q.value(key("highest"), kHighestMidi).toInt();
    s.review = q.value(key("review"), 1).toInt();
    s.bpm = q.value(key("bpm"), 0).toInt();
    s.beatsPerBar = q.value(key("beatsPerBar"), 0).toInt();
    s.followBeat = q.value(key("followBeat"), true).toBool();
    s.saveMidi = q.value(key("saveMidi"), true).toBool();
    s.midiFolder = q.value(key("midiFolder")).toString();
    s.foldOutOfRange = q.value(key("foldOutOfRange"), true).toBool();
    s.transpose = q.value(key("transpose"), 0).toInt();
    s.brackets = Midi::Brackets::load(group);
    clampSettings(&s);
    return s;
}

void Settings::save() const {
    QSettings& q = Paths::settings();
    const auto key = [this](const char* name) { return group + QLatin1Char('/') + QLatin1String(name); };
    q.setValue(key("engine"), engineKey(engine));
    q.setValue(key("shortestSureMs"), shortestSureMs);
    q.setValue(key("detection"), detection);
    q.setValue(key("sustain"), sustain);
    q.setValue(key("shortestMs"), shortestMs);
    q.setValue(key("attackless"), attackless);
    q.setValue(key("lowest"), lowest);
    q.setValue(key("highest"), highest);
    q.setValue(key("review"), review);
    q.setValue(key("bpm"), bpm);
    q.setValue(key("beatsPerBar"), beatsPerBar);
    q.setValue(key("followBeat"), followBeat);
    q.setValue(key("saveMidi"), saveMidi);
    q.setValue(key("midiFolder"), midiFolder);
    q.setValue(key("foldOutOfRange"), foldOutOfRange);
    q.setValue(key("transpose"), transpose);
    brackets.save(group);
    q.setValue(key("version"), 2);
    q.sync();
}

// ------------------------------------------------------------------- notes
QString noteName(int midi) {
    static const char* names[] = {"C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B"};
    return QString::fromUtf8(names[((midi % 12) + 12) % 12]) + QString::number(midi / 12 - 1);
}

QString Note::name() const { return noteName(midi); }

// ------------------------------------------------------------------- beats
double Beats::beatAt(double t) const {
    const int n = int(times.size());
    if (n < 2) {
        const double spb = 60.0 / (bpm > 0 ? bpm : 120.0);
        return t / spb;
    }
    if (t <= times[0]) return (t - times[0]) / (times[1] - times[0]);
    if (t >= times[n - 1]) return (n - 1) + (t - times[n - 1]) / (times[n - 1] - times[n - 2]);
    const int k = int(std::upper_bound(times.begin(), times.end(), t) - times.begin()) - 1;
    return k + (t - times[k]) / (times[k + 1] - times[k]);
}

double Beats::timeOfBeat(double b) const {
    const int n = int(times.size());
    if (n < 2) return b * 60.0 / (bpm > 0 ? bpm : 120.0);
    if (b <= 0) return times[0] + b * (times[1] - times[0]);
    if (b >= n - 1) return times[n - 1] + (b - (n - 1)) * (times[n - 1] - times[n - 2]);
    const int k = int(std::floor(b));
    return times[k] + (b - k) * (times[k + 1] - times[k]);
}

double Beats::snap(double t, int division) const {
    division = std::max(1, division);
    const double b = beatAt(t);
    return timeOfBeat(std::round(b * division) / division);
}

int Beats::barAt(double t) const {
    const int per = std::max(1, beatsPerBar);
    return int(std::floor((beatAt(t) - downbeat) / per)) + 1;
}

double Beats::barStart(int bar) const { return timeOfBeat(downbeat + double(bar - 1) * std::max(1, beatsPerBar)); }

QJsonObject Beats::toJson() const {
    QJsonArray t;
    for (double x : times) t.append(std::round(x * 1e5) / 1e5);
    return QJsonObject{{"times", t}, {"bpm", bpm}, {"confidence", confidence}, {"beatsPerBar", beatsPerBar}, {"downbeat", downbeat}, {"source", source}};
}

Beats Beats::fromJson(const QJsonObject& o) {
    Beats b;
    for (const QJsonValue& v : o.value("times").toArray()) b.times << v.toDouble();
    std::sort(b.times.begin(), b.times.end());
    b.bpm = o.value("bpm").toDouble();
    b.confidence = o.value("confidence").toDouble();
    b.beatsPerBar = std::clamp(o.value("beatsPerBar").toInt(4), 1, 12);
    b.downbeat = std::clamp(o.value("downbeat").toInt(0), 0, std::max(0, int(b.times.size()) - 1));
    b.source = o.value("source").toString(QStringLiteral("none"));
    return b;
}

// ----------------------------------------------------------- transcription
int Transcription::indexOf(int id) const {
    for (int i = 0; i < notes.size(); ++i) if (notes[i].id == id) return i;
    return -1;
}
const Note* Transcription::find(int id) const { const int i = indexOf(id); return i < 0 ? nullptr : &notes[i]; }
Note* Transcription::find(int id) { const int i = indexOf(id); return i < 0 ? nullptr : &notes[i]; }

void Transcription::sort() {
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) {
        return a.start != b.start ? a.start < b.start : a.midi < b.midi;
    });
}

int Transcription::count(Confidence c) const {
    int n = 0;
    for (const Note& x : notes) if (x.confidence == c) ++n;
    return n;
}

static QString confidenceKey(Confidence c) { return c == Confidence::Low ? QStringLiteral("low") : c == Confidence::Medium ? QStringLiteral("medium") : QStringLiteral("high"); }
static Confidence confidenceOf(const QString& s) {
    return s == QLatin1String("low") ? Confidence::Low : s == QLatin1String("medium") ? Confidence::Medium : Confidence::High;
}
static double r5(double x) { return std::round(x * 1e5) / 1e5; }
static double r3(double x) { return std::round(x * 1e3) / 1e3; }

QJsonObject Transcription::toJson() const {
    QJsonArray ns;
    for (const Note& n : notes) {
        QJsonObject o{{"id", n.id}, {"midi", n.midi}, {"start", r5(n.start)}, {"end", r5(n.end)}, {"velocity", n.velocity},
                      {"attack", r3(n.attack)}, {"strength", r3(n.strength)}, {"confidence", confidenceKey(n.confidence)}};
        if (!n.doubts.isEmpty()) o["doubts"] = QJsonArray::fromStringList(n.doubts);
        if (n.edited) o["edited"] = true;
        if (n.added) o["added"] = true;
        if (n.second >= 0) o["second"] = r3(n.second);
        if (n.seen >= 0) o["seen"] = r3(n.seen);
        if (n.hand != -1) o["hand"] = n.hand;
        if (!n.again.isEmpty()) {
            QJsonArray again;
            for (double t : n.again) again.append(r5(t));
            o["again"] = again;
        }
        ns.append(o);
    }
    QJsonObject out{{"format", "shhh-audio-transcription"}, {"version", 1}, {"notes", ns}, {"beats", beats.toJson()},
                    {"duration", r5(duration)}, {"nextId", nextId}, {"limits", QJsonArray::fromStringList(limits)}, {"remarks", QJsonArray::fromStringList(remarks)},
                    {"leftShort", leftShort}, {"leftAttackless", leftAttackless}, {"heldAsOne", heldAsOne}};
    if (!source.isEmpty()) out["source"] = source;
    if (leftUnsure) out["leftUnsure"] = leftUnsure;
    if (leftUnseen) out["leftUnseen"] = leftUnseen;
    if (!pedals.isEmpty()) {
        QJsonArray ps;
        for (const Pedal& p : pedals) ps.append(QJsonArray{p.control, r5(p.start), r5(p.end)});
        out["pedals"] = ps;
    }
    return out;
}

// What a reader first came up with: compact, as a long piece has thousands of notes.
QByteArray Heard::pack() const {
    QCborArray ns, ps;
    for (const Note& n : notes)
        ns.append(QCborArray{n.midi, qint64(std::llround(n.start * 1e5)), qint64(std::llround(n.end * 1e5)), n.velocity, qint64(std::llround(n.attack * 1e4)),
                             qint64(std::llround(n.strength * 1e4)), n.seen < 0 ? qint64(-1) : qint64(std::llround(n.seen * 1e4)), n.hand});
    for (const Pedal& p : pedals) ps.append(QCborArray{p.control, qint64(std::llround(p.start * 1e5)), qint64(std::llround(p.end * 1e5))});
    return qCompress(QCborValue(QCborMap{{QStringLiteral("shhh-heard"), 1}, {QStringLiteral("notes"), ns}, {QStringLiteral("pedals"), ps}}).toCbor(), 6);
}

bool Heard::unpack(const QByteArray& data, Heard* out) {
    const QCborMap m = QCborValue::fromCbor(qUncompress(data)).toMap();
    if (m.value(QStringLiteral("shhh-heard")).toInteger() != 1) return false;
    Heard h;
    for (const QCborValue& v : m.value(QStringLiteral("notes")).toArray()) {
        const QCborArray a = v.toArray();
        if (a.size() < 8) return false;
        Note n;
        n.id = int(h.notes.size()) + 1;
        n.midi = std::clamp(int(a.at(0).toInteger()), 0, 127);
        n.start = std::max(0.0, a.at(1).toInteger() / 1e5);
        n.end = std::max(n.start + 0.001, a.at(2).toInteger() / 1e5);
        n.velocity = std::clamp(int(a.at(3).toInteger()), 1, 127);
        n.attack = std::clamp(a.at(4).toInteger() / 1e4, 0.0, 1.0);
        n.strength = std::clamp(a.at(5).toInteger() / 1e4, 0.0, 1.0);
        n.seen = a.at(6).toInteger() < 0 ? -1.0 : std::min(1.0, a.at(6).toInteger() / 1e4);
        n.hand = int(a.at(7).toInteger());
        h.notes << n;
    }
    for (const QCborValue& v : m.value(QStringLiteral("pedals")).toArray()) {
        const QCborArray a = v.toArray();
        h.pedals << Pedal{int(a.at(0).toInteger()), a.at(1).toInteger() / 1e5, a.at(2).toInteger() / 1e5};
    }
    *out = std::move(h);
    return true;
}

Transcription Transcription::fromJson(const QJsonObject& o) {
    Transcription t;
    int maxId = 0;
    for (const QJsonValue& v : o.value("notes").toArray()) {
        const QJsonObject x = v.toObject();
        Note n;
        n.id = x.value("id").toInt();
        n.midi = std::clamp(x.value("midi").toInt(60), 0, 127);
        n.start = std::max(0.0, x.value("start").toDouble());
        n.end = std::max(n.start + 0.001, x.value("end").toDouble());
        n.velocity = std::clamp(x.value("velocity").toInt(80), 1, 127);
        n.attack = std::clamp(x.value("attack").toDouble(), 0.0, 1.0);
        n.strength = std::clamp(x.value("strength").toDouble(), 0.0, 1.0);
        n.confidence = confidenceOf(x.value("confidence").toString());
        for (const QJsonValue& d : x.value("doubts").toArray()) n.doubts << d.toString();
        n.edited = x.value("edited").toBool();
        n.added = x.value("added").toBool();
        n.second = x.value("second").toDouble(-1);
        n.seen = x.value("seen").toDouble(-1);
        n.hand = x.value("hand").toInt(-1);
        for (const QJsonValue& a : x.value("again").toArray()) n.again << a.toDouble();
        if (n.id <= 0) n.id = ++maxId;
        maxId = std::max(maxId, n.id);
        t.notes << n;
    }
    t.beats = Beats::fromJson(o.value("beats").toObject());
    t.duration = o.value("duration").toDouble();
    t.nextId = std::max(o.value("nextId").toInt(1), maxId + 1);
    for (const QJsonValue& v : o.value("limits").toArray()) t.limits << v.toString();
    for (const QJsonValue& v : o.value("remarks").toArray()) t.remarks << v.toString();
    t.leftShort = o.value("leftShort").toInt();
    t.leftAttackless = o.value("leftAttackless").toInt();
    t.heldAsOne = o.value("heldAsOne").toInt();
    t.source = o.value("source").toString();
    t.leftUnsure = o.value("leftUnsure").toInt();
    t.leftUnseen = o.value("leftUnseen").toInt();
    for (const QJsonValue& v : o.value("pedals").toArray()) {
        const QJsonArray p = v.toArray();
        t.pedals << Pedal{p.at(0).toInt(64), p.at(1).toDouble(), p.at(2).toDouble()};
    }
    t.sort();
    return t;
}

// ------------------------------------------------------------------ record
QJsonObject Record::toJson() const {
    return QJsonObject{{"id", id}, {"title", title}, {"sourcePath", sourcePath}, {"sourceName", sourceName}, {"sourceHash", sourceHash},
                       {"sourceSize", double(sourceSize)}, {"seconds", seconds}, {"format", format},
                       {"created", created.toString(Qt::ISODateWithMs)}, {"modified", modified.toString(Qt::ISODateWithMs)},
                       {"engine", engine}, {"status", status}, {"error", error}, {"sheetId", sheetId}, {"midiExport", midiExport},
                       {"notes", notes}, {"high", high}, {"medium", medium}, {"low", low}, {"bpm", bpm}};
}

Record Record::fromJson(const QJsonObject& o) {
    Record r;
    r.id = o.value("id").toString();
    r.title = o.value("title").toString();
    r.sourcePath = o.value("sourcePath").toString();
    r.sourceName = o.value("sourceName").toString();
    r.sourceHash = o.value("sourceHash").toString();
    r.sourceSize = qint64(o.value("sourceSize").toDouble());
    r.seconds = o.value("seconds").toDouble();
    r.format = o.value("format").toString();
    r.created = QDateTime::fromString(o.value("created").toString(), Qt::ISODateWithMs);
    r.modified = QDateTime::fromString(o.value("modified").toString(), Qt::ISODateWithMs);
    // (Its name until it became the Shhh Audio Engine.)
    r.engine = o.value("engine").toString().replace(QLatin1String("Advanced AI Engine"), engineTitle(Engine::Advanced));
    r.status = o.value("status").toString();
    r.error = o.value("error").toString();
    r.sheetId = o.value("sheetId").toString();
    r.midiExport = o.value("midiExport").toString();
    r.notes = o.value("notes").toInt();
    r.high = o.value("high").toInt();
    r.medium = o.value("medium").toInt();
    r.low = o.value("low").toInt();
    r.bpm = o.value("bpm").toDouble();
    return r;
}

// ------------------------------------------------------------ analysis.bin
static constexpr quint32 kMagic = 0x41414853;   // "SHAA"
static constexpr quint32 kVersion = 1;

QByteArray packAnalysis(const Activations& a, const Waveform& w) {
    QByteArray out;
    QDataStream s(&out, QIODevice::WriteOnly);
    s.setVersion(QDataStream::Qt_6_5);
    s << kMagic << kVersion << qint32(kKeys) << qint32(kSampleRate) << qint32(kHop) << qint32(a.frames)
      << qCompress(a.note, 6) << qCompress(a.onset, 6) << qint32(Waveform::kBlock) << qint64(w.samples) << qCompress(w.peaks, 6);
    return out;
}

bool unpackAnalysis(const QByteArray& data, Activations* a, Waveform* w) {
    QDataStream s(data);
    s.setVersion(QDataStream::Qt_6_5);
    quint32 magic = 0, version = 0;
    qint32 keys = 0, rate = 0, hop = 0, frames = 0, block = 0;
    qint64 samples = 0;
    QByteArray note, onset, peaks;
    s >> magic >> version >> keys >> rate >> hop >> frames >> note >> onset >> block >> samples >> peaks;
    if (s.status() != QDataStream::Ok || magic != kMagic || version != kVersion || keys != kKeys || rate != kSampleRate || hop != kHop
        || block != Waveform::kBlock || frames < 0)
        return false;
    Activations x;
    x.frames = frames;
    x.note = qUncompress(note);
    x.onset = qUncompress(onset);
    if (x.note.size() != qsizetype(frames) * kKeys || x.onset.size() != qsizetype(frames) * kKeys) return false;
    Waveform y;
    y.samples = samples;
    y.peaks = qUncompress(peaks);
    if (y.peaks.size() % 2) return false;
    if (a) *a = std::move(x);
    if (w) *w = std::move(y);
    return true;
}

} // namespace Audio
