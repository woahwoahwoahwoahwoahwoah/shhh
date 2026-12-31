#include "core/MidiDevices.h"
#include "core/OctaveMarks.h"
#include "core/PlaybackThread.h"
#include "core/Recorder.h"
#include "core/Updates.h"
#include "core/Velocity.h"
#include "ui/components/MidiPanel.h"
#include "ui/components/SessionBox.h"
#include "ui/components/VelocityPanel.h"
#include "ui/library/BracketOptions.h"
#include "ui/shell/AboutDialog.h"
#include "ui/shell/HelpContent.h"
#include <QLineEdit>
#include <QListWidget>
#include <QStackedWidget>
#include <QTextBrowser>
#include <atomic>
#include <thread>

namespace {
struct FakeMidi : MidiDevices::Backend {
    mutable QMutex lock;
    QStringList ins{QStringLiteral("Test Keyboard")};
    QStringList outs{QStringLiteral("Test Synth"), QStringLiteral("Other Synth")};
    QString drv = QStringLiteral("1.3.0.43");
    QString openIn, openOut;
    std::function<void(int, int, bool)> noteCb;
    QVector<quint32> sent;
    QHash<QString, QVector<quint32>> sentVirtual;
    QStringList virtuals;
    QStringList inputs() override { QMutexLocker l(&lock); return ins; }
    QStringList outputs() override { QMutexLocker l(&lock); return outs; }
    bool openInput(const QString& name, std::function<void(int, int, bool)> note, QString* error) override {
        QMutexLocker l(&lock);
        if (!ins.contains(name)) { if (error) *error = QStringLiteral("It isn't connected"); return false; }
        openIn = name;
        noteCb = std::move(note);
        return true;
    }
    void closeInput() override { QMutexLocker l(&lock); openIn.clear(); noteCb = nullptr; }
    bool openOutput(const QString& name, QString* error) override {
        QMutexLocker l(&lock);
        if (!outs.contains(name)) { if (error) *error = QStringLiteral("It isn't connected"); return false; }
        openOut = name;
        return true;
    }
    void closeOutput() override { QMutexLocker l(&lock); openOut.clear(); }
    bool send(quint32 m) override {
        QMutexLocker l(&lock);
        if (openOut.isEmpty()) return false;
        sent << m;
        return true;
    }
    QString driver() override { QMutexLocker l(&lock); return drv; }
    bool createVirtual(const QString& name, QString* error) override {
        QMutexLocker l(&lock);
        if (drv.isEmpty()) { if (error) *error = QStringLiteral("The virtual MIDI driver isn't installed"); return false; }
        virtuals << name;
        return true;
    }
    void closeVirtual(const QString& name) override { QMutexLocker l(&lock); virtuals.removeAll(name); }
    bool sendVirtual(const QString& name, quint32 m) override {
        QMutexLocker l(&lock);
        if (!virtuals.contains(name)) return false;
        sentVirtual[name] << m;
        return true;
    }
    void play(int note, int velocity, bool down) {
        std::function<void(int, int, bool)> cb;
        { QMutexLocker l(&lock); cb = noteCb; }
        if (cb) std::thread([cb, note, velocity, down] { cb(note, velocity, down); }).join();
    }
    QVector<quint32> messages() const { QMutexLocker l(&lock); return sent; }
    QVector<quint32> virtualMessages(const QString& name) const { QMutexLocker l(&lock); return sentVirtual.value(name); }
    void clear() { QMutexLocker l(&lock); sent.clear(); sentVirtual.clear(); }
};

bool isOn(quint32 m) { return (m & 0xF0) == 0x90 && ((m >> 16) & 0x7F) > 0; }
bool isOff(quint32 m) { return (m & 0xF0) == 0x80 || ((m & 0xF0) == 0x90 && ((m >> 16) & 0x7F) == 0); }
int noteOf(quint32 m) { return int((m >> 8) & 0x7F); }
int velocityOf(quint32 m) { return int((m >> 16) & 0x7F); }
int countOn(const QVector<quint32>& ms, int note) { int n = 0; for (quint32 m : ms) n += isOn(m) && noteOf(m) == note; return n; }
int countOff(const QVector<quint32>& ms, int note) { int n = 0; for (quint32 m : ms) n += isOff(m) && noteOf(m) == note; return n; }
QVector<int> notesOn(const QVector<quint32>& ms) { QVector<int> out; for (quint32 m : ms) if (isOn(m)) out << noteOf(m); return out; }
bool allEnded(const QVector<quint32>& ms) {
    QHash<int, int> sounding;
    for (quint32 m : ms) {
        if (isOn(m)) ++sounding[noteOf(m)];
        else if (isOff(m)) sounding[noteOf(m)] = 0;
    }
    for (int n : std::as_const(sounding)) if (n) return false;
    return true;
}

QByteArray vlq(quint32 v) {
    QByteArray b;
    b.prepend(char(v & 0x7F));
    while (v >>= 7) b.prepend(char((v & 0x7F) | 0x80));
    return b;
}
QByteArray noteTrack(const QVector<QPair<int, int>>& notes, int length, const QByteArray& name, int velocity = 80) {
    QVector<QPair<int, QByteArray>> events;
    for (const auto& [pitch, tick] : notes) {
        events.push_back({tick, QByteArray("\x90", 1) + char(pitch) + char(velocity)});
        events.push_back({tick + length, QByteArray("\x80", 1) + char(pitch) + char(0)});
    }
    std::stable_sort(events.begin(), events.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    QByteArray t = QByteArray("\x00\xFF\x03", 3) + char(name.size()) + name;
    int at = 0;
    for (const auto& [tick, bytes] : events) {
        t += vlq(quint32(tick - at)) + bytes;
        at = tick;
    }
    t += QByteArray("\x00\xFF\x2F\x00", 4);
    return t;
}
Midi::Conversion convertBytes(const QByteArray& bytes, int keys, bool fold = true) {
    Midi::File f;
    QString err;
    CHECK(Midi::parse(bytes, &f, &err));
    Midi::Options o;
    o.keys = keys;
    o.foldOutOfRange = fold;
    return Midi::convert(f, o, QStringLiteral("test.mid"));
}
}

static void testMidiDevices(FakeMidi* fake) {
    section("MIDI devices: one manager, input and output apart, notes, No Doubles, automatic sustain, MIDI only while connected, the bridge, nothing left sounding");
    auto& md = MidiDevices::instance();
    auto& pt = PlaybackThread::instance();
    CHECK(md.thread() == QCoreApplication::instance()->thread() && MidiDevices::made() == &md);
    CHECK(KeyListener::instance().thread() == QCoreApplication::instance()->thread());
    CHECK(md.inputs() == QStringList{"Test Keyboard"} && md.outputs() == (QStringList{"Test Synth", "Other Synth"}));
    CHECK(md.inputStatus() == MidiDevices::Status::Off && md.outputStatus() == MidiDevices::Status::Off && !md.outputConnected());
    CHECK(!md.keysOff() && !md.inputToKeys());
    md.setInputToKeys(true);
    CHECK(md.inputToKeys() && onDisk("midi/bridge").toBool());
    md.setInputToKeys(false);
    CHECK(!md.inputToKeys() && onDisk("midi/bridge").isValid() && !onDisk("midi/bridge").toBool());
    {
        int note = 0, vel = 0;
        bool down = false;
        CHECK(MidiDevices::parse(0x90u | 60u << 8 | 100u << 16, &note, &vel, &down) && note == 60 && vel == 100 && down);
        CHECK(MidiDevices::parse(0x93u | 61u << 8 | 0u << 16, &note, &vel, &down) && note == 61 && !down);
        CHECK(MidiDevices::parse(0x80u | 62u << 8 | 64u << 16, &note, &vel, &down) && note == 62 && !down);
        CHECK(!MidiDevices::parse(0xB0u | 64u << 8 | 127u << 16, &note, &vel, &down));
        CHECK(!MidiDevices::parse(0xF8u, &note, &vel, &down));
    }
    md.connectOutput("Test Synth");
    CHECK(md.outputStatus() == MidiDevices::Status::Connected && md.outputConnected() && md.outputName() == "Test Synth");
    CHECK(md.inputStatus() == MidiDevices::Status::Off);
    md.connectInput("Test Keyboard");
    CHECK(md.inputStatus() == MidiDevices::Status::Connected && md.outputName() == "Test Synth" && md.outputConnected());
    md.disconnectInput();
    CHECK(md.inputStatus() == MidiDevices::Status::Off && md.outputConnected());
    CHECK(onDisk("midi/output").toString() == "Test Synth" && onDisk("midi/outputOn").toBool() && !onDisk("midi/inputOn").toBool());
    fake->clear();
    md.noDoubles = false;
    md.sustain = false;
    pt.run([&] { md.press(60, 90, 1, 0); });
    CHECK(md.soundingCount() == 1);
    pt.run([&] { md.release(60, 1); });
    auto ms = fake->messages();
    CHECK(ms.size() == 2 && isOn(ms[0]) && noteOf(ms[0]) == 60 && velocityOf(ms[0]) == 90 && isOff(ms[1]) && noteOf(ms[1]) == 60);
    CHECK(md.soundingCount() == 0);
    fake->clear();
    pt.run([&] { md.press(61, 0, 2, 0); md.press(62, 500, 2, 0); });
    ms = fake->messages();
    CHECK(ms.size() == 2 && velocityOf(ms[0]) == 1 && velocityOf(ms[1]) == 127);
    pt.run([&] { md.releaseOwner(2); });
    CHECK(md.soundingCount() == 0 && allEnded(fake->messages()));
    fake->clear();
    pt.run([&] { md.press(64, 80, 3, PlaybackThread::nowUs() + 60000); });
    CHECK(waitUntil([&] { return countOff(fake->messages(), 64) == 1; }, 1000));
    fake->clear();
    pt.run([&] { md.press(65, 80, 4, 0); md.press(65, 80, 5, 0); });
    ms = fake->messages();
    CHECK(countOn(ms, 65) == 2 && countOff(ms, 65) == 1 && isOff(ms[1]));
    pt.run([&] { md.releaseAll(); });
    fake->clear();
    md.noDoubles = true;
    pt.run([&] { md.press(67, 80, 6, 0); md.press(67, 80, 7, 0); });
    ms = fake->messages();
    CHECK(countOn(ms, 67) == 1 && countOff(ms, 67) == 0 && md.soundingCount() == 1);
    pt.run([&] { md.release(67, 6); md.press(67, 80, 8, 0); });
    ms = fake->messages();
    CHECK(countOn(ms, 67) == 2 && countOff(ms, 67) == 1);
    fake->clear();
    pt.run([&] { md.releaseAll(); });
    fake->clear();
    pt.run([&] {
        const qint64 now = PlaybackThread::nowUs();
        md.press(69, 80, 9, now + 400000);
        md.press(69, 80, 10, now + 40000);
    });
    wait(150);
    CHECK(countOn(fake->messages(), 69) == 1 && countOff(fake->messages(), 69) == 0);
    CHECK(waitUntil([&] { return countOff(fake->messages(), 69) == 1; }, 1500));
    md.noDoubles = false;
    fake->clear();
    md.sustain = true;
    md.sustainCutoffMs = 4000;
    pt.run([&] { md.press(72, 80, 11, 0); md.release(72, 11); });
    CHECK(countOff(fake->messages(), 72) == 0 && md.soundingCount() == 1);
    pt.run([&] { md.endSustain(); });
    CHECK(countOff(fake->messages(), 72) == 1 && md.soundingCount() == 0);
    md.sustain = false;
    fake->clear();
    pt.run([&] { md.press(73, 80, 12, 0); md.release(73, 12); });
    CHECK(countOff(fake->messages(), 73) == 1 && md.soundingCount() == 0);
    md.sustain = true;
    fake->clear();
    md.sustainCutoffMs = 150;
    pt.run([&] { md.press(74, 80, 13, 0); md.release(74, 13); });
    wait(60);
    CHECK(countOff(fake->messages(), 74) == 0 && md.soundingCount() == 1);
    CHECK(waitUntil([&] { return countOff(fake->messages(), 74) == 1 && md.soundingCount() == 0; }, 1500));
    fake->clear();
    pt.run([&] { md.press(60, 80, 30, 0); md.press(64, 80, 30, 0); md.press(67, 80, 30, 0); md.releaseOwner(30); });
    CHECK(md.soundingCount() == 3 && countOff(fake->messages(), 60) == 0);
    CHECK(waitUntil([&] { return md.soundingCount() == 0 && allEnded(fake->messages()); }, 1500));
    fake->clear();
    pt.run([&] { md.press(75, 80, 31, 0); });
    wait(260);
    CHECK(countOff(fake->messages(), 75) == 0 && md.soundingCount() == 1);
    pt.run([&] { md.release(75, 31); });
    CHECK(waitUntil([&] { return countOff(fake->messages(), 75) == 1; }, 1500));
    fake->clear();
    md.sustainCutoffMs = 200;
    pt.run([&] { md.press(76, 80, 14, 0); md.release(76, 14); });
    wait(120);
    pt.run([&] { md.press(76, 80, 15, 0); });
    wait(200);
    ms = fake->messages();
    CHECK(countOn(ms, 76) == 2 && countOff(ms, 76) == 1 && md.soundingCount() == 1);
    pt.run([&] { md.release(76, 15); md.endSustain(); });
    CHECK(md.soundingCount() == 0);
    fake->clear();
    md.sustainCutoffMs = 4000;
    pt.run([&] { md.press(48, 80, 18, 0); md.press(52, 80, 18, 0); md.press(55, 80, 19, 0); md.release(55, 19); });
    pt.run([&] { md.releaseAll(); });
    CHECK(md.soundingCount() == 0 && allEnded(fake->messages()) && countOff(fake->messages(), 55) == 1);
    md.sustain = false;
    fake->clear();
    fake->clear();
    pt.run([&] { md.press(80, 90, 33, 0); });
    CHECK(countOn(fake->messages(), 80) == 1);
    pt.run([&] { md.release(80, 33); });
    CHECK(countOff(fake->messages(), 80) == 1);
    {
        QElapsedTimer clock;
        clock.start();
        fake->clear();
        for (int i = 0; i < 200; ++i) pt.run([&] { md.press(81, 90, 34, 0); md.release(81, 34); });
        CHECK(countOn(fake->messages(), 81) == 200 && countOff(fake->messages(), 81) == 200);
        CHECK(clock.elapsed() < 2000);
    }
    fake->clear();
    pt.run([&] { md.press(60, 80, 20, 0); md.press(64, 80, 20, 0); });
    {
        QMutexLocker l(&fake->lock);
        fake->outs.removeAll("Test Synth");
    }
    md.refresh();
    CHECK(md.outputStatus() == MidiDevices::Status::Waiting && !md.outputConnected() && !md.outputError().isEmpty());
    CHECK(allEnded(fake->messages()) && md.soundingCount() == 0);
    pt.run([&] { md.press(62, 80, 21, 0); });
    CHECK(countOn(fake->messages(), 62) == 0 && md.soundingCount() == 0);
    {
        QMutexLocker l(&fake->lock);
        fake->outs.prepend("Test Synth");
    }
    md.refresh();
    CHECK(md.outputStatus() == MidiDevices::Status::Connected && md.outputConnected());
    fake->clear();
    pt.run([&] { md.press(66, 80, 22, 0); });
    md.connectOutput("Other Synth");
    CHECK(countOff(fake->messages(), 66) == 1 && md.outputName() == "Other Synth" && md.outputConnected());
    md.connectOutput("Test Synth");
    md.connectInput("Missing Keyboard");
    CHECK(md.inputStatus() == MidiDevices::Status::Waiting && md.inputName() == "Missing Keyboard");
    md.disconnectInput();
    CHECK(md.keysOff() && !md.inputToKeys());
    md.disconnectOutput();
    CHECK(!md.keysOff());
    md.connectOutput("Test Synth");
    CHECK(md.keysOff());
    md.setInputToKeys(true);
    CHECK(md.keysOff() && md.inputToKeys());
    md.setInputToKeys(false);
    CHECK(md.keysOff() && !md.inputToKeys());

    {
        QString err;
        CHECK(!md.createVirtual("  ", &err) && !err.isEmpty());
        CHECK(!md.createVirtual(QString(32, 'x'), &err) && err.contains("31"));
        CHECK(!md.createVirtual("Test Synth", &err) && err.contains("already exists"));
        CHECK(md.createVirtual("shhh piano", &err));
        CHECK(md.virtualOutputs() == QStringList{"shhh piano"} && md.virtualOpen("shhh piano"));
        CHECK(md.outputs().contains("shhh piano" + MidiDevices::virtualSuffix()));
        CHECK(!md.createVirtual("SHHH PIANO", &err) && !err.isEmpty());
        {
            QMutexLocker l(&fake->lock);
            fake->ins << "shhh piano";
            fake->outs << "shhh piano";
        }
        md.refresh();
        CHECK(!md.inputs().contains("shhh piano") && md.outputs().count("shhh piano") == 0);
        md.connectOutput("shhh piano" + MidiDevices::virtualSuffix());
        CHECK(md.outputConnected() && md.outputStatus() == MidiDevices::Status::Connected);
        fake->clear();
        pt.run([&] { md.press(60, 99, 30, 0); md.press(64, 98, 30, 0); md.press(67, 97, 30, 0); md.releaseOwner(30); });
        const QVector<quint32> vm = fake->virtualMessages("shhh piano");
        CHECK(notesOn(vm) == (QVector<int>{60, 64, 67}) && allEnded(vm) && fake->messages().isEmpty());
        CHECK(onDisk("midi/virtual").toStringList() == QStringList{"shhh piano"});
        md.removeVirtual("shhh piano");
        CHECK(md.virtualOutputs().isEmpty() && !md.outputConnected() && md.outputStatus() == MidiDevices::Status::Off);
        {
            QMutexLocker l(&fake->lock);
            fake->ins.removeAll("shhh piano");
            fake->outs.removeAll("shhh piano");
            CHECK(fake->virtuals.isEmpty());
            fake->drv.clear();
        }
        md.refresh();
        CHECK(md.driver().isEmpty());
        CHECK(!md.createVirtual("Another", &err) && err.contains("driver"));
        {
            QMutexLocker l(&fake->lock);
            fake->drv = QStringLiteral("1.3.0.43");
        }
        md.refresh();
        md.connectOutput("Test Synth");
    }
}

static void testMidiFromKeys(FakeMidi* fake) {
    section("MIDI output from playing: each key its note and velocity, No Doubles for keys, MIDI only");
    auto& md = MidiDevices::instance();
    auto& sender = KeySender::instance();
    auto& prefs = Preferences::instance();
    sender.simulate = true;
    md.connectOutput("Test Synth");
    fake->clear();
    sender.press("tT", 60, nullptr, {}, {}, {77, 78});
    auto ms = fake->messages();
    CHECK(notesOn(ms) == (QVector<int>{60, 61}) && velocityOf(ms[0]) == 77 && velocityOf(ms[1]) == 78);
    CHECK(waitUntil([&] { return countOff(fake->messages(), 60) == 1 && countOff(fake->messages(), 61) == 1; }, 1000));
    fake->clear();
    sender.press("t", 40, nullptr, {}, {100}, {});
    CHECK(notesOn(fake->messages()) == QVector<int>{100} && velocityOf(fake->messages()[0]) == md.defaultVelocity.load());
    wait(120);
    fake->clear();
    quint64 gen = 0;
    sender.press("y", -1, &gen, {}, {}, {90});
    wait(80);
    CHECK(countOn(fake->messages(), 62) == 1 && countOff(fake->messages(), 62) == 0);
    sender.releaseHeld(gen);
    CHECK(waitUntil([&] { return countOff(fake->messages(), 62) == 1; }, 1000));
    fake->clear();
    sender.press("u", -1, &gen, {}, {}, {});
    sender.releaseAll();
    CHECK(allEnded(fake->messages()) && md.soundingCount() == 0);
    prefs.setNoDoubles(true);
    CHECK(sender.noDoubles.load() && md.noDoubles.load());
    QStringList downs;
    auto conn = QObject::connect(&sender, &KeySender::pressedKeys, [&](const QString& keys, qint64) { downs << keys; });
    fake->clear();
    sender.press("i", 300, nullptr);
    sender.press("i", 300, nullptr);
    wait(30);
    CHECK(downs == QStringList{"i"} && countOn(fake->messages(), 65) == 1);
    CHECK(waitUntil([&] { return countOff(fake->messages(), 65) == 1; }, 1500));
    sender.press("i", 40, nullptr);
    wait(20);
    CHECK(downs.size() == 2 && countOn(fake->messages(), 65) == 2);
    wait(100);
    prefs.setNoDoubles(false);
    CHECK(!sender.noDoubles.load() && !md.noDoubles.load());
    downs.clear();
    fake->clear();
    sender.press("o", 200, nullptr);
    sender.press("o", 200, nullptr);
    wait(30);
    CHECK(downs.size() == 2 && countOn(fake->messages(), 67) == 2);
    QObject::disconnect(conn);
    sender.releaseAll();
    prefs.setSimulateSustain(true);
    prefs.setSustainCutoffMs(5000);
    CHECK(md.sustain.load() && md.sustainCutoffMs.load() == 5000);
    prefs.setSustainCutoffMs(10);
    CHECK_EQ(prefs.sustainCutoffMs(), Preferences::kSustainMinMs);
    prefs.setSustainCutoffMs(999999);
    CHECK_EQ(prefs.sustainCutoffMs(), Preferences::kSustainMaxMs);
    fake->clear();
    sender.press("p", 30, nullptr);
    wait(120);
    CHECK(countOn(fake->messages(), 69) == 1 && countOff(fake->messages(), 69) == 0);
    prefs.setSimulateSustain(false);
    CHECK(waitUntil([&] { return countOff(fake->messages(), 69) == 1; }, 1000));
    CHECK(onDisk("playback/sustain").toBool() == false && onDisk("playback/noDoubles").toBool() == false);
    prefs.setSustainCutoffMs(4000);
    sender.simulate = false;
    fake->clear();
    sender.sent.clear();
    sender.press("a", 40, nullptr);
    CHECK(countOn(fake->messages(), 71) == 1 && sender.sent.isEmpty());
    wait(100);
    CHECK(waitUntil([&] { return countOff(fake->messages(), 71) == 1; }, 1000));
    sender.simulate = true;
    sender.releaseAll();
}

static void testVelocity() {
    section("MIDI velocity: from the sheet, constant, randomized, dynamic, the curve, playing speed, a note's own");
    using namespace Velocity;
    const Notation::Sheet three = Notation::parse("t [yu] i");
    Settings s;
    CHECK(s.mode == Mode::Sheet && modeOrder().first() == Mode::Sheet && modeOrder().size() == 6 && modeOrder().contains(Mode::Speed));
    CHECK(modeName(Mode::Sheet) == "From the sheet" && modeName(Mode::Speed) == "Playing speed");
    auto v = resolve(s, three, {}, {}, {}, 1);
    CHECK(v.size() == 3 && v[1].size() == 2 && v[0] == QVector<int>{100} && v[1] == (QVector<int>{100, 100}));
    s.constant = 40;
    CHECK(resolve(s, three, {}, {}, {}, 1)[2] == QVector<int>{40});
    v = resolve(s, three, {-1, 90, -1}, {}, {}, 1);
    CHECK(v[0] == QVector<int>{40} && v[1] == (QVector<int>{90, 90}));
    CHECK(Settings{}.on && Settings::fromJson({}).on && !Settings{}.toJson().contains("on"));
    s.on = false;
    CHECK(!Settings::fromJson(s.toJson()).on && Settings::fromJson(s.toJson()) == s && typical(s) == 100);
    v = resolve(s, three, {-1, 90, -1}, {}, {}, 1);
    CHECK(v[0] == QVector<int>{100} && v[1] == (QVector<int>{100, 100}) && v[2] == QVector<int>{100});
    QString text;
    for (int i = 0; i < 200; ++i) text += i % 2 ? QStringLiteral("t ") : QStringLiteral("y ");
    const Notation::Sheet many = Notation::parse(text);
    auto flat = [&](const Settings& st, quint64 seed = 7) {
        QVector<int> out;
        for (const auto& e : resolve(st, many, {}, {}, {}, seed)) out << e.value(0);
        return out;
    };
    s = Settings{};
    s.mode = Mode::Random;
    s.randomMin = 60;
    s.randomMax = 90;
    s.randomStep = 5;
    QVector<int> r = flat(s);
    bool inside = true, small = true;
    for (int i = 0; i < r.size(); ++i) {
        inside &= r[i] >= 60 && r[i] <= 90;
        if (i) small &= std::abs(r[i] - r[i - 1]) <= 5;
    }
    CHECK(inside && small && *std::max_element(r.begin(), r.end()) > *std::min_element(r.begin(), r.end()));
    CHECK(flat(s) == r && flat(s, 8) != r);
    s = Settings{};
    s.mode = Mode::Dynamic;
    s.shape = Shape::Rise;
    s.from = 50;
    s.to = 110;
    r = flat(s);
    bool rising = true;
    int biggest = 0;
    for (int i = 1; i < r.size(); ++i) { rising &= r[i] >= r[i - 1]; biggest = std::max(biggest, std::abs(r[i] - r[i - 1])); }
    CHECK(r.first() == 50 && r.last() == 110 && rising && biggest <= 2);
    s.shape = Shape::Fall;
    r = flat(s);
    CHECK(r.first() == 110 && r.last() == 50);
    s.shape = Shape::Swell;
    r = flat(s);
    CHECK(r.first() == 50 && r.last() == 50 && r[r.size() / 2] >= 109);
    s.shape = Shape::Wave;
    s.waveNotes = 8;
    r = flat(s);
    CHECK(r[0] == 50 && r[4] == 110 && r[8] == 50 && r[12] == 110);
    s = Settings{};
    s.mode = Mode::Curve;
    const QVector<Point> pts = Settings::defaultCurve();
    CHECK(pts.size() >= 3);
    bool through = true, bounded = true;
    for (const Point& p : pts) through &= std::abs(curveAt(pts, p.x) - p.v) < 0.5;
    for (int i = 0; i + 1 < pts.size(); ++i)
        for (int k = 1; k < 10; ++k) {
            const double x = pts[i].x + (pts[i + 1].x - pts[i].x) * k / 10.0, y = curveAt(pts, x);
            bounded &= y >= std::min(pts[i].v, pts[i + 1].v) - 0.01 && y <= std::max(pts[i].v, pts[i + 1].v) + 0.01;
        }
    CHECK(through && bounded);
    s.curve = {{0, 20}, {0.5, 120}, {1, 20}};
    r = flat(s);
    CHECK(r.first() == 20 && r.last() == 20 && *std::max_element(r.begin(), r.end()) >= 119);
    s.curveEvery = 10;
    r = flat(s);
    CHECK(r[0] == 20 && r[9] == 20 && r[10] == 20 && r[0] == r[10] && r[4] > 100);
    Timing::SourceTiming src;
    src.valid = true;
    src.velocity = {30, 40, 50};
    src.keyVelocity = {{30}, {41, 42}, {50}};
    s = Settings{};
    v = resolve(s, three, {}, src, {0, 1, 2}, 1);
    CHECK(v[0] == QVector<int>{30} && v[1] == (QVector<int>{41, 42}) && v[2] == QVector<int>{50});
    v = resolve(s, three, {-1, 120, -1}, src, {0, 1, 2}, 1);
    CHECK(v[1] == (QVector<int>{120, 120}) && v[2] == QVector<int>{50});
    s.mode = Mode::Constant;
    CHECK(resolve(s, three, {}, src, {0, 1, 2}, 1)[1] == (QVector<int>{100, 100}));
    s = Settings{};
    s.constant = 64;
    src.keyVelocity = {{30}, {}, {}};
    src.velocity = {30, 77, -1};
    v = resolve(s, three, {}, src, {0, 1, 2}, 1);
    CHECK(v[0] == QVector<int>{30} && v[1] == (QVector<int>{77, 77}) && v[2] == QVector<int>{64});
    s = Settings{};
    s.mode = Mode::Speed;
    v = resolve(s, three, {-1, 90, -1}, src, {0, 1, 2}, 1);
    CHECK(v[0] == QVector<int>{-1} && v[1] == (QVector<int>{90, 90}) && v[2] == QVector<int>{-1});
    CHECK(typical(s) == 80);
    s = Settings{};
    s.mode = Mode::Curve;
    s.curve = {{0, 30}, {0.4, 90}, {1, 60}};
    s.curveEvery = 32;
    CHECK(Settings::fromJson(s.toJson()) == s);
    s = Settings{};
    s.mode = Mode::Speed;
    s.speedMin = 30;
    s.speedMax = 120;
    s.speedSensitivity = 80;
    s.speedResponse = 20;
    s.speedSmoothing = 70;
    CHECK(Settings::fromJson(s.toJson()) == s && s.toJson().value("mode").toString() == "speed");
    CHECK(Settings::fromJson(Settings{}.toJson()).mode == Mode::Sheet && Settings::fromJson(QJsonObject{}).mode == Mode::Sheet);
    CHECK(Settings::fromJson(QJsonObject{{"mode", "constant"}, {"useSheet", true}}).mode == Mode::Sheet);
    CHECK(Settings::fromJson(QJsonObject{{"mode", "constant"}, {"useSheet", false}}).mode == Mode::Constant);
    CHECK(Settings::fromJson(QJsonObject{{"mode", "random"}, {"useSheet", true}}).mode == Mode::Random);
    {
        SpeedTracker t;
        t.configure(Settings{});
        qint64 at = 1000000;
        CHECK(t.strike(at) == 80);
        QVector<int> fast;
        for (int i = 0; i < 12; ++i) fast << t.strike(at += 100000);
        bool up = true;
        for (int i = 1; i < fast.size(); ++i) up &= fast[i] >= fast[i - 1];
        CHECK(up && fast.first() > 80 && fast.last() >= 113 && fast.last() <= 115);
        const int chord = t.strike(at + 10000);
        CHECK(chord == fast.last());
        QVector<int> slow;
        for (int i = 0; i < 14; ++i) slow << t.strike(at += 1500000);
        bool down = true;
        for (int i = 1; i < slow.size(); ++i) down &= slow[i] <= slow[i - 1];
        CHECK(down && slow.first() < fast.last() && slow.first() > 45 && slow.last() <= 47 && slow.last() >= 45);
        t.reset();
        CHECK(t.strike(at += 50000) == 80);
    }
    {
        auto steady = [](int sensitivity, int response, int smoothing, qint64 everyUs, int notes) {
            Settings st;
            st.mode = Mode::Speed;
            st.speedSensitivity = sensitivity;
            st.speedResponse = response;
            st.speedSmoothing = smoothing;
            SpeedTracker t;
            t.configure(st);
            qint64 at = 0;
            int last = 0;
            for (int i = 0; i < notes; ++i) last = t.strike(at += everyUs);
            return last;
        };
        CHECK(steady(100, 50, 40, 150000, 40) > steady(0, 50, 40, 150000, 40));
        CHECK(steady(0, 50, 40, 150000, 40) > 80 && steady(100, 50, 40, 150000, 40) == 115);
        Settings st;
        st.mode = Mode::Speed;
        st.speedResponse = 0;
        SpeedTracker gentle;
        gentle.configure(st);
        qint64 at = 0;
        int prev = gentle.strike(at), biggest = 0;
        for (int i = 0; i < 30; ++i) {
            const int now = gentle.strike(at += (i < 15 ? 60000 : 3000000));
            biggest = std::max(biggest, std::abs(now - prev));
            prev = now;
        }
        CHECK(biggest <= 7);
        auto afterChange = [](int smoothing) {
            Settings st;
            st.mode = Mode::Speed;
            st.speedResponse = 100;
            st.speedSmoothing = smoothing;
            SpeedTracker t;
            t.configure(st);
            qint64 at = 0;
            for (int i = 0; i < 20; ++i) t.strike(at += 100000);
            return t.strike(at += 1500000);
        };
        CHECK(afterChange(0) < afterChange(100));
        st = Settings{};
        st.mode = Mode::Speed;
        st.speedMin = 20;
        st.speedMax = 30;
        SpeedTracker narrow;
        narrow.configure(st);
        at = 0;
        bool inside = true;
        for (int i = 0; i < 40; ++i) { const int x = narrow.strike(at += (i % 3 ? 50000 : 2500000)); inside &= x >= 20 && x <= 30; }
        CHECK(inside);
    }
    const Settings odd = Settings::fromJson(QJsonObject{{"mode", "random"}, {"constant", 500}, {"randomMin", 120}, {"randomMax", 10}});
    CHECK(odd.mode == Mode::Random && odd.constant == 127 && odd.randomMin == 10 && odd.randomMax == 120);
    CHECK(describe(100).contains("100") && dynamic(20) == "ppp" && modeName(Mode::Random) == "Randomized");
    DelayProfile own;
    own.notes["y#1"].velocity = 90;
    CHECK(!own.notes["y#1"].isEmpty() && NoteOverride::fromJson(own.notes["y#1"].toJson()).velocity == 90);
    QJsonObject loud = own.notes["y#1"].toJson();
    loud["velocity"] = 300;
    CHECK_EQ(NoteOverride::fromJson(loud).velocity, 127);
    const Timing::Plan lp = planFor("t y", ManualProfile{}, HumanizerStore::builtinAuto().first(), own, own);
    CHECK(lp.notes[1].automatic.velocity == 90 && lp.notes[1].manual.velocity == 90 && lp.notes[0].automatic.velocity == 0);
    CHECK(lp.notes[1].automatic.why.join(' ').contains("velocity 90"));
}

static void testMidiKeys(FakeMidi* fake) {
    section("Keys to import (up to 88) and 88 Keys: MIDI sheets at their own pitch on the MIDI output, other sheets unchanged");
    const QByteArray bytes = midiFile({noteTrack({{21, 0}, {30, 480}, {100, 960}, {108, 1440}, {110, 1920}}, 240, "Piano")});
    CHECK(Midi::Options::keyRangeText(88) == "88 keys, A0 to C8" && Midi::Options::keyRangeText(61) == "61 keys, C2 to C7");
    CHECK(Midi::Options::keyRange(76) == qMakePair(28, 103) && Midi::Options::keyChoices() == (QList<int>{49, 61, 76, 88}));
    Midi::Conversion c61 = convertBytes(bytes, 61);
    CHECK(c61.folded == 5 && c61.timing.value("keys").isUndefined());
    SheetPlan::Prepared p = SheetPlan::prepare(c61.text, c61.timing, 0);
    QVector<int> sounds;
    for (const auto& e : p.played.events) for (const auto& st : e.steps) for (int k = 0; k < st.keys.size(); ++k) sounds << Notation::midiOf(st, k);
    CHECK(sounds == (QVector<int>{45, 42, 88, 96, 86}));
    Midi::Conversion c88 = convertBytes(bytes, 88);
    CHECK(c88.folded == 1 && c88.timing.value("keys").toInt() == 88 && c88.text == c61.text);
    CHECK(c88.warnings.join(' ').contains("88 Keys"));
    p = SheetPlan::prepare(c88.text, c88.timing, 0);
    sounds.clear();
    for (const auto& e : p.played.events) for (const auto& st : e.steps) for (int k = 0; k < st.keys.size(); ++k) sounds << Notation::midiOf(st, k);
    CHECK(sounds == (QVector<int>{21, 30, 100, 108, 98}));
    CHECK(convertBytes(bytes, 88, false).dropped == 1 && convertBytes(bytes, 61, false).dropped == 5);
    Midi::Conversion c49 = convertBytes(bytes, 49);
    for (const QChar ch : c49.text) if (Notation::pitchOf(ch) >= 0) CHECK(Notation::pitchOf(ch) + 36 <= 84);
    CHECK(Notation::foldMidi(110, 21, 108) == 98 && Notation::foldMidi(10, 21, 108) == 22 && Notation::midiName(21) == "A0");

    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    auto& md = MidiDevices::instance();
    QString err;
    auto& store = SheetStore::instance();
    const QString id = store.create("88 keys test", c88.text, &err);
    CHECK(store.setTiming(id, c88.timing));
    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setVelocity(QJsonObject{});
    md.connectOutput("Test Synth");
    auto playAll = [&] {
        fake->clear();
        sender.sent.clear();
        ap.setMode(Autoplayer::Mode::Manual);
        CHECK(ap.loadSheet(id, &err));
        CHECK(ap.start(&err));
        for (int i = 0; i < 5; ++i) { ap.advance(); wait(60); }
        wait(150);
        ap.stop();
        wait(50);
        return notesOn(fake->messages());
    };
    prefs.setFullKeyboard(true);
    CHECK(onDisk("midi/keys88").toBool());
    CHECK(playAll() == (QVector<int>{21, 30, 100, 108, 98}));
    const QStringList keys88 = sender.sent;
    CHECK(allEnded(fake->messages()));
    prefs.setFullKeyboard(false);
    CHECK(playAll() == (QVector<int>{45, 42, 88, 96, 86}));
    CHECK(sender.sent == keys88);
    const QString tid = store.create("88 keys text", "t [yu] o", &err);
    prefs.setFullKeyboard(true);
    fake->clear();
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.loadSheet(tid, &err) && ap.start(&err));
    for (int i = 0; i < 3; ++i) { ap.advance(); wait(60); }
    wait(150);
    ap.stop();
    CHECK(notesOn(fake->messages()) == (QVector<int>{60, 62, 64, 67}));
    CHECK(velocityOf(fake->messages().value(0)) == 100);
    fake->clear();
    CHECK(ap.loadSheet(id, &err) && ap.start(&err));
    ap.advance();
    wait(120);
    ap.stop();
    CHECK(!fake->messages().isEmpty() && velocityOf(fake->messages()[0]) == 80);
    Velocity::Settings soft;
    soft.mode = Velocity::Mode::Constant;
    soft.constant = 33;
    prefs.setVelocity(soft.toJson());
    fake->clear();
    CHECK(ap.start(&err));
    ap.advance();
    wait(120);
    ap.stop();
    CHECK(!fake->messages().isEmpty() && velocityOf(fake->messages()[0]) == 33);
    prefs.setVelocity(QJsonObject{});
    prefs.setFullKeyboard(false);

    section("88 Keys on one sheet: saved with the sheet, followed by playback and the MIDI output");
    CHECK(ap.loadSheet(tid, &err) && !ap.fullKeyboard());
    CHECK(store.setKeys88(id, true) && store.find(id)->keys88 && !store.find(tid)->keys88);
    store.reload();
    CHECK(store.find(id) && store.find(id)->keys88 && store.find(tid) && !store.find(tid)->keys88);
    CHECK(SheetStore::toShhhJson(*store.find(id)).contains("\"keys88\": true") && !SheetStore::toShhhJson(*store.find(tid)).contains("keys88"));
    CHECK(!ap.fullKeyboard() && !prefs.fullKeyboard());
    CHECK(playAll() == (QVector<int>{21, 30, 100, 108, 98}));
    CHECK(ap.fullKeyboard() && !prefs.fullKeyboard() && sender.sent == keys88);
    {
        int plans = 0;
        QObject ctx;
        QObject::connect(&ap, &Autoplayer::planChanged, &ctx, [&] { ++plans; });
        CHECK(store.setKeys88(id, false));
        CHECK(plans >= 1 && !ap.fullKeyboard());
    }
    CHECK(playAll() == (QVector<int>{45, 42, 88, 96, 86}));
    CHECK(ap.loadSheet(tid, &err) && !ap.fullKeyboard());
    store.remove(id);
    store.remove(tid);
}

static void testMidiTracks() {
    section("MIDI tracks: unchecked, its notes don't play or sound; checked, back without importing again");
    const QByteArray bytes = midiFile({noteTrack({{60, 0}, {62, 960}}, 240, "Right"), noteTrack({{48, 480}, {50, 960}}, 240, "Left", 60)});
    Midi::Conversion c = convertBytes(bytes, 61);
    const QJsonArray list = c.timing.value("trackList").toArray();
    CHECK(list.size() == 2 && list[0].toObject().value("n").toString() == "Right" && list[1].toObject().value("n").toString() == "Left");
    const int right = list[0].toObject().value("i").toInt(), left = list[1].toObject().value("i").toInt();
    const Timing::SourceTiming src = Timing::sourceFor(c.timing, c.text, int(Notation::parse(c.text).events.size()));
    CHECK(src.valid && src.tracks.size() == 2 && src.keyTrack.size() == src.onsetUs.size());
    SheetPlan::Prepared all = SheetPlan::prepare(c.text, c.timing, 0);
    CHECK(all.muted == 0 && all.played.noteCount == 4 && SheetPlan::mutedTracks(c.timing).isEmpty());
    const QJsonObject offLeft = SheetPlan::withMutedTracks(c.timing, {left});
    CHECK(SheetPlan::mutedTracks(offLeft) == QSet<int>{left} && offLeft.value("events") == c.timing.value("events"));
    SheetPlan::Prepared some = SheetPlan::prepare(c.text, offLeft, 0);
    QString playedKeys;
    for (const auto& e : some.played.events) for (const auto& st : e.steps) playedKeys += st.keys;
    CHECK(some.muted == 2 && some.played.noteCount == 2 && playedKeys == "ty");
    CHECK(some.display.count(QChar(Notation::kOutOfRange)) == 2 && some.display.size() == c.text.size());
    CHECK(SheetPlan::withMutedTracks(offLeft, {}).value("muted").isUndefined());
    auto& ap = Autoplayer::instance();
    auto& store = SheetStore::instance();
    QString err;
    const QString id = store.create("Tracks test", c.text, &err);
    CHECK(store.setTiming(id, c.timing));
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.loadSheet(id, &err));
    const int total = ap.total();
    CHECK(total == 3);
    CHECK(store.setTiming(id, SheetPlan::withMutedTracks(c.timing, {left})));
    wait(50);
    CHECK_EQ(ap.total(), 2);
    CHECK(store.setTiming(id, SheetPlan::withMutedTracks(c.timing, {right})));
    wait(50);
    CHECK_EQ(ap.total(), 2);
    CHECK(store.setTiming(id, SheetPlan::withMutedTracks(c.timing, {})));
    wait(50);
    CHECK_EQ(ap.total(), total);
    {
        MainWindow window;
        window.askRecover = [](const RecoveryDraft&) { return 1; };
        window.resize(1440, 960);
        window.show();
        window.go("autoplayer", false);
        wait(120);
        auto* panel = window.findChild<QWidget*>("midiTracks");
        auto toggle = [&](int track) { return window.findChild<CheckBox*>(QStringLiteral("midiTrackOn-%1").arg(track)); };
        CHECK(panel && toggle(right) && toggle(left) && toggle(right)->isChecked() && toggle(left)->isChecked());
        CHECK(toggle(right) && toggle(right)->text() == "Right" && toggle(right)->detail() == "2 notes");
        CHECK(panel && window.findChild<QWidget*>("sessionMidiTracksGroup") && window.findChild<QWidget*>("sessionMidiTracksGroup")->isAncestorOf(panel));
        CHECK(panel && window.findChild<QWidget*>("sessionTabMidi")->isAncestorOf(panel));
        if (panel && toggle(right) && toggle(left)) {
            if (auto* tabs = window.findChild<TabBar*>("sessionTabs")) { tabs->setIndex(2); wait(200); }
            CHECK(panel->isVisible() && !window.findChild<QLabel*>("midiTracksNote")->isVisible());
            shootWidget(panel, "midi_tracks");
            toggle(left)->click();
            wait(60);
            CHECK(!toggle(left)->isChecked() && SheetPlan::mutedTracks(store.find(id) ? store.find(id)->timing : QJsonObject{}) == QSet<int>{left});
            CHECK_EQ(ap.total(), 2);
            toggle(right)->click();
            wait(60);
            CHECK(toggle(right)->isChecked() && SheetPlan::mutedTracks(store.find(id)->timing) == QSet<int>{left});
            toggle(left)->click();
            wait(60);
            CHECK(toggle(left)->isChecked() && SheetPlan::mutedTracks(store.find(id)->timing).isEmpty() && ap.total() == total);
        }
        const QString tid = store.create("No tracks", "t y", &err);
        CHECK(ap.loadSheet(tid, &err));
        wait(80);
        CHECK(panel && !toggle(right) && !toggle(left));
        CHECK(window.findChild<QLabel*>("midiTracksNote") && window.findChild<QLabel*>("midiTracksNote")->isVisible());
        store.remove(tid);
    }
    store.remove(id);
}

static void testMidiInput(FakeMidi* fake) {
    section("Bridge MIDI to QWERTY: a MIDI keyboard presses QWERTY keys in any mode, chords and releases, Natural follows, nothing folded or left down");
    auto& md = MidiDevices::instance();
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& sender = KeySender::instance();
    auto& store = SheetStore::instance();
    QString err;
    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setNaturalMode(NaturalMode{});
    md.connectOutput("Test Synth");
    md.connectInput("Test Keyboard");
    CHECK(md.inputStatus() == MidiDevices::Status::Connected);
    QVector<int> outside;
    auto watch = QObject::connect(&md, &MidiDevices::outsideBridge, &md, [&outside](int note) { outside << note; });
    const QString id = store.create("MIDI input test", "t [yu] i o", &err);
    ap.setMode(Autoplayer::Mode::Natural);
    CHECK(ap.loadSheet(id, &err) && ap.start(&err));
    wait(150);
    md.setInputToKeys(false);
    wait(50);
    fake->clear();
    sender.sent.clear();
    fake->play(60, 70, true);
    wait(150);
    fake->play(60, 0, false);
    wait(50);
    CHECK(ap.position() == 0 && sender.sent.isEmpty() && fake->messages().isEmpty());
    md.setInputToKeys(true);
    CHECK(md.inputToKeys() && md.keysOff() && onDisk("midi/bridge").toBool());
    wait(50);
    fake->clear();
    sender.sent.clear();
    fake->play(60, 70, true);
    CHECK(waitUntil([&] { return ap.position() == 1; }, 1000));
    CHECK(sender.sent.join("").contains('t') && countOn(fake->messages(), 60) == 1 && velocityOf(fake->messages()[0]) == 70);
    CHECK(sender.keysDown() == 1);
    fake->play(60, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    CHECK(countOff(fake->messages(), 60) == 1);
    fake->play(62, 80, true);
    fake->play(64, 80, true);
    CHECK(waitUntil([&] { return ap.position() == 2; }, 1500));
    CHECK(sender.keysDown() == 2);
    fake->play(62, 0, false);
    fake->play(64, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    fake->play(66, 80, true);
    wait(150);
    CHECK_EQ(ap.position(), 2);
    fake->play(66, 0, false);
    wait(100);
    fake->play(65, 80, true);
    CHECK(waitUntil([&] { return ap.position() == 3; }, 1500));
    CHECK(sender.keysDown() == 1);
    md.disconnectInput();
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    CHECK(allEnded(fake->messages()));
    md.connectInput("Test Keyboard");
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.loadSheet(id, &err) && ap.start(&err));
    wait(100);
    fake->clear();
    sender.sent.clear();
    fake->play(60, 80, true);
    CHECK(waitUntil([&] { return sender.keysDown() == 1 && sender.sent.join("").contains('t'); }, 1000));
    CHECK(countOn(fake->messages(), 60) == 1);
    fake->play(60, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    wait(100);
    CHECK(ap.position() == 0 && ap.inSession());
    ap.stop();
    ap.setMode(Autoplayer::Mode::Automatic);
    wait(50);
    fake->clear();
    sender.sent.clear();
    fake->play(64, 80, true);
    fake->play(67, 80, true);
    CHECK(waitUntil([&] { return sender.keysDown() == 2; }, 1000));
    CHECK(!ap.inSession() && ap.position() == 0);
    fake->play(64, 0, false);
    fake->play(67, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    CHECK(allEnded(fake->messages()) && !ap.inSession());
    ap.setMode(Autoplayer::Mode::Natural);
    CHECK(ap.loadSheet(id, &err) && ap.start(&err));
    wait(120);
    fake->play(60, 80, true);
    CHECK(waitUntil([&] { return sender.keysDown() == 1; }, 1000));
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    fake->play(60, 0, false);
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    wait(50);
    fake->play(62, 80, true);
    CHECK(waitUntil([&] { return sender.keysDown() == 1; }, 1000));
    const int keepTranspose = prefs.transpose();
    prefs.setTranspose(keepTranspose + 1);
    prefs.setTranspose(keepTranspose);
    wait(120);
    CHECK_EQ(sender.keysDown(), 1);
    fake->play(62, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    ap.setMode(Autoplayer::Mode::Natural);
    CHECK(!ap.inSession());
    wait(80);
    fake->clear();
    sender.sent.clear();
    auto dump = [&] {
        QStringList m;
        for (quint32 x : fake->messages()) m << QString::number(x, 16);
        std::printf("    sent [%s] midi [%s] down %d\n", qPrintable(sender.sent.join(' ')), qPrintable(m.join(' ')), sender.keysDown());
    };
    fake->play(67, 90, true);
    const bool pressedO = waitUntil([&] { return sender.keysDown() == 1 && sender.sent.join("").contains('o') && countOn(fake->messages(), 67) == 1; }, 1000);
    CHECK(pressedO && velocityOf(fake->messages().value(0)) == 90);
    if (!pressedO) dump();
    CHECK(!ap.inSession() && ap.position() == 0);
    fake->play(67, 64, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    CHECK(countOff(fake->messages(), 67) == 1);
    fake->play(60, 80, true);
    fake->play(64, 80, true);
    fake->play(67, 80, true);
    CHECK(waitUntil([&] { return sender.keysDown() == 3; }, 1000));
    fake->play(64, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 2; }, 1000));
    fake->play(60, 0, false);
    fake->play(67, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    CHECK(allEnded(fake->messages()));
    fake->clear();
    sender.sent.clear();
    fake->play(MidiDevices::kBridgeLowest, 80, true);
    fake->play(MidiDevices::kBridgeHighest, 80, true);
    const bool edges = waitUntil([&] { return sender.keysDown() == 2 && sender.sent.join("").contains('1') && sender.sent.join("").contains('m'); }, 1000);
    CHECK(edges);
    if (!edges) dump();
    fake->play(MidiDevices::kBridgeLowest, 0, false);
    fake->play(MidiDevices::kBridgeHighest, 0, false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    for (const bool full : {false, true}) {
        prefs.setFullKeyboard(full);
        wait(50);
        fake->clear();
        sender.sent.clear();
        outside.clear();
        fake->play(108, 80, true);
        fake->play(MidiDevices::kBridgeLowest - 1, 80, true);
        CHECK(waitUntil([&] { return outside.size() == 2; }, 1000));
        wait(80);
        CHECK(outside == (QVector<int>{108, MidiDevices::kBridgeLowest - 1}) && sender.sent.isEmpty() && sender.keysDown() == 0 && fake->messages().isEmpty());
        fake->play(108, 0, false);
        fake->play(MidiDevices::kBridgeLowest - 1, 0, false);
        wait(50);
        CHECK(sender.keysDown() == 0 && fake->messages().isEmpty());
    }
    prefs.setFullKeyboard(false);
    fake->play(60, 80, true);
    fake->play(64, 80, true);
    CHECK(waitUntil([&] { return sender.keysDown() == 2; }, 1000));
    md.disconnectInput();
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    CHECK(allEnded(fake->messages()));
    md.connectInput("Test Keyboard");
    fake->play(60, 80, true);
    CHECK(waitUntil([&] { return sender.keysDown() == 1; }, 1000));
    md.setInputToKeys(false);
    CHECK(waitUntil([&] { return sender.keysDown() == 0; }, 1000));
    CHECK(!onDisk("midi/bridge").toBool());
    fake->play(60, 0, false);
    md.disconnectInput();
    QObject::disconnect(watch);
    store.remove(id);
}

static void testUpdateCheck() {
    section("Update check: GitHub's latest release against this version, never holding anything up, never downloading");
    using namespace Updates;
    CHECK(compareVersions("0.5.0", "0.5.0") == 0 && compareVersions("v0.5.1", "0.5.0") == 1 && compareVersions("0.10.0", "0.9.9") == 1);
    CHECK(compareVersions("1.0", "1.0.0") == 0 && compareVersions("1.0.0-beta", "1.0.0") == -1 && compareVersions("0.4.9", "0.5.0") == -1);
    CHECK(compareVersions("1.0.0+build.5", "1.0.0") == 0 && compareVersions("V2", "1.9") == 1);
    CHECK(compareVersions("v0.9.25", "0.9.3") == 1 && compareVersions("0.9.25", "0.8.3") == 1 && compareVersions("0.9.4", "0.9.25") == -1);
    const QString current = QStringLiteral(SHHH_VERSION);
    auto answer = [](const QString& tag, const QString& url, bool draft = false, bool pre = false) {
        return QJsonDocument(QJsonObject{{"tag_name", tag}, {"name", "shhh " + tag}, {"html_url", url}, {"draft", draft}, {"prerelease", pre},
                                         {"body", "## Features\n- Something new"}, {"published_at", "2027-01-15T10:00:00Z"}})
            .toJson();
    };
    const QString page = projectPage() + "/releases/tag/v99.0.0";
    Result r = interpret(200, answer("v99.0.0", page), current);
    CHECK(r.kind == Result::Newer && r.release.version == "99.0.0" && r.release.url == page && r.release.notes.contains("Something new"));
    CHECK(r.release.published.isValid() && r.release.name == "shhh v99.0.0");
    CHECK(interpret(200, answer("v" + current, page), current).kind == Result::Current);
    CHECK(interpret(200, answer("v0.0.1", page), current).kind == Result::Current);
    CHECK(interpret(200, answer("v99.0.0", page, true), current).kind == Result::NoRelease);
    CHECK(interpret(200, answer("v99.0.0", page, false, true), current).kind == Result::NoRelease);
    CHECK(interpret(200, answer("v99.0.0", "https://example.com/x"), current).release.url == releasesPage());
    CHECK(interpret(200, answer("v99.0.0", "https://github.com/someone/else/releases"), current).release.url == releasesPage());
    CHECK(interpret(404, {}, current).kind == Result::NoRelease);
    r = interpret(0, {}, current);
    CHECK(r.kind == Result::Failed && !r.error.isEmpty());
    CHECK(interpret(403, {}, current).error.contains("wait") && interpret(500, {}, current).kind == Result::Failed);
    CHECK(interpret(200, "not json", current).kind == Result::Failed && interpret(200, "{}", current).kind == Result::Failed);
    const auto was = fetch;
    static std::atomic<int> asked{0};
    static QString askedHost, askedPath;
    asked = 0;
    fetch = [](const Http::Request& q) {
        askedHost = q.host;
        askedPath = q.pathAndQuery;
        ++asked;
        QThread::msleep(400);
        Http::Response r;
        r.status = 200;
        r.body = QJsonDocument(QJsonObject{{"tag_name", "v99.0.0"}, {"html_url", projectPage() + "/releases/tag/v99.0.0"}}).toJson();
        return r;
    };
    QObject context;
    bool got = false;
    Result result;
    QElapsedTimer t;
    t.start();
    check(&context, [&](const Result& res) { got = true; result = res; CHECK(QThread::currentThread() == qApp->thread()); });
    CHECK(t.elapsed() < 150 && !got);
    CHECK(waitUntil([&] { return got; }, 3000));
    CHECK(result.kind == Result::Newer && result.release.version == "99.0.0");
    CHECK(askedHost == "api.github.com" && askedPath == "/repos/woahwoahwoahwoahwoahwoah/shhh/releases/latest" && asked == 1);
    {
        auto* gone = new QObject;
        bool called = false;
        check(gone, [&called](const Result&) { called = true; });
        delete gone;
        CHECK(waitUntil([&] { return asked == 2; }, 1000));
        wait(700);
        CHECK(!called);
    }
    fetch = [](const Http::Request&) { return Http::Response(); };
    got = false;
    check(&context, [&](const Result& res) { got = true; result = res; });
    CHECK(waitUntil([&] { return got; }, 2000) && result.kind == Result::Failed && !result.error.isEmpty());
    fetch = was;
    QFile::remove(QDir(Paths::sub("updates")).filePath("latest.json"));
    CHECK(Preferences::instance().checkUpdates());
    Preferences::instance().setCheckUpdates(false);
    CHECK(!onDisk("updates/check").toBool());
    Preferences::instance().setCheckUpdates(true);
}

static void testAboutAndOnboarding() {
    section("About shhh (About, How to Use, What's New), which opens by itself for a new user");
    const QStringList cats = Guide::categories();
    CHECK(cats == (QStringList{"Getting Started", "Playback", "Session Configuration", "Sheet Management", "Transcription",
                               "Floaters and Visualizers", "Advanced Features"}));
    QHash<QString, int> perCategory;
    QSet<QString> titles;
    bool wellFormed = true;
    QString everything;
    for (const Guide::Topic& t : Guide::topics()) {
        ++perCategory[t.category];
        wellFormed &= cats.contains(t.category) && !t.title.isEmpty() && (t.body.startsWith("<p>") || t.body.startsWith("<ul>")) && !titles.contains(t.title);
        titles.insert(t.title);
        everything += t.title + ' ' + t.body + ' ';
    }
    CHECK(wellFormed);
    for (const QString& c : cats) CHECK(perCategory.value(c) >= 4);
    for (const Guide::Release& r : Guide::changelog()) everything += (r.features + r.improvements + r.design + r.fixes + r.stability).join(' ') + ' ' + r.title;
    static const QRegularExpression british(QStringLiteral("colour|practise|analys(e|ed|es|ing)\\b|licence|centre|behaviour|favourite|cancelled|organis(e|ed|es|ing)\\b|recognis(e|ed|es|ing)\\b"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression steps(QStringLiteral("\\bsteps?\\b"), QRegularExpression::CaseInsensitiveOption);
    CHECK(!british.match(everything).hasMatch() && !steps.match(everything).hasMatch());
    for (const char* want : {"velocity", "sustain", "No Doubles", "88 Keys", "tracks", "MIDI input", "virtual", "Load", "floater", "Piano Visualizer",
                             "Recorder", "Partial", "Note Configuration", "Audio Reader", "PDF Transcriber", "Synthesia", "Sheet Library", "update",
                             "Bridge MIDI to QWERTY", "QWERTY", "Keep MIDI Playing", "Smart Transpose", "octave marks", "Playing speed", "F1", "MIDI tab",
                             "Theme Editor", "Velocity curve", "Add source", "Fix in Sheets", "Import MIDI", "Session box", "current sheet"})
        CHECK(!Guide::search(QString::fromLatin1(want)).isEmpty());
    {
        QString topicsText;
        for (const Guide::Topic& t : Guide::topics()) topicsText += t.title + QLatin1Char(' ') + t.body + QLatin1Char(' ');
        for (const char* gone : {"Advanced MIDI", "MIDI to Keys", "MIDI and Keys", "Keep playing when", "Essentials", "Add pack", "Output mode"})
            CHECK(!topicsText.contains(QString::fromLatin1(gone), Qt::CaseInsensitive));
    }
    CHECK(Guide::search("Bridge MIDI to QWERTY Natural").size() >= 1 && Guide::search("88 Keys Details").size() >= 1
          && Guide::search("F1 stops").size() >= 1 && Guide::search("Glass theme restart").size() >= 1);
    CHECK(Guide::search("zzqqxx").isEmpty() && Guide::search("sustain cutoff").size() >= 1);
    CHECK(Guide::changelog().size() >= 2 && Guide::changelog().first().version == "0.9.25" && Guide::changelog().at(1).version == "0.8.3" && !Guide::search("Space pedal").isEmpty());
    CHECK(!Guide::changelog().isEmpty() && Guide::changelog().first().version == SHHH_VERSION);
    CHECK(!Guide::changelog().first().features.isEmpty() && !Guide::changelog().first().improvements.isEmpty() && !Guide::changelog().first().fixes.isEmpty()
          && !Guide::changelog().first().design.isEmpty() && !Guide::changelog().first().stability.isEmpty());
    {
        QFile md(QStringLiteral(SHHH_SOURCE_DIR "/update.md"));
        CHECK(md.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(md.readAll());
        const Guide::Release r = Guide::changelog().first();
        bool all = true;
        for (const QString& item : r.features + r.improvements + r.design + r.fixes + r.stability) all &= text.contains(QStringLiteral("- ") + item);
        CHECK(all && text.contains("## New Features") && text.contains("## Improvements") && text.contains("## UI/UX Changes") && text.contains("## Bug Fixes")
              && text.contains("## Performance and Stability"));
    }
    {
        AboutDialog about(AboutDialog::WhatsNew);
        about.show();
        wait(120);
        auto* tabs = about.findChild<TabBar*>("aboutTabs");
        auto* pages = about.findChild<QStackedWidget*>("aboutPages");
        CHECK(tabs && tabs->count() == 3 && tabs->tabText(0) == "About" && tabs->tabText(1) == "How to Use" && tabs->tabText(2) == "What's New");
        CHECK(pages && pages->currentIndex() == 2 && tabs->index() == 2);
        auto* news = about.findChild<QTextBrowser*>("whatsNewText");
        CHECK(news && news->toPlainText().contains(SHHH_VERSION) && news->toPlainText().contains("New Features")
              && news->toPlainText().contains("Improvements") && news->toPlainText().contains("UI/UX Changes") && news->toPlainText().contains("Bug Fixes")
              && news->toPlainText().contains("Performance and Stability"));
        shootWidget(&about, "about_whatsnew");
        tabs->setIndex(0);
        wait(60);
        CHECK(pages->currentIndex() == 0);
        auto* text = about.findChild<QTextBrowser*>("aboutText");
        const QString a = text ? text->toPlainText() : QString();
        CHECK(a.contains(Updates::projectPage()) && a.contains("Qt 6") && a.contains("Audiveris") && a.contains("Basic Pitch") && a.contains("ONNX Runtime")
              && a.contains("video2midi") && a.contains("GNU GPL"));
        CHECK(about.findChild<QLabel*>("aboutVersion")->text().contains(SHHH_VERSION));
        CHECK(about.findChild<LogoMark*>() != nullptr);
        CHECK(about.findChild<Button*>("aboutCheck") && about.findChild<Button*>("aboutGitHub"));
        Updates::Result newer;
        newer.kind = Updates::Result::Newer;
        newer.release.version = "99.0.0";
        newer.release.url = Updates::projectPage() + "/releases/tag/v99.0.0";
        Updater::instance().take(newer);
        shootWidget(&about, "about_about");
        about.showSection(AboutDialog::HowToUse);
        wait(60);
        auto* search = about.findChild<QLineEdit*>("helpSearch");
        auto* list = about.findChild<QListWidget*>("helpCategories");
        auto* guide = about.findChild<QTextBrowser*>("helpText");
        CHECK(search && list && guide && list->count() == 7 && pages->currentIndex() == 1);
        CHECK(guide->toPlainText().startsWith("Getting Started"));
        list->setCurrentRow(2);
        wait(30);
        CHECK(guide->toPlainText().startsWith("Session Configuration") && guide->toPlainText().contains("Simulate Sustain"));
        shootWidget(&about, "about_guide");
        search->setText("velocity");
        wait(30);
        CHECK(guide->toPlainText().contains("topic") && guide->toPlainText().contains("velocity", Qt::CaseInsensitive));
        search->setText("zzqqxx");
        wait(30);
        CHECK(guide->toPlainText().startsWith("Nothing"));
        list->setCurrentRow(4);
        wait(30);
        CHECK(search->text().isEmpty() && guide->toPlainText().startsWith("Transcription"));
    }
    {
        AboutDialog about(AboutDialog::About);
        about.show();
        wait(60);
        CHECK(about.findChild<QLabel*>("aboutUpdate")->text().contains("99.0.0 is out") && about.findChild<Button*>("aboutCheck")->text() == "Update…");
        Updater::instance().take(Updates::Result{Updates::Result::Current, {}, {}});
        CHECK(about.findChild<QLabel*>("aboutUpdate")->text().contains("is the latest release") && about.findChild<Button*>("aboutCheck")->text() == "Check for updates");
    }
    auto& prefs = Preferences::instance();
    prefs.setOnboarded(false);
    CHECK(!onDisk("onboarding/done").toBool());
    int opened = 0;
    auto expectAbout = [&](QWidget* m) {
        auto* about = qobject_cast<AboutDialog*>(m);
        if (!about) return false;
        ++opened;
        auto* tabs = about->findChild<TabBar*>("aboutTabs");
        CHECK(tabs && tabs->index() == 0 && !about->findChild<QWidget*>("aboutTour"));
        about->accept();
        return true;
    };
    answerModal(expectAbout);
    AboutDialog::showToNewUser(nullptr);
    CHECK(opened == 1 && prefs.onboarded() && onDisk("onboarding/done").toBool());
    AboutDialog::showToNewUser(nullptr);
    CHECK(opened == 1);
}

static void testMidiScreens(FakeMidi* fake) {
    section("The screens: the MIDI tab (devices on top, one state with Settings), its modes and settings, velocity, the renames");
    (void)fake;
    auto& md = MidiDevices::instance();
    auto& prefs = Preferences::instance();
    md.disconnectInput();
    md.disconnectOutput();
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 960);
    window.show();
    wait(100);
    window.go("autoplayer", false);
    wait(120);
    auto* tabs = window.findChild<TabBar*>("sessionTabs");
    CHECK(tabs != nullptr);
    if (tabs) { tabs->setIndex(0); wait(200); }
    auto* noteConfig = window.findChild<QLabel*>("autoplayerTimingLabel");
    CHECK(noteConfig && noteConfig->text() == "Note Configuration");
    auto* noDoubles = window.findChild<Toggle*>("noDoubles");
    CHECK(noDoubles && !noDoubles->isChecked());
    if (noDoubles) {
        noDoubles->click();
        CHECK(prefs.noDoubles() && onDisk("playback/noDoubles").toBool());
        noDoubles->click();
        CHECK(!prefs.noDoubles());
    }
    if (tabs) { tabs->setIndex(2); wait(200); }
    auto* sessionOut = window.findChild<Dropdown*>("sessionMidiOutput");
    auto* sessionConnect = window.findChild<Button*>("sessionMidiOutputConnect");
    auto* sessionState = window.findChild<Tag*>("sessionMidiOutputState");
    auto* sessionIn = window.findChild<Dropdown*>("sessionMidiInput");
    auto* settingsOut = window.findChild<Dropdown*>("settingsMidiOutput");
    auto* settingsConnect = window.findChild<Button*>("settingsMidiOutputConnect");
    auto* settingsState = window.findChild<Tag*>("settingsMidiOutputState");
    auto* settingsInState = window.findChild<Tag*>("settingsMidiInputState");
    CHECK(sessionOut && sessionConnect && sessionState && sessionIn && settingsOut && settingsConnect && settingsState && settingsInState);
    CHECK(window.findChild<QWidget*>("sessionTabMidi")->isAncestorOf(sessionOut));
    {
        auto* devices = window.findChild<QWidget*>("sessionMidiDevicesGroup");
        CHECK(devices && devices->isAncestorOf(sessionOut) && devices->isAncestorOf(sessionIn) && devices->isVisible());
        int lowest = INT_MAX;
        CHECK(!window.findChild<QWidget*>("sessionMidiAdvancedGroup"));
        for (const char* g : {"sessionMidiPlaybackGroup", "sessionMidiTracksGroup"}) {
            auto* w = window.findChild<QWidget*>(g);
            CHECK(w && window.findChild<QWidget*>("sessionTabMidi")->isAncestorOf(w));
            if (w) lowest = std::min(lowest, w->mapTo(&window, QPoint(0, 0)).y());
        }
        CHECK(devices && devices->mapTo(&window, QPoint(0, 0)).y() < lowest);
        auto* inLine = window.findChild<QWidget*>("sessionMidiInputState");
        auto* outLine = window.findChild<QWidget*>("sessionMidiOutputState");
        CHECK(inLine && outLine && inLine->mapTo(&window, QPoint(0, 0)).y() < outLine->mapTo(&window, QPoint(0, 0)).y());
    }
    {
        CHECK(!window.findChild<Dropdown*>("sessionMidiMode") && !window.findChild<Dropdown*>("settingsMidiMode"));
        auto* modeNote = window.findChild<QLabel*>("sessionMidiModeNote");
        CHECK(modeNote && modeNote->text().contains("no keys are pressed") == md.outputConnected() && modeNote->text().contains("No MIDI output") != md.outputConnected());
        auto* sessionBridge = window.findChild<QAbstractButton*>("sessionMidiBridge");
        auto* settingsBridge = window.findChild<QAbstractButton*>("settingsMidiBridge");
        CHECK(sessionBridge && settingsBridge && !sessionBridge->isChecked() && !md.inputToKeys());
        if (sessionBridge && settingsBridge) {
            auto* devices = window.findChild<QWidget*>("sessionMidiDevicesGroup");
            CHECK(devices && devices->isAncestorOf(sessionBridge));
            sessionBridge->click();
            wait(30);
            CHECK(md.inputToKeys() && settingsBridge->isChecked() && onDisk("midi/bridge").toBool());
            settingsBridge->click();
            wait(30);
            CHECK(!md.inputToKeys() && !sessionBridge->isChecked());
            md.setInputToKeys(true);
            wait(30);
            CHECK(sessionBridge->isChecked() && settingsBridge->isChecked());
            md.setInputToKeys(false);
            wait(30);
            CHECK(!sessionBridge->isChecked() && !settingsBridge->isChecked());
        }
        auto* keep = window.findChild<Toggle*>("keepMidiPlaying");
        auto* smart = window.findChild<Toggle*>("smartTranspose");
        CHECK(keep && keep->isChecked() && prefs.keepMidiPlaying() && smart && !smart->isChecked() && !prefs.smartTranspose());
        CHECK(smart && window.findChild<QWidget*>("sessionPitchGroup") && window.findChild<QWidget*>("sessionPitchGroup")->isAncestorOf(smart)
              && !window.findChild<QWidget*>("sessionTabMidi")->isAncestorOf(smart));
        if (keep && smart) {
            keep->click();
            CHECK(!prefs.keepMidiPlaying() && onDisk("midi/keepPlaying").isValid());
            keep->click();
            CHECK(prefs.keepMidiPlaying());
            smart->click();
            CHECK(prefs.smartTranspose() && onDisk("pitch/smartTranspose").toBool());
            smart->click();
            CHECK(!prefs.smartTranspose());
        }
        CHECK(!window.findChild<NumberField*>("midiOutputDelay") && !window.findChild<NumberField*>("midiInputMinVelocity")
              && !window.findChild<NumberField*>("midiInputGuard"));
        shootWidget(window.findChild<QWidget*>("sessionTabMidi"), "session_midi_tab");
    }
    if (sessionOut && settingsOut) {
        CHECK(sessionState->text() == "Not connected" && sessionConnect->text() == "Connect");
        sessionOut->setCurrent("Other Synth");
        sessionConnect->click();
        wait(30);
        CHECK(md.outputStatus() == MidiDevices::Status::Connected && md.outputName() == "Other Synth");
        CHECK(sessionState->text() == "Connected" && sessionConnect->text() == "Disconnect");
        CHECK(settingsState->text() == "Connected" && settingsOut->current() == "Other Synth" && settingsConnect->text() == "Disconnect");
        CHECK(settingsInState->text() == "Not connected");
        shootWidget(window.findChild<QWidget*>("sessionMidi"), "midi_session");
        settingsOut->setCurrent("Test Synth");
        wait(30);
        CHECK(md.outputName() == "Test Synth" && sessionOut->current() == "Test Synth");
        settingsConnect->click();
        wait(30);
        CHECK(md.outputStatus() == MidiDevices::Status::Off && sessionState->text() == "Not connected" && sessionConnect->text() == "Connect");
        auto* refresh = window.findChild<IconButton*>("sessionMidiRefresh");
        auto* virtualOuts = window.findChild<IconButton*>("settingsMidiVirtual");
        CHECK(refresh && virtualOuts && window.findChild<IconButton*>("settingsMidiRefresh") && window.findChild<IconButton*>("sessionMidiVirtual"));
        if (refresh && virtualOuts) {
            auto middle = [](QWidget* w) { return w->mapTo(w->window(), w->rect().center()).y(); };
            auto* inState = window.findChild<Tag*>("sessionMidiInputState");
            auto* sessionVirtual = window.findChild<IconButton*>("sessionMidiVirtual");
            CHECK(inState && sessionVirtual && refresh->isVisible() && sessionVirtual->isVisible() && middle(sessionState) > middle(inState) + 30);
            CHECK(std::abs(middle(refresh) - middle(inState)) <= 6 && std::abs(middle(sessionVirtual) - middle(sessionState)) <= 6);
            {
                QMutexLocker l(&fake->lock);
                fake->outs << "Late Synth";
            }
            refresh->click();
            wait(30);
            CHECK(md.outputs().contains("Late Synth") && sessionOut->options().contains("Late Synth") && settingsOut->options().contains("Late Synth"));
            {
                QMutexLocker l(&fake->lock);
                fake->outs.removeAll("Late Synth");
                fake->drv.clear();
            }
            bool seen = false, saysSo = false, offers = false, cantCreate = false;
            QTimer::singleShot(150, [&] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget()); d && d->objectName() == "virtualMidi") {
                    seen = true;
                    auto* note = d->findChild<QLabel*>("virtualMidiDriver");
                    auto* get = d->findChild<Button*>("virtualMidiGetDriver");
                    auto* create = d->findChild<Button*>("virtualMidiCreate");
                    saysSo = note && note->text().contains("loopMIDI") && note->text().contains("never installs");
                    offers = get && get->isVisible();
                    cantCreate = create && !create->isEnabled();
                    shootWidget(d, "midi_virtual_no_driver");
                    d->reject();
                }
            });
            virtualOuts->click();
            CHECK(seen && saysSo && offers && cantCreate);
            {
                QMutexLocker l(&fake->lock);
                fake->drv = QStringLiteral("1.3.0.43");
            }
            md.refresh();
            wait(30);
        }
        md.connectOutput("Test Synth");
        {
            QMutexLocker l(&fake->lock);
            fake->outs.removeAll("Test Synth");
        }
        md.refresh();
        wait(30);
        CHECK(sessionState->text() == "Waiting for it" && settingsState->text() == "Waiting for it");
        CHECK(sessionOut->current().contains("not connected"));
        {
            QMutexLocker l(&fake->lock);
            fake->outs.prepend("Test Synth");
        }
        md.refresh();
        wait(30);
        CHECK(sessionState->text() == "Connected");
        md.disconnectOutput();
    }
    if (tabs) { tabs->setIndex(2); wait(200); }
    auto* mode = window.findChild<Dropdown*>("velocityMode");
    auto* sustain = window.findChild<Toggle*>("simulateSustain");
    auto* cutoff = window.findChild<SliderField*>("sustainCutoff");
    auto* full = window.findChild<Toggle*>("fullKeyboard");
    CHECK(mode && sustain && cutoff && full);
    if (mode && sustain && cutoff && full) {
        CHECK(window.findChild<QWidget*>("sessionTabMidi")->isAncestorOf(mode) && mode->currentIndex() == 0 && mode->options().size() == 6);
        CHECK(mode->current() == "From the sheet" && window.findChild<QWidget*>("velocityFallback") && window.findChild<QWidget*>("velocityFallback")->isVisible());
        CHECK(window.findChild<QWidget*>("sessionSustainGroup")->isAncestorOf(sustain) && window.findChild<QWidget*>("sessionTabSound")->isAncestorOf(sustain)
              && window.findChild<QWidget*>("sessionKeysGroup")->isAncestorOf(full)
              && !window.findChild<QWidget*>("sessionMidiPlaybackGroup")->isAncestorOf(full));
        bool oldWords = false;
        for (QLabel* l : window.findChild<QWidget*>("sessionTabMidi")->findChildren<QLabel*>())
            oldWords |= l->text().contains("Velocity is how hard") || l->text().contains("Use the sheet's velocities");
        CHECK(!oldWords);
        mode->setCurrent("Randomized", true);
        wait(30);
        CHECK(Velocity::current().mode == Velocity::Mode::Random);
        shootWidget(window.findChild<QWidget*>("sessionPages"), "session_sound_random");
        mode->setCurrent("Dynamic", true);
        wait(30);
        CHECK(Velocity::current().mode == Velocity::Mode::Dynamic && window.findChild<QWidget*>("velocityShape")->isVisible());
        shootWidget(window.findChild<QWidget*>("sessionPages"), "session_sound_dynamic");
        mode->setCurrent("Curve", true);
        wait(30);
        CHECK(Velocity::current().mode == Velocity::Mode::Curve && window.findChild<QWidget*>("velocityCurve"));
        shootWidget(window.findChild<QWidget*>("sessionPages"), "session_sound");
        mode->setCurrent("Constant", true);
        wait(30);
        CHECK(Velocity::current().mode == Velocity::Mode::Constant);
        mode->setCurrent("Playing speed", true);
        wait(30);
        CHECK(Velocity::current().mode == Velocity::Mode::Speed && md.speedVelocity.load());
        CHECK(window.findChild<QWidget*>("velocitySpeedMin") && window.findChild<QWidget*>("velocitySpeedMin")->isVisible());
        {
            CHECK(!window.findChild<Slider*>("velocitySensitivity") && !window.findChild<QWidget*>("sessionMidiAdvancedGroup"));
            VelocityPanel full(VelocityPanel::Part::Full);
            full.resize(420, 700);
            full.show();
            wait(40);
            auto* sens = full.findChild<Slider*>("full-velocitySensitivity");
            auto* reset = full.findChild<Button*>("full-velocitySpeedReset");
            CHECK(sens && sens->isVisible() && reset);
            if (sens && reset) {
                sens->setValue(90);
                emit sens->committed(90);
                wait(30);
                CHECK(Velocity::current().speedSensitivity == 90);
                reset->click();
                wait(30);
                CHECK(Velocity::current().speedSensitivity == Velocity::Settings{}.speedSensitivity && Velocity::current().mode == Velocity::Mode::Speed);
                auto* shown = full.findChild<QLabel*>("full-velocitySensitivityValue");
                CHECK(sens->value() == Velocity::Settings{}.speedSensitivity && shown
                      && shown->text() == QStringLiteral("%1%").arg(Velocity::Settings{}.speedSensitivity));
            }
            shootWidget(window.findChild<QWidget*>("sessionTabMidi"), "session_midi_speed");
        }
        mode->setCurrent("From the sheet", true);
        wait(30);
        CHECK(Velocity::current().mode == Velocity::Mode::Sheet && !md.speedVelocity.load());
        CHECK(window.findChild<QWidget*>("velocitySpeedMin") && !window.findChild<QWidget*>("velocitySpeedMin")->isVisible());
        auto* on = window.findChild<Toggle*>("velocityOn");
        auto* offText = window.findChild<QLabel*>("velocityOffText");
        CHECK(on && on->isVisible() && on->isChecked() && offText && !offText->isVisible());
        if (on && offText) {
            mode->setCurrent("Playing speed", true);
            wait(30);
            VelocityPanel full(VelocityPanel::Part::Full);
            full.resize(420, 700);
            full.show();
            wait(40);
            auto* fullOn = full.findChild<Toggle*>("full-velocityOn");
            auto* sens = full.findChild<Slider*>("full-velocitySensitivity");
            on->click();
            wait(200);
            CHECK(!Velocity::current().on && Velocity::current().mode == Velocity::Mode::Speed && !md.speedVelocity.load() && md.defaultVelocity.load() == 100);
            CHECK(!mode->isEnabled() && offText->isVisible() && !window.findChild<QWidget*>("velocityPages")->isVisible());
            CHECK(fullOn && !fullOn->isChecked() && sens && !sens->isVisible());
            shootWidget(window.findChild<QWidget*>("sessionTabMidi"), "session_velocity_off");
            shootWidget(&full, "velocity_full_off");
            if (fullOn) fullOn->click();
            wait(200);
            CHECK(Velocity::current().on && on->isChecked() && mode->isEnabled() && !offText->isVisible() && md.speedVelocity.load());
            CHECK(window.findChild<QWidget*>("velocitySpeedMin")->isVisible() && sens->isVisible());
            shootWidget(window.findChild<QWidget*>("sessionTabMidi"), "session_velocity_on");
        }
        mode->setCurrent("Constant", true);
        wait(30);
        sustain->click();
        CHECK(prefs.simulateSustain() && MidiDevices::instance().sustain.load());
        cutoff->setValue(25, true);
        CHECK(prefs.sustainCutoffMs() == 2500 && MidiDevices::instance().sustainCutoffMs.load() == 2500);
        sustain->click();
        CHECK(!prefs.simulateSustain() && !MidiDevices::instance().sustain.load());
        full->click();
        CHECK(prefs.fullKeyboard());
        full->click();
        CHECK(!prefs.fullKeyboard());
        prefs.setSustainCutoffMs(4000);
        prefs.setVelocity(QJsonObject{});
    }
    auto* updates = window.findChild<Toggle*>("checkUpdates");
    CHECK(updates && updates->isChecked() && window.findChild<Button*>("settingsAbout") && window.findChild<Button*>("settingsHowToUse"));
    int loads = 0, others = 0;
    for (Button* b : window.findChildren<Button*>())
        if (b->objectName().endsWith("Convert") && (b->objectName().startsWith("transcribe") || b->objectName().startsWith("audio") || b->objectName().startsWith("video")))
            (b->text() == "Load" ? loads : others)++;
    CHECK(loads == 3 && others == 0);
    auto* importKeys = window.findChild<Dropdown*>("midiDefaultKeys");
    CHECK(importKeys && importKeys->currentIndex() == 1);
    if (importKeys) {
        importKeys->setCurrent(importKeys->options().value(3));
        CHECK(Paths::settings().value("midi/keys").toInt() == 88);
        importKeys->setCurrent(importKeys->options().value(1));
        CHECK(Paths::settings().value("midi/keys").toInt() == 61);
    }
    CHECK(window.findChildren<Dropdown*>("importKeys").size() >= 3);
}

static void testSmartTransposeAndMarks(FakeMidi* fake) {
    section("Smart Transpose and octave marks: notes beyond the output's range by octaves, marked alike in every view");
    using Notation::outputNote;
    CHECK(outputNote(120, 96, true, true) == 108 && outputNote(120, 96, true, false) == 96);
    CHECK(outputNote(108, 96, true, true) == 108 && outputNote(108, 96, true, false) == 108 && outputNote(108, 96, false, true) == 96);
    CHECK(outputNote(100, 76, false, true) == 76 && outputNote(100, 76, false, false) == 76 && outputNote(-1, 60, true, true) == 60);
    CHECK(outputNote(10, 46, true, true) == 22 && outputNote(60, 60, false, true) == 60 && outputNote(30, 42, false, true) == 42);
    CHECK(Notation::octaveOffset(108, 96) == 1 && Notation::octaveOffset(72, 96) == -2 && Notation::octaveOffset(96, 96) == 0);
    {
        using namespace OctaveMarks;
        CHECK(label(1) == "+1" && label(-2) == QString::fromUtf8("(\u22122)") && label(0).isEmpty());
        const Context none{false, false, false}, smartOnly{false, false, true}, out61{true, false, true}, out88{true, true, true}, out88plain{true, true, false};
        CHECK(offset(120, 96, none) == 2 && offset(120, 96, smartOnly) == 0 && offset(120, 96, out61) == 0 && offset(120, 96, out88) == 1
              && offset(120, 96, out88plain) == 0);
        CHECK(offset(60, 60, out88) == 0 && offset(-1, 60, none) == 0 && offset(48, 60, none) == -1);
        const QString text = "t [um] m";
        const Notation::Sheet parsed = Notation::parse(text);
        const Notation::Sheet played = Notation::transpose(parsed, 24, nullptr, true, nullptr);
        const QString display = Notation::transposeText(text, parsed, 24, true);
        CHECK(display.size() == text.size() && display[4] == 'm' && display[7] == 'm');
        CHECK((inText(played, display, none) == QVector<QPair<int, int>>{{4, 2}, {7, 2}}));
        CHECK((inText(played, display, out88) == QVector<QPair<int, int>>{{4, 1}, {7, 1}}));
        CHECK(inText(played, display, out61).isEmpty() && inText(played, display, out88plain).isEmpty() && inText(played, display, smartOnly).isEmpty());
        CHECK((perKey(played.events[1], none) == QVector<int>{0, 2}) && offsetForPitch(played.events[2], 60, out88) == 1);
        CHECK(inText(parsed, text, none).isEmpty());
    }
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& md = MidiDevices::instance();
    auto& sender = KeySender::instance();
    auto& store = SheetStore::instance();
    QString err;
    sender.simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    md.connectOutput("Test Synth");
    CHECK(!prefs.smartTranspose());
    const QString id = store.create("Smart Transpose test", "t m", &err);
    prefs.setOctave(2);
    auto playBoth = [&] {
        fake->clear();
        sender.sent.clear();
        ap.setMode(Autoplayer::Mode::Manual);
        CHECK(ap.loadSheet(id, &err) && ap.start(&err));
        for (int i = 0; i < 2; ++i) { ap.advance(); wait(60); }
        wait(150);
        ap.stop();
        wait(40);
        return notesOn(fake->messages());
    };
    prefs.setFullKeyboard(true);
    prefs.setSmartTranspose(true);
    CHECK(playBoth() == (QVector<int>{84, 108}));
    const QStringList keys = sender.sent;
    prefs.setSmartTranspose(false);
    CHECK(playBoth() == (QVector<int>{84, 96}));
    CHECK(sender.sent == keys);
    prefs.setFullKeyboard(false);
    prefs.setSmartTranspose(true);
    CHECK(playBoth() == (QVector<int>{84, 96}));
    CHECK(sender.sent == keys);
    {
        prefs.setFullKeyboard(true);
        MainWindow window;
        window.askRecover = [](const RecoveryDraft&) { return 1; };
        window.resize(1440, 960);
        window.show();
        window.go("autoplayer", false);
        CHECK(ap.loadSheet(id, &err));
        wait(250);
        auto* full = window.findChild<SheetEditor*>("fullView");
        CHECK(full && full->octaveMarks().size() == 1 && full->octaveMarks().value(0).second == 1);
        md.disconnectOutput();
        wait(120);
        CHECK(full && full->octaveMarks().isEmpty());
        prefs.setSmartTranspose(false);
        wait(150);
        CHECK(full && full->octaveMarks().size() == 1 && full->octaveMarks().value(0).second == 2);
        prefs.setOctave(0);
        wait(150);
        CHECK(full && full->octaveMarks().isEmpty());
        md.connectOutput("Test Synth");
        prefs.setSmartTranspose(true);
        prefs.setOctave(2);
        wait(150);
        CHECK(full && full->octaveMarks().size() == 1 && full->octaveMarks().value(0).second == 1);
        CHECK(full && !full->toPlainText().contains('(') && !full->toPlainText().contains('+'));
        {
            FloaterWindow* fw = FloaterManager::instance().open("current-sheet");
            wait(250);
            auto* view = fw ? fw->findChild<CurrentSheetView*>("currentSheetView") : nullptr;
            CHECK(view && full);
            if (view && full) {
                QHash<int, int> want;
                for (const auto& [at, off] : full->octaveMarks()) want.insert(at, off);
                CHECK(!want.isEmpty() && view->text() == full->toPlainText() && view->octaveMarks() == want);
            }
            FloaterManager::instance().closeAll();
            wait(60);
        }
        auto markedOnce = [&] { return full && full->octaveMarks().size() == 1 && full->octaveMarks().value(0).second == 1; };
        auto unmarked = [&] { return full && full->octaveMarks().isEmpty(); };
        prefs.setFullKeyboard(false);
        CHECK(waitUntil(unmarked, 1500));
        CHECK(store.setKeys88(id, true) && ap.fullKeyboard());
        CHECK(waitUntil(markedOnce, 1500));
        CHECK(store.setKeys88(id, false) && !ap.fullKeyboard());
        CHECK(waitUntil(unmarked, 1500));
        prefs.setFullKeyboard(true);
        CHECK(waitUntil(markedOnce, 1500));
        if (auto* strip = window.findChild<QWidget*>("partialView")) shootWidget(strip, "octave_marks_partial");
        if (full) shootWidget(full, "octave_marks_full");
        window.go("viewer", false);
        wait(300);
        shootWidget(&window, "octave_marks_viewer");
        window.go("piano", false);
        wait(300);
        shootWidget(&window, "octave_marks_piano");
        window.go("autoplayer", false);
        wait(100);
    }
    prefs.setOctave(0);
    prefs.setFullKeyboard(false);
    prefs.setSmartTranspose(false);
    ap.unload();
    store.remove(id);

    section("Keep MIDI Playing: with a MIDI output connected, playback goes on whatever window is in front; keys never do");
    const QString kid = store.create("Keep MIDI Playing test", "t y u i", &err);
    prefs.setTargetMode(Preferences::TargetMode::Window);
    prefs.setTarget("nothing-here-shhh-test.exe", "Nothing");
    const bool scheduling = prefs.autoScheduling();
    prefs.setAutoScheduling(false);
    ap.allowSelfTarget = false;
    sender.simulate = false;
    CHECK(md.keysOff() && prefs.keepMidiPlaying() && ap.midiFree());
    ap.setMode(Autoplayer::Mode::Automatic);
    fake->clear();
    sender.sent.clear();
    CHECK(ap.loadSheet(kid, &err) && ap.start(&err));
    CHECK(waitUntil([&] { return ap.state() == Autoplayer::State::Finished; }, 6000));
    CHECK(notesOn(fake->messages()) == (QVector<int>{60, 62, 64, 65}) && sender.sent.isEmpty());
    CHECK(waitUntil([&] { return allEnded(fake->messages()); }, 1500));
    ap.stop();
    {
        const QString long1 = store.create("Pause while MIDI plays", QStringLiteral("t y u i o p a s ").repeated(40), &err);
        const auto typingBefore = ap.typingHere;
        bool typing = false;
        ap.typingHere = [&typing] { return typing; };
        auto tap = [](quint32 vk) { natKeyDown(vk, 0); natKeyUp(vk); wait(30); };
        CHECK(prefs.isBound(Preferences::Action::Pause, VK_OEM_5));
        CHECK(ap.loadSheet(long1, &err) && ap.start(&err));
        CHECK(waitUntil([&] { return ap.position() >= 3; }, 4000));
        tap(VK_OEM_5);
        CHECK(ap.paused());
        const int held = ap.position();
        CHECK(waitUntil([&] { return allEnded(fake->messages()); }, 1500));
        wait(500);
        CHECK(ap.paused() && ap.position() == held);
        tap(VK_OEM_5);
        CHECK(ap.state() == Autoplayer::State::Active && waitUntil([&] { return ap.position() > held + 1; }, 4000));
        QPlainTextEdit front;
        front.setWindowTitle("shhh in front");
        front.resize(400, 200);
        front.show();
        front.raise();
        front.activateWindow();
        if (waitUntil([] { return Windows::foregroundIsSelf(); }, 3000)) {
            CHECK(!ap.targetFocused());
            tap(VK_OEM_5);
            CHECK(ap.paused());
            tap(VK_OEM_5);
            CHECK(ap.state() == Autoplayer::State::Active);
            typing = true;
            tap(VK_OEM_5);
            CHECK(ap.state() == Autoplayer::State::Active);
            CHECK(Windows::foregroundIsSelf());
        } else {
            std::printf("  SKIPPED: pausing with shhh itself in front (another app kept the focus)\n");
        }
        ap.typingHere = typingBefore;
        ap.stop();
        ap.unload();
        store.remove(long1);
    }
    prefs.setKeepMidiPlaying(false);
    CHECK(!ap.midiFree());
    fake->clear();
    CHECK(ap.loadSheet(kid, &err) && ap.start(&err));
    CHECK(waitUntil([&] { return ap.paused(); }, 3000));
    CHECK(notesOn(fake->messages()).isEmpty());
    ap.stop();
    prefs.setKeepMidiPlaying(true);
    md.disconnectOutput();
    CHECK(!md.keysOff() && !ap.midiFree());
    fake->clear();
    CHECK(ap.loadSheet(kid, &err) && ap.start(&err));
    CHECK(waitUntil([&] { return ap.paused(); }, 3000));
    CHECK(notesOn(fake->messages()).isEmpty() && sender.sent.isEmpty());
    ap.stop();
    md.connectOutput("Test Synth");
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setTarget({}, {});
    prefs.setAutoScheduling(scheduling);
    ap.setMode(Autoplayer::Mode::Manual);
    ap.allowSelfTarget = true;
    sender.simulate = true;
    ap.unload();
    store.remove(kid);
}

static void testTranscriptionVelocity(FakeMidi* fake) {
    section("Transcription velocity: dynamics, hairpins and accents in printed music, a recording's own; kept into the sheet and played");
    const QByteArray xml = R"(<?xml version="1.0"?>
<score-partwise version="4.0"><part-list><score-part id="P1"><part-name>Piano</part-name></score-part></part-list>
<part id="P1">
 <measure number="1">
  <attributes><divisions>1</divisions><time><beats>4</beats><beat-type>4</beat-type></time><clef><sign>G</sign><line>2</line></clef></attributes>
  <direction><direction-type><dynamics><p/></dynamics></direction-type></direction>
  <direction><direction-type><wedge type="crescendo"/></direction-type></direction>
  <note><pitch><step>C</step><octave>4</octave></pitch><duration>1</duration><type>quarter</type></note>
  <note><pitch><step>D</step><octave>4</octave></pitch><duration>1</duration><type>quarter</type></note>
  <note><pitch><step>E</step><octave>4</octave></pitch><duration>1</duration><type>quarter</type></note>
  <note><pitch><step>F</step><octave>4</octave></pitch><duration>1</duration><type>quarter</type></note>
 </measure>
 <measure number="2">
  <direction><direction-type><wedge type="stop"/></direction-type></direction>
  <direction><direction-type><dynamics><f/></dynamics></direction-type></direction>
  <note><pitch><step>G</step><octave>4</octave></pitch><duration>1</duration><type>quarter</type><notations><articulations><accent/></articulations></notations></note>
  <note><pitch><step>A</step><octave>4</octave></pitch><duration>1</duration><type>quarter</type></note>
  <direction><direction-type><wedge type="diminuendo"/></direction-type></direction>
  <note><pitch><step>B</step><octave>4</octave></pitch><duration>1</duration><type>quarter</type></note>
  <note><pitch><step>C</step><octave>5</octave></pitch><duration>1</duration><type>quarter</type></note>
 </measure>
 <measure number="3">
  <note><pitch><step>D</step><octave>5</octave></pitch><duration>1</duration><type>quarter</type></note>
  <note><pitch><step>E</step><octave>5</octave></pitch><duration>1</duration><type>quarter</type></note>
  <note><pitch><step>F</step><octave>5</octave></pitch><duration>1</duration><type>quarter</type><notations><articulations><strong-accent/></articulations></notations></note>
  <note><pitch><step>G</step><octave>5</octave></pitch><duration>1</duration><type>quarter</type></note>
 </measure>
</part></score-partwise>)";
    Transcribe::Score score;
    QString err;
    CHECK(Transcribe::readMusicXml(xml, Transcribe::ReadOptions{}, &score, &err));
    QVector<int> v;
    for (const Transcribe::Note& n : score.notes) v << n.velocity;
    CHECK_EQ(int(v.size()), 12);
    if (v.size() == 12) {
        CHECK(v[0] == 49 && v[0] < v[1] && v[1] < v[2] && v[2] < v[3] && v[3] < 96);
        CHECK(v[4] == 96 + 12 && v[5] == 96);
        CHECK(v[6] == 96 && v[6] > v[7] && v[7] > v[8] && v[8] > v[9]);
        CHECK(v[11] == 96 - 22 && v[11] < v[9] && v[10] == v[11] + 20);
        std::printf("  printed velocities: %s\n", qPrintable([&] { QStringList s; for (int x : v) s << QString::number(x); return s.join(' '); }()));
    }
    const QByteArray mid = Transcribe::midiFor(score, Transcribe::Settings{});
    Midi::File file;
    CHECK(Midi::parse(mid, &file, &err));
    QVector<int> written;
    for (const Midi::Note& n : file.notes) written << n.velocity;
    CHECK(written == v);
    const Transcribe::SheetConversion sheet = Transcribe::sheetFromMidi(mid, "velocity.mid", "Velocity test", true, 0);
    CHECK(sheet.ok && !sheet.sheetId.isEmpty());
    const SheetEntry* entry = SheetStore::instance().find(sheet.sheetId);
    CHECK(entry != nullptr);
    if (!entry) return;
    auto velocitiesOf = [](const SheetEntry& e) {
        const int events = int(Notation::parse(e.text).events.size());
        const Timing::SourceTiming s = Timing::sourceFor(e.timing, e.text, events);
        QVector<int> out;
        for (int i = 0; i < events; ++i) {
            if (!s.keyVelocity.value(i).isEmpty()) out << s.keyVelocity.value(i);
            else out << s.velocity.value(i, -1);
        }
        return out;
    };
    CHECK(velocitiesOf(*entry) == v);
    auto& ap = Autoplayer::instance();
    auto& md = MidiDevices::instance();
    auto& prefs = Preferences::instance();
    KeySender::instance().simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    prefs.setVelocity(QJsonObject{});
    CHECK(Velocity::current().mode == Velocity::Mode::Sheet);
    md.connectOutput("Test Synth");
    fake->clear();
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.loadSheet(sheet.sheetId, &err) && ap.start(&err));
    for (int i = 0; i < 12 && ap.inSession(); ++i) { ap.advance(); wait(40); }
    wait(150);
    ap.stop();
    QVector<int> heard;
    for (quint32 m : fake->messages()) if (isOn(m)) heard << velocityOf(m);
    CHECK(heard == v);
    Velocity::Settings constant;
    constant.mode = Velocity::Mode::Constant;
    constant.constant = 70;
    prefs.setVelocity(constant.toJson());
    fake->clear();
    CHECK(ap.loadSheet(sheet.sheetId, &err) && ap.start(&err));
    for (int i = 0; i < 3; ++i) { ap.advance(); wait(40); }
    wait(120);
    ap.stop();
    heard.clear();
    for (quint32 m : fake->messages()) if (isOn(m)) heard << velocityOf(m);
    CHECK(heard == (QVector<int>{70, 70, 70}));
    Velocity::Settings off;
    off.on = false;
    prefs.setVelocity(off.toJson());
    fake->clear();
    CHECK(ap.loadSheet(sheet.sheetId, &err) && ap.start(&err));
    for (int i = 0; i < 3; ++i) { ap.advance(); wait(40); }
    wait(120);
    ap.stop();
    heard.clear();
    for (quint32 m : fake->messages()) if (isOn(m)) heard << velocityOf(m);
    CHECK(heard == (QVector<int>{100, 100, 100}));
    const QJsonObject config = Config::capture();
    auto described = [](const QJsonObject& c) {
        for (const auto& row : Config::describe(c)) if (row.label == "MIDI velocity") return row.value;
        return QString();
    };
    CHECK(described(config) == "Off");
    prefs.setVelocity(QJsonObject{});
    CHECK(described(Config::capture()).startsWith("From the sheet"));
    prefs.setVelocity(QJsonObject{});
    ap.unload();
    SheetStore::instance().remove(sheet.sheetId);
    Audio::Transcription t;
    const int loud[] = {30, 64, 100, 127, 55};
    for (int i = 0; i < 5; ++i) {
        Audio::Note n;
        n.id = t.nextId++;
        n.midi = 60 + i * 2;
        n.start = 0.5 * i;
        n.end = n.start + 0.4;
        n.velocity = loud[i];
        t.notes << n;
    }
    t.duration = 3;
    Audio::MidiOptions mo;
    mo.followBeat = false;
    const QByteArray amid = Audio::toMidi(t, mo);
    Midi::File af;
    CHECK(Midi::parse(amid, &af, &err));
    QVector<int> aw;
    for (const Midi::Note& n : af.notes) aw << n.velocity;
    CHECK(aw == (QVector<int>{30, 64, 100, 127, 55}));
    const Transcribe::SheetConversion as = Transcribe::sheetFromMidi(amid, "recording.wav", "Recording velocity test", true, 0);
    CHECK(as.ok);
    const SheetEntry* recorded = SheetStore::instance().find(as.sheetId);
    CHECK(recorded != nullptr);
    if (recorded) {
        CHECK(velocitiesOf(*recorded) == (QVector<int>{30, 64, 100, 127, 55}));
        SheetStore::instance().remove(as.sheetId);
    }
}

#ifdef Q_OS_WIN
namespace {
constexpr quint32 kStart = VK_F24, kTrigger = VK_F22, kSecond = VK_F21, kPause = VK_F20;
std::atomic<int> g_passedOn{0}, g_throughs{0};

void testKey(quint32 vk, bool up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = WORD(vk);
    in.ki.wScan = WORD(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = up ? KEYEVENTF_KEYUP : 0;
    SendInput(1, &in, sizeof(INPUT));
}

LRESULT CALLBACK countPresses(int code, WPARAM wp, LPARAM lp) {
    const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
    if (code == HC_ACTION && k->vkCode >= VK_F20 && k->vkCode <= VK_F24 && wp == WM_KEYDOWN) ++(k->dwExtraInfo == 0x53484848 ? g_passedOn : g_throughs);
    return CallNextHookEx(nullptr, code, wp, lp);
}
}
#endif

static void testKeysHeard() {
    section("Keys: Windows hotkeys hear the keys shhh needs, idle and while playing, the keyboard hook is only on when the whole keyboard is needed");
#ifdef Q_OS_WIN
    using A = Preferences::Action;
    auto& prefs = Preferences::instance();
    auto& ap = Autoplayer::instance();
    auto& kl = KeyListener::instance();
    auto& sender = KeySender::instance();
    const auto isDown = [](quint32 vk) { return (GetAsyncKeyState(int(vk)) & 0x8000) != 0; };
    testKey(kStart, false);
    const bool reaches = waitUntil([&] { return isDown(kStart); }, 300);
    testKey(kStart, true);
    if (!reaches) { std::printf("  skipped, keys can't be pressed here (is the PC locked?)\n"); return; }
    waitUntil([&] { return !isDown(kStart); }, 500);

    const auto wasMode = ap.mode();
    const bool wasSimulating = sender.simulate, wasScheduling = prefs.autoScheduling(), wasHolding = prefs.holdNote();
    const auto wasTrigger = prefs.keys(A::Trigger), wasPause = prefs.keys(A::Pause);
    sender.simulate = true;
    prefs.setAutoScheduling(false);
    prefs.setHoldNote(true);
    ap.setMode(Autoplayer::Mode::Manual);
    bool front = true;
    ap.testTargetFocused = [&front] { return front; };
    const auto setFront = [&](bool on) { front = on; kl.refresh(); };
    kl.acceptInjected = true;
    QStringList notices;
    const auto connection = QObject::connect(&ap, &Autoplayer::notice, [&](const QString& n) { notices << n; });
    const auto press = [](quint32 vk, int ms = 30) { testKey(vk, false); wait(ms); testKey(vk, true); wait(60); };
    const auto rest = [] { wait(Autoplayer::kStartKeyGapMs + 60); };
    QString err;
    QString notes;
    for (int i = 0; i < 60; ++i) notes += QStringLiteral("a s d f ");
    const QString id = SheetStore::instance().create("Keys heard", notes, &err);
    ap.stop();
    CHECK(ap.loadSheet(id, &err));
    CHECK(prefs.replaceKey(A::Start, 0, kStart).isEmpty());
    CHECK(prefs.replaceKey(A::Trigger, 0, kTrigger).isEmpty());
    CHECK((wasTrigger.size() > 1 ? prefs.replaceKey(A::Trigger, 1, kSecond) : prefs.addKey(A::Trigger, kSecond)).isEmpty());
    CHECK(prefs.replaceKey(A::Pause, 0, kPause).isEmpty());
    CHECK(kl.hotkeys() == QList<quint32>{kStart} && !kl.installed());

    press(kStart);
    CHECK(ap.active() && notices.last() == "Started with F24" && !isDown(kStart));
    CHECK(!kl.installed() && kl.hotkeys().contains(kTrigger) && kl.hotkeys().contains(kSecond) && kl.hotkeys().contains(kPause) && kl.hotkeys().contains(kStart));
    press(kTrigger);
    CHECK_EQ(ap.position(), 1);
    for (int i = 0; i < 12; ++i) { testKey(i % 2 ? kSecond : kTrigger, false); wait(20); testKey(i % 2 ? kSecond : kTrigger, true); wait(20); }
    wait(60);
    CHECK_EQ(ap.position(), 13);
    testKey(kTrigger, false);
    CHECK(waitUntil([&] { return ap.position() == 14 && ap.notesHeld() == 1; }, 500));
    for (int i = 0; i < 6; ++i) { testKey(kTrigger, false); wait(30); }
    CHECK(ap.position() == 14 && ap.notesHeld() == 1);
    testKey(kSecond, false);
    CHECK(waitUntil([&] { return ap.position() == 15 && ap.notesHeld() == 2; }, 500));
    testKey(kTrigger, true);
    CHECK(waitUntil([&] { return ap.notesHeld() == 1; }, 200));
    testKey(kSecond, true);
    CHECK(waitUntil([&] { return ap.notesHeld() == 0; }, 200));
    for (const quint32 modifier : {VK_SHIFT, VK_CONTROL}) {
        const int before = ap.position();
        testKey(modifier, false);
        wait(20);
        press(kTrigger);
        CHECK_EQ(ap.position(), before + 1);
        testKey(kTrigger, false);
        wait(30);
        testKey(modifier, true);
        testKey(kTrigger, false);
        wait(30);
        testKey(modifier, false);
        testKey(kTrigger, false);
        wait(30);
        testKey(modifier, true);
        testKey(kTrigger, true);
        wait(60);
        CHECK(ap.position() == before + 2 && !isDown(modifier) && !isDown(kTrigger));
    }

    QThread listening;
    QObject onThread;
    onThread.moveToThread(&listening);
    listening.start();
    HHOOK counting = nullptr;
    QMetaObject::invokeMethod(&onThread, [&] { counting = SetWindowsHookExW(WH_KEYBOARD_LL, countPresses, GetModuleHandleW(nullptr), 0); }, Qt::BlockingQueuedConnection);
    const auto passedOn = [&](quint32 vk, int ms = 30) { g_passedOn = 0; press(vk, ms); return g_passedOn.load(); };

    int at = ap.position();
    CHECK(passedOn(kTrigger) == 0 && ap.position() == at + 1);
    setFront(false);
    CHECK(kl.hotkeys() == QList<quint32>{kStart} && !kl.installed());
    CHECK(passedOn(kTrigger) == 0 && ap.position() == at + 1);
    setFront(true);
    CHECK(kl.hotkeys().contains(kTrigger));
    CHECK(passedOn(kTrigger) == 0 && ap.position() == at + 2);
    testKey(kTrigger, false);
    CHECK(waitUntil([&] { return ap.notesHeld() == 1; }, 500));
    setFront(false);
    testKey(kTrigger, true);
    CHECK(waitUntil([&] { return ap.notesHeld() == 0; }, 200));
    setFront(true);

    press(kPause);
    CHECK(ap.paused() && kl.hotkeys() == (QList<quint32>{kPause, kStart}) && !kl.installed());
    at = ap.position();
    CHECK(passedOn(kTrigger) == 0 && ap.position() == at);
    press(kPause);
    CHECK(ap.active() && kl.hotkeys().contains(kTrigger));
    rest();

    testKey(kStart, false);
    CHECK(waitUntil([&] { return !ap.inSession(); }, 1000));
    rest();
    for (int i = 0; i < 4; ++i) { testKey(kStart, false); wait(35); }
    CHECK(!ap.inSession());
    testKey(kStart, true);
    wait(60);
    CHECK(!ap.inSession() && !isDown(kStart) && kl.hotkeys() == QList<quint32>{kStart} && !kl.installed());
    rest();
    testKey(kStart, false);
    CHECK(waitUntil([&] { return ap.active(); }, 1000));
    rest();
    testKey(VK_SHIFT, false);
    for (int i = 0; i < 4; ++i) { testKey(kStart, false); wait(35); }
    testKey(VK_SHIFT, true);
    CHECK(ap.active());
    testKey(kStart, true);
    wait(60);
    CHECK(ap.active() && !isDown(kStart));
    ap.stop();

    setFront(false);
    rest();
    CHECK(passedOn(kStart) == 1 && ap.active() && !isDown(kStart));
    ap.stop();
    setFront(true);
    ap.unload();
    rest();
    CHECK(passedOn(kStart) == 1 && !ap.inSession() && notices.last().startsWith("Couldn't start") && !isDown(kStart));
    CHECK(passedOn(kStart, 400) == 1 && !isDown(kStart));
    CHECK(ap.loadSheet(id, &err));
    rest();
    CHECK(passedOn(kStart) == 0 && ap.active());
    ap.stop();

    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.start(&err) && ap.active() && !kl.installed() && kl.hotkeys().contains(kTrigger) && kl.hotkeys().contains(kPause));
    press(kPause);
    CHECK(ap.paused());
    press(kPause);
    CHECK(ap.active());
    press(kTrigger);
    CHECK(!ap.inSession() && notices.last().startsWith("Stopped") && kl.hotkeys() == QList<quint32>{kStart});
    prefs.setHoldToRun(true);
    CHECK(ap.start(&err) && ap.active() && ap.armed());
    testKey(kPause, false);
    CHECK(waitUntil([&] { return !ap.armed() && ap.position() > 0; }, 2000));
    testKey(kPause, true);
    CHECK(waitUntil([&] { return ap.paused(); }, 500));
    prefs.setHoldToRun(false);
    ap.stop();

    ap.setMode(Autoplayer::Mode::Natural);
    CHECK(ap.start(&err) && kl.installed() && !kl.insteadOfHotkeys() && kl.hotkeys().isEmpty());
    press(kStart);
    CHECK(!ap.inSession() && waitUntil([&] { return !kl.installed() && kl.hotkeys() == QList<quint32>{kStart}; }, 1000));
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.start(&err) && !kl.installed());
    prefs.setConsumeTrigger(false);
    CHECK(kl.installed() && !kl.insteadOfHotkeys());
    at = ap.position();
    press(kTrigger);
    CHECK_EQ(ap.position(), at + 1);
    prefs.setConsumeTrigger(true);
    CHECK(waitUntil([&] { return !kl.installed(); }, 1000));
    press(kTrigger);
    CHECK_EQ(ap.position(), at + 2);
    AnyKeyInput any = prefs.anyKeys();
    any.enabled = true;
    prefs.setAnyKeys(any);
    CHECK(kl.installed());
    any.enabled = false;
    prefs.setAnyKeys(any);
    CHECK(waitUntil([&] { return !kl.installed(); }, 1000));
    const quint32 wasPedal = prefs.pedalKey();
    const bool wasSustain = prefs.simulateSustain();
    prefs.setSimulateSustain(true);
    prefs.setPedalKey(kTrigger);
    CHECK(kl.installed());
    prefs.setPedalKey(wasPedal);
    prefs.setSimulateSustain(wasSustain);
    CHECK(waitUntil([&] { return !kl.installed(); }, 1000));
    ap.stop();

    CHECK(prefs.removeKey(A::Start, 0).isEmpty() && kl.hotkeys().isEmpty() && !kl.installed());
    CHECK(RegisterHotKey(nullptr, 1, 0, kStart));
    CHECK(prefs.addKey(A::Start, kStart).isEmpty());
    CHECK(kl.installed() && kl.insteadOfHotkeys() && hookIdle());
    rest();
    press(kStart);
    CHECK(ap.active() && notices.last() == "Started with F24");
    CHECK(UnregisterHotKey(nullptr, 1));
    CHECK(waitUntil([&] { return !kl.installed() && kl.hotkeys().contains(kStart); }, 4000));
    press(kStart);
    CHECK(!ap.inSession() && kl.hotkeys() == QList<quint32>{kStart});

    CHECK(RegisterHotKey(nullptr, 1, MOD_CONTROL | MOD_ALT | MOD_SHIFT, kTrigger) && RegisterHotKey(nullptr, 2, MOD_ALT, kStart));
    CHECK(ap.start(&err) && !kl.installed() && kl.hotkeys().contains(kTrigger) && kl.hotkeys().contains(kStart));
    press(kTrigger);
    CHECK_EQ(ap.position(), 1);
    ap.stop();
    UnregisterHotKey(nullptr, 1);
    UnregisterHotKey(nullptr, 2);
    CHECK(RegisterHotKey(nullptr, 1, MOD_SHIFT, kSecond));
    CHECK(ap.start(&err) && kl.installed() && kl.insteadOfHotkeys());
    press(kTrigger);
    CHECK_EQ(ap.position(), 1);
    ap.stop();
    CHECK(!kl.installed() && kl.hotkeys() == QList<quint32>{kStart});
    UnregisterHotKey(nullptr, 1);

    auto& rec = Recorder::instance();
    CHECK(rec.start(&err) && kl.installed() && !kl.insteadOfHotkeys());
    rec.stop();
    CHECK(!kl.installed() && kl.hotkeys() == QList<quint32>{kStart});

    QMetaObject::invokeMethod(&onThread, [&] { UnhookWindowsHookEx(counting); }, Qt::BlockingQueuedConnection);
    listening.quit();
    listening.wait();
    QObject::disconnect(connection);
    CHECK(prefs.replaceKey(A::Start, 0, 0x70).isEmpty() && kl.hotkeys() == QList<quint32>{0x70});
    CHECK(prefs.replaceKey(A::Trigger, 0, wasTrigger.value(0)).isEmpty());
    CHECK((wasTrigger.size() > 1 ? prefs.replaceKey(A::Trigger, 1, wasTrigger.value(1)) : prefs.removeKey(A::Trigger, 1)).isEmpty());
    CHECK(prefs.replaceKey(A::Pause, 0, wasPause.value(0)).isEmpty() && prefs.keys(A::Trigger) == wasTrigger && prefs.keys(A::Pause) == wasPause);
    prefs.setAutoScheduling(wasScheduling);
    prefs.setHoldNote(wasHolding);
    kl.acceptInjected = false;
    ap.testTargetFocused = nullptr;
    ap.setMode(wasMode);
    sender.simulate = wasSimulating;
    SheetStore::instance().remove(id);
#endif
}

static void testStartKey() {
    section("Start / Stop Autoplayer: F1 by default, in the key bindings, rebindable; starts and stops, never a second session; no clash with a floater shortcut");
    using A = Preferences::Action;
    auto& prefs = Preferences::instance();
    auto& ap = Autoplayer::instance();
    CHECK(prefs.keys(A::Start) == QList<quint32>{0x70} && Preferences::actionName(A::Start) == "Start / Stop Autoplayer" && Keys::name(Keys::kStart) == "F1");
    CHECK(KeyListener::instance().hotkeys() == QList<quint32>{0x70} && hookIdle());
    CHECK(!prefs.addKey(A::Start, prefs.keys(A::Trigger).value(0)).isEmpty());
    CHECK(prefs.replaceKey(A::Start, 0, 0x71).isEmpty() && prefs.keys(A::Start) == QList<quint32>{0x71} && KeyListener::instance().hotkeys() == QList<quint32>{0x71});
    CHECK(onDisk("keys/startList").isValid());
    CHECK(prefs.replaceKey(A::Start, 0, 0x70).isEmpty());
    QString err;
    const QString id = SheetStore::instance().create("Start key test", "a s d f", &err);
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    CHECK(ap.loadSheet(id, &err));
    QStringList notices;
    auto conn = QObject::connect(&ap, &Autoplayer::notice, [&](const QString& n) { notices << n; });
    int sessions = 0;
    auto counted = QObject::connect(&ap, &Autoplayer::stateChanged, [&](Autoplayer::State s) { if (s == Autoplayer::State::Active) ++sessions; });
    ap.startFromKey(0x70);
    CHECK(ap.active() && !notices.isEmpty() && notices.last() == "Started with F1");
    const int shown = int(notices.size());
    ap.startFromKey(0x70);
    ap.startFromKey(0x70);
    CHECK(ap.active() && notices.size() == shown && sessions == 1);
    wait(300);
    ap.startFromKey(0x70);
    CHECK(!ap.active() && !ap.inSession() && notices.last() == "Stopped with F1");
    wait(300);
    ap.startFromKey(0x70);
    CHECK(ap.active() && notices.last() == "Started with F1");
    wait(300);
    ap.startFromKey(0x70);
    CHECK(!ap.inSession());
    QObject::disconnect(counted);
    ap.setMode(Autoplayer::Mode::Automatic);
    wait(300);
    ap.startFromKey(0x70);
    CHECK(ap.inSession() || ap.scheduled());
    wait(300);
    ap.startFromKey(0x70);
    CHECK(!ap.inSession() && !ap.scheduled() && notices.last() == "Stopped with F1");
    ap.stop();
    ap.setMode(Autoplayer::Mode::Manual);
    QObject::disconnect(conn);
    SheetStore::instance().remove(id);
    {
        auto& fm = FloaterManager::instance();
        const QKeySequence was = fm.hotkey();
        QString why;
        CHECK(!fm.setHotkey(QKeySequence(Qt::Key_F1), &why) && why.contains("playback keys") && fm.hotkey() == was);
    }
    {
        MainWindow window;
        window.askRecover = [](const RecoveryDraft&) { return 1; };
        window.resize(1440, 960);
        window.show();
        window.go("settings", false);
        emit Bus::instance().revealSetting("trigger");
        wait(300);
        auto* row = window.findChild<QWidget*>("startKeyRow");
        CHECK(row != nullptr);
        if (row) {
            bool showsF1 = false, named = false;
            for (QLabel* l : row->findChildren<QLabel*>()) { showsF1 |= l->text() == "F1"; named |= l->text() == "Start / Stop Autoplayer"; }
            for (KeyRecorder* r : row->findChildren<KeyRecorder*>()) showsF1 |= r->keyName() == "F1";
            CHECK(showsF1 && named);
            shootWidget(row->parentWidget() ? row->parentWidget() : row, "settings_start_key");
        }
    }
}

static void testRefinements() {
    section("the Session floater: the Autoplayer's Session box over the game, in sync both ways, playback carries on");
    auto& ap = Autoplayer::instance();
    auto& prefs = Preferences::instance();
    auto& md = MidiDevices::instance();
    auto& store = SheetStore::instance();
    QString err;
    QStringList notes;
    for (int i = 0; i < 6; ++i) notes << "t y u i o p a s d f g h";
    const QString id = store.create("Floater sync", notes.join(' '), &err);
    const QString other = store.create("Own keys", "t y u i", &err);
    KeySender::instance().simulate = true;
    ap.allowSelfTarget = true;
    ap.stop();
    prefs.setTargetMode(Preferences::TargetMode::SystemWide);
    prefs.setSmartTranspose(false);
    md.setInputToKeys(false);
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1280, 800);
    window.show();
    window.go("autoplayer", false);
    wait(250);
    CHECK(ap.loadSheet(id, &err));
    ap.setMode(Autoplayer::Mode::Automatic);
    CHECK(ap.start(&err));
    wait(200);
    auto& floaters = FloaterManager::instance();
    FloaterWindow* fw = floaters.open("session");
    wait(300);
    auto* floating = fw ? fw->findChild<SessionBox*>("floatingSessionBox") : nullptr;
    auto* docked = window.findChild<SessionBox*>("sessionBox");
    CHECK(fw && floating && docked && floating->floating() && !docked->floating());
    CHECK(ap.state() == Autoplayer::State::Active);
    if (fw && floating && docked) {
        CHECK(fw->minimumWidth() < fw->maximumWidth() && fw->minimumHeight() < fw->maximumHeight());
        CHECK_EQ(floating->tabs()->count(), docked->tabs()->count());
        const int at = ap.position();
        auto both = [&](const char* name) { return qMakePair(floating->findChild<QAbstractButton*>(name), docked->findChild<QAbstractButton*>(name)); };
        const auto noDoubles = both("noDoubles");
        const auto bridge = both("sessionMidiBridge");
        const auto smart = both("smartTranspose");
        CHECK(noDoubles.first && noDoubles.second && bridge.first && bridge.second && smart.first && smart.second);
        if (noDoubles.first && noDoubles.second && bridge.first && bridge.second && smart.first && smart.second) {
            CHECK(bridge.first->sizeHint().width() <= 300 && static_cast<CheckBox*>(bridge.first)->detail() == "C2 to C7");
            const bool was = prefs.noDoubles();
            noDoubles.first->click();
            wait(60);
            CHECK(prefs.noDoubles() != was && noDoubles.second->isChecked() == prefs.noDoubles());
            noDoubles.second->click();
            wait(60);
            CHECK(prefs.noDoubles() == was && noDoubles.first->isChecked() == was);
            bridge.first->click();
            wait(60);
            CHECK(md.inputToKeys() && bridge.second->isChecked());
            bridge.second->click();
            wait(60);
            CHECK(!md.inputToKeys() && !bridge.first->isChecked());
            smart.first->click();
            wait(60);
            CHECK(prefs.smartTranspose() && smart.second->isChecked());
            smart.second->click();
            wait(60);
            CHECK(!prefs.smartTranspose() && !smart.first->isChecked());
        }
        auto* fSpeed = floating->findChild<QSpinBox*>("speed");
        auto* dSpeed = docked->findChild<QSpinBox*>("speed");
        CHECK(fSpeed && dSpeed);
        if (fSpeed && dSpeed) {
            fSpeed->setValue(120);
            wait(60);
            CHECK(prefs.speedPercent() == 120 && dSpeed->value() == 120);
            dSpeed->setValue(100);
            wait(60);
            CHECK(prefs.speedPercent() == 100 && fSpeed->value() == 100);
        }
        wait(200);
        CHECK(ap.state() == Autoplayer::State::Active && ap.position() > at);
        fw->resize(fw->width() + 60, fw->height() - 40);
        wait(80);
        CHECK(floating->width() > 0 && floating->isVisible() && ap.state() == Autoplayer::State::Active);
        shootWidget(fw, "session_floater");
    }

    section("each theme has its own glass; a theme switch repaints at once");
    auto& glass = Glass::instance();
    auto& th = Theme::instance();
    const QString wasTheme = th.currentId();
    QString a, b;
    for (const Palette& t : th.themes()) {
        if (t.id == wasTheme) continue;
        if (a.isEmpty()) a = t.id;
        else if (b.isEmpty()) b = t.id;
    }
    CHECK(!a.isEmpty() && !b.isEmpty());
    const GlassSettings wasA = GlassSettings::forTheme(a), wasB = GlassSettings::forTheme(b);
    GlassSettings::defaults().saveFor(a);
    GlassSettings::defaults().saveFor(b);
    th.setTheme(a);
    CHECK(!glass.active());
    GlassSettings g = glass.settings();
    g.enabled = true;
    g.use(GlassSettings::looks()[2]);
    glass.setSettings(g);
    CHECK(glass.active() && glass.onFor(a) && !glass.onFor(b) && GlassSettings::forTheme(a) == g);
    th.setTheme(b);
    wait(80);
    auto solid = [](QColor c) { c.setAlpha(255); return c; };
    CHECK(!glass.active() && glass.onFor(a) && !glass.onFor(b));
    CHECK(qApp->palette().color(QPalette::Window) == solid(Theme::p().bg) && qApp->palette().color(QPalette::Shadow).alpha() == 255);
    CHECK(th.currentId() == b && Theme::p().id == b);
    th.setTheme(a);
    wait(80);
    CHECK(glass.active() && th.currentId() == a && glass.settings() == g);
    glass.copyTo(a, "shhh-test-custom");
    CHECK(glass.onFor("shhh-test-custom") && GlassSettings::forTheme("shhh-test-custom") == g);
    glass.forget("shhh-test-custom");
    CHECK(!glass.onFor("shhh-test-custom") && glass.active());
    CHECK(!fw || (fw->isVisible() && ap.state() == Autoplayer::State::Active));
    wasA.saveFor(a);
    wasB.saveFor(b);
    th.setTheme(wasTheme);
    CHECK(glass.settings() == GlassSettings::forTheme(wasTheme));

    section("88 Keys on one sheet: a box in Sheets › Details");
    floaters.closeAll();
    ap.stop();
    window.go("sheets", false);
    wait(150);
    auto* sheets = window.findChild<SheetsPage*>();
    CHECK(sheets);
    if (sheets) {
        sheets->openSheet(other);
        sheets->showTab(1);
        wait(150);
        auto* box = sheets->findChild<QAbstractButton*>("sheetKeys88");
        CHECK(box && box->isVisible() && !box->isChecked() && !box->isEnabled());
        CHECK(box && box->sizeHint().width() <= box->width() && sheets->findChild<QLabel*>("sheetKeys88Note") &&
              sheets->findChild<QLabel*>("sheetKeys88Note")->isVisible());
        CHECK(sheets->beginEdit());
        wait(100);
        if (box) {
            CHECK(box->isEnabled());
            box->click();
            wait(60);
            CHECK(store.find(other) && store.find(other)->keys88 && box->isChecked());
            CHECK(ap.loadSheet(other, &err) && ap.fullKeyboard() && !prefs.fullKeyboard());
            sheets->openSheet(id);
            wait(100);
            CHECK(!box->isChecked());
            sheets->openSheet(other);
            wait(100);
            CHECK(box->isChecked());
            CHECK(sheets->beginEdit());
            wait(100);
            box->click();
            wait(60);
            CHECK(!store.find(other)->keys88 && !ap.fullKeyboard() && !box->isChecked());
            sheets->cancelEdit();
            wait(60);
        }
    }
    ap.unload();
    store.remove(id);
    store.remove(other);
    window.go("autoplayer", false);
}

static void testMidiFeatures() {
    Autoplayer::instance();
    auto& md = MidiDevices::instance();
    auto* fake = new FakeMidi;
    md.setBackend(std::unique_ptr<MidiDevices::Backend>(fake));
    testMidiDevices(fake);
    testMidiFromKeys(fake);
    testVelocity();
    testMidiKeys(fake);
    testMidiTracks();
    testMidiInput(fake);
    testSmartTransposeAndMarks(fake);
    testTranscriptionVelocity(fake);
    testStartKey();
    testRefinements();
    testUpdateCheck();
    testAboutAndOnboarding();
    testMidiScreens(fake);
    md.disconnectInput();
    md.disconnectOutput();
    auto* empty = new FakeMidi;
    empty->ins.clear();
    empty->outs.clear();
    md.setBackend(std::unique_ptr<MidiDevices::Backend>(empty));
    KeySender::instance().releaseAll();
    Autoplayer::instance().allowSelfTarget = false;
}
