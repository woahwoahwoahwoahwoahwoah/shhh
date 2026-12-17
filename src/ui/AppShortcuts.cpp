#include "AppShortcuts.h"

#include "core/Keys.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "ui/viewer/Floaters.h"

#include <QSettings>
#include <QShortcut>
#include <QWidget>

namespace {
const QString kAnywhere = QStringLiteral("Anywhere in shhh");
const QString kViewer = QStringLiteral("Visual Viewer");
const QString kEditing = QStringLiteral("Visual Viewer, while editing notes");

QKeyCombination first(const QKeySequence& k) { return k.isEmpty() ? QKeyCombination() : k[0]; }

bool isModifierKey(int key) {
    return key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Meta
        || key == Qt::Key_AltGr || key == Qt::Key_unknown || key == 0;
}

QKeySequence withDigit(Qt::KeyboardModifiers mods, int index) {
    return QKeySequence(QKeyCombination(mods, Qt::Key(Qt::Key_0 + (index + 1) % 10)));
}
}

AppShortcuts& AppShortcuts::instance() {
    static AppShortcuts s;
    return s;
}

const QVector<AppShortcuts::Def>& AppShortcuts::all() {
    static const QVector<Def> defs = {
        {"palette", "Command palette — find and run anything", kAnywhere, QKeySequence("Ctrl+K"), true},
        {"pages", "Go to a page (in sidebar order)", kAnywhere, QKeySequence("Ctrl+1"), false, true},
        {"focus", "Focus Mode", kAnywhere, QKeySequence("F11")},
        {"focusAlt", "Focus Mode (second shortcut)", kAnywhere, QKeySequence("Ctrl+Shift+F")},
        {"newSheet", "New sheet", kAnywhere, QKeySequence("Ctrl+N")},
        {"import", "Import sheets", kAnywhere, QKeySequence("Ctrl+O")},
        {"save", "Save the sheet being edited", kAnywhere, QKeySequence("Ctrl+S")},
        {"sidebar", "Show or hide the sidebar", kAnywhere, QKeySequence("Ctrl+B")},
        {"settings", "Settings", kAnywhere, QKeySequence("Ctrl+,")},
        {"viewer.edit", "Edit notes (on or off)", kViewer, QKeySequence("Ctrl+E")},
        {"viewer.undo", "Undo", kEditing, QKeySequence("Ctrl+Z")},
        {"viewer.redo", "Redo", kEditing, QKeySequence("Ctrl+Y")},
        {"viewer.redoAlt", "Redo (second shortcut)", kEditing, QKeySequence("Ctrl+Shift+Z")},
        {"viewer.insert", "Insert a note where the pointer is", kEditing, QKeySequence("Ctrl+Q")},
        {"viewer.duplicate", "Duplicate the selected notes", kEditing, QKeySequence("Ctrl+D")},
        {"viewer.chord", "Make the selected notes a chord", kEditing, QKeySequence("Ctrl+G")},
        {"viewer.earlier", "Move the selected notes earlier", kEditing, QKeySequence("Alt+Left")},
        {"viewer.later", "Move the selected notes later", kEditing, QKeySequence("Alt+Right")},
    };
    return defs;
}

const AppShortcuts::Def* AppShortcuts::find(const QString& id) {
    for (const Def& d : all()) if (d.id == id) return &d;
    return nullptr;
}

QKeySequence AppShortcuts::stored(const QString& id) const {
    const Def* d = find(id);
    if (!d) return {};
    const QVariant v = Paths::settings().value(QStringLiteral("shortcuts/") + id);
    if (!v.isValid()) return d->fallback;
    const QKeySequence k = QKeySequence::fromString(v.toString(), QKeySequence::PortableText);
    // Something unreadable (edited by hand): the default, rather than nothing.
    if (k.isEmpty() && !v.toString().isEmpty()) return d->fallback;
    if (k.isEmpty() && d->required) return d->fallback;
    return k.isEmpty() ? QKeySequence() : QKeySequence(first(k));
}

QKeySequence AppShortcuts::get(const QString& id) const { return stored(id); }

QList<QKeySequence> AppShortcuts::sequences(const QString& id) const {
    const Def* d = find(id);
    const QKeySequence k = get(id);
    if (!d || k.isEmpty()) return {};
    if (!d->digits) return {k};
    QList<QKeySequence> out;
    for (int i = 0; i < 10; ++i) out << withDigit(first(k).keyboardModifiers(), i);
    return out;
}

bool AppShortcuts::isDefault(const QString& id) const {
    const Def* d = find(id);
    return d && get(id) == d->fallback;
}

QString AppShortcuts::caps(const QKeySequence& keys) {
    if (keys.isEmpty()) return {};
    const QKeyCombination c = first(keys);
    QStringList parts;
    const Qt::KeyboardModifiers m = c.keyboardModifiers();
    if (m & Qt::ControlModifier) parts << QStringLiteral("Ctrl");
    if (m & Qt::AltModifier) parts << QStringLiteral("Alt");
    if (m & Qt::ShiftModifier) parts << QStringLiteral("Shift");
    if (m & Qt::MetaModifier) parts << QStringLiteral("Win");
    parts << QKeySequence(c.key()).toString(QKeySequence::NativeText);
    return parts.join(QLatin1Char(' '));
}

QString AppShortcuts::caps(const QString& id) const {
    const Def* d = find(id);
    const QKeySequence k = get(id);
    if (!d || k.isEmpty()) return {};
    if (!d->digits) return caps(k);
    QString mods = caps(QKeySequence(QKeyCombination(first(k).keyboardModifiers(), Qt::Key_1)));
    mods.chop(1);
    return mods + QStringLiteral("1–0");
}

QString AppShortcuts::hint(const QString& id) const {
    QString c = caps(id);
    if (c.isEmpty()) return {};
    // "Ctrl Shift F" → "Ctrl+Shift+F" (the key itself may be a space-free symbol: "Ctrl ," → "Ctrl+,")
    const int last = int(c.lastIndexOf(QLatin1Char(' ')));
    if (last < 0) return c;
    return c.left(last).replace(QLatin1Char(' '), QLatin1Char('+')) + QLatin1Char('+') + c.mid(last + 1);
}

QString AppShortcuts::digitHint(const QString& id, int index) const {
    const QList<QKeySequence> all = sequences(id);
    if (index < 0 || index >= all.size()) return {};
    QString c = caps(all[index]);
    return c.replace(QLatin1Char(' '), QLatin1Char('+'));
}

QString AppShortcuts::unusable(const QKeySequence& keys) {
    if (keys.isEmpty()) return {};
    if (keys.count() > 1) return QStringLiteral("Use one key combination (like Ctrl+K), not a sequence of them");
    const QKeyCombination c = first(keys);
    const int key = c.key();
    const Qt::KeyboardModifiers m = c.keyboardModifiers();
    const QString name = caps(keys).replace(QLatin1Char(' '), QLatin1Char('+'));
    if (isModifierKey(key)) return QStringLiteral("Add a key to the modifiers (Ctrl, Alt, Shift)");
    if (m & Qt::MetaModifier) return QStringLiteral("%1 — Windows-key combinations belong to Windows").arg(name);
    // Windows' own: they'd never reach shhh, or would stop doing what you expect everywhere.
    static const QList<QKeySequence> windows = {
        QKeySequence("Alt+F4"), QKeySequence("Alt+Tab"), QKeySequence("Alt+Shift+Tab"), QKeySequence("Ctrl+Alt+Tab"),
        QKeySequence("Ctrl+Alt+Del"), QKeySequence("Ctrl+Shift+Esc"), QKeySequence("Ctrl+Esc"), QKeySequence("Alt+Esc"),
        QKeySequence("Alt+Space"), QKeySequence("Print"), QKeySequence("Alt+Print"), QKeySequence("Ctrl+Print"),
        QKeySequence("Ctrl+F4")};
    for (const QKeySequence& w : windows)
        if (first(w) == c) return QStringLiteral("%1 belongs to Windows").arg(name);
    // Text keys every field relies on.
    static const QList<QKeySequence> text = {QKeySequence("Ctrl+C"), QKeySequence("Ctrl+V"), QKeySequence("Ctrl+X"),
                                             QKeySequence("Ctrl+A"), QKeySequence("Ctrl+Insert"), QKeySequence("Shift+Insert"),
                                             QKeySequence("Shift+Del")};
    for (const QKeySequence& t : text)
        if (first(t) == c) return QStringLiteral("%1 copies, cuts, pastes or selects text — it keeps that job").arg(name);
    // Without Ctrl or Alt, any key but a function key would go off while you type (or move around).
    const bool function = key >= Qt::Key_F1 && key <= Qt::Key_F24;
    if (!(m & (Qt::ControlModifier | Qt::AltModifier)) && !function)
        return QStringLiteral("%1 would go off while you type — add Ctrl or Alt").arg(name);
    if (key == Qt::Key_Escape) return QStringLiteral("Esc closes and cancels things — pick another key");
    return {};
}

QString AppShortcuts::conflict(const QString& id, const QKeySequence& keys) const {
    const Def* d = find(id);
    if (!d || keys.isEmpty()) return {};
    QList<QKeySequence> mine;
    if (d->digits) for (int i = 0; i < 10; ++i) mine << withDigit(first(keys).keyboardModifiers(), i);
    else mine << QKeySequence(first(keys));
    for (const Def& other : all()) {
        if (other.id == id) continue;
        for (const QKeySequence& theirs : sequences(other.id))
            if (mine.contains(theirs))
                return QStringLiteral("%1 is already the shortcut for “%2”").arg(caps(theirs).replace(' ', '+'), other.title);
    }
    // The floaters' hotkey works system-wide: shhh would never see these keys.
    const QKeySequence floaters = FloaterManager::instance().hotkey();
    if (!floaters.isEmpty() && mine.contains(QKeySequence(first(floaters))))
        return QStringLiteral("%1 shows and hides the floaters (Settings › Floaters)").arg(caps(floaters).replace(' ', '+'));
    // A function key on its own that plays notes (Playback keys).
    for (const QKeySequence& k : mine) {
        const QKeyCombination c = first(k);
        if (c.keyboardModifiers() != Qt::NoModifier || c.key() < Qt::Key_F1 || c.key() > Qt::Key_F24) continue;
        const quint32 vk = 0x70 + quint32(c.key() - Qt::Key_F1);   // VK_F1…
        if (Preferences::instance().isAnyBound(vk))
            return QStringLiteral("%1 is one of your playback keys (Settings › Playback keys)").arg(Keys::name(vk));
    }
    return {};
}

QString AppShortcuts::set(const QString& id, const QKeySequence& keys) {
    const Def* d = find(id);
    if (!d) return QStringLiteral("There's no such shortcut");
    if (keys.isEmpty() && d->required) return QStringLiteral("“%1” needs a shortcut — change it instead").arg(d->title);
    QKeySequence k = keys.isEmpty() ? QKeySequence() : QKeySequence(first(keys));
    if (d->digits && !k.isEmpty()) {
        const int key = first(k).key();
        if (key < Qt::Key_0 || key > Qt::Key_9) return QStringLiteral("Press the modifiers with a number key (like Alt+1): they're used with 1–0");
        k = withDigit(first(k).keyboardModifiers(), 0);
    }
    if (const QString why = unusable(k); !why.isEmpty()) return why;
    if (const QString clash = conflict(id, k); !clash.isEmpty()) return clash;
    if (k == get(id)) return {};
    Paths::settings().setValue(QStringLiteral("shortcuts/") + id, k.toString(QKeySequence::PortableText));
    Paths::settings().sync();
    emit changed(id);
    return {};
}

QString AppShortcuts::reset(const QString& id) {
    const Def* d = find(id);
    if (!d) return QStringLiteral("There's no such shortcut");
    // The default comes back — unless something else took its keys meanwhile.
    if (const QString clash = conflict(id, d->fallback); !clash.isEmpty()) return clash;
    Paths::settings().remove(QStringLiteral("shortcuts/") + id);
    Paths::settings().sync();
    emit changed(id);
    return {};
}

void AppShortcuts::resetAll() {
    Paths::settings().remove(QStringLiteral("shortcuts"));
    Paths::settings().sync();
    emit changed(QString());
}

QShortcut* AppShortcuts::bind(const QString& id, QWidget* parent, Qt::ShortcutContext context, std::function<void()> fn) {
    auto* s = new QShortcut(parent);
    s->setContext(context);
    s->setKeys(sequences(id));
    QObject::connect(s, &QShortcut::activated, parent, std::move(fn));
    QObject::connect(this, &AppShortcuts::changed, s, [this, s, id](const QString& which) {
        if (which.isEmpty() || which == id) s->setKeys(sequences(id));
    });
    return s;
}

void AppShortcuts::bindDigits(const QString& id, QWidget* parent, Qt::ShortcutContext context, std::function<void(int)> fn) {
    for (int i = 0; i < 10; ++i) {
        auto* s = new QShortcut(parent);
        s->setContext(context);
        auto apply = [this, s, id, i] {
            const QList<QKeySequence> all = sequences(id);
            s->setKeys(i < all.size() ? QList<QKeySequence>{all[i]} : QList<QKeySequence>{});
        };
        apply();
        QObject::connect(s, &QShortcut::activated, parent, [fn, i] { fn(i); });
        QObject::connect(this, &AppShortcuts::changed, s, [apply, id](const QString& which) {
            if (which.isEmpty() || which == id) apply();
        });
    }
}
