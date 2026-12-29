#include "LookPanel.h"
#include "PianoPainter.h"
#include "ViewerStyle.h"
#include "core/Bus.h"
#include "ui/Glass.h"
#include "ui/Theme.h"
#include "ui/components/Access.h"
#include "ui/components/ColorPicker.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
constexpr int kControl = 196;
constexpr int kField = 30;
constexpr int kRow = 36;

QColor boxColor(const Palette& t) { return t.dark ? mix(t.sheet, Qt::black, 0.35) : t.menu; }

class StyleCard : public Interactive {
public:
    StyleCard(int style, QWidget* parent = nullptr) : Interactive(parent), m_style(style) {
        setObjectName(QStringLiteral("lookStyle-%1").arg(PianoLook::styleKey(style)));
        setAccessibleName(PianoLook::styleNames().value(style));
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(kPicture + 24);
        refresh();
    }
    void refresh() {
        m_picture = {};
        update();
    }
    QSize sizeHint() const override { return {104, kPicture + 24}; }
protected:
    void nextCheckState() override {}
    void resizeEvent(QResizeEvent* e) override {
        Interactive::resizeEvent(e);
        refresh();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF frame = QRectF(0, 0, width(), kPicture).adjusted(1, 1, -1, -1);
        const double radius = 7 * t.radius;
        if (m_picture.isNull()) draw(frame.size());
        QPainterPath shape;
        shape.addRoundedRect(frame, radius, radius);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        QBrush fill(m_picture);
        QTransform at;
        at.translate(frame.left(), frame.top());
        at.scale(1 / devicePixelRatioF(), 1 / devicePixelRatioF());
        fill.setTransform(at);
        p.fillPath(shape, fill);
        p.setBrush(Qt::NoBrush);
        p.setPen(isChecked() ? QPen(t.accent, 1.6) : QPen(mix(t.borderStrong, t.borderHover, m_hover), 1));
        p.drawPath(shape);
        drawFocus(p, frame, 7);
        p.setFont(uiFont(12, isChecked() ? QFont::DemiBold : QFont::Medium));
        p.setPen(isChecked() ? t.text : mix(t.text2, t.text, m_hover));
        p.drawText(QRectF(0, kPicture, width(), 24), Qt::AlignCenter, PianoLook::styleNames().value(m_style));
    }
private:
    void draw(const QSizeF& size) {
        const double dpr = devicePixelRatioF();
        QImage img((size * dpr).toSize(), QImage::Format_ARGB32_Premultiplied);
        img.setDevicePixelRatio(dpr);
        img.fill(Qt::transparent);
        QPainter p(&img);
        const PianoLook& look = PianoLooks::instance().look(m_style);
        PianoPainter().paint(p, look, PianoPainter::sample(look, size), QRectF(QPointF(), size));
        p.end();
        img.setDevicePixelRatio(1);
        m_picture = img;
    }
    static constexpr int kPicture = 72;
    int m_style;
    QImage m_picture;
};

class Group : public QWidget {
public:
    explicit Group(bool lined) : m_lined(lined) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, lined ? 7 : 0, 0, 6);
        v->setSpacing(0);
    }
protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_lined) return;
        QPainter p(this);
        p.fillRect(QRectF(0, 0, width(), 1), withAlpha(Theme::p().text, Theme::p().dark ? 0.07 : 0.09));
    }
private:
    bool m_lined;
};
}

LookPanel::LookPanel(QWidget* anchor, QWidget* edge, const QList<QWidget*>& keepOpen)
    : QWidget(anchor ? anchor->window() : nullptr), m_anchor(anchor), m_edge(edge ? edge : anchor) {
    for (QWidget* w : keepOpen) m_keepOpen << w;
    setObjectName("lookPanel");
    setAttribute(Qt::WA_DeleteOnClose);
    setFocusPolicy(Qt::ClickFocus);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(kShadow, kShadow - 4, kShadow, kShadow + 2);
    m_scroll = new SteadyScroll;
    m_scroll->setFocusPolicy(Qt::ClickFocus);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; } QScrollBar:vertical { width: 8px; margin: 8px 2px 8px 0; }"));
    m_content = new QWidget;
    m_content->setAutoFillBackground(false);
    m_content->installEventFilter(this);
    m_scroll->setWidget(m_content);
    outer->addWidget(m_scroll);
    auto* v = new QVBoxLayout(m_content);
    v->setContentsMargins(16, 16, 16, 12);
    v->setSpacing(0);

    m_reset = new Button(QStringLiteral("Reset to Defaults"), "undo", Button::Ghost, true);
    m_reset->setObjectName("lookReset");
    connect(m_reset, &QAbstractButton::clicked, this, [this] {
        auto& looks = PianoLooks::instance();
        if (m_before) {
            const PianoLook back = *m_before;
            m_before.reset();
            looks.set(back);
        } else {
            const PianoLook was = looks.current();
            looks.reset(looks.chosen());
            m_before = was;
        }
        sync();
    });

    auto* styles = new QHBoxLayout;
    styles->setSpacing(8);
    for (int i = 0; i < PianoLook::kStyles; ++i) {
        auto* card = new StyleCard(i);
        connect(card, &QAbstractButton::clicked, this, [this, i] {
            m_before.reset();
            PianoLooks::instance().choose(i);
        });
        auto* wait = new QTimer(card);
        wait->setSingleShot(true);
        wait->setInterval(120);
        connect(wait, &QTimer::timeout, card, [card] { card->refresh(); });
        m_syncs << [card, i, wait](const PianoLook& l) {
            card->setChecked(l.style == i);
            if (l.style == i) wait->start();
        };
        connect(&Theme::instance(), &Theme::changed, card, [card] { card->refresh(); });
        styles->addWidget(card, 1);
    }
    v->addLayout(styles);
    v->addSpacing(6);

    static constexpr int kFirst[] = {0, 2, 1};
    const int first = kFirst[PianoLooks::instance().chosen()];
    m_tabs = new TabBar({QStringLiteral("Notes"), QStringLiteral("Letters"), QStringLiteral("Lights"), QStringLiteral("Keys")}, first);
    m_tabs->setObjectName("lookTabs");
    m_tabs->setFill(true);
    v->addWidget(m_tabs);
    v->addSpacing(8);
    using Build = void (LookPanel::*)();
    static constexpr Build kBuild[] = {&LookPanel::buildNotes, &LookPanel::buildLetters, &LookPanel::buildLights, &LookPanel::buildKeys};
    for (int i = 0; i < 4; ++i) {
        m_pages[i] = new QWidget(m_content);
        v->addWidget(m_pages[i]);
        m_page = new QVBoxLayout(m_pages[i]);
        m_page->setContentsMargins(0, 0, 0, 0);
        m_page->setSpacing(0);
        m_group = nullptr;
        (this->*kBuild[i])();
        m_pages[i]->setVisible(i == first);
    }
    connect(m_tabs, &TabBar::changed, this, [this](int i) {
        for (int k = 0; k < 4; ++k) m_pages[k]->setVisible(k == i);
        m_scroll->verticalScrollBar()->setValue(0);
    });
    v->addSpacing(4);
    auto* foot = new QHBoxLayout;
    foot->setSpacing(8);
    auto* also = makeLabel(QStringLiteral("Piano floaters look like this too."), 12, QFont::Normal, "2", true);
    also->setToolTip(QStringLiteral("Unless you pick another style for one of them in its ⋯ menu"));
    foot->addWidget(also, 1);
    foot->addWidget(m_reset, 0, Qt::AlignVCenter);
    v->addLayout(foot);
    v->addStretch(1);

    m_fade = new QGraphicsOpacityEffect(this);
    m_fade->setOpacity(0);
    setGraphicsEffect(m_fade);
    m_tween = new Tween(this, [this](double x) {
        m_shown = x;
        if (m_fade) m_fade->setOpacity(x);
        place();
    }, 170);
    connect(m_tween, &Tween::finished, this, [this] {
        if (m_closing) { hide(); deleteLater(); return; }
        place();
        setGraphicsEffect(nullptr);
        m_fade = nullptr;
    });
    connect(&PianoLooks::instance(), &PianoLooks::changed, this, &LookPanel::sync);
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, &LookPanel::sync);
    connect(&Theme::instance(), &Theme::changed, this, &LookPanel::sync);
    qApp->installEventFilter(this);
    sync();
}

void LookPanel::change(const std::function<void(PianoLook&)>& fn) {
    m_before.reset();
    PianoLook l = PianoLook::current();
    fn(l);
    PianoLooks::instance().set(l);
}

void LookPanel::sync() {
    const PianoLook& l = PianoLook::current();
    for (const auto& s : m_syncs) s(l);
    const bool usual = PianoLooks::instance().isDefault(l.style);
    const QString name = PianoLook::styleNames().value(l.style);
    m_reset->setText(m_before ? QStringLiteral("Undo") : QStringLiteral("Reset to Defaults"));
    m_reset->setEnabled(m_before || !usual);
    m_reset->setToolTip(m_before ? QStringLiteral("Your own settings for %1 come back").arg(name)
                      : usual ? QStringLiteral("%1 is as it was at first").arg(name)
                              : QStringLiteral("%1 goes back to how it was at first. The other two styles don't change").arg(name));
    m_reset->updateGeometry();
}

void LookPanel::startGroup() {
    m_group = new Group(m_page->count() > 0);
    m_page->addWidget(m_group);
}

void LookPanel::addRow(const QString& title, QWidget* control, const QString& tip, const Shown& shown, bool sub) {
    if (!m_group) startGroup();
    auto* row = new QWidget;
    row->setMinimumHeight(kRow);
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(sub ? 14 : 0, 0, 0, 0);
    h->setSpacing(12);
    auto* label = makeLabel(title, sub ? 13 : 14, sub ? QFont::Normal : QFont::Medium, "1");
    label->setToolTip(tip);
    nameControl(control, title);
    if (control->toolTip().isEmpty()) control->setToolTip(tip);
    h->addWidget(label, 1);
    h->addWidget(control, 0, Qt::AlignRight | Qt::AlignVCenter);
    m_group->layout()->addWidget(row);
    if (!shown) return;
    m_syncs << [row, shown](const PianoLook& l) { row->setVisible(shown(l)); };
}

QWidget* LookPanel::toggle(const char* name, bool PianoLook::* m) {
    auto* t = new Toggle;
    t->setObjectName(QLatin1StringView(name));
    connect(t, &QAbstractButton::toggled, this, [this, m](bool on) { change([&](PianoLook& l) { l.*m = on; }); });
    m_syncs << [t, m](const PianoLook& l) { if (t->isChecked() != l.*m) t->setCheckedSilently(l.*m); };
    return t;
}

QWidget* LookPanel::slider(const char* name, int PianoLook::* m, int min, int max, const QString& suffix) {
    auto* s = new SliderField(min, max, PianoLook::current().*m, PianoLook::defaults(PianoLook::current().style).*m, suffix, std::max(1, (max - min) / 10));
    s->setObjectName(QLatin1StringView(name));
    s->setPlainValue();
    s->spin()->setFixedWidth(64);
    s->setFixedWidth(kControl);
    connect(s, &SliderField::valueChanged, this, [this, m](int v) { change([&](PianoLook& l) { l.*m = v; }); });
    m_syncs << [s, m](const PianoLook& l) {
        s->slider()->setDefaultValue(PianoLook::defaults(l.style).*m);
        if (s->value() != l.*m) s->setValue(l.*m);
    };
    return s;
}

QWidget* LookPanel::seconds(const char* name, int PianoLook::* m, int minMs, int maxMs) {
    auto in = [](int ms) { return int(std::lround(ms / 10.0)); };
    auto* s = new SliderField(in(minMs), in(maxMs), in(PianoLook::current().*m), in(PianoLook::defaults(PianoLook::current().style).*m), QStringLiteral(" s"),
                              std::max(1, in(maxMs - minMs) / 10));
    s->setObjectName(QLatin1StringView(name));
    s->setDecimals(2);
    s->setPlainValue();
    s->spin()->setFixedWidth(64);
    s->setFixedWidth(kControl);
    connect(s, &SliderField::valueChanged, this, [this, m](int v) { change([&](PianoLook& l) { l.*m = v * 10; }); });
    m_syncs << [s, m, in](const PianoLook& l) {
        s->slider()->setDefaultValue(in(PianoLook::defaults(l.style).*m));
        if (s->value() != in(l.*m)) s->setValue(in(l.*m));
    };
    return s;
}

QWidget* LookPanel::list(const char* name, int PianoLook::* m, const QStringList& options, const QStringList& descriptions) {
    auto* d = new Dropdown(options, options.value(PianoLook::current().*m));
    d->setObjectName(QLatin1StringView(name));
    if (!descriptions.isEmpty()) d->setDescriptions(descriptions);
    d->setFixedSize(kControl, kField);
    connect(d, &Dropdown::changed, this, [this, d, m] { change([&](PianoLook& l) { l.*m = std::max(0, d->currentIndex()); }); });
    m_syncs << [d, m, options](const PianoLook& l) { d->setCurrent(options.value(l.*m), false); };
    return d;
}

QWidget* LookPanel::color(const char* name, QColor PianoLook::* m, const std::function<QColor(const PianoLook&)>& usual, const QString& back) {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    auto* reset = new Button(back, "undo", Button::Ghost, true);
    reset->setObjectName(QStringLiteral("%1Reset").arg(QLatin1StringView(name)));
    reset->setToolTip(QStringLiteral("Back to the color it has by itself"));
    auto* swatch = new ColorSwatch(usual(PianoLook::current()));
    swatch->setObjectName(QLatin1StringView(name));
    connect(swatch, &ColorSwatch::picked, this, [this, m](const QColor& c) { change([&](PianoLook& l) { l.*m = c; }); });
    connect(reset, &QAbstractButton::clicked, this, [this, m] { change([&](PianoLook& l) { l.*m = QColor(); }); });
    h->addWidget(reset);
    h->addWidget(swatch);
    m_syncs << [swatch, reset, m, usual](const PianoLook& l) {
        swatch->setColor((l.*m).isValid() ? l.*m : usual(l));
        reset->setVisible((l.*m).isValid());
    };
    return w;
}

void LookPanel::buildNotes() {
    addRow(QStringLiteral("Note colors"),
           list("lookNoteColors", &PianoLook::noteColors, {"Same as Visual Viewer", "Same as my sheet", "One for each note", "All the same"},
                {"The colors you chose in Settings, under Visual Viewer.", "Single notes, chords and fast runs each have their own color.",
                 "Twelve colors. Every C is red, every E is green.", "You pick one color for all notes."}),
           QStringLiteral("A key lights up in the color of its note"));
    addRow(QStringLiteral("Color of the notes"), color("lookNoteColor", &PianoLook::noteColor, [](const PianoLook& l) { return PianoPainter::laneInk(l); }, QStringLiteral("Auto")),
           {}, [](const PianoLook& l) { return l.noteColors == PianoLook::OneColor; }, true);
    addRow(QStringLiteral("Note width"), slider("lookNoteWidth", &PianoLook::noteWidth, 30, 100, QStringLiteral("%")), QStringLiteral("At 100% a note is as wide as its key"));
    addRow(QStringLiteral("Round corners"), slider("lookNoteCorners", &PianoLook::noteCorners, 0, 100, QStringLiteral("%")), QStringLiteral("0% is square, 100% is fully round"));
    startGroup();
    const Shown glows = [](const PianoLook& l) { return l.glow; };
    addRow(QStringLiteral("Glow around notes"), toggle("lookGlow", &PianoLook::glow), QStringLiteral("A soft light around every note"));
    addRow(QStringLiteral("Glow strength"), slider("lookGlowIntensity", &PianoLook::glowIntensity, 5, 100, QStringLiteral("%")), QStringLiteral("How bright and how wide the glow is"), glows, true);
    addRow(QStringLiteral("Extra glow"), list("lookBloom", &PianoLook::bloom, {"Off", "A little", "A lot"}),
           QStringLiteral("One more, wider light around the notes and where they land"), [](const PianoLook& l) { return l.style == PianoLook::Night; });
    startGroup();
    addRow(QStringLiteral("Fade in at the top"), toggle("lookFadeIn", &PianoLook::fadeIn), QStringLiteral("Notes appear softly instead of all at once"));
    addRow(QStringLiteral("Fade time"), seconds("lookFadeInMs", &PianoLook::fadeInMs, 60, 800), QStringLiteral("How many seconds a note takes to appear"),
           [](const PianoLook& l) { return l.fadeIn; }, true);
    addRow(QStringLiteral("Direction"), list("lookMotion", &PianoLook::motion, {"Notes fall down", "Notes rise up"},
                                             {"The next notes fall onto their keys.", "Every key you hear sends its note up."}));
    addRow(QStringLiteral("Speed of the notes"), slider("lookFallSpeed", &PianoLook::fallSpeed, 50, 250, QStringLiteral("%")),
           QStringLiteral("Only how fast they move here. The music keeps its tempo"));
    startGroup();
    addRow(QStringLiteral("Background color"), color("lookBackground", &PianoLook::background, [](const PianoLook& l) {
               PianoLook plain = l;
               plain.background = QColor();
               return PianoPainter::laneColor(plain);
           }, QStringLiteral("Auto")));
}

void LookPanel::buildLetters() {
    const Shown letters = [](const PianoLook& l) { return l.noteLabels; };
    const QStringList names{QStringLiteral("Key to press"), QStringLiteral("Note name")};
    const QStringList told{QStringLiteral("The key that shhh presses for the note, like t or 8."), QStringLiteral("The name of the note, like C4 or F#4.")};
    addRow(QStringLiteral("Letters on the notes"), toggle("lookNoteLabels", &PianoLook::noteLabels), QStringLiteral("See which key comes next before the note lands"));
    addRow(QStringLiteral("Show"), list("lookNoteLabelNames", &PianoLook::noteLabelNames, names, told), {}, letters, true);
    addRow(QStringLiteral("Where"), list("lookNoteLabelPlace", &PianoLook::noteLabelPlace, {"Bottom of the note", "Middle of the note"}), {}, letters, true);
    addRow(QStringLiteral("Letter size"), slider("lookNoteLabelSize", &PianoLook::noteLabelSize, 60, 160, QStringLiteral("%")),
           QStringLiteral("Big notes have big letters. This makes all letters bigger or smaller"), letters, true);
    addRow(QStringLiteral("Font"), list("lookNoteLabelFont", &PianoLook::noteLabelFont, {"Same as my sheets", "Same as the app"},
                                        {"l, I and 1 look different, so you can't mix them up.", "The font of the buttons and menus."}), {}, letters, true);
    addRow(QStringLiteral("Boldness"), list("lookNoteLabelWeight", &PianoLook::noteLabelWeight, {"Normal", "A little bold", "Bold", "Very bold"}), {}, letters, true);
    addRow(QStringLiteral("Letter color"), color("lookNoteLabelColor", &PianoLook::noteLabelColor, [](const PianoLook& l) {
               return PianoKeys::inkOn(PianoPainter::noteColor(l, 24, SyntaxRole::ChordNote));
           }, QStringLiteral("Auto")), QStringLiteral("Auto picks dark or light letters, whichever you can read better"), letters, true);
    startGroup();
    addRow(QStringLiteral("Names on the C keys"), toggle("lookOctaves", &PianoLook::octaveLabels), QStringLiteral("C3, C4 and so on. They help you find your way on the piano"));
    addRow(QStringLiteral("Letters on played keys"), toggle("lookSoundingLabels", &PianoLook::soundingLabels), QStringLiteral("Only as long as a key is lit"));
    addRow(QStringLiteral("Letters on the other keys"), toggle("lookOtherLabels", &PianoLook::otherLabels), QStringLiteral("All the time, also when a key isn't played"));
    addRow(QStringLiteral("Show"), list("lookKeyLabelNames", &PianoLook::keyLabelNames, names + QStringList{QStringLiteral("Both")}, told + QStringList{QStringLiteral("The key to press and the name of the note.")}),
           {}, [](const PianoLook& l) { return l.soundingLabels || l.otherLabels; }, true);
    startGroup();
    addRow(QStringLiteral("Names under the piano"), toggle("lookNoteStrip", &PianoLook::noteStrip), QStringLiteral("A thin strip with the names of the notes you hear"));
}

void LookPanel::buildLights() {
    const Shown lit = [](const PianoLook& l) { return l.keyLight; };
    addRow(QStringLiteral("Light up played keys"), toggle("lookKeyLight", &PianoLook::keyLight), QStringLiteral("A key lights up as long as its note lasts"));
    addRow(QStringLiteral("Light color"), list("lookLightColors", &PianoLook::lightColors, {"Same as the note", "One color"}), {}, lit, true);
    addRow(QStringLiteral("Color of the light"), color("lookLightColor", &PianoLook::lightColor, [](const PianoLook&) { return Theme::p().pianoKeys; }, QStringLiteral("Theme")),
           {}, [](const PianoLook& l) { return l.keyLight && l.lightColors == PianoLook::OwnLight; }, true);
    startGroup();
    const Shown beams = [](const PianoLook& l) { return l.beams; };
    addRow(QStringLiteral("Light beams above keys"), toggle("lookBeams", &PianoLook::beams), QStringLiteral("A beam of light goes up from every played key"));
    addRow(QStringLiteral("Beam brightness"), slider("lookBeamIntensity", &PianoLook::beamIntensity, 5, 100, QStringLiteral("%")), {}, beams, true);
    addRow(QStringLiteral("Beam height"), slider("lookBeamHeight", &PianoLook::beamHeight, 10, 100, QStringLiteral("%")), QStringLiteral("At 100% it reaches the top"), beams, true);
    addRow(QStringLiteral("After the note"), list("lookBeamFade", &PianoLook::beamFade, {"Beam stops at once", "Beam fades quickly", "Beam fades slowly"}), {}, beams, true);
    startGroup();
    const Shown line = [](const PianoLook& l) { return l.line; };
    addRow(QStringLiteral("Line above the keys"), toggle("lookLine", &PianoLook::line), QStringLiteral("Shows exactly where the notes land"));
    addRow(QStringLiteral("Line color"), color("lookLineColor", &PianoLook::lineColor, [](const PianoLook& l) {
               return PianoPainter::laneColor(l).lightnessF() < 0.5 ? QColor(Qt::white) : QColor(Qt::black);
           }, QStringLiteral("Auto")), {}, line, true);
    addRow(QStringLiteral("Line brightness"), slider("lookLineBrightness", &PianoLook::lineBrightness, 5, 100, QStringLiteral("%")), {}, line, true);
    addRow(QStringLiteral("Line thickness"), slider("lookLineThickness", &PianoLook::lineThickness, 1, 6, {}), {}, line, true);
    startGroup();
    const Shown sparks = [](const PianoLook& l) { return l.sparks; };
    addRow(QStringLiteral("Sparks when notes land"), toggle("lookSparks", &PianoLook::sparks));
    addRow(QStringLiteral("Spark brightness"), slider("lookSparkIntensity", &PianoLook::sparkIntensity, 10, 100, QStringLiteral("%")), QStringLiteral("Brighter sparks also fly higher"), sparks, true);
    addRow(QStringLiteral("How many"), list("lookSparkCount", &PianoLook::sparkCount, {"A few", "Some", "A lot"}), {}, sparks, true);
}

void LookPanel::buildKeys() {
    addRow(QStringLiteral("Key style"), list("lookKeyStyle", &PianoLook::keyStyle, PianoLook::keyStyleNames(), PianoLook::keyStyleDescriptions()));
    addRow(QStringLiteral("Key colors"), list("lookKeyColors", &PianoLook::keyColors, {"Same as the theme", "Real piano", "All dark"},
                                              {"Light and dark keys in the colors of your theme.", "Warm white and black, like a real piano.", "Black keys and almost black keys."}));
    auto usual = [](bool black) {
        return [black](const PianoLook& l) {
            const PianoKeys::Faces c = PianoKeys::faces(l.keyColors);
            return black ? c.black : c.white;
        };
    };
    addRow(QStringLiteral("White key color"), color("lookWhiteKeys", &PianoLook::whiteKeys, usual(false), QStringLiteral("Auto")));
    addRow(QStringLiteral("Black key color"), color("lookBlackKeys", &PianoLook::blackKeys, usual(true), QStringLiteral("Auto")));
    startGroup();
    addRow(QStringLiteral("Key height"), slider("lookKeySize", &PianoLook::keySize, 40, 250, QStringLiteral("%")), QStringLiteral("Taller keys leave less space for the notes"));
    addRow(QStringLiteral("Round corners"), slider("lookKeyRoundness", &PianoLook::keyRoundness, 0, 200, QStringLiteral("%")), QStringLiteral("0% is square"));
    addRow(QStringLiteral("Key visibility"), slider("lookKeyOpacity", &PianoLook::keyOpacity, 30, 100, QStringLiteral("%")), QStringLiteral("At a low value the keys fade into the background"));
    startGroup();
    addRow(QStringLiteral("How deep keys go"), slider("lookPressDepth", &PianoLook::pressDepth, 0, 200, QStringLiteral("%")), QStringLiteral("How far a key moves down when it is played"));
    addRow(QStringLiteral("Light goes out in"), seconds("lookRelease", &PianoLook::releaseMs, 40, 600), QStringLiteral("How many seconds the light takes to go out when the note is over"));
    addRow(QStringLiteral("Keys stay lit"), list("lookKeyHold", &PianoLook::keyHold, {"For the whole note", "Only while pressed"},
                                                 {"Until the note is over, like on a real piano.", "shhh presses most keys only for a moment, so this is a short flash."}));
}

void LookPanel::place() {
    QWidget* win = parentWidget();
    if (!win || !m_anchor) return;
    const int width = kWidth + 2 * kShadow;
    const int right = m_edge ? m_edge->mapTo(win, QPoint(m_edge->width(), 0)).x() : win->width();
    const int top = m_anchor->mapTo(win, QPoint(0, m_anchor->height())).y() + 2;
    const int room = std::max(220, win->height() - top - 6);
    if (m_content->layout()) m_content->layout()->activate();
    const int wanted = std::max(m_content->sizeHint().height(), m_content->minimumSizeHint().height()) + (kShadow - 4) + (kShadow + 2);
    const int h = std::min(wanted, room);
    const int x = std::clamp(right + kShadow - width, 4 - kShadow, std::max(4 - kShadow, win->width() - width + kShadow - 4));
    setGeometry(x, top - int(std::round(8 * (1 - m_shown))), width, h);
}

void LookPanel::popup() {
    m_closing = false;
    place();
    show();
    raise();
    setFocus(Qt::PopupFocusReason);
    m_tween->to(m_shown, 1.0);
}

void LookPanel::dismiss() {
    if (m_closing) return;
    m_closing = true;
    qApp->removeEventFilter(this);
    PianoLooks::instance().flush();
    emit closed();
    if (!m_fade) {
        m_fade = new QGraphicsOpacityEffect(this);
        m_fade->setOpacity(m_shown);
        setGraphicsEffect(m_fade);
    }
    m_tween->to(m_shown, 0.0, 130);
}

void LookPanel::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF body = QRectF(rect()).adjusted(kShadow, kShadow - 4, -kShadow, -(kShadow + 2));
    p.setPen(Qt::NoPen);
    for (int i = kShadow; i > 0; i -= 2) {
        p.setBrush(withAlpha(Qt::black, (t.dark ? 0.045 : 0.018)));
        p.drawRoundedRect(body.adjusted(-i / 2.0, -i / 4.0, i / 2.0, i * 0.8), Corner::Popover + i / 2.0, Corner::Popover + i / 2.0);
    }
    Glass::instance().paint(p, this, body.adjusted(0.5, 0.5, -0.5, -0.5), Corner::Popover, boxColor(t), mix(t.borderStrong, t.borderHover, t.dark ? 0.35 : 0.0), Glass::Layer::Floating);
}

bool LookPanel::eventFilter(QObject* o, QEvent* e) {
    if (o == m_content && e->type() == QEvent::LayoutRequest) {
        QTimer::singleShot(0, this, [this] { if (!m_closing) place(); });
        return false;
    }
    if (m_closing) return false;
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto* w = qobject_cast<QWidget*>(o);
        if (!w || w == this || isAncestorOf(w) || w->window() != window()) break;
        if (m_anchor && (w == m_anchor || m_anchor->isAncestorOf(w))) break;
        if (std::any_of(m_keepOpen.cbegin(), m_keepOpen.cend(), [w](const QPointer<QWidget>& k) { return k && (k == w || k->isAncestorOf(w)); })) break;
        dismiss();
        break;
    }
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape && isVisible() && !QApplication::activePopupWidget()) {
            dismiss();
            return true;
        }
        break;
    case QEvent::Resize:
        if (o == parentWidget()) place();
        break;
    case QEvent::Hide:
        if (o == m_anchor) dismiss();
        break;
    default:
        break;
    }
    return false;
}
