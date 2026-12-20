#pragma once
#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QSet>
#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>
#include <functional>

#include "core/OctaveMarks.h"

class QPainter;
class RollView;
class SheetDocument;
namespace Timing { struct Plan; }
namespace Notation { struct Event; }
namespace Transcribe { class Preview; }

struct PianoLayout {
    int lo = 0, hi = 60;
    double left = 0, width = 0;
    double whiteW = 0, blackW = 0;
    static PianoLayout make(int lo, int hi, double left, double width);
    bool contains(int pitch) const { return pitch >= lo && pitch <= hi; }
    double x(int pitch) const;
    double w(int pitch) const;
    double center(int pitch) const { return x(pitch) + w(pitch) / 2; }
    QVector<double> m_x;
};

class SoundingKeys : public QObject {
    Q_OBJECT
public:
    static SoundingKeys& instance();
    static constexpr quint32 kPreviewSource = 0x10000;
    struct Press { int pitch; int role; int index; qint64 down; qint64 up; quint32 vk; qint64 sustain = 0; };
    const QHash<int, int>& active() const { return m_active; }
    const QHash<int, double>& levels() const { return m_level; }
    bool isActive(int pitch) const { return m_active.contains(pitch); }
    double level(int pitch) const { return m_level.value(pitch, 0.0); }
    int role(int pitch) const { return m_role.value(pitch, 0); }
    bool animating() const { return !m_level.isEmpty() || !m_active.isEmpty(); }
    bool easing() const { return m_tick.isActive(); }
    int lastIndex() const { return m_lastIndex; }
    qint64 sinceLastMs() const { return m_lastIndex < 0 ? 0 : m_clock.elapsed() - m_lastAt; }
    struct Started { qint64 at = 0, until = 0; };
    const QHash<int, Started>& startedNotes() const { return m_started; }
    bool ringing() const;
    const QVector<Press>& history() const { return m_history; }
    qint64 nowMs() const { return m_clock.elapsed(); }
    bool heldBy(int pitch, int index) const;
    bool playedWithin(qint64 ms) const;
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
    qint64 litUntil(const Press& pr) const;
    int sustainFor(int index, int pitch) const;
    QVector<Press> m_history;
    QHash<int, int> m_active, m_role;
    QHash<int, QPair<int, int>> m_noteOf;
    QHash<int, double> m_level;
    QHash<quint32, int> m_physical;
    QElapsedTimer m_clock;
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
    bool start(int fromIndex = -1, QString* error = nullptr);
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
    QVector<Ev> m_events;
    int m_next = 0;
    int m_position = 0;
    bool m_playing = false;
    bool m_sound = false;
    double m_fromMs = 0, m_endMs = 0;
    QElapsedTimer m_clock;
    QTimer m_timer;
    QSet<int> m_soundDown;
    Transcribe::Preview* m_out = nullptr;
};

namespace PianoKeys {
struct Cache {
    QPixmap white, black;
    QSize size;
    qreal dpr = 0;
    int lo = 0, hi = 0;
    void invalidate() { size = {}; }
};
struct Lit {
    QHash<int, double> level;
    QHash<int, int> active, role;
};
void paintHorizontal(QPainter& p, const PianoLayout& layout, const QRectF& keys, bool playing, Cache* cache = nullptr, const Lit* lit = nullptr);
int soundingMs(const Timing::Plan& plan, int index);
int keySoundingMs(const Timing::Plan& plan, const Notation::Event& e, int index, int step, int key);
QColor themeKeyColor(bool black);
void paintNoteStrip(QPainter& p, const PianoLayout& layout, const QRectF& strip, bool playing, const Lit* lit = nullptr);
void paintVertical(QPainter& p, const QRectF& area, int lo, int hi, const std::function<QRectF(int pitch)>& rowFor, bool playing,
                   bool facingRight = true);
double playbackNowMs(const Timing::Plan& plan, bool shown, double endMs);
}

class PianoKeyboard : public QWidget {
    Q_OBJECT
public:
    explicit PianoKeyboard(QWidget* parent = nullptr);
    QRectF stripRect() const;
    void setDocument(SheetDocument* doc);
    void setFill(bool on);
    QSize sizeHint() const override;
    PianoLayout layout() const;
    QRectF keysRect() const;
    double nowMs() const;
    QRectF noteRect(int index, int step = 0, int key = 0) const;
    bool playbackShown() const;
protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent*) override;
    void hideEvent(QHideEvent*) override;
    void changeEvent(QEvent* e) override;
private:
    void applyStyle();
    void syncFrames();
    bool notesMoving() const;
    bool onScreen() const;
    void keysChanged();
    int shownPosition() const;
    double pxPerMs() const;
    int noteDurationMs(int index) const;
    double notesEndMs() const;
    struct Bar { QRectF rect; double held = 0; };
    struct Frame {
        PianoLayout layout;
        double now = 0, scale = 1, hit = 0;
        int position = -1;
        bool playing = false;
        OctaveMarks::Context octave;
    };
    Frame frame() const;
    Bar barFor(int index, int step, int key, const Frame& f) const;
    void marksChanged();
    PianoKeys::Lit litKeys() const;
    void rangeChanged();
    mutable bool m_rangeStale = true, m_endStale = true;
    mutable double m_endMs = 0;
    mutable PianoLayout m_layout;
    OctaveMarks::Context m_octave;
    mutable int m_rangeLo = 0, m_rangeHi = 60;
    QMetaObject::Connection m_docChanged, m_docReloaded;
    QPointer<SheetDocument> m_doc;
    QTimer m_frame;
    bool m_fill = false;
    PianoKeys::Cache m_cache;
    QSet<int> m_litShown;
};
