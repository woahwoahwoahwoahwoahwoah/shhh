#include "ConfigPick.h"
#include "core/Bus.h"
#include "core/humanize/Settings.h"

using Humanize::ConfigStore;
using Humanize::SettingsStore;

ConfigPick::ConfigPick(const char* name, QWidget* parent) : Dropdown({}, {}, {}, parent) {
    setObjectName(QLatin1String(name));
    setAccessibleName(QStringLiteral("Humanization config"));
    setToolTip(QStringLiteral("Loads all humanization settings at once. Default is how shhh comes"));
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(this, &Dropdown::changed, this, [this] {
        auto& configs = ConfigStore::instance();
        if (configs.load(m_ids.value(currentIndex()))) toast(QStringLiteral("“%1” is loaded").arg(configs.loadedName()), "wand");
    });
    connect(&ConfigStore::instance(), &ConfigStore::listChanged, this, &ConfigPick::sync);
    connect(&SettingsStore::instance(), &SettingsStore::changed, this, &ConfigPick::sync);
    sync();
}

void ConfigPick::sync() {
    const auto& configs = ConfigStore::instance();
    QStringList names{ConfigStore::defaultName()};
    m_ids = QStringList{QString()};
    for (const Humanize::Saved& c : configs.all()) {
        names << c.name;
        m_ids << c.id;
    }
    const bool changed = configs.changed();
    const QString now = changed ? QString() : configs.loadedName();
    setPlaceholder(changed ? QStringLiteral("%1, changed").arg(configs.loadedName()) : QString());
    if (names != options() || now != current()) setOptions(names, now);
}
