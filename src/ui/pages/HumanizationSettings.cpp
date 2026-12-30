#include "HumanizationSettings.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "core/Velocity.h"
#include "core/humanize/Studio.h"
#include "ui/Theme.h"
#include "ui/components/Access.h"
#include "ui/components/ConfigPick.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QPainter>
#include <QPointer>
#include <QRandomGenerator>
#include <QSpinBox>
#include <QStandardPaths>
#include <QVBoxLayout>
#include <cmath>

using Humanize::Studio;

namespace {
constexpr int kIndent = 50;

Humanize::SettingsStore& store() { return Humanize::SettingsStore::instance(); }
Humanize::ConfigStore& configs() { return Humanize::ConfigStore::instance(); }

class Reveal : public QWidget {
public:
    explicit Reveal(QWidget* inner) : m_inner(inner) {
        inner->setParent(this);
        inner->installEventFilter(this);
        QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        m_tween = new Tween(this, [this](double v) {
            m_open = v;
            m_inner->setVisible(v > 0);
            updateGeometry();
            place();
        }, 200);
    }
    void open(bool on, bool animate) {
        if (on == m_on) return;
        m_on = on;
        m_tween->to(animate && isVisible() ? m_open : on ? 1 : 0, on ? 1 : 0);
    }
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return int(std::lround(tall(w) * m_open)); }
    QSize sizeHint() const override { return {m_inner->sizeHint().width(), heightForWidth(std::max(width(), m_inner->minimumSizeHint().width()))}; }
    QSize minimumSizeHint() const override { return {m_inner->minimumSizeHint().width(), 0}; }
protected:
    void resizeEvent(QResizeEvent*) override { place(); }
    bool eventFilter(QObject* o, QEvent* e) override {
        if (o == m_inner && e->type() == QEvent::LayoutRequest) {
            updateGeometry();
            place();
        }
        return QWidget::eventFilter(o, e);
    }
private:
    int tall(int w) const {
        const QLayout* l = m_inner->layout();
        return l->hasHeightForWidth() ? l->totalHeightForWidth(w) : l->totalSizeHint().height();
    }
    void place() { m_inner->setGeometry(0, 0, width(), tall(width())); }
    QWidget* m_inner;
    Tween* m_tween;
    double m_open = 1;
    bool m_on = true;
};
}

class HumanizationSettings::Offer : public QWidget {
public:
    explicit Offer(const char* name) {
        setObjectName(QLatin1String(name));
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(12);
        m_text = makeLabel({}, 12, QFont::Normal, "2", true);
        h->addWidget(m_text, 1);
        m_button = new Button({}, {}, Button::Secondary, true);
        m_button->setObjectName(QLatin1String(name) + QStringLiteral("Button"));
        h->addWidget(m_button, 0, Qt::AlignVCenter);
        connect(m_button, &QAbstractButton::clicked, this, [this] { if (m_act) m_act(); });
        hide();
    }
    void say(const QString& text, const QString& button = {}, const std::function<void()>& act = {}) {
        if (m_text->text() != text) m_text->setText(text);
        if (m_button->text() != button) {
            m_button->setText(button);
            m_button->updateGeometry();
        }
        m_act = act;
        m_button->setVisible(!button.isEmpty());
        setVisible(!text.isEmpty());
    }
private:
    QLabel* m_text;
    Button* m_button;
    std::function<void()> m_act;
};

class HumanizationSettings::Section : public QWidget {
public:
    Section(const QString& icon, const QString& title, const QString& text, bool lined) : m_lined(lined) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, lined ? 22 : 0, 0, 0);
        v->setSpacing(0);
        head = new QHBoxLayout;
        head->setSpacing(10);
        auto* mark = new QVBoxLayout;
        mark->setContentsMargins(0, 2, 0, 0);
        mark->addWidget(new IconView(icon, 17, "2"), 0, Qt::AlignTop);
        head->addLayout(mark);
        auto* words = new QVBoxLayout;
        words->setSpacing(2);
        words->addWidget(makeLabel(title, 15, QFont::DemiBold, "1"));
        words->addWidget(makeLabel(text, 12, QFont::Normal, "2", true));
        head->addLayout(words, 1);
        toggle = new Toggle;
        toggle->setAccessibleName(title);
        head->addWidget(toggle, 0, Qt::AlignTop);
        v->addLayout(head);
        auto* inner = new QWidget;
        rows = new QVBoxLayout(inner);
        rows->setContentsMargins(0, 14, 0, 0);
        rows->setSpacing(14);
        body = new Reveal(inner);
        v->addWidget(body);
    }
    QHBoxLayout* head;
    QVBoxLayout* rows;
    Toggle* toggle;
    Reveal* body;
protected:
    void paintEvent(QPaintEvent*) override {
        if (!m_lined) return;
        QPainter p(this);
        p.fillRect(QRectF(0, 0, width(), 1), Theme::p().border);
    }
private:
    bool m_lined;
};

HumanizationSettings::HumanizationSettings(QWidget* parent) : QWidget(parent) {
    setObjectName("humanizationSettings");
    m_all = new QVBoxLayout(this);
    m_all->setContentsMargins(0, 0, 0, 4);
    m_all->setSpacing(20);
    m_shown = store().level();
    m_hidden = makeLabel({}, 12, QFont::Normal, "2", true);
    m_hidden->setObjectName("humanizationHidden");
    buildConfigs();
    m_all->addWidget(m_hidden);
    buildPedal();
    buildVelocity();
    buildRandom();
    buildPianist();
    buildFoot();
    m_all->addStretch(1);
    connect(&Studio::instance(), &Studio::changed, this, &HumanizationSettings::sync);
    connect(&configs(), &Humanize::ConfigStore::listChanged, this, &HumanizationSettings::sync);
    sync();
    m_ready = true;
}

void HumanizationSettings::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    if (m_stale) sync();
}

void HumanizationSettings::sync() {
    m_stale = m_ready && !isVisible();
    if (m_stale) return;
    const Settings& now = store().now();
    const Level level = store().level();
    if (m_undo && now != Settings()) m_undo.reset();
    for (const auto& s : std::as_const(m_syncs)) s(now, level);
    const int hidden = level == Level::Basic ? now.beyondBasic() : level == Level::Advanced ? now.beyondAdvanced() : 0;
    m_hidden->setVisible(hidden > 0);
    m_hidden->setText(QStringLiteral("%1 setting%2 you don't see here %3 changed too. Switch to %4 to see %5.")
                          .arg(hidden).arg(hidden == 1 ? "" : "s", hidden == 1 ? "is" : "are",
                               level == Level::Basic && now.beyondAdvanced() == 0 ? QStringLiteral("Advanced") : QStringLiteral("Expert"), hidden == 1 ? "it" : "them"));
    offers();
    const bool own = !configs().loaded().isEmpty(), changed = configs().changed();
    m_save->setEnabled(!own || changed);
    m_save->setToolTip(!own ? QStringLiteral("Keeps these settings under a name of your own") : changed ? QStringLiteral("Saves your changes in “%1”").arg(configs().loadedName())
                                                                                                       : QStringLiteral("Nothing has changed since “%1” was saved").arg(configs().loadedName()));
    const bool usual = now == Settings();
    m_reset->setText(m_undo ? QStringLiteral("Undo") : QStringLiteral("Reset to Defaults"));
    m_reset->setEnabled(m_undo || !usual);
    m_reset->setToolTip(m_undo ? QStringLiteral("Your own settings come back")
                        : usual ? QStringLiteral("Everything is as it was at first") : QStringLiteral("Pedal, Velocity and MIDI Randomization go back to how they were at first"));
    m_reset->updateGeometry();
    if (level == m_shown) return;
    m_shown = level;
    if (!m_ready || !Theme::motion()) return;
    auto* fade = new QGraphicsOpacityEffect(this);
    fade->setOpacity(0.25);
    setGraphicsEffect(fade);
    auto* tween = new Tween(this, [fade = QPointer<QGraphicsOpacityEffect>(fade)](double v) { if (fade) fade->setOpacity(v); }, 170);
    connect(tween, &Tween::finished, this, [this, tween] {
        setGraphicsEffect(nullptr);
        tween->deleteLater();
    });
    tween->to(0.25, 1);
}

HumanizationSettings::Section* HumanizationSettings::section(const char* name, const QString& icon, const QString& title, const QString& text, const Flag& on) {
    auto* s = new Section(icon, title, text, m_all->count() > 1);
    s->setObjectName(QLatin1String(name) + QStringLiteral("Section"));
    s->toggle->setObjectName(QLatin1String(name));
    connect(s->toggle, &QAbstractButton::toggled, this, [on](bool v) { store().change([&](Settings& a) { on(a) = v; }); });
    m_syncs << [this, s, on](const Settings& now, Level) {
        Settings copy = now;
        const bool v = on(copy);
        if (s->toggle->isChecked() != v) s->toggle->setCheckedSilently(v);
        s->body->open(v, m_ready);
    };
    m_all->addWidget(s);
    return s;
}

ValueControl* HumanizationSettings::slide(const Slide& s, const Number& at, const std::function<void(Settings&, int)>& put) {
    Settings now = store().now();
    auto* c = new ValueControl(s.least, s.most, at(now), s.usual, s.suffix);
    NumberField* field = c->field();
    field->setStep(s.step);
    c->slider()->setSnap(s.step);
    if (!s.before.isEmpty()) field->spin()->setPrefix(s.before);
    if (s.sign) field->setSigned(true);
    if (s.decimals) field->setDecimals(s.decimals);
    if (!s.atLeast.isEmpty()) c->setSpecialValueText(s.atLeast);
    auto* title = makeLabel(s.title, 13, QFont::Medium, "1");
    title->setToolTip(s.tip);
    c->setHeading(title);
    c->setFlush();
    c->slider()->setRangeLabels(s.low, s.high, 11);
    c->slider()->setToolTip(s.tip + QStringLiteral("\n\nDouble-click: back to the default"));
    c->slider()->setObjectName(QLatin1String(s.name) + QStringLiteral("Slider"));
    field->spin()->setObjectName(QLatin1String(s.name));
    nameControl(c, s.title);
    connect(c, &ValueControl::valueChanged, this, [at, put](int v) {
        store().change([&](Settings& a) {
            if (put) put(a, v);
            else at(a) = v;
        });
    });
    m_syncs << [c, at](const Settings& a, Level) {
        Settings copy = a;
        if (const int v = at(copy); c->value() != v) c->setValue(v);
    };
    return c;
}

QWidget* HumanizationSettings::flag(const char* name, const QString& title, const QString& text, const Flag& at, const QString& tip) {
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(12);
    auto* words = new QVBoxLayout;
    words->setSpacing(1);
    words->addWidget(makeLabel(title, 13, QFont::Medium, "1", true));
    words->addWidget(makeLabel(text, 12, QFont::Normal, "3", true));
    h->addLayout(words, 1);
    auto* t = new Toggle;
    t->setObjectName(QLatin1String(name));
    t->setAccessibleName(title);
    h->addWidget(t, 0, Qt::AlignTop);
    row->setToolTip(tip);
    connect(t, &QAbstractButton::toggled, this, [at](bool v) { store().change([&](Settings& a) { at(a) = v; }); });
    m_syncs << [t, at](const Settings& a, Level) {
        Settings copy = a;
        if (const bool v = at(copy); t->isChecked() != v) t->setCheckedSilently(v);
    };
    return row;
}

QWidget* HumanizationSettings::part(const char* name, const Slide& s, const Flag& on, const Number& at) {
    auto* row = new QWidget;
    auto* h = new QHBoxLayout(row);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(kIndent - 36);
    auto* t = new Toggle;
    t->setObjectName(QLatin1String(name));
    t->setAccessibleName(s.title);
    t->setToolTip(s.tip);
    h->addWidget(t, 0, Qt::AlignTop);
    ValueControl* value = slide(s, at);
    h->addWidget(value, 1);
    connect(t, &QAbstractButton::toggled, this, [on](bool v) { store().change([&](Settings& a) { on(a) = v; }); });
    m_syncs << [t, value, on](const Settings& a, Level) {
        Settings copy = a;
        const bool v = on(copy);
        if (t->isChecked() != v) t->setCheckedSilently(v);
        if (value->isEnabled() == v) return;
        value->setEnabled(v);
        for (QWidget* w : {static_cast<QWidget*>(value->findChild<QLabel*>()), static_cast<QWidget*>(value->field())}) {
            if (!w) continue;
            auto* pale = v ? nullptr : new QGraphicsOpacityEffect(w);
            if (pale) pale->setOpacity(0.45);
            w->setGraphicsEffect(pale);
        }
    };
    return row;
}

void HumanizationSettings::add(QVBoxLayout* rows, QWidget* row, Level level, int indent, const std::function<bool(const Settings&)>& when) {
    QWidget* host = row;
    if (indent > 0) {
        host = new QWidget;
        auto* v = new QVBoxLayout(host);
        v->setContentsMargins(indent, 0, 0, 0);
        v->addWidget(row);
    }
    rows->addWidget(host);
    m_syncs << [host, level, when](const Settings& a, Level now) { host->setVisible(int(now) >= int(level) && (!when || when(a))); };
}

void HumanizationSettings::buildConfigs() {
    auto* row = new QWidget;
    row->setObjectName("humanizeConfigRow");
    auto* v = new QVBoxLayout(row);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(7);
    v->addWidget(makeLabel(QStringLiteral("Config"), 13, QFont::Medium, "1"));
    auto* line = new QHBoxLayout;
    line->setSpacing(6);
    line->addWidget(new ConfigPick("humanizeConfig"), 1);
    m_save = new Button(QStringLiteral("Save"), "save", Button::Secondary, true);
    m_save->setObjectName("humanizeConfigSave");
    connect(m_save, &QAbstractButton::clicked, this, [this] { saveConfig(configs().loaded().isEmpty()); });
    line->addWidget(m_save);
    auto* more = new IconButton("more", QStringLiteral("Config actions: save as new, rename, import, export, delete"), 32, 16);
    more->setObjectName("humanizeConfigMore");
    connect(more, &QAbstractButton::clicked, this, [this, more] { showConfigMenu(more); });
    line->addWidget(more);
    v->addLayout(line);
    m_all->addWidget(row);
}

void HumanizationSettings::saveConfig(bool asNew) {
    auto& all = configs();
    if (!asNew) {
        if (all.update()) toast(QStringLiteral("Saved in “%1”").arg(all.loadedName()), "save");
        return;
    }
    const QString base = all.loaded().isEmpty() ? QStringLiteral("My config") : all.loadedName();
    const auto name = Library::askText(this, QStringLiteral("Save as new config"), QStringLiteral("Name"), all.uniqueName(base), QStringLiteral("Save"));
    if (!name || name->isEmpty()) return;
    all.save(*name);
    toast(QStringLiteral("Saved as “%1”").arg(all.loadedName()), "save");
}

void HumanizationSettings::showConfigMenu(QWidget* at) {
    auto& all = configs();
    const QString id = all.loaded(), name = all.loadedName();
    const QString home = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), kind = QStringLiteral("shhh humanization configs (*.json)");
    Menu m(this);
    m.setObjectName("humanizeConfigMenu");
    m.add(QStringLiteral("Save as new config…"), "save", {}, [this] { saveConfig(true); });
    m.add(QStringLiteral("Rename…"), "pen", {}, [this, id, name] {
        const auto to = Library::askText(this, QStringLiteral("Rename config"), QStringLiteral("Name"), name, QStringLiteral("Rename"));
        if (QString err; to && !configs().rename(id, *to, &err)) notifyError(err);
    })->setEnabled(!id.isEmpty());
    m.addSeparator();
    m.add(QStringLiteral("Import…"), "upload", {}, [this, home, kind] {
        const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Import humanization config"), home, kind);
        if (path.isEmpty()) return;
        if (QString err; configs().readFrom(path, &err).isEmpty()) notifyError(err);
        else toast(QStringLiteral("“%1” is loaded").arg(configs().loadedName()), "upload");
    });
    m.add(QStringLiteral("Export…"), "download", {}, [this, home, kind, name] {
        const QString path = QFileDialog::getSaveFileName(window(), QStringLiteral("Export humanization config"), QDir(home).filePath(name + QStringLiteral(".json")), kind);
        if (path.isEmpty()) return;
        if (QString err; !configs().writeTo(path, &err)) notifyError(err);
        else toast(QStringLiteral("Config exported"), "download");
    });
    m.addSeparator();
    m.add(QStringLiteral("Delete…"), "trash", {}, [this, id, name] {
        if (!Library::confirm(this, QStringLiteral("Delete config"), QStringLiteral("Delete “%1”?").arg(name), QStringLiteral("The settings on this page stay as they are."), QStringLiteral("Delete"))) return;
        configs().remove(id);
        toast(QStringLiteral("Deleted “%1”").arg(name), "trash");
    }, true)->setEnabled(!id.isEmpty());
    m.popupBelow(at, true);
}

void HumanizationSettings::buildPedal() {
    using P = Humanize::PedalSettings;
    Section* s = section("humanizePedal", "pedal", QStringLiteral("Pedal"), QStringLiteral("Pressed and lifted by the AI"),
                         [](Settings& a) -> bool& { return a.pedal.on; });
    m_pedalOffer = new Offer("humanizePedalOffer");
    s->rows->addWidget(m_pedalOffer);
    add(s->rows, slide({"humanizePedalAmount", QStringLiteral("Amount of pedal"),
                        QStringLiteral("100% is what the AI plays by itself. Less keeps only the places it's most sure about, more holds the pedal longer."),
                        P::kAmountMin, P::kAmountMax, 100, "%", "Less", "More", 5}, [](Settings& a) -> int& { return a.pedal.amount; }), Level::Basic);
    add(s->rows, slide({"humanizePedalTiming", QStringLiteral("Earlier or later"), QStringLiteral("Moves every press and every lift of the pedal by this much."),
                        -P::kTiming, P::kTiming, 0, " ms", "Earlier", "Later", 5, {}, true}, [](Settings& a) -> int& { return a.pedal.timingMs; }), Level::Advanced);
    add(s->rows, slide({"humanizePedalShortest", QStringLiteral("Shortest change"), QStringLiteral("Presses and lifts shorter than this are left out, so the pedal doesn't flutter."),
                        0, P::kShortest, 60, " ms", "Every change", "Long ones only", 10}, [](Settings& a) -> int& { return a.pedal.shortestMs; }), Level::Advanced);
    auto* choice = new QWidget;
    auto* v = new QVBoxLayout(choice);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(7);
    v->addWidget(makeLabel(QStringLiteral("When it presses"), 13, QFont::Medium, "1"));
    auto* how = new Dropdown({QStringLiteral("Surer than usual here"), QStringLiteral("Only when really sure")});
    how->setObjectName("humanizePedalDecide");
    how->setAccessibleName(QStringLiteral("When it presses"));
    how->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    how->setDescriptions({QStringLiteral("Presses where the AI is surer than it usually is in this sheet. This is how the AI is meant to be used."),
                          QStringLiteral("Presses only where the AI is at least half sure. Good for music a person played in, but a sheet with a strict beat can end up without any pedal.")});
    connect(how, &Dropdown::changed, this, [how] {
        store().change([&](Settings& a) { a.pedal.decide = how->currentIndex() == 1 ? Humanize::Decide::WhenSure : Humanize::Decide::ForPiece; });
    });
    m_syncs << [how](const Settings& a, Level) { how->setCurrent(how->options().value(a.pedal.decide == Humanize::Decide::WhenSure ? 1 : 0), false); };
    v->addWidget(how);
    add(s->rows, choice, Level::Expert);
    add(s->rows, slide({"humanizePedalSteadiness", QStringLiteral("Steadiness"), QStringLiteral("With more steadiness the pedal stays as it is until the AI is clearly sure of a change."),
                        0, 100, 0, "%", "Changes easily", "Holds on", 5}, [](Settings& a) -> int& { return a.pedal.steadiness; }), Level::Expert);
}

void HumanizationSettings::buildVelocity() {
    using V = Humanize::VelocitySettings;
    Section* s = section("humanizeVelocity", "loudness", QStringLiteral("Velocity"), QStringLiteral("The AI decides how loud each note is"),
                         [](Settings& a) -> bool& { return a.velocity.on; });
    m_velocityOffer = new Offer("humanizeVelocityOffer");
    s->rows->addWidget(m_velocityOffer);
    add(s->rows, slide({"humanizeStrength", QStringLiteral("Strength"), QStringLiteral("How much of the AI's loudness is used. At 0% every note keeps the velocity it has in the sheet."),
                        0, 100, 100, "%", "As in the sheet", "All by the AI", 5}, [](Settings& a) -> int& { return a.velocity.strength; }), Level::Basic);
    add(s->rows, slide({"humanizeContrast", QStringLiteral("Contrast"), QStringLiteral("How far soft and loud notes are apart. 100% is how the AI plays it."),
                        0, V::kContrast, 100, "%", "Even", "Dramatic", 5}, [](Settings& a) -> int& { return a.velocity.contrast; }), Level::Advanced);
    add(s->rows, slide({"humanizeLoudness", QStringLiteral("Loudness"), QStringLiteral("Makes every note softer or louder by this much. Velocity goes from 1 to 127."),
                        -V::kLoudness, V::kLoudness, 0, {}, "Softer", "Louder", 1, {}, true}, [](Settings& a) -> int& { return a.velocity.loudness; }), Level::Advanced);
    add(s->rows, slide({"humanizeSmoothing", QStringLiteral("Smoothness"), QStringLiteral("Evens out jumps between notes that follow each other. The long rises and falls stay."),
                        0, 100, 0, "%", "Lively", "Smooth", 5}, [](Settings& a) -> int& { return a.velocity.smoothing; }), Level::Advanced);
    add(s->rows, flag("humanizeEvenChords", QStringLiteral("Even chords"), QStringLiteral("All keys of a chord are equally loud"),
                      [](Settings& a) -> bool& { return a.velocity.evenChords; }, QStringLiteral("Off: the AI may play one key of a chord louder, like the melody on top.")), Level::Advanced);
    add(s->rows, slide({"humanizeSoftest", QStringLiteral("Softest note"), QStringLiteral("No note gets softer than this. Velocity goes from 1 to 127."),
                        1, 127, 1, {}, {}, {}, 1}, [](Settings& a) -> int& { return a.velocity.softest; },
                       [](Settings& a, int v) { a.velocity.softest = v; a.velocity.loudest = std::max(a.velocity.loudest, v); }), Level::Expert);
    add(s->rows, slide({"humanizeLoudest", QStringLiteral("Loudest note"), QStringLiteral("No note gets louder than this. Velocity goes from 1 to 127."),
                        1, 127, 127, {}, {}, {}, 1}, [](Settings& a) -> int& { return a.velocity.loudest; },
                       [](Settings& a, int v) { a.velocity.loudest = v; a.velocity.softest = std::min(a.velocity.softest, v); }), Level::Expert);
}

void HumanizationSettings::buildRandom() {
    using R = Humanize::RandomSettings;
    const QString around = QStringLiteral("± ");
    Section* s = section("humanizeRandom", "wobble", QStringLiteral("MIDI Randomization"), QStringLiteral("Small random timing changes"),
                         [](Settings& a) -> bool& { return a.random.on; });
    auto* shuffle = new IconButton("refresh", QStringLiteral("Shuffle: the next humanization gets other random values"), 26, 15);
    shuffle->setObjectName("humanizeShuffle");
    connect(shuffle, &QAbstractButton::clicked, this, [] {
        store().change([](Settings& a) {
            for (int* seed : {&a.random.drift.seed, &a.random.starts.seed, &a.random.durations.seed}) {
                const int was = *seed;
                *seed = (was + 1 + int(QRandomGenerator::global()->bounded(R::kSeeds - 1))) % R::kSeeds;
            }
        });
        toast(QStringLiteral("Shuffled. Start Humanization to use the new values"), "refresh");
    });
    s->head->insertWidget(2, shuffle, 0, Qt::AlignTop);
    m_syncs << [shuffle](const Settings& a, Level) { shuffle->setVisible(a.random.any()); };
    m_timingOffer = new Offer("humanizeTimingOffer");
    s->rows->addWidget(m_timingOffer);
    const auto drift = [](const Settings& a) { return a.random.drift.on; };
    const auto starts = [](const Settings& a) { return a.random.starts.on; };
    const auto durations = [](const Settings& a) { return a.random.durations.on; };
    const QString seedTip = QStringLiteral("The same number always gives the same random values. Another number gives others.");

    add(s->rows, part("humanizeDrift", {"humanizeDriftAmount", QStringLiteral("Drift"), QStringLiteral("The music slowly runs ahead and falls behind, up to this much."),
                                        0, R::kMost, 20, " ms", {}, {}, 1, around},
                      [](Settings& a) -> bool& { return a.random.drift.on; }, [](Settings& a) -> int& { return a.random.drift.amountMs; }), Level::Basic);
    add(s->rows, slide({"humanizeDriftStep", QStringLiteral("Time between turns"), QStringLiteral("How long the drift goes one way before it turns."),
                        R::kStepMin, R::kStepMax, 1000, " ms", "Quick", "Slow", 250}, [](Settings& a) -> int& { return a.random.drift.stepMs; }), Level::Advanced, kIndent, drift);
    add(s->rows, slide({"humanizeDriftSeed", QStringLiteral("Seed"), seedTip, 0, R::kSeeds - 1, 0, {}, {}, {}, 1}, [](Settings& a) -> int& { return a.random.drift.seed; }),
        Level::Expert, kIndent, drift);

    add(s->rows, part("humanizeStarts", {"humanizeStartsAmount", QStringLiteral("Starts"), QStringLiteral("Every note starts a little early or late, up to this much."),
                                         0, R::kMost, 8, " ms", {}, {}, 1, around},
                      [](Settings& a) -> bool& { return a.random.starts.on; }, [](Settings& a) -> int& { return a.random.starts.amountMs; }), Level::Basic);
    add(s->rows, slide({"humanizeStartsShift", QStringLiteral("Earlier or later"), QStringLiteral("Moves the start of every note by this much."),
                        -R::kMost, R::kMost, 0, " ms", "Earlier", "Later", 5, {}, true}, [](Settings& a) -> int& { return a.random.starts.shiftMs; }), Level::Advanced, kIndent, starts);
    add(s->rows, slide({"humanizeStartsSeed", QStringLiteral("Seed"), seedTip, 0, R::kSeeds - 1, 0, {}, {}, {}, 1}, [](Settings& a) -> int& { return a.random.starts.seed; }),
        Level::Expert, kIndent, starts);

    add(s->rows, part("humanizeDurations", {"humanizeDurationsAmount", QStringLiteral("Durations"), QStringLiteral("Every note lasts a little shorter or longer, up to this much."),
                                            0, R::kMost, 15, " ms", {}, {}, 1, around},
                      [](Settings& a) -> bool& { return a.random.durations.on; }, [](Settings& a) -> int& { return a.random.durations.amountMs; }), Level::Basic);
    add(s->rows, slide({"humanizeDurationsShift", QStringLiteral("Shorter or longer"), QStringLiteral("Makes every note this much shorter or longer."),
                        -R::kMost, R::kMost, 0, " ms", "Shorter", "Longer", 5, {}, true}, [](Settings& a) -> int& { return a.random.durations.shiftMs; }), Level::Advanced, kIndent, durations);
    add(s->rows, slide({"humanizeDurationsScale", QStringLiteral("Length"), QStringLiteral("Stretches the length of every note. 100% leaves it as it is."),
                        0, 200, 100, "%", "Short", "Long", 5}, [](Settings& a) -> int& { return a.random.durations.scale; }), Level::Advanced, kIndent, durations);
    add(s->rows, slide({"humanizeDurationsSeed", QStringLiteral("Seed"), seedTip, 0, R::kSeeds - 1, 0, {}, {}, {}, 1}, [](Settings& a) -> int& { return a.random.durations.seed; }),
        Level::Expert, kIndent, durations);

    add(s->rows, slide({"humanizePower", QStringLiteral("Spread"), QStringLiteral("How the random values are spread. At 1 every value is equally likely. Above 1, small changes are common and large ones rare."),
                        0, R::kPowerMax, 10, {}, "Often large", "Mostly small", 1, {}, false, 1}, [](Settings& a) -> int& { return a.random.power; }), Level::Expert);
    add(s->rows, slide({"humanizeGap", QStringLiteral("Gap to the next note"), QStringLiteral("The least silence before the next note. All the way down, notes may overlap."),
                        -1, R::kMost, 0, " ms", {}, {}, 1, {}, false, 0, QStringLiteral("May overlap")}, [](Settings& a) -> int& { return a.random.gapMs; }), Level::Expert);
    add(s->rows, flag("humanizeLegato", QStringLiteral("Legato"), QStringLiteral("Every note lasts until the next one"), [](Settings& a) -> bool& { return a.random.legato; },
                      QStringLiteral("Works together with Durations.")), Level::Expert, 0, durations);
    add(s->rows, flag("humanizeSamePitch", QStringLiteral("Same key only"), QStringLiteral("The next note is the next one on the same key"),
                      [](Settings& a) -> bool& { return a.random.samePitch; }, QStringLiteral("For Gap to the next note and Legato. Off: the next note on any key counts.")), Level::Expert);
}

void HumanizationSettings::buildPianist() {
    auto* row = new QWidget;
    row->setObjectName("humanizePianistRow");
    auto* v = new QVBoxLayout(row);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(7);
    v->addWidget(new Divider);
    v->addSpacing(13);
    v->addWidget(makeLabel(QStringLiteral("AI pianist"), 15, QFont::DemiBold, "1"));
    v->addWidget(makeLabel(QStringLiteral("Plays the pedal and the velocity"), 12, QFont::Normal, "2", true));
    v->addSpacing(3);
    auto* who = new Dropdown({QStringLiteral("Model 6, recommended"), QStringLiteral("Model 5"), QStringLiteral("Model 7, slower")});
    who->setObjectName("humanizePianist");
    who->setAccessibleName(QStringLiteral("AI pianist"));
    who->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    who->setDescriptions({QStringLiteral("The one its maker uses. Right for most sheets."), QStringLiteral("An earlier one that also learned how deep a pedal is pressed. Its pedal is a little different."),
                          QStringLiteral("A larger one with twice as many layers. It takes three to four times as long.")});
    static constexpr int kModels[] = {6, 5, 7};
    connect(who, &Dropdown::changed, this, [who] { store().change([&](Settings& a) { a.pianist = kModels[std::clamp(who->currentIndex(), 0, 2)]; }); });
    m_syncs << [who](const Settings& a, Level) { who->setCurrent(who->options().value(a.pianist == 5 ? 1 : a.pianist == 7 ? 2 : 0), false); };
    v->addWidget(who);
    add(m_all, row, Level::Expert, 0, [](const Settings& a) { return a.ai(); });
}

void HumanizationSettings::buildFoot() {
    m_reset = new Button(QStringLiteral("Reset to Defaults"), "undo", Button::Ghost, true);
    m_reset->setObjectName("humanizeReset");
    connect(m_reset, &QAbstractButton::clicked, this, [this] {
        const Settings was = store().now();
        const QString config = configs().loaded();
        if (m_undo) {
            const Settings back = *m_undo;
            m_undo.reset();
            configs().follow(m_undoConfig);
            store().set(back);
            return;
        }
        configs().load({});
        m_undo = was;
        m_undoConfig = config;
        sync();
    });
    m_all->addWidget(m_reset, 0, Qt::AlignRight);
}

void HumanizationSettings::offers() {
    using Silent = Studio::Silent;
    auto& prefs = Preferences::instance();
    switch (Studio::pedalSilent()) {
    case Silent::SustainOff:
        m_pedalOffer->say(QStringLiteral("Sustain is off, so you won't hear the pedal."), QStringLiteral("Turn on"), [&prefs] { prefs.setSimulateSustain(true); });
        break;
    case Silent::SustainAlways:
        m_pedalOffer->say(QStringLiteral("Sustain is set to %1, which doesn't follow the pedal.").arg(Preferences::sustainModeName(prefs.sustainMode())),
                          QStringLiteral("Use Pedal"), [&prefs] { prefs.setSustainMode(Preferences::SustainMode::Pedal); });
        break;
    case Silent::NaturalMode:
        m_pedalOffer->say(QStringLiteral("In Natural Mode you play the notes yourself, so the pedal waits for Automatic or Manual."));
        break;
    default: m_pedalOffer->say({});
    }
    const auto change = [](const std::function<void(Velocity::Settings&)>& how) {
        Velocity::Settings v = Velocity::current();
        how(v);
        Preferences::instance().setVelocity(v.toJson());
    };
    switch (Studio::velocitySilent()) {
    case Silent::VelocityOff:
        m_velocityOffer->say(QStringLiteral("Velocity is off in the MIDI settings, so all notes are equally loud."), QStringLiteral("Turn on"),
                             [change] { change([](Velocity::Settings& v) { v.on = true; v.mode = Velocity::Mode::Sheet; }); });
        break;
    case Silent::VelocityElsewhere:
        m_velocityOffer->say(QStringLiteral("The MIDI settings use %1 velocity instead of the sheet's own.").arg(Velocity::modeName(Velocity::current().mode)),
                             QStringLiteral("Use sheet's"), [change] { change([](Velocity::Settings& v) { v.mode = Velocity::Mode::Sheet; }); });
        break;
    case Silent::NoOutput:
        m_velocityOffer->say(QStringLiteral("Heard on a MIDI output, not with key presses."));
        break;
    default: m_velocityOffer->say({});
    }
    if (Studio::timingSilent())
        m_timingOffer->say(QStringLiteral("Note Configuration sets its own pace, so the sheet's timing isn't used."), QStringLiteral("Use it"),
                           [&prefs] { prefs.setOriginalTiming(true); });
    else m_timingOffer->say({});
}
