#include "TargetPicker.h"
#include "core/Bus.h"
#include "core/Input.h"
#include "core/Preferences.h"

TargetPicker::TargetPicker(QWidget* parent) : Dropdown({}, {}, "target", parent) {
    setPlaceholder("Choose the piano game window");
    setAccessibleName("Target window");
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(this, &Dropdown::aboutToOpen, this, &TargetPicker::refresh);
    connect(this, &Dropdown::changed, this, [this] {
        const int i = currentIndex();
        if (i < 0 || i >= m_exes.size()) return;
        const QString exe = m_exes[i];
        Preferences::instance().setTarget(exe, m_titles[i]);
        toast(QStringLiteral("Notes will go to %1").arg(exe), "target");
    });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] {
        const int i = currentIndex();
        const QString shown = i >= 0 && i < m_exes.size() ? m_exes[i] : QString();
        if (shown.compare(Preferences::instance().targetExe(), Qt::CaseInsensitive) != 0) refresh();
    });
    refresh();
}

void TargetPicker::refresh() {
    const auto& prefs = Preferences::instance();
    m_exes.clear();
    m_titles.clear();
    QStringList labels;
    QString current;
    for (const WindowInfo& w : Windows::list()) {
        if (m_exes.contains(w.exe, Qt::CaseInsensitive)) continue;
        const QString label = QStringLiteral("%1 (%2)").arg(w.title.left(40), w.exe);
        m_exes << w.exe;
        m_titles << w.title;
        labels << label;
        if (w.exe.compare(prefs.targetExe(), Qt::CaseInsensitive) == 0) current = label;
    }
    if (current.isEmpty() && !prefs.targetExe().isEmpty()) {
        current = QStringLiteral("%1 (%2, not running)").arg(prefs.targetTitle().left(40), prefs.targetExe());
        m_exes.prepend(prefs.targetExe());
        m_titles.prepend(prefs.targetTitle());
        labels.prepend(current);
    }
    setOptions(labels, current);
}
