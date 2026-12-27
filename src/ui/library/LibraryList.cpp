#include "LibraryList.h"
#include "LibraryWidgets.h"
#include "core/Autoplayer.h"
#include "core/Paths.h"
#include "core/library/SheetLibrary.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Feedback.h"

#include <QHBoxLayout>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QVBoxLayout>
#include <algorithm>

namespace {
const QStringList& sortNames() {
    static const QStringList names = {QStringLiteral("Best match"), QStringLiteral("Title"), QStringLiteral("Newest"), QStringLiteral("Board"),
                                      QStringLiteral("Most notes")};
    return names;
}

QString libraryLine(const LibraryEntry& e) {
    const LibrarySource* src = SheetLibrary::instance().sourceOf(e);
    QStringList parts;
    if (src) parts << src->shownName();
    if (e.format == SheetExtract::Format::Text || e.format == SheetExtract::Format::Problem) {
        if (const QString t = SheetExtract::transposeText(e.transpose); !t.isEmpty()) parts << t;
        parts << QStringLiteral("%1 %2").arg(QLocale().toString(e.notes), e.notes == 1 ? QStringLiteral("note") : QStringLiteral("notes"));
    } else if (e.midi) {
        parts << QStringLiteral("MIDI");
    }
    return parts.join(QStringLiteral(" · "));
}
}

PickRow::PickRow(const QString& icon, const QString& title, const QString& sub, bool strong) : m_icon(icon), m_sub(sub), m_strong(strong) {
    setText(title);
    setAccessibleName(title);
    setFixedHeight(sub.isEmpty() ? 30 : 42);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void PickRow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), cornerFor(this, Corner::Row, 7), withAlpha(t.hover, 0.85 * m_hover));
    const int iconSize = 15;
    Icons::draw(p, m_icon, m_strong ? t.accent : mix(t.text3, t.text, m_hover), 8, (height() - iconSize) / 2.0, iconSize);
    const double x = 8 + iconSize + 9, w = width() - x - 8;
    p.setFont(uiFont(13, m_strong ? QFont::DemiBold : QFont::Medium));
    p.setPen(t.text);
    const QRectF titleRect = m_sub.isEmpty() ? QRectF(x, 0, w, height()) : QRectF(x, 4, w, 18);
    p.drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(p.font()).elidedText(text(), Qt::ElideRight, int(w)));
    if (!m_sub.isEmpty()) {
        p.setFont(uiFont(11));
        p.setPen(t.text3);
        p.drawText(QRectF(x, 22, w, 16), Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(p.font()).elidedText(m_sub, Qt::ElideRight, int(w)));
    }
}

QLineEdit* searchField(const QString& placeholder, const QString& objectName) {
    auto* s = new QLineEdit;
    s->setObjectName(objectName);
    s->setPlaceholderText(placeholder);
    s->setAccessibleName(placeholder);
    s->setClearButtonEnabled(true);
    s->addAction(Icons::icon("search", Theme::p().text3), QLineEdit::LeadingPosition);
    return s;
}

QScrollArea* listArea(QVBoxLayout** list) {
    auto* scroll = new QScrollArea;
    scroll->setFocusPolicy(Qt::ClickFocus);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* host = new QWidget;
    *list = new QVBoxLayout(host);
    (*list)->setContentsMargins(0, 0, 4, 0);
    (*list)->setSpacing(1);
    scroll->setWidget(host);
    return scroll;
}

QString LibraryList::key(const char* name) const { return m_setup.settings + QLatin1String(name); }
QString LibraryList::named(const char* name) const { return m_setup.prefix + QLatin1String(name); }

LibraryList::LibraryList(const Setup& setup, QWidget* parent) : QWidget(parent), m_setup(setup) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    m_search = searchField("Search the Sheet Library", named("Search"));
    m_search->setText(Paths::settings().value(key("search")).toString());
    if (m_setup.full) {
        auto* top = new QHBoxLayout;
        top->setSpacing(4);
        top->addWidget(m_search, 1);
        m_refresh = new IconButton("refresh", "Check the Trello boards for new and changed sheets", 32, 16);
        m_refresh->setObjectName(named("Refresh"));
        connect(m_refresh, &QAbstractButton::clicked, this, [] {
            auto& lib = SheetLibrary::instance();
            if (lib.busy()) lib.cancel();
            else lib.refresh(false);
        });
        top->addWidget(m_refresh);
        v->addLayout(top);
    } else {
        v->addWidget(m_search);
    }
    QStringList views{"All", "Favorites", "Recent"};
    if (m_setup.full) views << "Mine";
    m_view = new SegmentedControl(views, std::clamp(Paths::settings().value(key("view"), 0).toInt(), 0, int(views.size()) - 1));
    m_view->setObjectName(named("View"));
    m_view->setOptionTips({"Every sheet in the library", "Sheets you starred", "Sheets you loaded from the library", "Library sheets you've added to your Sheets"});
    m_view->setStretch(true);
    v->addWidget(m_view);
    if (m_setup.full) buildFilters(v);
    m_scroll = listArea(&m_list);
    if (m_setup.full) m_list->setContentsMargins(0, 0, 0, 0);
    v->addWidget(m_scroll, 1);
    m_count = makeLabel("", 11, QFont::Normal, "3");
    m_count->setObjectName(named("Count"));
    if (m_setup.full) {
        m_count->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_boardChip = new Button("", "x", Button::Ghost, true);
        m_boardChip->setObjectName(named("Board"));
        m_boardChip->setToolTip("Show sheets from every board again");
        m_boardChip->hide();
        connect(m_boardChip, &QAbstractButton::clicked, this, [this] { showBoard(-1); });
        auto* foot = new QHBoxLayout;
        foot->setSpacing(6);
        foot->addWidget(m_count, 1);
        foot->addWidget(m_boardChip);
        v->addLayout(foot);
    } else {
        v->addWidget(m_count);
    }

    m_typing.setSingleShot(true);
    m_typing.setInterval(140);
    m_later.setSingleShot(true);
    m_later.setInterval(400);
    connect(&m_typing, &QTimer::timeout, this, [this] { refill(true); });
    connect(&m_later, &QTimer::timeout, this, [this] { refill(false); });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& t) {
        Paths::settings().setValue(key("search"), t);
        m_typing.start();
    });
    connect(m_view, &SegmentedControl::changed, this, [this](int i) {
        Paths::settings().setValue(key("view"), i);
        refill(true);
    });
    if (m_setup.midiOnly) connect(m_setup.midiOnly, &QAbstractButton::toggled, this, [this] { refill(true); });
    auto& lib = SheetLibrary::instance();
    connect(&lib, &SheetLibrary::changed, this, &LibraryList::later);
    connect(&lib, &SheetLibrary::favoritesChanged, this, [this] { refill(false); });
    connect(&lib, &SheetLibrary::refreshFinished, this, &LibraryList::later);
    if (m_setup.full) connect(&lib, &SheetLibrary::progressChanged, this, &LibraryList::showCount);
    connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, this, [this] { refill(false); });
    refill(true);
    if (!lib.loaded()) {
        QPointer<LibraryList> self(this);
        lib.loadAsync([self] { if (self) self->refill(true); });
    }
}

void LibraryList::later() {
    if (!m_later.isActive()) m_later.start();
}

void LibraryList::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    if (m_stale) refill(false);
}

void LibraryList::buildFilters(QVBoxLayout* v) {
    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    const QStringList genres = QStringList(QStringLiteral("All genres")) + QStringList(SheetExtract::categories().begin(), SheetExtract::categories().end());
    const int genre = int(genres.indexOf(Paths::settings().value(key("genre")).toString()));
    m_genre = new Dropdown(genres, genres.value(std::max(0, genre)), "layers");
    m_genre->setObjectName(named("Genre"));
    m_genre->setAccessibleName("Genre");
    m_genre->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_genre, &Dropdown::changed, this, [this] {
        Paths::settings().setValue(key("genre"), m_genre->currentIndex() > 0 ? m_genre->current() : QString());
        refill(true);
    });
    row->addWidget(m_genre, 1);
    m_sort = std::clamp(Paths::settings().value(key("sort"), 0).toInt(), 0, int(sortNames().size()) - 1);
    m_sortButton = new IconButton("list", QStringLiteral("Sort: %1").arg(sortNames()[m_sort]), 32, 16);
    m_sortButton->setObjectName(named("Sort"));
    connect(m_sortButton, &QAbstractButton::clicked, this, &LibraryList::sortMenu);
    row->addWidget(m_sortButton);
    if (m_setup.midiOnly) {
        row->addSpacing(2);
        row->addWidget(makeLabel("MIDI only", 12, QFont::Medium, "2"));
        row->addWidget(m_setup.midiOnly);
    }
    v->addLayout(row);
}

void LibraryList::sortMenu() {
    Menu m(this);
    for (int i = 0; i < sortNames().size(); ++i)
        m.addChoice(sortNames()[i], {}, i == m_sort, [this, i] {
            m_sort = i;
            Paths::settings().setValue(key("sort"), i);
            m_sortButton->setToolTip(QStringLiteral("Sort: %1").arg(sortNames()[i]));
            refill(true);
        });
    m.popupBelow(m_sortButton, true);
}

void LibraryList::showBoard(int source) {
    m_board = source;
    refill(true);
}

void LibraryList::showCount() {
    auto& lib = SheetLibrary::instance();
    if (m_refresh) {
        m_refresh->setIconName(lib.busy() ? "x" : "refresh");
        m_refresh->setToolTip(lib.busy() ? "Stop reading the boards. What's read so far is kept" : "Check the Trello boards for new and changed sheets");
    }
    const auto progress = lib.progress();
    const QString sheets = m_total == 1 ? QStringLiteral("1 sheet") : QStringLiteral("%1 sheets").arg(QLocale().toString(m_total));
    const bool reading = m_setup.full && lib.busy() && progress.total > 0;
    m_count->setVisible(m_total > 0 || reading);
    m_count->setText(reading ? QStringLiteral("%1 · reading board %2 of %3").arg(sheets).arg(progress.done).arg(progress.total) : sheets);
    if (!m_boardChip) return;
    const bool one = m_board >= 0 && m_board < lib.sources().size();
    m_boardChip->setVisible(one);
    if (one) m_boardChip->setText(lib.sources()[m_board].shownName().left(18));
}

void LibraryList::refill(bool fromTop) {
    auto& lib = SheetLibrary::instance();
    if (fromTop) m_limit = kStep;
    m_typing.stop();
    m_later.stop();
    if (m_setup.full && !isVisible()) {
        m_stale = true;
        return;
    }
    m_stale = false;
    const int at = fromTop ? 0 : m_scroll->verticalScrollBar()->value();
    Library::clearLayout(m_list);
    SheetLibrary::Query q;
    q.text = m_search->text().trimmed();
    static const SheetLibrary::View views[] = {SheetLibrary::View::All, SheetLibrary::View::Favorites, SheetLibrary::View::Recent, SheetLibrary::View::Mine};
    const int view = std::clamp(m_view->index(), 0, 3);
    q.view = views[view];
    if (m_setup.midiOnly && m_setup.midiOnly->isChecked()) q.format = SheetLibrary::Query::kMidi;
    if (m_setup.full) {
        static const SheetLibrary::Sort sorts[] = {SheetLibrary::Sort::Relevance, SheetLibrary::Sort::Title, SheetLibrary::Sort::Newest,
                                                   SheetLibrary::Sort::Source, SheetLibrary::Sort::Notes};
        q.category = m_genre->currentIndex() - 1;
        q.sort = sorts[m_sort];
        q.source = m_board;
    }
    const QVector<int> found = lib.loaded() ? lib.query(q) : QVector<int>();
    m_total = int(found.size());
    const int shown = std::min(m_total, m_limit);
    for (int i = 0; i < shown; ++i) m_list->addLayout(row(lib.entries()[found[i]]));
    if (m_total > shown) {
        auto* more = new Button(QStringLiteral("Show more"), "chevron-down", Button::Ghost, true);
        more->setObjectName(named("More"));
        connect(more, &QAbstractButton::clicked, this, [this] { m_limit += kStep; refill(false); });
        m_list->addWidget(more, 0, Qt::AlignHCenter);
    }
    if (found.isEmpty()) empty(q.category >= 0 || q.source >= 0, view);
    m_list->addStretch(1);
    showCount();
    QTimer::singleShot(0, this, [this, at] { m_scroll->verticalScrollBar()->setValue(at); });
}

void LibraryList::empty(bool filtered, int view) {
    auto& lib = SheetLibrary::instance();
    const bool unread = lib.loaded() && lib.entries().isEmpty();
    const QString text = m_search->text().trimmed();
    const QString say = !lib.loaded() ? QStringLiteral("Loading the Sheet Library…")
                      : unread && lib.busy() ? QStringLiteral("Reading the boards. Sheets appear here as each one is read.")
                      : unread ? (m_setup.full ? QStringLiteral("The Sheet Library hasn't been read yet.")
                                               : QStringLiteral("The Sheet Library hasn't been read yet. Open it once and shhh reads its boards."))
                      : !text.isEmpty() ? QStringLiteral("No sheet matches “%1”.").arg(text)
                      : m_setup.midiOnly && m_setup.midiOnly->isChecked() ? QStringLiteral("No MIDI sheets here. Turn MIDI Only off to see the others.")
                      : filtered ? QStringLiteral("Nothing fits these filters.")
                      : view == 1 ? QStringLiteral("No favorites yet: the star on a sheet adds it.")
                      : view == 3 ? QStringLiteral("No library sheets in your Sheets yet. The ones you load are listed here.")
                                  : QStringLiteral("Nothing loaded from the library yet.");
    auto* l = makeLabel(say, 12, QFont::Normal, "3", true);
    l->setObjectName(named("Empty"));
    m_list->addWidget(l);
    if (unread && !lib.busy() && m_setup.unread) {
        auto* open = new Button(m_setup.full ? QStringLiteral("Get sheets") : QStringLiteral("Open the Sheet Library"), m_setup.full ? "download" : "library",
                                Button::Secondary, true);
        open->setObjectName(named("Get"));
        connect(open, &QAbstractButton::clicked, this, [this] { m_setup.unread(); });
        m_list->addWidget(open, 0, Qt::AlignLeft);
    }
}

QLayout* LibraryList::row(const LibraryEntry& e) {
    auto& lib = SheetLibrary::instance();
    const QString id = e.id;
    const bool problem = e.format == SheetExtract::Format::Problem;
    const bool plays = e.format == SheetExtract::Format::Text || (e.midi && !problem);
    const QString mine = lib.mySheetFor(id);
    auto* pick = new PickRow(problem ? "pen" : e.format == SheetExtract::Format::Text ? "sheets" : e.midi ? "midi" : "info", e.title, libraryLine(e),
                             !mine.isEmpty() && mine == Autoplayer::instance().sheetId());
    pick->setObjectName(named("-") + id);
    pick->setMinimumWidth(60);
    pick->setToolTip(plays ? QStringLiteral("Load “%1” into the Autoplayer (it's added to your Sheets)").arg(e.title)
                     : problem ? QStringLiteral("“%1” has brackets to fix first: open it in the Sheet Library").arg(e.title)
                              : QStringLiteral("Open “%1” in the Sheet Library").arg(e.title));
    connect(pick, &QAbstractButton::clicked, this, [this, id, plays] {
        if (plays) Library::playCard(id, window(), m_setup.loaded);
        else if (m_setup.showCard) m_setup.showCard(id);
    });
    const bool fav = lib.isFavorite(id);
    auto* star = new IconButton(fav ? "star-filled" : "star", fav ? "Remove from favorites" : "Add to favorites", 26, 14);
    star->setObjectName(named("Star-") + id);
    star->setFocusPolicy(Qt::NoFocus);
    connect(star, &QAbstractButton::clicked, this, [id] {
        auto& l = SheetLibrary::instance();
        l.setFavorite(id, !l.isFavorite(id));
    });
    auto* h = new QHBoxLayout;
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(2);
    h->addWidget(pick, 1);
    h->addWidget(star, 0, Qt::AlignVCenter);
    if (m_setup.openMenu) {
        auto* more = new IconButton("more", "More actions", 26, 14);
        more->setObjectName(named("Actions-") + id);
        more->setFocusPolicy(Qt::NoFocus);
        connect(more, &QAbstractButton::clicked, this, [this, id, more] { m_setup.openMenu(id, more); });
        h->addWidget(more, 0, Qt::AlignVCenter);
    }
    return h;
}
