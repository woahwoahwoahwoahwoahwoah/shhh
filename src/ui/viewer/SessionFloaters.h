#pragma once
#include <QSet>
#include <QWidget>
#include <functional>

class FloaterWindow;
class QVBoxLayout;

// Floaters for the session (registered with the others in FloaterManager):
//   recorder       a recorder's face, at a fixed size: the record/stop button, the time, a meter
//                  of the notes going in, Pause/Resume and Recordings
//   current-sheet  the sheet loaded in the Autoplayer, as written — its lines, spacing and
//                  syntax colors — following playback: what's played dims, the note coming up
//                  is softly marked, and the view keeps it in sight. Viewing (the default) is only
//                  for reading: nothing in it takes a click. Interactive mode (its own button,
//                  kept per floater) makes the notes live: pointed at, a note lights up and says
//                  what it is; a click moves playback there, a double-click plays from there, and
//                  right-click has the loop and editing. Text or files dropped on it become a
//                  sheet that's loaded (the text recognized as a sheet first). Edit mode (the
//                  pen) turns the page into the sheet's text to edit, right there: Save writes it
//                  into the loaded sheet itself (the library's, its note settings and history
//                  kept — or the unsaved sheet in the Autoplayer); Discard goes back to it.
void buildRecorderFloater(FloaterWindow* w, QVBoxLayout* body);
void buildCurrentSheetFloater(FloaterWindow* w, QVBoxLayout* body);
// A current-sheet floater has edits not saved yet (shhh asks before quitting).
bool sheetFloatersHaveUnsavedEdits();
// Tests: the answer to "save your edits?" when leaving Edit mode or closing the floater with
// unsaved edits — 0 save, 1 discard, 2 keep editing (unset: asked in a message box).
extern std::function<int(const QString& sheetName)> askFloaterEdits;

// The sheet as a document (used by the current-sheet floater).
class CurrentSheetView : public QWidget {
    Q_OBJECT
public:
    explicit CurrentSheetView(QWidget* parent = nullptr);
    void rebuild();
    // Where note `index` is shown (its first character); null when it isn't.
    QRectF noteRect(int index) const;
    int lineCount() const;              // lines shown (the sheet's, wrapped to the width)
    int heightForWidth(int w) const override;
    bool hasHeightForWidth() const override { return true; }
    QSize sizeHint() const override;
    // Interactive mode: the notes take the pointer and clicks (off: only for reading).
    void setInteractive(bool on);
    bool interactive() const { return m_interactive; }
    int noteAt(const QPointF& pos) const;   // the note shown there (-1: none)
    int hovered() const { return m_hover; }
    // Interactive: the notes selected (a click picks one, Shift+click a run of them, Ctrl+click
    // adds or takes away one), in order. Selecting never moves playback.
    QList<int> selection() const;
    void setSelection(const QList<int>& notes);
    QString selectionText() const;          // the selected notes as notation, in order
signals:
    void currentMoved(const QRect& area);   // the next note's place, to keep in sight
    void noteClicked(int index);            // Interactive: a note clicked (it's selected)
    void selectionChanged();
    void noteActivated(int index);          // Interactive: a note double-clicked
    void noteMenuRequested(int index, const QPoint& globalPos);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void leaveEvent(QEvent* e) override;
private:
    void setHover(int index);
    bool m_interactive = false;
    int m_hover = -1;
    QSet<int> m_selected;
    int m_anchor = -1;                  // where a Shift+click range starts
    struct Row { int start = 0, length = 0; };
    void layoutFor(int width) const;
    QPointF charPos(int index) const;   // top-left of a character, or (-1, -1)
    QString m_text;
    QVector<int> m_syntax;              // per character (Notation::Syntax)
    QVector<QPair<int, int>> m_spans;   // per note: its characters in m_text
    mutable QVector<Row> m_rows;
    mutable int m_laidOutWidth = -1;
    mutable int m_cols = 1;
};
