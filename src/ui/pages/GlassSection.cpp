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
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <algorithm>

namespace {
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
}

QString GlassSection::named(const char* name) { return QStringLiteral("editor-") + QLatin1String(name); }

void GlassSection::change(const GlassSettings& s, bool moving) {
    if (s == m_now && moving) return;
    m_now = s;
    if (edited) edited(s, moving);
    sync();
}

void GlassSection::setValue(const GlassSettings& now, const GlassSettings& saved, Glass* look) {
    m_now = now;
    m_saved = saved;
    m_look = look;
    sync();
}

GlassSection::GlassSection(QWidget* parent) : QWidget(parent) {
    setObjectName(named("glassSettings"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    auto* group = new SettingsGroup("Glass and background");
    v->addWidget(group);
    const GlassSettings s = m_now;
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
    connect(m_enabled, &QAbstractButton::toggled, this, [this](bool on) {
        GlassSettings n = m_now;
        n.enabled = on;
        change(n);
    });
    group->add(new SettingRow("Glass", "Part of this theme, like its colors: save the theme to keep it. Every theme has its own glass. "
                                       "Off by default.", m_enabled));

    {
        auto* box = new QWidget;
        auto* bv = new QVBoxLayout(box);
        bv->setContentsMargins(20, 6, 20, 12);
        bv->setSpacing(8);
        auto* note = makeLabel(QStringLiteral("The glass shows shhh's own backdrop: your picture or the theme's colors. Menus, notifications, the Control Panel and "
                                              "floaters carry their own piece of it, so whatever is behind them never shows through their text. Other apps "
                                              "aren't shown behind shhh, and the sheet and note editors stay solid."),
                               12, QFont::Normal, "3", true);
        note->setObjectName(named("glassNote"));
        bv->addWidget(note);
        group->add(box);
    }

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
                GlassSettings n = m_now;
                n.use(GlassSettings::looks()[i]);
                change(n);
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

    const GlassSettings d = GlassSettings::defaults();
    auto slider = [this, group](const char* key, const QString& title, const QString& description, int GlassSettings::* member,
                                int lo, int hi, int step, int def) {
        auto* bar = new Slider(lo, hi, m_now.*member, step);
        bar->setObjectName(named(key));
        bar->setAccessibleName(title);
        bar->setDefaultValue(def);
        bar->setToolTip(QStringLiteral("Double-click: back to the default, %1%").arg(def));
        auto* number = makeLabel("", 12, QFont::Medium, "2");
        number->setFixedSize(40, std::max(18, QFontMetrics(number->font()).height() + 2));
        number->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        auto show = [number](int v) { number->setText(QStringLiteral("%1%").arg(v)); };
        show(bar->value());
        connect(bar, &Slider::valueChanged, this, [this, member, show](int value) {
            show(value);
            GlassSettings n = m_now;
            n.*member = value;
            change(n, true);
        });
        connect(bar, &Slider::committed, this, [this] { if (settled) settled(); });
        m_syncers << [this, bar, member, show] {
            const int v = m_now.*member;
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

    heading("Background");
    {
        auto* controls = new ChipFlow;
        controls->setOneRowHint(true);
        controls->setSpacing(8, 8);
        auto* choose = new Button(QStringLiteral("Choose picture…"), "image", Button::Secondary, true);
        choose->setObjectName(named("glassChoosePicture"));
        connect(choose, &QAbstractButton::clicked, this, &GlassSection::choosePicture);
        auto* remove = new Button(QStringLiteral("Remove"), "x", Button::Ghost, true);
        remove->setObjectName(named("glassRemovePicture"));
        remove->setToolTip(QStringLiteral("Back to the theme's own colors (your original file isn't touched)"));
        connect(remove, &QAbstractButton::clicked, this, [this] {
            GlassSettings n = m_now;
            n.picture.clear();
            change(n);
        });
        m_remove = remove;
        controls->add(choose);
        controls->add(remove);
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
        m_fit->setAccessibleName("Picture size");
        m_fit->setOptionTips({"Covers the window; what doesn't fit its shape is past the edges", "The whole picture shows, its own colors carried on around it",
                              "At its own size in the middle, or smaller where the window is smaller"});
        connect(m_fit, &SegmentedControl::changed, this, [this](int i) {
            GlassSettings n = m_now;
            n.fit = GlassSettings::Fit(i);
            change(n);
        });
        m_position = new Dropdown(kPositions, kPositions.value(positionOf(s.focusX, s.focusY)));
        m_position->setObjectName(named("glassPosition"));
        m_position->setAccessibleName("Part of the picture kept in view");
        m_position->setToolTip(QStringLiteral("The part of the picture kept in view"));
        connect(m_position, &Dropdown::changed, this, [this] {
            GlassSettings n = m_now;
            const auto f = focusOf(m_position->currentIndex());
            n.focusX = f.first;
            n.focusY = f.second;
            change(n);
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
        connect(m_animate, &QAbstractButton::toggled, this, [this](bool on) {
            GlassSettings n = m_now;
            n.animate = on;
            change(n);
        });
        auto* row = new SettingRow("Animate the GIF",
            "It moves only while shhh is in front (it holds still behind your game, sparing the processor), at most about 12 frames a second.", m_animate);
        m_animateRow = row;
        group->add(row);
    }

    {
        auto* buttons = new ChipFlow;
        buttons->setOneRowHint(true);
        buttons->setSpacing(8, 8);
        auto* back = new Button(QStringLiteral("Back to saved"), "undo", Button::Ghost, true);
        back->setObjectName(named("glassBackToSaved"));
        back->setToolTip(QStringLiteral("The glass as this theme was last saved"));
        connect(back, &QAbstractButton::clicked, this, [this] {
            if (backToSaved) backToSaved();
            else change(m_saved);
        });
        m_back = back;
        auto* reset = new Button(QStringLiteral("Reset glass"), "undo", Button::Secondary, true);
        reset->setObjectName(named("glassReset"));
        reset->setToolTip(QStringLiteral("Glass off, every setting at its default and no picture, until you save or discard"));
        connect(reset, &QAbstractButton::clicked, this, [this] { change(GlassSettings::defaults()); });
        buttons->add(back);
        buttons->add(reset);
        group->add(new SettingRow("Reset", "Every Glass setting back to its default, and no picture. Like any change, it's kept only when you save the theme.",
                                  buttons));
    }
    sync();
}

void GlassSection::choosePicture() {
    QString path;
    if (askPicture) path = askPicture();
    else
        path = QFileDialog::getOpenFileName(this, QStringLiteral("Choose a background picture"),
                                            QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), Glass::fileFilter());
    if (path.isEmpty()) return;
    QString err;
    const QString name = Glass::importPicture(path, &err);
    if (name.isEmpty()) { notifyError(err); return; }
    GlassSettings n = m_now;
    n.picture = name;
    n.focusX = n.focusY = 50;
    n.scale = 100;
    change(n);
    if (!n.enabled) toast(QStringLiteral("Picture chosen: turn Glass on to see it"), "image");
}

void GlassSection::sync() {
    const GlassSettings& s = m_now;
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
    auto say = [](QLabel* label, const QString& text) { if (label->text() != text) label->setText(text); };
    say(m_lookNote, look >= 0 ? QString::fromUtf8(GlassSettings::looks()[look].description) : QStringLiteral("Your own mix. A look replaces the sliders' values, not your picture."));
    const bool picture = !s.picture.isEmpty();
    m_remove->setVisible(picture);
    m_back->setVisible(m_now != m_saved);
    QString info = m_pictureInfo->text();
    if (m_look && picture) {
        info = m_look->pictureInfo();
        if (!m_look->pictureNote().isEmpty() && !info.contains(m_look->pictureNote())) info += QStringLiteral(": ") + m_look->pictureNote();
    }
    say(m_pictureInfo, picture ? info : QStringLiteral("PNG, JPEG, WebP or GIF (an animated GIF moves). shhh keeps a copy of its own. "
                                                          "Placement, scale, blur and dimming are for a picture."));
    for (QWidget* row : m_pictureRows) row->setEnabled(picture && s.enabled);
    for (QWidget* row : m_glassRows) row->setEnabled(s.enabled);
    if (m_look || !picture) m_animateRow->setVisible(m_look && picture && m_look->animatedPicture());
}
