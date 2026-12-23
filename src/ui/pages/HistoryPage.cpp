#include "Pages.h"
#include "core/Bus.h"
#include "core/PlaybackHistory.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>

namespace {
QString sheetKey(const PlaybackSession& s) { return s.sheetId.isEmpty() ? QStringLiteral("name:") + s.sheetName : s.sheetId; }

QString describe(const PlaybackSession& s) {
    QStringList parts;
    parts << s.started.toString("HH:mm");
    parts << QStringLiteral("%1 listening").arg(PlaybackHistory::formatDuration(s.activeMs));
    parts << (s.completed ? QStringLiteral("played to the end (%1 notes)").arg(s.total)
                          : QStringLiteral("%1 of %2 notes").arg(std::min(s.furthest, s.total)).arg(s.total));
    return parts.join(QStringLiteral(" · "));
}

QString configuration(const PlaybackSession& s) {
    QStringList parts;
    if (!s.mode.isEmpty()) parts << (s.humanizer.isEmpty() ? s.mode : QStringLiteral("%1 · %2").arg(s.mode, s.humanizer));
    parts << QStringLiteral("%1 profile").arg(s.profileName.isEmpty() ? QStringLiteral("Normal") : s.profileName);
    if (s.transpose) parts << QStringLiteral("transpose %1%2").arg(s.transpose > 0 ? "+" : "").arg(s.transpose);
    if (s.octave) parts << QStringLiteral("octave %1%2").arg(s.octave > 0 ? "+" : "").arg(s.octave);
    parts << s.target;
    if (s.loops) parts << (s.sectionLoop ? QStringLiteral("section looped %1×") : QStringLiteral("looped %1×")).arg(s.loops);
    if (s.draft) parts << QStringLiteral("unsaved edits");
    return parts.join(QStringLiteral(" · "));
}

class SessionRow : public QWidget {
public:
    SessionRow(const PlaybackSession& s, QWidget* page) {
        setObjectName("session-" + s.id);
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(12, 10, 8, 10);
        h->setSpacing(12);
        h->addWidget(new IconView(s.completed ? "check-circle" : "clock", 16, s.completed ? "2" : "3"), 0, Qt::AlignTop);
        auto* text = new QVBoxLayout;
        text->setSpacing(2);
        const SheetEntry* e = SheetStore::instance().find(s.sheetId);
        auto* title = makeLabel(e ? e->name : s.sheetName, 13, QFont::Medium);
        if (e && e->name != s.sheetName) title->setToolTip(QStringLiteral("Played as “%1”").arg(s.sheetName));
        text->addWidget(title);
        text->addWidget(makeLabel(describe(s), 12, QFont::Normal, "2", true));
        text->addWidget(makeLabel(configuration(s), 12, QFont::Normal, "3", true));
        h->addLayout(text, 1);
        if (e) {
            auto* open = new Button("Load", "play", Button::Ghost, true);
            open->setToolTip(QStringLiteral("Load “%1” into the Autoplayer").arg(e->name));
            const QString id = e->id;
            QObject::connect(open, &QAbstractButton::clicked, page, [id, page] { Library::loadIntoAutoplayer(id, page); });
            h->addWidget(open, 0, Qt::AlignTop);
        } else {
            auto* gone = makeLabel("Sheet deleted", 12, QFont::Normal, "3");
            h->addWidget(gone, 0, Qt::AlignTop);
        }
        auto* more = new IconButton("more", "More", 30, 16);
        const QString sid = s.id, sheetId = e ? e->id : QString();
        QObject::connect(more, &QAbstractButton::clicked, page, [more, sid, sheetId, page] {
            Menu m(page);
            if (!sheetId.isEmpty())
                m.add("Open in Sheets", "sheets", {}, [sheetId] { navigateTo("sheets"); emit Bus::instance().openSheet(sheetId); });
            m.add("Remove from history", "trash", {}, [sid] {
                if (PlaybackHistory::instance().remove(sid)) toast("Removed from history", "trash");
            }, true);
            m.popupBelow(more, true);
        });
        h->addWidget(more, 0, Qt::AlignTop);
    }
};

QString dayHeading(const QDate& d) {
    const QDate today = QDate::currentDate();
    if (d == today) return QStringLiteral("Today");
    if (d == today.addDays(-1)) return QStringLiteral("Yesterday");
    return d.year() == today.year() ? d.toString("dddd d MMMM") : d.toString("d MMMM yyyy");
}
}

HistoryPage::HistoryPage()
    : Page("history", "Playback History", "Every session in which you played at least one note, with the settings it used.") {
    m_clear = new Button("Clear history", "trash", Button::Danger);
    connect(m_clear, &QAbstractButton::clicked, this, [this] {
        const int n = int(PlaybackHistory::instance().all().size());
        if (!Library::confirm(this, "Clear history", QStringLiteral("Remove all %1 sessions from your history?").arg(n),
                              "Statistics are calculated from this history, so they reset too. Your sheets aren't affected. "
                              "This can't be undone.", "Clear history"))
            return;
        PlaybackHistory::instance().clear();
        toast("History cleared", "trash");
    });
    header()->add(m_clear);

    auto* tools = new ResponsiveRow(470, 8);
    m_search = new QLineEdit;
    m_search->setPlaceholderText("Search sheets, profiles or targets");
    m_search->setAccessibleName("Search the history");
    m_search->setClearButtonEnabled(true);
    m_search->addAction(Icons::icon("search", Theme::p().text3), QLineEdit::LeadingPosition);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& q) { m_query = q.trimmed(); m_limit = 100; m_rebuild.start(); });
    tools->box()->addWidget(m_search, 1);
    auto* filters = new QWidget;
    auto* fh = new QHBoxLayout(filters);
    fh->setContentsMargins(0, 0, 0, 0);
    fh->setSpacing(8);
    m_sheet = new Dropdown({"All sheets"}, "All sheets", "sheets");
    m_sheet->setToolTip("Only sessions of one sheet");
    m_sheet->setAccessibleName("Sheet");
    connect(m_sheet, &Dropdown::changed, this, [this] {
        const int i = m_sheet->currentIndex();
        m_sheetFilter = i <= 0 ? QString() : m_sheetKeys.value(i - 1);
        m_limit = 100;
        rebuild();
    });
    fh->addWidget(m_sheet);
    m_sort = new Dropdown({"Newest first", "Oldest first", "Longest first"}, "Newest first", "arrow-down");
    m_sort->setAccessibleName("Sort by");
    connect(m_sort, &Dropdown::changed, this, [this] { m_limit = 100; rebuild(); });
    fh->addWidget(m_sort);
    tools->addSide(filters);
    body()->addWidget(tools);

    auto* listHead = new QHBoxLayout;
    listHead->addWidget(new SectionLabel("Sessions"));
    listHead->addStretch();
    m_count = makeLabel("", 12, QFont::Medium, "3");
    listHead->addWidget(m_count);
    auto* wrap = new QWidget;
    auto* wv = new QVBoxLayout(wrap);
    wv->setContentsMargins(0, 0, 0, 0);
    wv->setSpacing(12);
    wv->addLayout(listHead);
    auto* host = new QWidget;
    m_list = new QVBoxLayout(host);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(18);
    wv->addWidget(host);
    body()->addWidget(wrap);
    finish();

    m_rebuild.setSingleShot(true);
    m_rebuild.setInterval(0);
    connect(&m_rebuild, &QTimer::timeout, this, [this] { if (isVisible()) rebuild(); });
    connect(&PlaybackHistory::instance(), &PlaybackHistory::changed, this, [this] { m_rebuild.start(); });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { m_rebuild.start(); });
    rebuild();
}

void HistoryPage::setQuery(const QString& q) {
    m_search->setText(q);
    m_query = q.trimmed();
    rebuild();
}

void HistoryPage::setSheetFilter(const QString& key) {
    m_sheetFilter = key;
    rebuild();
}

void HistoryPage::rebuild() {
    Library::clearLayout(m_list);
    const auto& all = PlaybackHistory::instance().all();
    m_clear->setEnabled(!all.isEmpty());

    QStringList labels = {"All sheets"};
    m_sheetKeys.clear();
    for (const auto& s : all) {
        const QString key = sheetKey(s);
        if (m_sheetKeys.contains(key)) continue;
        m_sheetKeys << key;
        const SheetEntry* e = SheetStore::instance().find(s.sheetId);
        labels << (e ? e->name : s.sheetName);
    }
    const int fi = int(m_sheetKeys.indexOf(m_sheetFilter));
    if (fi < 0) m_sheetFilter.clear();
    m_sheet->setOptions(labels, labels[fi < 0 ? 0 : fi + 1]);

    if (all.isEmpty()) {
        auto* go = new Button("Open Autoplayer", "play", Button::Primary);
        connect(go, &QAbstractButton::clicked, [] { navigateTo("autoplayer"); });
        m_list->addWidget(new EmptyState("history", "No playback yet",
                                         "Each time you play a sheet with the Autoplayer, the session appears here: what you "
                                         "played, for how long and with which settings.", {go}));
        m_count->clear();
        m_shown = 0;
        return;
    }

    QVector<PlaybackSession> items;
    for (const auto& s : all) {
        if (!m_sheetFilter.isEmpty() && sheetKey(s) != m_sheetFilter) continue;
        if (!m_query.isEmpty()) {
            const SheetEntry* e = SheetStore::instance().find(s.sheetId);
            const QString hay = QStringList{s.sheetName, e ? e->name : QString(), s.profileName, s.target}.join(' ');
            if (!hay.contains(m_query, Qt::CaseInsensitive)) continue;
        }
        items << s;
    }
    const int sort = m_sort->currentIndex();
    if (sort == 1) std::reverse(items.begin(), items.end());
    else if (sort == 2) std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.activeMs > b.activeMs; });

    m_count->setText(items.size() == all.size() ? QStringLiteral("%1 session%2").arg(all.size()).arg(all.size() == 1 ? "" : "s")
                                                : QStringLiteral("%1 of %2 sessions").arg(items.size()).arg(all.size()));
    if (items.isEmpty()) {
        m_list->addWidget(makeLabel("No sessions match.", 13, QFont::Normal, "3"));
        m_shown = 0;
        return;
    }
    m_shown = int(std::min<qsizetype>(items.size(), m_limit));
    Card* card = nullptr;
    QDate day;
    int inCard = 0;
    for (int i = 0; i < m_shown; ++i) {
        const PlaybackSession& s = items[i];
        if (!card || (sort != 2 && s.started.date() != day)) {
            day = s.started.date();
            auto* group = new QWidget;
            auto* gv = new QVBoxLayout(group);
            gv->setContentsMargins(0, 0, 0, 0);
            gv->setSpacing(8);
            if (sort != 2) gv->addWidget(makeLabel(dayHeading(day), 12, QFont::DemiBold, "2"));
            card = new Card(QMargins(6, 4, 6, 4), false, 0);
            gv->addWidget(card);
            m_list->addWidget(group);
            inCard = 0;
        }
        if (inCard++) card->body()->addWidget(new Divider(false, 12));
        card->body()->addWidget(new SessionRow(s, this));
    }
    if (m_shown < items.size()) {
        auto* more = new Button(QStringLiteral("Show more (%1 left)").arg(items.size() - m_shown), "chevron-down", Button::Secondary);
        connect(more, &QAbstractButton::clicked, this, [this] { m_limit += 200; rebuild(); });
        m_list->addWidget(more, 0, Qt::AlignHCenter);
    }
}
