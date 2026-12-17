#pragma once
#include <QDateTime>
#include <QObject>
#include <QVector>

// Crash recovery for unsaved sheet edits. Every editor with unsaved changes keeps a
// copy in recovery\<key>.json (written a moment after typing stops). The copy is
// removed when the edits are saved or discarded and when shhh exits normally, so a
// copy found at startup means shhh didn't get to close: it is offered back.
// Recovery never writes to a saved sheet; restoring opens the text as unsaved edits.
struct RecoveryDraft {
    QString key;          // editor identity, e.g. "sheets" or "window-<id>"
    QString sheetId;      // sheet being edited (empty for a new sheet)
    QString name;
    QString text;
    QString baseText;     // the saved text the edits started from
    QString source;       // where it was being edited, for the prompt
    QDateTime savedAt;
};

class Recovery : public QObject {
    Q_OBJECT
public:
    static Recovery& instance();

    void stash(const RecoveryDraft& draft);   // keep (or update) a copy of unsaved edits
    void drop(const QString& key);            // edits saved or discarded
    void dropAll();                           // normal exit
    QVector<RecoveryDraft> pending() const;   // copies left from a previous run (read at startup)
    void discardPending(const QString& key);
    void discardAllPending();

private:
    Recovery();
    QString dir() const;
    QVector<RecoveryDraft> m_pending;         // found at startup, before this run wrote anything
};
