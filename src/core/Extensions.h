#pragma once
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QStringList>
#include <QVector>

struct ExtensionCommand {
    QString extensionId;
    QString title;
    QString action;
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
    QStringList permissions;
    bool enabled = false;
    bool valid = false;
    QString problem;
    QJsonArray themes;
    QVector<ExtensionCommand> commands;
    QVector<ExtensionSheet> sheets;
    QStringList ignored;
};

class Extensions : public QObject {
    Q_OBJECT
public:
    static Extensions& instance();

    static QHash<QString, QString> permissionDescriptions();
    static QHash<QString, QString> actions();

    QString folder() const;
    const QVector<ExtensionInfo>& all() const { return m_items; }
    const ExtensionInfo* find(const QString& id) const;
    bool setEnabled(const QString& id, bool on, QString* error = nullptr);
    void reload();

    QVector<ExtensionCommand> commands() const;
    QVector<ExtensionSheet> sheets() const;
    QJsonArray themes() const;

signals:
    void changed();

private:
    Extensions();
    ExtensionInfo load(const QString& dir) const;
    QVector<ExtensionInfo> m_items;
};
