#pragma once
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <memory>

class RollView;
class SheetDocument;
struct NoteOverride;
struct SheetMeta;

// The notes of a sheet on a time line with everything to inspect and edit them: the note
// view, the activity timeline, and a side panel (the selected notes' timing and settings,
// sections and bookmarks, diagnostics).
//
// It works on a SheetDocument. The Visual Viewer hosts one on the live document (playback
// controls, View/Edit switch). Editing there has Save, Save as and Revert: with Auto-save
// on (Settings → Sheet Editing) every change is saved to the sheet as it's made and Revert
// goes back to how it was when editing began; with it off, the edits go into a working
// copy that Save stores, Save as makes a new sheet of, and Discard drops. The Sheets page
// hosts an embedded one on its own working copy (always editing; saving is the Sheets
// page's Save, Save as and Cancel).
class NoteWorkspace : public QWidget {
    Q_OBJECT
public:
    NoteWorkspace(SheetDocument* doc, bool embedded, QWidget* parent = nullptr);
    ~NoteWorkspace() override;
    SheetDocument* document() const;
    RollView* roll() const;
    void refresh();                                 // rebuild the panels (when shown)
    void selectNotes(const QSet<int>& notes, int primary = -1);
    void showTab(int tab);                          // 0 Note, 1 Sections & marks, 2 Diagnostics
    int currentTab() const;
    // Viewing vs editing: the Visual Viewer opens in View; nothing changes until Edit is on.
    bool editing() const;
    void setEditing(bool on);                       // leaving Edit with unsaved changes asks first
    // Saving (the Visual Viewer)
    bool hasUnsavedChanges() const;                 // a working copy (Auto-save off) with edits not yet saved
    bool hasChangesSinceEditing() const;            // anything changed since Edit was turned on
    bool save();                                    // the working copy into its sheet (Auto-save: already done)
    QString saveAs(const SheetMeta& meta);          // the notes as edited, as a new sheet, which is then loaded
    bool revert();                                  // back to how the sheet was when editing began
    std::function<int()> askLeave;                  // 0 save, 1 discard, 2 keep editing (replaceable for tests)
    // Per-note settings for the current playback mode (bulk: every selected note).
    void editSelection(const std::function<void(NoteOverride&)>& change, const QString& what);
    void resetSelection();
    void copySettings();
    void pasteSettings();
    bool undo();
    bool redo();
    int undoSteps() const;
    QString assignedDelays() const;                 // note settings profile the current mode uses (id)
    QString addBookmark(const QString& name = {});  // at the selected (or next) note
    QStringList diagnostics() const;                // the findings, as shown
    // Note editing (each is one undo step).
    bool moveSelection(int deltaMs, int semitones = 0);   // later/earlier on the time line, and up/down
    bool transposeSelection(int semitones);
    // The whole sheet up or down (Transpose sheet): every note, its settings with it; one undo step.
    bool shiftSheet(int semitones);
    bool setSelectionLength(int index, int durationMs);   // how long the keys stay down, from the timeline
    bool deleteSelection();
    bool insertNotes(const QString& notation, int after = -2);   // -2: after the selection (or at the end)
    // Cut: the selected notes leave the sheet (one undo step) and go to the clipboard — shhh's and
    // the system's, as notation — for pasteNotes (Ctrl+V) to put back after the selection.
    bool cutSelection();
    bool pasteNotes();
    QString notesClipboard() const;
    // The editing tools (Add, Cut, Delete over the notes; Select is the usual). Edit mode only.
    int tool() const;                               // RollView::Tool
    void setTool(int tool);
    // Ctrl+Q: one note where the mouse pointer is over the notes — after the note before it in
    // time, on the pointer's row — else right after the selection, on the selected note's lowest
    // key. One undo step. `at` (window coordinates of the roll) stands for the pointer when given.
    bool insertNoteAtCursor(const QPointF* at = nullptr);
    bool replaceNote(const QString& notation);      // the selected note's notation
    bool setLabel(const QString& text, const QString& kind = {});   // on the selection; a kind marks a section; empty removes
    // Chords and runs: the selected notes (next to each other) become one [chord] or {run};
    // a chord or run splits back into its notes, or turns into the other.
    bool combineSelection(bool run);
    bool splitNote();
    bool convertNote(bool run);
    // The selected notes (next to each other), with what's between them, move as a block:
    // before note `before` (total = to the end), or `steps` notes earlier (−) or later (+).
    bool moveNotesBefore(int before);
    bool shiftSelection(int steps);
    bool duplicateSelection();                      // a copy right after the selection
    bool selectLine(int index);                     // every note on the same line of the sheet
    bool selectGroupOf(int index);                  // every note in the same note-settings group
    // Speed of single notes: the selection at one speed (100 or 0: back to the rest's), or a
    // speed curve across it from one speed to another (shape: 0 even, 1 slow then quick,
    // 2 quick then slow, 3 eased at both ends). A note's speed scales the gap before it and
    // the times inside it.
    bool setSelectionSpeed(int percent);
    bool speedCurve(int fromPercent, int toPercent, int shape = 0);
    static QStringList curveShapes();
    // The selected notes closer together (Automatic playback): the gaps between them become
    // `percent` of what they are now; the first keeps its own.
    bool closerTogether(int percent);
    bool groupSelection(const QString& name);
    bool renameGroup(const QString& from, const QString& to);
    bool ungroup(const QString& name);
    void loopSelection();
    bool selectPhrase(int index);                   // every occurrence of the repeated phrase this note is in

signals:
    void edited();                                  // an edit (or its undo/redo) was committed to the document

protected:
    void showEvent(QShowEvent* e) override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
