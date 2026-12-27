#include "Pages.h"
#include <QShortcut>
#include "core/Bus.h"
#include "core/Collections.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QDialog>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>

namespace {
QString collectionIcon(const Collection& c) {
    return c.id == CollectionStore::kFavorites ? "star" : c.id == CollectionStore::kRecentImports ? "upload" : "layers";
}

SteadyScroll* fixedList(const char* name, QVBoxLayout** list) {
    auto* scroll = new SteadyScroll;
    scroll->setObjectName(QString::fromLatin1(name));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->viewport()->setAutoFillBackground(false);
    auto* host = new QWidget;
    auto* outer = new QVBoxLayout(host);
    outer->setContentsMargins(0, 0, 6, 0);
    outer->setSpacing(0);
    *list = new QVBoxLayout;
    (*list)->setSpacing(2);
    outer->addLayout(*list);
    outer->addStretch(1);
    scroll->setWidget(host);
    host->setAutoFillBackground(false);
    return scroll;
}

class CollectionRow : public Interactive {
public:
    CollectionRow(const Collection& c, bool selected) : m_c(c) {
        setCheckable(true);
        setChecked(selected);
        setFixedHeight(44);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(c.name);
        setText(c.name);
    }
    QString id() const { return m_c.id; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (isChecked()) roundRect(p, r, Corner::Row, controlFill(t.raised, this), t.borderStrong);
        else roundRect(p, r, Corner::Row, withAlpha(t.hover, 0.7 * m_hover));
        drawFocus(p, r, Corner::Row);
        Icons::draw(p, collectionIcon(m_c), isChecked() ? t.accent : mix(t.text3, t.text, m_hover), 12, (height() - 17) / 2.0, 17);
        const QString count = QString::number(m_c.sheetIds.size());
        p.setFont(uiFont(12, QFont::Medium));
        const int cw = QFontMetrics(p.font()).horizontalAdvance(count);
        p.setPen(t.text3);
        p.drawText(QRectF(width() - cw - 14, 0, cw, height()), Qt::AlignVCenter, count);
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(isChecked() ? t.text : t.text2);
        const int avail = width() - 42 - cw - 24;
        p.drawText(QRectF(40, 0, avail, height()), Qt::AlignVCenter,
                   QFontMetrics(p.font()).elidedText(m_c.name, Qt::ElideRight, avail));
        if (m_c.smart) {
            p.setPen(Qt::NoPen);
            p.setBrush(withAlpha(t.text3, 0.6));
        }
    }
private:
    Collection m_c;
};

class CheckRow : public Interactive {
public:
    CheckRow(const QString& id, const QString& name, const QString& sub) : m_id(id), m_sub(sub) {
        setCheckable(true);
        setText(name);
        setAccessibleName(name);
        setFixedHeight(40);
        setCursor(Qt::PointingHandCursor);
    }
    QString id() const { return m_id; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        roundRect(p, r, Corner::Row, withAlpha(t.hover, 0.7 * m_hover));
        drawFocus(p, r, Corner::Row);
        const QRectF box(12, (height() - 18) / 2.0, 18, 18);
        if (isChecked()) {
            roundRect(p, box, Corner::Check, t.accent);
            Icons::draw(p, "check", t.onAccent, box.left() + 2, box.top() + 2, 14, 2.2);
        } else {
            roundRect(p, box.adjusted(0.5, 0.5, -0.5, -0.5), Corner::Check, t.panel, mix(t.borderStrong, t.borderHover, m_hover));
        }
        p.setFont(uiFont(13));
        p.setPen(t.text);
        const QFontMetrics fm(p.font());
        const int nameW = std::min(fm.horizontalAdvance(text()), width() - 200);
        p.drawText(QRectF(42, 0, nameW, height()), Qt::AlignVCenter, fm.elidedText(text(), Qt::ElideRight, nameW));
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(42 + nameW + 10, 0, width() - nameW - 62, height()), Qt::AlignVCenter, m_sub);
    }
private:
    QString m_id, m_sub;
};

QStringList pickSheets(QWidget* parent, const Collection& c) {
    QDialog dlg(parent->window());
    dlg.setWindowTitle(QStringLiteral("Add sheets to %1").arg(c.name));
    dlg.resize(520, 560);
    applyNativeTitleBar(&dlg);
    auto* v = new QVBoxLayout(&dlg);
    v->setContentsMargins(20, 18, 20, 18);
    v->setSpacing(12);
    v->addWidget(makeLabel(QStringLiteral("Choose sheets for “%1”. A sheet can be in any number of collections. "
                                          "Nothing is copied.").arg(c.name), 13, QFont::Normal, "2", true));
    auto* search = new QLineEdit;
    search->setPlaceholderText("Search sheets");
    search->setAccessibleName("Search sheets");
    search->setClearButtonEnabled(true);
    v->addWidget(search);
    auto* scroll = new QScrollArea;
    scroll->setFocusPolicy(Qt::ClickFocus);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* listHost = new QWidget;
    auto* list = new QVBoxLayout(listHost);
    list->setContentsMargins(0, 0, 0, 0);
    list->setSpacing(1);
    QList<CheckRow*> rows;
    for (const SheetEntry& e : SheetStore::instance().all()) {
        if (c.sheetIds.contains(e.id)) continue;
        auto* row = new CheckRow(e.id, e.name, Library::noteCount(e));
        rows << row;
        list->addWidget(row);
    }
    list->addStretch();
    scroll->setWidget(listHost);
    v->addWidget(scroll, 1);
    auto* none = makeLabel("Every sheet is already in this collection.", 12, QFont::Normal, "3");
    none->setVisible(rows.isEmpty());
    v->addWidget(none);
    auto* actions = new QHBoxLayout;
    auto* count = makeLabel("", 12, QFont::Normal, "3");
    actions->addWidget(count, 1);
    auto* cancel = new Button("Cancel", {}, Button::Ghost);
    auto* add = new Button("Add", "plus", Button::Primary);
    add->setEnabled(false);
    actions->addWidget(cancel);
    actions->addWidget(add);
    v->addLayout(actions);
    auto update = [rows, count, add] {
        int n = 0;
        for (auto* r : rows) n += r->isChecked();
        count->setText(n ? QStringLiteral("%1 selected").arg(n) : QString());
        add->setText(n > 1 ? QStringLiteral("Add %1 sheets").arg(n) : QStringLiteral("Add"));
        add->setEnabled(n > 0);
    };
    for (auto* r : rows) QObject::connect(r, &QAbstractButton::toggled, &dlg, update);
    QObject::connect(search, &QLineEdit::textChanged, &dlg, [rows](const QString& q) {
        for (auto* r : rows) r->setVisible(q.trimmed().isEmpty() || r->text().contains(q.trimmed(), Qt::CaseInsensitive));
    });
    QObject::connect(cancel, &QAbstractButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(add, &QAbstractButton::clicked, &dlg, &QDialog::accept);
    search->setFocus();
    if (dlg.exec() != QDialog::Accepted) return {};
    QStringList ids;
    for (auto* r : rows) if (r->isChecked()) ids << r->id();
    return ids;
}
}

CollectionsPage::CollectionsPage()
    : Page("collections", "Collections", "Group sheets your way. A sheet can be in several collections without being copied.") {
    m_search = new QLineEdit;
    m_search->setObjectName("collectionSearch");
    m_search->setPlaceholderText("Search collections and the sheets in them, by name, author or tag");
    m_search->setAccessibleName("Search collections");
    m_search->setClearButtonEnabled(true);
    m_search->addAction(Icons::icon("search", Theme::p().text2, 18), QLineEdit::LeadingPosition);
    m_search->setFont(uiFont(15));
    m_search->setFixedHeight(46);
    m_search->setTextMargins(4, 0, 4, 0);
    m_search->setMinimumWidth(160);
    m_search->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_search->setToolTip("Ctrl+F");
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& q) { setQuery(q); });
    auto* find = new QShortcut(QKeySequence::Find, this);
    find->setContext(Qt::WidgetWithChildrenShortcut);
    connect(find, &QShortcut::activated, m_search, [this] { m_search->setFocus(); m_search->selectAll(); });
    auto* searchBar = new QWidget;
    searchBar->setObjectName("collectionSearchBar");
    auto* sb = new QHBoxLayout(searchBar);
    sb->setContentsMargins(0, 0, 0, 4);
    sb->setSpacing(12);
    sb->addWidget(m_search, 1);
    m_searchCount = makeLabel("", 12, QFont::Medium, "3");
    m_searchCount->setObjectName("collectionSearchCount");
    sb->addWidget(m_searchCount);
    body()->addWidget(searchBar);
    auto* create = new Button("New collection", "plus", Button::Primary);
    connect(create, &QAbstractButton::clicked, this, [this] { createCollection(); });
    header()->add(create);

    m_row = new ResponsiveRow(900, 16);
    auto* row = m_row;
    connect(m_row, &ResponsiveRow::directionChanged, this, [this] { QTimer::singleShot(0, this, &CollectionsPage::fitLists); });
    auto* left = new QWidget;
    left->setMinimumWidth(240);
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(12);
    auto* listCard = new Card(QMargins(6, 6, 6, 6), false, 2);
    listCard->addHead("Collections");
    m_collectionScroll = fixedList("collectionList", &m_collections);
    listCard->body()->addWidget(m_collectionScroll);
    lv->addWidget(listCard);
    lv->addStretch(1);
    row->box()->addWidget(left, 2);

    auto* right = new QWidget;
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(12);
    auto* card = new Card(QMargins(20, 16, 20, 16), false, 0);
    card->addHead("Sheets");
    auto* head = new QHBoxLayout;
    head->setSpacing(8);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(2);
    m_title = makeLabel("", 18, QFont::DemiBold, "1", false, true, -0.2);
    m_meta = makeLabel("", 12, QFont::Normal, "3", true);
    titles->addWidget(m_title);
    titles->addWidget(m_meta);
    head->addLayout(titles, 1);
    m_actions = new QWidget;
    auto* ah = new QHBoxLayout(m_actions);
    ah->setContentsMargins(0, 0, 0, 0);
    ah->setSpacing(4);
    auto* up = new IconButton("arrow-up", "Move collection up", 32, 16);
    connect(up, &QAbstractButton::clicked, this, [this] {
        const auto& cols = CollectionStore::instance().userCollections();
        for (int i = 0; i < cols.size(); ++i)
            if (cols[i].id == m_current) { CollectionStore::instance().move(m_current, i - 1); break; }
    });
    auto* down = new IconButton("arrow-down", "Move collection down", 32, 16);
    connect(down, &QAbstractButton::clicked, this, [this] {
        const auto& cols = CollectionStore::instance().userCollections();
        for (int i = 0; i < cols.size(); ++i)
            if (cols[i].id == m_current) { CollectionStore::instance().move(m_current, i + 1); break; }
    });
    auto* rename = new IconButton("pen", "Rename collection", 32, 16);
    connect(rename, &QAbstractButton::clicked, this, [this] {
        const Collection c = CollectionStore::instance().find(m_current);
        if (c.id.isEmpty() || c.smart) return;
        const auto name = Library::askText(this, "Rename collection", "Name", c.name, "Rename");
        if (!name || name->isEmpty() || *name == c.name) return;
        QString err;
        if (CollectionStore::instance().rename(c.id, *name, &err)) toast("Collection renamed", "pen");
        else notifyError(err);
    });
    auto* remove = new IconButton("trash", "Delete collection", 32, 16);
    connect(remove, &QAbstractButton::clicked, this, [this] {
        const Collection c = CollectionStore::instance().find(m_current);
        if (c.id.isEmpty() || c.smart) return;
        if (!Library::confirm(this, "Delete collection", QStringLiteral("Delete the collection “%1”?").arg(c.name),
                              "The sheets in it stay in your library.", "Delete"))
            return;
        CollectionStore::instance().remove(c.id);
        m_current = CollectionStore::kFavorites;
        toast(QStringLiteral("Deleted “%1”").arg(c.name), "trash");
    });
    ah->addWidget(up);
    ah->addWidget(down);
    ah->addWidget(rename);
    ah->addWidget(remove);
    head->addWidget(m_actions, 0, Qt::AlignTop);
    m_add = new Button("Add sheets", "plus", Button::Secondary, true);
    connect(m_add, &QAbstractButton::clicked, this, &CollectionsPage::addSheets);
    head->addWidget(m_add, 0, Qt::AlignTop);
    m_clearImports = new Button("Clear list", "trash", Button::Ghost, true);
    m_clearImports->setObjectName("collectionClearImports");
    m_clearImports->setToolTip("Empty Recently imported. The sheets stay in your library");
    connect(m_clearImports, &QAbstractButton::clicked, this, [] {
        CollectionStore::instance().clearRecentImports();
        toast("Recently imported is empty. Your sheets are still in your library", "trash");
    });
    head->addWidget(m_clearImports, 0, Qt::AlignTop);
    card->body()->addLayout(head);
    card->body()->addSpacing(14);
    m_sheetScroll = fixedList("collectionSheets", &m_sheets);
    card->body()->addWidget(m_sheetScroll);
    rv->addWidget(card);
    rv->addStretch(1);
    row->box()->addWidget(right, 3);
    body()->addWidget(row);
    finish();

    m_current = CollectionStore::kFavorites;
    m_rebuild.setSingleShot(true);
    m_rebuild.setInterval(0);
    connect(&m_rebuild, &QTimer::timeout, this, [this] { if (isVisible()) rebuild(); });
    connect(&CollectionStore::instance(), &CollectionStore::changed, this, [this] { m_rebuild.start(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { m_rebuild.start(); });
    connect(&Bus::instance(), &Bus::openCollection, this, &CollectionsPage::select);
    rebuild();
}

void CollectionsPage::resizeEvent(QResizeEvent* e) {
    Page::resizeEvent(e);
    QTimer::singleShot(0, this, &CollectionsPage::fitLists);
}

void CollectionsPage::fitLists() {
    constexpr int pageBottom = 48;
    const bool beside = m_row->horizontal();
    auto room = [this](const QWidget* list, int cardBottom) {
        return viewport()->height() - list->mapTo(widget(), QPoint()).y() - cardBottom - pageBottom;
    };
    m_collectionScroll->setFixedHeight(beside ? std::max(kListMin, room(m_collectionScroll, 8)) : kListMin);
    m_sheetScroll->setFixedHeight(beside ? std::max(kListMin, room(m_sheetScroll, 16)) : kListStacked);
}

void CollectionsPage::select(const QString& id) {
    if (CollectionStore::instance().find(id).id.isEmpty()) return;
    m_current = id;
    rebuild();
}

QString CollectionsPage::createCollection(const QString& name) {
    QString chosen = name;
    if (chosen.isEmpty()) {
        const auto asked = Library::askText(this, "New collection", "Name",
                                            CollectionStore::instance().uniqueName("New collection"), "Create");
        if (!asked || asked->isEmpty()) return {};
        chosen = *asked;
    }
    QString err;
    const QString id = CollectionStore::instance().create(chosen, &err);
    if (id.isEmpty()) { notifyError(err); return {}; }
    m_current = id;
    rebuild();
    toast(QStringLiteral("Created “%1”").arg(CollectionStore::instance().find(id).name), "layers");
    return id;
}

void CollectionsPage::setQuery(const QString& q) {
    if (m_search->text() != q) { const QSignalBlocker b(m_search); m_search->setText(q); }
    if (q.trimmed() == m_query) return;
    m_query = q.trimmed();
    rebuild();
}

bool CollectionsPage::sheetMatches(const SheetEntry& e) const {
    if (m_query.isEmpty()) return true;
    return e.name.contains(m_query, Qt::CaseInsensitive) || e.author.contains(m_query, Qt::CaseInsensitive)
        || e.tags.join(' ').contains(m_query, Qt::CaseInsensitive);
}

void CollectionsPage::rebuild() {
    const int listAt = m_collectionScroll->verticalScrollBar()->value();
    const int sheetsAt = m_shown == m_current ? m_sheetScroll->verticalScrollBar()->value() : 0;
    Library::clearLayout(m_collections);
    const auto all = CollectionStore::instance().all();
    if (CollectionStore::instance().find(m_current).id.isEmpty()) m_current = CollectionStore::kFavorites;
    m_visibleCollections.clear();
    auto shown = [this](const Collection& c) {
        if (m_query.isEmpty() || c.name.contains(m_query, Qt::CaseInsensitive)) return true;
        for (const QString& sid : c.sheetIds)
            if (const SheetEntry* e = SheetStore::instance().find(sid); e && sheetMatches(*e)) return true;
        return false;
    };
    bool currentShown = false;
    for (const Collection& c : all) currentShown |= c.id == m_current && shown(c);
    if (!currentShown)
        for (const Collection& c : all) if (shown(c)) { m_current = c.id; break; }
    bool userHeading = false;
    for (const Collection& c : all) {
        if (!shown(c)) continue;
        m_visibleCollections << c.id;
        if (!c.smart && !userHeading) {
            userHeading = true;
            m_collections->addSpacing(6);
            m_collections->addWidget(new Divider(false, 6));
            m_collections->addSpacing(6);
        }
        auto* row = new CollectionRow(c, c.id == m_current);
        const QString id = c.id;
        connect(row, &QAbstractButton::clicked, this, [this, id] { select(id); });
        m_collections->addWidget(row);
    }
    if (m_visibleCollections.isEmpty()) {
        auto* none = makeLabel(QStringLiteral("No collection or sheet matches “%1”.").arg(m_query), 12, QFont::Normal, "3", true);
        none->setContentsMargins(8, 6, 8, 6);
        m_collections->addWidget(none);
    } else if (!userHeading && m_query.isEmpty()) {
        m_collections->addSpacing(8);
        auto* hint = makeLabel("Make your own (Practice, Classical, Personal…) with New collection.", 12, QFont::Normal, "3", true);
        hint->setContentsMargins(8, 4, 8, 6);
        m_collections->addWidget(hint);
    }
    const int n = int(m_visibleCollections.size());
    m_searchCount->setText(m_query.isEmpty() ? QStringLiteral("%1 collection%2").arg(n).arg(n == 1 ? "" : "s")
                                             : n == 0 ? QStringLiteral("No matches")
                                                      : QStringLiteral("%1 matching collection%2").arg(n).arg(n == 1 ? "" : "s"));
    rebuildSheets();
    m_shown = m_current;
    QTimer::singleShot(0, this, [this, listAt, sheetsAt] {
        fitLists();
        m_collectionScroll->verticalScrollBar()->setValue(listAt);
        m_sheetScroll->verticalScrollBar()->setValue(sheetsAt);
    });
}

void CollectionsPage::rebuildSheets() {
    Library::clearLayout(m_sheets);
    m_visibleSheets.clear();
    const Collection c = CollectionStore::instance().find(m_current);
    const auto& users = CollectionStore::instance().userCollections();
    int index = -1;
    for (int i = 0; i < users.size(); ++i) if (users[i].id == c.id) index = i;
    m_title->setText(c.name);
    m_meta->setText(c.id == CollectionStore::kFavorites ? QStringLiteral("Sheets you starred. %1 sheet%2.").arg(c.sheetIds.size()).arg(c.sheetIds.size() == 1 ? "" : "s")
                    : c.id == CollectionStore::kRecentImports ? QStringLiteral("Sheets imported in the last %1 days. Fills itself.").arg(CollectionStore::kRecentImportDays)
                    : QStringLiteral("%1 sheet%2 · created %3").arg(c.sheetIds.size()).arg(c.sheetIds.size() == 1 ? "" : "s", Library::relativeTime(c.created)));
    m_actions->setVisible(!c.smart);
    if (!c.smart) {
        const auto buttons = m_actions->findChildren<IconButton*>();
        if (buttons.size() >= 2) {
            buttons[0]->setEnabled(index > 0);
            buttons[1]->setEnabled(index >= 0 && index < users.size() - 1);
        }
    }
    m_add->setVisible(c.id != CollectionStore::kRecentImports);
    m_clearImports->setVisible(c.id == CollectionStore::kRecentImports && !c.sheetIds.isEmpty());
    m_add->setText(c.id == CollectionStore::kFavorites ? "Add favorites" : "Add sheets");

    if (c.sheetIds.isEmpty()) {
        m_sheets->addWidget(makeLabel(c.id == CollectionStore::kFavorites ? "No favorites yet. Star sheets to collect them here."
                                      : c.id == CollectionStore::kRecentImports ? "Nothing imported recently."
                                      : "This collection is empty. Press Add sheets to fill it.", 12, QFont::Normal, "3", true));
        return;
    }
    for (const QString& sid : c.sheetIds) {
        const SheetEntry* e = SheetStore::instance().find(sid);
        if (!e || !sheetMatches(*e)) continue;
        m_visibleSheets << sid;
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        auto* item = new SheetItem(*e, SheetItem::Row);
        item->setToolTip(QStringLiteral("Open “%1” in Sheets · double-click to load it into the Autoplayer").arg(e->name));
        connect(item, &QAbstractButton::clicked, this, [sid] {
            navigateTo("sheets");
            emit Bus::instance().openSheet(sid);
        });
        connect(item, &SheetItem::opened, this, [this](const QString& id) { Library::loadIntoAutoplayer(id, this); });
        line->addWidget(item, 1);
        auto* load = new Button("Load in Autoplayer", "play", Button::Ghost, true);
        load->setObjectName("load-" + sid);
        load->setToolTip(QStringLiteral("Load “%1” into the Autoplayer").arg(e->name));
        connect(load, &QAbstractButton::clicked, this, [this, sid] { Library::loadIntoAutoplayer(sid, this); });
        line->addWidget(load, 0, Qt::AlignVCenter);
        auto* copy = new IconButton("copy", QStringLiteral("Copy sheet: “%1”").arg(e->name), 30, 15);
        copy->setObjectName("copy-" + sid);
        connect(copy, &QAbstractButton::clicked, this, [sid] { Library::copySheet(sid); });
        line->addWidget(copy, 0, Qt::AlignVCenter);
        if (c.id != CollectionStore::kRecentImports) {
            auto* out = new IconButton("x", c.id == CollectionStore::kFavorites ? QStringLiteral("Remove from Favorites")
                                                                                 : QStringLiteral("Remove from this collection"), 30, 15);
            const QString cid = c.id;
            connect(out, &QAbstractButton::clicked, this, [cid, sid, name = e->name] {
                if (CollectionStore::instance().removeSheet(cid, sid))
                    toast(QStringLiteral("Removed “%1”").arg(name), "x");
            });
            line->addWidget(out);
        }
        m_sheets->addLayout(line);
    }
    if (m_visibleSheets.isEmpty() && !m_query.isEmpty())
        m_sheets->addWidget(makeLabel(QStringLiteral("No sheet in “%1” matches “%2”.").arg(c.name, m_query), 12, QFont::Normal, "3", true));
}

void CollectionsPage::addSheets() {
    const Collection c = CollectionStore::instance().find(m_current);
    if (c.id.isEmpty() || c.id == CollectionStore::kRecentImports) return;
    const QStringList ids = pickSheets(this, c);
    if (ids.isEmpty()) return;
    int added = 0;
    for (const QString& id : ids) added += CollectionStore::instance().addSheet(c.id, id);
    toast(added == 1 ? QStringLiteral("Added 1 sheet to “%1”").arg(c.name) : QStringLiteral("Added %1 sheets to “%2”").arg(added).arg(c.name),
          "layers");
}
