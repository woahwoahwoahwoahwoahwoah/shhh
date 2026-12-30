#include "ScoreSearch.h"
#include "LibraryWidgets.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/transcribe/ScoreFile.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Pager.h"
#include "ui/transcribe/ImportHistory.h"
#include "ui/transcribe/ScoreImportView.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QLineEdit>
#include <QLocale>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

using Players = ScoreListing::Players;

namespace {
constexpr int kComposers = 14;

QString counted(int n, const char* one, const char* many) {
    return QStringLiteral("%1 %2").arg(QLocale(QLocale::English, QLocale::UnitedStates).toString(n), QLatin1String(n == 1 ? one : many));
}

QString playersName(Players p) {
    return p == Players::Piano ? QStringLiteral("Piano") : p == Players::Song ? QStringLiteral("Voice and piano") : QStringLiteral("Ensemble");
}

QScrollArea* areaAround(QWidget* w) {
    for (QWidget* p = w->parentWidget(); p; p = p->parentWidget())
        if (auto* area = qobject_cast<QScrollArea*>(p)) return area;
    return nullptr;
}

QString webAddress(const QString& text) {
    QUrl url(QStringLiteral("https://musescore.com/sheetmusic"));
    if (!text.isEmpty()) {
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("text"), QString::fromLatin1(QUrl::toPercentEncoding(text)));
        url.setQuery(q);
    }
    return url.toString(QUrl::FullyEncoded);
}

class SourceLine : public QWidget {
public:
    SourceLine(int source, const ScoreCatalog::Shelf& shelf) {
        const ScoreLists::Source& s = ScoreLists::sources()[source];
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(0, 7, 0, 7);
        h->setSpacing(12);
        auto* words = new QVBoxLayout;
        words->setSpacing(0);
        words->addWidget(makeLabel(s.name, 13, QFont::Medium));
        const QString about = shelf.scores ? QStringLiteral("%1. %2").arg(s.holds, counted(shelf.scores, "score", "scores")) : s.holds;
        words->addWidget(makeLabel(shelf.error.isEmpty() ? about : QStringLiteral("%1. Not reached: %2").arg(about, shelf.error), 11, QFont::Normal, "3", true));
        h->addLayout(words, 1);
        h->addWidget(makeLabel(s.licence, 12, QFont::Normal, "2"));
        auto* open = new IconButton("arrow-up-right", QStringLiteral("Open its page"), 28, 14);
        QObject::connect(open, &QAbstractButton::clicked, this, [home = s.home] { QDesktopServices::openUrl(QUrl(home)); });
        h->addWidget(open);
    }
};
}

ScoreRow::ScoreRow(const ScoreListing& score, bool showComposer, bool made, QWidget* parent)
    : Interactive(parent), m_score(score), m_showComposer(showComposer), m_made(made) {
    setObjectName("scoreRow");
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(score.composer.isEmpty() ? score.title : QStringLiteral("%1 by %2").arg(score.title, score.composer));
    QStringList tip;
    if (!score.key.isEmpty()) tip << score.key;
    if (score.notes) tip << counted(score.notes, "note", "notes");
    if (!score.words.isEmpty()) tip << QStringLiteral("Words by %1").arg(score.words);
    const ScoreLists::Source& s = ScoreLists::sources()[score.source];
    tip << QStringLiteral("%1, %2").arg(s.name, s.licence);
    setToolTip(tip.join(QLatin1Char('\n')));
}

void ScoreRow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    if (m_hover > 0 || isDown()) p.fillRect(rect(), withAlpha(t.hover, isDown() ? 1.0 : m_hover * 0.8));
    if (y() > 0) p.fillRect(QRectF(0, 0, width(), 1), t.border);
    const bool wide = width() >= 600;
    const double left = 16, right = width() - 14, mid = 9;
    const double lit = std::max(m_hover, hasFocus() ? 1.0 : 0.0);
    const QString act = m_made ? QStringLiteral("Convert again") : QStringLiteral("Convert");
    p.setFont(uiFont(12, QFont::Medium));
    const double actWidth = p.fontMetrics().horizontalAdvance(QStringLiteral("Convert again")) + 20;
    const double end = right - actWidth;
    if (lit > 0.02) {
        p.setPen(withAlpha(t.text, lit));
        p.drawText(QRectF(end, 0, actWidth - 18, height()), Qt::AlignRight | Qt::AlignVCenter, act);
        Icons::draw(p, "chevron-right", withAlpha(t.text, lit), right - 14, height() / 2.0 - 7, 14, 1.8);
    }
    if (m_made && lit < 0.98) {
        p.setPen(withAlpha(t.text3, 1.0 - lit));
        p.setFont(uiFont(11));
        p.drawText(QRectF(end - 20, 0, actWidth + 20, height()), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("In your Sheets"));
    }
    double nameEnd = end - 12;
    if (wide) {
        const double forWidth = 104, whoWidth = m_showComposer ? std::clamp(width() * 0.24, 130.0, 220.0) : 0;
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        const double forX = end - forWidth;
        p.drawText(QRectF(forX, 0, forWidth, height()), Qt::AlignLeft | Qt::AlignVCenter, playersName(m_score.players));
        nameEnd = forX - 16;
        if (m_showComposer) {
            const double whoX = nameEnd - whoWidth;
            p.setPen(t.text2);
            p.drawText(QRectF(whoX, 0, whoWidth, height()), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(m_score.composer, Qt::ElideRight, int(whoWidth)));
            nameEnd = whoX - 16;
        }
    }
    QStringList under;
    if (!wide && m_showComposer && !m_score.composer.isEmpty()) under << m_score.composer;
    if (!m_score.work.isEmpty()) under << m_score.work;
    else if (!m_score.key.isEmpty() && !m_score.title.contains(QLatin1String(" in "))) under << m_score.key;
    const double room = nameEnd - left;
    p.setFont(uiFont(13, QFont::DemiBold));
    p.setPen(t.text);
    const double titleTop = under.isEmpty() ? (height() - 18) / 2.0 : mid;
    p.drawText(QRectF(left, titleTop, room, 18), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(m_score.title, Qt::ElideRight, int(room)));
    if (!under.isEmpty()) {
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(left, mid + 18, room, 17), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(under.join(QStringLiteral(" · ")), Qt::ElideRight, int(room)));
    }
    drawFocus(p, QRectF(rect()).adjusted(2, 2, -2, -2), Corner::Group);
}

ComposerRow::ComposerRow(const QString& name, int scores, bool current, QWidget* parent) : Interactive(parent), m_scores(scores) {
    setObjectName("composerRow");
    setText(name);
    setCheckable(true);
    setChecked(current);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAccessibleName(QStringLiteral("%1, %2").arg(name, counted(scores, "score", "scores")));
}

void ComposerRow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0, 1, 0, -1);
    if (isChecked()) roundRect(p, r, Corner::Row, t.raised, t.borderStrong);
    else if (m_hover > 0) roundRect(p, r, Corner::Row, withAlpha(t.hover, m_hover));
    const QString n = QLocale(QLocale::English, QLocale::UnitedStates).toString(m_scores);
    p.setFont(uiFont(11));
    const int tail = p.fontMetrics().horizontalAdvance(n);
    p.setPen(isChecked() ? t.text2 : t.text3);
    p.drawText(QRectF(width() - tail - 10, 0, tail + 2, height()), Qt::AlignRight | Qt::AlignVCenter, n);
    p.setFont(uiFont(12, isChecked() ? QFont::DemiBold : QFont::Normal));
    p.setPen(isChecked() ? t.text : mix(t.text2, t.text, m_hover));
    const int room = width() - tail - 30;
    p.drawText(QRectF(10, 0, room, height()), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(text(), Qt::ElideRight, room));
    drawFocus(p, r, Corner::Row);
}

ScoreSearch::ScoreSearch(QWidget* parent) : QWidget(parent) {
    openLink = [](const QString& address) { QDesktopServices::openUrl(QUrl(address)); };
    auto* whole = new QVBoxLayout(this);
    whole->setContentsMargins(0, 0, 0, 0);
    whole->setSpacing(0);

    m_browse = new QWidget;
    auto* v = new QVBoxLayout(m_browse);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);
    whole->addWidget(m_browse);

    m_search = new QLineEdit;
    m_search->setObjectName("scoreSearch");
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumHeight(44);
    m_search->setFont(uiFont(15));
    m_search->setAccessibleName(QStringLiteral("Search MuseScore scores"));
    m_search->addAction(Icons::icon("search", Theme::p().text3), QLineEdit::LeadingPosition);
    m_typing.setSingleShot(true);
    m_typing.setInterval(120);
    connect(&m_typing, &QTimer::timeout, this, &ScoreSearch::search);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_query.text = text.trimmed();
        m_typing.start();
    });
    connect(m_search, &QLineEdit::returnPressed, this, [this] {
        m_typing.stop();
        search();
        if (m_results.size() == 1) openScore(ScoreCatalog::instance().scores()[m_results.first()].id);
    });
    v->addWidget(m_search);

    auto* filterRow = new ResponsiveRow(560, 8);
    auto* filters = new ChipFlow;
    filters->setOneRowHint(true);
    filters->setSpacing(8, 8);
    m_players = new Dropdown({QStringLiteral("Any instruments"), QStringLiteral("Piano"), QStringLiteral("Voice and piano"), QStringLiteral("Ensemble")}, QStringLiteral("Any instruments"), "piano");
    m_players->setObjectName("scorePlayers");
    m_players->setAccessibleName(QStringLiteral("Written for"));
    connect(m_players, &Dropdown::changed, this, [this] { m_query.players = m_players->currentIndex() - 1; search(); });
    filters->add(m_players);
    QStringList names{QStringLiteral("Every collection")}, holds{QStringLiteral("All five, searched together")};
    for (const ScoreLists::Source& s : ScoreLists::sources()) {
        names << s.name;
        holds << QStringLiteral("%1. %2").arg(s.holds, s.licence);
    }
    m_source = new Dropdown(names, names.first(), "layers");
    m_source->setObjectName("scoreCollection");
    m_source->setAccessibleName(QStringLiteral("Collection"));
    m_source->setDescriptions(holds);
    connect(m_source, &Dropdown::changed, this, [this] { m_query.source = m_source->currentIndex() - 1; search(); });
    filters->add(m_source);
    m_sort = new Dropdown({QStringLiteral("Best match"), QStringLiteral("Title"), QStringLiteral("Composer")}, QStringLiteral("Best match"), "list");
    m_sort->setObjectName("scoreSort");
    m_sort->setAccessibleName(QStringLiteral("Sort by"));
    connect(m_sort, &Dropdown::changed, this, [this] { m_query.sort = ScoreCatalog::Sort(m_sort->currentIndex()); search(); });
    filters->add(m_sort);
    filterRow->box()->addWidget(filters, 1);
    m_count = makeLabel({}, 12, QFont::Medium, "3");
    m_count->setObjectName("scoreCount");
    filterRow->addSide(m_count);
    v->addWidget(filterRow);

    m_state = new Card(QMargins(0, 0, 0, 0), false, 8);
    m_state->setClear();
    m_state->setObjectName("scoreState");
    auto* stateRow = new QHBoxLayout;
    stateRow->setSpacing(12);
    auto* stateWords = new QVBoxLayout;
    stateWords->setSpacing(1);
    m_stateTitle = makeLabel({}, 13, QFont::DemiBold);
    m_stateText = makeLabel({}, 12, QFont::Normal, "2", true);
    m_stateText->setObjectName("scoreStateText");
    stateWords->addWidget(m_stateTitle);
    stateWords->addWidget(m_stateText);
    stateRow->addLayout(stateWords, 1);
    m_stateStop = new Button(QStringLiteral("Stop"), {}, Button::Link, true);
    connect(m_stateStop, &QAbstractButton::clicked, this, [] { ScoreCatalog::instance().cancel(); });
    m_stateRetry = new Button(QStringLiteral("Get the lists"), "download", Button::Primary, true);
    m_stateRetry->setObjectName("scoreGetLists");
    connect(m_stateRetry, &QAbstractButton::clicked, this, [] { ScoreCatalog::instance().refresh(); });
    stateRow->addWidget(m_stateStop);
    stateRow->addWidget(m_stateRetry);
    m_state->body()->addLayout(stateRow);
    m_stateBar = new TranscribeUi::ProgressLine;
    m_state->body()->addWidget(m_stateBar);
    v->addWidget(m_state);

    auto* shelf = new QHBoxLayout;
    shelf->setSpacing(20);
    m_side = new QWidget;
    m_side->setFixedWidth(204);
    auto* side = new QVBoxLayout(m_side);
    side->setContentsMargins(0, 0, 0, 0);
    side->setSpacing(0);
    auto* composers = makeLabel(QStringLiteral("Composers"), 13, QFont::DemiBold, "1");
    composers->setContentsMargins(10, 9, 0, 8);
    side->addWidget(composers);
    m_composers = new QVBoxLayout;
    m_composers->setSpacing(0);
    side->addLayout(m_composers);
    side->addStretch(1);
    shelf->addWidget(m_side);

    auto* main = new QVBoxLayout;
    main->setSpacing(14);
    m_listCard = new Card(QMargins(1, 1, 1, 1), false, 0);
    m_listCard->setObjectName("scoreList");
    m_list = new QVBoxLayout;
    m_list->setSpacing(0);
    m_listCard->body()->addLayout(m_list);
    main->addWidget(m_listCard);

    m_empty = new Card(QMargins(20, 18, 20, 18), false, 5);
    m_empty->setObjectName("scoreEmpty");
    m_emptyTitle = makeLabel({}, 15, QFont::DemiBold, "1", true);
    m_empty->body()->addWidget(m_emptyTitle);
    m_empty->body()->addWidget(makeLabel(QStringLiteral("These collections hold classical and traditional music that is free to use. For pop, film and game music, "
                                                        "look in the community sheets or on musescore.com."), 13, QFont::Normal, "2", true));
    auto* emptyRow = new QHBoxLayout;
    emptyRow->setContentsMargins(0, 6, 0, 0);
    emptyRow->setSpacing(8);
    m_emptyCommunity = new Button({}, "layers", Button::Secondary);
    m_emptyCommunity->setObjectName("scoreCommunity");
    connect(m_emptyCommunity, &QAbstractButton::clicked, this, [this] { emit communityWanted(m_query.text); });
    emptyRow->addWidget(m_emptyCommunity);
    auto* clear = new Button(QStringLiteral("Clear filters"), "x", Button::Ghost);
    clear->setObjectName("scoreClear");
    connect(clear, &QAbstractButton::clicked, this, [this] {
        m_query = {};
        m_players->setCurrent(m_players->options().first(), false);
        m_source->setCurrent(m_source->options().first(), false);
        m_sort->setCurrent(m_sort->options().first(), false);
        m_search->clear();
        m_typing.stop();
        search();
    });
    emptyRow->addWidget(clear);
    emptyRow->addStretch(1);
    m_empty->body()->addLayout(emptyRow);
    main->addWidget(m_empty);

    m_pager = new Pager(QStringLiteral("score/perPage"), false, nullptr, 10);
    m_pager->setObjectName("scorePager");
    connect(m_pager, &Pager::changed, this, [this] {
        rebuild();
        if (QScrollArea* page = areaAround(this)) page->ensureWidgetVisible(m_count, 0, 60);
    });
    main->addWidget(m_pager);
    main->addStretch(1);
    shelf->addLayout(main, 1);
    v->addLayout(shelf);

    m_web = new Card(QMargins(20, 14, 16, 14), false, 0);
    m_web->setObjectName("scoreWeb");
    auto* webRow = new ResponsiveRow(620, 14);
    auto* webWords = new QWidget;
    auto* w = new QVBoxLayout(webWords);
    w->setContentsMargins(0, 0, 0, 0);
    w->setSpacing(3);
    m_webTitle = makeLabel({}, 14, QFont::DemiBold, "1", true);
    m_webTitle->setObjectName("scoreWebTitle");
    m_webText = makeLabel({}, 12, QFont::Normal, "2", true);
    w->addWidget(m_webTitle);
    w->addWidget(m_webText);
    webRow->box()->addWidget(webWords, 1);
    auto* webButtons = new QWidget;
    auto* wb = new QHBoxLayout(webButtons);
    wb->setContentsMargins(0, 0, 0, 0);
    wb->setSpacing(8);
    m_webStop = new Button(QStringLiteral("Stop watching"), {}, Button::Ghost);
    m_webStop->setObjectName("scoreWebStop");
    connect(m_webStop, &QAbstractButton::clicked, this, [this] { m_watch.stop(); m_arrived.clear(); refreshWeb(); });
    m_webAsk = new Button(QStringLiteral("Search musescore.com"), "arrow-up-right", Button::Secondary);
    m_webAsk->setObjectName("scoreWebAsk");
    connect(m_webAsk, &QAbstractButton::clicked, this, &ScoreSearch::askWeb);
    m_webConvert = new Button(QStringLiteral("Convert it"), "clef", Button::Primary);
    m_webConvert->setObjectName("scoreWebConvert");
    connect(m_webConvert, &QAbstractButton::clicked, this, [this] {
        const QString path = m_arrived;
        m_arrived.clear();
        refreshWeb();
        if (Transcribe::isScoreFile(path)) openFile(path);
        else emit Bus::instance().importMidi(path);
    });
    wb->addWidget(m_webStop);
    wb->addWidget(m_webAsk);
    wb->addWidget(m_webConvert);
    webRow->addSide(webButtons, 0, Qt::AlignVCenter);
    m_web->body()->addWidget(webRow);
    v->addWidget(m_web);
    connect(&m_watch, &DownloadWatch::found, this, [this](const QString& path) {
        m_arrived = path;
        refreshWeb();
        if (!isVisible() || !window()->isActiveWindow()) toast(QStringLiteral("%1 has arrived. Convert it in the Library").arg(QFileInfo(path).fileName()), "clef");
    });
    connect(&m_watch, &DownloadWatch::ended, this, &ScoreSearch::refreshWeb);

    auto* from = new Card(QMargins(20, 2, 14, 6), false, 0);
    from->setObjectName("scoreSources");
    QHBoxLayout* fromExtras = from->addHead(QStringLiteral("Where the scores come from"));
    fromExtras->addStretch(1);
    m_checked = makeLabel({}, 11, QFont::Normal, "3");
    fromExtras->addWidget(m_checked);
    m_check = new Button(QStringLiteral("Check for new scores"), "refresh", Button::Ghost, true);
    m_check->setObjectName("scoreCheck");
    connect(m_check, &QAbstractButton::clicked, this, [] { ScoreCatalog::instance().refresh(); });
    fromExtras->addWidget(m_check);
    m_sources = new QVBoxLayout;
    m_sources->setSpacing(0);
    from->body()->addLayout(m_sources);
    auto* fine = makeLabel(QStringLiteral("shhh keeps the lists on this PC and downloads a score only when you open it. The licence and the source are saved with the sheet."),
                           11, QFont::Normal, "3", true);
    fine->setContentsMargins(0, 6, 0, 4);
    from->body()->addWidget(fine);
    v->addWidget(from);

    m_score = new QWidget;
    auto* s = new QVBoxLayout(m_score);
    s->setContentsMargins(0, 0, 0, 0);
    s->setSpacing(10);
    auto* back = new Button(QStringLiteral("Back to the results"), "chevron-left", Button::Ghost, true);
    back->setObjectName("scoreBack");
    connect(back, &QAbstractButton::clicked, this, &ScoreSearch::closeScore);
    s->addWidget(back, 0, Qt::AlignLeft);
    m_import = new ScoreImportView;
    m_import->setObjectName("libraryScoreView");
    connect(m_import, &ScoreImportView::closeRequested, this, &ScoreSearch::closeScore);
    connect(m_import, &ScoreImportView::saved, this, &ScoreSearch::saved);
    connect(m_import, &ScoreImportView::settled, this, [this](bool ok) { m_import->setCloseText(ok ? QStringLiteral("Close") : QStringLiteral("Back")); });
    s->addWidget(m_import);
    m_score->hide();
    whole->addWidget(m_score);

    m_later.setSingleShot(true);
    m_later.setInterval(60);
    connect(&m_later, &QTimer::timeout, this, [this] { search(); });
    auto& catalog = ScoreCatalog::instance();
    connect(&catalog, &ScoreCatalog::changed, this, [this] { m_later.start(); });
    connect(&catalog, &ScoreCatalog::progressChanged, this, &ScoreSearch::refreshState);
    connect(&catalog, &ScoreCatalog::finished, this, [this](bool ok) {
        refreshState();
        refreshSources();
        if (!ok && !ScoreCatalog::instance().scores().isEmpty()) notifyWarning(QStringLiteral("The score lists couldn't be reached: %1").arg(ScoreCatalog::instance().trouble()));
    });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { if (isVisible()) m_later.start(); });
    refreshState();
    refreshWeb();
}

ScoreSearch::~ScoreSearch() = default;

void ScoreSearch::activated() {
    ScoreCatalog::instance().open();
    search();
    refreshSources();
}

void ScoreSearch::setQuery(const QString& text) {
    m_search->setText(text);
    m_query.composer.clear();
    m_typing.stop();
    search();
}

void ScoreSearch::focusSearch() {
    if (showingScore()) return;
    m_search->setFocus(Qt::OtherFocusReason);
    m_search->selectAll();
}

void ScoreSearch::setComposer(const QString& name) {
    m_query.composer = m_query.composer == name ? QString() : name;
    search();
}

QStringList ScoreSearch::pageIds() const {
    QStringList out;
    for (int i = m_pager->first(); i < m_pager->end(); ++i) out << ScoreCatalog::instance().scores()[m_results[i]].id;
    return out;
}

void ScoreSearch::search() {
    m_later.stop();
    m_results = ScoreCatalog::instance().query(m_query);
    m_pager->setCount(int(m_results.size()));
    m_pager->reset();
    refreshComposers();
    refreshState();
    rebuild();
    if (!m_watch.active() && m_arrived.isEmpty()) refreshWeb();
}

void ScoreSearch::rebuild() {
    const auto& catalog = ScoreCatalog::instance();
    const int total = int(m_results.size());
    setUpdatesEnabled(false);
    Library::clearLayout(m_list);
    for (int i = m_pager->first(); i < m_pager->end(); ++i) {
        const ScoreListing& s = catalog.scores()[m_results[i]];
        auto* row = new ScoreRow(s, m_query.composer.isEmpty(), !catalog.sheetFor(s.id).isEmpty());
        connect(row, &QAbstractButton::clicked, this, [this, id = s.id] { openScore(id); });
        m_list->addWidget(row);
    }
    setUpdatesEnabled(true);
    m_listCard->setVisible(total > 0);
    m_pager->setVisible(total > m_pager->pageSize());
    const bool nothing = total == 0 && !catalog.scores().isEmpty();
    m_empty->setVisible(nothing);
    if (nothing) {
        m_emptyTitle->setText(m_query.text.isEmpty() ? QStringLiteral("No scores fit these filters") : QStringLiteral("No score matches “%1”").arg(m_query.text));
        const int others = communityMatches && !m_query.text.isEmpty() ? communityMatches(m_query.text) : 0;
        m_emptyCommunity->setVisible(others > 0);
        m_emptyCommunity->setText(QStringLiteral("See %1").arg(counted(others, "community sheet", "community sheets")));
    }
    m_count->setText(catalog.scores().isEmpty() ? QString() : counted(total, "score", "scores"));
}

void ScoreSearch::refreshComposers() {
    const auto all = ScoreCatalog::instance().composers(m_query);
    Library::clearLayout(m_composers);
    auto add = [this](const QString& name, int n, bool current, const QString& value) {
        auto* row = new ComposerRow(name, n, current);
        connect(row, &QAbstractButton::clicked, this, [this, value] {
            if (value.isEmpty()) m_query.composer.clear();
            else m_query.composer = m_query.composer == value ? QString() : value;
            search();
        });
        m_composers->addWidget(row);
    };
    int total = 0;
    for (const auto& c : all) total += c.second;
    add(QStringLiteral("Everyone"), total, m_query.composer.isEmpty(), {});
    QVector<QPair<QString, int>> shown = m_everyComposer ? all : all.mid(0, kComposers);
    if (m_everyComposer)
        std::sort(shown.begin(), shown.end(), [](const auto& a, const auto& b) {
            const int c = a.first.section(QLatin1Char(' '), -1).localeAwareCompare(b.first.section(QLatin1Char(' '), -1));
            return c ? c < 0 : a.first < b.first;
        });
    bool found = m_query.composer.isEmpty();
    for (const auto& c : std::as_const(shown)) {
        found |= c.first == m_query.composer;
        add(c.first, c.second, c.first == m_query.composer, c.first);
    }
    if (!found) {
        int n = 0;
        for (const auto& c : all) if (c.first == m_query.composer) n = c.second;
        add(m_query.composer, n, true, m_query.composer);
    }
    if (all.size() > kComposers) {
        auto* more = new Button(m_everyComposer ? QStringLiteral("Show fewer") : QStringLiteral("All %1 composers").arg(all.size()), {}, Button::Ghost, true);
        more->setObjectName("scoreAllComposers");
        connect(more, &QAbstractButton::clicked, this, [this] {
            m_everyComposer = !m_everyComposer;
            refreshComposers();
        });
        m_composers->addWidget(more, 0, Qt::AlignLeft);
    }
    showComposers();
}

void ScoreSearch::showComposers() {
    m_side->setVisible(m_wide && !ScoreCatalog::instance().scores().isEmpty() && (!m_results.isEmpty() || !m_query.composer.isEmpty()));
}

void ScoreSearch::refreshState() {
    const auto& catalog = ScoreCatalog::instance();
    const int have = int(catalog.scores().size()), lists = int(ScoreLists::sources().size());
    const bool busy = catalog.busy(), first = have == 0;
    m_search->setPlaceholderText(have ? QStringLiteral("Search %1 by title, composer or work").arg(counted(have, "score", "scores")) : QStringLiteral("Search by title, composer or work"));
    m_state->setVisible((busy && catalog.fetching()) || (first && catalog.loaded()));
    m_stateBar->setVisible(busy);
    m_stateStop->setVisible(busy);
    m_stateRetry->setVisible(!busy);
    m_check->setEnabled(!busy);
    if (busy) {
        m_stateTitle->setText(first ? QStringLiteral("Getting the score lists") : QStringLiteral("Looking for new scores"));
        m_stateText->setText(QStringLiteral("%1 of %2 collections read. About 2 MB in all, once a week.").arg(catalog.listsRead()).arg(lists));
        static_cast<TranscribeUi::ProgressLine*>(m_stateBar)->setValue(double(catalog.listsRead()) / lists);
    } else if (first) {
        const QString why = catalog.trouble();
        m_stateTitle->setText(why.isEmpty() ? QStringLiteral("Get the score lists") : QStringLiteral("The score lists couldn't be reached"));
        m_stateText->setText(why.isEmpty() ? QStringLiteral("shhh searches the lists of five open collections of MuseScore scores. They are about 2 MB and stay on this PC.")
                                           : QStringLiteral("%1. Check the internet connection and try again.").arg(why));
        m_stateRetry->setText(why.isEmpty() ? QStringLiteral("Get the lists") : QStringLiteral("Try again"));
    }
    const QDateTime at = catalog.checked();
    m_checked->setText(at.isValid() ? QStringLiteral("Checked %1").arg(Library::relativeTime(at).toLower()) : QString());
}

void ScoreSearch::refreshSources() {
    Library::clearLayout(m_sources);
    for (int i = 0; i < ScoreLists::sources().size(); ++i) {
        if (i) m_sources->addWidget(new Divider);
        m_sources->addWidget(new SourceLine(i, ScoreCatalog::instance().shelf(i)));
    }
}

void ScoreSearch::refreshWeb() {
    const bool here = !m_arrived.isEmpty(), waiting = m_watch.active();
    m_webConvert->setVisible(here);
    m_webStop->setVisible(waiting || here);
    m_webStop->setText(here ? QStringLiteral("Dismiss") : QStringLiteral("Stop watching"));
    m_webAsk->setVisible(!here);
    if (here) {
        m_webTitle->setText(QStringLiteral("%1 is in your Downloads").arg(QFileInfo(m_arrived).fileName()));
        m_webText->setText(QStringLiteral("shhh can turn it into a sheet now."));
    } else if (waiting) {
        m_webTitle->setText(QStringLiteral("Waiting for a score in your Downloads"));
        m_webText->setText(QStringLiteral("Download it from musescore.com as MuseScore, MusicXML or MIDI, and it shows up here. shhh looks at new files of these kinds only, for half an hour."));
    } else {
        m_webTitle->setText(m_query.text.isEmpty() ? QStringLiteral("More on musescore.com") : QStringLiteral("Look for “%1” on musescore.com").arg(m_query.text));
        m_webText->setText(QStringLiteral("musescore.com doesn't let other programs search it or download from it, so this opens in your browser, with your own account. "
                                          "Download a score there and shhh offers to convert it."));
    }
}

void ScoreSearch::askWeb() {
    openLink(webAddress(m_query.text));
    if (!m_watch.active() && !m_watch.start()) notifyWarning(QStringLiteral("Your Downloads folder couldn't be watched. Open the file in LibreScore when it's there"));
    refreshWeb();
}

bool ScoreSearch::showingScore() const { return !m_score->isHidden(); }

void ScoreSearch::showScore() {
    QScrollArea* page = areaAround(this);
    if (page && !showingScore()) m_listAt = page->verticalScrollBar()->value();
    m_import->setCloseText(QStringLiteral("Cancel"));
    m_browse->hide();
    m_score->show();
    if (page) page->verticalScrollBar()->setValue(0);
}

void ScoreSearch::openScore(const QString& id) {
    const ScoreListing* s = ScoreCatalog::instance().find(id);
    if (!s) return;
    const ScoreLists::Source& from = ScoreLists::sources()[s->source];
    m_open = id;
    m_openName = from.name;
    showScore();
    const bool movement = !s->work.isEmpty() && (s->work[0].isDigit() || s->work.startsWith(QLatin1String("no. ")));
    m_import->open({{}, s->url, movement ? QStringLiteral("%1, %2").arg(s->title, s->work) : s->title, s->composer, QStringLiteral("%1, %2").arg(from.name, from.licence), s->page});
}

void ScoreSearch::openFile(const QString& path) {
    m_open.clear();
    m_openName = QFileInfo(path).fileName();
    showScore();
    m_import->open({path, {}, {}, {}, {}, {}});
}

void ScoreSearch::closeScore() {
    m_import->clear();
    m_score->hide();
    m_browse->show();
    QTimer::singleShot(0, this, [this] {
        if (QScrollArea* page = areaAround(this); page && !showingScore()) page->verticalScrollBar()->setValue(m_listAt);
    });
}

void ScoreSearch::saved(const QString& sheet, bool play) {
    if (!m_open.isEmpty()) ScoreCatalog::instance().noteSheet(m_open, sheet);
    ImportHistory::note(QStringLiteral("score/history"), sheet, m_openName);
    closeScore();
    if (!play) return;
    Autoplayer::instance().setMode(Autoplayer::Mode::Automatic);
    Library::loadIntoAutoplayer(sheet, this);
}

void ScoreSearch::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    const bool wide = width() >= 780;
    if (wide == m_wide) return;
    m_wide = wide;
    showComposers();
}
