#include "SessionFloaters.h"
#include "ui/Pacer.h"
#include "Floaters.h"
#include "core/Autoplayer.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/components/Feedback.h"
#include "core/Paths.h"
#include "core/Bus.h"
#include "core/Notation.h"
#include "core/Recorder.h"
#include "core/Recovery.h"
#include "core/SheetDocument.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/viewer/OctaveMarkPaint.h"
#include "core/MidiDevices.h"
#include "core/Preferences.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/recording/RecordingDialogs.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPointer>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <memory>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <cmath>

namespace {
QString timerText(qint64 ms) {
    ms = std::max<qint64>(0, ms);
    return QStringLiteral("%1:%2.%3").arg(ms / 60000, 2, 10, QLatin1Char('0')).arg((ms / 1000) % 60, 2, 10, QLatin1Char('0')).arg((ms / 100) % 10);
}

QFont digits(int px) {
    QFont f = uiFont(px, QFont::DemiBold, true);
    f.setFeature(QFont::Tag("tnum"), 1);
    return f;
}

const Recording* waitingToSave() { return Recorder::instance().busy() ? nullptr : Recordings::latestUnsaved(); }

class RecordButton : public Interactive {
public:
    RecordButton() {
        setFixedSize(64, 64);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        m_pulse.setInterval(50);
        QObject::connect(&m_pulse, &QTimer::timeout, this, [this] { m_phase = (m_phase + 1) % 60; update(); });
    }
    void sync() {
        const auto s = Recorder::instance().state();
        setToolTip(s == Recorder::State::Idle ? QStringLiteral("Record") : QStringLiteral("Stop, and choose what to keep"));
        setAccessibleName(s == Recorder::State::Idle ? QStringLiteral("Record") : QStringLiteral("Stop"));
        if (s == Recorder::State::Recording && Theme::motion()) { if (!m_pulse.isActive()) m_pulse.start(); }
        else { m_pulse.stop(); m_phase = 0; }
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const auto s = Recorder::instance().state();
        const QPointF c(width() / 2.0, height() / 2.0);
        const QColor away = t.dark ? QColor(Qt::black) : QColor(Qt::white);
        const QColor fill = mix(t.accent, away, isDown() ? 0.2 : 0.1 * m_hover);
        if (s == Recorder::State::Recording) {
            const double k = 0.5 + 0.5 * std::sin(m_phase / 60.0 * 2 * 3.14159265358979);
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.accent, 0.10 + 0.10 * k));
            p.drawEllipse(c, 28.0 + 3.0 * k, 28.0 + 3.0 * k);
            p.setBrush(fill);
            p.drawEllipse(c, 25.0, 25.0);
            p.setBrush(t.onAccent);
            p.drawRoundedRect(QRectF(c.x() - 8, c.y() - 8, 16, 16), 3.5, 3.5);
            return;
        }
        const bool paused = s == Recorder::State::Paused;
        p.setBrush(withAlpha(t.accent, (paused ? 0.10 : 0.05) + 0.05 * m_hover));
        p.setPen(QPen(withAlpha(t.accent, (paused ? 0.7 : 0.28) + 0.2 * m_hover), 1.5));
        p.drawEllipse(c, 25.0, 25.0);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        if (paused) p.drawRoundedRect(QRectF(c.x() - 8, c.y() - 8, 16, 16), 3.5, 3.5);
        else p.drawEllipse(c, 11.0 + m_hover, 11.0 + m_hover);
    }
private:
    QTimer m_pulse;
    int m_phase = 0;
};

class RecorderDisplay : public QWidget {
public:
    RecorderDisplay() { setMinimumHeight(64); }
    static QString stateText() {
        const auto s = Recorder::instance().state();
        return s == Recorder::State::Recording ? QStringLiteral("Recording")
               : s == Recorder::State::Paused  ? QStringLiteral("Paused")
               : waitingToSave()               ? QStringLiteral("Stopped")
                                               : QStringLiteral("Ready");
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        const Palette& t = Theme::p();
        const auto& r = Recorder::instance();
        const bool rec = r.state() == Recorder::State::Recording, paused = r.state() == Recorder::State::Paused;
        const Recording* kept = waitingToSave();
        const QColor tone = rec ? t.accent : paused || kept ? t.text2 : t.text3;
        const QRectF mark(1, 7, 9, 9);
        p.setPen(Qt::NoPen);
        p.setBrush(tone);
        if (rec) p.drawEllipse(mark);
        else if (paused) {
            p.drawRoundedRect(QRectF(mark.left() + 0.5, mark.top(), 3, 9), 1, 1);
            p.drawRoundedRect(QRectF(mark.left() + 5.5, mark.top(), 3, 9), 1, 1);
        } else if (kept) p.drawRoundedRect(mark.adjusted(0.5, 0.5, -0.5, -0.5), 2, 2);
        else {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(tone, 1.5));
            p.drawEllipse(mark.adjusted(0.75, 0.75, -0.75, -0.75));
        }
        p.setFont(uiFont(12, QFont::DemiBold));
        p.setPen(tone);
        p.drawText(QRectF(17, 2, 120, 19), Qt::AlignVCenter | Qt::AlignLeft, stateText());
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        const int n = kept ? int(kept->notes.size()) : r.noteCount();
        p.drawText(QRectF(0, 2, width() - 2, 19), Qt::AlignVCenter | Qt::AlignRight,
                   r.busy() || kept ? QStringLiteral("%1 note%2").arg(n).arg(n == 1 ? "" : "s") : QStringLiteral("shhh and your keys"));
        p.setFont(digits(30));
        p.setPen(rec ? t.text : paused || kept ? t.text2 : t.text3);
        p.drawText(QRectF(0, 22, width(), height() - 22), Qt::AlignVCenter | Qt::AlignLeft, timerText(kept ? kept->duration : r.elapsedMs()));
    }
};

class RecorderPill : public Button {
public:
    RecorderPill(const QString& text, const QString& icon, bool filled) : Button(text, icon, filled ? Primary : Secondary, true), m_filled(filled) {
        m_height = 30;
        m_font = uiFont(12, filled ? QFont::DemiBold : QFont::Medium);
        updateGeometry();
    }
    QSize sizeHint() const override {
        return {QFontMetrics(m_font).horizontalAdvance(text()) + 16 + 6 + 26, m_height};
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const double round = Corner::Button * t.radius;
        const QColor away = t.dark ? QColor(Qt::black) : QColor(Qt::white);
        const QColor ink = m_filled ? t.onAccent : mix(t.accent, t.text, 0.3);
        if (m_filled) {
            p.setPen(Qt::NoPen);
            p.setBrush(mix(t.accent, away, isDown() ? 0.2 : 0.1 * m_hover));
        } else {
            p.setPen(QPen(withAlpha(t.accent, 0.22 + 0.16 * m_hover), 1));
            p.setBrush(withAlpha(t.accent, 0.08 + 0.06 * m_hover + (isDown() ? 0.05 : 0.0)));
        }
        p.drawRoundedRect(r, round, round);
        p.setFont(m_font);
        const int tw = QFontMetrics(m_font).horizontalAdvance(text());
        const double x = (width() - (16 + 6 + tw)) / 2.0;
        Icons::draw(p, m_icon, ink, x, (height() - 16) / 2.0, 16, 1.8);
        p.setPen(ink);
        p.drawText(QRectF(x + 22, 0, tw + 2, height()), Qt::AlignVCenter, text());
    }
private:
    bool m_filled;
};

class ActivityMeter : public QWidget {
public:
    ActivityMeter() {
        setFixedHeight(20);
        m_fall.setInterval(33);
        QObject::connect(&m_fall, &QTimer::timeout, this, [this] {
            bool any = false;
            for (double& l : m_levels) { l *= 0.86; if (l < 0.02) l = 0; any |= l > 0; }
            update();
            if (!any) m_fall.stop();
        });
    }
    void hit(int pitch) {
        const int bar = std::clamp((pitch - 36) * int(m_levels.size()) / 61, 0, int(m_levels.size()) - 1);
        for (int d = -2; d <= 2; ++d) {
            const int i = bar + d;
            if (i < 0 || i >= int(m_levels.size())) continue;
            m_levels[size_t(i)] = std::max(m_levels[size_t(i)], d == 0 ? 1.0 : std::abs(d) == 1 ? 0.6 : 0.3);
        }
        if (!m_fall.isActive()) m_fall.start();
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const int n = int(m_levels.size());
        const double gap = 4, w = (width() - gap * (n - 1)) / n;
        const bool live = Recorder::instance().state() == Recorder::State::Recording;
        for (int i = 0; i < n; ++i) {
            const double l = m_levels[size_t(i)];
            const double h = 3 + (height() - 3) * l;
            const QRectF bar(i * (w + gap), (height() - h) / 2, w, h);
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.accent, l > 0 ? 0.45 + 0.55 * l : live ? 0.32 : 0.14));
            p.drawRoundedRect(bar, 1.5, 1.5);
        }
    }
private:
    std::array<double, 32> m_levels{};
    QTimer m_fall;
};
}

void buildRecorderFloater(FloaterWindow* w, QVBoxLayout* body) {
    body->setSpacing(10);
    auto* top = new QHBoxLayout;
    top->setSpacing(14);
    auto* record = new RecordButton;
    record->setObjectName("recorderRecord");
    auto* display = new RecorderDisplay;
    display->setObjectName("recorderDisplay");
    top->addWidget(record, 0, Qt::AlignVCenter);
    top->addWidget(display, 1);
    body->addLayout(top);
    auto* meter = new ActivityMeter;
    meter->setObjectName("recorderMeter");
    body->addWidget(meter);
    auto* row = new QHBoxLayout;
    row->setSpacing(10);
    auto* pause = new RecorderPill(QStringLiteral("Resume"), "play", false);
    pause->setObjectName("recorderPause");
    pause->setFixedWidth(pause->sizeHint().width());
    auto* last = makeLabel({}, 11, QFont::Normal, "3");
    last->setObjectName("recorderInfo");
    last->setFont(sheetFont(11));
    last->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* list = new Button(QStringLiteral("Recordings"), "list", Button::Ghost, true);
    list->setObjectName("recorderRecordings");
    list->setToolTip(QStringLiteral("Recordings: listen, open, make sheets, delete"));
    list->setAccessibleName(QStringLiteral("Recordings"));
    auto* saveSheet = new RecorderPill(QStringLiteral("Save sheet"), "sheets", true);
    saveSheet->setObjectName("recorderSaveSheet");
    saveSheet->setToolTip(QStringLiteral("Make the latest recording a sheet, under a name you choose"));
    saveSheet->hide();
    auto* pendingName = new ElidedLabel;
    pendingName->setObjectName("recorderUnsaved");
    pendingName->setElideMode(Qt::ElideRight);
    pendingName->setFont(uiFont(12));
    pendingName->setProperty("tone", "2");
    pendingName->setMinimumWidth(30);
    pendingName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    pendingName->hide();
    for (QWidget* b : std::initializer_list<QWidget*>{pause, list, saveSheet}) b->setFocusPolicy(Qt::NoFocus);
    row->addWidget(pause);
    row->addWidget(saveSheet);
    row->addWidget(last, 1);
    row->addWidget(pendingName, 1);
    row->addWidget(list);
    body->addLayout(row);
    QObject::connect(record, &QAbstractButton::clicked, w, [w] { Recordings::toggle(w); });
    QObject::connect(pause, &QAbstractButton::clicked, w, [] { Recordings::pauseOrResume(); });
    QObject::connect(list, &QAbstractButton::clicked, w, [w] { RecordingsDialog::showFor(w); });
    QObject::connect(saveSheet, &QAbstractButton::clicked, w, [w] {
        if (const Recording* r = Recordings::latestUnsaved()) Recordings::saveSheet(w, r->id);
    });
    auto keys = std::make_shared<QString>();
    auto sync = [record, display, pause, last, keys, saveSheet, pendingName, list] {
        const auto& r = Recorder::instance();
        record->sync();
        display->update();
        display->setAccessibleName(RecorderDisplay::stateText());
        const Recording* pending = waitingToSave();
        pause->setVisible(!pending);
        saveSheet->setVisible(pending);
        pause->setEnabled(r.busy());
        pause->setText(r.state() == Recorder::State::Paused ? QStringLiteral("Resume") : QStringLiteral("Pause"));
        pause->setIconName(r.state() == Recorder::State::Paused ? "play" : "pause");
        last->setVisible(!pending);
        pendingName->setVisible(pending);
        list->setText(pending ? QString() : QStringLiteral("Recordings"));
        list->updateGeometry();
        if (pending) {
            pendingName->setFullText(pending->name);
            pendingName->setToolTip(QStringLiteral("“%1” is kept in Recordings, not yet a sheet").arg(pending->name));
            return;
        }
        last->setText(r.busy() && !keys->isEmpty() ? *keys : QString());
        last->setToolTip(keys->isEmpty() ? QString() : QStringLiteral("The last keys recorded"));
    };
    auto* tick = new QTimer(w);
    tick->setInterval(100);
    QObject::connect(tick, &QTimer::timeout, w, [sync] { sync(); });
    auto runTick = [tick] { if (Recorder::instance().busy()) tick->start(); else tick->stop(); };
    runTick();
    QObject::connect(&Recorder::instance(), &Recorder::stateChanged, w, [sync, keys, runTick] { keys->clear(); sync(); runTick(); });
    QObject::connect(&RecordingStore::instance(), &RecordingStore::changed, w, [sync] { sync(); });
    QObject::connect(&SheetStore::instance(), &SheetStore::changed, w, [sync] { sync(); });
    QObject::connect(&Recorder::instance(), &Recorder::noteRecorded, w, [keys, meter, sync](const RecordedNote& n) {
        *keys = (keys->size() >= 18 ? keys->right(17) : *keys) + n.key;
        meter->hit(n.pitch);
        sync();
    });
    sync();
}

namespace {
constexpr int kPad = 14;
double lineHeight(const QFontMetrics& fm) { return std::ceil(fm.height() * 1.6); }
}

CurrentSheetView::CurrentSheetView(QWidget* parent) : QWidget(parent) {
    QSizePolicy sp(QSizePolicy::Preferred, QSizePolicy::Preferred);
    sp.setHeightForWidth(true);
    setSizePolicy(sp);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    connect(&Autoplayer::instance(), &Autoplayer::loopChanged, this, [this] { if (m_interactive) update(); });
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::sheetChanged, this, &CurrentSheetView::rebuild);
    connect(&ap, &Autoplayer::planChanged, this, &CurrentSheetView::rebuild);
    Pacer::onNotes(this, [this] {
        update();
        const QRectF r = noteRect(Autoplayer::instance().position());
        if (!r.isNull()) emit currentMoved(r.toAlignedRect());
    });
    connect(&ap, &Autoplayer::stateChanged, this, [this] { update(); });
    connect(&Theme::instance(), &Theme::changed, this, [this] { update(); });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] { rebuildMarks(); });
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, [this] { rebuildMarks(); });
    rebuild();
}

void CurrentSheetView::rebuildMarks() {
    const OctaveMarks::Context octave = OctaveMarks::Context::current();
    if (octave == m_octave && m_prefix.size() == m_text.size() + 1) return;
    m_octave = octave;
    QHash<int, int> next;
    for (const auto& [at, offset] : OctaveMarks::inText(Autoplayer::instance().sheet(), m_text, octave)) next.insert(at, offset);
    if (next == m_marks && m_prefix.size() == m_text.size() + 1) return;
    m_marks = next;
    const QFontMetrics fm(sheetFont(14));
    const double cw = std::max(1, fm.horizontalAdvance(QLatin1Char('M')));
    m_prefix.resize(m_text.size() + 1);
    m_prefix[0] = 0;
    for (int i = 0; i < m_text.size(); ++i)
        m_prefix[i + 1] = m_prefix[i] + cw + OctaveMarks::superscriptWidth(m_marks.value(i), 14);
    m_laidOutWidth = -1;
    updateGeometry();
    update();
}

double CurrentSheetView::xAt(int rowStart, int index) const {
    const int a = std::clamp(rowStart, 0, int(m_prefix.size()) - 1), b = std::clamp(index, 0, int(m_prefix.size()) - 1);
    return kPad + (m_prefix.isEmpty() ? 0.0 : m_prefix[b] - m_prefix[a]);
}

void CurrentSheetView::rebuild() {
    const auto& ap = Autoplayer::instance();
    const QString before = m_text;
    m_text = ap.displayText();
    if (m_text != before && !m_selected.isEmpty()) {
        m_selected.clear();
        m_anchor = -1;
        emit selectionChanged();
    }
    m_syntax.clear();
    for (Notation::Syntax s : Notation::parse(m_text).syntax) m_syntax << int(s);
    m_spans.clear();
    for (const Notation::Event& e : ap.sheet().events) {
        const int start = std::clamp(e.start, 0, int(m_text.size()));
        m_spans << qMakePair(start, std::clamp(e.length, 0, int(m_text.size()) - start));
    }
    m_prefix.clear();
    rebuildMarks();
    m_laidOutWidth = -1;
    updateGeometry();
    update();
}

void CurrentSheetView::layoutFor(int width) const {
    const QFontMetrics fm(sheetFont(14));
    const double cw = std::max(1, fm.horizontalAdvance(QLatin1Char('M')));
    m_cols = std::max(8, int((width - 2 * kPad) / cw));
    const double room = m_cols * cw;
    m_rows.clear();
    int lineStart = 0;
    while (lineStart <= m_text.size()) {
        int lineEnd = int(m_text.indexOf(QLatin1Char('\n'), lineStart));
        if (lineEnd < 0) lineEnd = int(m_text.size());
        int at = lineStart;
        do {
            int len = 0;
            while (at + len < lineEnd && (len == 0 || xAt(at, at + len + 1) - kPad <= room)) ++len;
            if (at + len < lineEnd) {
                const int space = int(m_text.lastIndexOf(QLatin1Char(' '), at + len));
                if (space > at) len = space - at;
            }
            m_rows << Row{at, len};
            at += len;
            if (at < lineEnd && m_text[at] == QLatin1Char(' ')) ++at;
        } while (at < lineEnd);
        lineStart = lineEnd + 1;
        if (lineEnd >= m_text.size()) break;
    }
    m_laidOutWidth = width;
}

int CurrentSheetView::lineCount() const {
    if (m_laidOutWidth != width()) layoutFor(std::max(120, width()));
    return int(m_rows.size());
}

int CurrentSheetView::heightForWidth(int w) const {
    if (m_text.trimmed().isEmpty()) return 80;
    layoutFor(std::max(120, w));
    const QFontMetrics fm(sheetFont(14));
    return int(2 * kPad + m_rows.size() * lineHeight(fm));
}

QSize CurrentSheetView::sizeHint() const { return QSize(320, heightForWidth(320)); }

void CurrentSheetView::resizeEvent(QResizeEvent*) { layoutFor(std::max(120, width())); }

QPointF CurrentSheetView::charPos(int index) const {
    if (m_laidOutWidth != width()) layoutFor(std::max(120, width()));
    const QFontMetrics fm(sheetFont(14));
    const double lh = lineHeight(fm);
    for (int r = 0; r < m_rows.size(); ++r) {
        const Row& row = m_rows[r];
        if (index >= row.start && index < row.start + std::max(1, row.length))
            return QPointF(xAt(row.start, index), kPad + r * lh);
    }
    return QPointF(-1, -1);
}

QRectF CurrentSheetView::noteRect(int index) const {
    if (index < 0 || index >= m_spans.size()) return {};
    const QPointF at = charPos(m_spans[index].first);
    if (at.x() < 0) return {};
    const QFontMetrics fm(sheetFont(14));
    const int from = m_spans[index].first;
    return QRectF(at, QSizeF(std::max(1.0, xAt(from, from + std::max(1, m_spans[index].second)) - kPad), lineHeight(fm)));
}

void CurrentSheetView::setInteractive(bool on) {
    m_interactive = on;
    setAttribute(Qt::WA_TransparentForMouseEvents, !on);
    setMouseTracking(on);
    if (!on) { setHover(-1); unsetCursor(); setSelection({}); }
    update();
}

QList<int> CurrentSheetView::selection() const {
    QList<int> out(m_selected.begin(), m_selected.end());
    std::sort(out.begin(), out.end());
    return out;
}

void CurrentSheetView::setSelection(const QList<int>& notes) {
    QSet<int> next;
    for (const int i : notes) if (i >= 0 && i < m_spans.size()) next.insert(i);
    if (next == m_selected) return;
    m_selected = next;
    if (m_selected.isEmpty()) m_anchor = -1;
    update();
    emit selectionChanged();
}

QString CurrentSheetView::selectionText() const {
    const auto& events = Autoplayer::instance().sheet().events;
    QStringList parts;
    for (const int i : selection()) if (i < events.size()) parts << events[i].display();
    return parts.join(QLatin1Char(' '));
}

int CurrentSheetView::noteAt(const QPointF& pos) const {
    if (m_text.isEmpty()) return -1;
    if (m_laidOutWidth != width()) layoutFor(std::max(120, width()));
    const QFontMetrics fm(sheetFont(14));
    const double lh = lineHeight(fm);
    const int r = int(std::floor((pos.y() - kPad) / lh));
    if (r < 0 || r >= m_rows.size()) return -1;
    const Row& row = m_rows[r];
    if (pos.x() < kPad) return -1;
    int col = 0;
    while (col < row.length && xAt(row.start, row.start + col + 1) <= pos.x()) ++col;
    if (col >= row.length) return -1;
    const int at = row.start + col;
    auto it = std::upper_bound(m_spans.begin(), m_spans.end(), at, [](int pos, const QPair<int, int>& span) { return pos < span.first; });
    if (it == m_spans.begin()) return -1;
    --it;
    return at < it->first + std::max(1, it->second) ? int(it - m_spans.begin()) : -1;
}

void CurrentSheetView::setHover(int index) {
    if (index == m_hover) return;
    m_hover = index;
    if (index < 0) {
        setToolTip({});
        unsetCursor();
    } else {
        const auto& ap = Autoplayer::instance();
        QStringList names;
        if (index < ap.sheet().events.size())
            for (const auto& st : ap.sheet().events[index].steps)
                for (const QChar c : st.keys) names << Notation::noteName(Notation::pitchOf(c));
        setToolTip(QStringLiteral("Note %1 · %2%3\nClick: select (Shift: a run, Ctrl: add) · Double-click: play from here · Right-click: more")
                       .arg(QString::number(index + 1), index < ap.sheet().events.size() ? ap.sheet().events[index].display() : QString(),
                            names.isEmpty() ? QString() : QStringLiteral(" (") + names.join(QLatin1Char(' ')) + QStringLiteral(")")));
        setCursor(Qt::PointingHandCursor);
    }
    update();
}

void CurrentSheetView::mouseMoveEvent(QMouseEvent* e) {
    if (m_interactive) setHover(noteAt(e->position()));
    QWidget::mouseMoveEvent(e);
}

void CurrentSheetView::leaveEvent(QEvent* e) {
    setHover(-1);
    QWidget::leaveEvent(e);
}

void CurrentSheetView::mousePressEvent(QMouseEvent* e) {
    if (!m_interactive || e->button() != Qt::LeftButton) { QWidget::mousePressEvent(e); return; }
    const int i = noteAt(e->position());
    if (i < 0) {
        if (!(e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier))) setSelection({});
        return;
    }
    if ((e->modifiers() & Qt::ShiftModifier) && m_anchor >= 0) {
        QList<int> run;
        for (int k = std::min(m_anchor, i); k <= std::max(m_anchor, i); ++k) run << k;
        setSelection(run);
    } else if (e->modifiers() & Qt::ControlModifier) {
        QList<int> now = selection();
        if (now.contains(i)) now.removeAll(i);
        else now << i;
        m_anchor = i;
        setSelection(now);
    } else {
        m_anchor = i;
        setSelection({i});
    }
    emit noteClicked(i);
}

void CurrentSheetView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (!m_interactive || e->button() != Qt::LeftButton) { QWidget::mouseDoubleClickEvent(e); return; }
    const int i = noteAt(e->position());
    if (i >= 0) emit noteActivated(i);
}

void CurrentSheetView::contextMenuEvent(QContextMenuEvent* e) {
    if (!m_interactive) { QWidget::contextMenuEvent(e); return; }
    emit noteMenuRequested(noteAt(e->pos()), e->globalPos());
}

void CurrentSheetView::paintEvent(QPaintEvent* e) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const auto& ap = Autoplayer::instance();
    if (m_text.trimmed().isEmpty()) {
        p.setPen(t.text3);
        p.setFont(uiFont(12));
        p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                   ap.sheetId().isEmpty() && !ap.hasDraft() ? QStringLiteral("No sheet loaded") : QStringLiteral("This sheet is empty"));
        return;
    }
    if (m_laidOutWidth != width()) layoutFor(std::max(120, width()));
    const QFont font = sheetFont(14);
    p.setFont(font);
    const QFontMetrics fm(font);
    const double cw = fm.horizontalAdvance(QLatin1Char('M')), lh = lineHeight(fm);
    const bool done = ap.state() == Autoplayer::State::Finished;
    const int pos = ap.position();
    const int playedUpTo = done ? int(m_text.size()) : pos < m_spans.size() ? m_spans[pos].first : int(m_text.size());
    const int curStart = !done && pos < m_spans.size() ? m_spans[pos].first : -1;
    const int curEnd = curStart >= 0 ? curStart + m_spans[pos].second : -1;
    const bool loopShown = m_interactive && ap.hasLoop() && ap.loopLast() < m_spans.size();
    const int loopStart = loopShown ? m_spans[ap.loopFirst()].first : -1;
    const int loopEnd = loopShown ? m_spans[ap.loopLast()].first + m_spans[ap.loopLast()].second : -1;
    const int hoverStart = m_interactive && m_hover >= 0 && m_hover < m_spans.size() ? m_spans[m_hover].first : -1;
    if (m_interactive && !m_selected.isEmpty()) {
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(t.accent, t.dark ? 0.26 : 0.2));
        for (const int i : m_selected) {
            if (i >= m_spans.size()) continue;
            const int s0 = m_spans[i].first, s1 = s0 + std::max(1, m_spans[i].second);
            for (int r = 0; r < m_rows.size(); ++r) {
                const Row& row = m_rows[r];
                const int a = std::max(s0, row.start), b = std::min(s1, row.start + row.length);
                if (a >= b) continue;
                p.drawRoundedRect(QRectF(xAt(row.start, a) - 3, kPad + r * lh + 3, xAt(a, b) - kPad + 6, lh - 6), 5, 5);
            }
        }
    }
    const int hoverEnd = hoverStart >= 0 ? hoverStart + std::max(1, m_spans[m_hover].second) : -1;
    for (int r = 0; r < m_rows.size(); ++r) {
        const Row& row = m_rows[r];
        const double y = kPad + r * lh;
        if (y > e->rect().bottom() || y + lh < e->rect().top()) continue;
        if (loopStart >= 0) {
            const int a = std::max(loopStart, row.start), b = std::min(loopEnd, row.start + row.length);
            if (a < b) {
                p.setPen(Qt::NoPen);
                p.setBrush(withAlpha(t.accent, ap.loopEnabled() ? 0.07 : 0.035));
                p.drawRect(QRectF(xAt(row.start, a) - 2, y + 2, xAt(a, b) - kPad + 4, lh - 4));
            }
        }
        if (hoverStart >= 0) {
            const int a = std::max(hoverStart, row.start), b = std::min(hoverEnd, row.start + row.length);
            if (a < b) {
                const QRectF mark(xAt(row.start, a) - 3, y + 3, xAt(a, b) - kPad + 6, lh - 6);
                p.setPen(QPen(withAlpha(t.text, 0.55), 1.2));
                p.setBrush(withAlpha(t.text, t.dark ? 0.07 : 0.05));
                p.drawRoundedRect(mark, 5, 5);
            }
        }
        if (curStart >= 0) {
            const int a = std::max(curStart, row.start), b = std::min(curEnd, row.start + row.length);
            if (a < b) {
                const QRectF mark(xAt(row.start, a) - 3, y + 3, xAt(a, b) - kPad + 6, lh - 6);
                p.setPen(Qt::NoPen);
                p.setBrush(withAlpha(t.accent, t.dark ? 0.16 : 0.12));
                p.drawRoundedRect(mark, 5, 5);
                p.setBrush(withAlpha(t.accent, 0.85));
                p.drawRoundedRect(QRectF(mark.left() + 3, mark.bottom() - 2, mark.width() - 6, 2), 1, 1);
            }
        }
        int i = 0;
        while (i < row.length) {
            const int at = row.start + i;
            if (m_text[at].isSpace()) { ++i; continue; }
            auto colorAt = [&](int pos) {
                QColor col = syntaxColor(Notation::Syntax(m_syntax.value(pos, int(Notation::Syntax::Note))));
                if (pos < playedUpTo && !(pos >= curStart && pos < curEnd)) col = withAlpha(col, 0.32);
                return col;
            };
            const QColor col = colorAt(at);
            int j = i + 1;
            while (j < row.length && !m_marks.contains(row.start + j - 1) && !m_text[row.start + j].isSpace() && colorAt(row.start + j) == col) ++j;
            p.setPen(col);
            const double x = xAt(row.start, at);
            p.drawText(QRectF(x, y, xAt(at, row.start + j) - kPad + 2, lh), Qt::AlignLeft | Qt::AlignVCenter, m_text.mid(at, j - i));
            if (const int mark = m_marks.value(row.start + j - 1))
                OctaveMarks::superscript(p, x + (j - i) * cw, y + lh / 2 + (fm.ascent() - fm.descent()) / 2.0, mark, 14, col);
            i = j;
        }
    }
}

std::function<int(const QString&)> askFloaterEdits;

bool sheetFloatersHaveUnsavedEdits() {
    for (QWidget* e : QApplication::allWidgets())
        if (e->objectName() == QLatin1String("currentSheetEditor") && e->property("dirty").toBool()) return true;
    return false;
}

void buildCurrentSheetFloater(FloaterWindow* w, QVBoxLayout* body) {
    body->setSpacing(8);
    auto* head = new QHBoxLayout;
    head->setSpacing(8);
    auto* name = makeLabel({}, 13, QFont::DemiBold);
    name->setObjectName("currentSheetName");
    name->setMinimumWidth(40);
    name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* where = makeLabel({}, 11, QFont::Medium, "3");
    where->setObjectName("currentSheetPosition");
    head->addWidget(name, 1);
    auto* modeTag = new Tag(QStringLiteral("Interactive"), Tag::Accent);
    modeTag->setObjectName("currentSheetModeTag");
    modeTag->setToolTip(QStringLiteral("Interactive mode: notes can be selected and played from. Click the pointer button to go back to viewing."));
    modeTag->hide();
    head->addWidget(modeTag);
    head->addWidget(where);
    auto* interactive = new IconButton("cursor", {}, 24, 14);
    interactive->setObjectName("currentSheetInteractive");
    interactive->setCheckable(true);
    interactive->setFocusPolicy(Qt::NoFocus);
    head->addWidget(interactive);
    auto* editToggle = new IconButton("pen", {}, 24, 14);
    editToggle->setObjectName("currentSheetEdit");
    editToggle->setCheckable(true);
    editToggle->setFocusPolicy(Qt::NoFocus);
    editToggle->setToolTip(QStringLiteral("Edit mode: change the sheet's notes here. Save writes them into the loaded sheet"));
    head->addWidget(editToggle);
    body->addLayout(head);
    auto* progress = new QWidget;
    progress->setFixedHeight(3);
    progress->setObjectName("currentSheetProgress");
    struct Bar : QObject {
        QWidget* w;
        explicit Bar(QWidget* widget) : QObject(widget), w(widget) { widget->installEventFilter(this); }
        bool eventFilter(QObject*, QEvent* e) override {
            if (e->type() != QEvent::Paint) return false;
            QPainter p(w);
            p.setRenderHint(QPainter::Antialiasing);
            const Palette& t = Theme::p();
            const auto& ap = Autoplayer::instance();
            const double f = ap.total() ? (ap.state() == Autoplayer::State::Finished ? 1.0 : double(ap.position()) / ap.total()) : 0;
            const QRectF r(0, 0, w->width(), w->height());
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.text, 0.08));
            p.drawRoundedRect(r, 1.5, 1.5);
            if (f > 0) { p.setBrush(t.accent); p.drawRoundedRect(QRectF(0, 0, std::max(3.0, r.width() * f), r.height()), 1.5, 1.5); }
            return true;
        }
    };
    new Bar(progress);
    body->addWidget(progress);
    auto* page = new QFrame;
    page->setObjectName("currentSheetPage");
    struct PageBg : QObject {
        QWidget* w;
        explicit PageBg(QWidget* widget) : QObject(widget), w(widget) { widget->installEventFilter(this); }
        bool eventFilter(QObject*, QEvent* e) override {
            if (e->type() != QEvent::Paint) return false;
            QPainter p(w);
            p.setRenderHint(QPainter::Antialiasing);
            const Palette& t = Theme::p();
            const bool live = w->property("interactive").toBool(), editing = w->property("editing").toBool();
            roundRect(p, QRectF(w->rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Paper, t.dark ? mix(t.sheet, Qt::black, 0.18) : mix(t.sheet, t.raised, 0.5),
                      editing ? withAlpha(t.warning, 0.6) : live ? withAlpha(t.accent, 0.55) : t.border);
            return false;
        }
    };
    new PageBg(page);
    auto* pv = new QVBoxLayout(page);
    pv->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea;
    scroll->setObjectName("currentSheetScroll");
    showFocus(scroll);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; } QScrollBar:vertical { width: 8px; margin: 6px 2px 6px 0; }"));
    auto* view = new CurrentSheetView;
    view->setObjectName("currentSheetView");
    scroll->setWidget(view);
    pv->addWidget(scroll);
    auto* editor = new SheetEditor;
    editor->setObjectName("currentSheetEditor");
    editor->setAccessibleName("Sheet text");
    editor->followOctaveMarks([editor] { return OctaveMarks::forStored(editor->toPlainText(), SheetDocument::live().state().timing, OctaveMarks::Context::current()); });
    editor->setPlaceholderText(QStringLiteral("The sheet's notes, e.g.  [tu] u i o | o i u y"));
    editor->setStyleSheet(QStringLiteral("QPlainTextEdit, QPlainTextEdit:hover, QPlainTextEdit:focus { background: transparent; border: none; padding: 6px 8px; }"));
    editor->hide();
    pv->addWidget(editor);
    body->addWidget(page, 1);
    auto* editBar = new QWidget;
    editBar->setObjectName("currentSheetEditBar");
    auto* eb = new QHBoxLayout(editBar);
    eb->setContentsMargins(0, 0, 0, 0);
    eb->setSpacing(6);
    auto* editState = new Tag(QStringLiteral("No changes"), Tag::Neutral);
    editState->setObjectName("currentSheetEditState");
    eb->addWidget(editState);
    eb->addStretch();
    auto* discard = new Button(QStringLiteral("Discard"), {}, Button::Ghost, true);
    discard->setObjectName("currentSheetDiscard");
    discard->setToolTip(QStringLiteral("Back to the sheet as it's saved"));
    discard->setFocusPolicy(Qt::NoFocus);
    eb->addWidget(discard);
    auto* save = new Button(QStringLiteral("Save"), "save", Button::Primary, true);
    save->setObjectName("currentSheetSave");
    save->setFocusPolicy(Qt::NoFocus);
    eb->addWidget(save);
    editBar->hide();
    body->addWidget(editBar);
    auto* dropHint = makeLabel(QStringLiteral("Drop to load it: text is read for a sheet, MIDI and .txt files are imported"), 12, QFont::Medium, "1", true);
    dropHint->setObjectName("currentSheetDropHint");
    dropHint->setAlignment(Qt::AlignCenter);
    dropHint->setContentsMargins(6, 4, 6, 4);
    dropHint->hide();
    body->addWidget(dropHint);

    const QString settingKey = QStringLiteral("floaters/%1/interactive").arg(w->instanceId());
    auto applyInteractive = [interactive, view, modeTag, page, editor](bool on) {
        view->setInteractive(on);
        interactive->setChecked(on);
        modeTag->setVisible(on || editor->isVisible());
        page->setProperty("interactive", on);
        page->update();
        interactive->setToolTip(on ? QStringLiteral("Interactive mode is on: click to select notes (Shift: a run, Ctrl: add one), double-click "
                                                    "to play from a note, right-click for more. Click here to go back to just viewing")
                                   : QStringLiteral("Interactive mode: select notes and play from them, loop or copy them, edit a note. "
                                                    "Viewing (now): only for reading"));
    };
    applyInteractive(Paths::settings().value(settingKey, false).toBool());
    QObject::connect(interactive, &QAbstractButton::clicked, w, [applyInteractive, settingKey](bool on) {
        Paths::settings().setValue(settingKey, on);
        applyInteractive(on);
    });
    struct EditState {
        bool on = false;
        QString sheetId, name, base;
        bool draft = false;
    };
    auto es = std::make_shared<EditState>();
    const QString recoveryKey = QStringLiteral("floater-%1").arg(w->instanceId());
    auto stash = new QTimer(w);
    stash->setSingleShot(true);
    stash->setInterval(700);
    QObject::connect(stash, &QTimer::timeout, w, [es, editor, recoveryKey] {
        if (!es->on || editor->toPlainText() == es->base) { Recovery::instance().drop(recoveryKey); return; }
        RecoveryDraft d;
        d.key = recoveryKey;
        d.sheetId = es->draft ? QString() : es->sheetId;
        d.name = es->name;
        d.text = editor->toPlainText();
        d.baseText = es->base;
        d.source = QStringLiteral("the Current Sheet floater");
        Recovery::instance().stash(d);
    });
    auto dirty = [es, editor] { return es->on && editor->toPlainText() != es->base; };
    auto updateEdit = [es, editor, editState, save, discard, dirty] {
        const bool d = dirty();
        editor->setProperty("dirty", d);
        const auto& ap = Autoplayer::instance();
        const bool elsewhere = es->on && (es->draft ? !ap.hasDraft() : ap.sheetId() != es->sheetId);
        editState->setText(d ? QStringLiteral("Unsaved changes") : QStringLiteral("No changes"));
        editState->setTone(d ? Tag::Warning : Tag::Neutral);
        editState->setToolTip(elsewhere ? QStringLiteral("Another sheet is loaded now. Save still writes into “%1”").arg(es->name)
                                        : QStringLiteral("Editing “%1”").arg(es->name));
        save->setEnabled(d);
        discard->setEnabled(d);
    };
    QObject::connect(editor, &QPlainTextEdit::textChanged, w, [updateEdit, stash] { updateEdit(); stash->start(); });
    auto saveEdits = [w, es, editor, updateEdit, recoveryKey]() -> bool {
        const QString text = editor->toPlainText();
        if (text.trimmed().isEmpty()) {
            notifyInfo(QStringLiteral("A sheet needs notes: add some, or Discard to go back"));
            return false;
        }
        auto& ap = Autoplayer::instance();
        if (es->draft) {
            if (!ap.hasDraft()) { notifyError(QStringLiteral("The unsaved sheet these edits were for isn't loaded anymore")); return false; }
            ap.setDraft(ap.sheetName(), text);
        } else {
            auto& store = SheetStore::instance();
            const SheetEntry* e = store.find(es->sheetId);
            if (!e) { notifyError(QStringLiteral("“%1” isn't in your library anymore").arg(es->name)); return false; }
            if (store.editor(es->sheetId)) {
                notifyInfo(QStringLiteral("“%1” is open in an editor: save it there, or close that editor first").arg(e->name));
                return false;
            }
            if (e->text != es->base
                && !Library::confirm(w, QStringLiteral("Save over the newer version?"),
                                     QStringLiteral("“%1” was changed somewhere else after you started editing it here.").arg(e->name),
                                     QStringLiteral("Saving puts your edits in its place (the version before stays in the sheet's history)."),
                                     QStringLiteral("Save mine"), false))
                return false;
            SheetDocument doc;
            doc.loadSheet(es->sheetId, e->text);
            doc.setText(text);
            QString err;
            if (!doc.save(&err)) { notifyError(err.isEmpty() ? QStringLiteral("Couldn't save the sheet") : err); return false; }
        }
        es->base = text;
        Recovery::instance().drop(recoveryKey);
        updateEdit();
        toast(QStringLiteral("Saved “%1”").arg(es->name), "save");
        return true;
    };
    auto settleEdits = [w, es, editor, dirty, saveEdits]() -> bool {
        if (!dirty()) return true;
        const int answer = askFloaterEdits ? askFloaterEdits(es->name)
                         : Library::choose(w, QStringLiteral("Unsaved edits"),
                                           QStringLiteral("Save your edits to “%1”?").arg(es->name.isEmpty() ? QStringLiteral("this sheet") : es->name),
                                           QStringLiteral("Discard leaves the sheet as it was."),
                                           {{QStringLiteral("Save"), "save"}, {QStringLiteral("Discard"), {}, {}, true}, {QStringLiteral("Keep editing")}}, 0);
        if (answer == 0) return saveEdits();
        if (answer == 1) { editor->setPlainText(es->base); return true; }
        return false;
    };
    auto setEditing = [w, es, editor, scroll, editBar, interactive, editToggle, page, modeTag, view, updateEdit, recoveryKey](bool on) {
        es->on = on;
        editToggle->setChecked(on);
        scroll->setVisible(!on);
        editor->setVisible(on);
        editBar->setVisible(on);
        interactive->setEnabled(!on);
        page->setProperty("editing", on);
        page->update();
        modeTag->setText(on ? QStringLiteral("Editing") : QStringLiteral("Interactive"));
        modeTag->setTone(on ? Tag::Warning : Tag::Accent);
        modeTag->setToolTip(on ? QStringLiteral("Edit mode: changes are saved into the sheet when you press Save. Click the pen to go back to viewing.")
                               : QStringLiteral("Interactive mode: notes can be selected and played from. Click the pointer button to go back to viewing."));
        modeTag->setVisible(on || view->interactive());
        editToggle->setToolTip(on ? QStringLiteral("Edit mode is on: click to go back to viewing (unsaved edits are asked about first)")
                                  : QStringLiteral("Edit mode: change the sheet's notes here. Save writes them into the loaded sheet"));
        w->setTakesKeyboard(on);
        if (!on) {
            editor->setProperty("dirty", false);
            Recovery::instance().drop(recoveryKey);
        }
        updateEdit();
        if (on) editor->setFocus();
    };
    auto takeSheet = [es, editor] {
        const auto& ap = Autoplayer::instance();
        es->sheetId = ap.sheetId();
        es->draft = ap.hasDraft();
        es->name = ap.sheetName();
        es->base = ap.text();
        editor->setPlainText(ap.text());
    };
    QObject::connect(editToggle, &QAbstractButton::clicked, w, [editToggle, settleEdits, setEditing, takeSheet](bool on) {
        if (on) {
            if (Autoplayer::instance().text().trimmed().isEmpty()) {
                editToggle->setChecked(false);
                notifyInfo(QStringLiteral("Load a sheet first, then edit it here"));
                return;
            }
            takeSheet();
            setEditing(true);
            return;
        }
        if (!settleEdits()) { editToggle->setChecked(true); return; }
        setEditing(false);
    });
    QObject::connect(save, &QAbstractButton::clicked, w, [saveEdits] { saveEdits(); });
    QObject::connect(discard, &QAbstractButton::clicked, w, [es, editor] { editor->setPlainText(es->base); });
    QObject::connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, w, [es, dirty, takeSheet, updateEdit] {
        if (!es->on) return;
        if (!dirty() && !Autoplayer::instance().text().trimmed().isEmpty()) takeSheet();
        updateEdit();
    });
    w->canClose = settleEdits;

    auto playFrom = [](int i) {
        auto& ap = Autoplayer::instance();
        if (!ap.seek(i)) return;
        if (ap.inSession()) return;
        QString err;
        if (!ap.start(&err)) notifyInfo(err);
    };
    QObject::connect(view, &CurrentSheetView::noteActivated, w, playFrom);
    QObject::connect(view, &CurrentSheetView::noteMenuRequested, w, [view, playFrom](int i, const QPoint& g) {
        auto& ap = Autoplayer::instance();
        Menu m(view);
        if (i >= 0 && !view->selection().contains(i)) view->setSelection({i});
        const QList<int> sel = view->selection();
        if (sel.size() > 1) {
            m.add(QStringLiteral("Loop the %1 selected notes").arg(sel.size()), "repeat", {}, [sel] { Autoplayer::instance().setLoop(sel.first(), sel.last()); });
            m.add(QStringLiteral("Copy the selected notes"), "copy", {}, [view, n = sel.size()] {
                QApplication::clipboard()->setText(view->selectionText());
                toast(QStringLiteral("Copied %1 notes").arg(n), "copy");
            });
            m.add(QStringLiteral("Play from note %1").arg(sel.first() + 1), "play", {}, [playFrom, first = sel.first()] { playFrom(first); });
            m.addSeparator();
        }
        if (i >= 0) {
            m.add(QStringLiteral("Play from note %1").arg(i + 1), "play", {}, [playFrom, i] { playFrom(i); });
            m.add(QStringLiteral("Next note: %1").arg(i + 1), "skip-forward", {}, [i] { Autoplayer::instance().seek(i); });
            m.addSeparator();
            m.add(QStringLiteral("Loop from here"), "repeat", {}, [i] { Autoplayer::instance().setLoopStart(i); });
            m.add(QStringLiteral("Loop up to here"), "repeat", {}, [i] { Autoplayer::instance().setLoopEnd(i); });
        }
        if (ap.hasLoop()) {
            m.add(ap.loopEnabled() ? QStringLiteral("Turn the loop off") : QStringLiteral("Turn the loop on"), "repeat", {},
                  [] { auto& a = Autoplayer::instance(); a.setLoopEnabled(!a.loopEnabled()); });
            m.add(QStringLiteral("Clear the loop"), "x", {}, [] { Autoplayer::instance().clearLoop(); });
        }
        if (i >= 0 && !ap.sheetId().isEmpty() && !ap.hasDraft()) {
            m.addSeparator();
            m.add(QStringLiteral("Edit this note"), "pen", {}, [i] {
                emit Bus::instance().showMainWindow();
                emit Bus::instance().editNote(i);
            });
        }
        if (m.actions().isEmpty()) return;
        m.exec(g);
    });

    struct Drops : QObject {
        QWidget* target;
        QLabel* hint;
        Drops(QWidget* t, QLabel* h) : QObject(t), target(t), hint(h) { t->setAcceptDrops(true); t->installEventFilter(this); }
        bool eventFilter(QObject* o, QEvent* e) override {
            if (o != target) return false;
            switch (e->type()) {
            case QEvent::DragEnter: {
                auto* d = static_cast<QDragEnterEvent*>(e);
                if (!Library::hasDropPlayable(d->mimeData()) && !Library::hasDroppedText(d->mimeData())) return false;
                d->acceptProposedAction();
                hint->show();
                return true;
            }
            case QEvent::DragMove:
                static_cast<QDragMoveEvent*>(e)->acceptProposedAction();
                return true;
            case QEvent::DragLeave:
                hint->hide();
                return true;
            case QEvent::Drop: {
                auto* d = static_cast<QDropEvent*>(e);
                hint->hide();
                const QStringList paths = Library::dropPaths(d->mimeData());
                const QString text = paths.isEmpty() ? Library::droppedText(d->mimeData()) : QString();
                if (paths.isEmpty() && text.isEmpty()) return false;
                d->acceptProposedAction();
                QPointer<QWidget> t = target;
                QTimer::singleShot(0, [t, paths, text] {
                    if (!t) return;
                    if (!paths.isEmpty()) { Library::importAndLoad(paths, t); return; }
                    const QString id = Library::importDroppedText(text);
                    if (!id.isEmpty()) Library::loadIntoAutoplayer(id, t, false);
                });
                return true;
            }
            default:
                return false;
            }
        }
    };
    new Drops(w, dropHint);
    QObject::connect(view, &CurrentSheetView::currentMoved, scroll, [scroll](const QRect& r) {
        scroll->ensureVisible(r.center().x(), r.center().y(), 20, std::max(30, scroll->viewport()->height() / 3));
    });
    auto sync = [name, where, progress] {
        const auto& ap = Autoplayer::instance();
        const QString n = ap.sheetName();
        name->setText(n.isEmpty() ? QStringLiteral("No sheet") : n);
        name->setToolTip(n);
        const QString state = ap.state() == Autoplayer::State::Active ? QStringLiteral("Playing")
                            : ap.state() == Autoplayer::State::Paused ? QStringLiteral("Paused")
                            : ap.state() == Autoplayer::State::Finished ? QStringLiteral("Finished") : QString();
        where->setText(ap.total() ? QStringLiteral("%1%2 / %3").arg(state.isEmpty() ? QString() : state + QStringLiteral(" · "))
                                        .arg(std::min(ap.position() + 1, ap.total())).arg(ap.total())
                                  : QString());
        progress->update();
    };
    auto& ap = Autoplayer::instance();
    QObject::connect(&ap, &Autoplayer::sheetChanged, w, sync);
    Pacer::onNotes(w, sync);
    QObject::connect(&ap, &Autoplayer::stateChanged, w, sync);
    sync();
}
