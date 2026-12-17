#include "GlassSection.h"
#include "Pages.h"
#include "core/Bus.h"
#include "ui/Glass.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace {
// The nine places a cropped picture can keep in view.
const QStringList kPositions = {"Center", "Top", "Bottom", "Left", "Right", "Top left", "Top right", "Bottom left", "Bottom right"};
QPair<int, int> focusOf(int i) {
    static const QPair<int, int> at[] = {{50, 50}, {50, 0}, {50, 100}, {0, 50}, {100, 50}, {0, 0}, {100, 0}, {0, 100}, {100, 100}};
    return at[std::clamp(i, 0, 8)];
}
int positionOf(int x, int y) {
    for (int i = 0; i < 9; ++i)
        if (focusOf(i) == qMakePair(x, y)) return i;
    return 0;
}
} // namespace

// ============================================================== GlassPreview
GlassPreview::GlassPreview(QWidget* parent) : QWidget(parent) {
    setObjectName("glassPreview");
    setMinimumSize(240, 150);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setFixedHeight(190);
    auto repaint = [this] { update(); };
    connect(&Glass::instance(), &Glass::changed, this, repaint);
    connect(&Glass::instance(), &Glass::frameChanged, this, repaint);
    connect(&Theme::instance(), &Theme::changed, this, repaint);
}

void GlassPreview::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    Glass& g = Glass::instance();
    const Palette& in = Theme::instance().base();
    const Palette t = g.adjust(in);   // as glass shows it, even while it's off
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    using Layer = Glass::Layer;
    g.paintSample(p, r, 10, rect(), in, in.bg, Layer::Chrome);
    auto control = [&](const QColor& c) { return g.tint(c, Layer::Control, in); };
    // The sidebar: a few entries, one chosen.
    const double side = std::min(120.0, width() * 0.24);
    for (int i = 0; i < 5; ++i) {
        const QRectF item(12, 34 + i * 22, side - 24, 14);
        if (i == 1) roundRect(p, item.adjusted(-4, -4, 4, 4), 6, control(t.raised));
        p.fillRect(QRectF(item.left(), item.center().y() - 2, item.width() * (0.5 + 0.08 * (i % 3)), 4), withAlpha(i == 1 ? t.text : t.text2, 0.8));
    }
    p.fillRect(QRectF(12, 14, 34, 6), withAlpha(t.accent, 0.9));
    // The workspace, two cards on it, and a menu over them.
    const QRectF ws(side, 10, width() - side - 10, height() - 20);
    roundRect(p, ws, 9, g.tint(t.sheet, Layer::Workspace, in), t.border);
    const double cw = (ws.width() - 36) / 2;
    for (int i = 0; i < 2; ++i) {
        const QRectF card(ws.left() + 12 + i * (cw + 12), ws.top() + 34, cw, ws.height() - 46);
        roundRect(p, card, 8, g.tint(t.panel, Layer::Card, in), t.border);
        if (t.edgeLight > 0) {
            p.save();
            p.setClipRect(QRectF(card.left(), card.top(), card.width(), 6));
            roundRect(p, card, 8, QColor(), withAlpha(Qt::white, t.edgeLight));
            p.restore();
        }
        p.fillRect(QRectF(card.left() + 12, card.top() + 14, card.width() * 0.5, 6), withAlpha(t.text, 0.9));
        for (int l = 0; l < 3; ++l)
            p.fillRect(QRectF(card.left() + 12, card.top() + 32 + l * 13, card.width() * (0.7 - 0.12 * l), 4), withAlpha(t.text2, 0.7));
        roundRect(p, QRectF(card.left() + 12, card.bottom() - 26, 50, 16), 5, t.accent);
        roundRect(p, QRectF(card.left() + 68, card.bottom() - 26, 42, 16), 5, control(t.raised), t.borderStrong);
    }
    p.fillRect(QRectF(ws.left() + 14, ws.top() + 14, ws.width() * 0.3, 7), withAlpha(t.text, 0.95));
    if (const QRectF menu(ws.right() - 112, ws.top() + 12, 100, 74); ws.width() > 260) {
        g.paintSample(p, menu, 8 * t.radius, rect(), in, in.menu, Layer::Floating);
        roundRect(p, menu, 8, QColor(), t.borderStrong);
        roundRect(p, QRectF(menu.left() + 5, menu.top() + 6, menu.width() - 10, 18), 5, t.hover);
        for (int i = 0; i < 3; ++i)
            p.fillRect(QRectF(menu.left() + 13, menu.top() + 13 + i * 21, 58 - 12 * i, 4), withAlpha(i ? t.text2 : t.text, 0.85));
    }
    roundRect(p, r, 10, QColor(), t.borderStrong);
    // Off: it says so, over the corner.
    if (!g.active()) {
        const QString note = QStringLiteral("Preview · Glass is off");
        p.setFont(uiFont(11, QFont::Medium));
        const QRectF pill(width() - 10 - p.fontMetrics().horizontalAdvance(note) - 16, height() - 30, p.fontMetrics().horizontalAdvance(note) + 16, 20);
        roundRect(p, pill, 10, withAlpha(t.menu, 0.92), t.borderStrong);
        p.setPen(t.text2);
        p.drawText(pill, Qt::AlignCenter, note);
    }
}

// ============================================================== GlassSection
QString GlassSection::named(const char* name) const {
    return m_place == Place::Editor ? QStringLiteral("editor-") + QLatin1String(name) : QString::fromLatin1(name);
}

GlassSection::GlassSection(Place place, QWidget* parent) : QWidget(parent), m_place(place) {
    setObjectName(named("glassSettings"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* group = new SettingsGroup("Glass and background");
    v->addWidget(group);
    Glass& g = Glass::instance();
    const GlassSettings s = g.settings();
    auto heading = [group](const QString& text) {
        auto* box = new QWidget;
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(20, 14, 20, 4);
        bv->addWidget(makeLabel(text.toUpper(), 11, QFont::DemiBold, "3", false, false, 0.6));
        group->add(box);
        return box;
    };

    m_enabled = new Toggle(s.enabled);
    m_enabled->setObjectName(named("glassEnabled"));
    connect(m_enabled, &QAbstractButton::toggled, this, [](bool on) {
        GlassSettings n = Glass::instance().settings();
        n.enabled = on;
        Glass::instance().setSettings(n);
        toast(on ? QStringLiteral("Glass on") : QStringLiteral("Glass off"), "sparkle");
    });
    group->add(new SettingRow("Glass", place == Place::Editor
        ? "Shared by every theme, on the app at once: it isn't part of the theme you save. Off by default."
        : "Surfaces turn see-through over a backdrop: your picture, or the theme's own colors. Your theme itself doesn't change. Off by default.", m_enabled));

    // The preview, and the honest part: what can and can't be see-through.
    {
        auto* box = new QWidget;
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(20, 6, 20, 12);   // level with the rows
        bv->setSpacing(8);
        if (place == Place::Settings) {
            m_preview = new GlassPreview;
            bv->addWidget(m_preview);
        }
        auto* note = makeLabel(QStringLiteral("The glass shows shhh's own backdrop: your picture or the theme's colors. Menus, notifications, the Control Panel and "
                                              "floaters carry their own piece of it, so whatever is behind them never shows through their text. Other apps "
                                              "aren't shown behind shhh, and the sheet and note editors stay solid."),
                               12, QFont::Normal, "3", true);
        note->setObjectName(named("glassNote"));
        bv->addWidget(note);
        group->add(box);
    }

    // A look to start from.
    {
        auto* flow = new ChipFlow;
        flow->setObjectName(named("glassLooks"));
        flow->setSpacing(6, 6);
        for (const GlassSettings::Look& look : GlassSettings::looks()) {
            auto* chip = new Chip(QString::fromLatin1(look.name), QString());
            chip->setObjectName(named("glassLook-") + QString::fromLatin1(look.name));
            chip->setCheckable(true);
            chip->setToolTip(QString::fromUtf8(look.description));
            const int i = int(m_looks.size());
            connect(chip, &QAbstractButton::clicked, this, [this, i] {
                GlassSettings n = Glass::instance().settings();
                n.use(GlassSettings::looks()[i]);
                Glass::instance().setSettings(n);
                sync();   // (the one already in use stays checked)
            });
            m_looks << chip;
            flow->add(chip);
        }
        auto* box = new QWidget;
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(20, 16, 20, 16);
        bv->setSpacing(3);
        bv->addWidget(makeLabel("Look", 13, QFont::Medium));
        m_lookNote = makeLabel("", 12, QFont::Normal, "3", true);
        m_lookNote->setObjectName(named("glassLookNote"));
        bv->addWidget(m_lookNote);
        bv->addSpacing(7);
        bv->addWidget(flow);
        group->add(box);
        m_glassRows << box;
    }

    // Each property: a slider and its value, shown live while dragged.
    const GlassSettings d = GlassSettings::defaults();
    auto slider = [this, group](const char* key, const QString& title, const QString& description, int GlassSettings::* member,
                                int lo, int hi, int step, int def) {
        auto* bar = new Slider(lo, hi, Glass::instance().settings().*member, step);
        bar->setObjectName(named(key));
        bar->setAccessibleName(title);
        bar->setDefaultValue(def);
        bar->setToolTip(QStringLiteral("Double-click: back to the default, %1%").arg(def));
        auto* number = makeLabel("", 12, QFont::Medium, "2");
        number->setFixedWidth(40);
        number->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto show = [number](int v) { number->setText(QStringLiteral("%1%").arg(v)); };
        show(bar->value());
        connect(bar, &Slider::valueChanged, this, [member, show](int value) {
            show(value);
            GlassSettings n = Glass::instance().settings();
            n.*member = value;
            Glass::instance().setSettings(n, true);
        });
        connect(bar, &Slider::committed, this, [] { Glass::instance().commit(); });
        m_syncers << [bar, member, show] {
            const int v = Glass::instance().settings().*member;
            bar->setValue(v, false);
            show(v);
        };
        auto* both = new QWidget;
        auto* h = new QHBoxLayout(both);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(6);
        h->addWidget(bar);
        h->addWidget(number);
        auto* row = new SettingRow(title, description, both);
        group->add(row);
        return row;
    };
    m_glassRows << heading("Material")
                << slider("glassOverall", "Strength", "All of the glass at once: at 0%, shhh looks as its theme does.", &GlassSettings::overall, 0, 100, 10, d.overall)
                << slider("glassTransparency", "Transparency", "How much of the backdrop shows through. Text stays readable at any setting.",
                          &GlassSettings::transparency, 0, 100, 10, d.transparency)
                << slider("glassIntensity", "Frost", "Clear to milky.", &GlassSettings::intensity, 0, 100, 10, d.intensity)
                << heading("Edges and light")
                << slider("glassBorders", "Borders", "The lines around surfaces: fainter or stronger.", &GlassSettings::borders, 0, 100, 10, d.borders)
                << slider("glassHighlights", "Highlights", "The light along the top of surfaces.", &GlassSettings::highlights, 0, 100, 10, d.highlights);

    // The picture.
    heading("Background");
    {
        auto* controls = new QWidget;
        auto* h = new QHBoxLayout(controls);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(8);
        auto* choose = new Button(QStringLiteral("Choose picture…"), "image", Button::Secondary, true);
        choose->setObjectName(named("glassChoosePicture"));
        connect(choose, &QAbstractButton::clicked, this, &GlassSection::choosePicture);
        auto* remove = new Button(QStringLiteral("Remove"), "x", Button::Ghost, true);
        remove->setObjectName(named("glassRemovePicture"));
        remove->setToolTip(QStringLiteral("Back to the theme's own colors (your original file isn't touched)"));
        connect(remove, &QAbstractButton::clicked, this, [] { Glass::instance().clearPicture(); });
        m_remove = remove;
        h->addWidget(choose);
        h->addWidget(remove);
        auto* row = new SettingRow("Background picture", "PNG, JPEG, WebP or GIF (an animated GIF moves). shhh keeps a copy of its own.", controls);
        m_pictureInfo = row->descriptionLabel();
        m_pictureInfo->setObjectName(named("glassPictureInfo"));
        group->add(row);
    }
    {
        auto* controls = new ChipFlow;
        controls->setSpacing(8, 8);
        m_fit = new SegmentedControl({"Fill", "Fit", "Center"}, int(s.fit));
        m_fit->setObjectName(named("glassFit"));
        m_fit->setOptionTips({"Covers the window; what doesn't fit its shape is past the edges", "The whole picture shows, its own colors carried on around it",
                              "At its own size in the middle, or smaller where the window is smaller"});
        connect(m_fit, &SegmentedControl::changed, this, [](int i) {
            GlassSettings n = Glass::instance().settings();
            n.fit = GlassSettings::Fit(i);
            Glass::instance().setSettings(n);
        });
        m_position = new Dropdown(kPositions, kPositions.value(positionOf(s.focusX, s.focusY)));
        m_position->setObjectName(named("glassPosition"));
        m_position->setToolTip(QStringLiteral("The part of the picture kept in view"));
        connect(m_position, &Dropdown::changed, this, [this] {
            GlassSettings n = Glass::instance().settings();
            const auto f = focusOf(m_position->currentIndex());
            n.focusX = f.first;
            n.focusY = f.second;
            Glass::instance().setSettings(n);
        });
        controls->add(m_fit);
        controls->add(m_position);
        auto* box = new QWidget;
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(20, 16, 20, 16);
        bv->setSpacing(3);
        bv->addWidget(makeLabel("Placement", 13, QFont::Medium));
        bv->addWidget(makeLabel("Follows the window's size, and never stretches: the picture keeps its shape.", 12, QFont::Normal, "3", true));
        bv->addSpacing(7);
        bv->addWidget(controls);
        group->add(box);
        m_pictureRows << box;
    }
    m_pictureRows << slider("glassScale", "Scale", "Larger or smaller than its placement makes it.", &GlassSettings::scale, 50, 200, 25, 100)
                  << slider("glassBlur", "Blur", "How soft the picture is behind the glass.", &GlassSettings::blur, 0, 100, 10, d.blur)
                  << slider("glassDim", "Dimming", "The picture darkened (lightened, in a light theme). Never less than keeps text readable.",
                            &GlassSettings::dim, 0, 100, 10, d.dim);
    {
        m_animate = new Toggle(s.animate);
        m_animate->setObjectName(named("glassAnimate"));
        connect(m_animate, &QAbstractButton::toggled, this, [](bool on) {
            GlassSettings n = Glass::instance().settings();
            n.animate = on;
            Glass::instance().setSettings(n);
        });
        auto* row = new SettingRow("Animate the GIF",
            "It moves only while shhh is in front (it holds still behind your game, sparing the processor), at most about 12 frames a second.", m_animate);
        m_animateRow = row;
        group->add(row);
    }

    auto* reset = new Button(QStringLiteral("Reset glass"), "undo", Button::Secondary, true);
    reset->setObjectName(named("glassReset"));
    connect(reset, &QAbstractButton::clicked, this, [this] {
        if (!Library::confirm(this, QStringLiteral("Reset glass"), QStringLiteral("Put Glass back as it came?"),
                              QStringLiteral("Glass turns off, every setting returns to its default and the background picture is removed "
                                             "(shhh's copy; your original isn't touched). Your theme stays as it is."),
                              QStringLiteral("Reset")))
            return;
        Glass::instance().reset();
        toast(QStringLiteral("Glass reset"), "undo");
    });
    group->add(new SettingRow("Reset", "Every Glass setting back to its default, and no picture.", reset));

    connect(&Glass::instance(), &Glass::changed, this, [this] { if (isVisible()) sync(); });
    sync();
}

void GlassSection::showEvent(QShowEvent* e) {
    sync();   // (changed in the other place meanwhile, maybe)
    QWidget::showEvent(e);
}

void GlassSection::choosePicture() {
    QString path;
    if (askPicture) path = askPicture();
    else
        path = QFileDialog::getOpenFileName(this, QStringLiteral("Choose a background picture"),
                                            QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), Glass::fileFilter());
    if (path.isEmpty()) return;
    QString err;
    if (!Glass::instance().setPicture(path, &err)) { notifyError(err); return; }
    if (!Glass::instance().active()) {
        toast(QStringLiteral("Picture chosen — turn Glass on to see it behind shhh"), "image");
        return;
    }
    toast(QStringLiteral("Background picture set"), "image");
}

void GlassSection::sync() {
    Glass& g = Glass::instance();
    const GlassSettings& s = g.settings();
    m_enabled->setCheckedSilently(s.enabled);
    m_fit->setIndex(int(s.fit), false);
    m_position->setCurrent(kPositions.value(positionOf(s.focusX, s.focusY)), false);
    m_animate->setCheckedSilently(s.animate);
    for (const auto& f : m_syncers) f();
    const int look = s.lookIndex();
    for (int i = 0; i < m_looks.size(); ++i) {
        const QSignalBlocker quiet(m_looks[i]);
        m_looks[i]->setChecked(i == look);
    }
    auto say = [](QLabel* label, const QString& text) { if (label->text() != text) label->setText(text); };   // (no new layout for the same words)
    say(m_lookNote, look >= 0 ? QString::fromUtf8(GlassSettings::looks()[look].description) : QStringLiteral("Your own mix. A look replaces the sliders' values, not your picture."));
    const bool picture = !s.picture.isEmpty();
    m_remove->setVisible(picture);
    QString info = g.pictureInfo();
    if (!g.pictureNote().isEmpty() && !info.contains(g.pictureNote())) info += QStringLiteral(" — ") + g.pictureNote();
    say(m_pictureInfo, picture ? info : QStringLiteral("PNG, JPEG, WebP or GIF (an animated GIF moves). shhh keeps a copy of its own. "
                                                          "Placement, scale, blur and dimming are for a picture."));
    // Blur, dimming and placement are the picture's: with none there's nothing for them to change.
    for (QWidget* row : m_pictureRows) row->setEnabled(picture && s.enabled);
    for (QWidget* row : m_glassRows) row->setEnabled(s.enabled);
    m_animateRow->setVisible(g.animatedPicture());
    if (m_preview) m_preview->update();
}
