#pragma once
#include "core/Notation.h"
#include "core/OctaveMarks.h"

#include <QPlainTextEdit>
#include <QElapsedTimer>
#include <QHash>
#include <QSyntaxHighlighter>
#include <functional>
#include <utility>

class Tween;
class QTimer;

QColor syntaxColor(Notation::Syntax kind);

class SheetHighlighter : public QSyntaxHighlighter {
    Q_OBJECT
public:
    explicit SheetHighlighter(QTextDocument* doc);
    const Notation::Sheet& sheet();
    void setPlayed(int end, int fadeStart, double fade);
    int playedEnd() const { return m_playedEnd; }
    void setMarks(const QVector<QPair<int, int>>& marks);
protected:
    void highlightBlock(const QString& text) override;
private:
    void ensureParsed();
    void refreshStaleBlocks();
    uint blockHash(const QTextBlock& b) const;
    Notation::Sheet m_sheet;
    bool m_stale = true;
    int m_revision = -1;
    bool m_refreshPending = false;
    int m_playedEnd = 0, m_fadeStart = 0;
    double m_fade = 1.0;
    QHash<int, int> m_marks;
    void rehighlightRange(int from, int to);
};

class SheetEditor : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit SheetEditor(QWidget* parent = nullptr);

    void setViewer(bool viewer);
    void setNumbers(bool on);
    void setCurrentSpan(int start, int length);
    void setCurrentColor(const QColor& c) { m_currentColor = c; applySelections(); }
    void setPlayedUntil(int end);
    void setOctaveMarks(const QVector<QPair<int, int>>& marks);
    const QVector<QPair<int, int>>& octaveMarks() const { return m_octaveMarks; }
    void followOctaveMarks(std::function<QVector<QPair<int, int>>()> compute);
    void refreshOctaveMarks();
    void setIssueMarks(const QList<QTextEdit::ExtraSelection>& marks);
    void setNoteNavigation(std::function<std::pair<int, int>(int)> spanAt);
    void setLoopSpan(int start, int end);
    void setNoteDragging(bool on);
    bool noteDragging() const { return m_dragEnabled; }
    int noteAt(const QPoint& viewportPos) const;
    int hoverStart() const { return m_hoverStart; }
    SheetHighlighter* highlighter() const { return m_highlighter; }
    int gutterWidth() const;

signals:
    void cleaned(int removed);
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
    bool m_numbers = true;
    SheetHighlighter* m_highlighter;
    QList<QTextEdit::ExtraSelection> m_issues;
    QColor m_currentColor;
    int m_spanStart = -1, m_spanLength = 0;
    OctaveMarks::Context m_marksContext;
    QElapsedTimer m_playedAt;
    std::function<std::pair<int, int>(int)> m_spanAt;
    int m_editPress = -1;
    QPoint m_editPressAt;
    int m_hoverStart = -1, m_hoverLength = 0;
    double m_hoverAmount = 0.0;
    Tween* m_hoverTween = nullptr;
    int m_pressPos = -1;
    int m_loopStart = -1, m_loopEnd = -1;
    QVector<QPair<int, int>> m_octaveMarks;
    std::function<QVector<QPair<int, int>>()> m_marksFor;
    QTimer* m_marksTimer = nullptr;
    void setHover(int start, int length);
    Tween* m_playedTween = nullptr;
    bool m_dragEnabled = false;
    int m_dragFrom = -1;
    bool m_dragging = false;
    bool m_keptSelection = false;
    int m_dropPos = -1;
    int m_fadeFrom = 0, m_fadeTo = 0;
};

QFont sheetFont(int px = 14);
