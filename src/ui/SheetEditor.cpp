#include "SheetEditor.h"
#include <QApplication>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include "SyntaxColors.h"
#include "Theme.h"
#include "components/Controls.h"

#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QStyle>
#include <QTextBlock>
#include <QTimer>

using Notation::Syntax;

QFont sheetFont(int px) {
    QFont f;
    f.setFamilies({"Cascadia Mono", "Consolas", "Courier New"});
    f.setPixelSize(px);
    f.setStyleHint(QFont::Monospace);
    return f;
}

QColor syntaxColor(Syntax k) { return SyntaxColors::instance().forKind(k); }

// ------------------------------------------------------------ highlighter
namespace {
struct BlockData : QTextBlockUserData {
    uint hash = 0;
};
} // namespace

SheetHighlighter::SheetHighlighter(QTextDocument* doc) : QSyntaxHighlighter(static_cast<QObject*>(doc)) {
    // Connected before attaching to the document, so the parse is invalidated before
    // QSyntaxHighlighter re-colors the edited blocks.
    // A bracket typed on one line can change how other lines read; fix those up after the edit.
    // (Re-highlighting itself also reports contentsChange, so coalesce into one pending pass.)
    // Re-coloring reports contentsChange too (same length, same revision); only real edits
    // invalidate the parse. setPlainText resets the revision, so a whole-document replace counts as well.
    connect(doc, &QTextDocument::contentsChange, this, [this](int pos, int removed, int added) {
        if (document()->revision() != m_revision || removed != added
            || (pos == 0 && added >= document()->characterCount() - 1))
            m_stale = true;
        if (m_refreshPending) return;
        m_refreshPending = true;
        QTimer::singleShot(0, this, [this] {
            m_refreshPending = false;
            refreshStaleBlocks();
        });
    });
    // Custom colors and theme switches (which change the defaults) both arrive here.
    connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, &QSyntaxHighlighter::rehighlight);
    setDocument(doc);
}

const Notation::Sheet& SheetHighlighter::sheet() {
    ensureParsed();
    return m_sheet;
}

void SheetHighlighter::ensureParsed() {
    if (!document() || !m_stale) return;
    m_stale = false;
    m_revision = document()->revision();
    m_sheet = Notation::parse(document()->toPlainText());
}

uint SheetHighlighter::blockHash(const QTextBlock& b) const {
    uint h = 0;
    const int start = b.position(), end = std::min<int>(start + b.length() - 1, int(m_sheet.syntax.size()));
    for (int i = start; i < end; ++i) h = h * 31 + uint(m_sheet.syntax[i]) + 1;
    return h;
}

void SheetHighlighter::highlightBlock(const QString& text) {
    ensureParsed();
    const QTextBlock block = currentBlock();
    const int base = block.position();
    const auto& kinds = m_sheet.syntax;
    const SyntaxColors& colors = SyntaxColors::instance();
    // Played characters keep their syntax hue, eased toward grey; the newest ones fade in.
    auto colorAt = [&](int pos) {
        const QColor c = colors.forKind(kinds[pos]);
        if (pos >= m_playedEnd) return c;
        return colors.played(c, pos >= m_fadeStart ? m_fade : 1.0);
    };
    int i = 0;
    while (i < text.size() && base + i < kinds.size()) {
        const Syntax k = kinds[base + i];
        const QColor c = colorAt(base + i);
        int j = i + 1;
        while (j < text.size() && base + j < kinds.size() && kinds[base + j] == k
               && (base + j < m_playedEnd) == (base + i < m_playedEnd)
               && (base + j < m_fadeStart) == (base + i < m_fadeStart))
            ++j;
        if (k != Syntax::Space) {
            QTextCharFormat f;
            f.setForeground(c);
            setFormat(i, j - i, f);
        }
        i = j;
    }
    auto* data = static_cast<BlockData*>(currentBlockUserData());
    if (!data) { data = new BlockData; setCurrentBlockUserData(data); }
    data->hash = blockHash(block);
}

void SheetHighlighter::setPlayed(int end, int fadeStart, double fade) {
    end = std::max(0, end);
    fadeStart = std::clamp(fadeStart, 0, end);
    if (end == m_playedEnd && fadeStart == m_fadeStart && fade == m_fade) return;
    const int from = std::min({m_playedEnd, end, m_fadeStart, fadeStart});
    const int to = std::max(m_playedEnd, end);
    m_playedEnd = end;
    m_fadeStart = fadeStart;
    m_fade = fade;
    rehighlightRange(from, to);
}

void SheetHighlighter::rehighlightRange(int from, int to) {
    // Only the blocks that changed: usually the single line holding the note just played.
    if (!document() || to < from) return;
    QTextBlock b = document()->findBlock(from);
    const QTextBlock last = document()->findBlock(std::max(from, to - 1));
    while (b.isValid()) {
        rehighlightBlock(b);
        if (b == last) break;
        b = b.next();
    }
}

void SheetHighlighter::refreshStaleBlocks() {
    if (!document()) return;
    ensureParsed();
    for (QTextBlock b = document()->begin(); b.isValid(); b = b.next()) {
        auto* data = static_cast<BlockData*>(b.userData());
        if (!data || data->hash != blockHash(b)) rehighlightBlock(b);
    }
}

// ---------------------------------------------------------------- gutter
class SheetGutter : public QWidget {
public:
    explicit SheetGutter(SheetEditor* editor) : QWidget(editor), m_editor(editor) {}
    QSize sizeHint() const override { return {m_editor->gutterWidth(), 0}; }
protected:
    void paintEvent(QPaintEvent* e) override { m_editor->paintGutter(e); }
private:
    SheetEditor* m_editor;
};

// ---------------------------------------------------------------- editor
SheetEditor::SheetEditor(QWidget* parent) : QPlainTextEdit(parent) {
    setFont(sheetFont(14));
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setTabChangesFocus(true);
    m_highlighter = new SheetHighlighter(document());
    m_gutter = new SheetGutter(this);
    connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { setViewportMargins(gutterWidth(), 0, 0, 0); });
    connect(this, &QPlainTextEdit::updateRequest, this, &SheetEditor::updateGutter);
    connect(&Theme::instance(), &Theme::changed, this, [this] { applySelections(); m_gutter->update(); });
    setViewportMargins(gutterWidth(), 0, 0, 0);
}

int SheetEditor::gutterWidth() const {
    int digits = 1;
    for (int n = std::max(1, blockCount()); n >= 10; n /= 10) ++digits;
    return 18 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * std::max(2, digits);
}

void SheetEditor::resizeEvent(QResizeEvent* e) {
    QPlainTextEdit::resizeEvent(e);
    const QRect cr = contentsRect();
    m_gutter->setGeometry(QRect(cr.left(), cr.top(), gutterWidth(), cr.height()));
}

void SheetEditor::updateGutter(const QRect& rect, int dy) {
    if (dy) m_gutter->scroll(0, dy);
    else m_gutter->update(0, rect.y(), m_gutter->width(), rect.height());
}

void SheetEditor::paintGutter(QPaintEvent* e) {
    QPainter p(m_gutter);
    const Palette& t = Theme::p();
    p.fillRect(e->rect(), withAlpha(QColor(Qt::black), t.dark ? 0.12 : 0.025));
    p.fillRect(QRect(m_gutter->width() - 1, e->rect().top(), 1, e->rect().height()), t.border);
    const int currentBlock = m_spanStart >= 0 ? document()->findBlock(m_spanStart).blockNumber() : -1;
    QTextBlock block = firstVisibleBlock();
    int number = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());
    p.setFont(font());
    while (block.isValid() && top <= e->rect().bottom()) {
        if (block.isVisible() && bottom >= e->rect().top()) {
            p.setPen(number == currentBlock ? t.text : t.text3);
            p.drawText(0, top, m_gutter->width() - 10, fontMetrics().height(), Qt::AlignRight, QString::number(number + 1));
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
        ++number;
    }
}

void SheetEditor::setViewer(bool viewer) {
    setReadOnly(viewer);
    setTextInteractionFlags(viewer ? Qt::TextSelectableByMouse : Qt::TextEditorInteraction);
    setProperty("viewer", viewer);
    style()->unpolish(this);
    style()->polish(this);
}

void SheetEditor::setCurrentSpan(int start, int length) {
    const int oldBlock = m_spanStart >= 0 ? document()->findBlock(m_spanStart).blockNumber() : -1;
    m_spanStart = start;
    m_spanLength = length;
    applySelections();
    if (start >= 0) {
        // Keep the next note in view without disturbing the user's own selection.
        const QRectF r = blockBoundingGeometry(document()->findBlock(start)).translated(contentOffset());
        if (r.top() < 0 || r.bottom() > viewport()->height()) {
            QTextCursor c(document());
            c.setPosition(std::min(start, document()->characterCount() - 1));
            setTextCursor(c);
            centerCursor();
        }
    }
    const int newBlock = start >= 0 ? document()->findBlock(start).blockNumber() : -1;
    if (oldBlock != newBlock) m_gutter->update();
}

void SheetEditor::setPlayedUntil(int end) {
    end = std::max(0, end);
    const int current = m_highlighter->playedEnd();
    if (end == current && !(m_playedTween && m_fadeTo != end)) return;
    if (!m_playedTween) {
        m_playedTween = new Tween(this, [this](double t) { m_highlighter->setPlayed(m_fadeTo, m_fadeFrom, t); }, 320);
    }
    if (end > current && isVisible()) {
        // A note was just played: let its color settle into grey instead of snapping.
        m_fadeFrom = current;
        m_fadeTo = end;
        m_playedTween->to(0.0, 1.0);
    } else {
        // Restart / stop / jumps: apply at once.
        m_fadeFrom = m_fadeTo = end;
        m_playedTween->to(1.0, 1.0, 0);
        m_highlighter->setPlayed(end, end, 1.0);
    }
}

void SheetEditor::setIssueMarks(const QList<QTextEdit::ExtraSelection>& marks) {
    m_issues = marks;
    applySelections();
}

void SheetEditor::setNoteNavigation(std::function<std::pair<int, int>(int)> spanAt) {
    m_spanAt = std::move(spanAt);
    viewport()->setMouseTracking(true);
    if (!m_hoverTween)
        m_hoverTween = new Tween(this, [this](double v) { m_hoverAmount = v; applySelections(); }, 120);
}

void SheetEditor::setLoopSpan(int start, int end) {
    if (start == m_loopStart && end == m_loopEnd) return;
    m_loopStart = start;
    m_loopEnd = end;
    applySelections();
}

int SheetEditor::noteAt(const QPoint& pos) const {
    if (!m_spanAt) return -1;
    const QTextCursor c = cursorForPosition(pos);
    // cursorForPosition gives the nearest gap; check the characters on both sides of it.
    for (int p : {c.position(), c.position() - 1}) {
        if (p < 0 || p >= document()->characterCount() - 1) continue;
        QTextCursor ch(document());
        ch.setPosition(p);
        const QRect left = cursorRect(ch);
        ch.setPosition(p + 1);
        const QRect right = cursorRect(ch);
        if (right.top() != left.top()) continue;   // wraps to the next line: not this character
        const QRect cell(left.left(), left.top(), std::max(2, right.left() - left.left()), left.height());
        if (cell.contains(pos) && m_spanAt(p).first >= 0) return p;
    }
    return -1;
}

void SheetEditor::setHover(int start, int length) {
    if (start == m_hoverStart) return;
    m_hoverStart = start;
    m_hoverLength = length;
    viewport()->setCursor(start >= 0 ? Qt::PointingHandCursor : (isReadOnly() ? Qt::ArrowCursor : Qt::IBeamCursor));
    if (m_hoverTween) m_hoverTween->to(0.0, start >= 0 ? 1.0 : 0.0);
    applySelections();
}

void SheetEditor::setNoteDragging(bool on) {
    m_dragEnabled = on;
    m_dragFrom = -1;
    m_dragging = false;
    m_dropPos = -1;
    viewport()->update();
}

void SheetEditor::paintEvent(QPaintEvent* e) {
    QPlainTextEdit::paintEvent(e);
    if (!m_dragging || m_dropPos < 0) return;
    // Where the dragged notes would land: a bar between characters.
    QTextCursor c(document());
    c.setPosition(std::clamp(m_dropPos, 0, document()->characterCount() - 1));
    const QRect r = cursorRect(c);
    QPainter p(viewport());
    p.fillRect(QRect(r.left() - 1, r.top(), 3, r.height()), Theme::p().accent);
}

void SheetEditor::mouseMoveEvent(QMouseEvent* e) {
    if (m_dragFrom >= 0 && (e->buttons() & Qt::LeftButton)) {
        if (!m_dragging && (e->position().toPoint() - m_editPressAt).manhattanLength() >= QApplication::startDragDistance()) {
            m_dragging = true;
            m_editPress = -1;
            viewport()->setCursor(Qt::ClosedHandCursor);
        }
        if (m_dragging) {
            m_dropPos = cursorForPosition(e->position().toPoint()).position();
            viewport()->update();
            e->accept();
            return;
        }
        if (m_keptSelection) { e->accept(); return; }
    }
    if (m_spanAt && !(e->buttons() & Qt::LeftButton)) {
        const int p = noteAt(e->position().toPoint());
        const auto span = p >= 0 ? m_spanAt(p) : std::pair<int, int>{-1, 0};
        setHover(span.first, span.second);
    }
    QPlainTextEdit::mouseMoveEvent(e);
}

void SheetEditor::mousePressEvent(QMouseEvent* e) {
    m_pressPos = -1;
    if (m_spanAt && isReadOnly() && e->button() == Qt::LeftButton) {
        m_pressPos = noteAt(e->position().toPoint());
        if (m_pressPos >= 0) { e->accept(); return; }   // a note: no text selection starts
    }
    // Editing: the click places the cursor as usual; a plain click on a note also reports it.
    m_editPress = -1;
    m_dragFrom = -1;
    m_dragging = false;
    m_keptSelection = false;
    if (m_spanAt && !isReadOnly() && e->button() == Qt::LeftButton && e->modifiers() == Qt::NoModifier) {
        m_editPress = noteAt(e->position().toPoint());
        m_editPressAt = e->position().toPoint();
        if (m_dragEnabled && m_editPress >= 0) {
            m_dragFrom = m_editPress;
            // Pressed inside the selection: it stays, so the selected notes can be dragged together.
            const QTextCursor c = textCursor();
            if (c.hasSelection() && m_editPress >= c.selectionStart() && m_editPress < c.selectionEnd()) {
                m_keptSelection = true;
                e->accept();
                return;
            }
        }
    }
    QPlainTextEdit::mousePressEvent(e);
}

void SheetEditor::mouseReleaseEvent(QMouseEvent* e) {
    if (m_pressPos >= 0 && e->button() == Qt::LeftButton) {
        const int p = noteAt(e->position().toPoint());
        const int pressed = m_pressPos;
        m_pressPos = -1;
        if (p >= 0 && m_spanAt(p).first == m_spanAt(pressed).first) emit noteClicked(p);
        e->accept();
        return;
    }
    if (m_dragging && e->button() == Qt::LeftButton) {
        const int from = m_dragFrom, to = m_dropPos;
        m_dragging = false;
        m_dragFrom = -1;
        m_dropPos = -1;
        m_keptSelection = false;
        viewport()->setCursor(Qt::IBeamCursor);
        viewport()->update();
        e->accept();
        if (from >= 0 && to >= 0) emit noteDropped(from, to);
        return;
    }
    m_dragFrom = -1;
    if (m_keptSelection) {   // no drag after all: the click places the cursor
        m_keptSelection = false;
        setTextCursor(cursorForPosition(e->position().toPoint()));
    }
    QPlainTextEdit::mouseReleaseEvent(e);
    if (m_editPress >= 0 && e->button() == Qt::LeftButton) {
        const int pressed = m_editPress;
        m_editPress = -1;
        const int p = noteAt(e->position().toPoint());
        const bool still = (e->position().toPoint() - m_editPressAt).manhattanLength() < 4;
        if (still && !textCursor().hasSelection() && p >= 0 && m_spanAt(p).first == m_spanAt(pressed).first) emit noteClicked(p);
    }
}

void SheetEditor::contextMenuEvent(QContextMenuEvent* e) {
    if (m_spanAt) {
        const int p = noteAt(e->pos());
        if (p >= 0) {
            if (!isReadOnly() && !textCursor().hasSelection()) setTextCursor(cursorForPosition(e->pos()));
            emit noteContextMenu(p, e->globalPos());
            return;
        }
    }
    QPlainTextEdit::contextMenuEvent(e);
}

void SheetEditor::leaveEvent(QEvent* e) {
    setHover(-1, 0);
    QPlainTextEdit::leaveEvent(e);
}

void SheetEditor::applySelections() {
    QList<QTextEdit::ExtraSelection> all = m_issues;
    const Palette& th = Theme::p();
    const int end = document()->characterCount() - 1;
    if (m_loopStart >= 0 && m_loopStart < end && m_loopEnd > m_loopStart) {
        // The looped section: a faint band behind the notes.
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(document());
        sel.cursor.setPosition(m_loopStart);
        sel.cursor.setPosition(std::min(m_loopEnd, end), QTextCursor::KeepAnchor);
        sel.format.setBackground(withAlpha(th.info, th.dark ? 0.10 : 0.08));
        all << sel;
    }
    if (m_hoverStart >= 0 && m_hoverStart < end && m_hoverAmount > 0.01 && m_hoverStart != m_spanStart) {
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(document());
        sel.cursor.setPosition(m_hoverStart);
        sel.cursor.setPosition(std::min(m_hoverStart + std::max(1, m_hoverLength), end), QTextCursor::KeepAnchor);
        sel.format.setBackground(withAlpha(th.text, (th.dark ? 0.10 : 0.07) * m_hoverAmount));
        all << sel;
    }
    if (m_spanStart >= 0 && m_spanStart < document()->characterCount() - 1) {
        // Background and underline only: the syntax colors of the note stay visible.
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(document());
        sel.cursor.setPosition(m_spanStart);
        sel.cursor.setPosition(std::min(m_spanStart + std::max(1, m_spanLength), document()->characterCount() - 1),
                               QTextCursor::KeepAnchor);
        sel.format.setBackground(withAlpha(th.accent, th.dark ? 0.16 : 0.10));
        sel.format.setUnderlineStyle(QTextCharFormat::SingleUnderline);
        sel.format.setUnderlineColor(th.accent);
        all << sel;
    }
    setExtraSelections(all);
}

void SheetEditor::keyPressEvent(QKeyEvent* e) {
    // Typed characters the notation doesn't support never enter the sheet.
    const QString typed = e->text();
    if (!isReadOnly() && !typed.isEmpty() && typed.at(0).isPrint() && !(e->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
        int rejected = 0;
        for (QChar c : typed) rejected += !Notation::isRegistered(c);
        if (rejected) {
            e->accept();
            emit cleaned(rejected);
            return;
        }
    }
    QPlainTextEdit::keyPressEvent(e);
}

void SheetEditor::insertFromMimeData(const QMimeData* source) {
    if (!source || !source->hasText()) return;
    QString text = source->text();
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    int removed = 0;
    const QString clean = Notation::sanitize(text, &removed);
    insertPlainText(clean);
    if (removed) emit cleaned(removed);
}
