#include "HumanizationPage.h"
#include "HumanizationSettings.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/humanize/Studio.h"
#include "ui/Glass.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/HumanizeSheet.h"
#include "ui/components/StartStopButton.h"
#include "ui/viewer/HumanizePicture.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QScrollBar>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using Humanize::Settings;
using Humanize::SettingsStore;
using Humanize::Stage;
using Humanize::Studio;

namespace {
constexpr int kBeside = 740;

QString lengthText(qint64 us) {
    const qint64 s = (us + 500000) / 1000000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString startText(const Settings& s) {
    QStringList parts;
    if (s.pedal.on) parts << QStringLiteral("pedal");
    if (s.velocity.on) parts << QStringLiteral("velocity");
    if (s.random.any()) parts << QStringLiteral("randomization");
    if (parts.isEmpty()) return QStringLiteral("Everything is turned off");
    QString text = parts.join(QStringLiteral(", "));
    text[0] = text[0].toUpper();
    return text;
}

QString summaryText(const Humanize::Changes& c, const QStringList& parts) {
    QStringList all;
    if (c.moved > 0)
        all << QStringLiteral("%1 of %2 notes moved, by %3 ms on average and %4 ms at most").arg(c.moved).arg(c.notes).arg(qRound(c.averageMoveMs)).arg(qRound(c.largestMoveMs));
    if (c.longer + c.shorter > 0 && c.moved == 0) all << QStringLiteral("%1 notes last longer, %2 shorter").arg(c.longer).arg(c.shorter);
    if (parts.contains(QLatin1String("velocity"))) all << QStringLiteral("Velocity from %1 to %2").arg(c.softest).arg(c.loudest);
    if (parts.contains(QLatin1String("pedal"))) all << (c.presses == 1 ? QStringLiteral("Pedal pressed once") : c.presses == 0 ? QStringLiteral("Pedal never pressed") : QStringLiteral("Pedal pressed %1 times").arg(c.presses));
    return all.isEmpty() ? QString() : all.join(QStringLiteral(". ")) + QLatin1Char('.');
}
}

class HumanizationPage::Frame : public Card {
public:
    Frame() : Card(QMargins(1, 1, 1, 1), false, 0) { setObjectName("humanizationPicture"); }
protected:
    void paintEvent(QPaintEvent* e) override {
        const Palette& t = Theme::p();
        if (!t.dark || Glass::instance().active()) { Card::paintEvent(e); return; }
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Card, mix(t.sheet, Qt::black, 0.6), t.border);
    }
};

class HumanizationPage::Legend : public QWidget {
public:
    Legend() {
        const QFontMetrics fm(uiFont(12));
        setFixedSize(2 * (kSwatch + 6) + fm.horizontalAdvance(kBefore) + fm.horizontalAdvance(kAfter) + 16, 26);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        p.setFont(uiFont(12));
        const QFontMetrics fm(p.font());
        double x = 0;
        for (const QString& word : {kBefore, kAfter}) {
            const QRectF box(x + 0.5, height() / 2.0 - 3.5, kSwatch - 1, 7);
            const bool before = word == kBefore;
            p.setBrush(before ? QBrush(Qt::NoBrush) : QBrush(withAlpha(t.text, 0.85)));
            p.setPen(before ? QPen(withAlpha(t.text, 0.62), 1) : QPen(Qt::NoPen));
            p.drawRoundedRect(box, 2, 2);
            p.setPen(t.text2);
            p.drawText(QRectF(x + kSwatch + 6, 0, 200, height()), Qt::AlignLeft | Qt::AlignVCenter, word);
            x += kSwatch + 6 + fm.horizontalAdvance(word) + 16;
        }
    }
private:
    static constexpr int kSwatch = 18;
    inline static const QString kBefore = QStringLiteral("Original"), kAfter = QStringLiteral("Humanized");
};

class HumanizationPage::State : public QWidget {
public:
    State() {
        setObjectName("humanizationState");
        setFixedHeight(22);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    void say(const QString& brief, const QString& whole, bool good) {
        if (brief == m_brief && whole == m_whole && good == m_good) return;
        m_brief = brief;
        m_whole = whole;
        m_good = good;
        setAccessibleName(whole);
        setToolTip(whole);
        updateGeometry();
        update();
    }
    QSize sizeHint() const override { return {wide(m_whole), 22}; }
    QSize minimumSizeHint() const override { return {wide(m_brief), 22}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        p.setPen(Qt::NoPen);
        p.setBrush(m_good ? t.success : t.text3);
        p.drawEllipse(QPointF(4, height() / 2.0 + 0.5), 3.5, 3.5);
        p.setFont(uiFont(13));
        p.setPen(t.text2);
        p.drawText(QRectF(kDot, 0, width() - kDot, height()), Qt::AlignLeft | Qt::AlignVCenter, width() >= wide(m_whole) ? m_whole : m_brief);
    }
private:
    static constexpr int kDot = 16;
    static int wide(const QString& text) { return kDot + QFontMetrics(uiFont(13)).horizontalAdvance(text) + 2; }
    QString m_brief, m_whole;
    bool m_good = false;
};

class HumanizationPage::StageBar : public QWidget {
public:
    StageBar() {
        setObjectName("humanizeStages");
        setFixedHeight(44);
        setMinimumWidth(120);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_tween = new Tween(this, [this](double v) { m_shown = v; update(); }, 90);
    }
    void show(const QVector<Stage>& all, Stage now, double part) {
        m_all = all;
        m_now = std::max(0, int(all.indexOf(now)));
        m_part = part;
        setAccessibleName(text());
        const double to = m_now + std::clamp(part, 0.0, 1.0);
        if (to < m_shown || m_shown < m_now) { m_tween->stop(); m_shown = std::min<double>(to, m_now); }
        m_tween->to(m_shown, to);
        update();
    }
    void start() { m_tween->stop(); m_shown = 0; }
    QString text() const {
        const QString name = Humanize::stageName(m_all.value(m_now, Stage::Preparing));
        return m_part > 0 ? QStringLiteral("%1, %2%").arg(name).arg(int(std::floor(m_part * 100))) : name;
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(0, 4, width(), 20), Qt::AlignLeft | Qt::AlignVCenter, QFontMetrics(p.font()).elidedText(text(), Qt::ElideRight, width()));
        const int count = std::max(1, int(m_all.size()));
        constexpr double gap = 4;
        const double wide = (std::min(width(), 420) - gap * (count - 1)) / double(count);
        p.setPen(Qt::NoPen);
        for (int i = 0; i < count; ++i) {
            const QRectF r(i * (wide + gap), 31, wide, 4);
            p.setBrush(withAlpha(t.text, i == m_now ? 0.26 : 0.12));
            p.drawRoundedRect(r, 2, 2);
            const double full = std::clamp(m_shown - i, 0.0, 1.0);
            if (full <= 0) continue;
            p.setBrush(t.accent);
            p.drawRoundedRect(QRectF(r.left(), r.top(), std::max(4.0, r.width() * full), r.height()), 2, 2);
        }
    }
private:
    QVector<Stage> m_all;
    int m_now = 0;
    double m_part = -1, m_shown = 0;
    Tween* m_tween;
};

HumanizationPage::HumanizationPage()
    : Page("humanization", "Smart Humanization", "Makes a sheet sound as if a person played it.", 1500) {
    setProperty("deepBoxes", true);
    setTight();
    auto& store = SettingsStore::instance();
    m_level = new SegmentedControl({"Basic", "Advanced", "Expert"}, int(store.level()));
    m_level->setObjectName("humanizationLevel");
    m_level->setAccessibleName("How many settings to show");
    m_level->setToolTip("How many settings to show: Basic for the essentials, Advanced and Expert for everything else. Switching never changes a setting.");
    connect(m_level, &SegmentedControl::changed, this, [](int i) { SettingsStore::instance().setLevel(SettingsStore::Level(i)); });
    header()->add(m_level);

    auto* work = new QWidget;
    work->setObjectName("humanizationColumns");
    m_columns = new QHBoxLayout(work);
    m_columns->setContentsMargins(0, 0, 0, 0);
    m_columns->setSpacing(24);
    auto* left = new QWidget;
    auto* v = new QVBoxLayout(left);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    v->addWidget(buildSheetLine());
    v->addWidget(buildPicture(), 1);
    m_summary = makeLabel({}, 12, QFont::Normal, "2", true);
    m_summary->setObjectName("humanizationSummary");
    v->addWidget(m_summary);
    v->addWidget(buildActions());
    m_columns->addWidget(left, 1);

    m_line = new Divider(true);
    m_columns->addWidget(m_line);
    m_settings = new HumanizationSettings;
    m_scroll = new SteadyScroll;
    m_scroll->setObjectName("humanizationScroll");
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Ignored);
    m_scroll->setWidget(m_settings);
    m_settings->setAutoFillBackground(false);
    m_settings->setContentsMargins(0, 0, 14, 0);
    new OverlayScrollBar(m_scroll);
    m_columns->addWidget(m_scroll);
    body()->addWidget(work, 1);

    auto& studio = Studio::instance();
    connect(&studio, &Studio::sheetChanged, this, [this] {
        m_stale = true;
        if (isVisible()) reload();
    });
    connect(&studio, &Studio::changed, this, [this] { if (isVisible()) refresh(); });
    arrange();
}

QWidget* HumanizationPage::buildSheetLine() {
    auto* line = new QWidget;
    auto* h = new QHBoxLayout(line);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(14);
    m_name = new ElidedLabel;
    m_name->setObjectName("humanizationSheet");
    m_name->setElideMode(Qt::ElideRight);
    m_name->setFont(uiFont(15, QFont::DemiBold));
    m_name->setMinimumWidth(60);
    m_size = makeLabel({}, 13, QFont::Normal, "2");
    m_state = new State;
    h->addWidget(m_name, 1000);
    h->addWidget(m_size);
    h->addWidget(m_state);
    h->addStretch(1);
    return line;
}

QWidget* HumanizationPage::buildPicture() {
    auto* card = new Frame;
    m_tools = new QWidget;
    auto* tools = new QHBoxLayout(m_tools);
    tools->setContentsMargins(10, 8, 8, 2);
    tools->setSpacing(4);
    m_shows = new SegmentedControl({"Original", "Humanized", "Compare"}, 2);
    m_shows->setObjectName("humanizationShows");
    m_shows->setAccessibleName("What the picture shows");
    m_shows->setBare(true);
    m_legend = new Legend;
    m_less = new IconButton("minus", "Zoom out (Ctrl and the mouse wheel)", 26, 14);
    m_more = new IconButton("plus", "Zoom in (Ctrl and the mouse wheel)", 26, 14);
    m_all = new IconButton("fit", "Show the whole sheet", 26, 14);
    m_less->setObjectName("humanizationZoomOut");
    m_more->setObjectName("humanizationZoomIn");
    m_all->setObjectName("humanizationZoomAll");
    tools->addWidget(m_shows);
    tools->addStretch(1);
    tools->addWidget(m_legend);
    for (IconButton* b : {m_less, m_more, m_all}) tools->addWidget(b);
    card->body()->addWidget(m_tools);

    m_picture = new HumanizePicture;
    card->body()->addWidget(m_picture, 1);
    const int shows = std::clamp(Paths::settings().value("humanization/shows", 2).toInt(), 0, 2);
    m_shows->setIndex(shows, false);
    m_picture->setShows(HumanizePicture::Shows(shows), false);
    connect(m_shows, &SegmentedControl::changed, this, [this](int i) {
        m_picture->setShows(HumanizePicture::Shows(i));
        Paths::settings().setValue("humanization/shows", i);
        refresh();
    });
    connect(m_less, &QAbstractButton::clicked, m_picture, [this] { m_picture->zoomBy(0.7); });
    connect(m_more, &QAbstractButton::clicked, m_picture, [this] { m_picture->zoomBy(1 / 0.7); });
    connect(m_all, &QAbstractButton::clicked, m_picture, [this] { m_picture->allShown() ? m_picture->setZoom(110, 58) : m_picture->showAll(); });
    connect(m_picture, &HumanizePicture::viewChanged, this, &HumanizationPage::refreshZoom);

    auto* sheets = new Button("Open Sheets", "sheets", Button::Secondary, true);
    connect(sheets, &QAbstractButton::clicked, this, [] { navigateTo("sheets"); });
    auto* library = new Button("Sheet Library", "library", Button::Secondary, true);
    connect(library, &QAbstractButton::clicked, this, [] { navigateTo("library"); });
    m_nothing = new EmptyState("wand", "No sheet loaded", "Load a sheet first. Its notes show up here, and Start Humanization changes how it's played.", {sheets, library});
    m_nothing->setObjectName("humanizationNothing");
    card->body()->addWidget(m_nothing, 1);
    return card;
}

QWidget* HumanizationPage::buildActions() {
    auto* line = new ResponsiveRow(600, 14);
    auto* now = new QWidget;
    auto* h = new QHBoxLayout(now);
    h->setContentsMargins(0, 2, 0, 0);
    h->setSpacing(14);
    m_start = new StartStopButton;
    m_start->setObjectName("startHumanization");
    m_start->setFixedWidth(232);
    m_start->setMark("wand");
    m_start->setWords(QStringLiteral("Start Humanization"), QStringLiteral("Stop"));
    m_start->setActiveCaption(QStringLiteral("The sheet stays as it was"));
    connect(m_start, &QAbstractButton::clicked, this, &HumanizationPage::start);
    m_back = new Button("Back to the original", "undo", Button::Ghost, true);
    m_back->setObjectName("humanizationBack");
    connect(m_back, &QAbstractButton::clicked, this, [] {
        QString why;
        if (Studio::instance().restore(&why)) toast(QStringLiteral("The sheet is back to its original"), "undo");
        else notifyError(why);
    });
    m_stages = new StageBar;
    m_why = makeLabel({}, 12, QFont::Normal, "2", true);
    m_why->setObjectName("humanizationWhy");
    h->addWidget(m_start);
    h->addWidget(m_back);
    h->addWidget(m_stages, 1);
    h->addWidget(m_why, 1);
    h->addStretch(0);
    line->box()->addWidget(now, 1);
    auto* every = new QWidget;
    auto* e = new QHBoxLayout(every);
    e->setContentsMargins(0, 2, 0, 0);
    e->setSpacing(20);
    auto* words = new QVBoxLayout;
    words->setSpacing(1);
    words->addWidget(makeLabel(HumanizeEvery::title(), 14, QFont::DemiBold, "1"));
    m_everyText = makeLabel(HumanizeEvery::text(), 12, QFont::Normal, "2");
    words->addWidget(m_everyText);
    e->addLayout(words);
    every->setToolTip(HumanizeEvery::tip());
    e->addWidget(new HumanizeEvery("humanizeEvery"), 0, Qt::AlignVCenter);
    line->addSide(every);
    return line;
}

void HumanizationPage::start() {
    auto& studio = Studio::instance();
    if (studio.running()) { studio.cancel(); return; }
    m_stages->start();
    QString why;
    if (!studio.start(&why)) notifyError(why);
}

void HumanizationPage::activated() {
    if (m_stale) reload();
    refresh();
}

void HumanizationPage::reload() {
    m_stale = false;
    const auto& studio = Studio::instance();
    const Humanize::Score &before = studio.original(), &after = studio.current();
    const bool same = after.text == m_shownText;
    m_shownText = after.text;
    m_picture->setMusic(before, after, studio.humanized(), same);
    refresh();
}

void HumanizationPage::refresh() {
    const auto& studio = Studio::instance();
    const auto& ap = Autoplayer::instance();
    const Settings& settings = SettingsStore::instance().now();
    const bool loaded = studio.loaded(), running = studio.running(), humanized = loaded && studio.humanized();
    m_level->setIndex(int(SettingsStore::instance().level()), false);
    const QString name = loaded ? ap.sheetName() : QString();
    if (m_name->text() != name) {
        m_name->setFullText(name);
        m_name->setMaximumWidth(QFontMetrics(m_name->font()).horizontalAdvance(name) + 4);
    }
    m_name->setVisible(loaded);
    m_size->setVisible(loaded);
    m_state->setVisible(loaded);
    m_picture->setVisible(loaded);
    m_tools->setVisible(loaded);
    m_nothing->setVisible(!loaded);
    if (loaded) {
        const int notes = int(studio.current().notes.size());
        m_size->setText(QStringLiteral("%1 note%2, %3").arg(notes).arg(notes == 1 ? "" : "s", lengthText(studio.current().length())));
        if (humanized) m_state->say(QStringLiteral("Humanized"), QStringLiteral("Humanized: %1").arg(studio.parts().join(QStringLiteral(", "))), true);
        else m_state->say(QStringLiteral("Original"), studio.statusText(), false);
    }
    if (const QString text = HumanizeEvery::text(); m_everyText->text() != text) m_everyText->setText(text);
    m_shows->setVisible(humanized);
    m_legend->setVisible(humanized && m_shows->index() == 2);
    const QString summary = humanized ? summaryText(studio.changes(), studio.parts()) : QString();
    m_summary->setText(summary);
    m_summary->setVisible(!summary.isEmpty());

    QString why;
    const bool can = studio.canStart(&why);
    m_start->setActive(running);
    m_start->setEnabled(running || can);
    m_start->setCaption(studio.upToDate() ? QStringLiteral("Already uses these settings") : startText(settings));
    m_start->setToolTip(running ? QStringLiteral("Stop. The sheet stays as it was") : can ? QStringLiteral("Changes how this sheet is played. Its original is kept, so you can always go back") : why);
    m_back->setVisible(humanized && !running);
    m_back->setToolTip(QStringLiteral("Undoes the humanization. The sheet plays exactly as before"));
    m_stages->setVisible(running);
    if (running) m_stages->show(studio.stages(), studio.stage(), studio.progress());
    m_why->setVisible(!running && !can && loaded);
    m_why->setText(why);
    refreshZoom();
}

void HumanizationPage::refreshZoom() {
    const bool all = m_picture->allShown();
    m_less->setEnabled(!all);
    m_more->setEnabled(m_picture->zoom() < 2399);
    m_all->setToolTip(all ? QStringLiteral("Back to a closer look") : QStringLiteral("Show the whole sheet"));
}

void HumanizationPage::resizeEvent(QResizeEvent* e) {
    Page::resizeEvent(e);
    arrange();
}

void HumanizationPage::arrange() {
    const int room = std::min(viewport()->width(), 1500 + 80) - 80;
    const bool beside = room >= kBeside;
    if (beside) m_scroll->setFixedWidth(std::clamp(int(room * 0.29), 286, 360));
    if (beside == m_beside) return;
    m_beside = beside;
    m_line->setVisible(beside);
    if (beside) {
        m_columns->removeWidget(m_settings);
        m_scroll->setWidget(m_settings);
        m_settings->setContentsMargins(0, 0, 14, 0);
        m_scroll->show();
        m_columns->setDirection(QBoxLayout::LeftToRight);
    } else {
        m_scroll->takeWidget();
        m_scroll->hide();
        m_columns->setDirection(QBoxLayout::TopToBottom);
        m_columns->addWidget(m_settings);
        m_settings->setContentsMargins(0, 6, 0, 0);
    }
    m_settings->show();
    m_picture->setMinimumHeight(beside ? 160 : 280);
}
