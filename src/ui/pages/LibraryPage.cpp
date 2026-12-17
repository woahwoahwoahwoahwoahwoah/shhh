#include "Pages.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/SheetCatalog.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/Pager.h"
#include "ui/library/LibraryWidgets.h"

#include <QDialog>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QStandardPaths>
#include <algorithm>

namespace {
QString duration(qint64 ms) {
    const qint64 s = (ms + 500) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

Tag::Tone toneFor(const QString& category) {
    if (category == "Classical") return Tag::Info;
    if (category == "Video Game Music") return Tag::Success;
    if (category == "Anime") return Tag::Danger;
    if (category == "Pop") return Tag::Warning;
    return Tag::Neutral;
}

// Four dots, filled up to the sheet's difficulty.
class LevelDots : public QWidget {
public:
    explicit LevelDots(int level) : m_level(level) {
        setFixedSize(4 * 9, 12);
        setToolTip(SheetCatalog::levels().value(level));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QColor on = m_level == 0 ? t.success : m_level == 1 ? t.info : m_level == 2 ? t.warning : t.danger;
        for (int i = 0; i < 4; ++i) {
            p.setPen(Qt::NoPen);
            p.setBrush(i <= m_level ? on : withAlpha(t.text3, 0.35));
            p.drawEllipse(QPointF(4.5 + i * 9, 6), 3, 3);
        }
    }
private:
    int m_level;
};
} // namespace

LibraryPage::LibraryPage()
    : Page("library", "Sheet Library", "Ready-made sheets to discover and play. Add one to make it yours.", 1180) {
    auto* addPack = new Button("Add pack…", "upload", Button::Secondary);
    addPack->setObjectName("addPack");
    addPack->setToolTip("Add sheets to the library from a shhh library pack (.json)");
    connect(addPack, &QAbstractButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(window(), "Add a library pack",
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation), "shhh library packs (*.json)");
        if (path.isEmpty()) return;
        QString err;
        const QString id = SheetCatalog::instance().importPack(path, &err);
        if (id.isEmpty()) { notifyError(err); return; }
        for (const CatalogPack& p : SheetCatalog::instance().packs())
            if (p.id == id)
                toast(p.problems.isEmpty() ? QStringLiteral("Added “%1” — %2 sheets").arg(p.name).arg(p.sheets)
                                           : QStringLiteral("Added “%1” — %2 sheets (%3 left out)").arg(p.name).arg(p.sheets).arg(p.problems.size()), "upload");
    });
    header()->add(addPack);
    m_packsButton = new Button("Packs", "layers", Button::Ghost);
    m_packsButton->setObjectName("packs");
    connect(m_packsButton, &QAbstractButton::clicked, this, &LibraryPage::packsMenu);
    header()->add(m_packsButton);
    auto* folder = new IconButton("folder", "Open your sheets folder in File Explorer (change it in Settings › Application)");
    folder->setObjectName("openSheetsFolder");
    connect(folder, &QAbstractButton::clicked, this, [] { Library::openSheetsFolder(); });
    header()->add(folder);

    // Categories: chips that wrap on narrow windows.
    auto* chips = new ChipFlow;
    m_chips = chips;
    const QStringList keys = {"all", "popular", "recent", "Classical", "Video Game Music", "Anime", "Pop", "Other"};
    const QStringList names = {"All", "Popular", "Recently added", "Classical", "Video game music", "Anime", "Pop", "Other genres"};
    const QStringList icons = {"grid", "star", "clock", "sound", "sparkle", "eye", "activity", "layers"};
    for (int i = 0; i < keys.size(); ++i) {
        auto* chip = new Chip(names[i], icons[i]);
        chip->setObjectName("category-" + keys[i]);
        chip->setChecked(keys[i] == m_category);
        connect(chip, &QAbstractButton::clicked, this, [this, key = keys[i]] { setCategory(key); });
        m_chipButtons.insert(keys[i], chip);
        chips->add(chip);
    }
    body()->addWidget(m_chips);

    auto* bar = new QHBoxLayout;
    bar->setSpacing(8);
    m_search = new QLineEdit;
    m_search->setObjectName("librarySearch");
    m_search->setPlaceholderText("Search by title, composer, genre or tag");
    m_search->setClearButtonEnabled(true);
    m_search->addAction(Icons::icon("search", Theme::p().text3), QLineEdit::LeadingPosition);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& q) { m_query = q.trimmed(); filtersChanged(); });
    bar->addWidget(m_search, 1);
    QStringList levels = {"Any difficulty"};
    levels << SheetCatalog::levels();
    m_level = new Dropdown(levels, levels.first(), "activity");
    m_level->setObjectName("libraryLevel");
    connect(m_level, &Dropdown::changed, this, [this] { filtersChanged(); });
    bar->addWidget(m_level);
    const QStringList sorts = {"Popularity", "Title", "Composer", "Difficulty", "Duration", "Recently added"};
    m_sort = new Dropdown(sorts, sorts.first(), "list");
    m_sort->setObjectName("librarySort");
    connect(m_sort, &Dropdown::changed, this, [this] { filtersChanged(); });
    bar->addWidget(m_sort);
    m_grid = Paths::settings().value("library/view", "grid").toString() != QLatin1String("list");   // grid is the default
    m_viewToggle = new SegmentedControl({"Grid", "List"}, m_grid ? 0 : 1);
    m_viewToggle->setObjectName("libraryView");
    connect(m_viewToggle, &SegmentedControl::changed, this, [this](int i) { setGridView(i == 0); });
    bar->addWidget(m_viewToggle);
    body()->addLayout(bar);

    auto* countRow = new QHBoxLayout;
    m_count = makeLabel("", 12, QFont::Medium, "3");
    m_count->setObjectName("libraryCount");
    countRow->addWidget(m_count);
    countRow->addStretch();
    body()->addLayout(countRow);

    m_gridHost = new ResponsiveGrid(230, 4, 14);
    body()->addWidget(m_gridHost);
    auto* listWrap = new QWidget;
    m_list = new QVBoxLayout(listWrap);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(8);
    m_listHost = listWrap;
    body()->addWidget(listWrap);
    // Pages: a few sheets at a time, with the page and its size under them.
    m_pager = new Pager("library/pageSize");
    m_pager->setObjectName("libraryPager");
    connect(m_pager, &Pager::changed, this, [this] {
        rebuild();
        ensureWidgetVisible(m_count, 0, 60);   // a new page reads from its top
    });
    body()->addWidget(m_pager);
    m_empty = new Card(QMargins(24, 22, 24, 22), false, 6);
    m_emptyText = makeLabel("", 13, QFont::Normal, "2", true);
    m_empty->body()->addWidget(m_emptyText);
    body()->addWidget(m_empty);
    m_sources = makeLabel("", 12, QFont::Normal, "3", true);
    m_sources->setObjectName("librarySources");
    body()->addWidget(m_sources);
    body()->addStretch(1);
    finish();

    m_rebuild.setSingleShot(true);
    m_rebuild.setInterval(0);
    connect(&m_rebuild, &QTimer::timeout, this, [this] { if (isVisible()) rebuild(); });
    connect(&SheetCatalog::instance(), &SheetCatalog::changed, &m_rebuild, qOverload<>(&QTimer::start));
    connect(&SheetStore::instance(), &SheetStore::changed, &m_rebuild, qOverload<>(&QTimer::start));   // "Added" marks
    rebuild();
}

void LibraryPage::activated() { rebuild(); }

void LibraryPage::setQuery(const QString& q) { m_search->setText(q); }

void LibraryPage::setCategory(const QString& key) {
    m_category = key;
    for (auto it = m_chipButtons.begin(); it != m_chipButtons.end(); ++it) it.value()->setChecked(it.key() == key);
    filtersChanged();
}

void LibraryPage::filtersChanged() {
    m_pager->reset();
    rebuild();
}

QStringList LibraryPage::pageIds() const {
    const QStringList all = visibleIds();
    return all.mid(m_pager->first(), m_pager->end() - m_pager->first());
}

void LibraryPage::showPageOf(const QString& id) {
    const int at = int(visibleIds().indexOf(id));
    if (at >= 0) m_pager->setPage(m_pager->pageOf(at));
}

void LibraryPage::setGridView(bool grid) {
    m_grid = grid;
    m_viewToggle->setIndex(grid ? 0 : 1, false);
    Paths::settings().setValue("library/view", grid ? "grid" : "list");
    rebuild();
}

void LibraryPage::setLevelFilter(int level) {
    m_level->setCurrent(level < 0 || level >= SheetCatalog::levels().size() ? QStringLiteral("Any difficulty") : SheetCatalog::levels()[level]);
}
void LibraryPage::setSortBy(const QString& sort) { m_sort->setCurrent(sort); }

// The sheets shown: category, difficulty and search, in the chosen order.
QVector<const CatalogSheet*> LibraryPage::shown() const {
    const auto& cat = SheetCatalog::instance();
    QVector<const CatalogSheet*> out;
    const int level = m_level->currentIndex() - 1;
    for (const CatalogSheet& s : cat.sheets()) {
        if (m_category == "popular" && !cat.isPopular(s)) continue;
        if (m_category == "recent" && !cat.isRecent(s)) continue;
        if (m_category != "all" && m_category != "popular" && m_category != "recent" && s.category != m_category) continue;
        if (level >= 0 && s.level != level) continue;
        if (!m_query.isEmpty()) {
            const QString hay = QStringList{s.title, s.composer, s.genre, s.category, s.tags.join(' ')}.join(' ');
            if (!hay.contains(m_query, Qt::CaseInsensitive)) continue;
        }
        out << &s;
    }
    const QString sort = m_sort->current();
    std::stable_sort(out.begin(), out.end(), [&](const CatalogSheet* a, const CatalogSheet* b) {
        if (sort == "Title") return a->title.localeAwareCompare(b->title) < 0;
        if (sort == "Composer") return a->composer.localeAwareCompare(b->composer) < 0;
        if (sort == "Difficulty") return a->level != b->level ? a->level < b->level : a->title.localeAwareCompare(b->title) < 0;
        if (sort == "Duration") return a->durationMs < b->durationMs;
        if (sort == "Recently added") return a->added > b->added;
        return a->popularity != b->popularity ? a->popularity > b->popularity : a->title.localeAwareCompare(b->title) < 0;
    });
    return out;
}

QStringList LibraryPage::visibleIds() const {
    QStringList ids;
    for (const CatalogSheet* s : shown()) ids << s->id;
    return ids;
}

QWidget* LibraryPage::card(const CatalogSheet& s, bool grid) {
    auto* c = new Card(grid ? QMargins(16, 14, 16, 14) : QMargins(16, 10, 12, 10), true, grid ? 6 : 0);
    c->setObjectName("catalog-" + s.id);
    c->setToolTip(QStringLiteral("Preview “%1”").arg(s.title));
    connect(c, &Card::clicked, this, [this, id = s.id] { preview(id); });
    const QString mine = SheetCatalog::instance().mySheetFor(s.id);
    auto* add = new Button(mine.isEmpty() ? "Add" : "Added", mine.isEmpty() ? "plus" : "check", Button::Ghost, true);
    add->setObjectName("add");
    add->setEnabled(mine.isEmpty());
    add->setToolTip(mine.isEmpty() ? "Add to your sheets" : "Already in your sheets");
    connect(add, &QAbstractButton::clicked, this, [this, id = s.id] { addToMySheets(id); });
    auto* play = new IconButton("play", "Play now: add it to your sheets and load it into the Autoplayer", 28, 14);
    play->setObjectName("play");
    connect(play, &QAbstractButton::clicked, this, [this, id = s.id] { playNow(id); });
    auto* copy = new IconButton("copy", "Copy sheet — its notation, to paste anywhere", 28, 14);
    copy->setObjectName("copy");
    connect(copy, &QAbstractButton::clicked, this, [notation = s.notation, title = s.title] { Library::copyNotation(notation, title); });
    auto* title = makeLabel(s.title, grid ? 15 : 14, QFont::DemiBold, "1", grid);
    auto* composer = makeLabel(s.composer.isEmpty() ? QStringLiteral("Unknown") : s.composer, 12, QFont::Normal, "2", grid);
    auto* meta = makeLabel(QStringLiteral("%1 · %2 notes%3").arg(duration(s.durationMs)).arg(s.notes)
                               .arg(s.genre.isEmpty() || s.genre == s.category ? QString() : QStringLiteral(" · ") + s.genre), 12, QFont::Normal, "3");
    auto* level = new QHBoxLayout;
    level->setSpacing(6);
    level->addWidget(new LevelDots(s.level));
    level->addWidget(makeLabel(s.difficulty, 12, QFont::Normal, "3"));
    if (grid) {
        auto* top = new QHBoxLayout;
        top->addWidget(new Tag(s.category == "Video Game Music" ? QStringLiteral("Video game") : s.category, toneFor(s.category), true));
        if (SheetCatalog::instance().isPopular(s)) top->addWidget(new Tag("Popular", Tag::Accent));
        top->addStretch();
        c->body()->addLayout(top);
        c->body()->addSpacing(4);
        c->body()->addWidget(title);
        c->body()->addWidget(composer);
        c->body()->addSpacing(2);
        c->body()->addLayout(level);
        c->body()->addWidget(meta);
        c->body()->addSpacing(4);
        auto* actions = new QHBoxLayout;
        actions->addWidget(add);
        actions->addStretch();
        actions->addWidget(copy);
        actions->addWidget(play);
        c->body()->addLayout(actions);
    } else {
        auto* row = new QHBoxLayout;
        row->setSpacing(12);
        auto* text = new QVBoxLayout;
        text->setSpacing(1);
        text->addWidget(title);
        text->addWidget(composer);
        row->addLayout(text, 1);
        row->addWidget(new Tag(s.category == "Video Game Music" ? QStringLiteral("Video game") : s.category, toneFor(s.category), true));
        row->addLayout(level);
        row->addWidget(meta);
        row->addWidget(add);
        row->addWidget(copy);
        row->addWidget(play);
        c->body()->addLayout(row);
    }
    return c;
}

void LibraryPage::rebuild() {
    m_gridHost->clear();
    Library::clearLayout(m_list);
    const auto items = shown();
    // Only the page shown is built: a big library stays quick.
    m_pager->setCount(int(items.size()));
    for (int i = m_pager->first(); i < m_pager->end(); ++i) {
        if (m_grid) m_gridHost->add(card(*items[i], true));
        else m_list->addWidget(card(*items[i], false));
    }
    m_gridHost->setVisible(m_grid && !items.isEmpty());
    m_listHost->setVisible(!m_grid && !items.isEmpty());
    m_pager->setVisible(!items.isEmpty());
    m_empty->setVisible(items.isEmpty());
    const auto& cat = SheetCatalog::instance();
    if (items.isEmpty()) {
        const bool filtered = !m_query.isEmpty() || m_level->currentIndex() > 0;
        m_emptyText->setText(filtered ? QStringLiteral("No sheets match. Try other words or another difficulty.")
                             : QStringLiteral("No %1 sheets yet. The library grows with packs: add one with Add pack… (a .json file in the "
                                              "shhh library format — see the README).").arg(m_chipButtons.value(m_category)->text()));
    }
    m_count->setText(m_pager->pageCount() > 1
                         ? QStringLiteral("%1 sheets · %2–%3 shown").arg(items.size()).arg(m_pager->first() + 1).arg(m_pager->end())
                         : QStringLiteral("%1 sheet%2").arg(items.size()).arg(items.size() == 1 ? "" : "s"));
    QStringList from;
    int left = 0;
    for (const CatalogPack& p : cat.packs()) {
        from << QStringLiteral("%1 (%2)").arg(p.name).arg(p.sheets);
        left += int(p.problems.size());
    }
    m_sources->setText(QStringLiteral("From %1.%2 Sheets you add are copied into your Sheets, where they're yours to edit.")
                           .arg(from.join(QStringLiteral(", ")))
                           .arg(left ? QStringLiteral(" %1 sheet%2 couldn't be read and %3 left out — see Packs.").arg(left).arg(left == 1 ? "" : "s", left == 1 ? "is" : "are")
                                     : QString()));
}

void LibraryPage::packsMenu() {
    Menu m(this);
    for (const CatalogPack& p : SheetCatalog::instance().packs()) {
        auto* sub = new Menu(&m);
        sub->setTitle(QStringLiteral("%1 — %2 sheet%3%4").arg(p.name).arg(p.sheets).arg(p.sheets == 1 ? "" : "s").arg(p.builtin ? " (built in)" : ""));
        sub->setIcon(Icons::icon("layers", Theme::p().text2));
        QAction* info = sub->add(p.author.isEmpty() ? QStringLiteral("No author given") : QStringLiteral("By %1").arg(p.author), {}, {}, {});
        info->setEnabled(false);
        for (const QString& problem : p.problems.mid(0, 8)) sub->add(QStringLiteral("Left out: %1").arg(problem), "x", {}, {})->setEnabled(false);
        if (p.problems.size() > 8) sub->add(QStringLiteral("…and %1 more left out").arg(p.problems.size() - 8), {}, {}, {})->setEnabled(false);
        if (!p.builtin) {
            sub->addSeparator();
            sub->add("Remove pack…", "trash", {}, [this, id = p.id, name = p.name] {
                if (!Library::confirm(this, "Remove pack", QStringLiteral("Remove “%1” from the library?").arg(name),
                                      "Sheets you already added to your Sheets stay there.", "Remove"))
                    return;
                if (SheetCatalog::instance().removePack(id)) toast("Pack removed", "trash");
            }, true);
        }
        m.addMenu(sub);
    }
    m.addSeparator();
    m.add("Add pack…", "upload", {}, [this] { findChild<Button*>("addPack")->click(); });
    m.popupBelow(m_packsButton, true);
}

QString LibraryPage::addToMySheets(const QString& id) {
    QString err;
    const bool had = !SheetCatalog::instance().mySheetFor(id).isEmpty();
    const QString sheet = SheetCatalog::instance().addToMySheets(id, &err);
    if (sheet.isEmpty()) { notifyError(err); return {}; }
    if (!had) toast(QStringLiteral("“%1” added to your Sheets").arg(SheetStore::instance().find(sheet)->name), "plus");
    m_rebuild.start();
    return sheet;
}

bool LibraryPage::playNow(const QString& id) {
    const QString sheet = addToMySheets(id);
    return !sheet.isEmpty() && Library::loadIntoAutoplayer(sheet, this, true);
}

void LibraryPage::preview(const QString& id) {
    const CatalogSheet* s = SheetCatalog::instance().find(id);
    if (!s) return;
    QDialog dlg(window());
    dlg.setWindowTitle(s->title);
    dlg.setMinimumWidth(560);
    auto* v = new QVBoxLayout(&dlg);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    auto* head = new QHBoxLayout;
    auto* text = new QVBoxLayout;
    text->setSpacing(2);
    text->addWidget(makeLabel(s->title, 18, QFont::DemiBold));
    text->addWidget(makeLabel(s->composer, 13, QFont::Normal, "2"));
    head->addLayout(text, 1);
    head->addWidget(new Tag(s->category, toneFor(s->category), true), 0, Qt::AlignTop);
    v->addLayout(head);
    auto* facts = new QGridLayout;
    facts->setHorizontalSpacing(18);
    facts->setVerticalSpacing(4);
    int row = 0;
    auto fact = [&](const QString& k, const QString& val) {
        if (val.isEmpty()) return;
        facts->addWidget(makeLabel(k, 12, QFont::Normal, "3"), row / 2, (row % 2) * 2);
        facts->addWidget(makeLabel(val, 12, QFont::Medium, "1"), row / 2, (row % 2) * 2 + 1);
        ++row;
    };
    fact("Difficulty", s->difficulty);
    fact("Duration", QStringLiteral("about %1").arg(duration(s->durationMs)));
    fact("Genre", s->genre);
    fact("Notes", QStringLiteral("%1 (%2 keys)").arg(s->notes).arg(s->keys));
    fact("Added", s->added.isValid() ? QLocale().toString(s->added, QLocale::ShortFormat) : QString());
    fact("Source", s->packName);
    fact("License", s->license);
    if (!s->tags.isEmpty()) fact("Tags", s->tags.join(", "));
    v->addLayout(facts);
    if (!s->description.isEmpty()) v->addWidget(makeLabel(s->description, 12, QFont::Normal, "2", true));
    auto* notation = new SheetEditor;
    notation->setViewer(true);
    notation->setPlainText(s->notation);
    notation->setMinimumHeight(170);
    v->addWidget(notation, 1);
    auto* actions = new QHBoxLayout;
    auto* close = new Button("Close", {}, Button::Ghost);
    QObject::connect(close, &QAbstractButton::clicked, &dlg, &QDialog::reject);
    actions->addWidget(close);
    actions->addStretch();
    auto* copy = new Button("Copy sheet", "copy", Button::Ghost);
    QObject::connect(copy, &QAbstractButton::clicked, &dlg, [notation = s->notation, title = s->title] { Library::copyNotation(notation, title); });
    actions->addWidget(copy);
    const QString mine = SheetCatalog::instance().mySheetFor(id);
    auto* add = new Button(mine.isEmpty() ? "Add to my sheets" : "Open in Sheets", mine.isEmpty() ? "plus" : "sheets", Button::Secondary);
    QObject::connect(add, &QAbstractButton::clicked, &dlg, [this, &dlg, id, mine] {
        const QString sheet = mine.isEmpty() ? addToMySheets(id) : mine;
        if (sheet.isEmpty()) return;
        dlg.accept();
        navigateTo("sheets");
        emit Bus::instance().openSheet(sheet);
    });
    auto* play = new Button("Play now", "play", Button::Primary);
    QObject::connect(play, &QAbstractButton::clicked, &dlg, [this, &dlg, id] { if (playNow(id)) dlg.accept(); });
    actions->addWidget(add);
    actions->addWidget(play);
    v->addLayout(actions);
    applyNativeTitleBar(&dlg);
    dlg.exec();
}
