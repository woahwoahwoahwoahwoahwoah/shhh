#include "HumanizeSheet.h"
#include "core/Bus.h"
#include "core/humanize/Studio.h"

#include <QHBoxLayout>

using Humanize::SettingsStore;
using Humanize::Studio;

HumanizeSheet::HumanizeSheet(const QString& prefix, QWidget* parent) : QWidget(parent) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    m_back = new IconButton("undo", "Back to the original sheet", 28, 14);
    m_back->setObjectName(prefix + QStringLiteral("HumanizeBack"));
    connect(m_back, &QAbstractButton::clicked, this, [] {
        QString why;
        if (Studio::instance().restore(&why)) toast(QStringLiteral("The sheet is back to its original"), "undo");
        else notifyError(why);
    });
    m_go = new Button("Start", {}, Button::Secondary, true);
    m_go->setObjectName(prefix + QStringLiteral("Humanize"));
    connect(m_go, &QAbstractButton::clicked, this, [] {
        auto& studio = Studio::instance();
        QString why;
        if (studio.running()) studio.cancel();
        else if (!studio.start(&why)) notifyError(why);
    });
    h->addWidget(m_back, 0, Qt::AlignVCenter);
    h->addWidget(m_go, 0, Qt::AlignVCenter);
    connect(&Studio::instance(), &Studio::changed, this, &HumanizeSheet::refresh);
    refresh();
}

QString HumanizeSheet::status() {
    const auto& studio = Studio::instance();
    const QString text = studio.statusText();
    if (studio.running()) return studio.progress() > 0 ? QStringLiteral("%1, %2%").arg(text).arg(int(studio.progress() * 100)) : text;
    return studio.loaded() && studio.humanized() && !studio.upToDate() ? text + QStringLiteral(". Your settings have changed since") : text;
}

void HumanizeSheet::refresh() {
    const auto& studio = Studio::instance();
    const bool running = studio.running();
    QString why;
    const bool can = studio.canStart(&why);
    m_go->setText(running ? QStringLiteral("Stop") : QStringLiteral("Start"));
    m_go->updateGeometry();
    m_go->setEnabled(running || can);
    m_go->setToolTip(running ? QStringLiteral("Stop. The sheet stays as it was") : can ? QStringLiteral("Humanize this sheet with the parts below. Playing stops first") : why);
    m_back->setVisible(studio.loaded() && studio.humanized() && !running);
}

HumanizeEvery::HumanizeEvery(const char* name, QWidget* parent) : Toggle(SettingsStore::instance().everySheet(), parent) {
    setObjectName(QLatin1String(name));
    setAccessibleName(title());
    setToolTip(tip());
    connect(this, &QAbstractButton::toggled, this, [](bool on) {
        SettingsStore::instance().setEverySheet(on);
        const bool silent = on && SettingsStore::instance().now().pedal.on && Studio::pedalSilent() == Studio::Silent::SustainOff;
        toast(!on ? QStringLiteral("Sheets are only humanized when you press Start")
              : silent ? QStringLiteral("Every sheet you load is humanized. Turn on Sustain to hear the pedal") : QStringLiteral("Every sheet you load is humanized"), "wand");
    });
    connect(&SettingsStore::instance(), &SettingsStore::changed, this, [this] { setCheckedSilently(SettingsStore::instance().everySheet()); });
}

QString HumanizeEvery::text() { return SettingsStore::instance().everySheet() ? QStringLiteral("As soon as you load it") : QStringLiteral("Only when you press Start"); }

QString HumanizeEvery::tip() {
    return QStringLiteral("On: each sheet is humanized as soon as you load it. Sheets a person really played stay as they are, and so does a sheet you set back to the original");
}
