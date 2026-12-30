#include "Pages.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/SheetCatalog.h"
#include "core/SheetStore.h"
#include "core/library/LibrarySources.h"
#include "core/library/ScoreCatalog.h"
#include "core/library/SheetLibrary.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/Pager.h"
#include "ui/library/CategoryTabs.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/library/MidiImportDialog.h"
#include "ui/library/PreviewChoice.h"
#include "ui/library/ScoreSearch.h"
#include "ui/transcribe/TranscribeWidgets.h"
#include "ui/viewer/RollView.h"
#include "core/Midi.h"
#include "core/SheetDocument.h"

#include <QDesktopServices>
#include <QAbstractTextDocumentLayout>
#include <QDialog>
#include <QGuiApplication>
#include <QScreen>
#include <QScrollArea>
#include <QTimer>
#include <QFontMetrics>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPointer>
#include <QStandardPaths>
#include <QUrl>
#include <algorithm>

using SheetExtract::Format;

namespace {
constexpr const char* kPageSizeKey = "library/sheetsPerPage";

QString num(qint64 n) { return QLocale(QLocale::English, QLocale::UnitedStates).toString(n); }

QString plural(qint64 n, const QString& one, const QString& many) { return QStringLiteral("%1 %2").arg(num(n), n == 1 ? one : many); }

Tag::Tone toneFor(int category) {
    switch (category) {
    case 0: return Tag::Info;
    case 1: return Tag::Danger;
    case 2: return Tag::Success;
    case 3: return Tag::Accent;
    case 4: return Tag::Warning;
    default: return Tag::Neutral;
    }
}

QString formatLabel(Format f) {
    switch (f) {
    case Format::Text:
    case Format::Problem: return QStringLiteral("QWERTY");
    case Format::Image: return QStringLiteral("Picture of a sheet");
    case Format::Info: return QStringLiteral("Notes and links");
    case Format::Empty: return QStringLiteral("Empty card");
    }
    return {};
}

Tag::Tone formatTone(Format f) {
    switch (f) {
    case Format::Text:
    case Format::Problem: return Tag::Success;
    case Format::Image: return Tag::Info;
    default: return Tag::Neutral;
    }
}

QString statusName(const LibrarySource& s) {
    if (s.kind == LibrarySource::Kind::BuiltIn) return QStringLiteral("Built in");
    if (s.kind == LibrarySource::Kind::Pack) return QStringLiteral("Your pack");
    switch (s.status) {
    case LibrarySource::Status::Available: return s.error.isEmpty() ? QStringLiteral("Available") : QStringLiteral("Saved copy");
    case LibrarySource::Status::Private: return QStringLiteral("Private");
    case LibrarySource::Status::Missing: return QStringLiteral("Deleted");
    case LibrarySource::Status::Failed: return QStringLiteral("Couldn't be read");
    case LibrarySource::Status::NotChecked: return QStringLiteral("Not read yet");
    }
    return {};
}

Tag::Tone statusTone(const LibrarySource& s) {
    if (s.kind != LibrarySource::Kind::Trello) return Tag::Accent;
    switch (s.status) {
    case LibrarySource::Status::Available: return s.error.isEmpty() ? Tag::Success : Tag::Warning;
    case LibrarySource::Status::Private:
    case LibrarySource::Status::Missing: return Tag::Neutral;
    case LibrarySource::Status::Failed: return Tag::Danger;
    case LibrarySource::Status::NotChecked: return Tag::Neutral;
    }
    return Tag::Neutral;
}

QLabel* elided(const QString& text, int px, QFont::Weight w, const char* tone) {
    auto* l = new ElidedLabel;
    l->setElideMode(Qt::ElideRight);
    l->setFont(uiFont(px, w));
    l->setProperty("tone", QString::fromLatin1(tone));
    l->setFullText(text);
    l->setMinimumWidth(40);
    l->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    return l;
}

QString metaLine(const LibraryEntry& e) {
    QStringList parts;
    if (e.notes > 0 && (e.format == Format::Text || e.format == Format::Problem)) parts << plural(e.notes, QStringLiteral("note"), QStringLiteral("notes"));
    if (const QString t = SheetExtract::transposeText(e.transpose); !t.isEmpty()) parts << t;
    if (e.copies > 0) parts << QStringLiteral("also on %1").arg(plural(e.copies, QStringLiteral("other board"), QStringLiteral("other boards")));
    if (e.image && e.format != Format::Image) parts << QStringLiteral("has a picture");
    return parts.join(QStringLiteral(" · "));
}

QString ago(const QDateTime& when) {
    const QString r = Library::relativeTime(when);
    if (r == QLatin1String("Yesterday")) return QStringLiteral("yesterday");
    if (r.endsWith(QLatin1String("day")) && !r.contains(QLatin1Char(' '))) return QStringLiteral("on ") + r;
    return r;
}

void openUrl(const QString& url) {
    if (!url.startsWith(QLatin1String("https://")) && !url.startsWith(QLatin1String("http://"))) return;
    QDesktopServices::openUrl(QUrl(url));
}

class ImageView : public QLabel {
public:
    ImageView() {
        setAlignment(Qt::AlignCenter);
        setMinimumHeight(200);
        setProperty("tone", QStringLiteral("3"));
        setFont(uiFont(12));
        setWordWrap(true);
    }
    void setImage(const QString& path) {
        m_image = QPixmap(path);
        if (m_image.isNull()) {
            setText(QStringLiteral("The picture couldn't be shown"));
            return;
        }
        place();
    }
protected:
    void resizeEvent(QResizeEvent* e) override {
        QLabel::resizeEvent(e);
        if (!m_image.isNull()) place();
    }
private:
    void place() {
        const qreal dpr = devicePixelRatioF();
        const QSize room = QSize(std::max(40, width()), std::max(40, std::min(height(), 520))) * dpr;
        QPixmap scaled = m_image.size().width() > room.width() || m_image.size().height() > room.height()
                             ? m_image.scaled(room, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                             : m_image;
        scaled.setDevicePixelRatio(dpr);
        setPixmap(scaled);
    }
    QPixmap m_image;
};

class MidiCardView : public QWidget {
public:
    explicit MidiCardView(const LibraryContent& c) : m_title(c.title) {
        if (!c.images.isEmpty()) m_picture = c.images.first().preview.isEmpty() ? c.images.first().url : c.images.first().preview;
        setObjectName("previewMidi");
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        v->setSpacing(8);
        m_info = makeLabel("Getting the MIDI file…", 12, QFont::Normal, "2", true);
        m_info->setObjectName("previewMidiInfo");
        v->addWidget(m_info);
        m_roll = new RollView(false);
        m_roll->setObjectName("previewRoll");
        m_roll->setDocument(&m_doc);
        m_roll->setShowDelays(false);
        m_roll->setKeyboard(true);
        m_roll->setFixedHeight(300);
        m_roll->setToolTip("The sheet's notes over time. Scroll to move along it, Ctrl+scroll to zoom");
        m_roll->hide();
        v->addWidget(m_roll);
        const QString url = c.midi.first();
        if (c.midi.size() > 1) m_file = QStringLiteral("%1 (1 of %2 files) · ").arg(QUrl::fromPercentEncoding(QUrl(url).fileName().toUtf8())).arg(c.midi.size());
        SheetLibrary::instance().fetchMidi(url, this, [this](const QString& path, const QString& error) {
            if (path.isEmpty()) fail(error);
            else showFile(path);
        });
    }
    ~MidiCardView() override { delete m_roll; }
private:
    void fail(const QString& why) {
        m_info->setText(why);
        if (m_picture.isEmpty()) return;
        auto* view = new ImageView;
        view->setObjectName("previewImage");
        view->setText("Getting the picture…");
        layout()->addWidget(view);
        SheetLibrary::instance().fetchImage(m_picture, view, [view](const QString& path, const QString& error) {
            if (path.isEmpty()) view->setText(error);
            else view->setImage(path);
        });
    }
    void showFile(const QString& path) {
        Midi::File file;
        QString why;
        if (!Midi::parseFile(path, &file, &why)) { fail(why); return; }
        const Midi::Conversion made = Midi::convert(file, MidiImport::savedOptions(file), QFileInfo(path).fileName());
        if (!made.events) { fail(QStringLiteral("This MIDI file has no notes to play")); return; }
        m_doc.show(m_title, made.text, made.timing);
        const int s = int(made.seconds + 0.5);
        m_info->setText(QStringLiteral("%1%2 · %3:%4").arg(m_file, plural(made.notes, "note", "notes")).arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0')));
        m_roll->show();
        m_roll->showTime(0);
    }
    QString m_title, m_file, m_picture;
    SheetDocument m_doc;
    QLabel* m_info;
    RollView* m_roll;
};
}

LibraryPage::LibraryPage()
    : Page("library", "Sheet Library", "Sheets from the virtual piano community, and MuseScore scores to turn into sheets.", 1240) {
    m_refresh = new Button("Refresh", "refresh", Button::Secondary);
    m_refresh->setObjectName("libraryRefresh");
    m_refresh->setToolTip("Check the Trello boards for new and changed sheets");
    connect(m_refresh, &QAbstractButton::clicked, this, [this] { refreshNow(); });
    header()->add(m_refresh);
    m_addSource = new Button("Add source…", "plus", Button::Ghost);
    m_addSource->setObjectName("addSource");
    m_addSource->setToolTip("Add a public Trello board of virtual piano sheets to the library");
    connect(m_addSource, &QAbstractButton::clicked, this, [this] {
        const auto link = Library::askText(this, "Add a source", "The link of a public Trello board", {}, "Add");
        if (link) addSource(*link);
    });
    header()->add(m_addSource);
    m_packsButton = new Button("Packs", "layers", Button::Ghost);
    m_packsButton->setObjectName("packs");
    m_packsButton->setToolTip("Library packs you added before Add source replaced them");
    connect(m_packsButton, &QAbstractButton::clicked, this, &LibraryPage::packsMenu);
    header()->add(m_packsButton);
    auto* folder = new IconButton("folder", "Open your sheets folder in File Explorer (change it in Settings › Application)");
    folder->setObjectName("openSheetsFolder");
    connect(folder, &QAbstractButton::clicked, this, [] { Library::openSheetsFolder(); });
    header()->add(folder);
    buildParts();
    auto* page = static_cast<QVBoxLayout*>(m_community->layout());

    m_status = new Card(QMargins(0, 0, 0, 0), false, 8);
    m_status->setClear();
    m_status->setObjectName("libraryStatus");
    auto* statusLine = new ResponsiveRow(460, 14);
    auto* statusLead = new QWidget;
    auto* statusRow = new QHBoxLayout(statusLead);
    statusRow->setContentsMargins(0, 0, 0, 0);
    statusRow->setSpacing(14);
    statusRow->addWidget(new IconTile("layers", 36, 17), 0, Qt::AlignTop);
    auto* statusText = new QVBoxLayout;
    statusText->setSpacing(2);
    m_statusTitle = makeLabel("", 14, QFont::DemiBold);
    m_statusTitle->setObjectName("libraryStatusTitle");
    m_statusText = makeLabel("", 12, QFont::Normal, "2", true);
    m_statusText->setObjectName("libraryStatusText");
    statusText->addWidget(m_statusTitle);
    statusText->addWidget(m_statusText);
    statusRow->addLayout(statusText, 1);
    statusLine->box()->addWidget(statusLead, 1);
    auto* statusButtons = new QWidget;
    auto* sb = new QHBoxLayout(statusButtons);
    sb->setContentsMargins(0, 0, 0, 0);
    sb->setSpacing(14);
    m_statusGet = new Button("Get sheets", "download", Button::Primary);
    m_statusGet->setObjectName("libraryGet");
    connect(m_statusGet, &QAbstractButton::clicked, this, [this] { refreshNow(); });
    sb->addWidget(m_statusGet, 0, Qt::AlignVCenter);
    m_statusCancel = new Button("Cancel", "x", Button::Link, true);
    m_statusCancel->setObjectName("libraryCancel");
    m_statusCancel->setToolTip("Stop reading the boards. What's read so far is kept");
    connect(m_statusCancel, &QAbstractButton::clicked, this, [] { SheetLibrary::instance().cancel(); });
    sb->addWidget(m_statusCancel, 0, Qt::AlignVCenter);
    statusLine->addSide(statusButtons, 0, Qt::AlignVCenter, 50);
    m_status->body()->addWidget(statusLine);
    auto* bar = new TranscribeUi::ProgressLine;
    bar->setObjectName("libraryProgress");
    m_statusBar = bar;
    m_status->body()->addWidget(bar);
    page->addWidget(m_status);

    m_search = new QLineEdit;
    m_search->setObjectName("librarySearch");
    m_search->setClearButtonEnabled(true);
    m_search->setMinimumHeight(44);
    m_search->setAccessibleName("Search the Sheet Library");
    m_search->setFont(uiFont(15));
    m_search->addAction(Icons::icon("search", Theme::p().text3), QLineEdit::LeadingPosition);
    m_typing.setSingleShot(true);
    m_typing.setInterval(140);
    connect(&m_typing, &QTimer::timeout, this, [this] { filtersChanged(); });
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& q) {
        m_query = q.trimmed();
        m_typing.start();
    });
    connect(m_search, &QLineEdit::returnPressed, this, [this] {
        m_typing.stop();
        filtersChanged();
    });
    page->addWidget(m_search);

    m_tabs = new SegmentedControl({"All sheets", "Favorites", "Recently loaded", "In my Sheets", "Sources"}, AllTab);
    m_tabs->setObjectName("libraryTabs");
    m_tabs->setAccessibleName("Part of the library");
    m_tabs->setIcons({"grid", "star", "clock", "sheets", "layers"}, false);
    m_wideTabsWidth = m_tabs->besideWidth();
    m_tabs->setOptionTips({"Every sheet in the library", "Sheets you starred", "Sheets you loaded from the library",
                           "Library sheets you've added to your Sheets", "The Trello boards and packs the library reads"});
    connect(m_tabs, &SegmentedControl::changed, this, [this](int) { filtersChanged(); });
    m_tabs->setStretch(true);
    page->addWidget(m_tabs);

    auto* chips = new CategoryTabs;
    m_chips = chips;
    m_chips->setObjectName("libraryCategories");
    const QStringList icons = {"sound", "eye", "sparkle", "film", "activity", "flag", "layers", "help"};
    for (int i = -1; i < int(SheetExtract::categories().size()); ++i) {
        auto* chip = new CategoryTab(i < 0 ? QStringLiteral("All") : SheetExtract::categories()[i], i < 0 ? QStringLiteral("grid") : icons.value(i));
        chip->setObjectName(i < 0 ? QStringLiteral("category-all") : QStringLiteral("category-%1").arg(i));
        chip->setChecked(i == m_category);
        connect(chip, &QAbstractButton::clicked, this, [this, i] { setCategory(i); });
        m_chipButtons << chip;
        chips->add(chip);
    }
    page->addWidget(m_chips);

    auto* filterRow = new ResponsiveRow(500, 8);
    m_filterRow = filterRow;
    auto* filters = new ChipFlow;
    filters->setOneRowHint(true);
    filters->setSpacing(8, 8);
    m_format = new Dropdown({"Any format", "QWERTY", "MIDI"}, "Any format", "sheets");
    m_format->setObjectName("libraryFormat");
    m_format->setAccessibleName("Format");
    m_format->setDescriptions({"Every card", "Sheets written in keys, played as they are", "Cards with a MIDI file to import"});
    connect(m_format, &Dropdown::changed, this, [this] { filtersChanged(); });
    filters->add(m_format);
    m_sort = new Dropdown({"Best match", "Title", "Newest", "Board", "Most notes"}, "Best match", "list");
    m_sort->setObjectName("librarySort");
    m_sort->setAccessibleName("Sort by");
    connect(m_sort, &Dropdown::changed, this, [this] { filtersChanged(); });
    filters->add(m_sort);
    m_sourceChip = new Button("", "x", Button::Secondary, true);
    m_sourceChip->setObjectName("librarySourceFilter");
    m_sourceChip->setToolTip("Show sheets from every board again");
    connect(m_sourceChip, &QAbstractButton::clicked, this, [this] { setSourceFilter(-1); });
    filters->add(m_sourceChip);
    m_clearRecent = new Button("Clear list", "trash", Button::Ghost, true);
    m_clearRecent->setObjectName("libraryClearRecent");
    m_clearRecent->setToolTip("Empty Recently loaded. The sheets stay in the library and in your Sheets");
    m_clearRecent->hide();
    connect(m_clearRecent, &QAbstractButton::clicked, this, [] {
        SheetLibrary::instance().clearRecent();
        toast("Recently loaded is empty. No sheet was deleted", "trash");
    });
    filters->add(m_clearRecent);
    filterRow->box()->addWidget(filters, 1);
    auto* filterEnd = new QWidget;
    auto* fe = new QHBoxLayout(filterEnd);
    fe->setContentsMargins(0, 0, 0, 0);
    fe->setSpacing(8);
    m_count = makeLabel("", 12, QFont::Medium, "3");
    m_count->setObjectName("libraryCount");
    fe->addWidget(m_count);
    m_grid = Paths::settings().value("library/view", "grid").toString() != QLatin1String("list");
    m_viewToggle = new SegmentedControl({"Grid", "List"}, m_grid ? 0 : 1);
    m_viewToggle->setBare(true);
    m_viewToggle->setObjectName("libraryView");
    m_viewToggle->setAccessibleName("Grid or list");
    m_viewToggle->setIcons({"grid", "list"});
    connect(m_viewToggle, &SegmentedControl::changed, this, [this](int i) { setGridView(i == 0); });
    fe->addWidget(m_viewToggle);
    filterRow->addSide(filterEnd);
    page->addWidget(m_filterRow);

    m_gridHost = new ResponsiveGrid(250, 4, 12);
    page->addWidget(m_gridHost);
    auto* listWrap = new QWidget;
    m_list = new QVBoxLayout(listWrap);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(6);
    m_listHost = listWrap;
    page->addWidget(listWrap);
    m_sourcesHost = new QWidget;
    m_sourcesList = new QVBoxLayout(m_sourcesHost);
    m_sourcesList->setContentsMargins(0, 0, 0, 0);
    m_sourcesList->setSpacing(6);
    page->addWidget(m_sourcesHost);
    if (!Paths::settings().contains(kPageSizeKey)) Paths::settings().setValue(kPageSizeKey, 20);
    m_pager = new Pager(kPageSizeKey);
    m_pager->setObjectName("libraryPager");
    connect(m_pager, &Pager::changed, this, [this] {
        m_dirty = false;
        rebuild();
        ensureWidgetVisible(m_count, 0, 60);
    });
    page->addWidget(m_pager);
    m_empty = new Card(QMargins(24, 22, 24, 22), false, 6);
    m_empty->setObjectName("libraryEmpty");
    m_emptyTitle = makeLabel("", 15, QFont::DemiBold);
    m_emptyText = makeLabel("", 13, QFont::Normal, "2", true);
    m_emptyAction = new Button("", {}, Button::Secondary);
    m_emptyAction->setObjectName("libraryEmptyAction");
    m_empty->body()->addWidget(m_emptyTitle);
    m_empty->body()->addWidget(m_emptyText);
    auto* emptyRow = new QHBoxLayout;
    emptyRow->setSpacing(8);
    m_emptyScores = new Button("", "clef", Button::Secondary);
    m_emptyScores->setObjectName("libraryEmptyScores");
    connect(m_emptyScores, &QAbstractButton::clicked, this, [this] {
        const QString words = m_query;
        setPart(Scores);
        m_scores->setQuery(words);
    });
    emptyRow->addWidget(m_emptyScores);
    emptyRow->addWidget(m_emptyAction);
    emptyRow->addStretch();
    m_empty->body()->addLayout(emptyRow);
    page->addWidget(m_empty);
    m_footer = makeLabel("Every sheet belongs to its arranger, and links back to its card on Trello. shhh only reads public boards and never "
                         "changes them. Sheets you add are copied into your Sheets, where they're yours to edit.",
                         12, QFont::Normal, "3", true);
    m_footer->setObjectName("librarySources");
    page->addWidget(m_footer);
    finish();

    m_rebuild.setSingleShot(true);
    m_rebuild.setInterval(100);
    connect(&m_rebuild, &QTimer::timeout, this, [this] {
        if (isVisible()) rebuild();
    });
    auto& lib = SheetLibrary::instance();
    connect(&lib, &SheetLibrary::changed, this, [this] {
        const bool busy = SheetLibrary::instance().busy();
        if (!m_dirty) m_soft = busy;
        m_dirty = true;
        if (!m_rebuild.isActive()) m_rebuild.start(busy ? 1500 : 100);
    });
    connect(&lib, &SheetLibrary::favoritesChanged, this, [this] {
        m_dirty = true;
        m_soft = false;
        m_rebuild.start(60);
    });
    connect(&lib, &SheetLibrary::progressChanged, this, [this] {
        if (isVisible()) updateStatus();
    });
    connect(&lib, &SheetLibrary::refreshFinished, this, [this] {
        const SheetLibrary::Summary s = SheetLibrary::instance().lastSummary();
        m_dirty = true;
        m_soft = false;
        m_rebuild.start(0);
        if (s.offline) notifyWarning(QStringLiteral("The Sheet Library couldn't reach Trello: %1").arg(s.error));
        else if (s.first && !s.cancelled) toast(QStringLiteral("The Sheet Library is ready: %1").arg(plural(SheetLibrary::instance().shownCount(), "sheet", "sheets")), "layers");
        else if (s.added || s.changed || s.removed)
            toast(QStringLiteral("Sheet Library updated: %1 new, %2 changed, %3 removed").arg(num(s.added), num(s.changed), num(s.removed)), "refresh");
    });
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] {
        m_dirty = true;
        m_soft = false;
        if (!m_rebuild.isActive()) m_rebuild.start(100);
    });
    connect(&Bus::instance(), &Bus::searchScores, this, [this](const QString& words) {
        navigateTo("library");
        setPart(Scores);
        if (!words.isEmpty()) m_scores->setQuery(words);
        m_scores->focusSearch();
    });
    updateStatus();
}

void LibraryPage::buildParts() {
    m_parts = new TabBar({"Community sheets", "MuseScore scores"}, Community);
    m_parts->setObjectName("libraryParts");
    m_parts->setAccessibleName("Kind of sheet");
    m_parts->setTips({"Sheets already written for shhh, from public Trello boards", "Find a score by title or composer and turn it into a sheet"});
    connect(m_parts, &TabBar::changed, this, &LibraryPage::showPart);
    body()->addWidget(m_parts);
    m_community = new QWidget;
    auto* v = new QVBoxLayout(m_community);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(body()->spacing());
    body()->addWidget(m_community);
}

ScoreSearch* LibraryPage::scores() {
    if (m_scores) return m_scores;
    m_scores = new ScoreSearch;
    m_scores->setObjectName("scoreSearchPart");
    m_scores->hide();
    body()->insertWidget(body()->indexOf(m_community) + 1, m_scores);
    m_scores->communityMatches = [](const QString& words) {
        SheetLibrary::Query q;
        q.text = words;
        return int(SheetLibrary::instance().query(q).size());
    };
    connect(m_scores, &ScoreSearch::communityWanted, this, [this](const QString& words) {
        setPart(Community);
        setTab(AllTab);
        setCategory(-1);
        setQuery(words);
    });
    return m_scores;
}

int LibraryPage::part() const { return m_parts->index(); }

void LibraryPage::setPart(int part) {
    m_parts->setIndex(part, false);
    showPart();
}

void LibraryPage::showPart() {
    const bool found = m_parts->index() == Scores;
    if (found) scores();
    m_community->setVisible(!found);
    if (m_scores) m_scores->setVisible(found);
    m_refresh->setVisible(!found);
    m_addSource->setVisible(!found);
    activated();
}

void LibraryPage::offerScores() {
    const auto& catalog = ScoreCatalog::instance();
    int n = 0;
    if (!m_query.isEmpty() && !catalog.scores().isEmpty()) {
        ScoreCatalog::Query q;
        q.text = m_query;
        n = int(catalog.query(q).size());
        m_emptyScores->setText(QStringLiteral("See %1").arg(plural(n, "MuseScore score", "MuseScore scores")));
    } else {
        m_emptyScores->setText("Search MuseScore scores");
    }
    m_emptyScores->setVisible(m_tabs->index() != SourcesTab && !m_query.isEmpty() && (n > 0 || catalog.scores().isEmpty()));
}

void LibraryPage::activated() {
    if (part() == Scores) {
        SheetLibrary::instance().load();
        updateStatus();
        m_scores->activated();
        return;
    }
    ScoreCatalog::instance().open(false);
    auto& lib = SheetLibrary::instance();
    lib.load();
    lib.maybeRefresh();
    m_dirty = true;
    m_soft = false;
    rebuild();
}

void LibraryPage::refreshNow(bool everything) {
    auto& lib = SheetLibrary::instance();
    if (lib.busy()) return;
    lib.refresh(everything);
    updateStatus();
}

void LibraryPage::setQuery(const QString& q) {
    m_search->setText(q);
    m_typing.stop();
    filtersChanged();
}

void LibraryPage::resizeEvent(QResizeEvent* e) {
    Page::resizeEvent(e);
    fitTabs();
}

void LibraryPage::fitTabs() {
    static const QStringList icons = {"grid", "star", "clock", "sheets", "layers"};
    const int side = width() > 760 ? 40 : 24;
    const bool wide = viewport()->width() - 2 * side >= m_wideTabsWidth;
    if (wide == m_wideTabs) return;
    m_wideTabs = wide;
    m_tabs->setIcons(wide ? icons : QStringList(), !wide);
}

void LibraryPage::setTab(int tab) { m_tabs->setIndex(std::clamp(tab, 0, int(SourcesTab))); }

int LibraryPage::tab() const { return m_tabs->index(); }

void LibraryPage::setCategory(int category) {
    m_category = category;
    for (int i = 0; i < m_chipButtons.size(); ++i) m_chipButtons[i]->setChecked(i - 1 == category);
    filtersChanged();
}

void LibraryPage::setFormatFilter(int format) {
    const int option = format == int(Format::Text) || format == int(Format::Problem) ? 1 : format >= 0 ? 2 : 0;
    m_format->setCurrent(m_format->options()[option]);
}

void LibraryPage::setSourceFilter(int source) {
    m_source = source;
    if (source >= 0 && m_tabs->index() == SourcesTab) m_tabs->setIndex(AllTab, false);
    filtersChanged();
}

void LibraryPage::setSortBy(const QString& sort) { m_sort->setCurrent(sort); }

void LibraryPage::setGridView(bool grid) {
    m_grid = grid;
    m_viewToggle->setIndex(grid ? 0 : 1, false);
    Paths::settings().setValue("library/view", grid ? "grid" : "list");
    m_dirty = false;
    rebuild();
}

void LibraryPage::filtersChanged() {
    m_pager->reset();
    m_dirty = true;
    m_soft = false;
    rebuild();
}

QStringList LibraryPage::visibleIds() const {
    QStringList ids;
    const auto& entries = SheetLibrary::instance().entries();
    if (m_tabs->index() == SourcesTab) {
        for (int i : m_sourceOrder) ids << SheetLibrary::instance().sources()[i].id;
        return ids;
    }
    ids.reserve(m_results.size());
    for (int i : m_results) ids << entries[i].id;
    return ids;
}

QStringList LibraryPage::pageIds() const {
    const QStringList all = visibleIds();
    return all.mid(m_pager->first(), m_pager->end() - m_pager->first());
}

void LibraryPage::showPageOf(const QString& id) {
    const int at = int(visibleIds().indexOf(id));
    if (at >= 0) m_pager->setPage(m_pager->pageOf(at));
}

void LibraryPage::runQuery() {
    auto& lib = SheetLibrary::instance();
    if (m_tabs->index() == SourcesTab) {
        m_sourceOrder.clear();
        const QString needle = SheetExtract::fold(m_query).simplified();
        for (int i = 0; i < lib.sources().size(); ++i) {
            const LibrarySource& s = lib.sources()[i];
            if (!needle.isEmpty() && !SheetExtract::fold(s.shownName() + QLatin1Char(' ') + s.author + QLatin1Char(' ') + s.url).contains(needle))
                continue;
            m_sourceOrder << i;
        }
        auto rank = [](const LibrarySource& s) {
            if (s.kind != LibrarySource::Kind::Trello) return 0;
            if (s.status == LibrarySource::Status::Available) return 1;
            if (s.status == LibrarySource::Status::Failed || s.status == LibrarySource::Status::NotChecked) return 2;
            return 3;
        };
        std::stable_sort(m_sourceOrder.begin(), m_sourceOrder.end(), [&](int a, int b) {
            const LibrarySource &x = lib.sources()[a], &y = lib.sources()[b];
            if (rank(x) != rank(y)) return rank(x) < rank(y);
            if (x.sheets != y.sheets) return x.sheets > y.sheets;
            return x.shownName().compare(y.shownName(), Qt::CaseInsensitive) < 0;
        });
        return;
    }
    SheetLibrary::Query q;
    q.text = m_query;
    static const SheetLibrary::View views[] = {SheetLibrary::View::All, SheetLibrary::View::Favorites, SheetLibrary::View::Recent, SheetLibrary::View::Mine};
    q.view = views[std::clamp(m_tabs->index(), 0, 3)];
    q.category = m_category;
    static const int formats[] = {-1, SheetLibrary::Query::kQwerty, SheetLibrary::Query::kMidi};
    q.format = formats[std::clamp(m_format->currentIndex(), 0, 2)];
    q.source = m_source;
    static const SheetLibrary::Sort sorts[] = {SheetLibrary::Sort::Relevance, SheetLibrary::Sort::Title, SheetLibrary::Sort::Newest,
                                               SheetLibrary::Sort::Source, SheetLibrary::Sort::Notes};
    q.sort = sorts[std::clamp(m_sort->currentIndex(), 0, 4)];
    m_results = lib.query(q);
    QVector<int> counts(SheetExtract::categories().size(), 0);
    if (m_category < 0) {
        for (int i : std::as_const(m_results)) ++counts[lib.entries()[i].category];
    } else {
        counts = lib.categoryCounts(q);
    }
    int total = 0;
    for (int c : counts) total += c;
    for (int i = 0; i < m_chipButtons.size(); ++i) {
        const int n = i == 0 ? total : counts.value(i - 1);
        const QString name = i == 0 ? QStringLiteral("All") : SheetExtract::categories()[i - 1];
        m_chipButtons[i]->setText(QStringLiteral("%1  %2").arg(name, num(n)));
        m_chipButtons[i]->setAccessibleName(QStringLiteral("%1, %2").arg(name, plural(n, "sheet", "sheets")));
        m_chipButtons[i]->setVisible(i == 0 || n > 0 || i - 1 == m_category);
    }
}

void LibraryPage::updateStatus() {
    auto& lib = SheetLibrary::instance();
    const auto progress = lib.progress();
    const auto summary = lib.lastSummary();
    const bool busy = lib.busy();
    const bool loaded = lib.loaded();
    int boards = 0, available = 0, unavailable = 0, failed = 0, trello = 0;
    for (const LibrarySource& s : lib.sources()) {
        if (s.kind != LibrarySource::Kind::Trello) continue;
        ++trello;
        boards += s.fetched.isValid();
        available += s.status == LibrarySource::Status::Available;
        unavailable += s.status == LibrarySource::Status::Private || s.status == LibrarySource::Status::Missing;
        failed += (s.status == LibrarySource::Status::Failed) || (!s.error.isEmpty() && s.status == LibrarySource::Status::Available);
    }
    const int sheets = loaded ? lib.shownCount() : 0;
    m_search->setPlaceholderText(sheets ? QStringLiteral("Search %1 by title, board, arranger or list").arg(plural(sheets, "sheet", "sheets"))
                                        : QStringLiteral("Search by title, board, arranger or list"));
    m_refresh->setEnabled(!busy);
    m_statusCancel->setVisible(busy);
    m_statusBar->setVisible(busy);
    const bool never = loaded && boards == 0;
    m_statusGet->setVisible(!busy && never);
    m_statusGet->parentWidget()->setVisible(busy || never);
    m_status->setVisible(busy || never);
    bool userPacks = false;
    for (const CatalogPack& p : SheetCatalog::instance().packs()) userPacks |= !p.builtin;
    m_packsButton->setVisible(userPacks && part() == Community);
    if (busy) {
        m_statusTitle->setText(progress.stage.isEmpty() ? QStringLiteral("Reading the Trello boards") : progress.stage);
        const QString count = progress.total ? QStringLiteral("%1 of %2").arg(num(progress.done), num(progress.total)) : QString();
        m_statusText->setText(QStringLiteral("%1%2You can keep browsing and playing. New sheets appear as each board is read.")
                                  .arg(count, count.isEmpty() ? QString() : QStringLiteral(" · ")));
        static_cast<TranscribeUi::ProgressLine*>(m_statusBar)
            ->setValue(progress.total ? std::clamp(double(progress.done) / progress.total, 0.0, 1.0) : 0.0);
    } else if (never) {
        m_statusTitle->setText(summary.offline ? QStringLiteral("Trello couldn't be reached") : QStringLiteral("Get the community's sheets"));
        m_statusText->setText(summary.offline
                                  ? QStringLiteral("%1. Check the internet connection and try again.").arg(summary.error)
                                  : QStringLiteral("shhh reads %1 public Trello boards of virtual piano sheets. The first time takes a few minutes. After "
                                                   "that, only boards that changed are read again, and everything works offline.")
                                        .arg(trello));
    } else {
        m_statusTitle->setText(QStringLiteral("%1 from %2").arg(plural(sheets, "sheet", "sheets"), plural(boards, "board", "boards")));
        QStringList parts;
        parts << (summary.at.isValid() ? QStringLiteral("Checked %1").arg(ago(summary.at)) : QStringLiteral("Not checked yet"));
        if (summary.offline) parts << QStringLiteral("offline: showing the sheets saved on this PC");
        else if (summary.cancelled) parts << QStringLiteral("the last check was cancelled");
        if (unavailable) parts << QStringLiteral("%1 private or deleted").arg(plural(unavailable, "board is", "boards are"));
        if (failed) parts << QStringLiteral("%1, see Sources").arg(plural(failed, "board couldn't be read", "boards couldn't be read"));
        if (lib.duplicateCount()) parts << QStringLiteral("%1 shown once").arg(plural(lib.duplicateCount(), "duplicate", "duplicates"));
        m_statusText->setText(parts.join(QStringLiteral(" · ")));
        m_refresh->setToolTip(QStringLiteral("Check the Trello boards for new and changed sheets\n%1 from %2 · %3")
                                  .arg(plural(sheets, "sheet", "sheets"), plural(boards, "board", "boards"), parts.join(QStringLiteral(" · "))));
    }
}

QWidget* LibraryPage::card(int index, bool grid) {
    auto& lib = SheetLibrary::instance();
    const LibraryEntry& e = lib.entries()[index];
    const LibrarySource* src = lib.sourceOf(e);
    const QString id = e.id;
    auto* c = new Card(grid ? QMargins(16, 13, 12, 12) : QMargins(16, 9, 10, 9), true, grid ? 4 : 0);
    c->setObjectName(QStringLiteral("sheet-") + id);
    c->setToolTip(QStringLiteral("Preview “%1”").arg(e.title));
    connect(c, &Card::clicked, this, [this, id] { preview(id); });
    const bool fav = lib.isFavorite(id);
    auto* star = new IconButton(fav ? "star-filled" : "star", fav ? "Remove from favorites" : "Add to favorites", 28, 15);
    star->setObjectName("favorite");
    connect(star, &QAbstractButton::clicked, this, [id] {
        auto& l = SheetLibrary::instance();
        l.setFavorite(id, !l.isFavorite(id));
    });
    auto* title = elided(e.title, grid ? 14 : 13, QFont::DemiBold, "1");
    const QString board = src ? src->shownName() : QString();
    const QString by = src && !src->author.isEmpty() && src->kind == LibrarySource::Kind::Trello ? QStringLiteral(" · by %1").arg(src->author) : QString();
    auto* where = elided(board + by, 12, QFont::Normal, "2");
    where->setToolTip(QStringLiteral("%1%2%3").arg(board, e.list.isEmpty() ? QString() : QStringLiteral(" › %1").arg(e.list), by));
    auto* meta = elided(metaLine(e), 12, QFont::Normal, "3");
    const QString mine = lib.mySheetFor(id);

    QAbstractButton* primary = nullptr;
    if (e.format == Format::Text) {
        auto* play = new Button("Play", "play", Button::Primary, true);
        play->setToolTip("Add it to your Sheets and load it into the Autoplayer");
        connect(play, &QAbstractButton::clicked, this, [this, id] { playNow(id); });
        primary = play;
    } else if (e.format == Format::Problem) {
        auto* fix = new Button("Fix", "pen", Button::Secondary, true);
        fix->setToolTip("This sheet has bracket mistakes: add it to your Sheets and open it to fix them");
        connect(fix, &QAbstractButton::clicked, this, [this, id] { fixInSheets(id); });
        primary = fix;
    } else if (e.midi) {
        auto* midi = new Button("Import MIDI", "midi", Button::Secondary, true);
        midi->setToolTip("Get the card's MIDI file and open it in the MIDI Importer");
        connect(midi, &QAbstractButton::clicked, this, [this, id] { importMidi(id); });
        primary = midi;
    } else {
        auto* open = new Button("Trello", "arrow-up-right", Button::Ghost, true);
        open->setToolTip("This card has no sheet in it: open it on Trello");
        connect(open, &QAbstractButton::clicked, this, [id] { openUrl(QStringLiteral("https://trello.com/c/") + id.section(QLatin1Char('/'), 1)); });
        primary = open;
    }
    primary->setObjectName("primary");
    auto* more = new IconButton("more", "More actions", 28, 15);
    more->setObjectName("more");
    connect(more, &QAbstractButton::clicked, this, [this, id, more] { cardMenu(id, more); });

    if (grid) {
        auto* top = new QHBoxLayout;
        top->setSpacing(6);
        top->addWidget(new Tag(SheetExtract::categories().value(e.category), toneFor(e.category), true));
        if (e.midi) top->addWidget(new Tag("MIDI", Tag::Info));
        if (!mine.isEmpty()) top->addWidget(new Tag("Added", Tag::Accent));
        top->addStretch();
        top->addWidget(star);
        c->body()->addLayout(top);
        c->body()->addWidget(title);
        c->body()->addWidget(where);
        c->body()->addWidget(meta);
        auto* excerpt = makeLabel(e.excerpt.isEmpty() ? QStringLiteral(" ") : e.excerpt, 12, QFont::Normal, "3", true);
        const int line = QFontMetrics(excerpt->font()).lineSpacing();
        excerpt->setFixedHeight(line * 2);
        excerpt->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        excerpt->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        c->body()->addWidget(excerpt);
        auto* actions = new QHBoxLayout;
        actions->setSpacing(6);
        actions->addWidget(primary);
        actions->addStretch();
        actions->addWidget(more);
        c->body()->addLayout(actions);
    } else {
        auto* row = new QHBoxLayout;
        row->setSpacing(12);
        row->addWidget(star);
        auto* text = new QVBoxLayout;
        text->setSpacing(1);
        text->addWidget(title);
        text->addWidget(where);
        row->addLayout(text, 3);
        meta->setMinimumWidth(120);
        row->addWidget(meta, 2);
        auto* tag = new Tag(SheetExtract::categories().value(e.category), toneFor(e.category), true);
        row->addWidget(tag);
        if (e.midi) row->addWidget(new Tag("MIDI", Tag::Info));
        if (!mine.isEmpty()) row->addWidget(new Tag("Added", Tag::Accent));
        row->addWidget(primary);
        row->addWidget(more);
        c->body()->addLayout(row);
    }
    return c;
}

QWidget* LibraryPage::sourceRow(int index) {
    auto& lib = SheetLibrary::instance();
    const LibrarySource& s = lib.sources()[index];
    auto* c = new Card(QMargins(16, 11, 12, 11), false, 0);
    c->setObjectName(QStringLiteral("source-") + s.id);
    auto* row = new QHBoxLayout;
    row->setSpacing(12);
    row->addWidget(new IconTile(s.kind == LibrarySource::Kind::Trello ? "layers" : "archive", 32, 15));
    auto* text = new QVBoxLayout;
    text->setSpacing(1);
    text->addWidget(elided(s.shownName(), 13, QFont::DemiBold, "1"));
    QStringList detail;
    if (!s.author.isEmpty()) detail << QStringLiteral("by %1").arg(s.author);
    if (s.kind == LibrarySource::Kind::Trello) {
        if (s.fetched.isValid() || s.cached) {
            detail << QStringLiteral("%1 indexed of %2").arg(plural(s.sheets, "sheet", "sheets"), plural(s.cards, "card", "cards"));
            if (s.playable) detail << QStringLiteral("%1 QWERTY").arg(num(s.playable));
        }
        if (s.activity.isValid()) detail << QStringLiteral("changed %1").arg(ago(s.activity));
        if (s.archived) detail << QStringLiteral("archived on Trello");
    } else {
        detail << plural(s.sheets, "sheet", "sheets");
    }
    if (!s.error.isEmpty()) detail << s.error;
    auto* sub = elided(detail.join(QStringLiteral(" · ")), 12, QFont::Normal, "3");
    sub->setToolTip(detail.join(QStringLiteral("\n")));
    text->addWidget(sub);
    row->addLayout(text, 1);
    auto* tag = new Tag(statusName(s), statusTone(s), true);
    tag->setObjectName("status");
    row->addWidget(tag);
    if (s.sheets > 0) {
        auto* browse = new Button("Browse", "grid", Button::Secondary, true);
        browse->setObjectName("browse");
        browse->setToolTip(QStringLiteral("Show the sheets from “%1”").arg(s.shownName()));
        connect(browse, &QAbstractButton::clicked, this, [this, index] { setSourceFilter(index); });
        row->addWidget(browse);
    }
    if (s.kind == LibrarySource::Kind::Trello) {
        auto* open = new IconButton("arrow-up-right", "Open the board on Trello", 30, 15);
        open->setObjectName("openBoard");
        connect(open, &QAbstractButton::clicked, this, [url = s.url] { openUrl(url); });
        row->addWidget(open);
        if (lib.isAddedBoard(s.id)) {
            auto* remove = new IconButton("trash", "Remove this source from the library", 30, 15);
            remove->setObjectName("removeSource");
            connect(remove, &QAbstractButton::clicked, this, [this, id = s.id, name = s.shownName()] {
                if (!Library::confirm(this, "Remove source", QStringLiteral("Remove “%1” from the library?").arg(name),
                                      "Its sheets leave the library. Sheets you already added to your Sheets stay there.", "Remove"))
                    return;
                if (SheetLibrary::instance().removeSource(id)) toast("Source removed", "trash");
            });
            row->addWidget(remove);
        }
    } else if (s.kind == LibrarySource::Kind::Pack) {
        auto* remove = new IconButton("trash", "Remove this pack from the library", 30, 15);
        remove->setObjectName("removePack");
        connect(remove, &QAbstractButton::clicked, this, [this, id = s.id.mid(5), name = s.name] {
            if (!Library::confirm(this, "Remove pack", QStringLiteral("Remove “%1” from the library?").arg(name),
                                  "Sheets you already added to your Sheets stay there.", "Remove"))
                return;
            if (SheetCatalog::instance().removePack(id)) toast("Pack removed", "trash");
        });
        row->addWidget(remove);
    }
    c->body()->addLayout(row);
    return c;
}

void LibraryPage::rebuild() {
    auto& lib = SheetLibrary::instance();
    lib.load();
    const bool sources = m_tabs->index() == SourcesTab;
    const bool soft = m_soft && m_dirty && !sources;
    m_soft = false;
    const QStringList before = soft ? pageIds() : QStringList();
    const int countBefore = int(m_results.size());
    if (m_dirty) runQuery();
    m_dirty = false;
    updateStatus();
    m_chips->setVisible(!sources);
    m_filterRow->setVisible(true);
    m_format->setVisible(!sources);
    m_sort->setVisible(!sources);
    m_viewToggle->setVisible(!sources);
    m_sourceChip->setVisible(!sources && m_source >= 0 && m_source < lib.sources().size());
    if (m_sourceChip->isVisible()) m_sourceChip->setText(QStringLiteral("From %1").arg(lib.sources()[m_source].shownName().left(40)));
    m_clearRecent->setVisible(m_tabs->index() == RecentTab && !lib.recent().isEmpty());
    const int total = sources ? int(m_sourceOrder.size()) : int(m_results.size());
    m_pager->setCount(total);
    if (!soft || total != countBefore || pageIds() != before) {
        setUpdatesEnabled(false);
        m_gridHost->clear();
        Library::clearLayout(m_list);
        Library::clearLayout(m_sourcesList);
        for (int i = m_pager->first(); i < m_pager->end(); ++i) {
            if (sources) m_sourcesList->addWidget(sourceRow(m_sourceOrder[i]));
            else if (m_grid) m_gridHost->add(card(m_results[i], true));
            else m_list->addWidget(card(m_results[i], false));
        }
        setUpdatesEnabled(true);
    }
    m_gridHost->setVisible(!sources && m_grid && total > 0);
    m_listHost->setVisible(!sources && !m_grid && total > 0);
    m_sourcesHost->setVisible(sources && total > 0);
    m_pager->setVisible(total > 0);
    m_empty->setVisible(total == 0);
    const QString noun = sources ? QStringLiteral("source") : QStringLiteral("sheet");
    m_count->setText(m_pager->pageCount() > 1 ? QStringLiteral("%1 · %2 to %3 shown").arg(plural(total, noun, noun + "s"), num(m_pager->first() + 1), num(m_pager->end()))
                                              : plural(total, noun, noun + "s"));
    if (total == 0) {
        offerScores();
        m_emptyAction->hide();
        disconnect(m_emptyAction, &QAbstractButton::clicked, nullptr, nullptr);
        const int t = m_tabs->index();
        const bool filtered = !m_query.isEmpty() || m_category >= 0 || m_format->currentIndex() > 0 || m_source >= 0;
        if (filtered) {
            m_emptyTitle->setText("No sheets match");
            m_emptyText->setText(m_query.isEmpty() ? QStringLiteral("Nothing fits these filters. Try another category or format.")
                                                   : QStringLiteral("Nothing matches “%1”. Try fewer or other words: search looks at titles, boards, "
                                                                    "arrangers and lists.").arg(m_query));
            m_emptyAction->setText("Clear filters");
            m_emptyAction->setIconName("x");
            m_emptyAction->show();
            connect(m_emptyAction, &QAbstractButton::clicked, this, [this] {
                m_search->clear();
                m_query.clear();
                m_typing.stop();
                m_category = -1;
                m_source = -1;
                for (int i = 0; i < m_chipButtons.size(); ++i) m_chipButtons[i]->setChecked(i == 0);
                m_format->setCurrent(m_format->options().first(), false);
                filtersChanged();
            });
        } else if (t == FavoritesTab) {
            m_emptyTitle->setText("No favorites yet");
            m_emptyText->setText("Star a sheet to keep it here: the star is on every card.");
        } else if (t == RecentTab) {
            m_emptyTitle->setText("Nothing loaded yet");
            m_emptyText->setText("Sheets you play from the library appear here, newest first.");
        } else if (t == MineTab) {
            m_emptyTitle->setText("No library sheets in your Sheets yet");
            m_emptyText->setText("Sheets you play or add from the library are copied into your Sheets and listed here.");
        } else if (lib.busy()) {
            m_emptyTitle->setText("Reading the boards…");
            m_emptyText->setText("Sheets appear here as each board is read.");
        } else {
            m_emptyTitle->setText("The library is empty");
            m_emptyText->setText("Get the sheets from the Trello boards, or add a source.");
            m_emptyAction->setText("Get sheets");
            m_emptyAction->setIconName("download");
            m_emptyAction->show();
            connect(m_emptyAction, &QAbstractButton::clicked, this, [this] { refreshNow(); });
        }
    }
}

void LibraryPage::packsMenu() {
    Menu m(this);
    for (const CatalogPack& p : SheetCatalog::instance().packs()) {
        if (p.builtin) continue;
        auto* sub = new Menu(&m);
        sub->setTitle(QStringLiteral("%1: %2 sheet%3%4").arg(p.name).arg(p.sheets).arg(p.sheets == 1 ? "" : "s").arg(p.builtin ? " (built in)" : ""));
        sub->setIcon(Icons::icon("layers", Theme::p().text2));
        sub->addCaption(p.author.isEmpty() ? QStringLiteral("No author given") : QStringLiteral("By %1").arg(p.author));
        for (const QString& problem : p.problems.mid(0, 8)) sub->addCaption(QStringLiteral("Left out: %1").arg(problem));
        if (p.problems.size() > 8) sub->addCaption(QStringLiteral("…and %1 more left out").arg(p.problems.size() - 8));
        sub->addSeparator();
        sub->add("Browse its sheets", "grid", {}, [this, id = p.id] {
            const int s = SheetLibrary::instance().sourceIndex(QStringLiteral("pack:") + id);
            if (s >= 0) setSourceFilter(s);
        });
        if (!p.builtin) {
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
    m.add("Add source…", "plus", {}, [this] { findChild<Button*>("addSource")->click(); });
    m.popupBelow(m_packsButton, true);
}

QWidget* LibraryPage::host() const {
    return m_away && m_away->host ? m_away->host.data() : const_cast<LibraryPage*>(this);
}

void LibraryPage::previewFor(const QString& id, const Away& away) {
    const auto before = m_away;
    m_away = std::make_shared<Away>(away);
    preview(id);
    m_away = before;
}

void LibraryPage::menuFor(const QString& id, QWidget* anchor, const Away& away) {
    const auto before = m_away;
    m_away = std::make_shared<Away>(away);
    cardMenu(id, anchor);
    m_away = before;
}

void LibraryPage::cardMenu(const QString& id, QWidget* anchor) {
    auto& lib = SheetLibrary::instance();
    const LibraryEntry* e = lib.find(id);
    if (!e) return;
    Menu m(host());
    m.add("Preview", "eye", {}, [this, id] { preview(id); });
    const bool sheet = e->format == Format::Text || e->format == Format::Problem;
    if (e->format == Format::Text) m.add("Play now", "play", {}, [this, id] { playNow(id); });
    if (m_away && e->midi) m.add("Import MIDI…", "midi", {}, [this, id] { importMidi(id); });
    if (sheet) {
        const QString mine = lib.mySheetFor(id);
        if (mine.isEmpty()) m.add("Add to my Sheets", "plus", {}, [this, id] { addToMySheets(id); });
        else m.add("Open in Sheets", "sheets", {}, [mine] {
            navigateTo("sheets");
            emit Bus::instance().openSheet(mine);
        });
        m.add("Copy sheet", "copy", {}, [id] {
            const LibraryContent c = SheetLibrary::instance().content(id);
            if (!c.ok) { notifyError(c.error); return; }
            Library::copyNotation(c.extracted.sheet, c.title);
        });
    }
    const bool fav = lib.isFavorite(id);
    m.add(fav ? "Remove from favorites" : "Add to favorites", fav ? "star-filled" : "star", {}, [id, fav] { SheetLibrary::instance().setFavorite(id, !fav); });
    m.addSeparator();
    if (const LibrarySource* src = lib.sourceOf(*e)) {
        const int s = e->source;
        m.add(QStringLiteral("More from %1").arg(src->shownName().left(40)), "grid", {}, [this, s] {
            if (m_away && m_away->browse) m_away->browse(s);
            else setSourceFilter(s);
        });
        if (src->kind == LibrarySource::Kind::Trello)
            m.add("Open on Trello", "arrow-up-right", {}, [id] { openUrl(QStringLiteral("https://trello.com/c/") + id.section(QLatin1Char('/'), 1)); });
    }
    m.popupBelow(anchor, true);
}

QString LibraryPage::addToMySheets(const QString& id, bool quiet) {
    auto& lib = SheetLibrary::instance();
    QString err;
    const bool had = !lib.mySheetFor(id).isEmpty();
    const QString sheet = lib.addToMySheets(id, &err);
    if (sheet.isEmpty()) { notifyError(err); return {}; }
    if (!had && !quiet) toast(QStringLiteral("“%1” added to your Sheets").arg(SheetStore::instance().find(sheet)->name), "plus");
    return sheet;
}

bool LibraryPage::playNow(const QString& id) {
    const QString sheet = addToMySheets(id, true);
    if (sheet.isEmpty()) return false;
    SheetLibrary::instance().noteLoaded(id);
    return playSheet(sheet, m_away);
}

bool LibraryPage::playSheet(const QString& sheet, const std::shared_ptr<Away>& away) {
    if (!away) return Library::loadIntoAutoplayer(sheet, this, true);
    if (!away->host || !Library::loadIntoAutoplayer(sheet, away->host, false)) return false;
    if (away->loaded) away->loaded();
    return true;
}

bool LibraryPage::fixInSheets(const QString& id) {
    const QString sheet = addToMySheets(id, true);
    if (sheet.isEmpty()) return false;
    SheetLibrary::instance().noteLoaded(id);
    const LibraryContent c = SheetLibrary::instance().content(id);
    navigateTo("sheets");
    emit Bus::instance().openSheet(sheet);
    if (c.ok && !c.extracted.firstError.isEmpty())
        notifyInfo(QStringLiteral("“%1” is in your Sheets. Fix it, then play it. %2").arg(c.title, c.extracted.firstError), "pen");
    return true;
}

bool LibraryPage::addSource(const QString& link) {
    QString err;
    const QString url = SheetLibrary::boardLink(link, &err);
    if (url.isEmpty()) { notifyError(err); return false; }
    auto& lib = SheetLibrary::instance();
    lib.load();
    if (const int at = lib.sourceIndex(LibrarySources::shortLinkOf(url)); at >= 0) {
        notifyInfo(QStringLiteral("“%1” is already a source").arg(lib.sources()[at].shownName()), "layers");
        return false;
    }
    toast("Checking the board on Trello…", "refresh");
    QPointer<LibraryPage> self(this);
    lib.checkBoard(url, this, [self, url](int status, const QString& name, const QString& error) {
        if (!self) return;
        if (status != 200) { notifyError(error); return; }
        QString err;
        if (!SheetLibrary::instance().addSource(url, &err)) { notifyError(err); return; }
        toast(QStringLiteral("Added “%1”, getting its sheets").arg(name.isEmpty() ? url : name), "plus");
        self->setTab(SourcesTab);
    });
    return true;
}

bool LibraryPage::importMidi(const QString& id, int which) {
    auto& lib = SheetLibrary::instance();
    const LibraryContent c = lib.content(id);
    if (!c.ok) { notifyError(c.error); return false; }
    if (c.midi.isEmpty()) { notifyError("This card has no MIDI file"); return false; }
    const QString url = c.midi.value(which, c.midi.first());
    if (const QString had = lib.importedFrom(id, url); !had.isEmpty()) {
        lib.noteLoaded(id);
        if (m_away) return playSheet(had, m_away);
        navigateTo("sheets");
        emit Bus::instance().openSheet(had);
        notifyInfo(QStringLiteral("This MIDI file is already in your Sheets as “%1”").arg(SheetStore::instance().find(had)->name), "midi");
        return true;
    }
    toast("Getting the MIDI file…", "download");
    QPointer<LibraryPage> self(this);
    lib.fetchMidi(url, this, [self, id, url, c, away = m_away](const QString& path, const QString& error) {
        if (!self || (away && !away->host)) return;
        if (path.isEmpty()) { notifyError(error); return; }
        MidiImportDialog dlg(path, away ? away->host->window() : self->window());
        if (!dlg.loaded()) { notifyError(dlg.error()); return; }
        dlg.view()->setName(c.title);
        const QString sheet = self->runMidiImport ? self->runMidiImport(dlg) : (dlg.exec() == QDialog::Accepted ? dlg.importedId() : QString());
        if (sheet.isEmpty()) return;
        Library::noteCardImport(id, sheet, url);
        SheetLibrary::instance().noteLoaded(id);
        if (dlg.loadAfter()) self->playSheet(sheet, away);
    });
    return true;
}

void LibraryPage::preview(const QString& id) {
    auto& lib = SheetLibrary::instance();
    const LibraryEntry* entry = lib.find(id);
    if (!entry) return;
    const LibraryContent c = lib.content(id);
    if (!c.ok) { notifyError(c.error); return; }
    const LibraryEntry e = *entry;
    const auto away = m_away;
    QWidget* over = host()->window();
    QDialog dlg(over);
    dlg.setObjectName("libraryPreview");
    dlg.setWindowTitle(c.title);
    dlg.setMinimumWidth(640);
    const QScreen* screen = over && over->screen() ? over->screen() : QGuiApplication::primaryScreen();
    const QRect avail = screen ? screen->availableGeometry() : QRect(0, 0, 1280, 800);
    dlg.setMaximumSize(std::max(640, std::min(920, int(avail.width() * 0.9))), std::max(420, std::min(840, int(avail.height() * 0.88))));
    auto* v = new QVBoxLayout(&dlg);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    auto* head = new QHBoxLayout;
    auto* text = new QVBoxLayout;
    text->setSpacing(2);
    text->addWidget(makeLabel(c.title, 18, QFont::DemiBold, "1", true));
    QString by = c.board;
    if (!c.list.isEmpty()) by += QStringLiteral(" › ") + c.list;
    text->addWidget(makeLabel(by, 13, QFont::Normal, "2", true));
    head->addLayout(text, 1);
    auto* tags = new QHBoxLayout;
    tags->setSpacing(6);
    tags->addWidget(new Tag(SheetExtract::categories().value(e.category), toneFor(e.category), true));
    if (c.format == Format::Text || c.format == Format::Problem || c.midi.isEmpty()) tags->addWidget(new Tag(formatLabel(c.format), formatTone(c.format)));
    if (!c.midi.isEmpty()) tags->addWidget(new Tag("MIDI", Tag::Info));
    head->addLayout(tags);
    head->setAlignment(tags, Qt::AlignTop);
    v->addLayout(head);
    auto* content = new QWidget;
    content->setObjectName("previewContent");
    auto* bv = new QVBoxLayout(content);
    bv->setContentsMargins(0, 0, 6, 0);
    bv->setSpacing(10);

    auto* facts = new QGridLayout;
    facts->setHorizontalSpacing(18);
    facts->setVerticalSpacing(4);
    int row = 0;
    auto fact = [&](const QString& k, const QString& val) {
        if (val.isEmpty()) return;
        facts->addWidget(makeLabel(k, 12, QFont::Normal, "3"), row / 2, (row % 2) * 2);
        auto* value = makeLabel(val, 12, QFont::Medium, "1", true);
        facts->addWidget(value, row / 2, (row % 2) * 2 + 1);
        ++row;
    };
    fact(c.fromPack ? "Composer" : "Board by", c.author);
    if (c.format == Format::Text || c.format == Format::Problem) fact("Notes", num(c.extracted.notes));
    fact("Transpose", SheetExtract::transposeText(c.extracted.transpose));
    if (e.updated > 0) fact("Updated", QDateTime::fromMSecsSinceEpoch(e.updated).toString(QStringLiteral("d MMM yyyy")));
    if (!c.labels.isEmpty()) fact("Labels", c.labels.join(", "));
    const QVector<int> copies = lib.copiesOf(id);
    if (copies.size() > 1) fact("Also on", plural(copies.size() - 1, "other board", "other boards"));
    facts->setColumnStretch(1, 1);
    facts->setColumnStretch(3, 1);
    bv->addLayout(facts);

    QStringList notes;
    if (c.extracted.transpose != SheetExtract::kNoTranspose && c.extracted.transpose != 0)
        notes << QStringLiteral("The arranger plays this with the game's transpose at %1. shhh plays the keys as written, so set that in "
                                "the game first.").arg(SheetExtract::transposeText(c.extracted.transpose).mid(10));
    if (c.format == Format::Problem)
        notes << QStringLiteral("This sheet has bracket mistakes, so it can't be played as it is (%1). Add it to your Sheets to fix them.")
                     .arg(c.extracted.firstError);
    if (c.extracted.parentheses) notes << QStringLiteral("Chords were written in ( ) on Trello. shhh shows them in [ ].");
    if (c.format == Format::Image && c.midi.isEmpty())
        notes << QStringLiteral("This card holds a picture of a sheet rather than text, so it can't be played.");
    if (c.format == Format::Info && c.midi.isEmpty()) notes << QStringLiteral("This card has no sheet shhh can read: only notes or links. It's kept here so you can find it.");
    for (const QString& n : std::as_const(notes)) {
        auto* note = makeLabel(n, 12, QFont::Normal, "2", true);
        note->setObjectName("previewNote");
        bv->addWidget(note);
    }
    if (!c.extracted.prose.isEmpty()) {
        QString prose = c.extracted.prose;
        if (prose.size() > 900) prose = prose.left(899) + QChar(0x2026);
        auto* about = makeLabel(prose, 12, QFont::Normal, "3", true);
        about->setObjectName("previewAbout");
        about->setTextInteractionFlags(Qt::TextSelectableByMouse);
        bv->addWidget(about);
    }

    if (c.format == Format::Text || c.format == Format::Problem) {
        auto* notation = new SheetEditor;
        notation->setObjectName("previewSheet");
        notation->setAccessibleName("Sheet text");
        notation->setViewer(true);
        notation->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        notation->setPlainText(c.extracted.sheet);
        auto fit = [notation] {
            const double lines = notation->document()->documentLayout()->documentSize().height();
            const int h = int(std::ceil(lines * QFontMetricsF(notation->font()).lineSpacing() + 2 * notation->document()->documentMargin()))
                        + notation->frameWidth() * 2 + notation->contentsMargins().top() + notation->contentsMargins().bottom() + 24;
            notation->setFixedHeight(std::max(120, h));
        };
        QObject::connect(notation->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, notation, fit);
        fit();
        if (c.format == Format::Problem) {
            QList<QTextEdit::ExtraSelection> marks;
            for (const Notation::Issue& i : notation->highlighter()->sheet().issues) {
                if (i.severity != Notation::Issue::Error || i.position >= notation->document()->characterCount() - 1) continue;
                QTextEdit::ExtraSelection sel;
                sel.cursor = QTextCursor(notation->document());
                sel.cursor.setPosition(i.position);
                sel.cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
                sel.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                sel.format.setUnderlineColor(Theme::p().danger);
                sel.format.setBackground(withAlpha(Theme::p().danger, 0.14));
                sel.format.setToolTip(i.message);
                marks << sel;
            }
            notation->setIssueMarks(marks);
            if (!marks.isEmpty()) {
                auto* where = makeLabel(QStringLiteral("%1 marked in red below. Hover one to see what's wrong. Fix in Sheets copies the sheet into your "
                                                       "Sheets with its credit, so the card on Trello stays as it is.")
                                            .arg(plural(int(marks.size()), "mistake is", "mistakes are")),
                                        12, QFont::Normal, "2", true);
                where->setObjectName("previewMistakes");
                bv->addWidget(where);
            }
        }
        bv->addWidget(notation);
    } else if (!c.midi.isEmpty()) {
        bv->addWidget(new MidiCardView(c), 1);
    } else if (!c.images.isEmpty()) {
        auto* view = new ImageView;
        view->setObjectName("previewImage");
        view->setText("Getting the picture…");
        bv->addWidget(view, 1);
        const LibraryImage& img = c.images.first();
        QPointer<ImageView> guard(view);
        lib.fetchImage(img.preview.isEmpty() ? img.url : img.preview, view, [guard](const QString& path, const QString& error) {
            if (!guard) return;
            if (path.isEmpty()) guard->setText(error);
            else guard->setImage(path);
        });
    } else if (!c.extracted.links.isEmpty()) {
        auto* links = new QVBoxLayout;
        links->setSpacing(4);
        for (const QString& link : c.extracted.links.mid(0, 6)) {
            auto* b = new Button(link.left(70), "arrow-up-right", Button::Ghost, true);
            b->setToolTip(link);
            QObject::connect(b, &QAbstractButton::clicked, &dlg, [link] { openUrl(link); });
            auto* r = new QHBoxLayout;
            r->addWidget(b);
            r->addStretch();
            links->addLayout(r);
        }
        bv->addLayout(links);
    }

    auto addRow = [&](const QString& label, const QVector<int>& items, bool board) {
        if (items.isEmpty()) return;
        auto* strip = new QWidget;
        auto* sh = new QHBoxLayout(strip);
        sh->setContentsMargins(0, 0, 0, 0);
        sh->setSpacing(8);
        auto tile = [&](const LibraryEntry& x, bool current) {
            const LibrarySource* s = lib.sourceOf(x);
            const QString where = s ? s->shownName() : x.id;
            auto* t = new PreviewChoice(board ? where : x.title, board ? x.list : where, current);
            t->setToolTip(current ? QStringLiteral("The sheet shown now") : QStringLiteral("Preview “%1” from “%2”").arg(x.title, where));
            if (!current)
                QObject::connect(t, &QAbstractButton::clicked, &dlg, [this, &dlg, away, xid = x.id] {
                    dlg.done(2);
                    QTimer::singleShot(0, this, [this, away, xid] {
                        if (away) previewFor(xid, *away);
                        else preview(xid);
                    });
                });
            sh->addWidget(t);
        };
        tile(e, true);
        for (int i : items.mid(0, 24)) tile(lib.entries()[i], false);
        sh->addStretch();
        auto* scroll = new QScrollArea;
        scroll->setObjectName(board ? "previewCopies" : "previewVersions");
        scroll->setFocusPolicy(Qt::ClickFocus);
        scroll->setWidget(strip);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setFixedHeight(PreviewChoice::kHeight + 14);
        scroll->viewport()->setAutoFillBackground(false);
        scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; } QScrollBar:horizontal { height: 8px; margin: 2px 0 0 0; }"));
        bv->addWidget(makeLabel(label, 12, QFont::Medium, "3"));
        bv->addWidget(scroll);
    };
    QVector<int> others;
    for (int i : copies)
        if (lib.entries()[i].id != id) others << i;
    addRow("The same sheet is also on", others, true);
    addRow("Other versions with this title", lib.versionsOf(id), false);
    bv->addStretch(1);
    auto* scroller = new QScrollArea;
    scroller->setObjectName("previewScroll");
    showFocus(scroller);
    scroller->setWidget(content);
    scroller->setWidgetResizable(true);
    scroller->setFrameShape(QFrame::NoFrame);
    scroller->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroller->viewport()->setAutoFillBackground(false);
    scroller->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; }"));
    if (content->findChild<QWidget*>("previewMidi")) scroller->setMinimumHeight(std::clamp(dlg.maximumHeight() - 170, 240, 460));
    v->addWidget(scroller, 1);

    auto* actions = new QHBoxLayout;
    auto* close = new Button("Close", {}, Button::Ghost);
    QObject::connect(close, &QAbstractButton::clicked, &dlg, &QDialog::reject);
    actions->addWidget(close);
    if (!c.cardUrl.isEmpty()) {
        auto* trello = new Button("Open on Trello", "arrow-up-right", Button::Ghost);
        trello->setObjectName("openTrello");
        QObject::connect(trello, &QAbstractButton::clicked, &dlg, [url = c.cardUrl] { openUrl(url); });
        actions->addWidget(trello);
    }
    actions->addStretch();
    const bool fav = lib.isFavorite(id);
    auto* star = new Button(fav ? "Favorite" : "Add to favorites", fav ? "star-filled" : "star", Button::Ghost);
    star->setObjectName("previewFavorite");
    QObject::connect(star, &QAbstractButton::clicked, &dlg, [star, id] {
        auto& l = SheetLibrary::instance();
        l.setFavorite(id, !l.isFavorite(id));
        const bool on = l.isFavorite(id);
        star->setText(on ? "Favorite" : "Add to favorites");
        star->setIconName(on ? "star-filled" : "star");
    });
    actions->addWidget(star);
    if (c.format == Format::Text || c.format == Format::Problem) {
        auto* copy = new Button("Copy sheet", "copy", Button::Ghost);
        QObject::connect(copy, &QAbstractButton::clicked, &dlg, [sheet = c.extracted.sheet, title = c.title] { Library::copyNotation(sheet, title); });
        actions->addWidget(copy);
        const QString mine = lib.mySheetFor(id);
        auto* add = new Button(mine.isEmpty() ? "Add to my Sheets" : "Open in Sheets", mine.isEmpty() ? "plus" : "sheets", Button::Secondary);
        add->setObjectName("previewAdd");
        QObject::connect(add, &QAbstractButton::clicked, &dlg, [this, &dlg, id, mine] {
            const QString sheet = mine.isEmpty() ? addToMySheets(id) : mine;
            if (sheet.isEmpty()) return;
            dlg.accept();
            if (m_away && mine.isEmpty()) return;
            navigateTo("sheets");
            emit Bus::instance().openSheet(sheet);
        });
        actions->addWidget(add);
        if (c.format == Format::Text) {
            auto* play = new Button("Play now", "play", Button::Primary);
            play->setObjectName("previewPlay");
            QObject::connect(play, &QAbstractButton::clicked, &dlg, [this, &dlg, id] { if (playNow(id)) dlg.accept(); });
            actions->addWidget(play);
        } else {
            auto* fix = new Button("Fix in Sheets", "pen", Button::Primary);
            fix->setObjectName("previewFix");
            QObject::connect(fix, &QAbstractButton::clicked, &dlg, [this, &dlg, id] { if (fixInSheets(id)) dlg.accept(); });
            actions->addWidget(fix);
        }
    }
    if (!c.midi.isEmpty()) {
        auto* midi = new Button(c.midi.size() > 1 ? QStringLiteral("Import MIDI (%1 files)").arg(c.midi.size()) : QStringLiteral("Import MIDI"), "midi",
                                c.format == Format::Text ? Button::Secondary : Button::Primary);
        midi->setObjectName("previewImportMidi");
        midi->setToolTip("Get the card's MIDI file and open it in the MIDI Importer, with its tracks, key count and settings");
        QObject::connect(midi, &QAbstractButton::clicked, &dlg, [this, &dlg, id, count = int(c.midi.size()), midi] {
            if (count == 1) {
                dlg.accept();
                importMidi(id, 0);
                return;
            }
            Menu m(&dlg);
            const LibraryContent cc = SheetLibrary::instance().content(id);
            for (int i = 0; i < cc.midi.size(); ++i)
                m.add(QUrl::fromPercentEncoding(QUrl(cc.midi[i]).fileName().toUtf8()), "midi", {}, [this, &dlg, id, i] {
                    dlg.accept();
                    importMidi(id, i);
                });
            m.popupBelow(midi, true);
        });
        actions->addWidget(midi);
    }
    v->addLayout(actions);
    applyNativeTitleBar(&dlg);
    dlg.exec();
}
