#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVector>

// Extensions are declarative: a folder in extensions\ with an extension.json manifest.
// shhh never runs code from an extension. A manifest can only contribute data that shhh
// validates and uses through fixed, safe entry points, and only with the permissions the
// user granted when enabling it. Extensions are off until the user turns them on.
//
//   {
//     "id": "night-pack", "name": "Night pack", "version": "1.0", "author": "…",
//     "description": "…", "permissions": ["themes", "commands"],
//     "contributes": {
//       "themes":   [{ "name": "Ink", "dark": true, "colors": { "sheet": "#101114", "accent": "#E8E8EA", … } }],
//       "commands": [{ "title": "Practice: Ode to Joy", "action": "loadSheet", "argument": "Ode to Joy (example)" }],
//       "sheets":   [{ "name": "Scale", "text": "t y u i o p a" }]
//     }
//   }
struct ExtensionCommand {
    QString extensionId;
    QString title;
    QString action;     // one of Extensions::actions()
    QString argument;
};

struct ExtensionSheet {
    QString extensionId;
    QString name;
    QString text;
};

struct ExtensionInfo {
    QString id;
    QString folder;
    QString name, version, author, description;
    QStringList permissions;        // requested
    bool enabled = false;           // turned on, with every requested permission granted
    bool valid = false;
    QString problem;
    QJsonArray themes;              // validated contributions (used only while enabled)
    QVector<ExtensionCommand> commands;
    QVector<ExtensionSheet> sheets;
    QStringList ignored;            // contribution points this version doesn't support yet
};

class Extensions : public QObject {
    Q_OBJECT
public:
    static Extensions& instance();

    // What a permission allows, in the user's words. Unknown permissions make a manifest invalid.
    static QHash<QString, QString> permissionDescriptions();
    // Actions an extension command may run; each needs a permission.
    static QHash<QString, QString> actions();          // action -> required permission

    QString folder() const;
    const QVector<ExtensionInfo>& all() const { return m_items; }
    const ExtensionInfo* find(const QString& id) const;
    bool setEnabled(const QString& id, bool on, QString* error = nullptr);
    void reload();

    QVector<ExtensionCommand> commands() const;          // from enabled extensions
    QVector<ExtensionSheet> sheets() const;
    QJsonArray themes() const;                           // theme objects tagged with "extension"

signals:
    void changed();

private:
    Extensions();
    ExtensionInfo load(const QString& dir) const;
    QVector<ExtensionInfo> m_items;
};
