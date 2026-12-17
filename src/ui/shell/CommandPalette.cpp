#include "CommandPalette.h"
#include "core/Paths.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/Glass.h"

#include <QGraphicsOpacityEffect>
#include <QHash>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>

namespace {
constexpr int kPanelW = 640, kInputH = 62, kHeaderH = 30, kRowH = 44, kFooterH = 38, kMaxListH = 440;

// A small key, as drawn in the search row and the footer.
double drawKey(QPainter& p, const Palette& t, double x, double cy, const QString& key) {
    p.setFont(uiFont(11, QFont::Medium));
    const double w = std::max(22.0, QFontMetricsF(p.font()).horizontalAdvance(key) + 12);
    const QRectF cap(x, cy - 10, w, 20);
    roundRect(p, cap, 5, t.raised, t.borderStrong);
    p.setPen(t.text2);
    p.drawText(cap, Qt::AlignCenter, key);
    return w;
}
const QStringList kOrder = {"Recent", "Actions", "Floaters", "Pages", "Sheets", "Collections", "Settings", "Themes", "Extensions"};
}

CommandPalette::CommandPalette(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setAttribute(Qt::WA_TranslucentBackground);
    setAccessibleName("Command palette");
    m_edit = new QLineEdit(this);
    m_edit->setObjectName("Bare");
    m_edit->setPlaceholderText("Search pages, sheets, settings and actions…");
    m_edit->setFont(uiFont(16));
    m_edit->setTextMargins(0, 0, 0, 0);
    m_edit->installEventFilter(this);
    connect(m_edit, &QLineEdit::textChanged, this, [this] { refilter(); });
    m_fx = new QGraphicsOpacityEffect(this);
    m_fx->setOpacity(0);
    setGraphicsEffect(m_fx);
    m_tween = new Tween(this, [this](double v) {
        m_shown = v;
        m_fx->setOpacity(v);
        placeEdit();   // the panel slides in: the field moves with it
        update();
    }, 140);
    connect(m_tween, &Tween::finished, this, [this] { if (m_shown <= 0.01) hide(); });
    hide();
}

QStringList CommandPalette::recentIds() { return Paths::settings().value("palette/recent").toStringList(); }

void CommandPalette::remember(const QString& id) {
    QStringList r = recentIds();
    r.removeAll(id);
    r.prepend(id);
    while (r.size() > 8) r.removeLast();
    Paths::settings().setValue("palette/recent", r);
}

void CommandPalette::open(const QString& query) {
    m_all = provider ? provider() : QVector<Command>{};
    m_closing = false;
    setGeometry(parentWidget()->rect());
    show();
    raise();
    m_edit->setText(query);
    m_edit->setFocus(Qt::ShortcutFocusReason);
    m_edit->selectAll();
    refilter();
    m_tween->to(m_shown, 1.0);
}

void CommandPalette::close() {
    if (!isVisible()) return;
    m_closing = true;
    if (QWidget* w = parentWidget()) w->setFocus(Qt::OtherFocusReason);
    m_edit->clearFocus();
    if (Theme::motion()) m_tween->to(m_shown, 0.0, 100);
    else { m_shown = 0; hide(); }
}

void CommandPalette::setQuery(const QString& q) { m_edit->setText(q); }
QString CommandPalette::query() const { return m_edit->text().trimmed(); }

int CommandPalette::score(const QString& text, const QString& query, QVector<int>* hits) {
    if (hits) hits->clear();
    if (query.isEmpty()) return 1;
    // A whole-word substring beats a scattered match.
    const int at = int(text.indexOf(query, 0, Qt::CaseInsensitive));
    if (at >= 0) {
        if (hits) for (int i = 0; i < query.size(); ++i) hits->push_back(at + i);
        if (at == 0) return 1000 - int(text.size());
        return (!text[at - 1].isLetterOrNumber() ? 800 : 600) - at;
    }
    // Every letter of the query, in order (e.g. "nwsh" → New sheet).
    int ti = 0, gaps = 0, last = -1, starts = 0;
    QVector<int> found;
    for (const QChar q : query) {
        if (q.isSpace()) continue;
        while (ti < text.size() && text[ti].toLower() != q.toLower()) ++ti;
        if (ti >= text.size()) return 0;
        if (last >= 0 && ti != last + 1) ++gaps;
        if (ti == 0 || !text[ti - 1].isLetterOrNumber()) ++starts;
        found.push_back(ti);
        last = ti++;
    }
    if (hits) *hits = found;
    return std::max(1, 300 + starts * 40 - gaps * 25 - int(text.size()));
}

void CommandPalette::refilter() {
    const QString q = query();
    m_items.clear();
    if (q.isEmpty()) {
        // Recently used first, then everything except the long lists.
        const QStringList recent = recentIds();
        QHash<QString, int> byId;
        for (int i = 0; i < m_all.size(); ++i) byId.insert(m_all[i].id, i);
        for (const QString& id : recent) {
            if (!byId.contains(id)) continue;
            Item it{m_all[byId[id]], {}, 0};
            it.cmd.category = QStringLiteral("Recent");
            m_items << it;
            if (m_items.size() >= 5) break;
        }
        for (const Command& c : m_all) {
            if (c.category != "Actions" && c.category != "Pages") continue;
            m_items << Item{c, {}, 0};
        }
    } else {
        for (const Command& c : m_all) {
            QVector<int> hits;
            int s = score(c.title, q, &hits);
            if (!s) {
                const int k = score(c.keywords + ' ' + c.subtitle + ' ' + c.category, q);
                if (k >= 600) s = 60;   // found by a keyword: listed, but below title matches
                hits.clear();
            }
            if (s) m_items << Item{c, hits, s};
        }
        std::stable_sort(m_items.begin(), m_items.end(), [](const Item& a, const Item& b) {
            const int ca = int(kOrder.indexOf(a.cmd.category)), cb = int(kOrder.indexOf(b.cmd.category));
            // Strong matches float to the top regardless of category; the rest keep category order.
            const bool sa = a.score >= 600, sb = b.score >= 600;
            if (sa != sb) return sa;
            if (ca != cb) return ca < cb;
            return a.score > b.score;
        });
        // Group by category in the order the best match of each appears.
        QStringList cats;
        for (const Item& it : m_items) if (!cats.contains(it.cmd.category)) cats << it.cmd.category;
        std::stable_sort(m_items.begin(), m_items.end(), [&](const Item& a, const Item& b) {
            return cats.indexOf(a.cmd.category) < cats.indexOf(b.cmd.category);
        });
    }
    m_selected = m_items.isEmpty() ? -1 : 0;
    m_scroll = 0;
    relayout();
}

QRectF CommandPalette::panelRect() const {
    const double w = std::min<double>(kPanelW, width() - 48);
    const double top = std::max(40.0, height() * 0.14) - 8 * (1 - m_shown);
    // The list never runs off a short window.
    const double room = std::max(120.0, height() - top - kInputH - kFooterH - 32);
    const double listH = m_items.isEmpty() ? 92 : std::min({double(kMaxListH), m_contentH, room});
    const double h = kInputH + listH + kFooterH;
    return QRectF((width() - w) / 2, top, w, h);
}

QRectF CommandPalette::listRect() const {
    const QRectF p = panelRect();
    return QRectF(p.left() + 6, p.top() + kInputH, p.width() - 12, p.height() - kInputH - kFooterH);
}

void CommandPalette::relayout() {
    m_rows.clear();
    double y = 4;
    QString section;
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].cmd.category != section) {
            section = m_items[i].cmd.category;
            m_rows.push_back({-1, section, QRectF(0, y, 0, kHeaderH)});
            y += kHeaderH;
        }
        m_rows.push_back({i, {}, QRectF(0, y, 0, kRowH)});
        y += kRowH;
    }
    m_contentH = y + 6;
    placeEdit();
    ensureVisible();
    update();
}

void CommandPalette::placeEdit() {
    const QRectF p = panelRect();
    m_edit->setGeometry(int(p.left() + 52), int(std::lround(p.top() + (kInputH - 34) / 2.0)), int(p.width() - 52 - 64), 34);
}

void CommandPalette::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    relayout();
}

void CommandPalette::ensureVisible() {
    const double viewH = listRect().height();
    for (const Row& r : m_rows) {
        if (r.item != m_selected) continue;
        double top = r.rect.top();
        // Keep the category heading of the first item in a group in view too.
        if (top - m_scroll < 0) m_scroll = std::max(0.0, top - kHeaderH);
        if (r.rect.bottom() - m_scroll > viewH) m_scroll = r.rect.bottom() - viewH + 4;
    }
    m_scroll = std::clamp(m_scroll, 0.0, std::max(0.0, m_contentH - viewH));
}

void CommandPalette::moveSelection(int delta) {
    if (m_items.isEmpty()) return;
    m_selected = std::clamp(m_selected + delta, 0, int(m_items.size()) - 1);
    ensureVisible();
    update();
}

QStringList CommandPalette::visibleTitles() const {
    QStringList t;
    for (const Item& i : m_items) t << i.cmd.title;
    return t;
}

QString CommandPalette::selectedId() const { return m_selected >= 0 ? m_items[m_selected].cmd.id : QString(); }

bool CommandPalette::runSelected() {
    if (m_selected < 0 || m_selected >= m_items.size()) return false;
    const Command c = m_items[m_selected].cmd;
    close();
    remember(c.id);
    if (c.run) c.run();
    return true;
}

bool CommandPalette::runId(const QString& id) {
    if (m_all.isEmpty() && provider) m_all = provider();
    for (const Command& c : m_all) {
        if (c.id != id) continue;
        close();
        remember(c.id);
        if (c.run) c.run();
        return true;
    }
    return false;
}

bool CommandPalette::eventFilter(QObject* o, QEvent* e) {
    if (o == m_edit && e->type() == QEvent::KeyPress) {
        auto* k = static_cast<QKeyEvent*>(e);
        switch (k->key()) {
        case Qt::Key_Escape: close(); return true;
        case Qt::Key_Down: moveSelection(1); return true;
        case Qt::Key_Up: moveSelection(-1); return true;
        case Qt::Key_PageDown: moveSelection(8); return true;
        case Qt::Key_PageUp: moveSelection(-8); return true;
        case Qt::Key_Return:
        case Qt::Key_Enter: runSelected(); return true;
        case Qt::Key_Tab: moveSelection(k->modifiers() & Qt::ShiftModifier ? -1 : 1); return true;
        default: break;
        }
    }
    if (o == m_edit && e->type() == QEvent::FocusOut && isVisible()) {
        // Clicking outside the panel closes it; clicks inside are handled before focus moves.
        QTimer::singleShot(0, this, [this] {
            if (isVisible() && !m_closing && !m_edit->hasFocus() && !hasFocus()) m_edit->setFocus();
        });
    }
    return false;
}

int CommandPalette::rowAt(const QPointF& pos) const {
    const QRectF list = listRect();
    if (!list.contains(pos)) return -1;
    const double y = pos.y() - list.top() + m_scroll;
    for (const Row& r : m_rows)
        if (r.item >= 0 && y >= r.rect.top() && y < r.rect.bottom()) return r.item;
    return -1;
}

void CommandPalette::mousePressEvent(QMouseEvent* e) {
    if (!panelRect().contains(e->position())) { close(); return; }
    const int r = rowAt(e->position());
    if (r >= 0) { m_selected = r; runSelected(); }
}

void CommandPalette::mouseMoveEvent(QMouseEvent* e) {
    const int r = rowAt(e->position());
    setCursor(r >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (r >= 0 && r != m_selected) { m_selected = r; update(); }
}

void CommandPalette::wheelEvent(QWheelEvent* e) {
    m_scroll = std::clamp(m_scroll - e->angleDelta().y() / 2.0, 0.0, std::max(0.0, m_contentH - listRect().height()));
    update();
}

void CommandPalette::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    p.fillRect(rect(), withAlpha(Qt::black, t.dark ? 0.45 : 0.18));   // dims the window behind
    const QRectF box = panelRect().adjusted(0.5, 0.5, -0.5, -0.5);
    for (int i = 12; i > 0; i -= 3) {
        p.setPen(Qt::NoPen);
        p.setBrush(withAlpha(Qt::black, t.dark ? 0.06 : 0.025));
        p.drawRoundedRect(box.adjusted(-i, -i + 6, i, i + 6), 14 + i, 14 + i);
    }
    Glass::instance().paint(p, this, box, 14, t.menu, t.borderStrong, Glass::Layer::Floating);
    // The search row: a search icon, the field, and the key that closes it.
    Icons::draw(p, "search", m_edit->text().isEmpty() ? t.text3 : t.accent, box.left() + 20, box.top() + (kInputH - 18) / 2.0, 18);
    drawKey(p, t, box.right() - 16 - 34, box.top() + kInputH / 2.0, QStringLiteral("Esc"));
    p.fillRect(QRectF(box.left() + 1, box.top() + kInputH - 1, box.width() - 2, 1), t.border);

    const QRectF list = listRect();
    if (m_items.isEmpty()) {
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(list.left() + 14, list.top() + 18, list.width() - 28, 22), Qt::AlignVCenter,
                   QFontMetrics(p.font()).elidedText(QStringLiteral("Nothing matches “%1”").arg(query()), Qt::ElideRight, int(list.width() - 28)));
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(list.left() + 14, list.top() + 42, list.width() - 28, 36), Qt::AlignLeft | Qt::TextWordWrap,
                   "Try a page (Settings), a sheet's name, or an action like start, loop or new sheet.");
    }
    p.save();
    p.setClipRect(list);
    for (const Row& row : m_rows) {
        const QRectF r(list.left(), list.top() + row.rect.top() - m_scroll, list.width(), row.rect.height());
        if (r.bottom() < list.top() || r.top() > list.bottom()) continue;
        if (row.item < 0) {
            p.setFont(uiFont(11, QFont::DemiBold, false, 0.8));
            p.setPen(t.text3);
            p.drawText(r.adjusted(12, 6, -12, 0), Qt::AlignLeft | Qt::AlignVCenter, row.header.toUpper());
            continue;
        }
        const Item& it = m_items[row.item];
        const bool sel = row.item == m_selected;
        if (sel) {
            roundRect(p, r.adjusted(0, 1, 0, -1), 8, t.hover, withAlpha(t.text, 0.06));
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawRoundedRect(QRectF(r.left() + 1, r.center().y() - 9, 3, 18), 1.5, 1.5);   // which row Enter runs
        }
        const QRectF tile(r.left() + 8, r.center().y() - 14, 28, 28);
        roundRect(p, tile.adjusted(0.5, 0.5, -0.5, -0.5), 7, t.raised, t.borderStrong);
        Icons::draw(p, it.cmd.icon, sel ? t.accent : t.text2, tile.left() + 6, tile.top() + 6, 16);
        // Title, with matched letters emphasised.
        const double right = r.right() - 12 - (it.cmd.shortcut.isEmpty() ? 0 : 84) - (it.cmd.subtitle.isEmpty() ? 0 : 170);
        double x = tile.right() + 12;
        const QFont regular = uiFont(13), strong = uiFont(13, QFont::DemiBold);
        const QString& title = it.cmd.title;
        for (int i = 0; i < title.size() && x < right; ++i) {
            const bool hit = it.hits.contains(i);
            p.setFont(hit ? strong : regular);
            p.setPen(hit ? t.text : (it.hits.isEmpty() ? t.text : t.text2));
            const QString ch(title[i]);
            const double w = QFontMetricsF(p.font()).horizontalAdvance(ch);
            if (x + w > right) {
                p.setPen(t.text3);
                p.drawText(QRectF(x, r.top(), 14, r.height()), Qt::AlignVCenter, QStringLiteral("…"));
                break;
            }
            p.drawText(QRectF(x, r.top(), w + 1, r.height()), Qt::AlignVCenter, ch);
            x += w;
        }
        double rx = r.right() - 12;
        if (!it.cmd.shortcut.isEmpty()) {
            p.setFont(uiFont(11, QFont::Medium));
            const double w = QFontMetricsF(p.font()).horizontalAdvance(it.cmd.shortcut) + 14;
            const QRectF cap(rx - w, r.center().y() - 10, w, 20);
            roundRect(p, cap, 5, t.raised, t.borderStrong);
            p.setPen(t.text2);
            p.drawText(cap, Qt::AlignCenter, it.cmd.shortcut);
            rx = cap.left() - 10;
        }
        if (!it.cmd.subtitle.isEmpty()) {
            p.setFont(uiFont(12));
            p.setPen(t.text3);
            p.drawText(QRectF(rx - 160, r.top(), 160, r.height()), Qt::AlignVCenter | Qt::AlignRight,
                       QFontMetrics(p.font()).elidedText(it.cmd.subtitle, Qt::ElideRight, 160));
        }
    }
    p.restore();
    const QRectF foot(box.left(), box.bottom() - kFooterH, box.width(), kFooterH);
    p.fillRect(QRectF(foot.left() + 1, foot.top(), foot.width() - 2, 1), t.border);
    // Keys, drawn as keys.
    double fx = foot.left() + 16;
    const double fy = foot.center().y();
    auto hint = [&](const QStringList& keys, const QString& what) {
        for (const QString& k : keys) fx += drawKey(p, t, fx, fy, k) + 4;
        p.setFont(uiFont(11));
        p.setPen(t.text3);
        const double w = QFontMetricsF(p.font()).horizontalAdvance(what);
        p.drawText(QRectF(fx + 2, foot.top(), w + 4, foot.height()), Qt::AlignVCenter, what);
        fx += w + 22;
    };
    hint({QStringLiteral("↑"), QStringLiteral("↓")}, QStringLiteral("move"));
    hint({QStringLiteral("↵")}, QStringLiteral("run"));
    hint({QStringLiteral("Esc")}, QStringLiteral("close"));
    p.setFont(uiFont(11));
    p.setPen(t.text3);
    if (!m_items.isEmpty())
        p.drawText(foot.adjusted(16, 0, -16, 0), Qt::AlignVCenter | Qt::AlignRight,
                   QStringLiteral("%1 result%2").arg(m_items.size()).arg(m_items.size() == 1 ? "" : "s"));
}
