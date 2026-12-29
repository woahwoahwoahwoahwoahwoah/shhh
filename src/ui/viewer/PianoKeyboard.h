#pragma once
#include "PianoPainter.h"
#include "core/OctaveMarks.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

class QPainter;
class SheetDocument;
namespace Timing { struct Plan; }
namespace Notation { struct Event; }
namespace Transcribe { class Preview; }

class SoundingKeys : public QObject {
    Q_OBJECT
public:
    static SoundingKeys& instance();
    static constexpr quint32 kPreviewSource = 0x10000;
    static constexpr int kMinLitMs = 90;
    static constexpr double kPressMs = 45;
    struct Press { int pitch; int role; int index; qint64 down; qint64 up; quint32 vk; qint64 sustain = 0; };
    const QHash<int, int>& active() const { return m_active; }
    const QHash<int, double>& levels() const { return m_level; }
    bool isActive(int pitch) const { return m_active.contains(pitch); }
    double level(int pitch) const { return m_level.value(pitch, 0.0); }
    int role(int pitch) const { return m_role.value(pitch, 0); }
    bool animating() const { return !m_level.isEmpty() || !m_active.isEmpty(); }
    bool easing() const { return m_tick.isActive(); }
    int lastIndex() const { return m_lastIndex; }
    qint64 sinceLastMs() const { return m_lastIndex < 0 ? 0 : nowMs() - m_lastAt; }
    struct Started { qint64 at = 0, until = 0; };
    const QHash<int, Started>& startedNotes() const { return m_started; }
    bool ringing() const;
    const QVector<Press>& history() const { return m_history; }
    qint64 nowMs() const { return m_heldAt >= 0 ? m_heldAt : m_clock.elapsed() - m_skipped; }
    bool heldBy(int pitch, int index) const;
    bool playedWithin(qint64 ms) const;
    void hold(bool on);
    bool held() const { return m_heldAt >= 0; }
    static qint64 litUntil(const Press& pr, int keyHold);
    void clear();
    void previewNote(int index);
    void previewDown(int pitch);
    void previewUp(int pitch);
    void previewEnded();
signals:
    void changed();
private:
    SoundingKeys();
    void started(int index);
    void keysDown(const QString& keys, quint32 vk);
    void keyUp(int pitch, quint32 vk);
    void releaseAll();
    void recompute();
    int sustainFor(int index, int pitch) const;
    QVector<Press> m_history;
    QHash<int, int> m_active, m_role;
    QHash<int, QPair<int, int>> m_noteOf;
    QHash<int, double> m_level;
    QHash<quint32, int> m_physical;
    QElapsedTimer m_clock;
    qint64 m_skipped = 0, m_heldAt = -1;
    QTimer m_tick;
    QTimer m_wake;
    qint64 m_lastTick = 0, m_lastAt = 0, m_lastPrune = 0;
    int m_lastIndex = -1;
    int m_sustainIndex = -1;
    QHash<int, Started> m_started;
};

class PianoPreview : public QObject {
    Q_OBJECT
public:
    static PianoPreview& instance();
    bool playing() const { return m_playing; }
    bool paused() const { return m_paused; }
    bool moving() const { return m_playing && !m_paused; }
    bool start(int fromIndex = -1, QString* error = nullptr);
    void pause();
    void resume();
    void stop();
    double nowMs() const;
    int position() const { return m_position; }
    bool sound() const { return m_sound; }
    void setSound(bool on);
signals:
    void changed();
    void positionChanged(int index);
private:
    PianoPreview();
    struct Ev { double at; int kind; int pitch; int index; };
    void tick();
    void silence();
    QVector<Ev> m_events;
    int m_next = 0;
    int m_position = 0;
    bool m_playing = false;
    bool m_paused = false;
    bool m_sound = false;
    double m_fromMs = 0, m_endMs = 0;
    QElapsedTimer m_clock;
    QTimer m_timer;
    QSet<int> m_soundDown;
    Transcribe::Preview* m_out = nullptr;
};

namespace PianoKeys {
int soundingMs(const Timing::Plan& plan, int index);
int keySoundingMs(const Timing::Plan& plan, const Notation::Event& e, int index, int step, int key);
void paintVertical(QPainter& p, const QRectF& area, int lo, int hi, const std::function<QRectF(int pitch)>& rowFor, bool playing,
                   bool facingRight = true);
double playbackNowMs(const Timing::Plan& plan, bool shown, double endMs);
}

class PianoKeyboard : public QWidget {
    Q_OBJECT
public:
    explicit PianoKeyboard(QWidget* parent = nullptr);
    void setDocument(SheetDocument* doc);
    void setFill(bool on);
    void setStyleChoice(int style);
    int styleChoice() const { return m_style; }
    const PianoLook& look() const;
    void setFrozen(bool on);
    bool frozen() const { return m_frozen; }
    QSize sizeHint() const override;
    PianoLayout layout() const;
    QRectF keysRect() const;
    QRectF stripRect() const;
    double nowMs() const;
    QRectF noteRect(int index, int step = 0, int key = 0) const;
    bool playbackShown() const;
    PianoPainter::Scene scene() const;
protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent* e) override;
private:
    struct Moment {
        double now = 0;
        int position = -1;
        bool playing = false;
        qint64 clock = 0;
        int lastIndex = -1;
        QHash<int, SoundingKeys::Started> started;
        QVector<SoundingKeys::Press> history;
    };
    struct Frame {
        PianoLayout layout;
        double scale = 1, hit = 0;
        OctaveMarks::Context octave;
        Moment at;
        double glide = 0;
        int glideFrom = 0;
        double shown = 1;
    };
    struct Bar { QRectF rect; double top = 0, bottom = 0, held = 0; bool any = false; };
    void applyStyle();
    void syncFrames();
    bool notesMoving() const;
    bool lightsMoving() const;
    bool settling() const;
    bool onScreen() const;
    void keysChanged();
    int shownPosition() const;
    double aheadMs() const;
    double pxPerMs() const;
    int noteDurationMs(int index) const;
    double notesEndMs() const;
    Moment moment() const;
    Frame frame() const;
    void ease(Frame& f);
    Bar barFor(int index, int step, int key, const Frame& f) const;
    PianoPainter::Scene sceneFor(const Frame& f) const;
    void marksChanged();
    void rangeChanged();
    QRect lightsRect() const;
    mutable bool m_rangeStale = true, m_endStale = true;
    mutable double m_endMs = 0;
    mutable PianoLayout m_layout;
    OctaveMarks::Context m_octave;
    mutable int m_rangeLo = 0, m_rangeHi = 60;
    QMetaObject::Connection m_docChanged, m_docReloaded;
    QPointer<SheetDocument> m_doc;
    QTimer m_frame;
    QElapsedTimer m_wall;
    qint64 m_easedAt = -1, m_shownFrom = -10000;
    double m_easedNow = 0, m_glide = 0;
    int m_easedPosition = 0, m_glideFrom = 0;
    bool m_fill = false;
    bool m_frozen = false;
    bool m_lightsOnly = false;
    Moment m_still;
    qint64 m_stillTotal = 0;
    int m_style = -1;
    PianoPainter m_painter;
    QSet<int> m_litShown;
};
