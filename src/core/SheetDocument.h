#pragma once
#include "DelayProfiles.h"
#include "NoteEdit.h"
#include "Notation.h"
#include "SheetStore.h"
#include "Timing.h"

#include <QJsonObject>
#include <QObject>

// Everything a note edit can change, as one value. An edit is "this state becomes that
// state", so undo keeps two of these per step and every edit is undone the same way.
struct DocState {
    QString text;
    QJsonObject timing;                 // an imported MIDI file's timing, tied to the text
    DelayProfile manual, automatic;     // per-note settings for each playback mode (id empty: none yet)
    SheetState state;                   // bookmarks, saved loops, labels and sections, …
};

// Building a sheet's plan the same way everywhere (the Autoplayer, drafts, previews).
namespace SheetPlan {
struct Prepared {
    Notation::Sheet parsed, played;     // the notation, and its events as played (transposed)
    QString display;                    // the transposed text
    int dropped = 0;                    // keys left out: outside the keyboard (Keep notes in range off)
    int folded = 0;                     // keys moved by octaves into range (Keep notes in range on)
    Timing::SourceTiming source;
    QVector<int> sourceIndex;
};
Prepared prepare(const QString& text, const QJsonObject& timing, int shift);
// Sections with Humanizer profiles of their own, as note ranges of the played sheet.
QVector<Timing::Section> sections(const QVector<NoteLabel>& labels, const QStringList& ids);
Timing::Input input(const Prepared& p, const QString& text, const DelayProfile& manual, const DelayProfile& automatic,
                    const QVector<NoteLabel>& labels, quint64 seed);
}

// A sheet being viewed or edited.
//
//   live()   the Autoplayer's sheet: what you see is what plays, and every edit is saved
//            at once (the Visual Viewer's edit mode).
//   a draft  a working copy (editing in the Sheets page): edits stay here until it's saved
//            into its sheet or as a new one; nothing in the library changes before that.
class SheetDocument : public QObject {
    Q_OBJECT
public:
    static SheetDocument& live();
    explicit SheetDocument(QObject* parent = nullptr);   // a draft

    bool isLive() const { return m_live; }
    QString sheetId() const;
    QString name() const;
    const DocState& state() const;
    const Notation::Sheet& sheet() const;      // events as played
    const Timing::Plan& plan() const;
    QStringList noteIds() const;
    bool editable(QString* why = nullptr) const;

    bool commit(const DocState& s, QString* error = nullptr);
    // A structural edit (NoteEdit): the new text, with settings, state and timing following their notes.
    static DocState remapped(const DocState& from, const NoteEdit::Result& r);
    bool applyEdit(const NoteEdit::Result& r, QString* error = nullptr);
    // A new or changed per-note settings profile for one mode, ready to commit.
    DocState withProfile(bool automatic, const DelayProfile& p) const;

    // Drafts
    bool dirty() const { return m_dirty; }
    bool outOfDate() const;                    // the library copy changed after loading
    void load();                               // the Autoplayer's sheet, dropping edits
    void loadSheet(const QString& sheetId, const QString& text);   // a library sheet (empty id: a new one), with this text
    void setText(const QString& text);         // text typed elsewhere: adopted as it is (settings stay keyed as they were)
    void setSheetId(const QString& sheetId);   // a new sheet was just created from this copy
    bool save(QString* error = nullptr);       // into the sheet it came from
    QString saveAs(const SheetMeta& meta, QString* error = nullptr);   // a new sheet; returns its id

signals:
    void changed();                            // contents (and the plan) changed
    void reloaded();                           // another sheet, or edits dropped: undo no longer applies
    void dirtyChanged(bool dirty);

private:
    explicit SheetDocument(bool live, QObject* parent);
    void rebuild();                            // drafts: the plan from the working copy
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
