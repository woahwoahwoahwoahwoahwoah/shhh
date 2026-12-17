#include "Pages.h"
#include "GlassSection.h"
#include "ui/Glass.h"

#include <QScrollArea>
#include "core/Bus.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/Theme.h"
#include "ui/components/ColorPicker.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QContextMenuEvent>
#include <QLineEdit>
#include <QPainter>
#include <QTimer>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include "ThemeEditor.h"

namespace {
class ThemeCard : public Interactive {
public:
    explicit ThemeCard(const Palette& pal) : m_pal(pal) {
        setMinimumHeight(196);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(pal.name + " theme");
        connect(this, &QAbstractButton::clicked, this, [id = pal.id] { Theme::instance().setTheme(id); });
    }
    QSize sizeHint() const override { return {220, 196}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const Palette& m = m_pal;
        const bool selected = t.id == m.id;
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        Glass::instance().paint(p, this, r, 12, mix(t.panel, mix(t.panel, t.hover, 0.4), m_hover),
                                selected ? t.accent : mix(t.border, t.borderStrong, m_hover), Glass::Layer::Card);
        if (selected) roundRect(p, r.adjusted(1, 1, -1, -1), 11, QColor(), withAlpha(t.accent, 0.35));
        drawFocus(p, r, 12);

        const QRectF prev = r.adjusted(14, 14, -14, -62);
        roundRect(p, prev, 8, m.bg, m.borderStrong);
        const QRectF side(prev.left() + 8, prev.top() + 22, prev.width() * 0.22, prev.height() - 30);
        for (int i = 0; i < 4; ++i) {
            const QRectF item(side.left(), side.top() + i * 14, side.width() - 4, 9);
            roundRect(p, item, 3, i == 0 ? m.raised : QColor());
            p.fillRect(QRectF(item.left() + 4, item.center().y() - 1.5, 4, 3), i == 0 ? m.accent : m.text3);
            p.fillRect(QRectF(item.left() + 11, item.center().y() - 1, item.width() * 0.5, 2), i == 0 ? m.text : m.text3);
        }
        const QRectF sheet(side.right() + 6, prev.top() + 22, prev.right() - side.right() - 14, prev.height() - 30);
        roundRect(p, sheet, 5, m.sheet, m.border);
        p.fillRect(QRectF(sheet.left() + 8, sheet.top() + 8, sheet.width() * 0.35, 4), m.text);
        p.fillRect(QRectF(sheet.left() + 8, sheet.top() + 16, sheet.width() * 0.5, 2), m.text3);
        const double cw = (sheet.width() - 24) / 2;
        for (int i = 0; i < 2; ++i)
            roundRect(p, QRectF(sheet.left() + 8 + i * (cw + 8), sheet.top() + 26, cw, sheet.height() - 34), 4, m.panel, m.border);
        roundRect(p, QRectF(sheet.right() - 30, sheet.top() + 6, 22, 9), 3, m.accent);
        Logo::draw(p, QRectF(prev.left() + 8, prev.top() + 5, 12, 12), m.accent);
        roundRect(p, QRectF(prev.center().x() - 30, prev.top() + 6, 60, 10), 3, m.panel, m.border);
        // Where it comes from: shhh's own (protected), yours, or an extension's.
        {
            const QString badge = m.builtin() ? QStringLiteral("BUILT-IN") : m.custom() ? QStringLiteral("YOURS") : QStringLiteral("EXTENSION");
            const QFont f = uiFont(9, QFont::DemiBold);
            const double w = QFontMetricsF(f).horizontalAdvance(badge) + 12;
            const QRectF chip(r.left() + 20, prev.bottom() - 24, w, 17);
            roundRect(p, chip, 5, withAlpha(t.menu, 0.94), m.custom() ? withAlpha(t.accent, 0.5) : t.borderStrong);
            p.setFont(f);
            p.setPen(m.custom() ? t.accent : t.text2);
            p.drawText(chip, Qt::AlignCenter, badge);
            if (m.builtin()) Icons::draw(p, "shield", t.text3, chip.right() + 5, chip.top() + 2, 13);
        }

        p.setFont(uiFont(14, QFont::DemiBold));
        p.setPen(t.text);
        p.drawText(QRectF(r.left() + 16, r.bottom() - 50, r.width() - 60, 20), Qt::AlignVCenter, m.name.toUpper());
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(r.left() + 16, r.bottom() - 30, r.width() - 60, 18), Qt::AlignVCenter,
                   m.blurb + (m.id == "midnight" ? "  ·  Default" : ""));
        const QRectF mark(r.right() - 38, r.bottom() - 44, 22, 22);
        if (selected) {
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawEllipse(mark);
            Icons::draw(p, "check", t.onAccent, mark.left() + 4, mark.top() + 4, 14, 2.2);
        } else {
            p.setPen(QPen(mix(t.borderStrong, t.borderHover, m_hover), 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(mark.adjusted(1, 1, -1, -1));
        }
    }
private:
    Palette m_pal;
};

class SyntaxColorsSection : public QWidget {
public:
    SyntaxColorsSection() {
        auto* sv = new QVBoxLayout(this);
        sv->setContentsMargins(0, 0, 0, 0);
        sv->setSpacing(12);
        sv->addWidget(new SectionLabel("Syntax colors"));
        auto* card = new Card(QMargins(20, 18, 20, 18), false, 0);
        auto* head = new QHBoxLayout;
        head->setSpacing(12);
        auto* intro = makeLabel("", 12, QFont::Normal, "3", true);
        head->addWidget(intro, 1);
        auto* resetAll = new Button("Reset all", "undo", Button::Ghost, true);
        resetAll->setToolTip("Back to shhh's built-in colors for this theme");
        connect(resetAll, &QAbstractButton::clicked, this, [] {
            SyntaxColors::instance().resetAll();
            toast("Syntax colors reset", "undo");
        });
        head->addWidget(resetAll, 0, Qt::AlignTop);
        card->body()->addLayout(head);
        card->body()->addSpacing(14);

        // Live preview using the real highlighter, so it shows exactly what the editors will.
        auto* preview = new SheetEditor;
        preview->setViewer(true);
        preview->setPlainText(QStringLiteral("t y u [tu] {i[op]a} | o p || a s ||||| d\n"
                                             "- f -- g --- h ----- j   &=#   ] k"));
        preview->setFixedHeight(64);
        preview->setLineWrapMode(QPlainTextEdit::NoWrap);
        preview->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        preview->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        preview->setToolTip("Preview");
        card->body()->addWidget(preview);
        card->body()->addSpacing(14);

        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(28);
        grid->setVerticalSpacing(6);
        for (int i = 0; i < int(SyntaxRole::Count); ++i) {
            const auto role = SyntaxRole(i);
            auto* cell = new QWidget;
            auto* h = new QHBoxLayout(cell);
            h->setContentsMargins(0, 2, 0, 2);
            h->setSpacing(10);
            auto* swatch = new ColorSwatch;
            swatch->setObjectName("swatch-" + SyntaxColors::key(role));
            swatch->setToolTip(QStringLiteral("Change the color of %1").arg(SyntaxColors::name(role).toLower()));
            connect(swatch, &ColorSwatch::picked, this, [role](const QColor& c) { SyntaxColors::instance().setColor(role, c); });
            connect(swatch, &ColorSwatch::resetRequested, this, [role] { SyntaxColors::instance().reset(role); });
            h->addWidget(swatch);
            h->addWidget(makeLabel(SyntaxColors::name(role), 13, QFont::Normal, "1"), 1);
            auto* undo = new IconButton("undo", "Use the default color", 26, 14);
            connect(undo, &QAbstractButton::clicked, this, [role] { SyntaxColors::instance().reset(role); });
            h->addWidget(undo);
            grid->addWidget(cell, i / 2, i % 2);
            m_rows << Row{role, swatch, undo};
        }
        grid->setColumnStretch(0, 1);
        grid->setColumnStretch(1, 1);
        card->body()->addLayout(grid);
        sv->addWidget(card);

        auto syncColors = [this, intro, resetAll] {
            auto& sc = SyntaxColors::instance();
            intro->setText(QStringLiteral("Colors used for sheet notation in the %1 theme, in every editor and both "
                                          "Autoplayer views. Click a swatch to change it.").arg(Theme::p().name));
            resetAll->setEnabled(sc.anyCustom());
            for (const auto& row : m_rows) {
                row.swatch->setColor(sc.color(row.role));
                row.swatch->setDefaultColor(sc.defaultColor(row.role));
                row.undo->setVisible(sc.isCustom(row.role));
            }
        };
        connect(&SyntaxColors::instance(), &SyntaxColors::changed, this, syncColors);
        syncColors();
    }
private:
    struct Row { SyntaxRole role; ColorSwatch* swatch; IconButton* undo; };
    QList<Row> m_rows;
};


// A theme card with a "more" button for its actions (edit, duplicate, delete).
class ThemeTile : public QWidget {
public:
    ThemeTile(const Palette& pal, ThemesPage* page) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        auto* card = new ThemeCard(pal);
        card->setObjectName("theme-" + pal.id);
        v->addWidget(card);
        m_more = new IconButton("more", QStringLiteral("%1 theme actions").arg(pal.name), 28, 16, this);
        const QString id = pal.id, name = pal.name;
        const bool custom = pal.custom();
        m_page = page;
        m_id = id;
        m_custom = custom;
        if (custom) setToolTip("Right-click to edit or delete");
        QObject::connect(m_more, &QAbstractButton::clicked, page, [this, page, id, name, custom] {
            Menu m(page);
            m.add("Use this theme", "check", {}, [id] { Theme::instance().setTheme(id); });
            if (custom) m.add("Edit…", "pen", {}, [page, id] { page->editTheme(id); });
            else m.add("Customize…", "pen", {}, [page, id] { page->editTheme(id); })
                     ->setToolTip("Built-in themes stay as they are: this starts a theme of your own from it");
            m.add("Duplicate", "copy", {}, [page, id] { page->duplicateTheme(id); });
            if (custom) m.add("Rename…", "pen", {}, [page, id] { page->renameTheme(id); });
            m.add("Export…", "download", {}, [page, id] { page->exportTheme(id); });
            if (custom) {
                m.addSeparator();
                m.add("Delete…", "trash", {}, [page, id] { page->deleteTheme(id); }, true);
            }
            Q_UNUSED(name);
            m.popupBelow(m_more, true);
        });
    }
protected:
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        m_more->move(width() - m_more->width() - 22, 22);
        m_more->raise();
    }
    // Right-click: Edit and Delete for themes you made. Built-in themes can't be changed, so they have no menu.
    void contextMenuEvent(QContextMenuEvent* e) override {
        if (!m_custom) { e->ignore(); return; }
        Menu m(m_page);
        m.add("Edit Theme", "pen", {}, [page = m_page, id = m_id] { page->editTheme(id); });
        m.add("Rename…", "pen", {}, [page = m_page, id = m_id] { page->renameTheme(id); });
        m.add("Export…", "download", {}, [page = m_page, id = m_id] { page->exportTheme(id); });
        m.addSeparator();
        m.add("Delete Theme", "trash", {}, [page = m_page, id = m_id] { page->deleteTheme(id); }, true);
        m.exec(e->globalPos());
    }
private:
    IconButton* m_more;
    ThemesPage* m_page = nullptr;
    QString m_id;
    bool m_custom = false;
};

// "Create theme" tile.
class NewThemeTile : public Interactive {
public:
    NewThemeTile() {
        setMinimumHeight(196);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName("Create theme");
        setCursor(Qt::PointingHandCursor);
    }
    QSize sizeHint() const override { return {220, 196}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPen pen(mix(t.borderStrong, t.borderHover, m_hover), 1.2, Qt::DashLine);
        p.setPen(pen);
        p.setBrush(withAlpha(t.hover, 0.5 * m_hover));
        p.drawRoundedRect(r, 12, 12);
        drawFocus(p, r, 12);
        const QPointF c = r.center() - QPointF(0, 12);
        roundRect(p, QRectF(c.x() - 18, c.y() - 18, 36, 36), 10, t.raised, t.borderStrong);
        Icons::draw(p, "plus", mix(t.text2, t.accent, m_hover), c.x() - 9, c.y() - 9, 18, 1.8);
        p.setFont(uiFont(13, QFont::Medium));
        p.setPen(t.text);
        p.drawText(QRectF(r.left(), c.y() + 26, r.width(), 20), Qt::AlignCenter, "Create theme");
        p.setFont(uiFont(12));
        p.setPen(t.text3);
        p.drawText(QRectF(r.left(), c.y() + 46, r.width(), 18), Qt::AlignCenter, "Start from the current one");
    }
};

} // namespace

// ================================================================= ThemesPage
ThemesPage::ThemesPage(QWidget* parent) : QWidget(parent) {
    setObjectName("themesSettings");
    setAcceptDrops(true);
    m_body = new QVBoxLayout(this);
    m_body->setContentsMargins(0, 0, 0, 0);
    m_body->setSpacing(24);

    // ------------------------------------------------------------- gallery
    auto* themes = new QWidget;
    themes->setObjectName("themeGallery");
    m_gallery = themes;
    auto* tv = new QVBoxLayout(themes);
    tv->setContentsMargins(0, 0, 0, 0);
    tv->setSpacing(12);
    auto* themesHead = new QHBoxLayout;
    themesHead->setSpacing(8);
    themesHead->addWidget(new SectionLabel("Themes"));
    m_count = makeLabel("", 12, QFont::Medium, "3");
    themesHead->addWidget(m_count);
    themesHead->addStretch();
    auto* import = new Button("Import…", "upload", Button::Ghost, true);
    import->setObjectName("importTheme");
    import->setToolTip("Add themes from .shhhtheme files — you can also drop them here");
    connect(import, &QAbstractButton::clicked, this, [this] { importThemeFiles(); });
    themesHead->addWidget(import);
    auto* create = new Button("Create theme", "plus", Button::Secondary, true);
    create->setObjectName("createTheme");
    create->setToolTip("A new theme of your own, starting from the one in use");
    connect(create, &QAbstractButton::clicked, this, [this] { editTheme({}); });
    themesHead->addWidget(create);
    tv->addLayout(themesHead);
    // Shown while theme files are dragged over the page.
    auto* drop = new Card(QMargins(18, 14, 18, 14), false, 0);
    drop->setObjectName("themeDropHint");
    {
        auto* h = new QHBoxLayout;
        h->addWidget(new IconView("upload", 18, "1"));
        h->addSpacing(8);
        h->addWidget(makeLabel("Drop .shhhtheme files to import them. Each is checked first; nothing is replaced without asking.",
                               13, QFont::Medium, "1", true), 1);
        drop->body()->addLayout(h);
    }
    drop->hide();
    m_dropHint = drop;
    tv->addWidget(drop);
    m_grid = new ResponsiveGrid(170, 4, 14);
    tv->addWidget(m_grid);
    m_body->addWidget(themes);

    // -------------------------------------------------------------- editor
    m_editor = new ThemeEditor;
    m_editor->hide();
    m_body->addWidget(m_editor);
    connect(m_editor, &ThemeEditor::closeRequested, this, [this] { if (canCloseEditor()) closeCreator(); });
    connect(m_editor, &ThemeEditor::duplicateRequested, this, [this](const QString& id) {
        if (!canCloseEditor()) return;
        duplicateTheme(id);
    });
    connect(m_editor, &ThemeEditor::renameRequested, this, [this](const QString& id) { renameTheme(id); });
    connect(m_editor, &ThemeEditor::exportRequested, this, [this](const QString& id) {
        if (m_editor->dirty())
            notifyInfo("Exporting the saved theme — save first to include your latest changes", "download");
        exportTheme(id);
    });
    connect(m_editor, &ThemeEditor::deleteRequested, this, [this](const QString& id) { deleteTheme(id); });
    askUnsaved = [this](const QString& name) {
        QMessageBox box(QMessageBox::Question, "Unsaved changes", QStringLiteral("Save your changes to “%1”?").arg(name),
                        QMessageBox::NoButton, window());
        box.setInformativeText("If you don't, the changes are lost.");
        QPushButton* save = box.addButton("Save", QMessageBox::AcceptRole);
        QPushButton* discard = box.addButton("Discard", QMessageBox::DestructiveRole);
        box.addButton("Cancel", QMessageBox::RejectRole);
        box.setDefaultButton(save);
        applyNativeTitleBar(&box);
        box.exec();
        return box.clickedButton() == save ? 0 : box.clickedButton() == discard ? 1 : 2;
    };
    askImportConflict = [this](const QString& name) {
        QMessageBox box(QMessageBox::Question, "Import theme", QStringLiteral("You already have a theme called “%1”.").arg(name),
                        QMessageBox::NoButton, window());
        box.setInformativeText("Replace it with the imported one, or keep both (the imported one gets a new name)?");
        QPushButton* keep = box.addButton("Keep both", QMessageBox::AcceptRole);
        QPushButton* replace = box.addButton("Replace", QMessageBox::DestructiveRole);
        box.addButton("Skip", QMessageBox::RejectRole);
        box.setDefaultButton(keep);
        applyNativeTitleBar(&box);
        box.exec();
        return box.clickedButton() == replace ? 0 : box.clickedButton() == keep ? 1 : 2;
    };

    // ---------------------------------------------------- motion and layout
    auto* ui = new SettingsGroup("Motion and layout");
    m_motion = ui;
    auto* motion = new Toggle(!Theme::motion());
    motion->setObjectName("reduceMotion");
    connect(motion, &QAbstractButton::toggled, this, [](bool reduce) {
        Theme::instance().setMotion(!reduce);
        emit Bus::instance().motionChanged(!reduce);
        toast(reduce ? "Reduced motion on" : "Animations on", "sparkle");
    });
    connect(&Bus::instance(), &Bus::motionChanged, motion, [motion](bool on) { motion->setCheckedSilently(!on); });
    ui->add(new SettingRow("Reduce motion", "Turn off transitions and hover animations.", motion));
    auto* collapse = new Toggle(false);
    connect(collapse, &QAbstractButton::toggled, this, [](bool c) { emit Bus::instance().requestSidebarCollapsed(c); });
    connect(&Bus::instance(), &Bus::sidebarCollapsed, collapse, [collapse](bool c) { collapse->setCheckedSilently(c); });
    ui->add(new SettingRow("Compact sidebar", "Show navigation as icons only.  Ctrl+B", collapse));
    m_body->addWidget(ui);

    // ------------------------------------------------- glass and background
    m_glass = new GlassSection;
    m_body->addWidget(m_glass);

    // -------------------------------------------------------- syntax colors
    auto* syntax = new SyntaxColorsSection;
    syntax->setObjectName("syntaxColors");
    m_syntax = syntax;
    m_body->addWidget(syntax);

    connect(&Theme::instance(), &Theme::changed, this, [this] { if (!Theme::instance().previewing()) rebuildCards(); });
    connect(&Bus::instance(), &Bus::editTheme, this, &ThemesPage::editTheme);
    rebuildCards();
}

void ThemesPage::rebuildCards() {
    m_grid->clear();
    int mine = 0;
    for (const Palette& pal : Theme::instance().themes()) {
        m_grid->add(new ThemeTile(pal, this));
        mine += pal.custom() ? 1 : 0;
    }
    m_count->setText(QStringLiteral("%1 themes · %2 of your own").arg(Theme::instance().themes().size()).arg(mine));
    auto* add = new NewThemeTile;
    connect(add, &QAbstractButton::clicked, this, [this] { editTheme({}); });
    m_grid->add(add);
}

bool ThemesPage::creatorOpen() const { return !m_editor->isHidden(); }
bool ThemesPage::editorDirty() const { return creatorOpen() && m_editor->dirty(); }

void ThemesPage::reveal(QWidget* w) {
    for (QWidget* p = parentWidget(); p; p = p->parentWidget())
        if (auto* area = qobject_cast<QScrollArea*>(p)) { area->ensureWidgetVisible(w, 0, 40); return; }
}

// The editor takes the place of the gallery and the other appearance settings while it's open.
void ThemesPage::showEditor(bool on) {
    m_editor->setVisible(on);
    m_gallery->setVisible(!on);
    m_motion->setVisible(!on);
    m_syntax->setVisible(!on);
}

void ThemesPage::editTheme(const QString& id) {
    if (creatorOpen() && !canCloseEditor()) return;   // the theme open now has unsaved changes and the user kept them
    m_editor->open(id);
    showEditor(true);
    QTimer::singleShot(Theme::ms(260) + 20, this, [this] { reveal(m_editor); });
    if (auto* name = m_editor->findChild<QLineEdit*>("themeName")) name->setFocus();
}

bool ThemesPage::canCloseEditor() {
    if (!creatorOpen() || !m_editor->dirty()) return true;
    const int answer = askUnsaved ? askUnsaved(m_editor->draft().name.simplified().isEmpty() ? QStringLiteral("this theme") : m_editor->draft().name) : 1;
    if (answer == 2) return false;
    if (answer == 0) {
        QString err;
        if (!m_editor->save(false, &err)) { if (!err.isEmpty()) notifyError(err); return false; }
    }
    return true;
}

void ThemesPage::closeCreator() {
    if (QApplication::focusWidget() && m_editor->isAncestorOf(QApplication::focusWidget())) setFocus(Qt::OtherFocusReason);
    m_editor->stopLivePreview();
    m_editor->setLivePreview(false);
    showEditor(false);
}

void ThemesPage::setDraftName(const QString& name) { m_editor->setName(name); }
void ThemesPage::setDraftColor(const QString& token, const QColor& c) { m_editor->setColor(token, c); }
void ThemesPage::setDraftNoteColor(int role, const QColor& c) { m_editor->setNoteColor(role, c); }

bool ThemesPage::saveCreator(bool use) {
    QString err;
    if (!m_editor->save(use, &err)) { if (!err.isEmpty()) notifyError(err); return false; }
    closeCreator();
    return true;
}

bool ThemesPage::deleteTheme(const QString& id, bool ask) {
    const Palette* p = Theme::instance().find(id);
    if (!p || !p->custom()) return false;   // built-in themes are never deleted
    const QString name = p->name;
    if (ask && !Library::confirm(this, "Delete theme", QStringLiteral("Delete the theme “%1”?").arg(name),
                                 QStringLiteral("This can't be undone — export it first to keep a copy.%1")
                                     .arg(Theme::instance().currentId() == id ? QStringLiteral(" It's the theme in use: shhh switches to Midnight.") : QString()),
                                 "Delete"))
        return false;
    if (creatorOpen() && m_editor->editingId() == id) closeCreator();
    if (!Theme::instance().removeCustom(id)) return false;
    SyntaxColors::instance().setOverridesFor(id, {});   // its note colors go with it
    toast(QStringLiteral("Theme “%1” deleted").arg(name), "trash");
    return true;
}

bool ThemesPage::renameTheme(const QString& id, const QString& name) {
    const Palette* p = Theme::instance().find(id);
    if (!p || !p->custom()) return false;   // built-ins keep their names
    QString next = name;
    if (next.isEmpty()) {
        const auto asked = Library::askText(this, "Rename theme", "Name", p->name, "Rename");
        if (!asked || asked->isEmpty() || *asked == p->name) return false;
        next = *asked;
    }
    QString err;
    if (!Theme::instance().rename(id, next, &err)) { notifyError(err); return false; }
    // The editor shows the new name, keeping whatever else is unsaved.
    if (creatorOpen() && m_editor->editingId() == id) {
        const bool wasDirty = m_editor->dirty();
        const Palette keep = m_editor->draft();
        const QHash<int, QColor> notes = m_editor->draftNotes();
        m_editor->open(id);
        if (wasDirty) {
            for (const ThemeToken& t : Theme::tokens()) m_editor->setColor(QLatin1String(t.key), keep.*(t.member));
            m_editor->setDark(keep.dark);
            m_editor->setRadius(keep.radius);
            m_editor->setEdgeLight(keep.edgeLight);
            for (int r = 0; r < int(SyntaxRole::Count); ++r) m_editor->setNoteColor(r, notes.value(r));
        }
    }
    toast(QStringLiteral("Renamed to “%1”").arg(Theme::instance().find(id)->name), "pen");
    return true;
}

QString ThemesPage::duplicateTheme(const QString& id) {
    const QString copy = Theme::instance().duplicate(id);
    if (copy.isEmpty()) { notifyError("Couldn't duplicate the theme"); return {}; }
    SyntaxColors::instance().setOverridesFor(copy, SyntaxColors::instance().overridesFor(id));   // note colors come along
    toast(QStringLiteral("“%1” created — a copy you can change").arg(Theme::instance().find(copy)->name), "copy");
    if (creatorOpen()) closeCreator();
    editTheme(copy);
    return copy;
}

bool ThemesPage::exportTheme(const QString& id, const QString& chosen) {
    const Palette* p = Theme::instance().find(id);
    if (!p) return false;
    QString path = chosen;
    if (path.isEmpty()) {
        path = QFileDialog::getSaveFileName(window(), "Export theme",
                                            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/" + p->name + ".shhhtheme",
                                            "shhh themes (*.shhhtheme)");
        if (path.isEmpty()) return false;
    }
    if (!path.endsWith(".shhhtheme", Qt::CaseInsensitive) && !path.endsWith(".json", Qt::CaseInsensitive)) path += ".shhhtheme";
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(Theme::toFile(*p, SyntaxColors::instance().overridesFor(id))) < 0 || !f.commit()) {
        notifyError(QStringLiteral("Couldn't write %1").arg(QFileInfo(path).fileName()));
        return false;
    }
    toast(QStringLiteral("“%1” exported to %2").arg(p->name, QFileInfo(path).fileName()), "download");
    return true;
}

QStringList ThemesPage::importThemeFiles(const QStringList& chosen) {
    QStringList paths = chosen;
    if (paths.isEmpty())
        paths = QFileDialog::getOpenFileNames(window(), "Import themes", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                                              "shhh themes (*.shhhtheme *.json)");
    QStringList imported;
    for (const QString& path : paths) {
        const QString file = QFileInfo(path).fileName();
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) { notifyError(QStringLiteral("%1: couldn't be opened").arg(file)); continue; }
        QString why;
        const auto theme = Theme::fromFile(f.read(2 << 20), &why);
        if (!theme) { notifyError(QStringLiteral("%1 wasn't imported: %2").arg(file, why)); continue; }
        Palette p = theme->palette;
        // A name already taken: your own theme can be replaced (asked first); a built-in or an
        // extension's never is — the imported one gets a name of its own.
        const Palette* same = nullptr;
        for (const Palette& t : Theme::instance().themes()) if (t.name.compare(p.name, Qt::CaseInsensitive) == 0) same = &t;
        if (same && same->custom()) {
            const int answer = askImportConflict ? askImportConflict(same->name) : 1;
            if (answer == 2) continue;
            if (answer == 0) {
                if (creatorOpen() && m_editor->editingId() == same->id) {
                    if (!canCloseEditor()) continue;
                    closeCreator();
                }
                p.id = same->id;
                p.name = same->name;
            } else p.name = Theme::instance().uniqueName(p.name);
        } else if (same) p.name = Theme::instance().uniqueName(p.name + QStringLiteral(" (imported)"));
        QString err;
        const QString id = Theme::instance().saveCustom(p, &err);
        if (id.isEmpty()) { notifyError(QStringLiteral("%1 wasn't imported: %2").arg(file, err)); continue; }
        SyntaxColors::instance().setOverridesFor(id, theme->noteColors);
        imported << id;
    }
    if (imported.size() == 1) toast(QStringLiteral("Imported “%1” — pick it below to use it").arg(Theme::instance().find(imported.first())->name), "upload");
    else if (imported.size() > 1) toast(QStringLiteral("Imported %1 themes").arg(imported.size()), "upload");
    return imported;
}

void ThemesPage::dragEnterEvent(QDragEnterEvent* e) {
    bool any = false;
    for (const QUrl& u : e->mimeData()->urls())
        any |= u.isLocalFile() && (u.toLocalFile().endsWith(".shhhtheme", Qt::CaseInsensitive) || u.toLocalFile().endsWith(".json", Qt::CaseInsensitive));
    if (!any || creatorOpen()) { e->ignore(); return; }
    e->acceptProposedAction();
    m_dropHint->show();
}

void ThemesPage::dragLeaveEvent(QDragLeaveEvent* e) {
    m_dropHint->hide();
    QWidget::dragLeaveEvent(e);
}

void ThemesPage::dropEvent(QDropEvent* e) {
    m_dropHint->hide();
    QStringList paths;
    for (const QUrl& u : e->mimeData()->urls()) if (u.isLocalFile()) paths << u.toLocalFile();
    if (paths.isEmpty()) return;
    e->acceptProposedAction();
    QTimer::singleShot(0, this, [this, paths] { importThemeFiles(paths); });   // after the drop: importing may ask
}

// Leaving Settings with unsaved theme changes keeps them in the editor; say so once.
void ThemesPage::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    if (editorDirty() && window() && window()->isVisible())
        notifyInfo(QStringLiteral("“%1” has unsaved changes — they stay in the theme editor (Settings › Themes & Appearance)")
                       .arg(m_editor->draft().name), "appearance");
}
