#include "CompactHumanize.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "core/humanize/Studio.h"
#include "ui/Theme.h"
#include "ui/components/ConfigPick.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QSpinBox>
#include <QVBoxLayout>

using Humanize::ConfigStore;
using Humanize::SettingsStore;
using Humanize::Studio;

CompactHumanize::CompactHumanize(QWidget* parent) : QWidget(parent) {
    using P = Humanize::PedalSettings;
    using R = Humanize::RandomSettings;
    m_all = new QVBoxLayout(this);
    m_all->setContentsMargins(0, 0, 0, 0);
    m_all->setSpacing(0);
    m_config = new BriefRow("Config", "Your saved humanization settings", new ConfigPick("compactHumanizeConfig"), {}, true);
    m_all->addWidget(m_config);
    m_pedal = part("compactHumanizePedal", "Pedal", "Pressed and lifted by the AI", [](Settings& s) -> bool& { return s.pedal.on; });
    slide({"compactHumanizeAmount", "Amount", "100% is what the AI plays by itself. Less keeps only the places it's most sure about, more holds the pedal longer.",
           P::kAmountMin, P::kAmountMax, 100, "%", 5}, [](const Settings& s) { return s.pedal.amount; }, [](Settings& s, int v) { s.pedal.amount = v; });
    part("compactHumanizeVelocity", "Velocity", "How loud each note is, by the AI", [](Settings& s) -> bool& { return s.velocity.on; });
    slide({"compactHumanizeStrength", "Strength", "How much of the AI's loudness is used. At 0% every note keeps the velocity it has in the sheet.",
           0, 100, 100, "%", 5}, [](const Settings& s) { return s.velocity.strength; }, [](Settings& s, int v) { s.velocity.strength = v; });
    part("compactHumanizeRandom", "MIDI Randomization", "Small random timing changes", [](Settings& s) -> bool& { return s.random.on; });
    const auto timing = [this](const char* name, const QString& title, const QString& tip, int usual, auto part) {
        slide({name, title, tip, 0, R::kMost, usual, " ms", 1, true}, [part](const Settings& s) { return (s.random.*part).on ? (s.random.*part).amountMs : 0; },
              [part](Settings& s, int v) {
                  (s.random.*part).on = v > 0;
                  if (v > 0) (s.random.*part).amountMs = v;
              });
    };
    timing("compactHumanizeDrift", "Drift", "The music slowly runs ahead and falls behind, up to this much.", 20, &R::drift);
    timing("compactHumanizeStarts", "Starts", "Every note starts a little early or late, up to this much.", 8, &R::starts);
    timing("compactHumanizeDurations", "Durations", "Every note lasts a little shorter or longer, up to this much.", 15, &R::durations);
    auto* more = new Button("All humanization settings", "settings", Button::Ghost, true);
    more->setObjectName("compactAllHumanize");
    more->setToolTip("Opens Smart Humanization in the full window, with every setting and a picture of the sheet before and after");
    connect(more, &QAbstractButton::clicked, this, [] { navigateTo("humanization"); });
    m_all->addSpacing(2);
    m_all->addWidget(more, 0, Qt::AlignLeft);
    connect(&Studio::instance(), &Studio::changed, this, &CompactHumanize::refresh);
    connect(&ConfigStore::instance(), &ConfigStore::listChanged, this, &CompactHumanize::refresh);
    connect(&Preferences::instance(), &Preferences::changed, this, &CompactHumanize::refresh);
    refresh();
}

BriefRow* CompactHumanize::part(const char* name, const QString& title, const QString& text, const std::function<bool&(Settings&)>& on) {
    auto* t = new Toggle;
    t->setObjectName(QLatin1String(name));
    connect(t, &QAbstractButton::toggled, this, [on](bool v) { SettingsStore::instance().change([&](Settings& s) { on(s) = v; }); });
    auto* row = new BriefRow(title, text, t, "Used the next time you start Humanization");
    m_all->addWidget(row);
    m_partOn = [on](const Settings& s) { Settings copy = s; return on(copy); };
    m_syncs << [t, is = m_partOn](const Settings& s) { if (t->isChecked() != is(s)) t->setCheckedSilently(is(s)); };
    return row;
}

void CompactHumanize::slide(const Slide& s, const std::function<int(const Settings&)>& get, const std::function<void(Settings&, int)>& set) {
    auto* line = new QWidget;
    auto* h = new QHBoxLayout(line);
    h->setContentsMargins(0, 0, 0, 10);
    h->setSpacing(6);
    auto* title = makeLabel(s.title, 12, QFont::Normal, "2");
    title->setFixedWidth(66);
    title->setToolTip(s.tip);
    h->addWidget(title);
    auto* f = new SliderField(s.least, s.most, s.usual, s.usual, s.suffix, std::max(1, (s.most - s.least) / 5));
    f->setObjectName(QLatin1String(s.name));
    f->slider()->setAccessibleName(s.title);
    f->slider()->setSnap(s.step);
    f->setTip(s.tip);
    if (s.around) {
        f->spin()->setPrefix(QStringLiteral("± "));
        f->spin()->setSpecialValueText(QStringLiteral("Off"));
        f->setDecimals(0);
    }
    f->setPlainValue();
    f->spin()->setFixedWidth(QFontMetrics(f->spin()->font()).horizontalAdvance(QStringLiteral("± 125 ms")) + 4);
    if (auto* text = f->spin()->findChild<QLineEdit*>()) text->setTextMargins(0, 0, -2, 0);
    connect(f, &SliderField::valueChanged, this, [set](int v) { SettingsStore::instance().change([&](Settings& a) { set(a, v); }); });
    h->addWidget(f, 1);
    m_all->addWidget(line);
    m_syncs << [line, f, get, on = m_partOn](const Settings& a) {
        line->setVisible(on(a));
        f->setValue(get(a));
    };
}

void CompactHumanize::refresh() {
    const Settings& now = SettingsStore::instance().now();
    for (const auto& sync : std::as_const(m_syncs)) sync(now);
    m_config->setVisible(!ConfigStore::instance().all().isEmpty());
    m_pedal->setDescription(now.pedal.on && Studio::pedalSilent() == Studio::Silent::SustainOff ? QStringLiteral("Turn on Sustain above to hear it") : QStringLiteral("Pressed and lifted by the AI"));
}

QString CompactHumanize::brief() {
    const Settings& s = SettingsStore::instance().now();
    const int on = int(s.pedal.on) + int(s.velocity.on) + int(s.random.any());
    return on ? QStringLiteral("%1 of 3 on").arg(on) : QStringLiteral("Off");
}
