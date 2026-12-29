#include "ControlPanel.h"
#include "MainWindow.h"
#include "PageList.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/Recorder.h"
#include "core/SheetStore.h"
#include "ui/AppShortcuts.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/recording/RecordingDialogs.h"
#include "ui/viewer/Floaters.h"
#include "ui/Glass.h"

#include <QApplication>
#include <QDesktopServices>
#include <QGraphicsOpacityEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

namespace {
class SideScroll : public QScrollArea {
public:
    explicit SideScroll(QWidget* strip) {
        setFocusPolicy(Qt::ClickFocus);
        setWidget(strip);
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        viewport()->setAutoFillBackground(false);
        strip->setAutoFillBackground(false);
        setStyleSheet(QStringLiteral("QScrollArea { background: transparent; } QScrollBar:horizontal { height: 8px; margin: 2px 0 0 0; }"));
    }
protected:
    void wheelEvent(QWheelEvent* e) override {
        auto* bar = horizontalScrollBar();
        const QPoint px = e->pixelDelta(), turn = e->angleDelta();
        const int by = !px.isNull() ? (px.x() ? px.x() : px.y()) : (turn.x() ? turn.x() : turn.y()) * 76 / 120;
        const int to = std::clamp(bar->value() - by, bar->minimum(), bar->maximum());
        if (to == bar->value()) { e->ignore(); return; }
        bar->setValue(to);
        e->accept();
    }
};

class Tile : public Interactive {
public:
    Tile(const QString& icon, const QString& text, const QString& tip, bool compact = false) : m_icon(icon), m_compact(compact) {
        setText(text);
        setToolTip(tip);
        setAccessibleName(text);
        if (compact) setFixedSize(36, 36);
        else setFixedSize(76, 52);
        setCursor(Qt::PointingHandCursor);
    }
    void setCount(int n) { m_count = n; update(); }
    void setOpen(bool open) {
        m_open = open;
        setProperty("open", open);
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        if (m_open) buttonBody(p, r, Corner::Button, withAlpha(t.accent, 0.16), QColor(Qt::transparent), 0);
        if (m_hover > 0.01) {
            p.save();
            p.setOpacity(p.opacity() * m_hover);
            buttonBody(p, r, Corner::Button, withAlpha(t.hover, isDown() ? 1.0 : 0.85), QColor(Qt::transparent), m_hover);
            p.restore();
        }
        drawFocus(p, r, Corner::Button);
        const QColor ink = m_open ? t.accent : mix(t.text2, t.text, m_hover);
        if (m_compact) {
            Icons::draw(p, m_icon, ink, r.center().x() - 9, r.center().y() - 9, 18);
        } else {
            Icons::draw(p, m_icon, ink, r.center().x() - 9, r.top() + 7, 18);
            p.setFont(uiFont(11, QFont::Medium));
            p.setPen(mix(t.text3, t.text2, m_hover));
            p.drawText(QRectF(r.left() + 2, r.top() + 28, r.width() - 4, 18), Qt::AlignCenter,
                       QFontMetrics(p.font()).elidedText(text(), Qt::ElideRight, int(r.width() - 4)));
        }
        if (m_count > 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawEllipse(QPointF(r.right() - 12, r.top() + 10), 7.5, 7.5);
            p.setFont(uiFont(9, QFont::Bold));
            p.setPen(t.onAccent);
            p.drawText(QRectF(r.right() - 19.5, r.top() + 2.5, 15, 15), Qt::AlignCenter, QString::number(m_count));
        }
    }
private:
    QString m_icon;
    bool m_compact = false, m_open = false;
    int m_count = 0;
};

class Well : public QWidget {
public:
    Well() = default;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Card, t.dark ? withAlpha(t.text, 0.045) : withAlpha(t.bg, 0.6), t.border);
    }
};
}

ControlPanel::ControlPanel(QWidget* anchor) : QWidget(anchor ? anchor->window() : nullptr), m_anchor(anchor) {
    setObjectName("controlPanel");
    setAttribute(Qt::WA_DeleteOnClose);
    setFocusPolicy(Qt::ClickFocus);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(kShadow, kShadow - 4, kShadow, kShadow + 2);
    m_scroll = new QScrollArea;
    m_scroll->setFocusPolicy(Qt::ClickFocus);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; } QScrollBar:vertical { width: 8px; margin: 8px 2px 8px 0; }"));
    m_content = new QWidget;
    m_content->setAutoFillBackground(false);
    m_content->installEventFilter(this);
    m_scroll->setWidget(m_content);
    outer->addWidget(m_scroll);
    auto* v = new QVBoxLayout(m_content);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(10);

    {
        auto* head = new QHBoxLayout;
        head->setSpacing(4);
        auto* hv = new QVBoxLayout;
        hv->setSpacing(1);
        hv->addWidget(makeLabel(QStringLiteral("Control Panel"), 15, QFont::DemiBold));
        hv->addWidget(makeLabel(QStringLiteral("Sheets and settings stay on this PC"), 11, QFont::Normal, "3"));
        head->addLayout(hv, 1);
        auto* palette = new IconButton("command", QStringLiteral("Command palette  (%1)").arg(AppShortcuts::instance().hint("palette")), 30, 16);
        auto* settings = new IconButton("gear", QStringLiteral("Settings  (%1)").arg(AppShortcuts::instance().hint("settings")), 30, 16);
        settings->setObjectName("panelSettings");
        connect(palette, &QAbstractButton::clicked, this, [this] { act([] { emit Bus::instance().openPalette(); }); });
        connect(settings, &QAbstractButton::clicked, this, [this] { act([] { navigateTo("settings"); }); });
        head->addWidget(palette, 0, Qt::AlignTop);
        head->addWidget(settings, 0, Qt::AlignTop);
        v->addLayout(head);
    }

    {
        auto* s = section(QStringLiteral("Now playing"));
        auto* well = new Well;
        auto* wv = new QVBoxLayout(well);
        wv->setContentsMargins(12, 10, 8, 8);
        wv->setSpacing(8);
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(new IconTile("sheets", 32, 16));
        auto* t = new QVBoxLayout;
        t->setSpacing(1);
        m_sheet = makeLabel({}, 13, QFont::DemiBold);
        m_sheet->setObjectName("panelSheet");
        m_sheet->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_sheetWhere = makeLabel({}, 11, QFont::Normal, "3");
        t->addWidget(m_sheet);
        t->addWidget(m_sheetWhere);
        row->addLayout(t, 1);
        wv->addLayout(row);
        m_progress = new QWidget;
        m_progress->setFixedHeight(3);
        m_progress->installEventFilter(this);
        wv->addWidget(m_progress);
        auto* buttons = new QHBoxLayout;
        buttons->setSpacing(2);
        auto* load = new Button(QStringLiteral("Load sheet"), "chevron-down", Button::Ghost, true);
        load->setObjectName("panelLoadSheet");
        load->setToolTip(QStringLiteral("Your recent sheets, then the rest"));
        buttons->addWidget(load);
        buttons->addStretch(1);
        struct Go { const char* icon; const char* tip; std::function<void()> fn; };
        const Go gos[] = {
            {"play", "The Autoplayer", [] { navigateTo("autoplayer"); }},
            {"eye", "The Visual Viewer", [] { navigateTo("viewer"); }},
            {"pen", "Open the sheet in Sheets", [] {
                 const QString id = Autoplayer::instance().sheetId();
                 navigateTo("sheets");
                 if (!id.isEmpty()) emit Bus::instance().openSheet(id);
             }},
        };
        for (const Go& g : gos) {
            auto* b = new IconButton(g.icon, QString::fromUtf8(g.tip), 30, 16);
            const auto fn = g.fn;
            connect(b, &QAbstractButton::clicked, this, [this, fn] { act(fn); });
            buttons->addWidget(b);
        }
        wv->addLayout(buttons);
        connect(load, &QAbstractButton::clicked, this, [this, load] {
            QVector<SheetEntry> sheets = SheetStore::instance().all();
            std::sort(sheets.begin(), sheets.end(), [](const SheetEntry& a, const SheetEntry& b) {
                if (a.lastOpened.isValid() != b.lastOpened.isValid()) return a.lastOpened.isValid();
                if (a.lastOpened.isValid()) return a.lastOpened > b.lastOpened;
                return a.name.compare(b.name, Qt::CaseInsensitive) < 0;
            });
            Menu m(this);
            for (int i = 0; i < sheets.size() && i < 12; ++i) {
                const QString id = sheets[i].id;
                m.add(sheets[i].name, sheets[i].favorite ? "star-filled" : "sheets",
                      sheets[i].lastOpened.isValid() ? Library::relativeTime(sheets[i].lastOpened) : QString(),
                      [this, id] { act([this, id] { Library::loadIntoAutoplayer(id, m_anchor); }); });
            }
            if (sheets.isEmpty()) m.add(QStringLiteral("No sheets yet"), "sheets", {}, {});
            m.addSeparator();
            m.add(QStringLiteral("All sheets…"), "sheets", {}, [this] { act([] { navigateTo("sheets"); }); });
            m.setMinimumWidth(230);
            m.popupBelow(load);
        });
        static_cast<QVBoxLayout*>(s->layout())->addWidget(well);
        v->addWidget(s);
    }

    {
        auto* s = section(QStringLiteral("Recording"));
        auto* well = new Well;
        auto* row = new QHBoxLayout(well);
        row->setContentsMargins(12, 6, 6, 6);
        row->setSpacing(4);
        m_recDot = new QWidget;
        m_recDot->setFixedSize(10, 10);
        m_recDot->installEventFilter(this);
        row->addWidget(m_recDot);
        row->addSpacing(4);
        m_recState = makeLabel({}, 12, QFont::Medium, "2");
        m_recState->setObjectName("panelRecordState");
        m_recState->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        row->addWidget(m_recState, 1);
        m_pause = new Button(QStringLiteral("Pause"), "pause", Button::Ghost, true);
        m_record = new Button(QStringLiteral("Record"), "record", Button::Primary, true);
        m_record->setObjectName("panelRecord");
        auto* list = new IconButton("list", QStringLiteral("Recordings: listen, open, make sheets"), 30, 16);
        list->setObjectName("panelRecordings");
        row->addWidget(m_pause);
        row->addWidget(m_record);
        row->addWidget(list);
        static_cast<QVBoxLayout*>(s->layout())->addWidget(well);
        connect(m_record, &QAbstractButton::clicked, this, [this] {
            const bool stopping = Recorder::instance().busy();
            QWidget* owner = m_anchor ? m_anchor->window() : nullptr;
            act([owner] { Recordings::toggle(owner); }, stopping);
            sync();
        });
        connect(m_pause, &QAbstractButton::clicked, this, [this] { Recordings::pauseOrResume(); sync(); });
        connect(list, &QAbstractButton::clicked, this, [this] {
            QWidget* owner = m_anchor ? m_anchor->window() : nullptr;
            act([owner] { RecordingsDialog::showFor(owner); });
        });
        v->addWidget(s);
    }

    {
        auto* trailing = new QWidget;
        auto* th = new QHBoxLayout(trailing);
        th->setContentsMargins(0, 0, 0, 0);
        th->setSpacing(0);
        m_floaters = makeLabel({}, 11, QFont::Normal, "3");
        m_floaters->setObjectName("panelFloatersOpen");
        th->addWidget(m_floaters);
        th->addSpacing(4);
        m_showAll = new Button(QStringLiteral("Hide all"), {}, Button::Ghost, true);
        m_showAll->setObjectName("panelShowAll");
        auto* closeAll = new Button(QStringLiteral("Close all"), {}, Button::Ghost, true);
        closeAll->setObjectName("panelCloseAll");
        th->addWidget(m_showAll);
        th->addWidget(closeAll);
        connect(m_showAll, &QAbstractButton::clicked, this, [this] { FloaterManager::instance().toggleAll(); sync(); });
        connect(closeAll, &QAbstractButton::clicked, this, [this] { FloaterManager::instance().closeAll(); sync(); });
        auto* s = section(QStringLiteral("Floating viewers"), trailing);
        auto* sv = static_cast<QVBoxLayout*>(s->layout());
        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(4);
        grid->setVerticalSpacing(4);
        int i = 0;
        for (const FloaterKind& k : FloaterManager::instance().kinds()) {
            const QString shortName = k.id == QLatin1String("pitch") ? QStringLiteral("Transpose")
                                    : k.id == QLatin1String("current-sheet") ? QStringLiteral("Sheet")
                                    : k.id == QLatin1String("visual-viewer") ? QStringLiteral("Viewer") : k.title;
            auto* tile = new Tile(k.icon, shortName, k.title + QStringLiteral(": ") + k.description);
            tile->setObjectName(QStringLiteral("panelFloater-%1").arg(k.id));
            int open = 0;
            for (FloaterWindow* w : FloaterManager::instance().openFloaters()) open += w->kindId() == k.id;
            tile->setCount(open);
            const QString id = k.id;
            connect(tile, &QAbstractButton::clicked, this, [this, id] { act([id] { FloaterManager::instance().open(id); }); });
            grid->addWidget(tile, i / 4, i % 4);
            ++i;
        }
        sv->addLayout(grid);
        v->addWidget(s);
    }

    {
        auto* s = section(QStringLiteral("Go to"));
        auto* strip = new QWidget;
        auto* row = new QHBoxLayout(strip);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(2);
        Tile* shown = nullptr;
        const auto* main = anchor ? qobject_cast<MainWindow*>(anchor->window()) : nullptr;
        for (const PageInfo& pg : pageList()) {
            auto* tile = new Tile(pg.icon, pg.title, pg.title, true);
            tile->setObjectName(QStringLiteral("panelGo-%1").arg(pg.key));
            tile->setOpen(main && main->current() == pg.key);
            if (main && main->current() == pg.key) shown = tile;
            connect(tile, &QAbstractButton::clicked, this, [this, key = pg.key] { act([key] { navigateTo(key); }); });
            row->addWidget(tile);
        }
        row->addStretch();
        auto* scroll = new SideScroll(strip);
        scroll->setObjectName("panelGoTo");
        scroll->setFixedHeight(36 + 12);
        static_cast<QVBoxLayout*>(s->layout())->addWidget(scroll);
        if (shown)
            QTimer::singleShot(0, scroll, [scroll, at = QPointer<Tile>(shown)] { if (at) scroll->ensureWidgetVisible(at, 44, 0); });
        v->addWidget(s);
    }

    {
        auto* s = section(QStringLiteral("Quick actions"));
        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(2);
        grid->setVerticalSpacing(2);
        m_onTop = new Button(QStringLiteral("Keep on top"), "pin", Button::Ghost, true);
        m_onTop->setObjectName("panelOnTop");
        auto* focus = new Button(QStringLiteral("Focus Mode"), "focus", Button::Ghost, true);
        auto* compact = new Button(QStringLiteral("Compact window"), "compact", Button::Ghost, true);
        compact->setObjectName("panelCompact");
        compact->setToolTip(QStringLiteral("A small player with just the essentials"));
        auto* sheetsFolder = new Button(QStringLiteral("Sheets folder"), "folder", Button::Ghost, true);
        sheetsFolder->setObjectName("panelSheetsFolder");
        sheetsFolder->setToolTip(QStringLiteral("Open your sheets folder in File Explorer"));
        auto* dataFolder = new Button(QStringLiteral("Data folder"), "folder", Button::Ghost, true);
        dataFolder->setToolTip(QStringLiteral("Open shhh's data folder"));
        auto* themes = new Button(QStringLiteral("Themes"), "appearance", Button::Ghost, true);
        auto* backups = new Button(QStringLiteral("Backups"), "archive", Button::Ghost, true);
        const QList<Button*> all{m_onTop, compact, focus, themes, sheetsFolder, dataFolder, backups};
        for (int i = 0; i < all.size(); ++i) {
            all[i]->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            grid->addWidget(all[i], i / 2, i % 2);
        }
        static_cast<QVBoxLayout*>(s->layout())->addLayout(grid);
        connect(m_onTop, &QAbstractButton::clicked, this, [this] {
            Preferences::instance().setAlwaysOnTop(!Preferences::instance().alwaysOnTop());
            sync();
        });
        connect(focus, &QAbstractButton::clicked, this, [this] { act([] { emit Bus::instance().setFocusMode(true); }); });
        connect(compact, &QAbstractButton::clicked, this, [this] {
            act([] { emit Bus::instance().setCompactWindow(!Paths::settings().value(QStringLiteral("window/compact"), false).toBool()); });
        });
        connect(sheetsFolder, &QAbstractButton::clicked, this, [this] { act([] { Library::openSheetsFolder(); }); });
        connect(dataFolder, &QAbstractButton::clicked, this, [this] { act([] { QDesktopServices::openUrl(QUrl::fromLocalFile(Paths::dataDir())); }); });
        connect(themes, &QAbstractButton::clicked, this, [this] { act([] { navigateTo("settings"); emit Bus::instance().revealSetting("appearance"); }); });
        connect(backups, &QAbstractButton::clicked, this, [this] { act([] { navigateTo("settings"); emit Bus::instance().revealSetting("backups"); }); });
        v->addWidget(s);
    }

    {
        v->addWidget(new Divider(false, 0));
        auto* foot = new QHBoxLayout;
        foot->addWidget(makeLabel(QStringLiteral("Esc to close"), 11, QFont::Normal, "3"), 1);
        auto* exitButton = new Button(QStringLiteral("Exit shhh"), "power", Button::Danger, true);
        exitButton->setObjectName("panelExit");
        connect(exitButton, &QAbstractButton::clicked, this, [this] { act([] { emit Bus::instance().requestExit(); }); });
        foot->addWidget(exitButton);
        v->addLayout(foot);
    }

    m_fade = new QGraphicsOpacityEffect(this);
    m_fade->setOpacity(0);
    setGraphicsEffect(m_fade);
    m_tween = new Tween(this, [this](double v) {
        m_shown = v;
        if (m_fade) m_fade->setOpacity(v);
        place();
    }, 170);
    connect(m_tween, &Tween::finished, this, [this] {
        if (m_closing) { hide(); deleteLater(); return; }
        place();
        setGraphicsEffect(nullptr);
        m_fade = nullptr;
    });

    m_tick.setInterval(250);
    connect(&m_tick, &QTimer::timeout, this, &ControlPanel::sync);
    m_tick.start();
    connect(&Recorder::instance(), &Recorder::stateChanged, this, &ControlPanel::sync);
    connect(&FloaterManager::instance(), &FloaterManager::changed, this, &ControlPanel::sync);
    qApp->installEventFilter(this);
    sync();
}

QWidget* ControlPanel::section(const QString& title, QWidget* trailing) {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    auto* head = new QHBoxLayout;
    head->setContentsMargins(2, 0, 0, 0);
    auto* label = makeLabel(title, 12, QFont::DemiBold, "1");
    head->addWidget(label, 1, Qt::AlignVCenter);
    if (trailing) head->addWidget(trailing, 0, Qt::AlignVCenter);
    v->addLayout(head);
    return w;
}

void ControlPanel::act(const std::function<void()>& fn, bool closePanel) {
    if (closePanel) dismiss();
    if (fn) fn();
}

void ControlPanel::sync() {
    const auto& ap = Autoplayer::instance();
    const QString name = ap.sheetName();
    m_sheet->setText(name.isEmpty() ? QStringLiteral("No sheet loaded") : name);
    m_sheet->setToolTip(name);
    const QString state = ap.state() == Autoplayer::State::Active ? QStringLiteral("Playing") : ap.state() == Autoplayer::State::Paused ? QStringLiteral("Paused")
                        : ap.state() == Autoplayer::State::Finished ? QStringLiteral("Finished") : QStringLiteral("Stopped");
    m_sheetWhere->setText(ap.total() ? QStringLiteral("Note %1 of %2 · %3").arg(std::min(ap.position() + 1, ap.total())).arg(ap.total()).arg(state)
                                     : QStringLiteral("Load one to play it"));
    m_progress->update();
    const auto& r = Recorder::instance();
    m_recState->setText(Recordings::stateText());
    m_recDot->update();
    m_record->setText(r.busy() ? QStringLiteral("Stop") : QStringLiteral("Record"));
    m_record->setIconName(r.busy() ? "stop" : "record");
    m_pause->setVisible(r.busy());
    m_pause->setText(r.state() == Recorder::State::Paused ? QStringLiteral("Resume") : QStringLiteral("Pause"));
    m_pause->setIconName(r.state() == Recorder::State::Paused ? "play" : "pause");
    auto& fm = FloaterManager::instance();
    const int open = int(fm.openFloaters().size());
    m_floaters->setText(open ? QStringLiteral("%1 open%2").arg(open).arg(fm.hiddenCount() ? QStringLiteral(", %1 hidden").arg(fm.hiddenCount()) : QString())
                             : QString());
    m_floaters->setToolTip(QStringLiteral("Each tile opens a new one"));
    m_showAll->setText(fm.anyShown() ? QStringLiteral("Hide all") : QStringLiteral("Show all"));
    m_showAll->setEnabled(open > 0 || fm.hiddenCount() > 0 || !Paths::settings().value("floaters/lastSet").toStringList().isEmpty());
    const bool onTop = Preferences::instance().alwaysOnTop();
    m_onTop->setText(onTop ? QStringLiteral("On top: on") : QStringLiteral("Keep on top"));
    m_onTop->setToolTip(onTop ? QStringLiteral("shhh stays above other windows. Click to stop") : QStringLiteral("Keep shhh above other windows"));
}

void ControlPanel::place() {
    QWidget* win = parentWidget();
    if (!win || !m_anchor) return;
    const int width = kWidth + 2 * kShadow;
    const QPoint a = m_anchor->mapTo(win, QPoint(m_anchor->width(), m_anchor->height()));
    const int top = a.y() + 2;
    const int room = std::max(220, win->height() - top - 8);
    const int wanted = std::max(m_content->sizeHint().height(), m_content->minimumSizeHint().height()) + (kShadow - 4) + (kShadow + 2);
    const int h = std::min(wanted, room);
    const int x = std::clamp(a.x() + kShadow - width + 4, 4, std::max(4, win->width() - width - 4));
    setGeometry(x, top - int(std::round(8 * (1 - m_shown))), width, h);
}

void ControlPanel::popup() {
    m_closing = false;
    place();
    show();
    raise();
    setFocus(Qt::PopupFocusReason);
    m_tween->to(m_shown, 1.0);
}

void ControlPanel::dismiss() {
    if (m_closing) return;
    m_closing = true;
    m_tick.stop();
    qApp->removeEventFilter(this);
    if (!m_fade) {
        m_fade = new QGraphicsOpacityEffect(this);
        m_fade->setOpacity(m_shown);
        setGraphicsEffect(m_fade);
    }
    m_tween->to(m_shown, 0.0, 130);
}

void ControlPanel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF body = QRectF(rect()).adjusted(kShadow, kShadow - 4, -kShadow, -(kShadow + 2));
    p.setPen(Qt::NoPen);
    for (int i = kShadow; i > 0; i -= 2) {
        p.setBrush(withAlpha(Qt::black, (t.dark ? 0.045 : 0.018)));
        p.drawRoundedRect(body.adjusted(-i / 2.0, -i / 4.0, i / 2.0, i * 0.8), Corner::Popover + i / 2.0, Corner::Popover + i / 2.0);
    }
    Glass::instance().paint(p, this, body.adjusted(0.5, 0.5, -0.5, -0.5), Corner::Popover, t.menu, withAlpha(t.borderStrong, 0.7), Glass::Layer::Floating);
}

bool ControlPanel::eventFilter(QObject* o, QEvent* e) {
    if ((o == m_progress || o == m_recDot) && e->type() == QEvent::Paint) {
        auto* w = static_cast<QWidget*>(o);
        QPainter p(w);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        p.setPen(Qt::NoPen);
        if (o == m_progress) {
            const auto& ap = Autoplayer::instance();
            const double f = ap.total() ? (ap.state() == Autoplayer::State::Finished ? 1.0 : double(ap.position()) / ap.total()) : 0;
            p.setBrush(withAlpha(t.text, 0.08));
            p.drawRoundedRect(QRectF(w->rect()), 1.5, 1.5);
            if (f > 0) { p.setBrush(t.accent); p.drawRoundedRect(QRectF(0, 0, std::max(3.0, w->width() * f), w->height()), 1.5, 1.5); }
        } else {
            const auto s = Recorder::instance().state();
            if (s == Recorder::State::Paused) {
                p.setPen(QPen(t.accent, 1.5));
                p.drawEllipse(QRectF(1.75, 1.75, 6.5, 6.5));
            } else {
                p.setBrush(s == Recorder::State::Recording ? t.accent : withAlpha(t.text, 0.25));
                p.drawEllipse(QRectF(1, 1, 8, 8));
            }
        }
        return true;
    }
    if (o == m_content && e->type() == QEvent::LayoutRequest) {
        QTimer::singleShot(0, this, [this] { if (!m_closing) place(); });
        return false;
    }
    if (m_closing) return false;
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto* w = qobject_cast<QWidget*>(o);
        if (!w || w == this || isAncestorOf(w) || w->window() != window()) break;
        if (m_anchor && (w == m_anchor || m_anchor->isAncestorOf(w))) break;
        dismiss();
        break;
    }
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape && isVisible()) {
            dismiss();
            return true;
        }
        break;
    case QEvent::Resize:
        if (o == parentWidget()) place();
        break;
    default:
        break;
    }
    return false;
}
