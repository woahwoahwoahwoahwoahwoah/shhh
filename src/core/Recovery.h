#pragma once
#include <QDateTime>
#include <QObject>
#include <QVector>

struct RecoveryDraft {
    QString key;
    QString sheetId;
    QString name;
    QString text;
    QString baseText;
    QString source;
    QDateTime savedAt;
};

class Recovery : public QObject {
    Q_OBJECT
public:
    static Recovery& instance();

    void stash(const RecoveryDraft& draft);
    void drop(const QString& key);
    void dropAll();
    QVector<RecoveryDraft> pending() const;
    void discardPending(const QString& key);
    void discardAllPending();

private:
    Recovery();
    QString dir() const;
    QVector<RecoveryDraft> m_pending;
};
