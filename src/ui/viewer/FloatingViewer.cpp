#include "FloatingViewer.h"
#include "ui/Pacer.h"
#include "ActivityTimeline.h"
#include "Floaters.h"
#include "RollView.h"
#include "core/Autoplayer.h"
#include "core/Preferences.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/viewer/OctaveMarkPaint.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QUuid>
#include <algorithm>

FloatingSettings FloatingSettings::load() {
    QSettings& s = Paths::settings();
    FloatingSettings f;
    f.layout = Layout(std::clamp(s.value("floating/layout", int(Mini)).toInt(), 0, 2));
    f.showPrevious = s.value("floating/showPrevious", true).toBool();
    f.showUpcoming = s.value("floating/showUpcoming", true).toBool();
    f.showControls = s.value("floating/showControls", true).toBool();
    f.showTimeline = s.value("floating/showTimeline", true).toBool();
    f.locked = s.value("floating/locked", false).toBool();
    f.clickThrough = s.value("floating/clickThrough", false).toBool();
    f.density = std::clamp(s.value("floating/density", 1).toInt(), 0, 2);
    return f;
}

void FloatingSettings::save() const {
    QSettings& s = Paths::settings();
    s.setValue("floating/layout", int(layout));
    s.setValue("floating/showPrevious", showPrevious);
    s.setValue("floating/showUpcoming", showUpcoming);
    s.setValue("floating/showControls", showControls);
    s.setValue("floating/showTimeline", showTimeline);
    s.setValue("floating/locked", locked);
    s.setValue("floating/clickThrough", clickThrough);
    s.setValue("floating/density", density);
}

QStringList FloatingSettings::layoutNames() { return {"Playback bar", "Mini sheet", "Expanded"}; }

namespace {
QString paneKey(const FloaterWindow* w, const char* name) { return FloaterWindow::settingKey(w->instanceId(), name); }

class CompactStrip : public QWidget {
public:
    explicit CompactStrip(bool big, bool plain = false) : m_settings(FloatingSettings::load()), m_big(big), m_plain(plain) {
        setMouseTracking(true);
        connect(&Bus::instance(), &Bus::floatingSettingsChanged, this, [this] { m_settings = FloatingSettings::load(); update(); });
        setMinimumHeight(big ? 40 : 30);
        auto& ap = Autoplayer::instance();
        Pacer::onNotes(this, [this] { update(); });
        connect(&ap, &Autoplayer::sheetChanged, this, qOverload<>(&QWidget::update));
        connect(&ap, &Autoplayer::stateChanged, this, qOverload<>(&QWidget::update));
        connect(&ap, &Autoplayer::statusChanged, this, qOverload<>(&QWidget::update));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        const auto& ev = ap.sheet().events;
        m_hits.clear();
        if (ev.isEmpty()) {
            p.setPen(t.text3);
            p.setFont(uiFont(12));
            p.drawText(rect(), Qt::AlignCenter, ap.sheetName().isEmpty() ? "No sheet loaded" : "No notes");
            return;
        }
        const int pos = ap.state() == Autoplayer::State::Finished ? int(ev.size()) : ap.position();
        const int density = m_settings.density;
        const int fontPx = (m_big ? 15 : 13) - density;
        p.setFont(sheetFont(fontPx));
        const QFontMetrics fm(p.font());
        const double cw = fm.horizontalAdvance(QLatin1Char('M'));
        const double h = std::min(double(height()) - 4, m_big ? 32.0 : 24.0);
        const double y = (height() - h) / 2;
        const double gap = m_plain ? 16 - density * 3 : 6 - density * 1.5, pad = m_plain ? 0 : 14 - density * 3;
        const OctaveMarks::Context octave = OctaveMarks::Context::current();
        auto raisedW = [&](int i) {
            const QString all = ev[i].display();
            const QString text = all.size() > 12 ? all.left(11) : all;
            const QVector<int> marks = OctaveMarks::perKey(ev[i], octave);
            double extra = 0;
            for (int c = 0, key = 0; c < text.size(); ++c)
                if (Notation::isNote(text[c])) extra += OctaveMarks::superscriptWidth(marks.value(key++), fontPx);
            return extra;
        };
        auto chipW = [&](int i) { return std::min<qsizetype>(ev[i].display().size(), 12) * cw + raisedW(i) + pad; };
        int from = pos;
        if (m_settings.showPrevious) {
            double room = width() * 0.3;
            while (from > 0 && room > chipW(from - 1) + gap) { room -= chipW(from - 1) + gap; --from; }
        }
        QVector<QPair<int, double>> shown;
        double used = 0;
        for (int i = from; i < ev.size(); ++i) {
            if (i > pos && !m_settings.showUpcoming) break;
            const double w = chipW(i);
            if (4 + used + w > width() - 2) break;
            shown.push_back({i, w});
            used += w + gap;
        }
        if (!shown.isEmpty()) used -= gap;
        double x = m_plain ? std::max(4.0, (width() - used) / 2.0) : 4.0;
        for (const auto& [i, w] : shown) {
            const bool played = i < pos, current = i == pos;
            const QRectF chip(x + 0.5, y + 0.5, w - 1, h - 1);
            m_hits.push_back({chip, i});
            QColor mark;
            if (ap.natural()) {
                const NaturalMode& nm = Preferences::instance().naturalMode();
                switch (ap.noteStatus(i)) {
                case Autoplayer::NoteStatus::Wrong: if (nm.showWrong) mark = t.danger; break;
                case Autoplayer::NoteStatus::Correct: if (nm.showDone) mark = t.success; break;
                case Autoplayer::NoteStatus::Assisted: if (nm.showAssist) mark = t.info; break;
                case Autoplayer::NoteStatus::Skipped: if (nm.showDone) mark = t.text3; break;
                case Autoplayer::NoteStatus::Pending: break;
                }
            }
            if (m_plain) {
                const QColor line = mark.isValid() ? (current ? mark : withAlpha(mark, 0.6)) : current ? t.accent : QColor();
                if (line.isValid()) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(line);
                    p.drawRoundedRect(QRectF(chip.left(), chip.bottom() - 3, chip.width(), 2.5), 1.25, 1.25);
                }
            } else if (mark.isValid()) roundRect(p, chip, 7, withAlpha(mark, current ? 0.18 : 0.10), current ? mark : withAlpha(mark, 0.7));
            else if (current) roundRect(p, chip, 7, withAlpha(t.accent, 0.16), t.accent);
            else roundRect(p, chip, 7, played ? QColor() : t.raised, played ? t.border : t.borderStrong);
            QString text = ev[i].display();
            if (text.size() > 12) text = text.left(11) + QStringLiteral("…");
            const Notation::Sheet parsed = Notation::parse(ev[i].display());
            const QVector<int> marks = OctaveMarks::perKey(ev[i], octave);
            const double baseline = chip.center().y() + (fm.ascent() - fm.descent()) / 2.0;
            double cx = chip.left() + pad / 2;
            for (int c = 0, key = 0; c < text.size(); ++c) {
                QColor col = syntaxColor(parsed.syntax.value(c, Notation::Syntax::Note));
                if (played) col = withAlpha(col, 0.4);
                else if (m_plain && !current) col = withAlpha(col, 0.72);
                p.setPen(col);
                p.drawText(QRectF(cx, chip.top(), cw, chip.height()), Qt::AlignVCenter | Qt::AlignLeft, QString(text[c]));
                cx += cw;
                if (Notation::isNote(text[c])) {
                    if (const int o = marks.value(key)) {
                        OctaveMarks::superscript(p, cx - 1, baseline, o, fontPx, col);
                        cx += OctaveMarks::superscriptWidth(o, fontPx);
                    }
                    ++key;
                }
            }
            x += w + gap;
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        int hit = -1;
        QRect chip;
        for (const auto& [r, i] : m_hits) if (r.contains(e->position())) { hit = i; chip = r.toAlignedRect(); }
        setCursor(hit >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (hit >= 0) showTip(this, e->globalPosition().toPoint(), QStringLiteral("Note %1: click to play from here").arg(hit + 1), chip);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        for (const auto& [r, i] : m_hits) if (r.contains(e->position())) { Autoplayer::instance().seek(i); return; }
    }
private:
    FloatingSettings m_settings;
    bool m_big;
    bool m_plain;
    QVector<QPair<QRectF, int>> m_hits;
};

class ThinProgress : public QWidget {
public:
    ThinProgress() {
        setFixedHeight(4);
        Pacer::onNotes(this, [this] { update(); });
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const auto& ap = Autoplayer::instance();
        roundRect(p, rect(), 2, t.raised);
        const double v = ap.total() ? double(ap.state() == Autoplayer::State::Finished ? ap.total() : ap.position()) / ap.total() : 0;
        if (v > 0) roundRect(p, QRectF(0, 0, width() * v, height()), 2, t.accent);
    }
};
}


VisualViewerPane::VisualViewerPane(FloaterWindow* window) : m_window(window) {
    setObjectName("visualViewerPane");
    m_settings = FloatingSettings::load();
    QSettings& s = Paths::settings();
    m_layout = FloatingSettings::Layout(std::clamp(s.value(paneKey(window, "viewerLayout"), int(m_settings.layout)).toInt(), 0, 2));
    m_keyboard = s.value(paneKey(window, "keyboard"), false).toBool();
    m_body = new QVBoxLayout(this);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(6);
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::stateChanged, this, &VisualViewerPane::refresh);
    Pacer::onNotes(this, [this] { refresh(); });
    connect(&ap, &Autoplayer::sheetChanged, this, &VisualViewerPane::refresh);
    connect(&ap, &Autoplayer::modeChanged, this, &VisualViewerPane::rebuild);
    connect(&ap, &Autoplayer::countdownChanged, this, &VisualViewerPane::refresh);
    connect(&ap, &Autoplayer::armedChanged, this, &VisualViewerPane::refresh);
    connect(&ap, &Autoplayer::scheduleChanged, this, &VisualViewerPane::refresh);
    connect(&ap, &Autoplayer::planChanged, this, &VisualViewerPane::refresh);
    connect(&Bus::instance(), &Bus::floatingSettingsChanged, this, &VisualViewerPane::applySettings);
    applySettings();
}

void VisualViewerPane::applySettings() {
    m_settings = FloatingSettings::load();
    m_window->setLocked(m_settings.locked);
    m_window->setClickThrough(m_settings.clickThrough);
    rebuild();
}

QSize VisualViewerPane::sizeFor(FloatingSettings::Layout l) {
    return l == FloatingSettings::Bar ? QSize(360, 112) : l == FloatingSettings::Mini ? QSize(360, 168) : QSize(460, 360);
}

void VisualViewerPane::setLayoutMode(FloatingSettings::Layout l) {
    m_layout = l;
    Paths::settings().setValue(paneKey(m_window, "viewerLayout"), int(l));
    rebuild();
    const QSize want = sizeFor(l);
    const int w = l == FloatingSettings::Expanded ? std::max(m_window->width(), want.width()) : m_window->width();
    m_window->resize(w, std::max(m_window->minimumHeight(), want.height()));
}

void VisualViewerPane::setKeyboard(bool on) {
    if (on == m_keyboard) return;
    m_keyboard = on;
    Paths::settings().setValue(paneKey(m_window, "keyboard"), on);
    rebuild();
}

void VisualViewerPane::rebuild() {
    Library::clearLayout(m_body);
    m_strip = nullptr;
    m_controls = nullptr;
    m_status = makeLabel("", 11, QFont::Medium, "3");
    m_status->setObjectName("floatingStatus");
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    if (m_layout == FloatingSettings::Expanded) {
        auto* roll = new RollView(true);
        roll->setClickJumps(true);
        roll->setShowDelays(false);
        roll->fit();
        roll->setKeyboard(m_keyboard);
        m_strip = roll;
        m_body->addWidget(roll, 1);
    } else {
        m_strip = new CompactStrip(m_layout == FloatingSettings::Mini);
        m_body->addWidget(m_strip, m_layout == FloatingSettings::Mini ? 1 : 0);
    }
    if (m_layout != FloatingSettings::Bar) {
        if (m_settings.showTimeline) {
            auto* mini = new ActivityTimeline(true);
            mini->setObjectName("miniTimeline");
            mini->setFocusPolicy(Qt::NoFocus);
            m_body->addWidget(mini);
        } else {
            m_body->addWidget(new ThinProgress);
        }
    }
    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    row->addWidget(m_status, 1);
    if (m_settings.showControls) {
        auto& ap = Autoplayer::instance();
        auto add = [&](const QString& icon, const QString& tip, std::function<void()> fn) {
            auto* b = new IconButton(icon, tip, 24, 14);
            b->setFocusPolicy(Qt::NoFocus);
            connect(b, &QAbstractButton::clicked, this, std::move(fn));
            row->addWidget(b);
            return b;
        };
        auto* mode = new Button(ap.automatic() ? "Auto" : ap.natural() ? "Natural" : "Manual",
                                ap.automatic() ? "play" : ap.natural() ? "piano" : "keyboard", Button::Ghost, true);
        mode->setFocusPolicy(Qt::NoFocus);
        mode->setAccessibleName("Playback mode");
        mode->setToolTip("Switch playback mode: Automatic, Manual, Natural");
        connect(mode, &QAbstractButton::clicked, this, [] {
            auto& a = Autoplayer::instance();
            a.setMode(Preferences::modeAt((Preferences::modeIndex(a.mode()) + 1) % 3));
        });
        row->addWidget(mode);
        add("skip-back", "Previous note", [] { Autoplayer::instance().stepBack(); });
        auto* play = add(ap.active() ? "pause" : "play", ap.active() ? "Pause" : ap.paused() ? "Resume" : "Start", [] {
            auto& a = Autoplayer::instance();
            QString err;
            if (a.active()) a.pause();
            else if (!(a.paused() ? a.resume(&err) : a.start(&err))) notifyError(err);
        });
        play->setObjectName("floatingPlay");
        add("chevron-right", ap.natural() ? "Skip this note" : "Next note", [] {
            auto& a = Autoplayer::instance();
            QString err;
            if (a.natural() && a.active()) { if (!a.skip(&err) && !err.isEmpty()) notifyError(err); return; }
            if (a.total()) a.seek(std::min(a.position() + 1, a.total() - 1));
        });
        add("refresh", "Back to the start", [] { Autoplayer::instance().restart(); });
        add("stop", "Stop", [] { Autoplayer::instance().stop(); });
        m_controls = play;
    }
    if (m_layout == FloatingSettings::Bar) {
        auto* line = new QHBoxLayout;
        line->setSpacing(8);
        m_body->removeWidget(m_strip);
        line->addWidget(m_strip, 1);
        line->addLayout(row);
        m_body->addLayout(line);
    } else {
        m_body->addLayout(row);
    }
    m_shownState = int(Autoplayer::instance().state());
    refresh();
}

void VisualViewerPane::refresh() {
    const auto& ap = Autoplayer::instance();
    m_window->setTitleDetail(ap.sheetName());
    QString state = ap.scheduled() ? QStringLiteral("Starts in %1:%2").arg(ap.scheduledIn() / 60).arg(ap.scheduledIn() % 60, 2, 10, QLatin1Char('0'))
                  : ap.armed() ? QStringLiteral("Press %1 to begin").arg(Preferences::instance().keyNames(Preferences::Action::Pause))
                  : ap.countdown() > 0 ? QStringLiteral("Starting in %1").arg(ap.countdown())
                  : ap.active() ? (ap.automatic() ? QStringLiteral("Playing") : ap.natural() ? QStringLiteral("Following you") : QStringLiteral("Listening"))
                  : ap.paused() ? QStringLiteral("Paused") : ap.state() == Autoplayer::State::Finished ? QStringLiteral("Finished")
                                                                                                      : QStringLiteral("Stopped");
    if (ap.speedPercent() != 100) state += QStringLiteral(" · %1%").arg(ap.speedPercent());
    if (m_status)
        m_status->setText(ap.total() ? QStringLiteral("%1 · %2/%3").arg(state).arg(std::min(ap.position() + 1, ap.total())).arg(ap.total()) : state);
    if (m_shownState != int(ap.state()) && m_controls) {
        m_shownState = int(ap.state());
        QTimer::singleShot(0, this, &VisualViewerPane::rebuild);
    }
}

void VisualViewerPane::addOptions(Menu& m) {
    for (int i = 0; i < 3; ++i)
        m.add(FloatingSettings::layoutNames()[i], int(m_layout) == i ? "check" : QString(), {},
              [this, i] { setLayoutMode(FloatingSettings::Layout(i)); }, false, true);
    QAction* keys = m.add("Piano beside the notes", m_keyboard ? "check" : QString(), {}, [this] { setKeyboard(!m_keyboard); }, false, true);
    keys->setEnabled(m_layout == FloatingSettings::Expanded);
    if (m_layout != FloatingSettings::Expanded) keys->setToolTip("In the Expanded layout, beside its notes. For notes falling onto a piano, open a Piano floater");
    m.addSeparator();
    auto toggle = [&](const QString& text, bool FloatingSettings::* field, const QString& done) {
        m.add(text, m_settings.*field ? "check" : QString(), {}, [field, done] {
            FloatingSettings f = FloatingSettings::load();
            f.*field = !(f.*field);
            f.save();
            emit Bus::instance().floatingSettingsChanged();
            if (!done.isEmpty()) notifyInfo(done, "window");
        }, false, true);
    };
    toggle("Show previous notes", &FloatingSettings::showPrevious, {});
    toggle("Show upcoming notes", &FloatingSettings::showUpcoming, {});
    toggle("Show controls", &FloatingSettings::showControls, {});
    toggle("Show the mini timeline", &FloatingSettings::showTimeline, {});
    toggle("Lock position", &FloatingSettings::locked, {});
    toggle("Let clicks pass through", &FloatingSettings::clickThrough,
           "Clicks now go to the window underneath. Turn this off from the tray menu or Settings.");
    m.add("Open the full Visual Viewer", "arrow-up-right", {}, [] {
        emit Bus::instance().showMainWindow();
        navigateTo("viewer");
    });
}

void buildVisualViewerFloater(FloaterWindow* w, QVBoxLayout* body) {
    w->setMinimumSize(240, 96);
    auto* pane = new VisualViewerPane(w);
    body->addWidget(pane, 1);
    w->setPreferredSize(VisualViewerPane::sizeFor(pane->layoutMode()));
    auto* layout = new IconButton("grid", "Layout: playback bar, mini sheet or expanded", 22, 13);
    layout->setObjectName("viewerLayout");
    layout->setFocusPolicy(Qt::NoFocus);
    QObject::connect(layout, &QAbstractButton::clicked, pane, [pane] {
        pane->setLayoutMode(FloatingSettings::Layout((int(pane->layoutMode()) + 1) % 3));
    });
    w->addTitleWidget(layout);
    auto* expand = new IconButton("arrow-up-right", "Open the full Visual Viewer", 22, 13);
    expand->setObjectName("viewerExpand");
    expand->setFocusPolicy(Qt::NoFocus);
    QObject::connect(expand, &QAbstractButton::clicked, pane, [] {
        emit Bus::instance().showMainWindow();
        navigateTo("viewer");
    });
    w->addTitleWidget(expand);
}

namespace VisualViewers {

QVector<FloaterWindow*> all() {
    QVector<FloaterWindow*> out;
    for (FloaterWindow* w : FloaterManager::instance().openFloaters())
        if (w->kindId() == kKind) out << w;
    std::sort(out.begin(), out.end(), [](FloaterWindow* a, FloaterWindow* b) { return a->property("number").toInt() < b->property("number").toInt(); });
    return out;
}

FloaterWindow* first() {
    const QVector<FloaterWindow*> open = all();
    return open.isEmpty() ? nullptr : open.first();
}

FloaterWindow* show() {
    if (FloaterWindow* w = first()) {
        w->present();
        return w;
    }
    return FloaterManager::instance().open(kKind);
}

FloaterWindow* openNew() { return FloaterManager::instance().open(kKind); }

void closeAll() {
    for (FloaterWindow* w : all()) w->close();
}

VisualViewerPane* pane(FloaterWindow* w) { return w ? w->findChild<VisualViewerPane*>() : nullptr; }

QWidget* noteStrip(bool big, bool plain) { return new CompactStrip(big, plain); }

void migrate() {
    QSettings& s = Paths::settings();
    const bool main = s.value("floating/open", false).toBool();
    const QStringList others = s.value("floating/viewers/open").toStringList();
    if (!s.contains("floating/open") && !s.contains("floating/viewers/open") && !s.contains("floating/geometry")) return;
    QStringList open = s.value("floaters/open").toStringList();
    int number = 0;
    auto carry = [&](const QString& from) {
        const QString id = QUuid::createUuid().toString(QUuid::Id128).left(10);
        ++number;
        auto key = [&id](const char* name) { return FloaterWindow::settingKey(id, name); };
        if (s.contains(from + "geometry")) s.setValue(key("geometry"), s.value(from + "geometry"));
        if (s.contains(from + "layout")) s.setValue(key("viewerLayout"), s.value(from + "layout"));
        s.setValue(key("keyboard"), s.value(from + "keyboard", false));
        s.setValue(key("onTop"), s.value("floating/onTop", true));
        s.setValue(key("opacity"), s.value("floating/opacity", 1.0));
        s.setValue(key("hideFromCapture"), s.value("floating/hideFromCapture", false));
        open << QStringLiteral("%1|%2|%3").arg(kKind, id).arg(number);
    };
    if (main) carry(QStringLiteral("floating/"));
    for (const QString& v : others)
        if (v.startsWith('v')) carry(QStringLiteral("floating/viewers/%1/").arg(v));
    s.setValue("floaters/open", open);
    for (const char* k : {"floating/open", "floating/geometry", "floating/keyboard", "floating/viewers", "floating/onTop",
                          "floating/opacity", "floating/hideFromCapture", "floating/corner"})
        s.remove(QLatin1String(k));
}

}
