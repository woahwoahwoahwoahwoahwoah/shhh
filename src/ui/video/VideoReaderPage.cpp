#include "VideoReaderPage.h"
#include "KeyboardView.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/audio/Analysis.h"
#include "core/audio/AudioStore.h"
#include "core/audio/Decoder.h"
#include "core/audio/Listen.h"
#include "core/audio/Playback.h"
#include "core/video/Fusion.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/audio/AudioRoll.h"
#include "ui/audio/EngineChoice.h"
#include "ui/audio/YouTubeRow.h"
#include "ui/components/Access.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QShortcut>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using namespace Audio;
using TranscribeUi::label;
using Video::Keyboard;

namespace {
QStringList whiteNames() {
    QStringList names;
    for (int m = 0; m <= 127; ++m) if (!Video::isBlack(m)) names << noteName(m);
    return names;
}
int whiteOf(const QString& name) {
    for (int m = 0; m <= 127; ++m) if (!Video::isBlack(m) && noteName(m) == name) return m;
    return -1;
}
QString moment(double s) {
    s = std::max(0.0, s);
    const int tenths = int(std::floor(s * 10 + 1e-6));
    return QStringLiteral("%1:%2.%3").arg(tenths / 600).arg((tenths / 10) % 60, 2, 10, QLatin1Char('0')).arg(tenths % 10);
}

class Swatch : public QWidget {
public:
    Swatch(const QVector<QRgb>& white, const QVector<QRgb>& black, bool on) : m_white(white), m_black(black), m_on(on) {
        setFixedSize(44, 24);
        setToolTip(QStringLiteral("On white keys (left) and on black keys (right)"));
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(m_on ? 1 : 0.35);
        const auto half = [&](const QVector<QRgb>& colors, const QRectF& r) {
            for (int i = 0; i < colors.size(); ++i) {
                QRectF part(r.left(), r.top() + r.height() * i / colors.size(), r.width(), r.height() / colors.size());
                p.fillRect(part, QColor(colors[i]));
            }
        };
        QPainterPath path;
        path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Paper, Corner::Paper);
        p.setClipPath(path);
        half(m_white, QRectF(0, 0, 22, 24));
        half(m_black, QRectF(22, 0, 22, 24));
        p.setClipping(false);
        p.setPen(QPen(Theme::p().borderStrong, 1));
        p.drawPath(path);
    }
private:
    QVector<QRgb> m_white, m_black;
    bool m_on;
};
}

ScrubBar::ScrubBar(QWidget* parent) : QWidget(parent) {
    setFixedHeight(28);
    setMinimumWidth(120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    showFocus(this, 6);
    setCursor(Qt::PointingHandCursor);
    setAccessibleName(QStringLiteral("Where in the video"));
}
void ScrubBar::setLength(double s) { m_length = std::max(0.0, s); update(); }
void ScrubBar::setPosition(double s) { if (m_drag) return; m_at = std::clamp(s, 0.0, std::max(0.0, m_length)); update(); }
void ScrubBar::setPart(double from, double to) { m_from = from; m_to = to; update(); }
double ScrubBar::xOf(double s) const { return 8 + (m_length > 0 ? std::clamp(s / m_length, 0.0, 1.0) : 0) * (width() - 16); }
double ScrubBar::at(double x) const { return std::clamp((x - 8) / std::max(1, width() - 16), 0.0, 1.0) * m_length; }

void ScrubBar::paintEvent(QPaintEvent*) {
    const Palette& t = Theme::p();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const double y = height() / 2.0;
    p.setBrush(t.borderStrong);
    p.drawRoundedRect(QRectF(8, y - 2, width() - 16, 4), 2, 2);
    QColor part = t.accent;
    part.setAlpha(80);
    const double a = xOf(m_from), b = m_to > 0 ? xOf(m_to) : width() - 8.0;
    p.setBrush(part);
    p.drawRoundedRect(QRectF(a, y - 2, std::max(0.0, b - a), 4), 2, 2);
    p.setBrush(t.accent);
    const double x = xOf(m_at);
    p.drawRoundedRect(QRectF(std::min(a, x), y - 2, std::max(0.0, x - std::min(a, x)), 4), 2, 2);
    if (m_from > 0 || m_to > 0)
        for (double s : {m_from, m_to}) if (s > 0) p.drawRoundedRect(QRectF(xOf(s) - 1, y - 7, 2, 14), 1, 1);
    p.setPen(QPen(t.sheet, 2));
    p.drawEllipse(QPointF(x, y), hasFocus() || m_drag || m_hover >= 0 ? 7 : 6, hasFocus() || m_drag || m_hover >= 0 ? 7 : 6);
}
void ScrubBar::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || m_length <= 0) return;
    m_drag = true;
    m_at = at(e->position().x());
    update();
    emit sought(m_at);
}
void ScrubBar::mouseMoveEvent(QMouseEvent* e) {
    m_hover = at(e->position().x());
    if (m_drag) { m_at = m_hover; emit sought(m_at); }
    else if (m_length > 0) showTip(this, e->globalPosition().toPoint(), moment(m_hover));
    update();
}
void ScrubBar::mouseReleaseEvent(QMouseEvent*) { m_drag = false; update(); }
void ScrubBar::leaveEvent(QEvent*) { m_hover = -1; update(); }
void ScrubBar::keyPressEvent(QKeyEvent* e) {
    const double by = e->modifiers() & Qt::ShiftModifier ? 10 : 1;
    double to = m_at;
    if (e->key() == Qt::Key_Left) to -= by;
    else if (e->key() == Qt::Key_Right) to += by;
    else if (e->key() == Qt::Key_Home) to = 0;
    else if (e->key() == Qt::Key_End) to = m_length;
    else { QWidget::keyPressEvent(e); return; }
    m_at = std::clamp(to, 0.0, m_length);
    update();
    emit sought(m_at);
}

VideoReaderPage::VideoReaderPage()
    : ReaderPage({QStringLiteral("video"), QStringLiteral("Synthesia Video Reader"),
                  QStringLiteral("A video of a piano keyboard lighting up, read key by key into MIDI and a shhh sheet. Everything is seen and heard on this computer."),
                  QStringLiteral("video"), QStringLiteral("videoReader"), QStringLiteral("film"), QStringLiteral("video"), true, Store::video()}) {
    build();
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        for (Playback* p : {m_sound, m_playback}) p->close();
        for (Video::Viewer* v : {m_viewer, m_besideViewer}) v->close();
        letGo(m_path);
        letGo(record().sourcePath);
    });
}

VideoReaderPage::~VideoReaderPage() { if (m_sound) m_sound->close(); }

void VideoReaderPage::hideEvent(QHideEvent* e) {
    if (m_sound) m_sound->pause();
    ReaderPage::hideEvent(e);
}

QWidget* VideoReaderPage::buildStart() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);
    auto* zone = new TranscribeUi::DropZone;
    m_dropZone = zone;
    {
        auto* z = new QVBoxLayout(zone);
        z->setContentsMargins(24, 28, 24, 24);
        z->setSpacing(8);
        z->addStretch(1);
        z->addWidget(new IconTile("film", 52, 26), 0, Qt::AlignHCenter);
        z->addSpacing(4);
        auto* t = label(QStringLiteral("Drop a piano video here"), 17, QFont::DemiBold);
        t->setAlignment(Qt::AlignCenter);
        z->addWidget(t);
        auto* s = label(QStringLiteral("Synthesia and videos like it: a keyboard whose keys light up as they're played. shhh finds the keyboard, "
                                       "shows you where it looks at each key, and reads every note: which key, when it's struck and let go, "
                                       "and by which hand. Its sound can be listened to as well, and the surest of both is kept."),
                        12, QFont::Normal, "2", true);
        s->setAlignment(Qt::AlignCenter);
        s->setMaximumWidth(660);
        s->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        auto* line = new QHBoxLayout;
        line->addStretch(1);
        line->addWidget(s, 100);
        line->addStretch(1);
        z->addLayout(line);
        z->addSpacing(6);
        m_choose = new Button(QStringLiteral("Choose a video…"), "upload", Button::Primary);
        m_choose->setObjectName("videoChoose");
        connect(m_choose, &QAbstractButton::clicked, this, &VideoReaderPage::chooseFile);
        z->addWidget(m_choose, 0, Qt::AlignHCenter);
        auto* formats = label(QStringLiteral("MP4, MOV, MKV, WebM, AVI, WMV: whatever Windows can play"), 11, QFont::Normal, "3", true);
        formats->setAlignment(Qt::AlignCenter);
        z->addSpacing(4);
        z->addWidget(formats);
        z->addStretch(1);
        z->addSpacing(6);
        z->addWidget(new Divider);
        z->addSpacing(8);
        m_linkRow = new YouTubeRow(QStringLiteral("video"), QStringLiteral("Open"), QStringLiteral("film"),
                                   QStringLiteral("Downloads the video and opens it like a file"));
        connect(m_linkRow, &YouTubeRow::asked, this, [this](const QString& link) { if (QString err; !startLink(link, &err)) notifyError(err); });
        auto* narrow = new QHBoxLayout;
        narrow->addStretch(1);
        m_linkRow->setMaximumWidth(620);
        m_linkRow->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        narrow->addWidget(m_linkRow, 100);
        narrow->addStretch(1);
        z->addLayout(narrow);
    }
    v->addWidget(zone);

    m_engines = new EngineChoice(QStringLiteral("video"), true, m_settings.engine);
    connect(m_engines, &EngineChoice::changed, this, [this](Engine e) {
        m_settings.engine = e;
        m_settings.save();
        refreshReady();
        refreshSetup();
    });
    connect(m_engines, &EngineChoice::readAgain, this, [this] { if (QString err; !readAgain(&err)) notifyError(err); });
    m_head = m_engines;
    m_headSlot = new QVBoxLayout;
    m_headSlot->setContentsMargins(0, 0, 0, 0);
    m_headSlot->addWidget(m_engines);
    v->addLayout(m_headSlot);

    m_settingsBox = buildSettings();
    m_startSlot = new QVBoxLayout;
    m_startSlot->setContentsMargins(0, 0, 0, 0);
    m_startSlot->addWidget(m_settingsBox);
    v->addLayout(m_startSlot);
    v->addWidget(buildHistory());
    v->addStretch(1);
    return w;
}

void VideoReaderPage::addFinding(QVBoxLayout* v) {
    auto save = [this] { m_settings.save(); };
    auto* find = new ::Panel("eye", QStringLiteral("Finding notes"), QStringLiteral("When a key counts as lit, and which notes are kept"));
    find->setObjectName("videoFinding");
    {
        auto* detection = new Slider(0, 100, m_settings.detection, 10);
        detection->setObjectName("videoDetection");
        detection->setDefaultValue(50);
        detection->setRangeLabels(QStringLiteral("Only in its full color"), QStringLiteral("Faintly lit too"));
        connect(detection, &Slider::valueChanged, this, [this](int v) { m_settings.detection = v; });
        connect(detection, &Slider::committed, this, save);
        find->body()->addWidget(new ControlRow(QStringLiteral("Key color"), QStringLiteral("How close to its color a key must be to count as lit"), detection,
            Help{QStringLiteral("Keys light up in a color of their own. Compression, fades and glows change it a little."),
                 QStringLiteral("Lower: only keys clearly in that color. For videos with glows that spill over to other keys."),
                 QStringLiteral("Higher: keys lit faintly or fading too. For pale colors."),
                 QStringLiteral("Applies when the video is read (or read again with Adjust keyboard).")}));
        auto* shortest = new NumberField(10, 1000, m_settings.shortestSureMs, QStringLiteral(" ms"), 10);
        shortest->setObjectName("videoShortest");
        connect(shortest, &NumberField::valueChanged, this, [this, save](int v) { m_settings.shortestSureMs = v; save(); });
        find->body()->addWidget(new ControlRow(QStringLiteral("Shortest note"), QStringLiteral("Keys lit a shorter time are left out (how many is said)"), shortest,
            Help{QStringLiteral("One picture of a video lasts 17 to 40 ms, so nothing shorter can be seen."), {}, QStringLiteral("Higher: flickers are left out, and the fastest notes with them."),
                 QStringLiteral("20 ms keeps everything seen.")}));
        QStringList names;
        for (int m = kLowestMidi; m <= kHighestMidi; ++m) names << noteName(m);
        auto* lowest = new Dropdown(names, noteName(m_settings.lowest));
        auto* highest = new Dropdown(names, noteName(m_settings.highest));
        lowest->setAccessibleName(QStringLiteral("Lowest note"));
        highest->setAccessibleName(QStringLiteral("Highest note"));
        connect(lowest, &Dropdown::changed, this, [this, save, lowest, highest] {
            m_settings.lowest = kLowestMidi + lowest->currentIndex();
            if (m_settings.highest < m_settings.lowest) { m_settings.highest = m_settings.lowest; highest->setCurrent(noteName(m_settings.highest), false); }
            save();
        });
        connect(highest, &Dropdown::changed, this, [this, save, lowest, highest] {
            m_settings.highest = kLowestMidi + highest->currentIndex();
            if (m_settings.lowest > m_settings.highest) { m_settings.lowest = m_settings.highest; lowest->setCurrent(noteName(m_settings.lowest), false); }
            save();
        });
        auto* range = new QWidget;
        auto* rh = new QHBoxLayout(range);
        rh->setContentsMargins(0, 0, 0, 0);
        rh->setSpacing(6);
        rh->addWidget(lowest);
        rh->addWidget(label(QStringLiteral("to"), 12, QFont::Normal, "3"));
        rh->addWidget(highest);
        find->body()->addWidget(new ControlRow(QStringLiteral("Range"), QStringLiteral("Notes outside it are left out"), range,
            Help{QStringLiteral("The whole piano is A0 to C8."), {}, {}, QStringLiteral("Which keys the picture shows is set with the keyboard, not here.")}));
        find->body()->addWidget(unsureRow());
    }
    v->addWidget(find);
    find->setExpanded(false, false);
}

void VideoReaderPage::refreshReady() { m_engines->refresh(); }

void VideoReaderPage::setEngine(Engine e) {
    m_engines->setEngine(e);
    m_settings.engine = e;
    m_settings.save();
    refreshReady();
    refreshSetup();
}

QWidget* VideoReaderPage::buildSetup() {
    auto* w = new QWidget;
    w->setObjectName("videoSetup");
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);

    auto* top = new Card(QMargins(20, 14, 20, 14), false, 8);
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(12);
        row->addWidget(new IconTile("film", 40, 20), 0, Qt::AlignTop);
        auto* t = new QVBoxLayout;
        t->setSpacing(2);
        m_setupTitle = label({}, 17, QFont::DemiBold, nullptr, true);
        m_setupTitle->setObjectName("videoSetupTitle");
        m_setupMeta = label({}, 12, QFont::Normal, "3", true);
        t->addWidget(m_setupTitle);
        t->addWidget(m_setupMeta);
        row->addLayout(t, 1);
        auto* back = new Button(QStringLiteral("Back"), "chevron-left", Button::Ghost);
        back->setObjectName("videoSetupBack");
        back->setToolTip(QStringLiteral("Leave without reading it"));
        connect(back, &QAbstractButton::clicked, this, &VideoReaderPage::leaveSetup);
        row->addWidget(back, 0, Qt::AlignTop);
        top->body()->addLayout(row);
    }
    v->addWidget(top);

    auto* row = new ResponsiveRow(900, 14);
    QWidget* stage = buildStage();
    QWidget* panel = buildPanel();
    panel->setMinimumWidth(300);
    row->box()->addWidget(stage, 1);
    row->box()->addWidget(panel, 0);
    connect(row, &ResponsiveRow::directionChanged, panel, [panel](bool beside) { panel->setMaximumWidth(beside ? 340 : QWIDGETSIZE_MAX); });
    panel->setMaximumWidth(row->horizontal() ? 340 : QWIDGETSIZE_MAX);
    v->addWidget(row);

    m_setupSlot = new QVBoxLayout;
    m_setupSlot->setContentsMargins(0, 0, 0, 0);
    v->addLayout(m_setupSlot);

    auto* go = new Card(QMargins(18, 14, 18, 14), false, 0);
    {
        auto* r = new ResponsiveRow(520, 12);
        m_readHint = label({}, 12, QFont::Normal, "2", true);
        m_readHint->setObjectName("videoReadHint");
        r->box()->addWidget(m_readHint, 1);
        m_read = new Button(QStringLiteral("Read the notes"), "play", Button::Primary);
        m_read->setObjectName("videoRead");
        connect(m_read, &QAbstractButton::clicked, this, [this] { if (QString err; !read(&err)) notifyError(err); });
        r->box()->addWidget(m_read, 0, Qt::AlignVCenter);
        go->body()->addWidget(r);
    }
    v->addWidget(go);
    v->addStretch(1);

    m_viewer = new Video::Viewer(this);
    connect(m_viewer, &Video::Viewer::opened, this, &VideoReaderPage::onOpened);
    connect(m_viewer, &Video::Viewer::pictureReady, this, [this](const QImage& image, double at) {
        m_canvas->setPicture(image, at);
        if (!m_sound->playing()) showTime(at);
        refreshLit();
    });
    connect(m_viewer, &Video::Viewer::adjustProgress, this, [this](double part) { m_findLine->setValue(part); });
    connect(m_viewer, &Video::Viewer::adjusted, this, &VideoReaderPage::onAdjusted);
    m_sound = new Playback(this);
    connect(m_sound, &Playback::positionChanged, this, [this](double s) {
        if (m_view == View::Setup) { m_viewer->show(s); showTime(s); }
    });
    connect(m_sound, &Playback::playingChanged, this, [this](bool on) {
        m_setupPlay->setIconName(on ? "pause" : "play");
        m_setupPlay->setToolTip(on ? QStringLiteral("Pause (Space)") : QStringLiteral("Play (Space)"));
    });
    connect(m_sound, &Playback::ready, this, [this] { m_setupPlay->setEnabled(true); });
    connect(m_sound, &Playback::failed, this, [this](const QString&) { m_setupPlay->setEnabled(false); m_setupPlay->setToolTip(QStringLiteral("It can't be played here, but every moment can be looked at: drag along the bar")); });

    const auto shortcut = [w](const QKeySequence& keys, auto&& f) {
        auto* s = new QShortcut(keys, w);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        QObject::connect(s, &QShortcut::activated, w, f);
    };
    shortcut(QKeySequence::Undo, [this] { undoSetup(); });
    shortcut(QKeySequence::Redo, [this] { redoSetup(); });
    shortcut(QKeySequence(Qt::Key_Space), [this] { if (m_setupPlay->isEnabled()) m_sound->toggle(); });
    shortcut(QKeySequence(Qt::Key_Comma), [this] { seekSetup(m_scrub->position() - 1.0 / std::max(10.0, m_viewer->fps())); });
    shortcut(QKeySequence(Qt::Key_Period), [this] { seekSetup(m_scrub->position() + 1.0 / std::max(10.0, m_viewer->fps())); });
    return w;
}

QWidget* VideoReaderPage::buildStage() {
    auto* card = new Card(QMargins(14, 14, 14, 12), false, 10);
    m_canvas = new KeyboardView(true);
    m_canvas->setObjectName("videoCanvas");
    m_canvas->setMinimumHeight(340);
    connect(m_canvas, &KeyboardView::editing, this, &VideoReaderPage::refreshLit);
    connect(m_canvas, &KeyboardView::edited, this, [this] { setKeyboard(m_canvas->keyboard()); });
    connect(m_canvas, &KeyboardView::colorPicked, this, &VideoReaderPage::pickColor);
    connect(m_canvas, &KeyboardView::selectionChanged, this, [this](int) { refreshLit(); });
    card->body()->addWidget(m_canvas, 1);
    {
        auto* h = new QHBoxLayout;
        h->setSpacing(6);
        m_setupPlay = new IconButton("play", QStringLiteral("Play (Space)"), 32, 16);
        m_setupPlay->setObjectName("videoSetupPlay");
        connect(m_setupPlay, &QAbstractButton::clicked, this, [this] { m_sound->toggle(); });
        h->addWidget(m_setupPlay);
        auto* back = new IconButton("chevron-left", QStringLiteral("One picture back (,)"), 28, 14);
        connect(back, &QAbstractButton::clicked, this, [this] { seekSetup(m_scrub->position() - 1.0 / std::max(10.0, m_viewer->fps())); });
        auto* on = new IconButton("chevron-right", QStringLiteral("One picture on (.)"), 28, 14);
        connect(on, &QAbstractButton::clicked, this, [this] { seekSetup(m_scrub->position() + 1.0 / std::max(10.0, m_viewer->fps())); });
        h->addWidget(back);
        h->addWidget(on);
        m_scrub = new ScrubBar;
        m_scrub->setObjectName("videoScrub");
        connect(m_scrub, &ScrubBar::sought, this, &VideoReaderPage::seekSetup);
        h->addWidget(m_scrub, 1);
        m_setupTime = label(QStringLiteral("0:00.0"), 12, QFont::Normal, "2");
        m_setupTime->setMinimumWidth(QFontMetrics(uiFont(12)).horizontalAdvance(QStringLiteral("00:00.0 / 00:00.0")));
        m_setupTime->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        h->addWidget(m_setupTime);
        card->body()->addLayout(h);
    }
    {
        auto* flow = new ChipFlow;
        auto* all = new Button(QStringLiteral("Whole picture"), "fit", Button::Ghost, true);
        all->setObjectName("videoShowAll");
        connect(all, &QAbstractButton::clicked, this, [this] { m_canvas->showAll(); });
        auto* keys = new Button(QStringLiteral("Keyboard"), "piano", Button::Ghost, true);
        keys->setObjectName("videoShowKeyboard");
        keys->setToolTip(QStringLiteral("The keyboard across the whole width"));
        connect(keys, &QAbstractButton::clicked, this, [this] { m_canvas->showKeyboard(); });
        auto* in = new Button(QStringLiteral("Closer"), "plus", Button::Ghost, true);
        in->setToolTip(QStringLiteral("Look closer (Ctrl+wheel does it around the pointer)"));
        connect(in, &QAbstractButton::clicked, this, [this] {
            const int key = m_canvas->selected();
            m_canvas->zoomBy(1.6, key >= 0 ? m_canvas->toWidget(m_keyboard.point(key)) : QPointF(m_canvas->width() / 2.0, m_canvas->height() / 2.0));
        });
        auto* out = new Button(QStringLiteral("Farther"), "minus", Button::Ghost, true);
        connect(out, &QAbstractButton::clicked, this, [this] { m_canvas->zoomBy(1 / 1.6, QPointF(m_canvas->width() / 2.0, m_canvas->height() / 2.0)); });
        auto* points = new Button(QStringLiteral("Hide points"), "eye-off", Button::Ghost, true);
        points->setObjectName("videoHidePoints");
        connect(points, &QAbstractButton::clicked, this, [this, points] {
            const bool on = !m_canvas->showsKeys();
            m_canvas->setShowKeys(on);
            points->setText(on ? QStringLiteral("Hide points") : QStringLiteral("Show points"));
            points->setIconName(on ? "eye-off" : "eye");
        });
        m_setupUndo = new IconButton("undo", QStringLiteral("Undo (Ctrl+Z)"), 30, 15);
        m_setupUndo->setObjectName("videoSetupUndo");
        m_setupRedo = new IconButton("redo", QStringLiteral("Redo (Ctrl+Y)"), 30, 15);
        m_setupRedo->setObjectName("videoSetupRedo");
        connect(m_setupUndo, &QAbstractButton::clicked, this, &VideoReaderPage::undoSetup);
        connect(m_setupRedo, &QAbstractButton::clicked, this, &VideoReaderPage::redoSetup);
        for (QWidget* b : std::initializer_list<QWidget*>{all, keys, in, out, points, m_setupUndo, m_setupRedo}) flow->add(b);
        card->body()->addWidget(flow);
    }
    m_litNow = label({}, 12, QFont::Normal, "2", true);
    m_litNow->setObjectName("videoLitNow");
    m_litNow->setTextFormat(Qt::RichText);
    card->body()->addWidget(m_litNow);
    card->body()->addWidget(label(QStringLiteral("Drag the ends and heights onto the keyboard, the whole of it into place, or a single point onto its key. Arrow keys move what's chosen by a pixel "
                                                 "(Shift: five). Delete puts a moved point back. Points show the color a key is seen lit in."), 11, QFont::Normal, "3", true));
    return card;
}

QWidget* VideoReaderPage::buildPanel() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(14);

    auto* state = new Card(QMargins(18, 16, 18, 16), false, 10);
    state->setObjectName("videoStateCard");
    {
        auto* h = new QHBoxLayout;
        h->setSpacing(8);
        m_stateTitle = label({}, 14, QFont::DemiBold, nullptr, true);
        m_stateTitle->setObjectName("videoState");
        h->addWidget(m_stateTitle, 1);
        m_stateTag = new Tag(QString());
        h->addWidget(m_stateTag, 0, Qt::AlignTop);
        state->body()->addLayout(h);
        m_findLine = new TranscribeUi::ProgressLine;
        state->body()->addWidget(m_findLine);
        m_stateText = label({}, 12, QFont::Normal, "2", true);
        m_stateText->setObjectName("videoFacts");
        state->body()->addWidget(m_stateText);
        m_doubts = new QWidget;
        auto* d = new QVBoxLayout(m_doubts);
        d->setContentsMargins(0, 0, 0, 0);
        d->setSpacing(8);
        m_doubtText = label({}, 12, QFont::Normal, nullptr, true);
        m_doubtText->setObjectName("videoDoubts");
        d->addWidget(m_doubtText);
        m_confirm = new Button(QStringLiteral("The points are right"), "check", Button::Secondary, true);
        m_confirm->setObjectName("videoConfirm");
        m_confirm->setToolTip(QStringLiteral("You've looked: every point sits on its key, and the notes' names are right"));
        connect(m_confirm, &QAbstractButton::clicked, this, &VideoReaderPage::confirm);
        d->addWidget(m_confirm, 0, Qt::AlignLeft);
        state->body()->addWidget(m_doubts);
        auto* flow = new ChipFlow;
        m_auto = new Button(QStringLiteral("Auto Adjustment"), "sparkle", Button::Secondary, true);
        m_auto->setObjectName("videoAuto");
        m_auto->setToolTip(QStringLiteral("Find the keyboard, its keys and their colors in the video (what you changed here can be undone back)"));
        connect(m_auto, &QAbstractButton::clicked, this, &VideoReaderPage::autoAdjust);
        m_lastKeyboard = new Button(QStringLiteral("Use the last video's"), "history", Button::Ghost, true);
        m_lastKeyboard->setObjectName("videoLastKeyboard");
        m_lastKeyboard->setToolTip(QStringLiteral("The keyboard as it was set for the last video you read: the same channel usually has it in the same place"));
        connect(m_lastKeyboard, &QAbstractButton::clicked, this, [this] {
            const Keyboard last = Keyboard::fromJson(QJsonDocument::fromJson(Paths::settings().value(QStringLiteral("videoReader/lastKeyboard")).toByteArray()).object());
            Keyboard k = last.scaledTo(m_keyboard.picture);
            k.from = k.to = 0;
            if (!k.isValid()) return;
            setKeyboard(k);
            toast(QStringLiteral("The last video's keyboard"), "history");
        });
        flow->add(m_auto);
        flow->add(m_lastKeyboard);
        state->body()->addWidget(flow);
    }
    v->addWidget(state);

    auto* keys = new ::Panel("piano", QStringLiteral("Keys"), QStringLiteral("Which notes the keyboard in the picture has"));
    keys->setObjectName("videoKeys");
    {
        const auto field = [keys](const QString& title, const QString& about, QWidget* control) {
            auto* r = new QWidget;
            auto* g = new QVBoxLayout(r);
            g->setContentsMargins(0, 6, 0, 0);
            g->setSpacing(5);
            auto* name = label(title, 12, QFont::DemiBold);
            g->addWidget(name);
            if (!about.isEmpty()) g->addWidget(label(about, 11, QFont::Normal, "3", true));
            g->addWidget(control);
            nameControl(control, title);
            keys->body()->addWidget(r);
        };
        auto* pair = new QWidget;
        auto* ph = new QHBoxLayout(pair);
        ph->setContentsMargins(0, 0, 0, 0);
        ph->setSpacing(6);
        m_first = new Dropdown(whiteNames(), QStringLiteral("A0"));
        m_first->setObjectName("videoFirstKey");
        m_first->setAccessibleName(QStringLiteral("First key"));
        m_first->setToolTip(QStringLiteral("The lowest key in the picture"));
        m_last = new Dropdown(whiteNames(), QStringLiteral("C8"));
        m_last->setObjectName("videoLastKey");
        m_last->setAccessibleName(QStringLiteral("Last key"));
        m_last->setToolTip(QStringLiteral("The highest key in the picture"));
        ph->addWidget(m_first);
        ph->addWidget(label(QStringLiteral("to"), 12, QFont::Normal, "3"));
        ph->addWidget(m_last);
        ph->addStretch(1);
        connect(m_first, &Dropdown::changed, this, [this](const QString& name) {
            Keyboard k = m_keyboard;
            const int whites = k.whites();
            k.first = whiteOf(name);
            k.last = std::min(127, Video::whiteAt(k.first, whites - 1));
            while (Video::isBlack(k.last)) --k.last;
            QHash<int, QPointF> moved;
            for (auto it = k.moved.cbegin(); it != k.moved.cend(); ++it) moved.insert(it.key() + k.first - m_keyboard.first, it.value());
            k.moved = (k.first - m_keyboard.first) % 12 == 0 ? moved : QHash<int, QPointF>();
            setKeyboard(k);
        });
        connect(m_last, &Dropdown::changed, this, [this](const QString& name) {
            Keyboard k = m_keyboard;
            k.last = whiteOf(name);
            if (k.last - k.first < 11) { toast(QStringLiteral("The keyboard needs at least an octave of keys"), "info"); refreshSetup(); return; }
            setKeyboard(k);
        });
        field(QStringLiteral("First and last key"), {}, pair);
        auto* octaves = new QWidget;
        auto* oh = new QHBoxLayout(octaves);
        oh->setContentsMargins(0, 0, 0, 0);
        oh->setSpacing(6);
        m_count = label({}, 12, QFont::Normal, "2");
        m_count->setObjectName("videoKeyCount");
        for (int o : {-12, 12}) {
            auto* b = new Button(o < 0 ? QStringLiteral("− Octave") : QStringLiteral("+ Octave"), {}, Button::Secondary, true);
            b->setObjectName(o < 0 ? "videoOctaveDown" : "videoOctaveUp");
            b->setToolTip(o < 0 ? QStringLiteral("Every key is a note an octave lower") : QStringLiteral("Every key is a note an octave higher"));
            connect(b, &QAbstractButton::clicked, this, [this, o] {
                Keyboard k = m_keyboard;
                if (k.first + o < 0 || k.last + o > 127) return;
                k.first += o;
                k.last += o;
                QHash<int, QPointF> moved;
                for (auto it = k.moved.cbegin(); it != k.moved.cend(); ++it) moved.insert(it.key() + o, it.value());
                k.moved = moved;
                setKeyboard(k);
            });
            oh->addWidget(b);
        }
        oh->addSpacing(6);
        oh->addWidget(m_count, 1);
        keys->body()->addWidget(octaves);
        m_blackPlace = new Slider(20, 60, 40, 5);
        m_blackPlace->setObjectName("videoBlackPlace");
        m_blackPlace->setDefaultValue(40);
        m_blackPlace->setRangeLabels(QStringLiteral("Apart"), QStringLiteral("Even"));
        connect(m_blackPlace, &Slider::valueChanged, this, [this](int n) {
            if (m_filling) return;
            Keyboard k = m_keyboard;
            k.blackRatio = n / 100.0;
            m_canvas->setKeyboard(k);
        });
        connect(m_blackPlace, &Slider::committed, this, [this](int) { if (!m_filling) setKeyboard(m_canvas->keyboard()); });
        field(QStringLiteral("Black keys"), QStringLiteral("How far they sit to the side between the white ones"), m_blackPlace);
        m_turn = new NumberField(-150, 150, 0, QStringLiteral("°"), 1);
        m_turn->setDecimals(1);
        m_turn->setObjectName("videoTurn");
        connect(m_turn, &NumberField::valueChanged, this, [this](int n) {
            if (m_filling) return;
            Keyboard k = m_keyboard;
            k.angle = n / 10.0;
            setKeyboard(k);
        });
        field(QStringLiteral("Turned by"), QStringLiteral("For a keyboard that isn't level in the picture"), m_turn);
        m_putBack = new Button({}, "undo", Button::Ghost, true);
        m_putBack->setObjectName("videoPutBack");
        connect(m_putBack, &QAbstractButton::clicked, this, [this] { Keyboard k = m_keyboard; k.moved.clear(); setKeyboard(k); });
        keys->body()->addWidget(m_putBack, 0, Qt::AlignLeft);
    }
    v->addWidget(keys);

    auto* colors = new ::Panel("appearance", QStringLiteral("Colors"), QStringLiteral("What keys light up in, and whose notes those are"));
    colors->setObjectName("videoColors");
    {
        m_colorRows = new QVBoxLayout;
        m_colorRows->setSpacing(8);
        colors->body()->addLayout(m_colorRows);
        auto* flow = new ChipFlow;
        m_pick = new Button(QStringLiteral("Pick from the picture"), "target", Button::Secondary, true);
        m_pick->setObjectName("videoPickColor");
        m_pick->setToolTip(QStringLiteral("Then click a lit key: its color counts as lit"));
        connect(m_pick, &QAbstractButton::clicked, this, [this] { m_canvas->setPicking(!m_canvas->picking()); m_canvas->setFocus(); });
        m_learn = new Button(QStringLiteral("Learn them"), "refresh", Button::Ghost, true);
        m_learn->setObjectName("videoLearnColors");
        m_learn->setToolTip(QStringLiteral("Let the colors be learned from the whole video while it's read, instead of going by these"));
        connect(m_learn, &QAbstractButton::clicked, this, [this] {
            Keyboard k = m_keyboard;
            k.lightsByYou = false;
            k.lights = m_found.keyboard.lights;
            setKeyboard(k);
        });
        flow->add(m_pick);
        flow->add(m_learn);
        colors->body()->addWidget(flow);
    }
    v->addWidget(colors);
    colors->setExpanded(true, false);

    auto* part = new ::Panel("scissors", QStringLiteral("Part of the video"), QStringLiteral("Skip an intro, a talk or an outro"));
    part->setObjectName("videoPart");
    {
        m_part = label({}, 12, QFont::Normal, "2", true);
        m_part->setObjectName("videoPartText");
        part->body()->addWidget(m_part);
        auto* flow = new ChipFlow;
        auto* from = new Button(QStringLiteral("Start here"), "skip-back", Button::Secondary, true);
        from->setObjectName("videoPartFrom");
        auto* to = new Button(QStringLiteral("End here"), "skip-forward", Button::Secondary, true);
        to->setObjectName("videoPartTo");
        auto* whole = new Button(QStringLiteral("All of it"), {}, Button::Ghost, true);
        whole->setObjectName("videoPartAll");
        connect(from, &QAbstractButton::clicked, this, [this] {
            Keyboard k = m_keyboard;
            k.from = m_scrub->position();
            if (k.to > 0 && k.to <= k.from + 0.5) k.to = 0;
            setKeyboard(k);
        });
        connect(to, &QAbstractButton::clicked, this, [this] {
            Keyboard k = m_keyboard;
            k.to = m_scrub->position();
            if (k.to <= k.from + 0.5) { toast(QStringLiteral("It has to end after it starts"), "info"); return; }
            setKeyboard(k);
        });
        connect(whole, &QAbstractButton::clicked, this, [this] { Keyboard k = m_keyboard; k.from = k.to = 0; setKeyboard(k); });
        flow->add(from);
        flow->add(to);
        flow->add(whole);
        part->body()->addWidget(flow);
    }
    v->addWidget(part);
    part->setExpanded(false, false);
    v->addStretch(1);
    return w;
}

void VideoReaderPage::chooseFile() {
    const QString start = Paths::settings().value("videoReader/lastFolder", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose a piano video"), start,
                                                      QStringLiteral("Videos (*.mp4 *.mov *.m4v *.mkv *.webm *.avi *.wmv *.mpg *.mpeg);;All files (*)"));
    if (path.isEmpty()) return;
    Paths::settings().setValue("videoReader/lastFolder", QFileInfo(path).absolutePath());
    if (QString err; !startFile(path, &err)) notifyError(err);
}

bool VideoReaderPage::startFile(const QString& path, QString* error) {
    if (const QString why = busy(); !why.isEmpty()) { if (error) *error = why; return false; }
    if (!QFileInfo(path).isFile()) { if (error) *error = QStringLiteral("%1 isn't there").arg(QFileInfo(path).fileName()); return false; }
    if (!isVideoExtension(QFileInfo(path).suffix())) { if (error) *error = QStringLiteral("%1 isn't a video. Audio Reader reads recordings.").arg(QFileInfo(path).fileName()); return false; }
    if (!recordId().isEmpty()) closeReview();
    const QString before = m_view == View::Setup || m_view == View::Progress ? m_path : QString();
    m_keyboard = Keyboard{};
    m_found = Video::Adjustment{};
    m_confirmed = false;
    enterSetup(QFileInfo(path).absoluteFilePath(), {});
    if (before != m_path) YouTube::Shelf::letVideoGo(before);
    return true;
}

void VideoReaderPage::beforeFetch() { if (m_view == View::Setup) leaveSetup(); }

void VideoReaderPage::letGo(const QString& path) {
    const QString folder = YouTube::Shelf::folderOf(path);
    if (folder.isEmpty()) return;
    if (folder == m_hold.folder()) m_hold.reset();
    YouTube::Shelf::letVideoGo(path);
}

void VideoReaderPage::enterSetup(const QString& path, const QString& again) {
    m_path = path;
    m_again = again;
    m_hold.reset(path);
    m_past.clear();
    m_future.clear();
    m_emptyText.clear();
    const QString title = YouTube::Shelf::at(path).title;
    m_setupTitle->setText(title.isEmpty() ? QFileInfo(path).completeBaseName() : title);
    m_setupMeta->setText(QStringLiteral("Opening…"));
    m_canvas->setPicking(false);
    m_canvas->select(-1);
    m_canvas->setRest(QImage());
    m_canvas->setKeyboard(m_keyboard);
    m_canvas->setMessage(QStringLiteral("Opening the video…"));
    m_scrub->setLength(0);
    m_scrub->setPosition(0);
    m_setupPlay->setEnabled(false);
    setLooking(Looking::Opening);
    m_viewer->setSize(QSize(1600, 1200));
    m_viewer->open(path);
    m_sound->setVolume(m_playback->volume());
    m_sound->open(path);
    showView(View::Setup);
    m_canvas->setFocus();
}

void VideoReaderPage::onOpened(bool ok, const QString& error) {
    if (m_view != View::Setup) return;
    if (!ok) {
        m_viewer->close();
        m_sound->close();
        setLooking(Looking::No);
        showView(comeBackTo() == View::Setup ? View::Start : comeBackTo());
        if (m_again.isEmpty()) letGo(m_path);
        notifyError(error);
        return;
    }
    const QSize size = m_viewer->picture();
    const double seconds = m_viewer->seconds();
    m_setupMeta->setText(QStringLiteral("%1 × %2 · %3 pictures a second%4").arg(size.width()).arg(size.height()).arg(std::round(m_viewer->fps() * 100) / 100)
                             .arg(seconds > 0 ? QStringLiteral(" · %1").arg(clockText(seconds)) : QString()));
    m_scrub->setLength(seconds > 0 ? seconds : 600);
    const bool known = !m_keyboard.picture.isEmpty();
    m_keyboard = known ? m_keyboard.scaledTo(size) : Keyboard::guess(size);
    m_canvas->setKeyboard(m_keyboard);
    m_canvas->setMessage(QStringLiteral("One moment…"));
    seekSetup(known ? std::max(m_keyboard.from, std::max(0.0, position())) : seconds * 0.3);
    if (known) {
        m_confirmed = true;
        setLooking(Looking::Sure);
        m_canvas->showKeyboard();
    } else autoAdjust();
}

void VideoReaderPage::autoAdjust() {
    if (!m_viewer->isOpen()) return;
    m_findLine->setValue(0);
    setLooking(Looking::Finding);
    m_viewer->adjust(m_keyboard.from, m_keyboard.to);
}

void VideoReaderPage::onAdjusted(const Video::Adjustment& a, const QString& error) {
    if (m_view != View::Setup) return;
    m_found = a;
    if (!error.isEmpty() || !a.found) {
        if (!error.isEmpty()) m_found.doubts = {error};
        m_confirmed = false;
        setLooking(Looking::Missing);
        return;
    }
    const bool first = m_past.isEmpty() && m_future.isEmpty();
    Keyboard k = a.keyboard;
    k.from = m_keyboard.from;
    k.to = m_keyboard.to;
    if (k.lights.isEmpty()) k.lights = m_keyboard.lights;
    m_canvas->setRest(a.rest);
    m_confirmed = a.certain();
    setKeyboard(k, !first);
    setLooking(a.certain() ? Looking::Sure : Looking::Unsure);
}

void VideoReaderPage::setKeyboard(const Keyboard& k, bool remember) {
    if (remember) { m_past << m_keyboard; if (m_past.size() > 200) m_past.removeFirst(); m_future.clear(); }
    m_keyboard = k;
    m_canvas->setKeyboard(k);
    refreshSetup();
}

void VideoReaderPage::undoSetup() {
    if (m_view != View::Setup || m_past.isEmpty()) return;
    m_future << m_keyboard;
    const Keyboard k = m_past.takeLast();
    setKeyboard(k, false);
}

void VideoReaderPage::redoSetup() {
    if (m_view != View::Setup || m_future.isEmpty()) return;
    m_past << m_keyboard;
    const Keyboard k = m_future.takeLast();
    setKeyboard(k, false);
}

void VideoReaderPage::confirm() {
    m_confirmed = true;
    refreshSetup();
}

void VideoReaderPage::setLooking(Looking l) { m_looking = l; refreshSetup(); }

void VideoReaderPage::seekSetup(double seconds) {
    const double end = m_viewer->seconds() > 0 ? m_viewer->seconds() : 1e9, at = std::clamp(seconds, 0.0, end);
    m_viewer->show(at);
    if (m_sound->isReady()) m_sound->seek(at);
    showTime(at);
}

void VideoReaderPage::showTime(double s) {
    m_scrub->setPosition(s);
    m_setupTime->setText(m_viewer->seconds() > 0 ? QStringLiteral("%1 / %2").arg(moment(s), moment(m_viewer->seconds())) : moment(s));
}

bool VideoReaderPage::canRead(QString* why) const {
    const auto no = [why](const QString& m) { if (why) *why = m; return false; };
    if (m_view != View::Setup || !m_viewer->isOpen()) return no(QStringLiteral("The video isn't open yet"));
    if (m_looking == Looking::Finding) return no(QStringLiteral("The keyboard is still being looked for"));
    if (const QString p = m_keyboard.problem(); !p.isEmpty()) return no(p);
    if (!m_confirmed) return no(QStringLiteral("Check the points first: either they're right, or drag them into place"));
    if (QString e; !m_engines->ready(&e)) return no(e);
    return true;
}

void VideoReaderPage::refreshSetup() {
    if (!m_read) return;
    const QSignalBlocker quiet(m_blackPlace);
    m_filling = true;
    m_first->setCurrent(noteName(m_keyboard.first), false);
    m_last->setCurrent(noteName(m_keyboard.last), false);
    m_count->setText(QStringLiteral("%1 keys · %2 white").arg(m_keyboard.keys()).arg(m_keyboard.whites()));
    m_blackPlace->setValue(int(std::lround(m_keyboard.blackRatio * 100)), false);
    m_turn->setValue(int(std::lround(m_keyboard.angle * 10)), false);
    m_filling = false;
    const int moved = int(m_keyboard.moved.size());
    m_putBack->setVisible(moved > 0);
    m_putBack->setText(moved == 1 ? QStringLiteral("Put the moved point back") : QStringLiteral("Put %1 moved points back").arg(moved));
    m_setupUndo->setEnabled(!m_past.isEmpty());
    m_setupRedo->setEnabled(!m_future.isEmpty());
    m_scrub->setPart(m_keyboard.from, m_keyboard.to);
    m_part->setText(m_keyboard.from <= 0 && m_keyboard.to <= 0 ? QStringLiteral("All of it is read.")
                                                              : QStringLiteral("Read from %1 to %2.").arg(moment(m_keyboard.from), m_keyboard.to > 0 ? moment(m_keyboard.to) : QStringLiteral("the end")));
    refreshColors();

    const bool finding = m_looking == Looking::Finding || m_looking == Looking::Opening;
    m_findLine->setVisible(m_looking == Looking::Finding);
    QStringList facts = m_found.facts;
    switch (m_looking) {
    case Looking::No:
    case Looking::Opening: m_stateTitle->setText(QStringLiteral("Opening the video")); m_stateTag->setText(QStringLiteral("One moment")); m_stateTag->setTone(Tag::Neutral); facts.clear(); break;
    case Looking::Finding:
        m_stateTitle->setText(QStringLiteral("Looking for the keyboard"));
        m_stateTag->setText(QStringLiteral("Working"));
        m_stateTag->setTone(Tag::Info);
        facts = QStringList{QStringLiteral("Pictures from all over the video are looked at. You can look around meanwhile.")};
        break;
    case Looking::Sure:
        m_stateTitle->setText(m_again.isEmpty() || m_found.found ? QStringLiteral("Keyboard found") : QStringLiteral("The keyboard as it was read"));
        m_stateTag->setText(QStringLiteral("Ready"));
        m_stateTag->setTone(Tag::Success);
        if (!m_found.found) facts = QStringList{QStringLiteral("Change what's off, then read it again. Corrections you made to the notes are replaced. Undo brings them back.")};
        break;
    case Looking::Unsure:
        m_stateTitle->setText(m_confirmed ? QStringLiteral("Keyboard checked by you") : QStringLiteral("Keyboard found, but not for certain"));
        m_stateTag->setText(m_confirmed ? QStringLiteral("Ready") : QStringLiteral("Check it"));
        m_stateTag->setTone(m_confirmed ? Tag::Success : Tag::Warning);
        break;
    case Looking::Missing:
        m_stateTitle->setText(m_confirmed ? QStringLiteral("Keyboard set by you") : QStringLiteral("No keyboard found"));
        m_stateTag->setText(m_confirmed ? QStringLiteral("Ready") : QStringLiteral("Set it by hand"));
        m_stateTag->setTone(m_confirmed ? Tag::Success : Tag::Warning);
        facts.clear();
        break;
    }
    if (!m_emptyText.isEmpty()) facts.prepend(m_emptyText);
    m_stateText->setText(facts.join(QStringLiteral("\n")));
    m_stateText->setVisible(!facts.isEmpty());
    const bool doubtful = (m_looking == Looking::Unsure || m_looking == Looking::Missing) && !m_confirmed;
    m_doubts->setVisible(doubtful);
    m_doubtText->setText(m_found.doubts.join(QStringLiteral("\n\n")));
    m_confirm->setEnabled(m_keyboard.isValid());
    m_auto->setEnabled(!finding && m_viewer && m_viewer->isOpen());
    const Keyboard last = Keyboard::fromJson(QJsonDocument::fromJson(Paths::settings().value(QStringLiteral("videoReader/lastKeyboard")).toByteArray()).object());
    const QSize a = last.picture, b = m_keyboard.picture;
    m_lastKeyboard->setVisible(!finding && m_again.isEmpty() && last.isValid() && !b.isEmpty() && std::abs(double(a.width()) / a.height() - double(b.width()) / b.height()) < 0.02);

    QString why;
    const bool can = canRead(&why);
    m_read->setEnabled(can);
    m_read->setText(m_again.isEmpty() ? QStringLiteral("Read the notes") : QStringLiteral("Read it again"));
    m_readHint->setText(!can ? why
                        : m_settings.engine == Engine::Off        ? QStringLiteral("Every picture is looked at once, which takes a fraction of the video's length.")
                        : m_settings.engine == Engine::Advanced   ? QStringLiteral("First its keys are watched, then its sound is listened to. The surest of both is kept. The sound takes longest.")
                                                                  : QStringLiteral("First its keys are watched, then its sound is listened to. The surest of both is kept."));
    refreshLit();
}

void VideoReaderPage::refreshColors() {
    while (QLayoutItem* i = m_colorRows->takeAt(0)) { if (i->widget()) i->widget()->deleteLater(); delete i; }
    const int hands = m_keyboard.hands();
    struct RowOf { int hand; bool on; QVector<QRgb> white, black; };
    QVector<RowOf> rows;
    for (const Video::Light& l : m_keyboard.lights) {
        auto it = std::find_if(rows.begin(), rows.end(), [&](const RowOf& r) { return r.hand == l.hand && r.on == l.on; });
        if (it == rows.end()) { rows << RowOf{l.hand, l.on, {}, {}}; it = rows.end() - 1; }
        (l.black ? it->black : it->white) << l.color;
    }
    if (rows.isEmpty()) m_colorRows->addWidget(label(QStringLiteral("None seen yet: they're learned from the video while it's read. Or pick one from a lit key."), 12, QFont::Normal, "3", true));
    const QStringList who{QStringLiteral("Left hand"), QStringLiteral("Right hand"), QStringLiteral("Part 3"), QStringLiteral("Part 4"), QStringLiteral("Part 5"), QStringLiteral("Part 6"), QStringLiteral("Not notes")};
    for (const RowOf& r : rows) {
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(8);
        h->addWidget(new Swatch(r.white, r.black, r.on));
        auto* pick = new Dropdown(who, !r.on ? who.last() : who.value(std::min(r.hand, 5)));
        pick->setAccessibleName(QStringLiteral("Whose notes this color is"));
        pick->setToolTip(hands == 1 ? QStringLiteral("All notes are in this color") : QStringLiteral("Whose notes this color is"));
        const int hand = r.hand;
        const bool on = r.on;
        connect(pick, &Dropdown::changed, this, [this, who, pick, hand, on] {
            const int to = pick->currentIndex();
            Keyboard k = m_keyboard;
            for (Video::Light& l : k.lights) {
                if (l.hand != hand || l.on != on) continue;
                l.on = to != who.size() - 1;
                if (l.on) l.hand = to;
            }
            k.lightsByYou = true;
            QTimer::singleShot(0, this, [this, k] { setKeyboard(k); });
        });
        h->addWidget(pick);
        auto* remove = new IconButton("x", QStringLiteral("Remove this color"), 28, 13);
        connect(remove, &QAbstractButton::clicked, this, [this, hand, on] {
            Keyboard k = m_keyboard;
            k.lights.removeIf([&](const Video::Light& l) { return l.hand == hand && l.on == on; });
            k.lightsByYou = !k.lights.isEmpty();
            QTimer::singleShot(0, this, [this, k] { setKeyboard(k); });
        });
        h->addWidget(remove);
        h->addStretch(1);
        m_colorRows->addWidget(w);
    }
    m_learn->setVisible(m_keyboard.lightsByYou);
}

void VideoReaderPage::pickColor(int midi, const QColor& color) {
    const bool black = Video::isBlack(midi);
    Keyboard k = m_keyboard;
    int hand = -1;
    for (const Video::Light& l : k.lights) {
        if (l.black == black && Video::apart(l.color, color.rgb()) < 30) { toast(QStringLiteral("That color is there already"), "info"); return; }
        const QColor c(l.color);
        const int d = std::abs(c.hslHue() - color.hslHue());
        if (l.on && c.hslHue() >= 0 && color.hslHue() >= 0 && std::min(d, 360 - d) < 18) hand = l.hand;
    }
    const bool fresh = hand < 0;
    if (fresh) hand = std::min(5, k.hands());
    k.lights << Video::Light{color.rgb(), black, hand, true};
    if (fresh) {
        const QRgb c = color.rgb();
        k.lights << Video::Light{black ? qRgb(qRed(c) + (255 - qRed(c)) * 3 / 10, qGreen(c) + (255 - qGreen(c)) * 3 / 10, qBlue(c) + (255 - qBlue(c)) * 3 / 10)
                                       : qRgb(qRed(c) * 62 / 100, qGreen(c) * 62 / 100, qBlue(c) * 62 / 100), !black, hand, true};
    }
    k.lightsByYou = true;
    setKeyboard(k);
    toast(QStringLiteral("%1's color added").arg(noteName(midi)), "check");
}

void VideoReaderPage::refreshLit() {
    if (!m_litNow) return;
    QStringList names;
    for (const Video::Lit& l : m_canvas->litNow())
        names << QStringLiteral("<span style='color:%1'><b>%2</b></span>").arg(handColor(l.hand).name(), noteName(l.midi));
    QString text = names.isEmpty() ? QStringLiteral("No key is lit in this picture.") : QStringLiteral("Lit now: %1").arg(names.join(QStringLiteral(" ")));
    if (const int key = m_canvas->selected(); key >= 0) text += QStringLiteral(" &nbsp;·&nbsp; Chosen: <b>%1</b>").arg(noteName(key));
    m_litNow->setText(m_canvas->picture().isNull() ? QString() : text);
}

void VideoReaderPage::leaveSetup() {
    m_sound->close();
    m_viewer->close();
    m_canvas->setPicking(false);
    if (m_again.isEmpty()) letGo(m_path);
    m_path.clear();
    m_fromSetup = false;
    setLooking(Looking::No);
    showView(recordId().isEmpty() ? View::Start : View::Review);
    if (recordId().isEmpty()) rebuildHistory();
    m_again.clear();
}

bool VideoReaderPage::read(QString* error) {
    if (QString why; !canRead(&why)) { if (error) *error = why; return false; }
    if (const QString why = busy(); !why.isEmpty()) { if (error) *error = why; return false; }
    m_sound->pause();
    m_fromSetup = true;
    m_emptyText.clear();
    return begin(m_again, error);
}

bool VideoReaderPage::begin(const QString& again, QString* error) {
    auto* job = new Video::Job(m_settings.engine, this);
    if (!job->start(m_path, m_keyboard, m_settings, error, again)) { delete job; return false; }
    follow(job);
    return true;
}

bool VideoReaderPage::retry(QString* error) {
    if (m_path.isEmpty()) return false;
    return begin(reading() && reading()->isAgain() ? recordId() : QString(), error);
}

ReaderPage::View VideoReaderPage::comeBackTo() const {
    if (m_fromSetup && !m_path.isEmpty() && m_viewer->isOpen()) return View::Setup;
    return ReaderPage::comeBackTo();
}

bool VideoReaderPage::finishedEmpty() {
    if (job()->sound() == Engine::Advanced && !job()->heardBefore() && job()->elapsedMs() > 0) m_engines->refresh();
    Paths::settings().setValue(QStringLiteral("videoReader/lastKeyboard"), QJsonDocument(m_keyboard.toJson()).toJson(QJsonDocument::Compact));
    if (!job()->transcription().isEmpty()) {
        m_sound->close();
        m_viewer->close();
        m_fromSetup = false;
        m_again.clear();
        return false;
    }
    if (job()->isAgain() || !m_fromSetup || !m_viewer->isOpen()) { m_fromSetup = false; return false; }
    const QStringList limits = job()->transcription().limits;
    Store::video().remove(job()->record().id);
    reading()->deleteLater();
    rebuildHistory();
    m_confirmed = false;
    m_found.doubts = QStringList{QStringLiteral("No notes were found: no key was seen in its color. Go to a moment where keys are lit, check that the points sit on them, and pick the color from one.")};
    m_emptyText = limits.value(0);
    showView(View::Setup);
    setLooking(Looking::Unsure);
    notifyWarning(QStringLiteral("No notes were found in it. Check the points and colors"));
    return true;
}

bool VideoReaderPage::adjustAgain(QString* error) {
    const auto no = [error](const QString& m) { if (error) *error = m; return false; };
    if (recordId().isEmpty()) return no(QStringLiteral("No video is open"));
    if (const QString why = busy(); !why.isEmpty()) return no(why);
    if (!sourceIsThere(record())) return no(record().link.isEmpty() ? QStringLiteral("The video isn't there anymore: locate it above first") : QStringLiteral("The video isn't kept after reading. Get it again first."));
    pause();
    cancelCheck();
    saveNow();
    m_found = Video::Adjustment{};
    m_keyboard = m_details.keyboard;
    m_confirmed = !m_keyboard.picture.isEmpty();
    enterSetup(record().sourcePath, recordId());
    return true;
}

bool VideoReaderPage::readAgain(QString* error) {
    const auto no = [error](const QString& m) { if (error) *error = m; return false; };
    if (recordId().isEmpty()) return no(QStringLiteral("No video is open"));
    if (const QString why = busy(); !why.isEmpty()) return no(why);
    if (!sourceIsThere(record())) return no(record().link.isEmpty() ? QStringLiteral("The video isn't there anymore: locate it above first") : QStringLiteral("The video isn't kept after reading. Get it again first."));
    if (!m_details.keyboard.isValid()) return no(QStringLiteral("Where its keyboard is wasn't kept: use Adjust keyboard"));
    pause();
    cancelCheck();
    saveNow();
    m_path = record().sourcePath;
    m_keyboard = m_details.keyboard;
    m_fromSetup = false;
    return begin(recordId(), error);
}

QWidget* VideoReaderPage::buildAside() {
    auto* card = new Card(QMargins(14, 14, 18, 14), false, 10);
    card->setObjectName("videoAside");
    auto* row = new ResponsiveRow(760, 18);
    m_beside = new KeyboardView(false);
    m_beside->setObjectName("videoBeside");
    m_beside->setFixedHeight(270);
    row->box()->addWidget(m_beside, 3);
    auto* side = new QWidget;
    auto* v = new QVBoxLayout(side);
    v->setContentsMargins(0, 2, 0, 2);
    v->setSpacing(8);
    v->addWidget(label(QStringLiteral("The video"), 13, QFont::DemiBold));
    m_besideText = label({}, 12, QFont::Normal, "2", true);
    m_besideText->setObjectName("videoBesideText");
    v->addWidget(m_besideText);
    m_besideLegend = label({}, 12, QFont::Normal, "2", true);
    m_besideLegend->setObjectName("videoLegend");
    m_besideLegend->setTextFormat(Qt::RichText);
    v->addWidget(m_besideLegend);
    v->addStretch(1);
    auto* flow = new ChipFlow;
    m_adjustAgain = new Button(QStringLiteral("Adjust keyboard…"), "piano", Button::Secondary, true);
    m_adjustAgain->setObjectName("videoAdjustAgain");
    m_adjustAgain->setToolTip(QStringLiteral("Move the points, keys or colors and read it again. Its sound isn't listened to again"));
    connect(m_adjustAgain, &QAbstractButton::clicked, this, [this] { if (QString err; !adjustAgain(&err)) notifyError(err); });
    auto* closer = new Button(QStringLiteral("Keyboard closer"), "fit", Button::Ghost, true);
    closer->setObjectName("videoBesideZoom");
    connect(closer, &QAbstractButton::clicked, this, [this, closer] {
        const bool close = closer->text() == QLatin1String("Keyboard closer");
        close ? m_beside->showKeyboard() : m_beside->showAll();
        closer->setText(close ? QStringLiteral("Whole picture") : QStringLiteral("Keyboard closer"));
    });
    auto* keys = new Button(QStringLiteral("Hide notes on keys"), "eye-off", Button::Ghost, true);
    keys->setObjectName("videoBesideKeys");
    connect(keys, &QAbstractButton::clicked, this, [this, keys] {
        const bool on = !m_beside->showsKeys();
        m_beside->setShowKeys(on);
        keys->setText(on ? QStringLiteral("Hide notes on keys") : QStringLiteral("Show notes on keys"));
        keys->setIconName(on ? "eye-off" : "eye");
    });
    m_getAgain = new Button(QStringLiteral("Get the video again"), "download", Button::Secondary, true);
    m_getAgain->setObjectName("videoGetAgain");
    m_getAgain->setToolTip(QStringLiteral("Downloads it from YouTube once more, to see it beside the notes or to adjust the keyboard. The notes stay as they are"));
    connect(m_getAgain, &QAbstractButton::clicked, this, [this] { if (QString err; !getAgain(&err)) notifyError(err); });
    flow->add(m_getAgain);
    flow->add(m_adjustAgain);
    m_closer = closer;
    m_showKeys = keys;
    flow->add(closer);
    flow->add(keys);
    v->addWidget(flow);
    row->box()->addWidget(side, 2);
    card->body()->addWidget(row);

    m_besideViewer = new Video::Viewer(this);
    connect(m_besideViewer, &Video::Viewer::opened, this, [this](bool ok, const QString& error) {
        if (ok) { m_besideViewer->show(std::max(0.0, position())); return; }
        m_beside->setMessage(error);
    });
    connect(m_besideViewer, &Video::Viewer::pictureReady, this, [this](const QImage& image, double at) { m_beside->setPicture(image, at); });
    return card;
}

void VideoReaderPage::loaded() {
    m_all = Heard{};
    Store::video().loadHeard(recordId(), &m_all);
    m_details = Video::Details::fromJson(Store::video().loadDetails(recordId()));
    m_reanalyze->setEnabled(canFindAgain());
    m_engines->setReadBy(m_details.sound.isEmpty() && m_details.soundProblem.isEmpty() ? engineTitle(Engine::Off) : m_details.sound.isEmpty() ? QString() : m_details.sound);
    m_beside->setKeyboard(m_details.keyboard);
    m_beside->setNotes({});
    const bool there = sourceIsThere(record()), linked = !record().link.isEmpty();
    m_getAgain->setVisible(!there && linked);
    for (Button* b : {m_adjustAgain, m_closer, m_showKeys}) b->setVisible(there || !linked);
    if (there) {
        m_beside->setMessage(QStringLiteral("Opening the video…"));
        m_besideViewer->setSize(QSize(1100, 620));
        m_besideViewer->open(record().sourcePath);
    } else {
        m_besideViewer->close();
        m_beside->setMessage(linked ? QStringLiteral("Videos from YouTube aren't kept after reading. Get it again to see it here.")
                                    : QStringLiteral("The video isn't where it was. Locate it below to see it here."));
    }
    refreshAside();
}

void VideoReaderPage::closing() {
    m_all = Heard{};
    m_details = Video::Details{};
    m_engines->setReadBy({});
    m_besideViewer->close();
    m_beside->setMessage(QString());
    letGo(record().sourcePath);
}

void VideoReaderPage::refreshAside() {
    const Video::Details& d = m_details;
    QStringList text;
    if (d.keyboard.isValid()) text << d.keyboard.rangeText();
    if (!d.soundProblem.isEmpty()) text << QStringLiteral("Read from the picture alone: its sound couldn't be used");
    else if (d.sound.isEmpty()) text << QStringLiteral("Read from the picture alone");
    else if (m_t.source == QLatin1String("video+sound"))
        text << QStringLiteral("Picture and sound agree on %1% of the notes (%2)").arg(100 * d.both / std::max(1, d.both + d.seenOnly + d.heardOnly)).arg(d.sound)
             << QStringLiteral("%1 seen and heard · %2 only seen · %3 only heard").arg(d.both).arg(d.seenOnly).arg(d.heardOnly);
    else text << QStringLiteral("The sound (%1) doesn't fit the picture, so it wasn't used").arg(d.sound);
    m_besideText->setText(text.join(QStringLiteral("\n")));
    QMap<int, int> counts;
    for (const Note& n : m_t.notes) if (n.hand >= 0) ++counts[n.hand];
    const int hands = counts.isEmpty() ? 0 : counts.lastKey() + 1;
    QStringList legend;
    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
        legend << QStringLiteral("<span style='color:%1'>●</span> %2: %3").arg(handColor(it.key()).name(), Video::handName(it.key(), hands)).arg(it.value());
    m_besideLegend->setText(legend.join(QStringLiteral(" &nbsp; ")));
    m_besideLegend->setVisible(!legend.isEmpty());
}

void VideoReaderPage::moved(double seconds) {
    if (m_view != View::Review || !m_besideViewer) return;
    if (m_besideViewer->isOpen()) m_besideViewer->show(seconds);
    QHash<int, int> sounding;
    for (const Note& n : m_t.notes) {
        if (n.start > seconds + 1e-3) break;
        if (n.end > seconds) sounding.insert(n.midi, std::max(0, n.hand));
    }
    m_beside->setNotes(sounding);
}

bool VideoReaderPage::canFindAgain() const { return !m_all.isEmpty(); }
Transcription VideoReaderPage::findAgain() const { return Video::refine(m_all, m_t, m_wave, m_settings); }

QString VideoReaderPage::foundText(const Note& n) const {
    const QString found = ReaderPage::foundText(n);
    if (n.hand < 0) return found;
    const int hands = std::max(m_details.keyboard.hands(), n.hand + 1);
    return hands > 1 ? QStringLiteral("%1 · %2").arg(Video::handName(n.hand, hands), found) : found;
}
