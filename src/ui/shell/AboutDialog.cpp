#include "AboutDialog.h"
#include "HelpContent.h"
#include "ReadingPane.h"
#include "UpdateDialog.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "core/update/Updater.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QUrl>
#include <QVBoxLayout>

void AboutDialog::showFor(QWidget* parent, Section open) {
    AboutDialog d(open, parent ? parent->window() : nullptr);
    d.exec();
}

void AboutDialog::showToNewUser(QWidget* parent) {
    auto& prefs = Preferences::instance();
    if (prefs.onboarded()) return;
    prefs.setOnboarded(true);
    showFor(parent, About);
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
    auto* text = readingView("aboutText");
    QString html;
    html += QStringLiteral("<p>shhh plays piano sheets in piano games for you: it presses the keys a song needs, in time, as if you played "
                           "them. It plays a whole sheet by itself (Automatic), a note each time you press a key (Manual), or follows "
                           "you while you play (Natural). It turns MIDI files, printed music, recordings and keyboard videos into "
                           "sheets, and can send everything it plays to MIDI devices.</p>");
    html += QStringLiteral("<p>Everything happens on this PC: your sheets, recordings and settings stay here.</p>");
    html += QStringLiteral("<h3>Project</h3><p><a href=\"%1\">%1</a><br><span class=\"muted\">Releases, the source and its license (GNU GPL "
                           "v3). shhh is an independent project and isn't associated with any game or piano app.</span></p>")
                .arg(Updates::projectPage());
    html += QStringLiteral("<h3>Developer</h3><p>Made by <a href=\"https://github.com/woahwoahwoahwoahwoahwoah\">woahwoahwoahwoahwoahwoah</a>.</p>");
    html += QStringLiteral("<h3>Engines</h3><ul>"
                           "<li><b>Shhh Audio Engine</b>: the Audio Reader's piano transcription, compiled into shhh, built on Yujia "
                           "Yan's transcription model (MIT).</li>"
                           "<li><b>Shhh Video Engine</b>: the Synthesia Video Reader's key reading, compiled into shhh, based on "
                           "video2midi by svsd_val.</li>"
                           "<li><b>Smart Humanization</b>: the pedal and the velocity come from Machine Pianist by ArthurlotLi, trained on "
                           "the MAESTRO dataset, the random timing from MIDI Humanizer by vincerubinetti. Both run inside shhh and are used "
                           "with their authors' permission.</li></ul>");
    html += QStringLiteral("<h3>Built with</h3><ul>"
                           "<li><b>Qt 6</b> (%1): the interface · LGPL-3.0, linked dynamically</li>"
                           "<li><b>Audiveris</b>: the PDF Transcriber's music recognition, run as a program of its own · AGPL-3.0</li>"
                           "<li><b>Basic Pitch</b> (Spotify): the Audio Reader's Legacy engine · Apache-2.0</li>"
                           "<li><b>ONNX Runtime</b> (Microsoft): runs the Legacy engine's network · MIT</li>"
                           "<li><b>yt-dlp</b>: gets videos from YouTube links, run as a program of its own · Unlicense, its Windows build "
                           "GPL-3.0</li>"
                           "<li><b>FFmpeg</b> (build by gyan.dev): prepares those videos, run as a program of its own · GPL-3.0</li>"
                           "<li><b>Node.js</b>: runs LibreScore and the parts of yt-dlp that need JavaScript · MIT</li>"
                           "<li><b>Windows</b>' own media decoders, text recognition, web client and MIDI</li>"
                           "<li><b>loopMIDI</b>'s virtual MIDI driver (Tobias Erichsen): for virtual MIDI outputs, only when you've "
                           "installed it yourself. It isn't part of shhh</li></ul>")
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
    m_update->setTextFormat(Qt::PlainText);
    updates->addWidget(m_update, 1);
    m_check = new Button(QStringLiteral("Check for updates"), "refresh", Button::Secondary, true);
    m_check->setObjectName(QStringLiteral("aboutCheck"));
    connect(m_check, &QAbstractButton::clicked, this, [this] {
        if (Updater::instance().state() == Updater::State::None) Updater::instance().look(Updates::Ask::Now);
        else UpdateDialog::showFor(this);
    });
    connect(&Updater::instance(), &Updater::changed, this, &AboutDialog::showUpdate);
    updates->addWidget(m_check, 0, Qt::AlignTop);
    auto* github = new Button(QStringLiteral("GitHub"), "arrow-up-right", Button::Ghost, true);
    github->setObjectName(QStringLiteral("aboutGitHub"));
    github->setToolTip(Updates::projectPage());
    connect(github, &QAbstractButton::clicked, this, [] { QDesktopServices::openUrl(QUrl(Updates::projectPage())); });
    updates->addWidget(github, 0, Qt::AlignTop);
    v->addLayout(updates);
    v->addWidget(readingPane(text), 1);
    showUpdate();
    return page;
}

void AboutDialog::showUpdate() {
    const Updater& u = Updater::instance();
    m_update->setText(UpdateDialog::summary());
    m_check->setEnabled(!u.looking());
    m_check->setText(UpdateDialog::action());
    m_check->setIconName(u.state() == Updater::State::None ? "refresh" : "download");
    m_check->setToolTip(u.state() == Updater::State::None ? QStringLiteral("Asks GitHub for the latest release now") : QStringLiteral("What is new in it, and the way to install it"));
}

QWidget* AboutDialog::guidePage() {
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    m_search = new QLineEdit;
    m_search->setObjectName(QStringLiteral("helpSearch"));
    m_search->setAccessibleName(QStringLiteral("Search the guide"));
    m_search->setPlaceholderText(QStringLiteral("Search the guide: velocity, sustain, MIDI, loop…"));
    m_search->setClearButtonEnabled(true);
    v->addWidget(m_search);
    auto* row = new QHBoxLayout;
    row->setSpacing(12);
    m_categories = new QListWidget;
    m_categories->setObjectName(QStringLiteral("helpCategories"));
    m_categories->setAccessibleName(QStringLiteral("Topics"));
    m_categories->setFrameShape(QFrame::NoFrame);
    m_categories->setFixedWidth(196);
    m_categories->addItems(Guide::categories());
    m_categories->setCurrentRow(0);
    m_categories->setFocusPolicy(Qt::StrongFocus);
    row->addWidget(readingPane(m_categories, QMargins(8, 8, 8, 8)));
    m_guide = readingView("helpText");
    row->addWidget(readingPane(m_guide), 1);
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
            html += QStringLiteral("<p class=\"cat\">%1</p><h3>%2</h3>%3").arg(t.category.toHtmlEscaped(), t.title.toHtmlEscaped(), t.body);
    }
    m_guide->setHtml(html);
}

QWidget* AboutDialog::newsPage() {
    auto* text = readingView("whatsNewText");
    QString html;
    for (const Guide::Release& r : Guide::changelog()) {
        const bool running = r.version == QStringLiteral(SHHH_VERSION);
        html += QStringLiteral("<h2>shhh %1%2</h2><p class=\"muted\">%3</p>")
                    .arg(r.version.toHtmlEscaped(), running ? QStringLiteral(", the version you have") : QString(), r.title.toHtmlEscaped());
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
    return readingPane(text);
}
