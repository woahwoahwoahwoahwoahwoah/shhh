#pragma once
#include <QSet>
#include <QString>
#include <QStringList>
#include <QWidget>
#include "core/Velocity.h"
#include <functional>
#include <memory>

class RollView;
class SheetDocument;
struct NoteOverride;
struct SheetMeta;

class NoteWorkspace : public QWidget {
    Q_OBJECT
public:
    NoteWorkspace(SheetDocument* doc, bool embedded, QWidget* parent = nullptr);
    ~NoteWorkspace() override;
    SheetDocument* document() const;
    RollView* roll() const;
    void refresh();
    void selectNotes(const QSet<int>& notes, int primary = -1);
    void showTab(int tab);
    int currentTab() const;
    bool editing() const;
    void setEditing(bool on);
    bool hasUnsavedChanges() const;
    bool hasChangesSinceEditing() const;
    bool save();
    QString saveAs(const SheetMeta& meta);
    bool revert();
    std::function<int()> askLeave;
    void editSelection(const std::function<void(NoteOverride&)>& change, const QString& what);
    void resetSelection();
    void copySettings();
    void pasteSettings();
    bool undo();
    bool redo();
    int undoSteps() const;
    QString assignedDelays() const;
    QString addBookmark(const QString& name = {});
    QStringList diagnostics() const;
    bool moveSelection(int deltaMs, int semitones = 0);
    bool transposeSelection(int semitones);
    bool shiftSheet(int semitones);
    bool setSelectionLength(int index, int durationMs);
    bool deleteSelection();
    bool insertNotes(const QString& notation, int after = -2);
    bool cutSelection();
    bool pasteNotes();
    QString notesClipboard() const;
    int tool() const;
    void setTool(int tool);
    bool insertNoteAtCursor(const QPointF* at = nullptr);
    bool replaceNote(const QString& notation);
    bool setLabel(const QString& text, const QString& kind = {});
    bool combineSelection(bool run);
    bool splitNote();
    bool convertNote(bool run);
    bool moveNotesBefore(int before);
    bool shiftSelection(int steps);
    bool duplicateSelection();
    bool selectLine(int index);
    bool selectGroupOf(int index);
    bool setSelectionSpeed(int percent);
    bool speedCurve(int fromPercent, int toPercent, int shape = 0);
    static QStringList curveShapes();
    bool setSelectionVelocity(int velocity);
    bool velocityCurve(int fromVelocity, int toVelocity, int shape = 0, const QVector<Velocity::Point>& drawn = {});
    static QStringList velocityShapes();
    bool closerTogether(int percent);
    bool groupSelection(const QString& name);
    bool renameGroup(const QString& from, const QString& to);
    bool ungroup(const QString& name);
    void loopSelection();
    bool selectPhrase(int index);

signals:
    void edited();

protected:
    void showEvent(QShowEvent* e) override;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
