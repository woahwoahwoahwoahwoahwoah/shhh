#include "Pages.h"
#include "ui/AppShortcuts.h"
#include <QScreen>
#include <QScrollArea>
#include <QTextCursor>
#include "core/DelayProfiles.h"
#include "ui/viewer/NoteWorkspace.h"
#include "core/SheetDocument.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Collections.h"
#include "core/Notation.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/Recovery.h"
#include "core/Humanizer.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/components/Pager.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/library/MidiImportDialog.h"
#include "ui/components/SheetPitch.h"
#include "core/SheetText.h"

#include <QDragEnterEvent>
#include <QFileDialog>
#include <QSet>
#include <climits>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPlainTextEdit>
#include <QStandardPaths>
#include <QStyle>
#include <QTextBlock>

namespace {
// One row of the notation guide, with the sample rendered in syntax colors.
QLabel* coloredSample(const QString& code) {
    const Notation::Sheet parsed = Notation::parse(code);
    QString html;
    for (int i = 0; i < code.size(); ++i) {
        if (code[i] == u' ') { html += QStringLiteral("&nbsp;"); continue; }
        html += QStringLiteral("<span style=\"color:%1\">%2</span>")
                    .arg(syntaxColor(parsed.syntax.value(i)).name(), QString(code[i]).toHtmlEscaped());
    }
    auto* l = new QLabel(html);
    l->setTextFormat(Qt::RichText);
    l->setFont(sheetFont(13));
    l->setFixedWidth(96);
    return l;
}

class Reference : public Card {
public:
    Reference() : Card(QMargins(22, 20, 22, 20), false, 0) {
        body()->addWidget(new SectionLabel("Notation"));
        body()->addSpacing(12);
        m_rows = new QVBoxLayout;
        m_rows->setSpacing(0);
        body()->addLayout(m_rows);
        buildRows();
        // Samples follow the theme, the user's own syntax colors and the playback profile.
        connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, [this] { buildRows(); });
        connect(&Preferences::instance(), &Preferences::changed, this, [this] {
            if (HumanizerStore::instance().manual().run.at(0, 0) != m_spacing) buildRows();
        });

        body()->addSpacing(10);
        auto* mapRow = new QHBoxLayout;
        mapRow->setSpacing(12);
        mapRow->addWidget(makeLabel("Keys follow the 61-key virtual piano layout, 1 (C2) to m (C7). Anything else is "
                                    "shown in grey and removed.", 12, QFont::Normal, "3", true), 1);
        auto* map = new Button("Piano key map", "piano", Button::Secondary, true);
        map->setToolTip("See which character plays which piano key, by octave");
        connect(map, &QAbstractButton::clicked, this, [this] { KeyMapDialog::showFor(this); });
        mapRow->addWidget(map, 0, Qt::AlignVCenter);
        body()->addLayout(mapRow);

        body()->addSpacing(18);
        body()->addWidget(new Divider);
        body()->addSpacing(16);
        auto* find = new QHBoxLayout;
        find->setSpacing(12);
        find->addWidget(new IconView("search", 16, "2"), 0, Qt::AlignTop);
        auto* findText = new QVBoxLayout;
        findText->setSpacing(3);
        findText->addWidget(makeLabel("Find more sheets online", 13, QFont::Medium));
        findText->addWidget(makeLabel("Sheets in this notation are shared freely online for thousands of songs — search for "
                                      "“virtual piano sheets” plus a song name. Paste one into the editor, or save it as a "
                                      ".txt file and import it.", 12, QFont::Normal, "3", true));
        find->addLayout(findText, 1);
        body()->addLayout(find);
    }

private:
    void buildRows() {
        Library::clearLayout(m_rows);
        m_spacing = HumanizerStore::instance().manual().run.at(0, 0);
        const QList<QPair<QString, QString>> rows = {
            {"a t 9", "Notes. Each trigger press plays the next one."},
            {"[tuo]", "Square brackets: keys pressed together as a chord, one press."},
            {"{tuo}", QStringLiteral("Curly brackets: a run played automatically, one press — %1 ms apart with the "
                                     "Manual Configuration. May contain [chords].").arg(m_spacing)},
            {"T $ *", "Uppercase letters and shifted digits are the black keys (sent with Shift)."},
            {"- -- ---", "Dashes: pauses for your own timing. Longer runs show darker."},
            {"| || |||", "Bar lines: visual separators. Longer runs show darker."},
        };
        for (const auto& [code, what] : rows) {
            auto* r = new QHBoxLayout;
            r->setContentsMargins(0, 4, 0, 4);
            r->setSpacing(16);
            r->addWidget(coloredSample(code), 0, Qt::AlignTop);
            r->addWidget(makeLabel(what, 12, QFont::Normal, "2", true), 1);
            m_rows->addLayout(r);
        }
    }
    QVBoxLayout* m_rows;
    int m_spacing = 0;
};

// How much of the text changed: everything outside the common start and end.
int changedChars(const QString& a, const QString& b) {
    const int n = int(std::min(a.size(), b.size()));
    int prefix = 0;
    while (prefix < n && a[prefix] == b[prefix]) ++prefix;
    int suffix = 0;
    while (suffix < n - prefix && a[a.size() - 1 - suffix] == b[b.size() - 1 - suffix]) ++suffix;
    return int(a.size() + b.size()) - 2 * (prefix + suffix);
}

// Marks lines only in `a` and lines only in `b` (longest common subsequence of lines).
void lineDiff(const QStringList& a, const QStringList& b, QVector<bool>* onlyA, QVector<bool>* onlyB) {
    const int n = int(a.size()), m = int(b.size());
    onlyA->fill(true, n);
    onlyB->fill(true, m);
    if (qint64(n) * m > 4'000'000) return;   // enormous sheets: mark everything rather than stall
    QVector<QVector<int>> L(n + 1, QVector<int>(m + 1, 0));
    for (int i = n - 1; i >= 0; --i)
        for (int j = m - 1; j >= 0; --j)
            L[i][j] = a[i] == b[j] ? L[i + 1][j + 1] + 1 : std::max(L[i + 1][j], L[i][j + 1]);
    int i = 0, j = 0;
    while (i < n && j < m) {
        if (a[i] == b[j]) { (*onlyA)[i++] = false; (*onlyB)[j++] = false; }
        else if (L[i + 1][j] >= L[i][j + 1]) ++i;
        else ++j;
    }
}

QList<QTextEdit::ExtraSelection> lineMarks(QTextDocument* doc, const QVector<bool>& marked, const QColor& color) {
    QList<QTextEdit::ExtraSelection> out;
    for (int i = 0; i < marked.size(); ++i) {
        if (!marked[i]) continue;
        const QTextBlock b = doc->findBlockByNumber(i);
        if (!b.isValid()) continue;
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(b);
        sel.format.setBackground(color);
        sel.format.setProperty(QTextFormat::FullWidthSelection, true);
        out << sel;
    }
    return out;
}

class VersionRow : public Interactive {
public:
    VersionRow(const SheetVersion& v, bool selected) : m_v(v) {
        setCheckable(true);
        setChecked(selected);
        setFixedHeight(48);
        setCursor(Qt::PointingHandCursor);
        setAccessibleName(v.savedAt.toString("d MMM yyyy, HH:mm"));
        const Notation::Sheet s = Notation::parse(v.text);
        m_meta = QStringLiteral("%1 · %2 notes").arg(v.label.isEmpty() ? QStringLiteral("Earlier version") : v.label).arg(s.events.size());
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (isChecked()) roundRect(p, r, 8, controlFill(t.raised, this), t.borderStrong);
        else roundRect(p, r, 8, withAlpha(t.hover, 0.7 * m_hover));
        drawFocus(p, r, 8);
        Icons::draw(p, "history", isChecked() ? t.text : t.text3, 12, (height() - 16) / 2.0, 16);
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(38, 7, width() - 48, 18), Qt::AlignVCenter,
                   QStringLiteral("%1 · %2").arg(m_v.savedAt.toString("d MMM yyyy, HH:mm"), Library::relativeTime(m_v.savedAt)));
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(38, 25, width() - 48, 16), Qt::AlignVCenter, m_meta);
    }
private:
    SheetVersion m_v;
    QString m_meta;
};

QLabel* fieldLabel(const QString& text) { return makeLabel(text, 12, QFont::Medium, "2"); }
const QStringList kSortNames = {"Name", "Date added", "Last opened", "Last modified", "Your order"};

// Sheets in a list order: by name, the newest added, opened or modified first, or your own order
// (`custom`: ids; sheets not in it come last, as the library has them).
void sortSheets(QVector<SheetEntry>& sheets, SheetsPage::Sort sort, const QStringList& custom) {
    using Sort = SheetsPage::Sort;
    switch (sort) {
    case Sort::Name:
        std::stable_sort(sheets.begin(), sheets.end(), [](const SheetEntry& a, const SheetEntry& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
        break;
    case Sort::Added: std::stable_sort(sheets.begin(), sheets.end(), [](const auto& a, const auto& b) { return a.created > b.created; }); break;
    case Sort::Opened: std::stable_sort(sheets.begin(), sheets.end(), [](const auto& a, const auto& b) { return a.lastOpened > b.lastOpened; }); break;
    case Sort::Modified: std::stable_sort(sheets.begin(), sheets.end(), [](const auto& a, const auto& b) { return a.modified > b.modified; }); break;
    case Sort::Custom: {
        QHash<QString, int> at;
        for (int i = 0; i < custom.size(); ++i) at.insert(custom[i], i);
        std::stable_sort(sheets.begin(), sheets.end(), [&at](const SheetEntry& a, const SheetEntry& b) {
            return at.value(a.id, INT_MAX) < at.value(b.id, INT_MAX);
        });
        break;
    }
    }
}
} // namespace

// ================================================================ SheetsPage
SheetsPage::SheetsPage() : Page("sheets", "Sheets", "Your library: browse, edit, organize and import piano sheets.") {
    setAcceptDrops(true);
    auto* imp = new Button("Import", "upload", Button::Secondary);
    imp->setToolTip("Import .txt, shhh .json or MIDI (.mid) files (Ctrl+O). You can also drop files here.");
    connect(imp, &QAbstractButton::clicked, this, [this] { importFiles(); });
    auto* create = new Button("New sheet", "plus", Button::Primary);
    create->setToolTip(AppShortcuts::instance().hint("newSheet"));
    connect(&AppShortcuts::instance(), &AppShortcuts::changed, create, [create] { create->setToolTip(AppShortcuts::instance().hint("newSheet")); });
    connect(create, &QAbstractButton::clicked, this, &SheetsPage::newSheet);
    header()->add(imp);
    header()->add(create);

    // Shown while files are dragged over the page.
    auto* drop = new Card(QMargins(18, 14, 18, 14), false, 0);
    {
        auto* h = new QHBoxLayout;
        h->addWidget(new IconView("upload", 18, "1"));
        h->addSpacing(8);
        m_dropText = makeLabel("Drop .txt, .json or MIDI files to import them. Existing sheets are never replaced.", 13,
                               QFont::Medium, "1", true);
        m_dropText->setObjectName("sheetsDropText");
        h->addWidget(m_dropText, 1);
        drop->body()->addLayout(h);
    }
    m_dropHint = drop;
    m_dropHint->hide();
    body()->addWidget(m_dropHint);

    // Results of the last import.
    m_importCard = new Card(QMargins(18, 14, 12, 14), false, 6);
    {
        auto* h = new QHBoxLayout;
        h->addWidget(new SectionLabel("Import results"));
        h->addStretch();
        auto* close = new IconButton("x", "Dismiss", 28, 15);
        connect(close, &QAbstractButton::clicked, m_importCard, &QWidget::hide);
        h->addWidget(close);
        m_importCard->body()->addLayout(h);
        m_importRows = new QVBoxLayout;
        m_importRows->setSpacing(4);
        m_importCard->body()->addLayout(m_importRows);
    }
    m_importCard->hide();
    body()->addWidget(m_importCard);

    auto* row = new ResponsiveRow(900, 16);

    // ---------------------------------------------------------------- library
    auto* listWrap = new QWidget;
    listWrap->setMinimumWidth(290);
    auto* lw = new QVBoxLayout(listWrap);
    lw->setContentsMargins(0, 0, 0, 0);
    lw->setSpacing(10);
    auto* lh = new QHBoxLayout;
    lh->addWidget(new SectionLabel("Library"));
    lh->addStretch();
    m_count = makeLabel("", 12, QFont::Medium, "3");
    lh->addWidget(m_count);
    lw->addLayout(lh);
    m_search = new QLineEdit;
    m_search->setPlaceholderText("Search by title, author or tag");
    m_search->setClearButtonEnabled(true);
    m_search->addAction(Icons::icon("search", Theme::p().text3), QLineEdit::LeadingPosition);
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString& q) { m_query = q.trimmed(); m_pager->reset(); m_rebuild.start(); });
    lw->addWidget(m_search);
    auto* tools = new QHBoxLayout;
    tools->setSpacing(6);
    m_filter = new Dropdown({}, {}, "layers");
    m_filter->setToolTip("Show all sheets, favorites, recent ones or a collection");
    m_filter->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(m_filter, &Dropdown::aboutToOpen, this, &SheetsPage::rebuildFilters);
    connect(m_filter, &Dropdown::changed, this, [this] {
        const int i = m_filter->currentIndex();
        if (i >= 0 && i < m_filterKeys.size()) setFilter(m_filterKeys[i]);
    });
    tools->addWidget(m_filter, 1);
    m_sortBox = new Dropdown(kSortNames, "Name", "arrow-down");
    m_sortBox->setToolTip("Sort");
    connect(m_sortBox, &Dropdown::changed, this, [this] { setSort(Sort(std::max(0, m_sortBox->currentIndex()))); });
    tools->addWidget(m_sortBox);
    m_viewToggle = new SegmentedControl({"List", "Grid"}, 0);
    m_viewToggle->setToolTip("List or grid");
    connect(m_viewToggle, &SegmentedControl::changed, this, [this](int i) { setGridView(i == 1); });
    tools->addWidget(m_viewToggle);
    auto* pick = new IconButton("check-circle", "Select sheets — to delete several at once", 34, 17);
    pick->setObjectName("pickSheets");
    pick->setCheckable(true);
    connect(pick, &QAbstractButton::clicked, this, [this] { setPicking(!m_picking); });
    m_pickButton = pick;
    tools->addWidget(pick);
    lw->addLayout(tools);
    // While picking: how many are picked, and what to do with them.
    m_pickBar = new Card(QMargins(12, 8, 8, 8), false, 0);
    m_pickBar->setObjectName("pickBar");
    {
        auto* h = new QHBoxLayout;
        h->setSpacing(6);
        m_pickCount = makeLabel("", 12, QFont::DemiBold, "1");
        h->addWidget(m_pickCount, 1);
        auto* all = new Button("All", "check-circle", Button::Ghost, true);
        all->setObjectName("pickAll");
        all->setToolTip("Pick every sheet in the list, on every page (search and filter apply)");
        connect(all, &QAbstractButton::clicked, this, &SheetsPage::pickAllVisible);
        h->addWidget(all);
        auto* none = new Button("None", "x", Button::Ghost, true);
        none->setToolTip("Unpick every sheet");
        connect(none, &QAbstractButton::clicked, this, [this] { m_picked.clear(); rebuildList(); });
        h->addWidget(none);
        auto* del = new Button("Delete…", "trash", Button::Danger, true);
        del->setObjectName("deletePicked");
        del->setToolTip("Delete the picked sheets — you're asked first");
        connect(del, &QAbstractButton::clicked, this, [this] { deletePicked(); });
        m_pickDelete = del;
        h->addWidget(del);
        auto* done = new Button("Done", "check", Button::Secondary, true);
        done->setToolTip("Stop selecting");
        connect(done, &QAbstractButton::clicked, this, [this] { setPicking(false); });
        h->addWidget(done);
        static_cast<Card*>(m_pickBar)->body()->addLayout(h);
    }
    m_pickBar->hide();
    lw->addWidget(m_pickBar);
    confirmDeleteMany = [this](const QStringList& names) {
        QStringList shown = names.mid(0, 6);
        QString list = QStringLiteral("“%1”").arg(shown.join(QStringLiteral("”, “")));
        if (names.size() > shown.size()) list += QStringLiteral(" and %1 more").arg(names.size() - shown.size());
        return Library::confirm(this, QStringLiteral("Delete sheets"),
                                names.size() == 1 ? QStringLiteral("Delete %1?").arg(list)
                                                  : QStringLiteral("Delete these %1 sheets?").arg(names.size()),
                                QStringLiteral("%1Their version histories go too, and they're removed from any collection. This can't be undone.")
                                    .arg(names.size() == 1 ? QString() : list + QStringLiteral(". ")),
                                names.size() == 1 ? QStringLiteral("Delete") : QStringLiteral("Delete %1 sheets").arg(names.size()));
    };
    auto* listCard = new Card(QMargins(8, 8, 8, 8), false, 2);
    m_listHost = new QWidget;
    m_list = new QVBoxLayout(m_listHost);
    m_list->setContentsMargins(0, 0, 0, 0);
    m_list->setSpacing(2);
    listCard->body()->addWidget(m_listHost);
    m_gridHost = new ResponsiveGrid(150, 3, 8);
    listCard->body()->addWidget(m_gridHost);
    lw->addWidget(listCard);
    // Pages: a few sheets at a time; the selected sheet can move to the page before or after.
    m_pager = new Pager("sheets/pageSize", true);
    m_pager->setObjectName("sheetsPager");
    connect(m_pager, &Pager::changed, this, [this] { rebuildList(); });
    auto* movePrev = new IconButton("arrow-up", "Move the selected sheet to the end of the page before", 28, 15);
    movePrev->setObjectName("movePrevPage");
    connect(movePrev, &QAbstractButton::clicked, this, [this] { moveToPage(-1); });
    auto* moveNext = new IconButton("arrow-down", "Move the selected sheet to the start of the page after", 28, 15);
    moveNext->setObjectName("moveNextPage");
    connect(moveNext, &QAbstractButton::clicked, this, [this] { moveToPage(1); });
    m_movePrev = movePrev;
    m_moveNext = moveNext;
    m_pager->addAction(movePrev);
    m_pager->addAction(moveNext);
    lw->addWidget(m_pager);
    lw->addStretch(1);
    row->box()->addWidget(listWrap, 2);

    // ----------------------------------------------------------------- detail
    auto* edWrap = new QWidget;
    auto* ew = new QVBoxLayout(edWrap);
    ew->setContentsMargins(0, 0, 0, 0);
    ew->setSpacing(12);
    ew->addWidget(new SectionLabel("Sheet"));
    auto* detail = new Card(QMargins(22, 20, 22, 18), false, 0);
    auto* nameRow = new QHBoxLayout;
    nameRow->setSpacing(8);
    m_name = new QLineEdit;
    m_name->setPlaceholderText("Sheet name");
    m_name->setMaxLength(80);
    m_name->setFont(uiFont(15, QFont::DemiBold));
    nameRow->addWidget(m_name, 1);
    m_saveState = new SaveIndicator;
    nameRow->addWidget(m_saveState);
    m_mode = new Tag("Read-only", Tag::Neutral, false);
    nameRow->addWidget(m_mode);
    m_star = new StarButton({}, 30);
    nameRow->addWidget(m_star);
    detail->body()->addLayout(nameRow);
    detail->body()->addSpacing(12);
    m_tabs = new SegmentedControl({"Sheet", "Details", "History"}, 0);
    connect(m_tabs, &SegmentedControl::changed, this, &SheetsPage::showTab);
    detail->body()->addWidget(m_tabs, 0, Qt::AlignLeft);
    detail->body()->addSpacing(14);

    // --- Sheet tab
    m_tabSheet = new QWidget;
    auto* st = new QVBoxLayout(m_tabSheet);
    st->setContentsMargins(0, 0, 0, 0);
    st->setSpacing(0);
    // Editing: Text or Visual, both on the same working copy.
    auto* editRow = new EndsRow;
    m_editBar = editRow;
    editRow->layout()->setContentsMargins(0, 0, 0, 10);
    auto* eb = editRow->left();
    m_editView = new SegmentedControl({"Visual", "Text", "Interactive text"}, 1);
    m_editView->setObjectName("editView");
    m_editView->setToolTip("Visual: the notes on a time line, as in the Visual Viewer · Text: a plain text editor, in syntax colors · "
                           "Interactive text: the same text, whose notes, [chords] and {runs} can be dragged to another place and "
                           "right-clicked for what you can do with them. All three edit the same sheet, with one undo.");
    connect(m_editView, &SegmentedControl::changed, this, [this](int i) { setEditMode(EditMode(i)); });
    eb->addWidget(m_editView);
    m_clickMenu = new Button("Note menu on click", "more", Button::Ghost, true);
    m_clickMenu->setObjectName("noteMenuOnClick");
    m_clickMenu->setCheckable(true);
    m_clickMenu->setChecked(Paths::settings().value("sheets/noteMenuOnClick", false).toBool());
    m_clickMenu->setToolTip("Interactive text: a click on a note opens what you can do with it, as right-click does. Off (the default): "
                            "a click places the cursor.");
    connect(m_clickMenu, &QAbstractButton::toggled, this, [](bool on) { Paths::settings().setValue("sheets/noteMenuOnClick", on); });
    m_clickMenu->hide();
    eb->addWidget(m_clickMenu);
    // The whole sheet up or down, in whichever view it's edited (each step one undo step).
    m_pitch = new SheetPitchButton;
    m_pitch->sheetText = [this] { return m_editor->toPlainText(); };
    m_pitch->shift = [this](int semitones) {
        if (!m_editing) return false;
        syncDoc();
        return m_visual->shiftSheet(semitones);
    };
    editRow->right()->addWidget(m_pitch);
    st->addWidget(m_editBar);
    m_editor = new SheetEditor;
    m_editor->setPlaceholderText("Paste or type a sheet, e.g.  [tu] u i o | o i u y | {tuo} …");
    m_editor->setMinimumHeight(340);
    m_editor->viewport()->installEventFilter(this);   // text dropped on it from elsewhere: recognized (eventFilter)
    st->addWidget(m_editor);
    m_doc = new SheetDocument(this);
    m_visual = new NoteWorkspace(m_doc, true);
    m_visual->setObjectName("visualEditor");
    m_visual->hide();
    st->addWidget(m_visual);
    // Notes in the text: found from the text as it is now, only while editing.
    m_editor->setNoteNavigation([this](int pos) -> std::pair<int, int> {
        // Only Interactive text treats notes as things to pick up; Text is a plain editor.
        if (!m_editing || m_editView->index() != int(EditMode::InteractiveText)) return {-1, 0};
        const Notation::Sheet sheet = Notation::parse(m_editor->toPlainText());
        for (const auto& e : sheet.events)
            if (pos >= e.start && pos < e.start + e.length) return {e.start, e.length};
        return {-1, 0};
    });
    connect(m_editor, &SheetEditor::noteClicked, this, [this](int pos) {
        if (m_editing && m_clickMenu->isChecked())
            showNoteMenu(pos, m_editor->viewport()->mapToGlobal(m_editor->cursorRect().bottomLeft() + QPoint(0, 4)));
    });
    connect(m_editor, &SheetEditor::noteContextMenu, this, [this](int pos, const QPoint& g) { if (m_editing) showNoteMenu(pos, g); });
    connect(m_editor, &SheetEditor::noteDropped, this, [this](int from, int to) { dropNotes(from, to); });
    // Visual edits: the text follows, and they count as edits (dirty, auto-save).
    // Only an edit made on the copy (Visual view, note menu, their undo/redo) changes the text. The copy
    // also "changes" when its timing is rebuilt (auto-save reloading the sheet, Humanizer changes) while
    // it still holds older text than the editor: copying it back then would erase what was just typed.
    connect(m_visual, &NoteWorkspace::edited, this, [this] {
        if (m_editing) syncEditor();
        updateDirty();
        m_recovery.start();
        if (!m_id.isEmpty() && Preferences::instance().autoSave()) m_autoSave.start();
    });
    askValue = [this](const QString& title, const QString& label, const QString& value) {
        return Library::askText(this, title, label, value, "OK");
    };
    st->addSpacing(10);
    auto* status = new QHBoxLayout;
    status->setSpacing(8);
    m_statusIcon = new IconView("check-circle", 16, "3");
    status->addWidget(m_statusIcon, 0, Qt::AlignTop);
    m_status = makeLabel("", 12, QFont::Normal, "2", true);
    status->addWidget(m_status, 1);
    m_show = new Button("Show", {}, Button::Ghost, true);
    connect(m_show, &QAbstractButton::clicked, this, &SheetsPage::jumpToIssue);
    status->addWidget(m_show, 0, Qt::AlignTop);
    st->addLayout(status);
    st->addSpacing(16);
    auto* viewRow = new EndsRow;
    m_viewActions = viewRow;
    auto* va = viewRow->left();
    auto* more = new IconButton("more", "More actions", 34, 18);
    connect(more, &QAbstractButton::clicked, this, [this, more] {
        if (!m_id.isEmpty()) Library::showMenu(m_id, this, more->mapToGlobal(QPoint(0, more->height())));
    });
    va->addWidget(more);
    auto* inWindow = new Button("Open in window", "window", Button::Ghost);
    inWindow->setToolTip("Open this sheet in a window of its own");
    connect(inWindow, &QAbstractButton::clicked, this, [this] { if (!m_id.isEmpty()) emit Bus::instance().openSheetWindow(m_id); });
    va->addWidget(inWindow);
    auto* copySheet = new Button("Copy sheet", "copy", Button::Ghost);
    copySheet->setObjectName("copySheet");
    copySheet->setToolTip("Copy the notation, to paste into a game or a message");
    connect(copySheet, &QAbstractButton::clicked, this, [this] { Library::copyNotation(m_editor->toPlainText(), m_name->text().simplified()); });
    va->addWidget(copySheet);
    auto* editBtn = new Button("Edit", "pen", Button::Secondary);
    connect(editBtn, &QAbstractButton::clicked, this, [this] { beginEdit(); });
    auto* play = new Button("Load into Autoplayer", "play", Button::Primary);
    connect(play, &QAbstractButton::clicked, this, [this] {
        if (m_id.isEmpty()) { notifyInfo("Save the sheet first"); return; }
        Library::loadIntoAutoplayer(m_id, this);
    });
    viewRow->right()->addWidget(editBtn);
    viewRow->right()->addWidget(play);
    st->addWidget(m_viewActions);
    auto* saveRow = new EndsRow;
    m_editActions = saveRow;
    auto* ea = saveRow->left();
    auto* clear = new Button("Clear", "x", Button::Ghost);
    connect(clear, &QAbstractButton::clicked, this, [this] {
        if (m_editor->document()->isEmpty()) return;
        QTextCursor c(m_editor->document());
        c.select(QTextCursor::Document);
        c.removeSelectedText(); // through the cursor, so Ctrl+Z restores it
        m_editor->setFocus();
        notifyInfo("Editor cleared — Ctrl+Z brings it back", "x");
    });
    ea->addWidget(clear);
    auto* copyEdited = new IconButton("copy", "Copy sheet — the notation as it is now, edits included", 34, 17);
    copyEdited->setObjectName("copyEditedSheet");
    connect(copyEdited, &QAbstractButton::clicked, this, [this] { Library::copyNotation(m_editor->toPlainText(), m_name->text().simplified()); });
    ea->addWidget(copyEdited);
    auto* cancel = new Button("Cancel", {}, Button::Ghost);
    cancel->setToolTip("Go back to the sheet as it was when you pressed Edit");
    connect(cancel, &QAbstractButton::clicked, this, &SheetsPage::cancelEdit);
    auto* saveAs = new Button("Save as…", "copy", Button::Secondary);
    saveAs->setObjectName("saveAsNew");
    saveAs->setToolTip("Keep these edits as a new sheet; the sheet you opened isn't changed by it");
    connect(saveAs, &QAbstractButton::clicked, this, [this] {
        SheetMeta m;
        m.name = SheetStore::instance().uniqueName(QStringLiteral("%1 (edited)").arg(m_name->text().simplified().isEmpty() ? QStringLiteral("Sheet")
                                                                                                                         : m_name->text().simplified()));
        if (const SheetEntry* e = SheetStore::instance().find(m_id)) { m.author = e->author; m.tags = e->tags; m.description = e->description; }
        if (const auto meta = Library::askSheetMeta(this, m)) saveAsNew(*meta);
    });
    auto* saveBtn = new Button("Save", "save", Button::Primary);
    saveBtn->setToolTip("Save into this sheet and stop editing  (Ctrl+S)");
    connect(saveBtn, &QAbstractButton::clicked, this, [this] { if (saveEdit()) toast("Sheet saved", "save"); });
    for (QWidget* w : std::initializer_list<QWidget*>{cancel, saveAs, saveBtn}) saveRow->right()->addWidget(w);
    st->addWidget(m_editActions);
    detail->body()->addWidget(m_tabSheet);

    // --- Details tab
    m_tabDetails = new QWidget;
    auto* dt = new QVBoxLayout(m_tabDetails);
    dt->setContentsMargins(0, 0, 0, 0);
    dt->setSpacing(6);
    // Details change only while editing, like the notes.
    m_detailsHint = makeLabel("Read-only — press Edit to change the details.", 12, QFont::Normal, "3", true);
    m_detailsHint->setObjectName("detailsReadOnly");
    dt->addWidget(m_detailsHint);
    dt->addSpacing(4);
    auto* top = new QHBoxLayout;
    top->setSpacing(18);
    auto* fields = new QVBoxLayout;
    fields->setSpacing(6);
    fields->addWidget(fieldLabel("Author"));
    m_author = new QLineEdit;
    m_author->setPlaceholderText("Composer or arranger");
    m_author->setMaxLength(80);
    fields->addWidget(m_author);
    fields->addSpacing(8);
    fields->addWidget(fieldLabel("Tags"));
    m_tags = new QLineEdit;
    m_tags->setPlaceholderText("Separate with commas, e.g. classical, practice");
    fields->addWidget(m_tags);
    fields->addStretch();
    top->addLayout(fields, 1);
    auto* thumbBox = new QVBoxLayout;
    thumbBox->setSpacing(6);
    thumbBox->addWidget(fieldLabel("Thumbnail"));
    m_thumb = new QLabel;
    m_thumb->setFixedSize(176, 96);
    thumbBox->addWidget(m_thumb);
    auto* thumbActions = new QHBoxLayout;
    thumbActions->setSpacing(4);
    auto* choose = new Button("Choose…", "image", Button::Ghost, true);
    choose->setObjectName("chooseThumbnail");
    connect(choose, &QAbstractButton::clicked, this, [this] {
        if (m_id.isEmpty()) return;
        const QString path = QFileDialog::getOpenFileName(window(), "Choose a thumbnail",
            QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), "Images (*.png *.jpg *.jpeg *.bmp *.webp)");
        if (path.isEmpty()) return;
        QString err;
        if (SheetStore::instance().setThumbnail(m_id, path, &err)) toast("Thumbnail updated", "image");
        else notifyError(err);
    });
    m_removeThumb = new Button("Remove", "x", Button::Ghost, true);
    connect(m_removeThumb, &QAbstractButton::clicked, this, [this] {
        if (SheetStore::instance().clearThumbnail(m_id)) toast("Thumbnail removed", "x");
    });
    thumbActions->addWidget(choose);
    thumbActions->addWidget(m_removeThumb);
    thumbActions->addStretch();
    thumbBox->addLayout(thumbActions);
    top->addLayout(thumbBox);
    dt->addLayout(top);
    dt->addSpacing(10);
    dt->addWidget(fieldLabel("Description"));
    m_description = new QPlainTextEdit;
    m_description->setPlaceholderText("Notes about this sheet: where it's from, how to play it, …");
    m_description->setFixedHeight(96);
    dt->addWidget(m_description);
    dt->addSpacing(10);
    auto* colHead = new QHBoxLayout;
    colHead->addWidget(fieldLabel("Collections"));
    colHead->addStretch();
    auto* addTo = new Button("Add to collection", "layers", Button::Ghost, true);
    addTo->setObjectName("addToCollection");
    connect(addTo, &QAbstractButton::clicked, this, [this, addTo] {
        if (m_id.isEmpty()) return;
        Menu m(this);
        Library::fillCollectionsMenu(&m, m_id, this);
        m.popupBelow(addTo, true);
    });
    colHead->addWidget(addTo);
    dt->addLayout(colHead);
    m_collectionChips = makeLabel("", 13, QFont::Normal, "2", true);
    dt->addWidget(m_collectionChips);
    dt->addSpacing(12);
    dt->addWidget(new Divider);
    dt->addSpacing(10);
    m_duration = makeLabel("", 12, QFont::Medium, "2", true);
    m_duration->setObjectName("sheetDuration");
    dt->addWidget(m_duration);
    dt->addSpacing(4);
    m_facts = makeLabel("", 12, QFont::Normal, "3", true);
    dt->addWidget(m_facts);
    // The estimate follows speed, Note Configuration and the sheet's own settings as they change.
    connect(&Autoplayer::instance(), &Autoplayer::planChanged, this, [this] { if (m_tabDetails->isVisible()) refreshDetails(); });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] { if (m_tabDetails->isVisible()) refreshDetails(); });
    detail->body()->addWidget(m_tabDetails);
    // Details save themselves a moment after typing stops.
    auto* detailsTimer = new QTimer(this);
    detailsTimer->setSingleShot(true);
    detailsTimer->setInterval(700);
    connect(detailsTimer, &QTimer::timeout, this, &SheetsPage::saveDetails);
    auto queueDetails = [this, detailsTimer] {
        if (m_loading || m_id.isEmpty() || !m_editing) return;
        m_saveState->setState(SaveIndicator::Saving);
        detailsTimer->start();
    };
    connect(m_author, &QLineEdit::textEdited, this, queueDetails);
    connect(m_tags, &QLineEdit::textEdited, this, queueDetails);
    connect(m_description, &QPlainTextEdit::textChanged, this, queueDetails);
    auto flushDetails = [this, detailsTimer] { if (detailsTimer->isActive()) { detailsTimer->stop(); saveDetails(); } };
    connect(m_author, &QLineEdit::editingFinished, this, flushDetails);
    connect(m_tags, &QLineEdit::editingFinished, this, flushDetails);

    // --- History tab
    m_tabHistory = new QWidget;
    auto* ht = new QVBoxLayout(m_tabHistory);
    ht->setContentsMargins(0, 0, 0, 0);
    ht->setSpacing(8);
    auto* hh = new QHBoxLayout;
    hh->addWidget(makeLabel("Each save keeps the previous text here. Restoring keeps the current text as a version first.",
                            12, QFont::Normal, "3", true), 1);
    auto* checkpoint = new Button("Keep this version", "flag", Button::Ghost, true);
    checkpoint->setObjectName("keepVersion");
    checkpoint->setToolTip("Save the current text as a version you can come back to");
    connect(checkpoint, &QAbstractButton::clicked, this, [this] {
        if (m_id.isEmpty()) return;
        flushAutoSave();
        if (SheetStore::instance().saveVersion(m_id, QStringLiteral("Kept by you"))) { toast("Version kept", "flag"); refreshVersions(); }
    });
    hh->addWidget(checkpoint, 0, Qt::AlignTop);
    ht->addLayout(hh);
    auto* versions = new QWidget;
    m_versionList = new QVBoxLayout(versions);
    m_versionList->setContentsMargins(0, 0, 0, 0);
    m_versionList->setSpacing(2);
    ht->addWidget(versions);
    m_compareBox = new QWidget;
    auto* cb = new QVBoxLayout(m_compareBox);
    cb->setContentsMargins(0, 10, 0, 0);
    cb->setSpacing(8);
    auto* ch = new QHBoxLayout;
    m_compareTitle = makeLabel("", 12, QFont::Medium, "2", true);
    ch->addWidget(m_compareTitle, 1);
    m_restoreVersion = new Button("Restore this version", "undo", Button::Secondary, true);
    connect(m_restoreVersion, &QAbstractButton::clicked, this, [this] {
        if (m_id.isEmpty() || m_versionId.isEmpty()) return;
        if (m_editing && !saveEdit()) return;
        if (!Library::confirm(this, "Restore version", "Restore this version of the sheet?",
                              "The current text is kept in the history first, so you can come back to it.", "Restore", false))
            return;
        QString err;
        if (!SheetStore::instance().restoreVersion(m_id, m_versionId, &err)) { notifyError(err); return; }
        Autoplayer::instance().reloadIfCurrent(m_id);
        m_versionId.clear();
        refreshVersions();
        toast("Version restored", "undo");
    });
    ch->addWidget(m_restoreVersion);
    cb->addLayout(ch);
    auto* panes = new QHBoxLayout;
    panes->setSpacing(10);
    auto* oldBox = new QVBoxLayout;
    oldBox->addWidget(makeLabel("SELECTED VERSION", 11, QFont::DemiBold, "3", false, false, 0.6));
    m_compareOld = new SheetEditor;
    m_compareOld->setViewer(true);
    m_compareOld->setMinimumHeight(220);
    oldBox->addWidget(m_compareOld);
    auto* newBox = new QVBoxLayout;
    newBox->addWidget(makeLabel("CURRENT", 11, QFont::DemiBold, "3", false, false, 0.6));
    m_compareNew = new SheetEditor;
    m_compareNew->setViewer(true);
    m_compareNew->setMinimumHeight(220);
    newBox->addWidget(m_compareNew);
    panes->addLayout(oldBox, 1);
    panes->addLayout(newBox, 1);
    cb->addLayout(panes);
    ht->addWidget(m_compareBox);
    detail->body()->addWidget(m_tabHistory);

    ew->addWidget(detail);
    auto* reference = new Reference;
    reference->setObjectName("notationReference");
    ew->addWidget(reference);
    ew->addStretch(1);
    row->box()->addWidget(edWrap, 3);
    body()->addWidget(row);
    finish();

    // ---------------------------------------------------------------- wiring
    m_validate.setSingleShot(true);
    m_validate.setInterval(180);
    connect(&m_validate, &QTimer::timeout, this, &SheetsPage::validate);
    m_cleanTimer.setSingleShot(true);
    m_cleanTimer.setInterval(4000);
    connect(&m_cleanTimer, &QTimer::timeout, this, [this] { m_cleanNote.clear(); validate(); });
    m_autoSave.setSingleShot(true);
    m_autoSave.setInterval(1200);
    connect(&m_autoSave, &QTimer::timeout, this, &SheetsPage::autoSave);
    m_recovery.setSingleShot(true);
    m_recovery.setInterval(800);
    connect(&m_recovery, &QTimer::timeout, this, &SheetsPage::stashRecovery);
    m_rebuild.setSingleShot(true);
    m_rebuild.setInterval(0);
    // Hidden pages catch up when they're shown (activated() rebuilds), so changes elsewhere stay cheap.
    connect(&m_rebuild, &QTimer::timeout, this, [this] { if (isVisible()) rebuildList(); });
    auto edited = [this] {
        updateDirty();
        if (!m_editing) return;
        m_recovery.start();
        if (!m_id.isEmpty() && Preferences::instance().autoSave()) m_autoSave.start();
    };
    // Re-coloring also reports textChanged, so "unsaved" compares content rather than counting events.
    connect(m_editor, &QPlainTextEdit::textChanged, this, [this, edited] {
        if (m_loading) return;
        m_validate.start();
        edited();
    });
    connect(m_editor, &SheetEditor::cleaned, this, &SheetsPage::showClean);
    connect(m_name, &QLineEdit::textEdited, this, edited);
    connect(&SheetStore::instance(), &SheetStore::changed, this, &SheetsPage::syncFromStore);
    connect(&CollectionStore::instance(), &CollectionStore::changed, this, [this] {
        refreshDetails();
        rebuildFilters();
        if (m_filterKey != "all") m_rebuild.start();
    });
    connect(&Autoplayer::instance(), &Autoplayer::sheetChanged, this, [this] { m_rebuild.start(); });
    connect(&Bus::instance(), &Bus::openSheet, this, [this](const QString& id) {
        openSheet(id);
        if (m_id == id) { SheetStore::instance().markOpened(id); rebuildList(); showPageOf(id); }
    });
    confirmCancel = [this] {
        return Library::confirm(this, "Discard changes", "Discard your changes to this sheet?",
                                "It goes back to how it was when you started editing. Auto-saved text is kept in its history.",
                                "Discard");
    };

    // Restore the library view the user left.
    QSettings& s = Paths::settings();
    m_grid = s.value("sheets/view").toString() == "grid";
    m_viewToggle->setIndex(m_grid ? 1 : 0, false);
    m_sort = Sort(std::clamp(s.value("sheets/sort", 0).toInt(), 0, int(Sort::Custom)));
    m_sortBox->setCurrent(kSortNames[int(m_sort)], false);
    rebuildFilters();
    m_listHost->setVisible(!m_grid);
    m_gridHost->setVisible(m_grid);

    const QString first = Autoplayer::instance().sheetId();
    if (const SheetEntry* e = SheetStore::instance().find(first)) loadDraft(e->id, e->name, e->text, false, false);
    else if (!SheetStore::instance().all().isEmpty()) {
        const SheetEntry& e0 = SheetStore::instance().all().first();
        loadDraft(e0.id, e0.name, e0.text, false, false);
    } else {
        loadDraft({}, "Untitled sheet", {}, false, true);
    }
    showTab(0);
    rebuildList();
    showPageOf(m_id);   // the page with the open sheet
}

void SheetsPage::activated() {
    rebuildList();
    refreshDetails();
}

// ------------------------------------------------------------- library view
void SheetsPage::setQuery(const QString& q) {
    if (m_search->text() != q) m_search->setText(q);
    m_query = q.trimmed();
    m_pager->reset();
    rebuildList();
}

void SheetsPage::setSort(Sort s) {
    m_sort = s;
    Paths::settings().setValue("sheets/sort", int(s));
    m_sortBox->setCurrent(kSortNames[int(s)], false);
    m_pager->reset();
    rebuildList();
}

void SheetsPage::setFilter(const QString& filter) {
    m_filterKey = filter.isEmpty() ? QStringLiteral("all") : filter;
    rebuildFilters();
    m_pager->reset();
    rebuildList();
}

// ------------------------------------------------------------------ pages
QStringList SheetsPage::pageIds() const { return m_visible.mid(m_pager->first(), m_pager->end() - m_pager->first()); }

void SheetsPage::showPageOf(const QString& id) {
    const int at = int(m_visible.indexOf(id));
    if (at >= 0) m_pager->setPage(m_pager->pageOf(at));
}

QStringList SheetsPage::customOrder() const {
    QStringList order;
    for (const QString& id : Paths::settings().value("sheets/order").toStringList())
        if (SheetStore::instance().find(id) && !order.contains(id)) order << id;
    for (const SheetEntry& e : SheetStore::instance().all()) if (!order.contains(e.id)) order << e.id;   // new sheets last
    return order;
}

bool SheetsPage::moveToPage(int direction) {
    if (direction == 0) return false;
    // What moves: the picked sheets of this page while picking, otherwise the selected sheet.
    const QStringList onPage = pageIds();
    QStringList moving;
    if (m_picking) { for (const QString& id : onPage) if (m_picked.contains(id)) moving << id; }
    else if (onPage.contains(m_id)) moving << m_id;
    if (moving.isEmpty()) {
        notifyInfo(m_picking ? QStringLiteral("Pick sheets on this page to move them") : QStringLiteral("Select a sheet on this page to move it"), "list");
        return false;
    }
    const int page = m_pager->page(), size = m_pager->pageSize();
    if (direction < 0 ? page == 0 : page >= m_pager->pageCount() - 1) return false;
    // The list as shown, with the sheets moved: to the end of the page before, or the start of the page after.
    QStringList shown = m_visible;
    for (const QString& id : moving) shown.removeAll(id);
    const int k = int(moving.size());
    const int at = direction < 0 ? std::max(0, page * size - k) : std::min((page + 1) * size, int(shown.size()));
    for (int i = 0; i < k; ++i) shown.insert(at + i, moving[i]);
    // Into the whole order: the sheets shown take the places shown sheets had, in their new order;
    // the ones search or filter hide keep theirs. The list keeps Your order from now on.
    QStringList order;
    if (m_sort == Sort::Custom) order = customOrder();
    else {
        QVector<SheetEntry> all = SheetStore::instance().all();
        sortSheets(all, m_sort, {});
        for (const SheetEntry& e : all) order << e.id;
    }
    int next = 0;
    const QSet<QString> inView(m_visible.begin(), m_visible.end());
    for (QString& id : order) if (inView.contains(id) && next < shown.size()) id = shown[next++];
    Paths::settings().setValue("sheets/order", order);
    const bool switched = m_sort != Sort::Custom;
    m_sort = Sort::Custom;
    Paths::settings().setValue("sheets/sort", int(m_sort));
    m_sortBox->setCurrent(kSortNames[int(m_sort)], false);
    rebuildList();
    showPageOf(moving.first());
    const SheetEntry* e = SheetStore::instance().find(moving.first());
    const QString what = k == 1 && e ? QStringLiteral("“%1”").arg(e->name) : QStringLiteral("%1 sheets").arg(k);
    toast(QStringLiteral("Moved %1 to page %2%3").arg(what).arg(m_pager->page() + 1)
              .arg(switched ? QStringLiteral(" — the list is in Your order now") : QString()), "list");
    return true;
}

void SheetsPage::refreshMoveButtons() {
    const QStringList onPage = pageIds();
    bool has = false;
    if (m_picking) { for (const QString& id : onPage) has |= m_picked.contains(id); }
    else has = onPage.contains(m_id);
    m_movePrev->setEnabled(has && m_pager->page() > 0);
    m_moveNext->setEnabled(has && m_pager->page() < m_pager->pageCount() - 1);
    const QString what = m_picking ? QStringLiteral("the picked sheets") : QStringLiteral("the selected sheet");
    m_movePrev->setToolTip(QStringLiteral("Move %1 to the end of the page before").arg(what));
    m_moveNext->setToolTip(QStringLiteral("Move %1 to the start of the page after").arg(what));
}

void SheetsPage::setGridView(bool grid) {
    m_grid = grid;
    m_viewToggle->setIndex(grid ? 1 : 0, false);
    Paths::settings().setValue("sheets/view", grid ? "grid" : "list");
    rebuildList();
}

void SheetsPage::rebuildFilters() {
    QStringList labels = {"All sheets", "Favorites", "Recently modified", "Recently imported"};
    m_filterKeys = {"all", "favorites", "recent", "imported"};
    for (const Collection& c : CollectionStore::instance().userCollections()) {
        labels << c.name;
        m_filterKeys << c.id;
    }
    int i = int(m_filterKeys.indexOf(m_filterKey));
    if (i < 0) { m_filterKey = "all"; i = 0; }
    m_filter->setOptions(labels, labels[i]);
}

void SheetsPage::rebuildList() {
    Library::clearLayout(m_list);
    m_gridHost->clear();
    auto& store = SheetStore::instance();
    if (m_picking) {
        m_picked.removeIf([&store](const QString& id) { return !store.find(id); });
        m_pickCount->setText(m_picked.isEmpty() ? QStringLiteral("Click sheets to select them")
                                                : QStringLiteral("%1 selected").arg(m_picked.size()));
        m_pickDelete->setEnabled(!m_picked.isEmpty());
    }
    QVector<SheetEntry> sheets;
    const QDateTime week = QDateTime::currentDateTime().addDays(-7);
    const QDateTime importWindow = QDateTime::currentDateTime().addDays(-CollectionStore::kRecentImportDays);
    const Collection col = CollectionStore::instance().find(m_filterKey);
    const bool inCollection = !col.id.isEmpty() && !col.smart;
    for (const SheetEntry& e : store.all()) {
        if (m_filterKey == "favorites" && !e.favorite) continue;
        if (m_filterKey == "recent" && e.modified < week) continue;
        if (m_filterKey == "imported" && (!e.imported.isValid() || e.imported < importWindow)) continue;
        if (inCollection && !col.sheetIds.contains(e.id)) continue;
        if (!m_query.isEmpty() && !e.name.contains(m_query, Qt::CaseInsensitive) &&
            !e.author.contains(m_query, Qt::CaseInsensitive) && !e.tags.join(' ').contains(m_query, Qt::CaseInsensitive))
            continue;
        sheets << e;
    }
    sortSheets(sheets, m_sort, m_sort == Sort::Custom ? customOrder() : QStringList());
    if (m_filterKey == "recent" && m_sort != Sort::Custom) // "recently modified" reads newest first (unless in your own order)
        std::stable_sort(sheets.begin(), sheets.end(), [](const auto& a, const auto& b) { return a.modified > b.modified; });

    m_visible.clear();
    for (const SheetEntry& e : sheets) m_visible << e.id;   // every page
    m_pager->setCount(int(sheets.size()));
    m_pager->setVisible(!sheets.isEmpty());
    const qsizetype total = store.all().size();
    m_count->setText(sheets.size() == total ? QStringLiteral("%1 sheet%2").arg(total).arg(total == 1 ? "" : "s")
                                            : QStringLiteral("%1 of %2").arg(sheets.size()).arg(total));
    if (sheets.isEmpty()) {
        QString text;
        if (total == 0) text = "No sheets yet. Press New sheet to paste one, or import .txt files — you can drop them here.";
        else if (!m_query.isEmpty()) text = QStringLiteral("No sheets match “%1”.").arg(m_query);
        else if (m_filterKey == "favorites") text = "No favorites yet. Use the star on a sheet to add it.";
        else if (inCollection) text = "This collection is empty. Add sheets from their menu or in Collections.";
        else text = "No sheets here.";
        auto* empty = makeLabel(text, 12, QFont::Normal, "3", true);
        empty->setContentsMargins(10, 10, 10, 10);
        m_list->addWidget(empty);
        m_listHost->setVisible(true);
        m_gridHost->setVisible(false);
        refreshMoveButtons();
        return;
    }
    m_listHost->setVisible(!m_grid);
    m_gridHost->setVisible(m_grid);
    // Only the page shown is built: a big library stays quick.
    for (int i = m_pager->first(); i < m_pager->end(); ++i) {
        const SheetEntry& e = sheets[i];
        auto* item = new SheetItem(e, m_grid ? SheetItem::Tile : SheetItem::Row);
        item->setSelected(e.id == m_id);
        if (m_sort == Sort::Opened)
            item->setSubtitle(QStringLiteral("%1 · opened %2").arg(Library::noteCount(e), Library::relativeTime(e.lastOpened)));
        else if (m_sort == Sort::Added)
            item->setSubtitle(QStringLiteral("%1 · added %2").arg(Library::noteCount(e), Library::relativeTime(e.created)));
        const QString id = e.id;
        if (m_picking) {
            item->setPickMode(true);
            item->setPicked(m_picked.contains(id));
            item->setSelected(false);
        }
        connect(item, &QAbstractButton::clicked, this, [this, id] {
            if (m_picking) { togglePicked(id); return; }
            openSheet(id);
            if (m_id == id) SheetStore::instance().markOpened(id);
        });
        connect(item, &SheetItem::opened, this, [this](const QString& sid) { Library::loadIntoAutoplayer(sid, this); });
        if (m_grid) m_gridHost->add(item);
        else m_list->addWidget(item);
    }
    refreshMoveButtons();
}

// ---------------------------------------------------------------- picking
void SheetsPage::setPicking(bool on) {
    m_picking = on;
    m_picked.clear();
    m_pickButton->setChecked(on);
    m_pickBar->setVisible(on);
    rebuildList();
}

void SheetsPage::togglePicked(const QString& id) {
    if (!m_picking || !SheetStore::instance().find(id)) return;
    if (m_picked.contains(id)) m_picked.removeAll(id); else m_picked << id;
    for (SheetItem* item : findChildren<SheetItem*>())
        if (item->sheetId() == id) item->setPicked(m_picked.contains(id));
    const qsizetype n = m_picked.size();
    m_pickCount->setText(n ? QStringLiteral("%1 selected").arg(n) : QStringLiteral("Click sheets to select them"));
    m_pickDelete->setEnabled(n > 0);
    refreshMoveButtons();
}

void SheetsPage::pickAllVisible() {
    if (!m_picking) setPicking(true);
    for (const QString& id : m_visible) if (!m_picked.contains(id)) m_picked << id;
    rebuildList();
}

QStringList SheetsPage::pickedIds() const { return m_picked; }

int SheetsPage::deletePicked() {
    QStringList ids, names;
    for (const QString& id : m_picked)
        if (const SheetEntry* e = SheetStore::instance().find(id)) { ids << id; names << e->name; }
    if (ids.isEmpty()) { notifyInfo("Select the sheets to delete first", "trash"); return 0; }
    if (!confirmDeleteMany || !confirmDeleteMany(names)) return 0;
    // The sheet open here goes too: leave it first (its unsaved edits are given up with it).
    if (ids.contains(m_id)) finishEditing();
    const QStringList done = SheetStore::instance().removeMany(ids);
    m_picked.clear();
    setPicking(false);
    if (done.size() < ids.size())
        notifyError(QStringLiteral("%1 of %2 sheets couldn't be deleted").arg(ids.size() - done.size()).arg(ids.size()));
    if (!done.isEmpty())
        toast(done.size() == 1 ? QStringLiteral("Deleted “%1”").arg(names.value(ids.indexOf(done.first())))
                               : QStringLiteral("Deleted %1 sheets").arg(done.size()), "trash");
    return int(done.size());
}

// ---------------------------------------------------------------- tabs
// Every tab is open while a sheet is new too: its details wait in the form and are saved
// with the sheet; nothing typed in any tab is lost by switching.
void SheetsPage::showTab(int tab) {
    tab = std::clamp(tab, 0, 2);
    m_tabs->setIndex(tab, false);
    m_tabSheet->setVisible(tab == 0);
    m_tabDetails->setVisible(tab == 1);
    m_tabHistory->setVisible(tab == 2);
    if (auto* ref = findChild<QWidget*>("notationReference")) ref->setVisible(tab == 0);
    if (tab == 1) refreshDetails();
    if (tab == 2) refreshVersions();
}

void SheetsPage::refreshDetails() {
    const SheetEntry* e = SheetStore::instance().find(m_id);
    m_star->setSheet(m_id);
    m_star->setVisible(e != nullptr);
    const QString later = QStringLiteral("Available once the sheet is saved");
    for (const char* name : {"chooseThumbnail", "addToCollection", "keepVersion"})
        if (auto* b = findChild<QAbstractButton*>(name)) {
            const bool details = QByteArray(name) != "keepVersion";
            b->setEnabled(e != nullptr && (m_editing || !details));
            b->setToolTip(!e ? later : details && !m_editing ? QStringLiteral("Press Edit to change the details") : QString());
        }
    m_removeThumb->setEnabled(m_editing);
    if (!e) {
        // A new sheet: what's typed here stays in the form and is saved with the sheet.
        SheetEntry draft;
        draft.name = m_name->text().simplified().isEmpty() ? QStringLiteral("Untitled sheet") : m_name->text().simplified();
        m_thumb->setPixmap(Library::art(draft, m_thumb->size()));
        m_removeThumb->hide();
        m_collectionChips->setText(QStringLiteral("Add it to collections once it's saved."));
        m_facts->setText(QStringLiteral("Not saved yet — the author, tags and description are saved with the sheet."));
        m_duration->setText(QString());
        return;
    }
    m_loading = true;
    if (!m_author->hasFocus()) m_author->setText(e->author);
    if (!m_tags->hasFocus()) m_tags->setText(e->tags.join(QStringLiteral(", ")));
    if (!m_description->hasFocus() && m_description->toPlainText() != e->description) m_description->setPlainText(e->description);
    m_loading = false;
    m_thumb->setPixmap(Library::art(*e, m_thumb->size()));
    m_removeThumb->setVisible(!e->thumbnail.isEmpty());
    QStringList cols;
    if (e->favorite) cols << QStringLiteral("Favorites");
    for (const Collection& c : CollectionStore::instance().containing(e->id)) cols << c.name;
    m_collectionChips->setText(cols.isEmpty() ? QStringLiteral("Not in any collection yet.") : cols.join(QStringLiteral("  ·  ")));
    QStringList facts;
    facts << QStringLiteral("Created %1").arg(e->created.toString("d MMM yyyy, HH:mm"));
    facts << QStringLiteral("Modified %1").arg(e->modified.toString("d MMM yyyy, HH:mm"));
    facts << QStringLiteral("Last opened %1").arg(e->lastOpened.isValid() ? e->lastOpened.toString("d MMM yyyy, HH:mm") : QStringLiteral("never"));
    if (e->imported.isValid()) facts << QStringLiteral("Imported %1").arg(e->imported.toString("d MMM yyyy"));
    m_facts->setText(facts.join(QStringLiteral("   ·   ")));
    // How long it plays — the same estimate the Autoplayer shows for it.
    const qint64 est = Autoplayer::instance().estimateMs(e->id);
    const Preferences& prefs = Preferences::instance();
    m_duration->setText(est < 0 ? QStringLiteral("Playing time: fix the sheet's notation errors to see how long it plays.")
                                : QStringLiteral("Playing time: about %1 — at %2% speed, with %3 timing (Automatic, from the first note to the last).")
                                      .arg(Autoplayer::formatEstimate(est)).arg(prefs.speedPercent())
                                      .arg(prefs.originalTiming() ? QStringLiteral("the Original") : QStringLiteral("Configured")));
}

void SheetsPage::saveDetails() {
    const SheetEntry* e = SheetStore::instance().find(m_id);
    if (!e) { m_saveState->setState(SaveIndicator::Hidden); return; }
    SheetMeta meta{e->name, m_description->toPlainText(), m_author->text(), {}};
    for (const QString& t : m_tags->text().split(',', Qt::SkipEmptyParts)) meta.tags << t.trimmed();
    QString err;
    if (SheetStore::instance().setMeta(m_id, meta, &err)) m_saveState->setState(SaveIndicator::Saved);
    else { m_saveState->setState(SaveIndicator::Failed); notifyError(err); }
}

void SheetsPage::refreshVersions() {
    Library::clearLayout(m_versionList);
    const auto versions = SheetStore::instance().versions(m_id);
    if (versions.isEmpty()) {
        m_versionList->addWidget(makeLabel(m_id.isEmpty() ? "A new sheet has no versions yet: once it's saved, each save keeps the previous text here."
                                                          : "No earlier versions yet.", 12, QFont::Normal, "3", true));
        m_compareBox->hide();
        return;
    }
    int selected = -1;
    for (int i = 0; i < versions.size(); ++i) {
        if (versions[i].id == m_versionId) selected = i;
        auto* row = new VersionRow(versions[i], versions[i].id == m_versionId);
        const QString vid = versions[i].id;
        connect(row, &QAbstractButton::clicked, this, [this, vid] {
            m_versionId = vid;
            refreshVersions();
        });
        m_versionList->addWidget(row);
    }
    if (selected < 0) m_compareBox->hide();
    else showVersion(selected);
}

void SheetsPage::showVersion(int row) {
    const auto versions = SheetStore::instance().versions(m_id);
    const SheetEntry* e = SheetStore::instance().find(m_id);
    if (!e || row < 0 || row >= versions.size()) return;
    const SheetVersion& v = versions[row];
    m_versionId = v.id;
    m_compareTitle->setText(QStringLiteral("%1 (%2) compared with the current sheet. Changed lines are marked.")
                                .arg(v.savedAt.toString("d MMM yyyy, HH:mm"), v.label.isEmpty() ? "earlier version" : v.label.toLower()));
    m_compareOld->setPlainText(v.text);
    m_compareNew->setPlainText(e->text);
    QVector<bool> onlyOld, onlyNew;
    lineDiff(v.text.split('\n'), e->text.split('\n'), &onlyOld, &onlyNew);
    const Palette& t = Theme::p();
    m_compareOld->setIssueMarks(lineMarks(m_compareOld->document(), onlyOld, withAlpha(t.danger, 0.16)));
    m_compareNew->setIssueMarks(lineMarks(m_compareNew->document(), onlyNew, withAlpha(t.success, 0.16)));
    m_restoreVersion->setEnabled(v.text != e->text);
    m_restoreVersion->setToolTip(v.text == e->text ? "Same as the current text" : QString());
    m_compareBox->show();
}

// ----------------------------------------------------------------- modes
void SheetsPage::setEditing(bool on) {
    m_editing = on;
    m_editor->setViewer(!on);
    m_editBar->setVisible(on);
    m_pitch->resetMoved();
    if (!on) {
        m_editView->setIndex(int(EditMode::Text), false);
        m_visual->hide();
        m_editor->show();
        m_editor->setNoteDragging(false);
        m_clickMenu->hide();
    } else {
        // Editing opens in the view used last.
        const int saved = Paths::settings().value("sheets/editMode", int(EditMode::Text)).toInt();
        const EditMode mode = saved == int(EditMode::InteractiveText) ? EditMode::InteractiveText : EditMode::Text;
        m_editView->setIndex(int(mode), false);
        m_textMode = mode;
        m_editor->setNoteDragging(mode == EditMode::InteractiveText);
        m_clickMenu->setVisible(mode == EditMode::InteractiveText);
    }
    m_name->setReadOnly(!on);
    // The details too: read-only unless editing.
    for (QLineEdit* l : {m_author, m_tags}) {
        l->setReadOnly(!on);
        l->style()->unpolish(l);
        l->style()->polish(l);
    }
    m_description->setReadOnly(!on);
    m_detailsHint->setVisible(!on);
    refreshDetails();
    m_mode->setText(on ? QStringLiteral("Editing") : QStringLiteral("Read-only"));
    m_mode->setTone(on ? Tag::Accent : Tag::Neutral);
    m_viewActions->setVisible(!on);
    m_editActions->setVisible(on);
    m_name->style()->unpolish(m_name);   // read-only styling
    m_name->style()->polish(m_name);
}

bool SheetsPage::beginEdit() {
    if (m_editing) return true;
    if (!m_id.isEmpty() && !SheetStore::instance().claimEdit(m_id, this)) {
        notifyInfo(QStringLiteral("“%1” is being edited in another window").arg(m_name->text()), "window");
        return false;
    }
    m_baseName = m_name->text();
    m_baseText = m_editor->toPlainText();
    m_doc->loadSheet(m_id, m_baseText);
    m_editBase = m_doc->state();
    m_docSaved = false;
    showTab(0);
    setEditing(true);
    m_saveState->setState(SaveIndicator::Hidden);
    m_editor->setFocus();
    return true;
}

void SheetsPage::flushAutoSave() {
    if (m_autoSave.isActive()) {
        m_autoSave.stop();
        autoSave();
    }
}

void SheetsPage::autoSave() {
    if (!m_editing || m_id.isEmpty() || !Preferences::instance().autoSave()) return;
    const SheetEntry* e = SheetStore::instance().find(m_id);
    if (!e) return;
    const QString name = m_name->text().simplified();
    const QString text = m_editor->toPlainText();
    if (name.isEmpty()) { m_saveState->setState(SaveIndicator::Unsaved); return; }
    const bool notes = m_doc->dirty();
    if (e->name == name && e->text == text && !notes) { m_dirty = false; m_saveState->setState(SaveIndicator::Saved); return; }
    m_saveState->setState(SaveIndicator::Saving);
    QString err;
    if ((e->name != name || e->text != text) && !SheetStore::instance().update(m_id, name, text, &err)) {
        m_saveState->setState(SaveIndicator::Failed);
        notifyError(err);
        return;
    }
    if (notes) {   // per-note settings, labels and sections made in the Visual view (or the note menu)
        syncDoc();
        if (!m_doc->save(&err)) { m_saveState->setState(SaveIndicator::Failed); notifyError(err); return; }
        m_docSaved = true;
    }
    Autoplayer::instance().reloadIfCurrent(m_id);
    Recovery::instance().drop(QStringLiteral("sheets"));
    m_dirty = false;
    m_saveState->setState(SaveIndicator::Saved);
}

bool SheetsPage::saveEdit() {
    QString err;
    const QString name = m_name->text().simplified();
    if (name.isEmpty()) {
        notifyInfo("Give the sheet a name");
        m_name->setFocus();
        return false;
    }
    m_autoSave.stop();
    const QString text = m_editor->toPlainText();
    if (m_id.isEmpty()) {
        const QString id = SheetStore::instance().create(SheetStore::instance().uniqueName(name), text, &err);
        if (id.isEmpty()) { notifyError(err); return false; }
        m_id = id;
        // Details typed while the sheet was new are saved with it.
        if (!m_author->text().trimmed().isEmpty() || !m_tags->text().trimmed().isEmpty() || !m_description->toPlainText().trimmed().isEmpty())
            saveDetails();
    } else if (!SheetStore::instance().update(m_id, name, text, &err)) {
        notifyError(err);
        return false;
    }
    if (m_doc->dirty()) {
        syncDoc();
        m_doc->setSheetId(m_id);
        if (!m_doc->save(&err)) { notifyError(err); return false; }
    }
    SheetStore::instance().releaseEdit(m_id, this);
    Recovery::instance().drop(QStringLiteral("sheets"));
    const SheetEntry* e = SheetStore::instance().find(m_id);
    Autoplayer::instance().reloadIfCurrent(m_id);
    loadDraft(m_id, e ? e->name : name, e ? e->text : text, false, false); // back to read-only
    m_saveState->setState(SaveIndicator::Saved);
    return true;
}

void SheetsPage::cancelEdit() {
    m_autoSave.stop();
    const SheetEntry* e = SheetStore::instance().find(m_id);
    const QString current = m_editor->toPlainText();
    // A few stray characters go without asking; real work gets a confirmation.
    if (m_editing && changedChars(current, m_baseText) > 10 && confirmCancel && !confirmCancel()) return;
    if (e) {
        // Auto-save may already have stored some of the edits: put the sheet back, keeping them as a version.
        if (e->text != m_baseText || e->name != m_baseName.simplified()) {
            SheetStore::instance().saveVersion(m_id, QStringLiteral("Before cancelling"));
            QString err;
            if (!SheetStore::instance().update(m_id, m_baseName.simplified().isEmpty() ? e->name : m_baseName, m_baseText, &err))
                notifyError(err);
            Autoplayer::instance().reloadIfCurrent(m_id);
        }
        if (m_docSaved) {   // auto-save stored note settings too: put them back as they were
            m_doc->loadSheet(m_id, m_baseText);
            m_doc->commit(m_editBase);
            QString err;
            if (!m_doc->save(&err)) notifyError(err);
            m_docSaved = false;
        }
        SheetStore::instance().releaseEdit(m_id, this);
        Recovery::instance().drop(QStringLiteral("sheets"));
        e = SheetStore::instance().find(m_id);
        if (e) {
            loadDraft(e->id, e->name, e->text, false, false);
            m_saveState->setState(SaveIndicator::Hidden);
            return;
        }
    }
    Recovery::instance().drop(QStringLiteral("sheets"));
    const QString fallback = SheetStore::instance().find(Autoplayer::instance().sheetId()) ? Autoplayer::instance().sheetId()
                           : SheetStore::instance().all().isEmpty() ? QString() : SheetStore::instance().all().first().id;
    if (const SheetEntry* f = SheetStore::instance().find(fallback)) loadDraft(f->id, f->name, f->text, false, false);
    else loadDraft({}, "Untitled sheet", {}, false, true);
    m_saveState->setState(SaveIndicator::Hidden);
}

void SheetsPage::updateDirty() {
    if (!m_editing) { setDirty(false); return; }
    const SheetEntry* e = SheetStore::instance().find(m_id);
    const QString text = m_editor->toPlainText(), name = m_name->text();
    setDirty(e ? (text != e->text || name.simplified() != e->name || m_doc->dirty()) : (!text.isEmpty() || name != m_baseName));
}

void SheetsPage::setDirty(bool dirty) {
    m_dirty = dirty;
    if (!dirty) return;
    const bool auto_ = Preferences::instance().autoSave() && !m_id.isEmpty();
    m_saveState->setState(auto_ ? SaveIndicator::Saving : SaveIndicator::Unsaved);
}

void SheetsPage::stashRecovery() {
    if (!m_editing || !m_dirty) { Recovery::instance().drop(QStringLiteral("sheets")); return; }
    const SheetEntry* e = SheetStore::instance().find(m_id);
    RecoveryDraft d;
    d.key = QStringLiteral("sheets");
    d.sheetId = m_id;
    d.name = m_name->text();
    d.text = m_editor->toPlainText();
    d.baseText = e ? e->text : QString();
    d.source = QStringLiteral("the Sheets page");
    Recovery::instance().stash(d);
}

bool SheetsPage::confirmDiscard() {
    if (!m_editing) return true;
    auto finish = [this] {
        if (!m_id.isEmpty()) SheetStore::instance().releaseEdit(m_id, this);
        Recovery::instance().drop(QStringLiteral("sheets"));
        return true;
    };
    if (!m_id.isEmpty() && Preferences::instance().autoSave()) flushAutoSave();   // auto-saved: leaving just finishes editing
    if (!m_dirty) return finish();
    QMessageBox box(QMessageBox::Question, "Unsaved changes",
                    QStringLiteral("Save changes to “%1” first?").arg(m_name->text().trimmed()),
                    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, window());
    box.setDefaultButton(QMessageBox::Save);
    applyNativeTitleBar(&box);
    const int answer = box.exec();
    if (answer == QMessageBox::Cancel) return false;
    if (answer == QMessageBox::Save) return saveEdit();
    return finish();
}

void SheetsPage::openSheet(const QString& id) {
    if (id == m_id && !m_id.isEmpty()) return;
    const SheetEntry* e = SheetStore::instance().find(id);
    if (!e || !confirmDiscard()) return;
    m_versionId.clear();
    loadDraft(e->id, e->name, e->text, false, false);
    m_saveState->setState(SaveIndicator::Hidden);
    showTab(m_tabs->index());
}

void SheetsPage::newSheet() {
    if (!confirmDiscard()) return;
    navigateTo("sheets");
    loadDraft({}, SheetStore::instance().uniqueName("Untitled sheet"), {}, false, true);
    m_saveState->setState(SaveIndicator::Hidden);
    showTab(0);
    m_name->setFocus();
    m_name->selectAll();
}

void SheetsPage::restoreDraft(const RecoveryDraft& d) {
    if (!confirmDiscard()) return;
    const SheetEntry* e = SheetStore::instance().find(d.sheetId);
    if (e && !SheetStore::instance().claimEdit(e->id, this)) {
        notifyInfo(QStringLiteral("“%1” is being edited in another window").arg(e->name));
        return;
    }
    // The recovered text opens as unsaved edits: Save keeps it, Cancel goes back to the saved sheet.
    loadDraft(e ? e->id : QString(), d.name.isEmpty() ? QStringLiteral("Recovered sheet") : d.name, d.text, true, true);
    m_baseName = e ? e->name : d.name;
    m_baseText = e ? e->text : QString();
    updateDirty();
    m_saveState->setState(SaveIndicator::Unsaved);
    showTab(0);
    stashRecovery();
}

void SheetsPage::loadDraft(const QString& id, const QString& name, const QString& text, bool dirty, bool editing) {
    m_loading = true;
    // Another sheet, or a new one: the details form starts from that sheet's (empty when new).
    if (id != m_id || id.isEmpty()) {
        m_author->clear();
        m_tags->clear();
        m_description->clear();
    }
    m_id = id;
    m_name->setText(name);
    m_editor->setPlainText(text);
    m_loading = false;
    m_baseName = name;
    m_baseText = text;
    setEditing(editing);
    m_dirty = dirty;
    validate();
    refreshDetails();
    if (m_tabs->index() == 2) refreshVersions();
    m_rebuild.start();
}

// Sheets also change elsewhere (Autoplayer editor, sheet windows, restores): follow those
// changes unless the user is editing this one here.
void SheetsPage::syncFromStore() {
    const SheetEntry* e = SheetStore::instance().find(m_id);
    if (!m_id.isEmpty() && !e) {
        // The sheet shown here was deleted.
        m_autoSave.stop();
        m_editing = false;
        m_dirty = false;
        Recovery::instance().drop(QStringLiteral("sheets"));
        const auto& all = SheetStore::instance().all();
        if (!all.isEmpty()) loadDraft(all.first().id, all.first().name, all.first().text, false, false);
        else loadDraft({}, "Untitled sheet", {}, false, true);
        return;
    }
    if (e && !m_editing && (e->text != m_editor->toPlainText() || e->name != m_name->text()))
        loadDraft(e->id, e->name, e->text, false, false);
    refreshDetails();
    if (m_tabs->index() == 2 && !m_editing) refreshVersions();
    m_rebuild.start();
}

// ----------------------------------------------------------- validation
void SheetsPage::showClean(int removed) {
    m_cleanNote = QStringLiteral("Removed %1 unsupported character%2").arg(removed).arg(removed == 1 ? "" : "s");
    m_cleanTimer.start();
    validate();
}

void SheetsPage::validate() {
    const Notation::Sheet& sheet = m_editor->highlighter()->sheet();  // shared with the coloring
    QList<QTextEdit::ExtraSelection> marks;
    const Palette& t = Theme::p();
    for (const Notation::Issue& i : sheet.issues) {
        if (i.position >= m_editor->document()->characterCount() - 1) continue;
        QTextEdit::ExtraSelection sel;
        sel.cursor = QTextCursor(m_editor->document());
        sel.cursor.setPosition(i.position);
        sel.cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        const QColor c = i.severity == Notation::Issue::Error ? t.danger : t.warning;
        sel.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        sel.format.setUnderlineColor(c);
        sel.format.setToolTip(i.message);
        marks << sel;
    }
    m_editor->setIssueMarks(marks);

    m_issuePos = -1;
    for (const auto& i : sheet.issues)
        if (i.severity == Notation::Issue::Error) { m_issuePos = i.position; break; }
    if (m_issuePos < 0 && !sheet.issues.isEmpty()) m_issuePos = sheet.issues.first().position;

    bool errors = false;
    QString text = sheetSummary(m_editor->toPlainText(), &errors);
    if (!m_cleanNote.isEmpty()) text = m_cleanNote + QStringLiteral(" · ") + text;
    m_status->setText(text);
    m_statusIcon->setIcon(errors ? "x" : sheet.events.isEmpty() ? "info" : "check-circle");
    m_statusIcon->setTone(errors ? "1" : "2");
    m_show->setVisible(m_issuePos >= 0);
}

void SheetsPage::jumpToIssue() {
    if (m_issuePos < 0) return;
    QTextCursor c(m_editor->document());
    c.setPosition(std::min(m_issuePos, m_editor->document()->characterCount() - 1));
    c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
    m_editor->setTextCursor(c);
    m_editor->centerCursor();
    m_editor->setFocus();
}

// ---------------------------------------------------------------- import
void SheetsPage::importFiles(const QStringList& chosen) {
    QStringList paths = chosen;
    if (paths.isEmpty())
        paths = QFileDialog::getOpenFileNames(window(), "Import sheets",
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
            "Piano sheets (*.txt *.json *.mid *.midi);;Text files (*.txt);;shhh sheets (*.json);;MIDI files (*.mid *.midi)");
    if (paths.isEmpty()) return;
    navigateTo("sheets");
    // MIDI files have tracks and options to choose: each opens the MIDI import first.
    QStringList others;
    for (const QString& path : paths) {
        if (!path.endsWith(".mid", Qt::CaseInsensitive) && !path.endsWith(".midi", Qt::CaseInsensitive)) { others << path; continue; }
        MidiImportDialog dlg(path, window());
        if (!dlg.loaded()) { notifyError(QStringLiteral("%1: %2").arg(QFileInfo(path).fileName(), dlg.error())); continue; }
        if (dlg.exec() != QDialog::Accepted || dlg.importedId().isEmpty()) continue;
        if (const SheetEntry* e = SheetStore::instance().find(dlg.importedId())) {
            if (confirmDiscard()) loadDraft(e->id, e->name, e->text, false, false);
            if (dlg.loadAfter()) {
                Autoplayer::instance().setMode(Autoplayer::Mode::Automatic);
                Library::loadIntoAutoplayer(e->id, this);
            }
        }
    }
    if (others.isEmpty()) return;
    const QVector<ImportResult> results = SheetStore::instance().importFiles(others);
    showImportResults(results);
    int ok = 0;
    QString firstId;
    for (const auto& r : results) if (r.ok) { ++ok; if (firstId.isEmpty()) firstId = r.id; }
    if (ok == 0) {
        notifyError(results.size() == 1 ? results.first().message : QStringLiteral("None of the files could be imported"));
        return;
    }
    const SheetEntry* first = SheetStore::instance().find(firstId);
    toast(ok == 1 ? QStringLiteral("Imported “%1”").arg(first ? first->name : QString())
                  : QStringLiteral("Imported %1 sheets").arg(ok), "upload");
    if (first && confirmDiscard()) {
        loadDraft(first->id, first->name, first->text, false, false);
        m_saveState->setState(SaveIndicator::Hidden);
    }
}

void SheetsPage::showImportResults(const QVector<ImportResult>& results) {
    Library::clearLayout(m_importRows);
    for (const ImportResult& r : results) {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(new IconView(r.ok ? "check-circle" : "x", 15, r.ok ? "2" : "1"), 0, Qt::AlignTop);
        auto* file = makeLabel(r.file, 13, QFont::Medium);
        file->setMinimumWidth(160);
        row->addWidget(file, 0, Qt::AlignTop);
        QString msg = r.ok ? QStringLiteral("Added as “%1”").arg(r.name) : r.message;
        if (r.ok && !r.message.isEmpty()) msg += QStringLiteral(" · ") + r.message;
        row->addWidget(makeLabel(msg, 12, QFont::Normal, r.ok ? "2" : "1", true), 1);
        if (r.ok) {
            auto* open = new Button("Open", {}, Button::Ghost, true);
            const QString id = r.id;
            connect(open, &QAbstractButton::clicked, this, [this, id] { openSheet(id); });
            row->addWidget(open, 0, Qt::AlignTop);
        }
        m_importRows->addLayout(row);
    }
    m_importCard->setVisible(!results.isEmpty());
}

void SheetsPage::dragEnterEvent(QDragEnterEvent* e) {
    bool any = false;
    for (const QUrl& u : e->mimeData()->urls()) {
        const QString f = u.toLocalFile();
        any |= u.isLocalFile() && (SheetStore::isImportable(f) || f.endsWith(".mid", Qt::CaseInsensitive) || f.endsWith(".midi", Qt::CaseInsensitive));
    }
    const bool text = !any && Library::hasDroppedText(e->mimeData());
    if (!any && !text) { e->ignore(); return; }
    e->acceptProposedAction();
    m_dropText->setText(text ? QStringLiteral("Drop the text: the sheet in it is recognized and added to your library as a new sheet.")
                             : QStringLiteral("Drop .txt, .json or MIDI files to import them. Existing sheets are never replaced."));
    m_dropHint->show();
}

void SheetsPage::dragLeaveEvent(QDragLeaveEvent* e) {
    m_dropHint->hide();
    Page::dragLeaveEvent(e);
}

void SheetsPage::dropEvent(QDropEvent* e) {
    m_dropHint->hide();
    QStringList paths;
    for (const QUrl& u : e->mimeData()->urls())
        if (u.isLocalFile()) paths << u.toLocalFile();
    if (paths.isEmpty()) {
        const QString text = Library::droppedText(e->mimeData());
        if (text.isEmpty()) return;
        e->acceptProposedAction();
        // After the drop has finished: a question may come first (unsaved edits).
        QTimer::singleShot(0, this, [this, text] { dropText(text); });
        return;
    }
    e->acceptProposedAction();
    importFiles(paths);
}

QString SheetsPage::dropText(const QString& text) {
    // What's open with unsaved edits is asked about before a new sheet takes its place.
    const SheetText::Recognized rec = SheetText::recognize(text);
    if (rec.ok() && !confirmDiscard()) return {};
    const QString id = Library::importDroppedText(text);
    if (id.isEmpty()) return {};
    navigateTo("sheets");
    if (const SheetEntry* entry = SheetStore::instance().find(id)) {
        if (m_editing) setEditing(false);
        loadDraft(entry->id, entry->name, entry->text, false, false);
        m_saveState->setState(SaveIndicator::Hidden);
        rebuildList();
        showPageOf(id);
    }
    return id;
}

// Text dropped on the editor from somewhere else is a sheet to recognize, not text to type in;
// text dragged inside the editor (moving it, or notes in Interactive text) stays the editor's.
bool SheetsPage::eventFilter(QObject* o, QEvent* e) {
    if (o == m_editor->viewport() && (e->type() == QEvent::DragEnter || e->type() == QEvent::DragMove || e->type() == QEvent::Drop
                                      || e->type() == QEvent::DragLeave)) {
        if (e->type() == QEvent::DragLeave) { m_dropHint->hide(); return false; }
        auto* d = static_cast<QDropEvent*>(e);
        const bool fromEditor = d->source() == m_editor || d->source() == m_editor->viewport();
        bool files = false;
        for (const QUrl& u : d->mimeData()->urls()) files |= u.isLocalFile();
        if (fromEditor || (!files && !Library::hasDroppedText(d->mimeData()))) return false;
        if (e->type() == QEvent::DragEnter) { dragEnterEvent(static_cast<QDragEnterEvent*>(e)); return true; }
        if (e->type() == QEvent::DragMove) { d->acceptProposedAction(); return true; }
        dropEvent(d);
        return true;
    }
    return Page::eventFilter(o, e);
}

// ======================================================= editing notes
bool SheetsPage::visualMode() const { return m_visual->isVisible() || (m_editing && m_editView->index() == int(EditMode::Visual)); }

SheetsPage::EditMode SheetsPage::editMode() const { return EditMode(std::clamp(m_editView->index(), 0, 2)); }

void SheetsPage::setVisualMode(bool visual) { setEditMode(visual ? EditMode::Visual : m_textMode); }

void SheetsPage::setEditMode(EditMode mode) {
    if (!m_editing) { m_editView->setIndex(int(EditMode::Text), false); return; }
    if (mode == EditMode::Visual) {
        if (const int errors = Notation::parse(m_editor->toPlainText()).errorCount()) {
            notifyInfo(QStringLiteral("Fix %1 notation error%2 first — the Visual view needs notes it can read")
                           .arg(errors).arg(errors == 1 ? "" : "s"));
            m_editView->setIndex(int(m_textMode), false);
            return;
        }
        m_editView->setIndex(int(mode), false);
        syncDoc();
        m_editor->hide();
        m_clickMenu->hide();
        m_visual->show();
        m_visual->setEditing(true);
        m_visual->refresh();
        return;
    }
    // Text or Interactive text: the same editor and text; only what the notes do differs.
    m_editView->setIndex(int(mode), false);
    m_textMode = mode;
    Paths::settings().setValue("sheets/editMode", int(mode));
    const bool interactive = mode == EditMode::InteractiveText;
    m_editor->setNoteDragging(interactive);
    m_clickMenu->setVisible(interactive);
    m_visual->hide();
    m_editor->show();
    m_editor->viewport()->update();
    m_editor->setFocus();
}

// Interactive text: notes dragged in the text (the one pressed, or the selection's) land
// where they were dropped, as one undoable move that keeps their settings.
bool SheetsPage::dropNotes(int fromTextPos, int toTextPos) {
    if (!m_editing) return false;
    syncDoc();
    const QList<int> notes = notesForAction(fromTextPos);
    if (notes.isEmpty()) return false;
    const Notation::Sheet played = Notation::transpose(Notation::parse(m_editor->toPlainText()), Preferences::instance().pitchShift(),
                                                       nullptr, Preferences::instance().keepInRange());
    // Before the first note that starts at or after the drop (dropped inside a note: past
    // its middle counts as after it).
    int before = int(played.events.size());
    for (int i = 0; i < played.events.size(); ++i) {
        const auto& e = played.events[i];
        if (toTextPos <= e.start || (toTextPos < e.start + e.length && toTextPos - e.start < (e.length + 1) / 2)) { before = i; break; }
    }
    if (before >= notes.first() && before <= notes.last() + 1) return false;   // dropped where they are
    m_visual->selectNotes(QSet<int>(notes.begin(), notes.end()), notes.first());
    return m_visual->moveNotesBefore(before);
}

// The working copy follows what was typed (settings stay keyed as they were, as before).
void SheetsPage::syncDoc() {
    const QString text = m_editor->toPlainText();
    if (m_doc->state().text != text) m_doc->setText(text);
}

// An edit made on the working copy (Visual view, note menu) shows in the text, as one
// step of the text's own undo.
void SheetsPage::syncEditor() {
    if (m_syncingEditor) return;
    const QString text = m_doc->state().text;
    if (text == m_editor->toPlainText()) return;
    m_syncingEditor = true;
    const int pos = m_editor->textCursor().position();
    QTextCursor c(m_editor->document());
    c.select(QTextCursor::Document);
    c.insertText(text);
    c.setPosition(std::min(pos, int(text.size())));
    m_editor->setTextCursor(c);
    m_syncingEditor = false;
}

int SheetsPage::playedIndexAt(int textPos) const {
    const Notation::Sheet played = Notation::transpose(Notation::parse(m_editor->toPlainText()), Preferences::instance().pitchShift(), nullptr, Preferences::instance().keepInRange());
    for (int i = 0; i < played.events.size(); ++i) {
        const auto& e = played.events[i];
        if (textPos >= e.start && textPos < e.start + e.length) return i;
    }
    return -1;
}

QList<int> SheetsPage::notesForAction(int textPos) const {
    QList<int> notes;
    const QTextCursor c = m_editor->textCursor();
    const int clicked = playedIndexAt(textPos);
    if (c.hasSelection() && textPos >= c.selectionStart() && textPos < c.selectionEnd()) {
        // Every note the text selection touches.
        const Notation::Sheet played = Notation::transpose(Notation::parse(m_editor->toPlainText()), Preferences::instance().pitchShift(), nullptr, Preferences::instance().keepInRange());
        for (int i = 0; i < played.events.size(); ++i) {
            const auto& e = played.events[i];
            if (e.start < c.selectionEnd() && e.start + e.length > c.selectionStart()) notes << i;
        }
    }
    if (notes.isEmpty() && clicked >= 0) notes << clicked;
    return notes;
}

QVector<SheetsPage::NoteAction> SheetsPage::buildNoteActions(int textPos) {
    QVector<NoteAction> out;
    if (!m_editing) return out;
    syncDoc();
    const QList<int> notes = notesForAction(textPos);
    if (notes.isEmpty()) return out;
    const int first = notes.first();
    const bool one = notes.size() == 1;
    // Each action selects its notes in the working copy, then does what the Visual view would.
    auto select = [this, notes] {
        syncDoc();
        m_visual->selectNotes(QSet<int>(notes.begin(), notes.end()), notes.first());
    };
    auto add = [&](const QString& name, const QString& icon, const QString& group, std::function<bool()> fn, bool destructive = false) {
        out.push_back({name, icon, group, [select, fn] { select(); return fn(); }, destructive});
    };
    const auto& event = m_doc->sheet().events.value(first);
    const QString notation = m_doc->state().text.mid(event.start, event.length);
    if (one) add("Change note…", "pen", "note", [this, notation] {
        const auto v = askValue("Change note", "Notation, e.g. a  [tu]  {asd}", notation);
        return v && m_visual->replaceNote(*v);
    });
    add("Move up a semitone", "arrow-up", "pitch", [this] { return m_visual->transposeSelection(1); });
    add("Move down a semitone", "arrow-down", "pitch", [this] { return m_visual->transposeSelection(-1); });
    add("Up an octave", "arrow-up", "pitch", [this] { return m_visual->transposeSelection(12); });
    add("Down an octave", "arrow-down", "pitch", [this] { return m_visual->transposeSelection(-12); });
    const bool together = notes.last() - notes.first() + 1 == notes.size();
    if (together) add(one ? QStringLiteral("Duplicate") : QStringLiteral("Duplicate these notes"), "copy", "note",
                      [this] { return m_visual->duplicateSelection(); });
    // Chords and runs, written with [ ] and { } in the text.
    if (!one && together) {
        add("Make a chord  [ ]", "layers", "shape", [this] { return m_visual->combineSelection(false); });
        add("Make a run  { }", "list", "shape", [this] { return m_visual->combineSelection(true); });
    }
    int keys = 0;
    for (const auto& st : event.steps) keys += int(st.keys.size());
    if (one && keys > 1) {
        add(event.run ? QStringLiteral("Split the run into notes") : QStringLiteral("Split the chord into notes"), "x", "shape",
            [this] { return m_visual->splitNote(); });
        add(event.run ? QStringLiteral("Turn into a chord  [ ]") : QStringLiteral("Turn into a run  { }"), event.run ? "layers" : "list", "shape",
            [this, run = event.run] { return m_visual->convertNote(!run); });
    }
    if (together) {
        add("Move earlier", "chevron-left", "note", [this] { return m_visual->shiftSelection(-1); });
        add("Move later", "chevron-right", "note", [this] { return m_visual->shiftSelection(1); });
    }
    add("Insert notes after…", "plus", "note", [this] {
        const auto v = askValue("Insert notes", "Notes, e.g. a  [tu]  {asd}", {});
        return v && !v->trimmed().isEmpty() && m_visual->insertNotes(*v);
    });
    add(one ? QStringLiteral("Delete") : QStringLiteral("Delete %1 notes").arg(notes.size()), "trash", "note",
        [this] { return m_visual->deleteSelection(); }, true);
    const bool automatic = Autoplayer::instance().automatic();
    add(automatic ? QStringLiteral("Delay before…") : QStringLiteral("Delay after the press…"), "clock", "timing", [this, automatic] {
        const auto v = askValue(automatic ? "Delay before the note" : "Delay after the press",
                                automatic ? "Milliseconds before the note plays (Automatic)" : "Milliseconds after your key press (Manual)", "300");
        if (!v) return false;
        bool ok = false;
        const int ms = v->trimmed().toInt(&ok);
        if (!ok || ms < 0 || ms > 60000) { notifyError("Enter a number of milliseconds, e.g. 300"); return false; }
        m_visual->editSelection([ms, automatic](NoteOverride& o) {
            if (automatic) { o.gapMode = NoteOverride::Gap::Fixed; o.gapMs = ms; }
            else o.pressMs = ms;
        }, "delay");
        return true;
    });
    add("Length…", "activity", "timing", [this] {
        const auto v = askValue("Length", "How long the keys stay down, in milliseconds", QString::number(Preferences::instance().holdMs()));
        if (!v) return false;
        bool ok = false;
        const int ms = v->trimmed().toInt(&ok);
        if (!ok || ms < 5 || ms > 5000) { notifyError("Enter a length from 5 to 5000 ms"); return false; }
        m_visual->editSelection([ms](NoteOverride& o) { o.holdMs = ms; }, "length");
        return true;
    });
    add("Speed…", "activity", "timing", [this] {
        const auto v = askValue("Speed", "Speed in % (100 = as the rest; 200 = twice as fast)", "100");
        if (!v) return false;
        bool ok = false;
        const int pct = v->trimmed().remove('%').toInt(&ok);
        if (!ok || pct < 10 || pct > 1000) { notifyError("Enter a speed from 10 to 1000%"); return false; }
        return m_visual->setSelectionSpeed(pct);
    });
    if (!one && together)
        add("Closer together…", "clock", "timing", [this] {
            const auto v = askValue("Closer together", "The gaps between them, in % of now (50 = half)", "50");
            if (!v) return false;
            bool ok = false;
            const int pct = v->trimmed().remove('%').toInt(&ok);
            if (!ok || pct < 5 || pct > 400) { notifyError("Enter a percentage from 5 to 400"); return false; }
            return m_visual->closerTogether(pct);
        });
    for (const QString& kind : NoteLabel::kinds())
        add(QStringLiteral("Section: %1").arg(kind), "tag", "section", [this, kind] { return m_visual->setLabel(kind, kind); });
    add("Label…", "tag", "section", [this] {
        const auto v = askValue("Label", "Label", {});
        return v && m_visual->setLabel(*v);
    });
    add("Remove label", "x", "section", [this] { return m_visual->setLabel({}); });
    add("Edit in the Visual view", "eye", "view", [this, notes] {
        setVisualMode(true);
        if (!visualMode()) return false;
        m_visual->selectNotes(QSet<int>(notes.begin(), notes.end()), notes.first());
        return true;
    });
    return out;
}

QStringList SheetsPage::noteActions(int textPos) {
    QStringList names;
    for (const NoteAction& a : buildNoteActions(textPos)) names << a.name;
    return names;
}

bool SheetsPage::runNoteAction(int textPos, const QString& action) {
    for (const NoteAction& a : buildNoteActions(textPos))
        if (a.name == action) return a.run();
    return false;
}

void SheetsPage::showNoteMenu(int textPos, const QPoint& globalPos) {
    const QVector<NoteAction> actions = buildNoteActions(textPos);
    if (actions.isEmpty()) {
        if (Notation::parse(m_editor->toPlainText()).errorCount()) notifyInfo("Fix the notation errors first — then notes can be changed from here");
        return;
    }
    const QList<int> notes = notesForAction(textPos);
    Menu m(this);
    const auto& plan = m_doc->plan();
    QAction* title = m.add(notes.size() == 1 ? QStringLiteral("Note %1 · %2").arg(notes.first() + 1).arg(plan.notes.value(notes.first()).display)
                                             : QStringLiteral("%1 selected notes").arg(notes.size()), {}, {}, {});
    title->setEnabled(false);
    m.addSeparator();
    Menu* timing = new Menu(&m);
    timing->setTitle("Timing");
    timing->setIcon(Icons::icon("clock", Theme::p().text2));
    Menu* section = new Menu(&m);
    section->setTitle(notes.size() > 1 ? "Section" : "Section or label");
    section->setIcon(Icons::icon("tag", Theme::p().text2));
    Menu* shape = new Menu(&m);
    shape->setTitle("Chords and runs");
    shape->setIcon(Icons::icon("layers", Theme::p().text2));
    Menu* pitch = new Menu(&m);
    pitch->setTitle("Pitch");
    pitch->setIcon(Icons::icon("sound", Theme::p().text2));
    QString lastGroup;
    for (const NoteAction& a : actions) {
        auto run = a.run;
        if (a.group == "timing") { timing->add(a.name, a.icon, {}, [run] { run(); }); continue; }
        if (a.group == "section") { section->add(a.name.startsWith("Section: ") ? a.name.mid(9) : a.name, a.icon, {}, [run] { run(); }); continue; }
        if (a.group == "shape") { shape->add(a.name, a.icon, {}, [run] { run(); }); continue; }
        if (a.group == "pitch") { pitch->add(a.name.startsWith("Move ") ? a.name.mid(5, 1).toUpper() + a.name.mid(6) : a.name, a.icon, {}, [run] { run(); }); continue; }
        if (a.group == "view" && lastGroup != "view") {
            m.addSeparator();
            m.addMenu(pitch);
            if (!shape->isEmpty()) m.addMenu(shape);
            m.addMenu(timing);
            m.addMenu(section);
            m.addSeparator();
        }
        lastGroup = a.group;
        m.add(a.name, a.icon, {}, [run] { run(); }, a.destructive);
    }
    m.exec(globalPos);
}

void SheetsPage::finishEditing() {
    m_autoSave.stop();
    if (!m_id.isEmpty()) SheetStore::instance().releaseEdit(m_id, this);
    Recovery::instance().drop(QStringLiteral("sheets"));
    m_editing = false;
    m_dirty = false;
}

QString SheetsPage::saveAsNew(const SheetMeta& meta) {
    if (!m_editing) return {};
    if (Notation::parse(m_editor->toPlainText()).events.isEmpty()) { notifyInfo("Add some notes first"); return {}; }
    syncDoc();
    QString err;
    const QString id = m_doc->saveAs(meta, &err);
    if (id.isEmpty()) { notifyError(err); return {}; }
    // The sheet that was opened keeps what it had (auto-saved edits, if Auto-save is on); editing it ends here.
    finishEditing();
    const SheetEntry* e = SheetStore::instance().find(id);
    loadDraft(id, e ? e->name : meta.name, e ? e->text : m_doc->state().text, false, false);
    m_saveState->setState(SaveIndicator::Saved);
    toast(QStringLiteral("Saved as “%1”").arg(e ? e->name : meta.name), "copy");
    return id;
}

void SheetsPage::editNote(const QString& sheetId, int index) {
    if (!SheetStore::instance().find(sheetId)) { notifyInfo("Save the sheet to your library to edit its notes"); return; }
    if (m_id != sheetId) {
        openSheet(sheetId);
        if (m_id != sheetId) return;   // the user kept editing another sheet
    }
    if (!beginEdit()) return;
    setVisualMode(true);
    if (!visualMode()) return;
    if (index >= 0 && index < int(m_doc->plan().notes.size())) m_visual->selectNotes({index}, index);
}

// ======================================================= the Notation guide
NotationGuideDialog::NotationGuideDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Notation guide");
    setModal(true);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget;
    auto* v = new QVBoxLayout(content);
    v->setContentsMargins(24, 22, 24, 22);
    v->setSpacing(14);
    v->addWidget(makeLabel("Notation guide", 20, QFont::DemiBold, "1", false, true));
    v->addWidget(makeLabel("How a sheet is written: every character is a piano key, brackets group keys, and dashes and bar lines "
                           "shape the timing. The same notation works everywhere in shhh.", 13, QFont::Normal, "2", true));
    v->addWidget(new Reference);
    // A short worked example, colored like every editor.
    auto* example = new Card(QMargins(22, 18, 22, 18), false, 8);
    example->body()->addWidget(new SectionLabel("Example"));
    auto* sample = new SheetEditor;
    sample->setObjectName("guideExample");
    sample->setViewer(true);
    sample->setPlainText("[tu] o p | o - u | {yui} o - |\n[8u] u u y t | [5y] - - -");
    sample->setFixedHeight(76);
    example->body()->addWidget(sample);
    example->body()->addWidget(makeLabel("Line 1: a chord (t and u together), single notes, a pause (–), a bar line, and a run "
                                         "(y u i played one after another by one press). Line 2: chords with a low bass note "
                                         "(8 is C3, 5 is G2).", 12, QFont::Normal, "3", true));
    v->addWidget(example);
    v->addStretch(1);   // spare height goes here, not into the cards
    auto* foot = new QHBoxLayout;
    foot->addStretch();
    auto* close = new Button("Close", {}, Button::Primary);
    connect(close, &QAbstractButton::clicked, this, &QDialog::accept);
    foot->addWidget(close);
    v->addLayout(foot);
    scroll->setWidget(content);
    outer->addWidget(scroll);
    const QRect avail = (parent ? parent->screen() : screen())->availableGeometry();
    resize(std::min(720, int(avail.width() * 0.95)), std::min(content->sizeHint().height() + 4, int(avail.height() * 0.88)));
}

void NotationGuideDialog::showFor(QWidget* parent) {
    NotationGuideDialog dlg(parent ? parent->window() : nullptr);
    applyNativeTitleBar(&dlg);
    dlg.exec();
}
