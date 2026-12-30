#pragma once
#include <QHash>
#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <atomic>
#include "Velocity.h"
#include <functional>
#include <memory>

class MidiDevices : public QObject {
    Q_OBJECT
public:
    enum class Status { Off, Connected, Waiting, Failed };

    struct Backend {
        virtual ~Backend() = default;
        virtual QStringList inputs() = 0;
        virtual QStringList outputs() = 0;
        virtual bool openInput(const QString& name, std::function<void(int note, int velocity, bool down)> note, QString* error) = 0;
        virtual void closeInput() = 0;
        virtual bool openOutput(const QString& name, QString* error) = 0;
        virtual void closeOutput() = 0;
        virtual bool send(quint32 message) = 0;
        virtual QString driver() = 0;
        virtual bool createVirtual(const QString& name, QString* error) = 0;
        virtual void closeVirtual(const QString& name) = 0;
        virtual bool sendVirtual(const QString& name, quint32 message) = 0;
    };

    static MidiDevices& instance();
    static MidiDevices* made() { return s_made.load(std::memory_order_acquire); }
    void setBackend(std::unique_ptr<Backend> backend);

    QStringList inputs() const { return m_inputs; }
    QStringList outputs() const;
    void refresh();

    QString inputName() const { return m_inName; }
    Status inputStatus() const { return m_inStatus; }
    QString inputError() const { return m_inError; }
    void connectInput(const QString& name);
    void disconnectInput();
    std::function<void(int note, int velocity, bool down, qint64 at)> onNote;
    std::function<void()> onInputLost;

    QString outputName() const { return m_outName; }
    Status outputStatus() const { return m_outStatus; }
    QString outputError() const { return m_outError; }
    void connectOutput(const QString& name);
    void disconnectOutput();
    bool outputConnected() const { return m_outOpen.load(); }
    bool keysOff() const { return m_outOpen.load(); }
    bool inputToKeys() const { return m_toKeys.load(); }
    void setInputToKeys(bool on);
    static constexpr int kBridgeLowest = 36, kBridgeHighest = 96;
    static bool bridges(int note) { return note >= kBridgeLowest && note <= kBridgeHighest; }
    void reportOutsideBridge(int note);

    QString driver() const { return m_driver; }
    QStringList virtualOutputs() const { return m_virtual; }
    bool virtualOpen(const QString& name) const { return m_virtualOpen.contains(name); }
    QString virtualError(const QString& name) const { return m_virtualErrors.value(name); }
    bool createVirtual(const QString& name, QString* error);
    void removeVirtual(const QString& name);
    static QString driverUrl() { return QStringLiteral("https://www.tobias-erichsen.de/software/loopmidi.html"); }
    static QString virtualSuffix() { return QStringLiteral(" (shhh)"); }

    void press(int note, int velocity, quint64 owner, qint64 dueUs);
    void release(int note, quint64 owner);
    void releaseOwner(quint64 owner);
    void releaseAll();
    void endSustain();
    void movePedal(bool down);
    int strike(qint64 nowUs);
    void setSpeed(const Velocity::Settings& s);
    std::atomic<bool> noDoubles{false};
    std::atomic<bool> sustain{false};
    std::atomic<bool> pedal{true};
    std::atomic<int> sustainCutoffMs{4000};
    std::atomic<int> defaultVelocity{100};
    std::atomic<bool> speedVelocity{false};
    int soundingCount() const { return m_soundingCount.load(); }

    static QString statusText(Status s);
    static bool parse(quint32 message, int* note, int* velocity, bool* down);

signals:
    void changed();
    void inputNote(int note, bool down);
    void outsideBridge(int note);
    void outputNote();

private:
    static inline std::atomic<MidiDevices*> s_made{nullptr};
    MidiDevices();
    ~MidiDevices() override;
    void look();
    void openInput();
    void openOutput();
    void closeOutputNow(bool keepWanted);
    void saveChoices();
    void send(quint32 message);
    void noteOff(int note);
    void pressNow(int note, int velocity, quint64 owner, qint64 dueUs);
    void releaseNow(int note, quint64 owner);
    void releaseOwnerNow(quint64 owner);
    void reopenVirtual();

    std::unique_ptr<Backend> m_backend;
    QTimer m_poll;
    QStringList m_inputs, m_outputs;
    QString m_inName, m_inError, m_outName, m_outError, m_driver;
    Status m_inStatus = Status::Off, m_outStatus = Status::Off;
    std::atomic<bool> m_lookAsked{false};
    std::atomic<bool> m_outOpen{false}, m_inOpen{false}, m_toKeys{false};
    QMutex m_outLock;
    bool m_outVirtual = false;
    QString m_outPort;
    QStringList m_virtual, m_virtualOpen;
    QHash<QString, QString> m_virtualErrors;

    struct Sounding {
        quint64 owner = 0;
        qint64 dueUs = 0;
        bool keyDown = true;
        quint64 serial = 0;
    };
    QHash<int, Sounding> m_sounding;
    quint64 m_serial = 0;
    bool m_pedalDown = false;
    Velocity::SpeedTracker m_speed;
    std::atomic<int> m_soundingCount{0};
    std::atomic<qint64> m_lastOutSignal{0};
    QMutex m_inLock;
    QVector<int> m_inDown;
};
