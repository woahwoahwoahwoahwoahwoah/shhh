#include "MidiDevices.h"
#include "Input.h"
#include "Paths.h"
#include "PlaybackThread.h"

#include <QSettings>
#include <algorithm>
#include <limits>

#ifdef Q_OS_WIN
#include <windows.h>
#include <mmsystem.h>
#endif

namespace {
constexpr int kPollMs = 2000;
constexpr qint64 kHeld = std::numeric_limits<qint64>::max();

QStringList numbered(const QStringList& names) {
    QStringList out;
    QHash<QString, int> seen;
    for (const QString& raw : names) {
        const QString n = raw.trimmed().isEmpty() ? QStringLiteral("MIDI device") : raw.trimmed();
        const int k = ++seen[n];
        out << (k == 1 ? n : QStringLiteral("%1 (%2)").arg(n).arg(k));
    }
    return out;
}

#ifdef Q_OS_WIN
QString winmmError(MMRESULT r, bool input) {
    switch (r) {
    case MMSYSERR_ALLOCATED:
        return input ? QStringLiteral("Another app is using it: close that app (or its MIDI input), then connect again")
                     : QStringLiteral("Another app is using it: close that app, then connect again");
    case MMSYSERR_BADDEVICEID:
    case MMSYSERR_NODRIVER: return QStringLiteral("It isn't there anymore: plug it in, then connect again");
    case MMSYSERR_NOMEM: return QStringLiteral("Windows ran out of memory for it");
    default: return QStringLiteral("Windows couldn't open it (error %1)").arg(r);
    }
}

struct VirtualDriver {
    using Port = void*;
    using DataCallback = void(CALLBACK*)(Port, LPBYTE, DWORD, DWORD_PTR);
    using Create = Port(CALLBACK*)(LPCWSTR, DataCallback, DWORD_PTR, DWORD, DWORD);
    using Close = void(CALLBACK*)(Port);
    using Send = BOOL(CALLBACK*)(Port, LPBYTE, DWORD);
    using Version = LPCWSTR(CALLBACK*)(PWORD, PWORD, PWORD, PWORD);
    static constexpr DWORD kParseTx = 2, kTxOnly = 8, kBoth = 12;
    HMODULE dll = nullptr;
    Create create = nullptr;
    Close close = nullptr;
    Send send = nullptr;
    Version version = nullptr, driverVersion = nullptr;
    bool tried = false;
    bool load() {
        if (tried) return create && close && send;
        tried = true;
        dll = LoadLibraryExW(L"teVirtualMIDI64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!dll) return false;
        create = reinterpret_cast<Create>(GetProcAddress(dll, "virtualMIDICreatePortEx2"));
        close = reinterpret_cast<Close>(GetProcAddress(dll, "virtualMIDIClosePort"));
        send = reinterpret_cast<Send>(GetProcAddress(dll, "virtualMIDISendData"));
        version = reinterpret_cast<Version>(GetProcAddress(dll, "virtualMIDIGetVersion"));
        driverVersion = reinterpret_cast<Version>(GetProcAddress(dll, "virtualMIDIGetDriverVersion"));
        return create && close && send;
    }
    static void CALLBACK ignore(Port, LPBYTE, DWORD, DWORD_PTR) {}
};

class WindowsBackend : public MidiDevices::Backend {
public:
    ~WindowsBackend() override {
        closeInput();
        closeOutput();
        for (void* p : std::as_const(m_ports)) if (m_vm.close) m_vm.close(p);
    }
    QStringList inputs() override {
        QStringList names;
        const UINT n = midiInGetNumDevs();
        for (UINT i = 0; i < n; ++i) {
            MIDIINCAPSW caps{};
            names << (midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR ? QString::fromWCharArray(caps.szPname) : QString());
        }
        return numbered(names);
    }
    QStringList outputs() override {
        QStringList names;
        const UINT n = midiOutGetNumDevs();
        for (UINT i = 0; i < n; ++i) {
            MIDIOUTCAPSW caps{};
            names << (midiOutGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR ? QString::fromWCharArray(caps.szPname) : QString());
        }
        return numbered(names);
    }
    bool openInput(const QString& name, std::function<void(int, int, bool)> note, QString* error) override {
        closeInput();
        const qsizetype id = inputs().indexOf(name);
        if (id < 0) { *error = QStringLiteral("It isn't connected to this PC"); return false; }
        m_note = std::move(note);
        HMIDIIN h = nullptr;
        const MMRESULT r = midiInOpen(&h, UINT(id), DWORD_PTR(&WindowsBackend::heard), DWORD_PTR(this), CALLBACK_FUNCTION);
        if (r != MMSYSERR_NOERROR || !h) { *error = winmmError(r, true); m_note = nullptr; return false; }
        if (midiInStart(h) != MMSYSERR_NOERROR) {
            midiInClose(h);
            *error = QStringLiteral("Windows opened it but couldn't start it");
            m_note = nullptr;
            return false;
        }
        m_in = h;
        return true;
    }
    void closeInput() override {
        if (!m_in) return;
        midiInStop(m_in);
        midiInReset(m_in);
        midiInClose(m_in);
        m_in = nullptr;
        m_note = nullptr;
    }
    bool openOutput(const QString& name, QString* error) override {
        closeOutput();
        const qsizetype id = outputs().indexOf(name);
        if (id < 0) { *error = QStringLiteral("It isn't connected to this PC"); return false; }
        HMIDIOUT h = nullptr;
        const MMRESULT r = midiOutOpen(&h, UINT(id), 0, 0, CALLBACK_NULL);
        if (r != MMSYSERR_NOERROR || !h) { *error = winmmError(r, false); return false; }
        m_out = h;
        return true;
    }
    void closeOutput() override {
        if (!m_out) return;
        midiOutReset(m_out);
        midiOutClose(m_out);
        m_out = nullptr;
    }
    bool send(quint32 message) override { return m_out && midiOutShortMsg(m_out, DWORD(message)) == MMSYSERR_NOERROR; }

    QString driver() override {
        if (!m_vm.load()) return {};
        WORD a = 0, b = 0, c = 0, d = 0;
        if (m_vm.driverVersion && m_vm.driverVersion(&a, &b, &c, &d)) return QStringLiteral("%1.%2.%3").arg(a).arg(b).arg(c);
        if (m_vm.version && m_vm.version(&a, &b, &c, &d)) return QStringLiteral("%1.%2.%3").arg(a).arg(b).arg(c);
        return QStringLiteral("installed");
    }
    bool createVirtual(const QString& name, QString* error) override {
        if (!m_vm.load()) { *error = QStringLiteral("The virtual MIDI driver isn't installed: install loopMIDI (free), then try again"); return false; }
        if (m_ports.contains(name)) return true;
        const std::wstring wide = name.toStdWString();
        void* port = m_vm.create(wide.c_str(), &VirtualDriver::ignore, 0, 0, VirtualDriver::kParseTx | VirtualDriver::kTxOnly);
        DWORD err = port ? 0 : GetLastError();
        if (!port && err == ERROR_REVISION_MISMATCH)
            port = m_vm.create(wide.c_str(), &VirtualDriver::ignore, 0, 0, VirtualDriver::kParseTx | VirtualDriver::kBoth), err = port ? 0 : GetLastError();
        if (!port) {
            switch (err) {
            case ERROR_ALREADY_EXISTS: *error = QStringLiteral("A MIDI device of this name already exists: choose another name"); break;
            case ERROR_PATH_NOT_FOUND:
            case ERROR_FILE_NOT_FOUND: *error = QStringLiteral("The virtual MIDI driver isn't running: reinstall loopMIDI, then try again"); break;
            case ERROR_INVALID_NAME: *error = QStringLiteral("Windows won't take this name: try a shorter one, without special characters"); break;
            case ERROR_OLD_WIN_VERSION: *error = QStringLiteral("The virtual MIDI driver needs a newer version of Windows"); break;
            case ERROR_TOO_MANY_SESS: *error = QStringLiteral("The driver can't make any more virtual devices"); break;
            case ERROR_ACCESS_DENIED:
            case ERROR_NOACCESS: *error = QStringLiteral("Windows didn't allow it (no permission)"); break;
            default: *error = QStringLiteral("The virtual MIDI driver refused (error %1)").arg(err); break;
            }
            return false;
        }
        m_ports.insert(name, port);
        return true;
    }
    void closeVirtual(const QString& name) override {
        if (void* p = m_ports.take(name); p && m_vm.close) m_vm.close(p);
    }
    bool sendVirtual(const QString& name, quint32 message) override {
        void* p = m_ports.value(name);
        if (!p) return false;
        BYTE bytes[3] = {BYTE(message & 0xFF), BYTE((message >> 8) & 0xFF), BYTE((message >> 16) & 0xFF)};
        return m_vm.send(p, bytes, 3);
    }

private:
    static void CALLBACK heard(HMIDIIN, UINT msg, DWORD_PTR instance, DWORD_PTR p1, DWORD_PTR) {
        if (msg != MIM_DATA) return;
        auto* self = reinterpret_cast<WindowsBackend*>(instance);
        int note = 0, velocity = 0;
        bool down = false;
        if (!MidiDevices::parse(quint32(p1), &note, &velocity, &down)) return;
        if (self->m_note) self->m_note(note, velocity, down);
    }
    HMIDIIN m_in = nullptr;
    HMIDIOUT m_out = nullptr;
    std::function<void(int, int, bool)> m_note;
    VirtualDriver m_vm;
    QHash<QString, void*> m_ports;
};
#endif

struct NoBackend : MidiDevices::Backend {
    QStringList inputs() override { return {}; }
    QStringList outputs() override { return {}; }
    bool openInput(const QString&, std::function<void(int, int, bool)>, QString* e) override { *e = QStringLiteral("MIDI isn't supported here"); return false; }
    void closeInput() override {}
    bool openOutput(const QString&, QString* e) override { *e = QStringLiteral("MIDI isn't supported here"); return false; }
    void closeOutput() override {}
    bool send(quint32) override { return false; }
    QString driver() override { return {}; }
    bool createVirtual(const QString&, QString* e) override { *e = QStringLiteral("Virtual MIDI isn't supported here"); return false; }
    void closeVirtual(const QString&) override {}
    bool sendVirtual(const QString&, quint32) override { return false; }
};
}

MidiDevices& MidiDevices::instance() {
    static MidiDevices d;
    return d;
}

MidiDevices::MidiDevices() {
#ifdef Q_OS_WIN
    m_backend = std::make_unique<WindowsBackend>();
#else
    m_backend = std::make_unique<NoBackend>();
#endif
    QSettings& s = Paths::settings();
    m_inName = s.value("midi/input").toString();
    m_outName = s.value("midi/output").toString();
    m_toKeys = s.contains("midi/bridge") ? s.value("midi/bridge").toBool() : s.value("midi/mode").toInt() == 2;
    m_virtual = s.value("midi/virtual").toStringList();
    const bool inOn = s.value("midi/inputOn", false).toBool() && !m_inName.isEmpty();
    const bool outOn = s.value("midi/outputOn", false).toBool() && !m_outName.isEmpty();
    m_driver = m_backend->driver();
    reopenVirtual();
    look();
    if (inOn) openInput();
    if (outOn) openOutput();
    KeyListener::instance();
    m_poll.setInterval(kPollMs);
    connect(&m_poll, &QTimer::timeout, this, &MidiDevices::look);
    m_poll.start();
    s_made.store(this, std::memory_order_release);
}

MidiDevices::~MidiDevices() {
    s_made.store(nullptr, std::memory_order_release);
    m_inOpen = false;
    m_outOpen = false;
    if (m_backend) {
        m_backend->closeInput();
        m_backend->closeOutput();
    }
}

void MidiDevices::setBackend(std::unique_ptr<Backend> backend) {
    if (m_inOpen) { m_backend->closeInput(); m_inOpen = false; }
    closeOutputNow(false);
    for (const QString& v : std::as_const(m_virtualOpen)) m_backend->closeVirtual(v);
    m_virtualOpen.clear();
    m_virtualErrors.clear();
    m_backend = std::move(backend);
    m_inStatus = m_outStatus = Status::Off;
    m_inError.clear();
    m_outError.clear();
    m_driver = m_backend->driver();
    reopenVirtual();
    look();
    emit changed();
}

QStringList MidiDevices::outputs() const {
    QStringList all = m_outputs;
    for (const QString& v : m_virtualOpen) all << v + virtualSuffix();
    return all;
}

void MidiDevices::refresh() {
    m_driver = m_backend->driver();
    look();
}

void MidiDevices::look() {
    QStringList ins = m_backend->inputs(), outs = m_backend->outputs();
    for (const QString& v : std::as_const(m_virtual)) {
        ins.removeAll(v);
        outs.removeAll(v);
    }
    bool changedNow = ins != m_inputs || outs != m_outputs;
    m_inputs = ins;
    m_outputs = outs;
    if (m_inOpen && !m_inputs.contains(m_inName)) {
        m_backend->closeInput();
        m_inOpen = false;
        if (onInputLost) PlaybackThread::instance().post([this] { if (onInputLost) onInputLost(); });
        m_inStatus = Status::Waiting;
        m_inError = QStringLiteral("Disconnected. It connects again by itself when it's back");
        changedNow = true;
    } else if (!m_inOpen && m_inStatus == Status::Waiting && m_inputs.contains(m_inName)) {
        openInput();
        changedNow = false;
    }
    const bool virtualOut = m_outName.endsWith(virtualSuffix());
    const bool outThere = virtualOut ? m_virtualOpen.contains(m_outName.chopped(virtualSuffix().size())) : m_outputs.contains(m_outName);
    if (m_outOpen && !outThere) {
        closeOutputNow(true);
        m_outStatus = Status::Waiting;
        m_outError = QStringLiteral("Disconnected. It connects again by itself when it's back");
        changedNow = true;
    } else if (!m_outOpen && m_outStatus == Status::Waiting && outThere) {
        openOutput();
        changedNow = false;
    }
    if (changedNow) emit changed();
}

void MidiDevices::saveChoices() {
    QSettings& s = Paths::settings();
    s.setValue("midi/input", m_inName);
    s.setValue("midi/inputOn", m_inStatus != Status::Off);
    s.setValue("midi/output", m_outName);
    s.setValue("midi/outputOn", m_outStatus != Status::Off);
    s.setValue("midi/bridge", m_toKeys.load());
    s.remove("midi/mode");
    s.remove("midi/midiOnly");
    s.setValue("midi/virtual", m_virtual);
}

void MidiDevices::connectInput(const QString& name) {
    if (name.isEmpty()) return;
    if (m_inOpen) {
        m_backend->closeInput();
        m_inOpen = false;
        if (onInputLost) PlaybackThread::instance().post([this] { if (onInputLost) onInputLost(); });
    }
    m_inName = name;
    openInput();
}

void MidiDevices::openInput() {
    m_inError.clear();
    {
        QMutexLocker lock(&m_inLock);
        m_inDown.clear();
    }
    if (!m_inputs.contains(m_inName)) {
        m_inStatus = Status::Waiting;
        m_inError = QStringLiteral("Not connected to this PC. It connects by itself when it's plugged in");
    } else {
        QString error;
        const bool ok = m_backend->openInput(m_inName, [this](int note, int velocity, bool down) {
            const qint64 at = KeyListener::nowMs();
            {
                QMutexLocker lock(&m_inLock);
                if (down) {
                    if (!m_inDown.contains(note)) m_inDown << note;
                } else {
                    if (!m_inDown.contains(note)) return;
                    m_inDown.removeAll(note);
                }
            }
            PlaybackThread::instance().post([this, note, velocity, down, at] { if (onNote) onNote(note, velocity, down, at); });
            QMetaObject::invokeMethod(this, [this, note, down] { emit inputNote(note, down); }, Qt::QueuedConnection);
        }, &error);
        m_inOpen = ok;
        m_inStatus = ok ? Status::Connected : Status::Failed;
        m_inError = error;
    }
    saveChoices();
    emit changed();
}

void MidiDevices::disconnectInput() {
    if (m_inOpen) {
        m_backend->closeInput();
        m_inOpen = false;
        if (onInputLost) PlaybackThread::instance().post([this] { if (onInputLost) onInputLost(); });
    }
    m_inStatus = Status::Off;
    m_inError.clear();
    saveChoices();
    emit changed();
}

void MidiDevices::connectOutput(const QString& name) {
    if (name.isEmpty()) return;
    closeOutputNow(false);
    m_outName = name;
    openOutput();
}

void MidiDevices::openOutput() {
    m_outError.clear();
    const bool isVirtual = m_outName.endsWith(virtualSuffix());
    const QString base = isVirtual ? m_outName.chopped(virtualSuffix().size()) : m_outName;
    if (isVirtual ? !m_virtualOpen.contains(base) : !m_outputs.contains(m_outName)) {
        m_outStatus = Status::Waiting;
        m_outError = isVirtual ? QStringLiteral("This virtual output isn't open: create it again, or choose another output")
                               : QStringLiteral("Not connected to this PC. It connects by itself when it's plugged in");
    } else {
        QString error;
        bool ok = true;
        {
            QMutexLocker lock(&m_outLock);
            m_outVirtual = isVirtual;
            m_outPort = base;
            if (!isVirtual) ok = m_backend->openOutput(m_outName, &error);
        }
        m_outOpen = ok;
        m_outStatus = ok ? Status::Connected : Status::Failed;
        m_outError = error;
    }
    saveChoices();
    emit changed();
}

void MidiDevices::closeOutputNow(bool keepWanted) {
    if (m_outOpen) {
        auto& pt = PlaybackThread::instance();
        if (pt.onThread()) releaseAll();
        else pt.run([this] { releaseAll(); });
        QMutexLocker lock(&m_outLock);
        m_outOpen = false;
        if (!m_outVirtual) m_backend->closeOutput();
    }
    if (!keepWanted) {
        m_outStatus = Status::Off;
        m_outError.clear();
    }
}

void MidiDevices::disconnectOutput() {
    closeOutputNow(false);
    saveChoices();
    emit changed();
}

void MidiDevices::setInputToKeys(bool on) {
    if (on == m_toKeys.load()) return;
    m_toKeys = on;
    saveChoices();
    emit changed();
}

void MidiDevices::reportOutsideBridge(int note) {
    QMetaObject::invokeMethod(this, [this, note] { emit outsideBridge(note); }, Qt::QueuedConnection);
}

void MidiDevices::reopenVirtual() {
    for (const QString& v : std::as_const(m_virtual)) {
        if (m_virtualOpen.contains(v)) continue;
        QString error;
        if (m_backend->createVirtual(v, &error)) { m_virtualOpen << v; m_virtualErrors.remove(v); }
        else m_virtualErrors.insert(v, error);
    }
}

bool MidiDevices::createVirtual(const QString& rawName, QString* error) {
    const QString name = rawName.simplified();
    QString err;
    if (name.isEmpty()) err = QStringLiteral("Give it a name");
    else if (name.size() > 31) err = QStringLiteral("31 characters at most (Windows lists no longer names)");
    else if (m_virtual.contains(name, Qt::CaseInsensitive)) err = QStringLiteral("You already have a virtual output of this name");
    else if (m_inputs.contains(name, Qt::CaseInsensitive) || m_outputs.contains(name, Qt::CaseInsensitive))
        err = QStringLiteral("A MIDI device of this name already exists: choose another name");
    else if (m_backend->createVirtual(name, &err)) {
        m_virtual << name;
        m_virtualOpen << name;
        m_virtualErrors.remove(name);
        saveChoices();
        look();
        emit changed();
        return true;
    }
    if (error) *error = err;
    return false;
}

void MidiDevices::removeVirtual(const QString& name) {
    if (!m_virtual.contains(name)) return;
    if (m_outName == name + virtualSuffix() && m_outOpen) closeOutputNow(false);
    if (m_outName == name + virtualSuffix()) { m_outStatus = Status::Off; m_outError.clear(); }
    m_backend->closeVirtual(name);
    m_virtual.removeAll(name);
    m_virtualOpen.removeAll(name);
    m_virtualErrors.remove(name);
    saveChoices();
    look();
    emit changed();
}

void MidiDevices::send(quint32 message) {
    bool ok;
    {
        QMutexLocker lock(&m_outLock);
        if (!m_outOpen) return;
        ok = m_outVirtual ? m_backend->sendVirtual(m_outPort, message) : m_backend->send(message);
    }
    if (!ok) {
        if (!m_lookAsked.exchange(true)) QMetaObject::invokeMethod(this, [this] { m_lookAsked = false; look(); }, Qt::QueuedConnection);
        return;
    }
    const qint64 now = KeyListener::nowMs();
    if ((message & 0xF0) == 0x90 && now - m_lastOutSignal.load() > 80) {
        m_lastOutSignal = now;
        QMetaObject::invokeMethod(this, [this] { emit outputNote(); }, Qt::QueuedConnection);
    }
}

void MidiDevices::noteOff(int note) {
    send(0x80u | quint32(note) << 8);
    m_sounding.remove(note);
    m_soundingCount = int(m_sounding.size());
}

void MidiDevices::press(int note, int velocity, quint64 owner, qint64 dueUs) { pressNow(note, velocity, owner, dueUs); }

void MidiDevices::release(int note, quint64 owner) { releaseNow(note, owner); }

void MidiDevices::releaseOwner(quint64 owner) { releaseOwnerNow(owner); }

void MidiDevices::pressNow(int note, int velocity, quint64 owner, qint64 dueUs) {
    if (!m_outOpen || note < 0 || note > 127) return;
    velocity = std::clamp(velocity, 1, 127);
    const qint64 due = dueUs > 0 ? dueUs : kHeld;
    if (auto it = m_sounding.find(note); it != m_sounding.end()) {
        if (noDoubles.load() && it->keyDown) {
            if (due > it->dueUs) {
                it->owner = owner;
                it->dueUs = due;
                if (dueUs > 0) PlaybackThread::instance().at(dueUs, PlaybackThread::Release, [this, note, owner] { releaseNow(note, owner); });
            }
            return;
        }
        noteOff(note);
    }
    send(0x90u | quint32(note) << 8 | quint32(velocity) << 16);
    m_sounding.insert(note, Sounding{owner, due, true, ++m_serial});
    m_soundingCount = int(m_sounding.size());
    if (dueUs > 0) PlaybackThread::instance().at(dueUs, PlaybackThread::Release, [this, note, owner] { releaseNow(note, owner); });
}

void MidiDevices::releaseNow(int note, quint64 owner) {
    const auto it = m_sounding.find(note);
    if (it == m_sounding.end() || it->owner != owner || !it->keyDown) return;
    if (sustain.load() && pedal.load()) {
        it->keyDown = false;
        const quint64 serial = it->serial;
        const qint64 until = PlaybackThread::nowUs() + qint64(std::max(1, sustainCutoffMs.load())) * 1000;
        PlaybackThread::instance().at(until, PlaybackThread::Release, [this, note, serial] {
            const auto s = m_sounding.constFind(note);
            if (s != m_sounding.constEnd() && s->serial == serial && !s->keyDown) noteOff(note);
        });
        return;
    }
    noteOff(note);
}

void MidiDevices::releaseOwnerNow(quint64 owner) {
    QVector<int> notes;
    for (auto it = m_sounding.cbegin(); it != m_sounding.cend(); ++it)
        if (it->owner == owner && it->keyDown) notes << it.key();
    for (int n : notes) releaseNow(n, owner);
}

void MidiDevices::releaseAll() {
    const QList<int> notes = m_sounding.keys();
    for (int n : notes) noteOff(n);
    movePedal(false);
    m_speed.reset();
}

int MidiDevices::strike(qint64 nowUs) { return speedVelocity.load() ? m_speed.strike(nowUs) : defaultVelocity.load(); }

void MidiDevices::setSpeed(const Velocity::Settings& s) {
    const bool on = s.on && s.mode == Velocity::Mode::Speed;
    auto apply = [this, s, on] { m_speed.configure(s); if (!on) m_speed.reset(); speedVelocity = on; };
    if (PlaybackThread::instance().onThread()) apply();
    else PlaybackThread::instance().post(apply);
}

void MidiDevices::movePedal(bool down) {
    if (!m_outOpen) { m_pedalDown = false; return; }
    if (down == m_pedalDown) return;
    m_pedalDown = down;
    send(0xB0u | 64u << 8 | (down ? 127u : 0u) << 16);
}

void MidiDevices::endSustain() {
    QVector<int> held;
    for (auto it = m_sounding.cbegin(); it != m_sounding.cend(); ++it)
        if (!it->keyDown) held << it.key();
    for (int n : held) noteOff(n);
}

bool MidiDevices::parse(quint32 message, int* note, int* velocity, bool* down) {
    const quint32 status = message & 0xF0;
    if (status != 0x90 && status != 0x80) return false;
    *note = int((message >> 8) & 0x7F);
    *velocity = int((message >> 16) & 0x7F);
    *down = status == 0x90 && *velocity > 0;
    return true;
}

QString MidiDevices::statusText(Status s) {
    switch (s) {
    case Status::Connected: return QStringLiteral("Connected");
    case Status::Waiting: return QStringLiteral("Waiting for it");
    case Status::Failed: return QStringLiteral("Couldn't connect");
    case Status::Off: break;
    }
    return QStringLiteral("Not connected");
}
