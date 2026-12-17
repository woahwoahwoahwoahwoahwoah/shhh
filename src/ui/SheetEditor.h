#pragma once
#include "core/Notation.h"

#include <QPlainTextEdit>
#include <QSyntaxHighlighter>
#include <functional>
#include <utility>

class Tween;

// Color for each syntax kind (recognition lives in Notation::parse; colors,
// including the user's own, in SyntaxColors).
QColor syntaxColor(Notation::Syntax kind);

// Colors a sheet document using the parser's per-character syntax kinds. The
// whole text is parsed once per edit (brackets may span lines); blocks whose
// coloring changed because of an edit elsewhere are re-highlighted afterwards.
class SheetHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit SheetHighlighter(QTextDocument* doc);
    const Notation::Sheet& sheet();   // parse of the current document text
    // Characters before `end` are played (eased toward grey); those from `fadeStart`
    // on are still fading in, `fade` (0..1) of the way.
    void setPlayed(int end, int fadeStart, double fade);
    int playedEnd() const { return m_playedEnd; }
protected:
    void highlightBlock(const QString& text) override;
private:
    void ensureParsed();
    void refreshStaleBlocks();
    uint blockHash(const QTextBlock& b) const;
    Notation::Sheet m_sheet;
    bool m_stale = true;          // the text changed since the last parse
    int m_revision = -1;          // document revision at the last parse
    bool m_refreshPending = false;
    int m_playedEnd = 0, m_fadeStart = 0;
    double m_fade = 1.0;
    void rehighlightRange(int from, int to);
};

// Code-editor style view/editor for piano sheets: monospace, line numbers,
// syntax coloring, and input that only accepts supported characters.
class SheetEditor : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit SheetEditor(QWidget* parent = nullptr);

    void setViewer(bool viewer);                 // read-only presentation (Autoplayer Full view)
    void setCurrentSpan(int start, int length);  // the note playing next; start < 0 clears
    void setPlayedUntil(int end);                // notes before `end` are played: shown greyer
    void setIssueMarks(const QList<QTextEdit::ExtraSelection>& marks);
    // Clickable notes (viewer mode): `spanAt` maps a text position to the note around it
    // ({start, length}, or {-1, 0} between notes). Hovering tints the note's background
    // (its syntax colors stay as they are); clicking reports it.
    void setNoteNavigation(std::function<std::pair<int, int>(int)> spanAt);
    void setLoopSpan(int start, int end);        // shaded section loop; start < 0 clears
    // Editing with notes that can be picked up: drag a note (a whole [chord] or {run}, or the
    // notes a text selection covers) and drop it elsewhere in the text: noteDropped reports
    // where it came from and where it was dropped. A plain click still places the cursor.
    void setNoteDragging(bool on);
    bool noteDragging() const { return m_dragEnabled; }
    int noteAt(const QPoint& viewportPos) const; // text position of the note under the point, or -1
    int hoverStart() const { return m_hoverStart; }
    SheetHighlighter* highlighter() const { return m_highlighter; }
    int gutterWidth() const;

signals:
    void cleaned(int removed);                   // unsupported characters were dropped
    void noteClicked(int textPos);
    void noteContextMenu(int textPos, const QPoint& globalPos);
    void noteDropped(int fromTextPos, int toTextPos);

protected:
    void resizeEvent(QResizeEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void insertFromMimeData(const QMimeData* source) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void leaveEvent(QEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    friend class SheetGutter;
    void paintGutter(QPaintEvent* e);

private:
    void applySelections();
    void updateGutter(const QRect& rect, int dy);
    QWidget* m_gutter;
    SheetHighlighter* m_highlighter;
    QList<QTextEdit::ExtraSelection> m_issues;
    int m_spanStart = -1, m_spanLength = 0;
    std::function<std::pair<int, int>(int)> m_spanAt;
    int m_editPress = -1;          // editing: the note a plain click started on
    QPoint m_editPressAt;
    int m_hoverStart = -1, m_hoverLength = 0;
    double m_hoverAmount = 0.0;
    Tween* m_hoverTween = nullptr;
    int m_pressPos = -1;
    int m_loopStart = -1, m_loopEnd = -1;
    void setHover(int start, int length);
    Tween* m_playedTween = nullptr;
    bool m_dragEnabled = false;
    int m_dragFrom = -1;           // the note a drag may start from
    bool m_dragging = false;
    bool m_keptSelection = false;  // the press was inside the selection: kept for the drag
    int m_dropPos = -1;            // where the dragged notes would land
    int m_fadeFrom = 0, m_fadeTo = 0;
};

QFont sheetFont(int px = 14);
