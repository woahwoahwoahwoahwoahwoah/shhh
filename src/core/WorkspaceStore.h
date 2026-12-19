#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QObject>
#include <QVector>

struct SavedLayout {
    QString name;
    QDateTime saved;
    QJsonObject layout;
};

class WorkspaceStore : public QObject {
    Q_OBJECT
public:
    static constexpr int kVersion = 1;
    static constexpr int kMaxLayouts = 20;
    static WorkspaceStore& instance();

    const QVector<SavedLayout>& layouts() const { return m_layouts; }
    const SavedLayout* find(const QString& name) const;
    QString saveLayout(const QString& name, const QJsonObject& layout, QString* error = nullptr);
    bool renameLayout(const QString& from, const QString& to, QString* error = nullptr);
    bool removeLayout(const QString& name);
    QString uniqueName(const QString& base) const;

    QJsonObject session() const { return m_session; }
    void setSession(const QJsonObject& session);
    void reload();

signals:
    void changed();

private:
    WorkspaceStore();
    bool write() const;
    QVector<SavedLayout> m_layouts;
    QJsonObject m_session;
};
