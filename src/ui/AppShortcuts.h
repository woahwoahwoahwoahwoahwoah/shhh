#pragma once
#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QString>
#include <QVector>
#include <functional>

class QShortcut;
class QWidget;

class AppShortcuts : public QObject {
    Q_OBJECT
public:
    struct Def {
        QString id;
        QString title;
        QString where;
        QKeySequence fallback;
        bool required = false;
        bool digits = false;
    };
    static AppShortcuts& instance();
    static const QVector<Def>& all();
    static const Def* find(const QString& id);

    QKeySequence get(const QString& id) const;
    QList<QKeySequence> sequences(const QString& id) const;
    bool isDefault(const QString& id) const;
    QString set(const QString& id, const QKeySequence& keys);
    QString reset(const QString& id);
    void resetAll();

    QString caps(const QString& id) const;
    QString hint(const QString& id) const;
    static QString caps(const QKeySequence& keys);
    QString digitHint(const QString& id, int index) const;

    static QString unusable(const QKeySequence& keys);
    QString conflict(const QString& id, const QKeySequence& keys) const;

    QShortcut* bind(const QString& id, QWidget* parent, Qt::ShortcutContext context, std::function<void()> fn);
    void bindDigits(const QString& id, QWidget* parent, Qt::ShortcutContext context, std::function<void(int)> fn);

signals:
    void changed(const QString& id);

private:
    AppShortcuts() = default;
    QKeySequence stored(const QString& id) const;
};
