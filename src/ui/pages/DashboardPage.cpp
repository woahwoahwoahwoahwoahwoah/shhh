#include "Pages.h"
#include "ui/AppShortcuts.h"
#include "core/Humanizer.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Collections.h"
#include "core/Paths.h"
#include "core/PlaybackHistory.h"
#include "core/Preferences.h"
#include "core/SheetCatalog.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/shell/MainWindow.h"
#include "ui/viewer/FloatingViewer.h"
#include "ui/Glass.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>

namespace {
const QStringList kDefaultOrder = {"welcome", "actions", "recent", "favorites", "discover", "overview", "collections"};
const QStringList kDefaultHidden = {"collections"};
const QStringList kDefaultHalf = {"recent", "favorites", "collections"};   // half-width sections pair up side by side

// The shortcut that opens a page (Ctrl+1…Ctrl+0, in sidebar order).
QString pageShortcut(const QString& key) {
    return AppShortcuts::instance().digitHint(QStringLiteral("pages"), MainWindow::digitForPage(key));
}

// While the dashboard is being arranged, sections are covered by this: they can't be
// clicked, and the dashed outline shows they're being moved around.
class EditShield : public QWidget {
public:
    explicit EditShield(QWidget* parent) : QWidget(parent) {
        setCursor(Qt::ArrowCursor);
        setToolTip("Arranging the dashboard — sections work again when you press Done");
        m_fade = new Tween(this, [this](double v) { m_shown = v; update(); }, 200);
        m_flashTween = new Tween(this, [this](double v) { m_flash = v; update(); }, 700);
        m_fade->to(0.0, 1.0);
    }
    void flash() { m_flashTween->to(1.0, 0.0); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setBrush(withAlpha(t.accent, (0.035 + 0.12 * m_flash) * m_shown));
        p.setPen(QPen(withAlpha(t.accent, (0.45 + 0.4 * m_flash) * m_shown), 1.4, Qt::DashLine));
        p.drawRoundedRect(r, 12, 12);
    }
    void mousePressEvent(QMouseEvent* e) override { e->accept(); }
    void mouseReleaseEvent(QMouseEvent* e) override { e->accept(); }
    void mouseDoubleClickEvent(QMouseEvent* e) override { e->accept(); }
    void wheelEvent(QWheelEvent* e) override { e->ignore(); }   // the page still scrolls
private:
    Tween* m_fade;
    Tween* m_flashTween;
    double m_shown = 0, m_flash = 0;
};

// Section content with the shield on top while arranging.
class Shielded : public QWidget {
public:
    Shielded(QWidget* content, bool shield) {
        auto* g = new QGridLayout(this);
        g->setContentsMargins(0, 0, 0, 0);
        g->addWidget(content, 0, 0);
        if (shield) {
            content->setFocusPolicy(Qt::NoFocus);
            for (QWidget* w : content->findChildren<QWidget*>()) w->setFocusPolicy(Qt::NoFocus);   // nor reached with Tab
            m_shield = new EditShield(this);
            m_shield->setObjectName("dashShield");
            g->addWidget(m_shield, 0, 0);
            m_shield->raise();
        }
    }
    EditShield* shield() const { return m_shield; }
private:
    EditShield* m_shield = nullptr;
};

// The welcome card: a soft glow of the accent color behind the greeting.
class WelcomeCard : public Card {
public:
    WelcomeCard() : Card(QMargins(28, 26, 28, 26), false, 0) {}
protected:
    void paintEvent(QPaintEvent* e) override {
        Card::paintEvent(e);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        QRadialGradient g(QPointF(54, height() / 2.0), std::max(160.0, height() * 1.6));
        g.setColorAt(0, withAlpha(t.accent, t.dark ? 0.10 : 0.08));
        g.setColorAt(1, withAlpha(t.accent, 0.0));
        QPainterPath clip;
        clip.addRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 12, 12);
        p.setClipPath(clip);
        p.fillRect(rect(), g);
    }
};

// A big, quiet shortcut: icon, label and its keyboard shortcut.
class ActionTile : public Interactive {
public:
    ActionTile(const QString& icon, const QString& title, const QString& sub, std::function<void()> fn)
        : m_icon(icon), m_sub(sub) {
        setText(title);
        setAccessibleName(title);
        setFixedHeight(64);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        connect(this, &QAbstractButton::clicked, this, std::move(fn));
    }
    QSize sizeHint() const override { return {170, 64}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        Glass::instance().paint(p, this, r, 10, mix(t.panel, t.hover, 0.7 * m_hover), mix(t.border, t.borderStrong, m_hover), Glass::Layer::Card);
        drawFocus(p, r, 10);
        const QRectF tile(14, (height() - 34) / 2.0, 34, 34);
        roundRect(p, tile.adjusted(0.5, 0.5, -0.5, -0.5), 8, controlFill(t.raised, this), t.borderStrong);
        Icons::draw(p, m_icon, mix(t.text2, t.accent, m_hover), tile.left() + 8, tile.top() + 8, 18);
        const double x = tile.right() + 12, w = width() - x - 12;
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(x, 13, w, 18), Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(text(), Qt::ElideRight, int(w)));
        p.setFont(uiFont(11));
        p.setPen(t.text3);
        p.drawText(QRectF(x, 32, w, 16), Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(m_sub, Qt::ElideRight, int(w)));
    }
private:
    QString m_icon, m_sub;
};

class Stat : public QWidget {
public:
    Stat(const QString& value, const QString& label, const QString& note = {}) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(2);
        v->addWidget(makeLabel(label, 12, QFont::Medium, "3"));
        auto* val = makeLabel(value, 22, QFont::DemiBold, "1", false, true, -0.3);
        v->addWidget(val);
        if (!note.isEmpty()) {
            auto* n = makeLabel(note, 12, QFont::Normal, "3");
            n->setToolTip(note);
            v->addWidget(n);
        }
    }
};

QString greeting() {
    const int h = QTime::currentTime().hour();
    return h < 5 ? QStringLiteral("Good evening") : h < 12 ? QStringLiteral("Good morning")
         : h < 18 ? QStringLiteral("Good afternoon") : QStringLiteral("Good evening");
}

QLabel* emptyNote(const QString& text) {
    auto* l = makeLabel(text, 12, QFont::Normal, "3", true);
    l->setContentsMargins(6, 6, 6, 6);
    return l;
}
} // namespace

QStringList DashboardPage::allWidgets() { return kDefaultOrder; }

QString DashboardPage::widgetTitle(const QString& key) {
    static const QHash<QString, QString> titles = {
        {"welcome", "Welcome"}, {"actions", "Quick actions"}, {"recent", "Recently opened"},
        {"favorites", "Favorites"}, {"discover", "From the Sheet Library"}, {"overview", "Playback overview"},
        {"collections", "Collections"}};
    return titles.value(key, key);
}

DashboardPage::DashboardPage() : Page("dashboard", "Dashboard", "Your sheets, recent playing and shortcuts, at a glance.") {
    m_customize = new Button("Customize", "dashboard", Button::Secondary);
    m_customize->setToolTip("Rearrange, hide or add dashboard sections");
    connect(m_customize, &QAbstractButton::clicked, this, [this] { setCustomizing(!m_customizing); });
    header()->add(m_customize);

    // Customization bar: slides in while arranging.
    auto* barCard = new Card(QMargins(18, 12, 12, 12), false, 0);
    m_bar = barCard;
    m_bar->setObjectName("dashCustomizeBar");
    auto* bar = new QHBoxLayout;
    bar->setSpacing(8);
    bar->addWidget(new IconView("dashboard", 16, "2"));
    bar->addWidget(makeLabel("Arrange your dashboard: move sections with the arrows, make them full or half width, and choose which "
                             "are shown. Sections can't be used while you arrange them.", 13, QFont::Normal, "2", true), 1);
    m_addWidget = new Button("Sections", "check", Button::Secondary, true);
    m_addWidget->setObjectName("dashSections");
    m_addWidget->setToolTip("Choose which sections are shown");
    connect(m_addWidget, &QAbstractButton::clicked, this, [this] {
        Menu m(this);
        for (const QString& k : kDefaultOrder) {
            const bool shown = !m_hidden.contains(k);
            m.add(widgetTitle(k), shown ? "check" : QString(), {}, [this, k, shown] { setWidgetVisible(k, !shown); }, false, true);
        }
        m.popupBelow(m_addWidget);
    });
    bar->addWidget(m_addWidget);
    auto* reset = new Button("Restore default", "undo", Button::Ghost, true);
    connect(reset, &QAbstractButton::clicked, this, [this] { restoreDefault(); toast("Dashboard restored", "undo"); });
    bar->addWidget(reset);
    auto* done = new Button("Done", "check", Button::Primary, true);
    done->setObjectName("dashDone");
    connect(done, &QAbstractButton::clicked, this, [this] { setCustomizing(false); });
    bar->addWidget(done);
    barCard->body()->addLayout(bar);
    m_bar->hide();
    body()->addWidget(m_bar);
    m_barTween = new Tween(this, [this](double v) {
        m_bar->setMaximumHeight(int(v * std::max(48, m_bar->sizeHint().height())));
        m_bar->setVisible(v > 0.001);
    }, 220);

    auto* host = new QWidget;
    m_widgets = new QVBoxLayout(host);
    m_widgets->setContentsMargins(0, 0, 0, 0);
    m_widgets->setSpacing(28);
    body()->addWidget(host);
    finish();

    load();
    m_rebuild.setSingleShot(true);
    m_rebuild.setInterval(0);
    connect(&m_rebuild, &QTimer::timeout, this, [this] { if (isVisible()) rebuild(); });
    auto later = [this] { m_rebuild.start(); };
    connect(&SheetStore::instance(), &SheetStore::changed, this, later);
    connect(&PlaybackHistory::instance(), &PlaybackHistory::changed, this, later);
    connect(&CollectionStore::instance(), &CollectionStore::changed, this, later);
    connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, this, later);
    rebuild();
}

void DashboardPage::load() {
    QSettings& s = Paths::settings();
    m_order = s.value("dashboard/order").toStringList();
    m_hidden = s.contains("dashboard/hidden") ? s.value("dashboard/hidden").toStringList() : kDefaultHidden;
    // Keep only known sections and add any the saved layout doesn't know yet.
    m_order.erase(std::remove_if(m_order.begin(), m_order.end(), [](const QString& k) { return !kDefaultOrder.contains(k); }),
                  m_order.end());
    m_order.removeDuplicates();
    for (const QString& k : kDefaultOrder) if (!m_order.contains(k)) m_order << k;
    m_hidden.erase(std::remove_if(m_hidden.begin(), m_hidden.end(), [](const QString& k) { return !kDefaultOrder.contains(k); }),
                   m_hidden.end());
    m_half = s.contains("dashboard/half") ? s.value("dashboard/half").toStringList() : kDefaultHalf;
    m_half.erase(std::remove_if(m_half.begin(), m_half.end(), [](const QString& k) { return !kDefaultOrder.contains(k); }), m_half.end());
}

void DashboardPage::save() {
    Paths::settings().setValue("dashboard/order", m_order);
    Paths::settings().setValue("dashboard/hidden", m_hidden);
    Paths::settings().setValue("dashboard/half", m_half);
}

void DashboardPage::setCustomizing(bool on) {
    if (on == m_customizing) return;
    m_customizing = on;
    m_customize->setVisible(!on);
    if (on) { m_bar->setMaximumHeight(0); m_bar->show(); }
    m_barTween->to(on ? 0.0 : 1.0, on ? 1.0 : 0.0);
    rebuild();
}

bool DashboardPage::halfWidth(const QString& key) const { return m_half.contains(key); }

void DashboardPage::setHalfWidth(const QString& key, bool half) {
    if (!kDefaultOrder.contains(key) || key == "welcome" || halfWidth(key) == half) return;
    if (half) m_half << key;
    else m_half.removeAll(key);
    save();
    m_flashKey = key;
    rebuild();
}

void DashboardPage::moveWidget(const QString& key, int delta) {
    // Moves among the visible sections, so one press always moves it on screen.
    QStringList visible;
    for (const QString& k : m_order) if (!m_hidden.contains(k)) visible << k;
    const int i = int(visible.indexOf(key));
    const int j = i + delta;
    if (i < 0 || j < 0 || j >= visible.size()) return;
    m_order.move(m_order.indexOf(key), m_order.indexOf(visible[j]));
    save();
    m_flashKey = key;
    rebuild();
}

void DashboardPage::setWidgetVisible(const QString& key, bool visible) {
    if (!kDefaultOrder.contains(key)) return;
    if (visible) m_hidden.removeAll(key);
    else if (!m_hidden.contains(key)) m_hidden << key;
    save();
    if (visible) m_flashKey = key;
    rebuild();
}

void DashboardPage::setArrangement(const QStringList& order, const QStringList& hidden, const QStringList& half) {
    QSettings& s = Paths::settings();
    s.setValue("dashboard/order", order);
    s.setValue("dashboard/hidden", hidden);
    s.setValue("dashboard/half", half);
    load();   // unknown sections dropped, new ones added
    save();
    rebuild();
}

void DashboardPage::restoreDefault() {
    m_order = kDefaultOrder;
    m_hidden = kDefaultHidden;
    m_half = kDefaultHalf;
    save();
    rebuild();
}

QWidget* DashboardPage::frame(const QString& key, QWidget* content, QWidget* headerExtra) {
    auto* w = new QWidget;
    w->setObjectName("dash-" + key);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    if (key != "welcome" || m_customizing) {   // the welcome card has no title, except while arranging
        auto* h = new QHBoxLayout;
        h->setSpacing(6);
        h->addWidget(new SectionLabel(widgetTitle(key)));
        h->addStretch();
        if (headerExtra) {
            if (m_customizing) headerExtra->deleteLater();   // links make way for the arrange controls
            else h->addWidget(headerExtra);
        }
        if (m_customizing) {
            QStringList visible;
            for (const QString& k : m_order) if (!m_hidden.contains(k)) visible << k;
            const int i = int(visible.indexOf(key));
            auto* up = new IconButton("arrow-up", QStringLiteral("Move %1 up").arg(widgetTitle(key)), 28, 15);
            up->setEnabled(i > 0);
            connect(up, &QAbstractButton::clicked, this, [this, key] { moveWidget(key, -1); });
            auto* down = new IconButton("arrow-down", QStringLiteral("Move %1 down").arg(widgetTitle(key)), 28, 15);
            down->setEnabled(i < visible.size() - 1);
            connect(down, &QAbstractButton::clicked, this, [this, key] { moveWidget(key, 1); });
            auto* hide = new IconButton("eye-off", QStringLiteral("Hide %1").arg(widgetTitle(key)), 28, 15);
            connect(hide, &QAbstractButton::clicked, this, [this, key] { setWidgetVisible(key, false); });
            h->addWidget(up);
            h->addWidget(down);
            if (key != "welcome") {
                const bool half = halfWidth(key);
                auto* width = new Button(half ? "Half width" : "Full width", half ? "sidebar" : "grid", Button::Ghost, true);
                width->setObjectName("width-" + key);
                width->setToolTip(half ? "Make it full width" : "Make it half width: half-width sections sit side by side");
                connect(width, &QAbstractButton::clicked, this, [this, key, half] { setHalfWidth(key, !half); });
                h->addWidget(width);
            }
            h->addWidget(hide);
        }
        v->addLayout(h);
    } else if (headerExtra) {
        headerExtra->deleteLater();
    }
    auto* shielded = new Shielded(content, m_customizing);
    if (shielded->shield() && key == m_flashKey) shielded->shield()->flash();
    v->addWidget(shielded);
    return w;
}

QWidget* DashboardPage::build(const QString& key) {
    auto& store = SheetStore::instance();
    auto& history = PlaybackHistory::instance();

    if (key == "welcome") {
        auto* card = new WelcomeCard;
        auto* h = new QHBoxLayout;
        h->setSpacing(18);
        h->addWidget(new LogoMark(44), 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(4);
        text->addWidget(makeLabel(greeting(), 20, QFont::DemiBold, "1", false, true, -0.3));
        const auto& ap = Autoplayer::instance();
        QString line = QStringLiteral("shhh plays virtual piano sheets for you, one note per press of your trigger key. "
                                      "Load a sheet, press Start, then play it in your piano game.");
        if (!ap.sheetName().isEmpty())
            line = QStringLiteral("“%1” is loaded in the Autoplayer. Press Start, then play it with %2.")
                       .arg(ap.sheetName(), Preferences::instance().keyNames(Preferences::Action::Trigger));
        text->addWidget(makeLabel(line, 13, QFont::Normal, "2", true));
        // How it will play, at a glance: mode, Humanizer, playback profile, speed.
        auto* facts = new ChipFlow;
        facts->setObjectName("welcomeFacts");
        const auto& prefs = Preferences::instance();
        const bool automatic = ap.automatic();
        auto fact = [facts](const QString& text, const QString& tip) {
            auto* t = new Tag(text, Tag::Neutral);
            t->setToolTip(tip);
            facts->add(t);
        };
        fact(automatic ? QStringLiteral("Automatic") : QStringLiteral("Manual"), "Playback mode");
        fact(automatic ? HumanizerStore::instance().automatic().name : HumanizerStore::instance().manual().name, "configuration profile in use");
        fact(prefs.activeProfile().name, "Playback profile: how keys are pressed");
        if (prefs.speedPercent() != 100) fact(QStringLiteral("%1% speed").arg(prefs.speedPercent()), "Playback speed");
        if (prefs.originalTiming()) fact(QStringLiteral("Original timing"), "Note Configuration is off");
        if (!ap.queue().isEmpty()) fact(QStringLiteral("%1 queued").arg(ap.queue().size()), "Sheets waiting in the queue");
        text->addSpacing(6);
        text->addWidget(facts);
        h->addLayout(text, 1);
        auto* buttons = new QHBoxLayout;
        buttons->setSpacing(8);
        auto* browse = new Button("Sheet Library", "grid", Button::Secondary);
        connect(browse, &QAbstractButton::clicked, [] { navigateTo("library"); });
        auto* open = new Button("Open Autoplayer", "play", Button::Primary);
        connect(open, &QAbstractButton::clicked, [] { navigateTo("autoplayer"); });
        buttons->addWidget(browse);
        buttons->addWidget(open);
        h->addLayout(buttons);
        card->body()->addLayout(h);
        return frame(key, card);
    }

    if (key == "actions") {
        auto* grid = new ResponsiveGrid(170, 3, 10);
        grid->add(new ActionTile("play", "Autoplayer", pageShortcut("autoplayer"), [] { navigateTo("autoplayer"); }));
        grid->add(new ActionTile("grid", "Sheet Library", pageShortcut("library"), [] { navigateTo("library"); }));
        grid->add(new ActionTile("sheets", "My sheets", pageShortcut("sheets"), [] { navigateTo("sheets"); }));
        grid->add(new ActionTile("plus", "New sheet", AppShortcuts::instance().hint("newSheet"), [] { emit Bus::instance().createSheet(); }));
        grid->add(new ActionTile("history", "Playback history", pageShortcut("history"), [] { navigateTo("history"); }));
        grid->add(new ActionTile("gear", "Settings", AppShortcuts::instance().hint("settings"), [] { navigateTo("settings"); }));
        return frame(key, grid);
    }

    if (key == "recent") {
        auto* card = new Card(QMargins(8, 8, 8, 8), false, 2);
        QVector<SheetEntry> recent;
        for (const SheetEntry& e : store.all()) if (e.lastOpened.isValid()) recent << e;
        std::sort(recent.begin(), recent.end(), [](const auto& a, const auto& b) { return a.lastOpened > b.lastOpened; });
        if (recent.isEmpty()) card->body()->addWidget(emptyNote("Sheets you load into the Autoplayer or open show up here."));
        for (int i = 0; i < std::min<qsizetype>(recent.size(), 5); ++i) {
            auto* item = new SheetItem(recent[i], SheetItem::Compact);
            item->setSubtitle(QStringLiteral("Opened %1 · %2").arg(Library::relativeTime(recent[i].lastOpened), Library::noteCount(recent[i])));
            item->setToolTip(QStringLiteral("Load “%1” into the Autoplayer").arg(recent[i].name));
            const QString id = recent[i].id;
            connect(item, &QAbstractButton::clicked, this, [this, id] { Library::loadIntoAutoplayer(id, this); });
            card->body()->addWidget(item);
        }
        auto* all = new Button("All sheets", "arrow-up-right", Button::Ghost, true);
        connect(all, &QAbstractButton::clicked, [] { navigateTo("sheets"); });
        return frame(key, card, all);
    }

    if (key == "favorites") {
        auto* card = new Card(QMargins(8, 8, 8, 8), false, 2);
        int n = 0;
        for (const SheetEntry& e : store.all()) {
            if (!e.favorite) continue;
            if (++n > 5) break;
            auto* item = new SheetItem(e, SheetItem::Compact);
            const QString id = e.id;
            item->setToolTip(QStringLiteral("Load “%1” into the Autoplayer").arg(e.name));
            connect(item, &QAbstractButton::clicked, this, [this, id] { Library::loadIntoAutoplayer(id, this); });
            card->body()->addWidget(item);
        }
        if (n == 0) card->body()->addWidget(emptyNote("Star a sheet to keep it here. Stars are in the Sheets page, sheet menus and the Autoplayer."));
        auto* all = new Button("View all", "arrow-up-right", Button::Ghost, true);
        connect(all, &QAbstractButton::clicked, [] {
            navigateTo("collections");
            emit Bus::instance().openCollection(CollectionStore::kFavorites);
        });
        return frame(key, card, all);
    }

    if (key == "overview") {
        auto* card = new Card(QMargins(22, 20, 22, 18), false, 0);
        const auto& sessions = history.all();
        if (sessions.isEmpty()) {
            card->body()->addWidget(emptyNote("No playback yet. Sessions are recorded here once you play at least one note."));
        } else {
            auto* stats = new QHBoxLayout;
            stats->setSpacing(32);
            const auto most = history.mostPlayed(1);
            stats->addWidget(new Stat(QString::number(sessions.size()), "Sessions"));
            stats->addWidget(new Stat(PlaybackHistory::formatDuration(history.totalActiveMs()), "Listening time"));
            stats->addWidget(new Stat(most.isEmpty() ? "—" : QString::number(most.first().second) + "×", "Most played",
                                      most.isEmpty() ? QString() : most.first().first), 1);
            card->body()->addLayout(stats);
            card->body()->addSpacing(16);
            card->body()->addWidget(new Divider);
            card->body()->addSpacing(8);
            for (int i = 0; i < std::min<qsizetype>(sessions.size(), 3); ++i) {
                const PlaybackSession& s = sessions[i];
                auto* row = new QHBoxLayout;
                row->setContentsMargins(0, 6, 0, 6);
                row->addWidget(new IconView(s.completed ? "check-circle" : "clock", 15, "3"));
                row->addSpacing(6);
                auto* name = makeLabel(s.sheetName, 13, QFont::Medium);
                row->addWidget(name, 1);
                row->addWidget(makeLabel(QStringLiteral("%1 notes · %2 · %3").arg(s.notesPlayed)
                                             .arg(PlaybackHistory::formatDuration(s.activeMs), Library::relativeTime(s.started)),
                                         12, QFont::Normal, "3"));
                card->body()->addLayout(row);
            }
        }
        auto* all = new Button("History", "arrow-up-right", Button::Ghost, true);
        connect(all, &QAbstractButton::clicked, [] { navigateTo("history"); });
        return frame(key, card, all);
    }

    if (key == "discover") {
        // Popular library sheets you don't have yet: a quick way to something new to play.
        auto* grid = new ResponsiveGrid(220, 3, 10);
        int n = 0;
        QVector<const CatalogSheet*> picks;
        for (const CatalogSheet& c : SheetCatalog::instance().sheets()) if (SheetCatalog::instance().mySheetFor(c.id).isEmpty()) picks << &c;
        std::stable_sort(picks.begin(), picks.end(), [](const CatalogSheet* a, const CatalogSheet* b) { return a->popularity > b->popularity; });
        for (const CatalogSheet* c : picks) {
            if (++n > 3) break;
            const QString id = c->id;
            grid->add(new ActionTile(c->category == "Classical" ? "sound" : c->category == "Other" ? "layers" : "sparkle", c->title,
                                     QStringLiteral("%1 · %2").arg(c->composer, c->difficulty), [this, id] {
                QString err;
                const QString sheet = SheetCatalog::instance().addToMySheets(id, &err);
                if (sheet.isEmpty()) { notifyError(err); return; }
                Library::loadIntoAutoplayer(sheet, this, true);
            }));
        }
        QWidget* content = grid;
        if (n == 0) content = emptyNote("You've added every sheet in the Sheet Library — more come with packs.");
        auto* all = new Button("Sheet Library", "arrow-up-right", Button::Ghost, true);
        connect(all, &QAbstractButton::clicked, [] { navigateTo("library"); });
        return frame(key, content, all);
    }

    if (key == "collections") {
        auto* card = new Card(QMargins(8, 8, 8, 8), false, 2);
        const auto cols = CollectionStore::instance().all();
        for (const Collection& c : cols) {
            auto* row = new Button(QStringLiteral("%1  ·  %2").arg(c.name).arg(c.sheetIds.size()),
                                   c.id == CollectionStore::kFavorites ? "star" : c.smart ? "upload" : "layers", Button::Ghost);
            row->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            const QString id = c.id;
            connect(row, &QAbstractButton::clicked, [id] {
                navigateTo("collections");
                emit Bus::instance().openCollection(id);
            });
            card->body()->addWidget(row);
        }
        auto* all = new Button("Manage", "arrow-up-right", Button::Ghost, true);
        connect(all, &QAbstractButton::clicked, [] { navigateTo("collections"); });
        return frame(key, card, all);
    }
    return nullptr;
}

void DashboardPage::rebuild() {
    Library::clearLayout(m_widgets);
    QStringList visible;
    for (const QString& k : m_order) if (!m_hidden.contains(k)) visible << k;
    if (visible.isEmpty()) {
        auto* add = new Button("Restore default", "undo", Button::Primary);
        connect(add, &QAbstractButton::clicked, this, [this] { restoreDefault(); });
        m_widgets->addWidget(new EmptyState("dashboard", "Nothing on your dashboard",
                                            "Every section is hidden. Add them back from Customize, or restore the default layout.",
                                            {add}));
        return;
    }
    // Half-width sections sit side by side with the next one when it's half width too.
    for (int i = 0; i < visible.size(); ++i) {
        const QString& k = visible[i];
        const bool half = halfWidth(k) && k != "welcome";
        const bool nextHalf = i + 1 < visible.size() && halfWidth(visible[i + 1]) && visible[i + 1] != "welcome";
        if (half && nextHalf) {
            auto* row = new ResponsiveRow(760, 16);
            row->box()->addWidget(build(k), 1, Qt::AlignTop);
            row->box()->addWidget(build(visible[i + 1]), 1, Qt::AlignTop);
            m_widgets->addWidget(row);
            ++i;
            continue;
        }
        if (QWidget* w = build(k)) m_widgets->addWidget(w);
    }
    m_flashKey.clear();
}
