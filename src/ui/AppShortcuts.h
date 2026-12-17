#pragma once
#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QString>
#include <QVector>
#include <functional>

class QShortcut;
class QWidget;

// shhh's own keyboard shortcuts — the ones that work while shhh's window is in front: what each
// does, its default and the keys you chose. Saved in the settings (shortcuts/<id>, the default
// when there's none); a change takes effect at once everywhere (changed()).
//
// Each can be changed; most can be removed. Combinations Windows keeps for itself, the text
// keys every field uses (copy, paste…) and keys that would fire while you type aren't allowed,
// and one combination never does two things (playback keys and the floaters' hotkey included).
class AppShortcuts : public QObject {
    Q_OBJECT
public:
    struct Def {
        QString id;
        QString title;
        QString where;           // where it works: "Anywhere in shhh", "Visual Viewer" …
        QKeySequence fallback;   // the default
        bool required = false;   // can be changed, not removed
        bool digits = false;     // modifiers + 1…0 (one shortcut per page): stored as "<mods>+1"
    };
    static AppShortcuts& instance();
    static const QVector<Def>& all();
    static const Def* find(const QString& id);

    QKeySequence get(const QString& id) const;               // empty: removed
    QList<QKeySequence> sequences(const QString& id) const;  // what triggers it (digits: ten)
    bool isDefault(const QString& id) const;
    // Sets a shortcut (empty keys remove it). Returns why it can't, or an empty string when done.
    QString set(const QString& id, const QKeySequence& keys);
    QString reset(const QString& id);   // back to the default; why not, when another took its keys
    void resetAll();

    // "Ctrl K", "F11", "Ctrl 1–0" — for key caps. Empty when removed.
    QString caps(const QString& id) const;
    // "Ctrl+K" — for menus, tooltips and the palette. Empty when removed.
    QString hint(const QString& id) const;
    static QString caps(const QKeySequence& keys);
    QString digitHint(const QString& id, int index) const;   // "Ctrl+3" for the third of a digits shortcut

    // Why `keys` can't be a shortcut at all (Windows' own, a text key, fires while typing); empty if it can.
    static QString unusable(const QKeySequence& keys);
    // What else `keys` would clash with for `id` (another shortcut, a playback key, the floaters'
    // hotkey); empty if nothing.
    QString conflict(const QString& id, const QKeySequence& keys) const;

    // A QShortcut on `parent` for `id` that follows changes to it. `context` as for QShortcut.
    QShortcut* bind(const QString& id, QWidget* parent, Qt::ShortcutContext context, std::function<void()> fn);
    // Ten QShortcuts for a digits shortcut: fn(0) for 1 … fn(9) for 0.
    void bindDigits(const QString& id, QWidget* parent, Qt::ShortcutContext context, std::function<void(int)> fn);

signals:
    void changed(const QString& id);   // empty id: all of them (reset)

private:
    AppShortcuts() = default;
    QKeySequence stored(const QString& id) const;
};
