#include "AboutDialog.h"
#include "HelpContent.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "ui/Glass.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QPainter>
#include <QPointer>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

namespace {
Updates::Result g_last;
bool g_checked = false;

QString css() {
    const Palette& t = Theme::p();
    return QStringLiteral("body { color: %1; font-size: 13px; } h2 { font-size: 17px; margin: 18px 0 4px 0; color: %2; } "
                          "h3 { font-size: 14px; margin: 14px 0 2px 0; color: %2; } p { margin: 4px 0 8px 0; } "
                          "li { margin: 2px 0; } .muted { color: %3; } .cat { color: %4; font-size: 11px; font-weight: 600; }")
        .arg(t.text2.name(), t.text.name(), t.text3.name(), t.accent.name());
}

QTextBrowser* textView(const char* name) {
    auto* v = new QTextBrowser;
    v->setObjectName(QString::fromLatin1(name));
    v->setFrameShape(QFrame::NoFrame);
    v->setOpenExternalLinks(true);
    v->setAttribute(Qt::WA_TranslucentBackground);
    v->viewport()->setAutoFillBackground(false);
    v->setStyleSheet(QStringLiteral("QTextBrowser { background: transparent; }"));
    v->document()->setDefaultStyleSheet(css());
    v->document()->setDocumentMargin(4);
    return v;
}

class Pane : public QWidget {
public:
    explicit Pane(QWidget* parent = nullptr) : QWidget(parent) {}
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        Glass::instance().paint(p, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, t.panel, t.border, Glass::Layer::Card);
    }
};

QWidget* inPane(QWidget* content, QMargins m = QMargins(18, 16, 18, 16)) {
    auto* pane = new Pane;
    auto* v = new QVBoxLayout(pane);
    v->setContentsMargins(m);
    v->addWidget(content);
    return pane;
}

QString releaseDate(const QDateTime& d) {
    return d.isValid() ? QLocale(QLocale::English, QLocale::UnitedStates).toString(d.toLocalTime().date(), QStringLiteral("MMMM d, yyyy")) : QString();
}
}

void AboutDialog::remember(const Updates::Result& r) {
    g_last = r;
    g_checked = true;
}

void AboutDialog::showFor(QWidget* parent, Section open) {
    AboutDialog d(open, parent ? parent->window() : nullptr);
    d.exec();
}

AboutDialog::AboutDialog(Section open, QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("About shhh"));
    setObjectName(QStringLiteral("aboutDialog"));
    applyNativeTitleBar(this);
    resize(820, 640);
    setMinimumSize(640, 480);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(12);
    auto* head = new QHBoxLayout;
    head->setSpacing(14);
    head->addWidget(new LogoMark(44), 0, Qt::AlignVCenter);
    auto* names = new QVBoxLayout;
    names->setSpacing(0);
    names->addWidget(makeLabel(QStringLiteral("shhh"), 24, QFont::DemiBold, "1", false, true));
    auto* version = makeLabel(QStringLiteral("Version %1 · virtual piano autoplayer for Windows").arg(QStringLiteral(SHHH_VERSION)), 12, QFont::Normal, "3");
    version->setObjectName(QStringLiteral("aboutVersion"));
    names->addWidget(version);
    head->addLayout(names, 1);
    v->addLayout(head);
    m_tabs = new TabBar({QStringLiteral("About"), QStringLiteral("How to Use"), QStringLiteral("What's New")}, int(open));
    m_tabs->setObjectName(QStringLiteral("aboutTabs"));
    v->addWidget(m_tabs);
    m_pages = new QStackedWidget;
    m_pages->setObjectName(QStringLiteral("aboutPages"));
    m_pages->addWidget(aboutPage());
    m_pages->addWidget(guidePage());
    m_pages->addWidget(newsPage());
    v->addWidget(m_pages, 1);
    connect(m_tabs, &TabBar::changed, this, [this](int i) { showSection(Section(i)); });
    auto* foot = new QHBoxLayout;
    foot->setSpacing(8);
    auto* tour = new Button(QStringLiteral("Get Started tour"), "play", Button::Ghost);
    tour->setObjectName(QStringLiteral("aboutTour"));
    tour->setToolTip(QStringLiteral("The short tour shhh opens with the first time"));
    connect(tour, &QAbstractButton::clicked, this, [this] {
        QWidget* host = parentWidget();
        accept();
        GetStartedDialog::showFor(host);
    });
    foot->addWidget(tour);
    foot->addStretch();
    auto* close = new Button(QStringLiteral("Close"), {}, Button::Secondary);
    close->setObjectName(QStringLiteral("aboutClose"));
    connect(close, &QAbstractButton::clicked, this, &QDialog::accept);
    foot->addWidget(close);
    v->addLayout(foot);
    showSection(open);
}

void AboutDialog::showSection(Section s) {
    m_tabs->setIndex(int(s), false);
    m_pages->setCurrentIndex(int(s));
    if (s == HowToUse && m_search) m_search->setFocus();
}

QWidget* AboutDialog::aboutPage() {
    auto* text = textView("aboutText");
    QString html;
    html += QStringLiteral("<p>shhh plays piano sheets in piano games for you — it presses the keys a song needs, in time, as if you played "
                           "them. It plays a whole sheet by itself (Automatic), a note each time you press a key (Manual), or follows "
                           "you while you play (Natural). It turns MIDI files, printed music, recordings and keyboard videos into "
                           "sheets, and can send everything it plays to MIDI devices.</p>");
    html += QStringLiteral("<p>Everything happens on this PC: your sheets, recordings and settings stay here.</p>");
    html += QStringLiteral("<h3>Project</h3><p><a href=\"%1\">%1</a><br><span class=\"muted\">Releases, the source and its license (GNU GPL "
                           "v3). shhh is an independent project and isn't associated with any game or piano app.</span></p>")
                .arg(Updates::projectPage());
    html += QStringLiteral("<h3>Developer</h3><p>Made by <a href=\"https://github.com/woahwoahwoahwoahwoahwoah\">woahwoahwoahwoahwoahwoah</a>.</p>");
    html += QStringLiteral("<h3>Engines</h3><ul>"
                           "<li><b>Shhh Audio Engine</b> — the Audio Reader's piano transcription, compiled into shhh; built on Yujia "
                           "Yan's transcription model (MIT).</li>"
                           "<li><b>Shhh Video Engine</b> — the Synthesia Video Reader's key reading, compiled into shhh; based on "
                           "video2midi by svsd_val.</li></ul>");
    html += QStringLiteral("<h3>Built with</h3><ul>"
                           "<li><b>Qt 6</b> (%1) — the interface · LGPL-3.0, linked dynamically</li>"
                           "<li><b>Audiveris</b> — the PDF Transcriber's music recognition, run as a program of its own · AGPL-3.0</li>"
                           "<li><b>Basic Pitch</b> (Spotify) — the Audio Reader's Legacy engine · Apache-2.0</li>"
                           "<li><b>ONNX Runtime</b> (Microsoft) — runs the Legacy engine's network · MIT</li>"
                           "<li><b>Windows</b>' own media decoders, text recognition, web client and MIDI</li>"
                           "<li><b>loopMIDI</b>'s virtual MIDI driver (Tobias Erichsen) — for virtual MIDI outputs, only when you've "
                           "installed it yourself; not part of shhh</li></ul>")
                .arg(QString::fromLatin1(qVersion()));
    html += QStringLiteral("<p class=\"muted\">Their license files come with the release, beside the parts they cover.</p>");
    text->setHtml(html);
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto* updates = new QHBoxLayout;
    updates->setSpacing(10);
    m_update = makeLabel({}, 12, QFont::Medium, "2", true);
    m_update->setObjectName(QStringLiteral("aboutUpdate"));
    m_update->setTextFormat(Qt::RichText);
    m_update->setOpenExternalLinks(true);
    updates->addWidget(m_update, 1);
    m_check = new Button(QStringLiteral("Check for updates"), "refresh", Button::Secondary, true);
    m_check->setObjectName(QStringLiteral("aboutCheck"));
    m_check->setToolTip(QStringLiteral("Asks GitHub for the latest release — only asks: nothing is downloaded"));
    connect(m_check, &QAbstractButton::clicked, this, [this] {
        m_check->setEnabled(false);
        m_update->setText(QStringLiteral("Asking GitHub…"));
        Updates::check(this, [this](const Updates::Result& r) {
            remember(r);
            m_check->setEnabled(true);
            showUpdate();
        });
    });
    updates->addWidget(m_check, 0, Qt::AlignTop);
    auto* github = new Button(QStringLiteral("GitHub"), "arrow-up-right", Button::Ghost, true);
    github->setObjectName(QStringLiteral("aboutGitHub"));
    github->setToolTip(Updates::projectPage());
    connect(github, &QAbstractButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(Updates::projectPage())); });
    updates->addWidget(github, 0, Qt::AlignTop);
    v->addLayout(updates);
    v->addWidget(inPane(text), 1);
    showUpdate();
    return page;
}

void AboutDialog::showUpdate() {
    if (!g_checked) {
        m_update->setText(QStringLiteral("shhh %1 — not checked for a newer release yet.").arg(QStringLiteral(SHHH_VERSION)));
        return;
    }
    const Updates::Result& r = g_last;
    switch (r.kind) {
    case Updates::Result::Newer:
        m_update->setText(QStringLiteral("<b>shhh %1 is out</b> (you have %2) — <a href=\"%3\">see the release</a>. Nothing is downloaded by itself.")
                              .arg(r.release.version.toHtmlEscaped(), QStringLiteral(SHHH_VERSION), r.release.url.toHtmlEscaped()));
        break;
    case Updates::Result::Current:
        m_update->setText(QStringLiteral("shhh %1 is the latest release.").arg(QStringLiteral(SHHH_VERSION)));
        break;
    case Updates::Result::NoRelease:
        m_update->setText(QStringLiteral("No release has been published on GitHub yet."));
        break;
    case Updates::Result::Failed:
        m_update->setText(QStringLiteral("Couldn't check for updates: %1.").arg(r.error.toHtmlEscaped()));
        break;
    }
}

QWidget* AboutDialog::guidePage() {
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("helpSearch"));
    m_search->setPlaceholderText(QStringLiteral("Search the guide — velocity, sustain, MIDI, loop…"));
    m_search->setClearButtonEnabled(true);
    v->addWidget(m_search);
    auto* row = new QHBoxLayout;
    row->setSpacing(12);
    m_categories = new QListWidget;
    m_categories->setObjectName(QStringLiteral("helpCategories"));
    m_categories->setFrameShape(QFrame::NoFrame);
    m_categories->setFixedWidth(196);
    m_categories->addItems(Guide::categories());
    m_categories->setCurrentRow(0);
    m_categories->setFocusPolicy(Qt::StrongFocus);
    row->addWidget(inPane(m_categories, QMargins(8, 8, 8, 8)));
    m_guide = textView("helpText");
    row->addWidget(inPane(m_guide), 1);
    v->addLayout(row, 1);
    connect(m_categories, &QListWidget::currentRowChanged, this, [this] {
        if (!m_search->text().trimmed().isEmpty()) m_search->clear();
        else showTopics();
    });
    connect(m_search, &QLineEdit::textChanged, this, &AboutDialog::showTopics);
    showTopics();
    return page;
}

void AboutDialog::showTopics() {
    const QString query = m_search->text().trimmed();
    QString html;
    if (query.isEmpty()) {
        const QString category = Guide::categories().value(std::max(0, m_categories->currentRow()));
        html += QStringLiteral("<h2>%1</h2>").arg(category.toHtmlEscaped());
        for (const Guide::Topic& t : Guide::topics())
            if (t.category == category) html += QStringLiteral("<h3>%1</h3>%2").arg(t.title.toHtmlEscaped(), t.body);
    } else {
        const QVector<Guide::Topic> found = Guide::search(query);
        html += QStringLiteral("<h2>%1 for “%2”</h2>")
                    .arg(found.isEmpty() ? QStringLiteral("Nothing") : QStringLiteral("%1 topic%2").arg(found.size()).arg(found.size() == 1 ? "" : "s"),
                         query.toHtmlEscaped());
        if (found.isEmpty()) html += QStringLiteral("<p class=\"muted\">Try other words, or choose a category on the left.</p>");
        for (const Guide::Topic& t : found)
            html += QStringLiteral("<p class=\"cat\">%1</p><h3>%2</h3>%3").arg(t.category.toUpper().toHtmlEscaped(), t.title.toHtmlEscaped(), t.body);
    }
    m_guide->setHtml(html);
}

QWidget* AboutDialog::newsPage() {
    auto* text = textView("whatsNewText");
    QString html;
    for (const Guide::Release& r : Guide::changelog()) {
        const bool running = r.version == QStringLiteral(SHHH_VERSION);
        html += QStringLiteral("<h2>shhh %1%2</h2><p class=\"muted\">%3</p>")
                    .arg(r.version.toHtmlEscaped(), running ? QStringLiteral(" — the version you have") : QString(), r.title.toHtmlEscaped());
        auto list = [&html](const QString& heading, const QStringList& items) {
            if (items.isEmpty()) return;
            html += QStringLiteral("<h3>%1</h3><ul>").arg(heading);
            for (const QString& i : items) html += QStringLiteral("<li>%1</li>").arg(i.toHtmlEscaped());
            html += QStringLiteral("</ul>");
        };
        list(QStringLiteral("New Features"), r.features);
        list(QStringLiteral("Improvements"), r.improvements);
        list(QStringLiteral("UI/UX Changes"), r.design);
        list(QStringLiteral("Bug Fixes"), r.fixes);
        list(QStringLiteral("Performance and Stability"), r.stability);
    }
    text->setHtml(html);
    return inPane(text);
}

namespace {
struct TourPage {
    const char* kicker;
    const char* title;
    const char* body;
};
const TourPage kTour[] = {
    {"Welcome", "shhh plays the piano for you",
     "shhh plays piano sheets in piano games — Roblox pianos and others that play a note for each key. It presses the keys a song "
     "needs, in time, as if you played them yourself. It can also follow along while you play, and turn MIDI files, printed music, "
     "recordings and videos into sheets."},
    {"The window", "Find your way around",
     "The sidebar on the left has every page; the bar at the top has search (Ctrl+K finds and runs anything), layouts, help and "
     "the Control Panel. Most of the time you'll be in the Autoplayer: the player on one side, the Session box on the other."},
    {"The pages", "What each part of shhh is for",
     "Dashboard — where you start. Play — the Autoplayer, the Visual Viewer, the Piano Visualizer and Note Configuration (how "
     "notes are timed). Library — the Sheet Library, your Sheets and Collections. Transcribe — four tools that make sheets out of "
     "files. Insights — history and statistics. Settings, at the bottom."},
    {"Your first sheet", "Load a sheet",
     "Pick a ready-made one in the Sheet Library, open one of yours in Sheets, or choose one in the Autoplayer. You can also paste "
     "a sheet with Edit sheet, import a .txt, .json or MIDI file, or drop a file on the window."},
    {"Manual playing", "One note at a time",
     "Choose Manual in the Autoplayer and press Start. Switch to your game: every press of = or - plays the next note — a key, a "
     "chord or a run. \\ pauses, ' goes back to the first note, ] to the note before."},
    {"Automatic playing", "The whole sheet by itself",
     "Choose Automatic and press Start: after a short countdown, switch to your game and shhh plays the whole sheet in time. "
     "Pressing a trigger key stops it; \\ pauses and resumes. If the game loses focus, it pauses rather than send notes elsewhere."},
    {"Settings", "Make it play your way",
     "The Session box beside the player holds what you change most — the playback profile and timing, speed and pitch, MIDI "
     "devices and velocity, presets, where the notes go. Note Configuration shapes the timing of each mode; Settings has the "
     "rest, including the keys that control playback."},
    {"Learning more", "Where to read more",
     "The Help menu (the question mark at the top right) has How to Use, a full guide you can search, What's New and About "
     "shhh, and this tour again. Every setting says what it does when you point at it."},
};
constexpr int kTourPages = int(sizeof(kTour) / sizeof(kTour[0]));
}

void GetStartedDialog::showFor(QWidget* parent) {
    static QPointer<GetStartedDialog> open;
    if (open) { open->raise(); open->activateWindow(); return; }
    auto* d = new GetStartedDialog(parent ? parent->window() : nullptr);
    d->setAttribute(Qt::WA_DeleteOnClose);
    open = d;
    d->show();
}

int GetStartedDialog::pageCount() const { return kTourPages; }

GetStartedDialog::GetStartedDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Get Started"));
    setObjectName(QStringLiteral("getStarted"));
    applyNativeTitleBar(this);
    setFixedSize(560, 400);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    auto* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(new LogoMark(32), 0, Qt::AlignVCenter);
    head->addWidget(makeLabel(QStringLiteral("Get Started with shhh"), 18, QFont::DemiBold, "1", false, true), 1);
    v->addLayout(head);
    auto* content = new QWidget;
    auto* c = new QVBoxLayout(content);
    c->setContentsMargins(0, 0, 0, 0);
    c->setSpacing(6);
    m_kicker = makeLabel({}, 11, QFont::DemiBold, "3");
    m_kicker->setObjectName(QStringLiteral("getStartedKicker"));
    c->addWidget(m_kicker);
    m_title = makeLabel({}, 20, QFont::DemiBold, "1", true, true);
    m_title->setObjectName(QStringLiteral("getStartedTitle"));
    c->addWidget(m_title);
    m_body = makeLabel({}, 13, QFont::Normal, "2", true);
    m_body->setObjectName(QStringLiteral("getStartedBody"));
    m_body->setTextFormat(Qt::PlainText);
    c->addWidget(m_body);
    c->addStretch(1);
    v->addWidget(inPane(content, QMargins(20, 18, 20, 18)), 1);
    auto* foot = new QHBoxLayout;
    foot->setSpacing(8);
    m_dots = makeLabel({}, 12, QFont::Medium, "3");
    m_dots->setObjectName(QStringLiteral("getStartedDots"));
    foot->addWidget(m_dots);
    foot->addStretch();
    auto* skip = new Button(QStringLiteral("Skip the tour"), {}, Button::Ghost);
    skip->setObjectName(QStringLiteral("getStartedSkip"));
    connect(skip, &QAbstractButton::clicked, this, &QDialog::reject);
    foot->addWidget(skip);
    m_back = new Button(QStringLiteral("Back"), "chevron-left", Button::Secondary);
    m_back->setObjectName(QStringLiteral("getStartedBack"));
    connect(m_back, &QAbstractButton::clicked, this, [this] { go(m_page - 1); });
    foot->addWidget(m_back);
    m_next = new Button(QStringLiteral("Next"), "chevron-right", Button::Primary);
    m_next->setObjectName(QStringLiteral("getStartedNext"));
    connect(m_next, &QAbstractButton::clicked, this, [this] {
        if (m_page + 1 < kTourPages) go(m_page + 1);
        else accept();
    });
    foot->addWidget(m_next);
    v->addLayout(foot);
    go(0);
}

void GetStartedDialog::go(int page) {
    m_page = std::clamp(page, 0, kTourPages - 1);
    const TourPage& p = kTour[m_page];
    m_kicker->setText(QString::fromUtf8(p.kicker).toUpper());
    m_title->setText(QString::fromUtf8(p.title));
    m_body->setText(QString::fromUtf8(p.body));
    QString dots;
    for (int i = 0; i < kTourPages; ++i) dots += i == m_page ? QStringLiteral("●") : QStringLiteral("○");
    m_dots->setText(QStringLiteral("%1   %2 of %3").arg(dots).arg(m_page + 1).arg(kTourPages));
    m_back->setEnabled(m_page > 0);
    const bool last = m_page + 1 == kTourPages;
    m_next->setText(last ? QStringLiteral("Start using shhh") : QStringLiteral("Next"));
    m_next->setIconName(last ? QStringLiteral("check") : QStringLiteral("chevron-right"));
}

void GetStartedDialog::done(int result) {
    Preferences::instance().setOnboarded(true);
    QDialog::done(result);
}

void UpdateDialog::showFor(QWidget* parent, const Updates::Release& r) {
    static QPointer<UpdateDialog> open;
    if (open) open->close();
    auto* d = new UpdateDialog(r, parent ? parent->window() : nullptr);
    d->setAttribute(Qt::WA_DeleteOnClose);
    open = d;
    d->show();
}

UpdateDialog::UpdateDialog(const Updates::Release& r, QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("A newer shhh is out"));
    setObjectName(QStringLiteral("updateDialog"));
    applyNativeTitleBar(this);
    resize(520, 420);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    auto* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(new LogoMark(32), 0, Qt::AlignVCenter);
    auto* names = new QVBoxLayout;
    names->setSpacing(0);
    auto* title = makeLabel(QStringLiteral("shhh %1 is out").arg(r.version), 18, QFont::DemiBold, "1", false, true);
    title->setObjectName(QStringLiteral("updateTitle"));
    names->addWidget(title);
    const QString date = releaseDate(r.published);
    names->addWidget(makeLabel(QStringLiteral("You have %1%2").arg(QStringLiteral(SHHH_VERSION), date.isEmpty() ? QString() : QStringLiteral(" · released %1").arg(date)),
                               12, QFont::Normal, "3"));
    head->addLayout(names, 1);
    v->addLayout(head);
    auto* notes = textView("updateNotes");
    notes->setMarkdown(r.notes.isEmpty() ? QStringLiteral("*%1 says nothing more about itself.*").arg(r.name) : r.notes);
    notes->document()->setDefaultStyleSheet(css());
    v->addWidget(inPane(notes), 1);
    v->addWidget(makeLabel(QStringLiteral("Nothing is downloaded or installed by itself: the release's page opens in your browser, and the rest is up to you."),
                           12, QFont::Normal, "3", true));
    auto* foot = new QHBoxLayout;
    foot->setSpacing(8);
    auto* skip = new Button(QStringLiteral("Skip this version"), {}, Button::Ghost);
    skip->setObjectName(QStringLiteral("updateSkip"));
    skip->setToolTip(QStringLiteral("Not reminded of %1 again (a later release is still shown)").arg(r.version));
    const QString version = r.version;
    connect(skip, &QAbstractButton::clicked, this, [this, version] {
        Preferences::instance().setSkippedUpdate(version);
        close();
    });
    foot->addWidget(skip);
    foot->addStretch();
    auto* later = new Button(QStringLiteral("Later"), {}, Button::Secondary);
    later->setObjectName(QStringLiteral("updateLater"));
    connect(later, &QAbstractButton::clicked, this, &QWidget::close);
    foot->addWidget(later);
    auto* view = new Button(QStringLiteral("View the release"), "arrow-up-right", Button::Primary);
    view->setObjectName(QStringLiteral("updateView"));
    const QString url = r.url;
    connect(view, &QAbstractButton::clicked, this, [this, url] {
        QDesktopServices::openUrl(QUrl(url));
        close();
    });
    foot->addWidget(view);
    v->addLayout(foot);
}
