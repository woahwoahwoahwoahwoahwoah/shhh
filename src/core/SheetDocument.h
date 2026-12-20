#pragma once
#include "DelayProfiles.h"
#include "NoteEdit.h"
#include "Notation.h"
#include "SheetStore.h"
#include "Timing.h"

#include <QJsonObject>
#include <QObject>
#include <QSet>

struct DocState {
    QString text;
    QJsonObject timing;
    DelayProfile manual, automatic;
    SheetState state;
};

namespace SheetPlan {
struct Prepared {
    Notation::Sheet parsed, played;
    QString display;
    int dropped = 0;
    int folded = 0;
    int muted = 0;
    Timing::SourceTiming source;
    QVector<int> sourceIndex;
};
Prepared prepare(const QString& text, const QJsonObject& timing, int shift);
QSet<int> mutedTracks(const QJsonObject& timing);
QJsonObject withMutedTracks(const QJsonObject& timing, const QSet<int>& muted);
QVector<Timing::Section> sections(const QVector<NoteLabel>& labels, const QStringList& ids);
Timing::Input input(const Prepared& p, const QString& text, const DelayProfile& manual, const DelayProfile& automatic,
                    const QVector<NoteLabel>& labels, quint64 seed);
}

class SheetDocument : public QObject {
    Q_OBJECT
public:
    static SheetDocument& live();
    explicit SheetDocument(QObject* parent = nullptr);

    bool isLive() const { return m_live; }
    QString sheetId() const;
    QString name() const;
    const DocState& state() const;
    const Notation::Sheet& sheet() const;
    const Timing::Plan& plan() const;
    QStringList noteIds() const;
    bool editable(QString* why = nullptr) const;

    bool commit(const DocState& s, QString* error = nullptr);
    static DocState remapped(const DocState& from, const NoteEdit::Result& r);
    bool applyEdit(const NoteEdit::Result& r, QString* error = nullptr);
    DocState withProfile(bool automatic, const DelayProfile& p) const;

    bool dirty() const { return m_dirty; }
    bool outOfDate() const;
    void load();
    void loadSheet(const QString& sheetId, const QString& text);
    void show(const QString& name, const QString& text, const QJsonObject& timing);
    void setText(const QString& text);
    void setSheetId(const QString& sheetId);
    bool save(QString* error = nullptr);
    QString saveAs(const SheetMeta& meta, QString* error = nullptr);

signals:
    void changed();
    void reloaded();
    void dirtyChanged(bool dirty);

private:
    explicit SheetDocument(bool live, QObject* parent);
    void rebuild();
    void invalidate();
    static bool writeToLibrary(const QString& sheetId, const QString& name, const DocState& s, const DocState* before, QString* error);
    bool m_live = false;
    bool m_dirty = false;
    bool m_committing = false;
    QString m_sheetId, m_name, m_loadedText;
    mutable DocState m_state;
    mutable bool m_valid = false;
    DocState m_origin;
    SheetPlan::Prepared m_prep;
    Timing::Plan m_plan;
};
