#include "ThemeEditor.h"
#include "GlassSection.h"
#include "core/Bus.h"
#include "ui/Glass.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/SyntaxColors.h"
#include "ui/components/ColorPicker.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace ThemeEditorParts {

// One color of the theme: swatch (presets, hex, any color), its name and what it colors, the
// exact hex value to type, and a revert. A changed color is marked by a dot and the revert;
// it flashes briefly when it changes, so the edit is seen even when it came from elsewhere.
class ColorRow : public QWidget {
public:
    std::function<void(const QColor&)> picked;
    std::function<void()> reverted;
    ColorRow(const QString& key, const QString& label, const QString& description) {
        setObjectName("colorRow-" + key);
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(12, 7, 8, 7);
        h->setSpacing(12);
        m_swatch = new ColorSwatch;
        m_swatch->setObjectName("token-" + key);
        m_swatch->setToolTip(QStringLiteral("Choose: %1").arg(label));
        QObject::connect(m_swatch, &ColorSwatch::picked, this, [this](const QColor& c) { if (picked) picked(c); });
        QObject::connect(m_swatch, &ColorSwatch::resetRequested, this, [this] { if (reverted) reverted(); });
        h->addWidget(m_swatch, 0, Qt::AlignVCenter);
        auto* texts = new QVBoxLayout;
        texts->setSpacing(1);
        m_label = makeLabel(label, 13, QFont::Medium, "1");
        texts->addWidget(m_label);
        if (!description.isEmpty()) texts->addWidget(makeLabel(description, 11, QFont::Normal, "3", true));
        h->addLayout(texts, 1);
        m_hex = new QLineEdit;
        m_hex->setObjectName("hex-" + key);
        m_hex->setFixedWidth(94);
        m_hex->setFont(sheetFont(12));
        m_hex->setAlignment(Qt::AlignCenter);
        m_hex->setValidator(new QRegularExpressionValidator(QRegularExpression("#?[0-9A-Fa-f]{0,6}"), m_hex));
        m_hex->setToolTip("The exact color as #RRGGBB — type it and press Enter");
        QObject::connect(m_hex, &QLineEdit::editingFinished, this, [this] {
            QString t = m_hex->text().trimmed();
            if (!t.startsWith('#')) t.prepend('#');
            if (t.size() == 4) t = QStringLiteral("#%1%1%2%2%3%3").arg(t[1]).arg(t[2]).arg(t[3]);   // #abc → #aabbcc
            const QColor c = QColor::fromString(t);
            if (t.size() != 7 || !c.isValid()) {   // not a color: back to the one in use
                m_hex->setProperty("invalid", true);
                m_hex->style()->unpolish(m_hex);
                m_hex->style()->polish(m_hex);
                m_hex->setText(m_color.name().toUpper());
                // Red for a moment: the entry wasn't a color, and the color in use is back.
                QTimer::singleShot(1200, m_hex, [hex = m_hex] {
                    hex->setProperty("invalid", false);
                    hex->style()->unpolish(hex);
                    hex->style()->polish(hex);
                });
                return;
            }
            m_hex->setProperty("invalid", false);
            m_hex->style()->unpolish(m_hex);
            m_hex->style()->polish(m_hex);
            if (c.rgb() != m_color.rgb() && picked) picked(c);
        });
        h->addWidget(m_hex, 0, Qt::AlignVCenter);
        m_revert = new IconButton("undo", "Back to the saved color", 28, 14);
        m_revert->setObjectName("revert-" + key);
        QObject::connect(m_revert, &QAbstractButton::clicked, this, [this] { if (reverted) reverted(); });
        h->addWidget(m_revert, 0, Qt::AlignVCenter);
        m_flash = new Tween(this, [this](double v) { m_glow = v; update(); }, 700);
    }
    void setState(const QColor& c, const QColor& saved, bool modified) {
        // Nothing new for this row: left alone (a drag changes one color, sixty times a second).
        if (m_set && c == m_color && saved == m_savedColor && modified == m_modified && (m_hex->hasFocus() || m_hex->text() == c.name().toUpper())) return;
        m_set = true;
        m_savedColor = saved;
        const bool changed = m_color.isValid() && c.rgb() != m_color.rgb();
        m_color = c;
        m_swatch->setColor(c);
        m_swatch->setDefaultColor(saved);
        if (!m_hex->hasFocus()) m_hex->setText(c.name().toUpper());
        m_modified = modified;
        m_revert->setVisible(modified);
        m_revert->setToolTip(QStringLiteral("Back to the saved color, %1").arg(saved.name().toUpper()));
        if (QFont f = m_label->font(); f.weight() != (modified ? QFont::DemiBold : QFont::Medium)) {
            f.setWeight(modified ? QFont::DemiBold : QFont::Medium);
            m_label->setFont(f);
        }
        if (changed && Theme::motion()) m_flash->to(1.0, 0.0);
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        if (m_glow > 0.01) roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, withAlpha(t.accent, 0.10 * m_glow));
        if (m_modified) {   // a changed color: a dot at the start of its row
            p.setPen(Qt::NoPen);
            p.setBrush(t.accent);
            p.drawEllipse(QPointF(4.5, height() / 2.0), 2.5, 2.5);
        }
    }
private:
    ColorSwatch* m_swatch;
    QLabel* m_label;
    QLineEdit* m_hex;
    IconButton* m_revert;
    Tween* m_flash;
    QColor m_color, m_savedColor;
    bool m_modified = false, m_set = false;
    double m_glow = 0;
};

// shhh in the theme being edited: window frame, sidebar, a page with a card, tabs, a field
// with selected text, notation in the theme's note colors, a switch, buttons, status chips
// and a menu — every color and the theme's roundness and edge highlight, in place.
class Preview : public QWidget {
public:
    Preview() { setMinimumHeight(340); setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); }
    void set(const Palette& p, const QHash<int, QColor>& notes, bool saved) { m_p = p; m_notes = notes; m_saved = saved; update(); }
    QSize sizeHint() const override { return {460, 340}; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        // With Glass on, the theme as glass shows it: its edges, and surfaces over the backdrop.
        Glass& g = Glass::instance();
        const bool glass = g.active();
        using Layer = Glass::Layer;
        const Palette m = glass ? g.adjust(m_p) : m_p;
        auto as = [&](const QColor& c, Layer layer) { return glass ? g.tint(c, layer, m_p) : c; };
        auto box = [&](const QRectF& r, double radius, const QColor& fill, const QColor& line = QColor()) {
            p.setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
            p.setPen(line.isValid() ? QPen(line, 1.0) : QPen(Qt::NoPen));
            p.drawRoundedRect(r, radius * m.radius, radius * m.radius);
        };
        auto text = [&](const QRectF& r, const QString& s, const QColor& c, int px, QFont::Weight w = QFont::Normal, int align = Qt::AlignVCenter) {
            p.setFont(uiFont(px, w));
            p.setPen(c);
            p.drawText(r, align, s);
        };
        auto edge = [&](const QRectF& r, double radius) {
            if (m.edgeLight <= 0) return;
            p.save();
            p.setClipRect(QRectF(r.left(), r.top(), r.width(), 7));
            box(r, radius, QColor(), withAlpha(Qt::white, m.edgeLight));
            p.restore();
        };
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (glass) {
            g.paintSample(p, r, 12 * m.radius, rect(), m_p, m.bg, Layer::Chrome);
            box(r, 12, QColor(), m.borderStrong);
        } else box(r, 12, m.bg, m.borderStrong);
        // Title bar
        Logo::draw(p, QRectF(r.left() + 12, r.top() + 9, 16, 16), m.accent);
        text(QRectF(r.left() + 34, r.top() + 7, 80, 20), "shhh", m.text, 12, QFont::DemiBold);
        const QRectF search(r.center().x() - 70, r.top() + 7, 140, 20);
        box(search, 6, as(m.panel, Layer::Control), m.border);
        text(search.adjusted(10, 0, 0, 0), "Search", m.text3, 10);
        // Sidebar: the active item, one under the pointer
        const QRectF side(r.left() + 8, r.top() + 36, std::clamp(r.width() * 0.24, 78.0, 118.0), r.height() - 44);
        const char* items[] = {"Dashboard", "Autoplayer", "Note Configuration", "Sheets", "Settings"};
        for (int i = 0; i < 5; ++i) {
            const QRectF it(side.left(), side.top() + i * 26, side.width(), 22);
            if (i == 1) box(it, 6, as(m.raised, Layer::Control), m.border);
            else if (i == 3) box(it, 6, m.hover);
            p.setPen(Qt::NoPen);
            p.setBrush(i == 1 ? m.accent : m.text3);
            p.drawEllipse(QPointF(it.left() + 11, it.center().y()), 3, 3);
            text(it.adjusted(20, 0, -2, 0), QFontMetrics(uiFont(10)).elidedText(items[i], Qt::ElideRight, int(it.width() - 22)),
                 i == 1 ? m.text : m.text2, 10, QFont::Medium);
        }
        // The page
        const QRectF sheet(side.right() + 8, r.top() + 36, r.right() - side.right() - 16, r.height() - 44);
        box(sheet, 10, as(m.sheet, Layer::Workspace), m.border);
        text(QRectF(sheet.left() + 14, sheet.top() + 8, sheet.width() - 28, 22), "Autoplayer", m.text, 15, QFont::DemiBold);
        text(QRectF(sheet.left() + 14, sheet.top() + 28, sheet.width() - 28, 16), "Secondary text explains the page", m.text2, 10);
        const QRectF card = sheet.adjusted(12, 52, -12, -12);
        box(card, 10, as(m.panel, Layer::Card), m.border);
        edge(card, 10);
        p.save();
        p.setClipRect(card.adjusted(1, 1, -1, -1));
        // Tabs: the active one underlined in the accent
        double tx = card.left() + 12;
        for (const char* tab : {"Manual", "Automatic"}) {
            const bool on = QLatin1String(tab) == QLatin1String("Manual");
            text(QRectF(tx, card.top() + 8, 70, 18), tab, on ? m.text : m.text2, 11, on ? QFont::DemiBold : QFont::Medium);
            if (on) box(QRectF(tx, card.top() + 28, 44, 2.5), 1, m.accent);
            tx += 78;
        }
        p.fillRect(QRectF(card.left() + 10, card.top() + 30.5, card.width() - 20, 1), m.border);
        // A field with selected text
        const QRectF field(card.left() + 12, card.top() + 42, std::min(200.0, card.width() * 0.55), 26);
        box(field, 7, as(m.raised, Layer::Control), withAlpha(m.accent, 0.55));
        const QFontMetricsF fm(uiFont(11));
        const double sx = field.left() + 10 + fm.horizontalAdvance("Ode to ");
        p.fillRect(QRectF(sx - 1, field.top() + 5, fm.horizontalAdvance("Joy") + 2, field.height() - 10), m.selection);
        text(field.adjusted(10, 0, 0, 0), "Ode to Joy", m.text, 11);
        // A switch, on
        const QRectF sw(field.right() + 14, field.top() + 5, 32, 16);
        if (sw.right() < card.right() - 8) {
            box(sw, 8, m.accent);
            p.setBrush(m.onAccent);
            p.drawEllipse(QPointF(sw.right() - 8, sw.center().y()), 5.5, 5.5);
            text(QRectF(sw.right() + 6, sw.top() - 2, card.right() - sw.right() - 12, 20), "Hold", m.text2, 10);
        }
        // Notation in the theme's note colors
        double nx = card.left() + 12;
        const double ny = field.bottom() + 10;
        p.setFont(sheetFont(13));
        struct Piece { QString s; SyntaxRole role; };
        const Piece pieces[] = {{"t ", SyntaxRole::Note}, {"y ", SyntaxRole::Note}, {"[", SyntaxRole::ChordBracket}, {"tu", SyntaxRole::ChordNote},
                                {"] ", SyntaxRole::ChordBracket}, {"{", SyntaxRole::RunBracket}, {"iop", SyntaxRole::RunNote}, {"} ", SyntaxRole::RunBracket},
                                {"- ", SyntaxRole::DashLight}, {"| ", SyntaxRole::BarLight}, {"a s", SyntaxRole::Note}};
        const QFontMetricsF nfm(p.font());
        for (const Piece& pc : pieces) {
            p.setPen(m_notes.value(int(pc.role), m.text));
            p.drawText(QPointF(nx, ny + nfm.ascent()), pc.s);
            nx += nfm.horizontalAdvance(pc.s);
        }
        // Buttons and status
        const QRectF primary(card.left() + 12, card.bottom() - 40, 74, 28);
        box(primary, 7, m.accent);
        text(primary, "Start", m.onAccent, 11, QFont::DemiBold, Qt::AlignCenter);
        const QRectF secondary(primary.right() + 8, primary.top(), 66, 28);
        box(secondary, 7, as(m.raised, Layer::Control), m.borderStrong);
        text(secondary, "Pause", m.text, 11, QFont::Medium, Qt::AlignCenter);
        const QRectF hovered(secondary.right() + 8, primary.top(), 66, 28);
        box(hovered, 7, as(m.hover, Layer::Control), m.borderHover);
        text(hovered, "Hover", m.text, 11, QFont::Medium, Qt::AlignCenter);
        const QColor status[] = {m.success, m.warning, m.danger, m.info};
        const char* names[] = {"Saved", "Paused", "Error", "Info"};
        double x = card.left() + 12;
        for (int i = 0; i < 4 && x + 56 < card.right(); ++i) {
            const QRectF chip(x, primary.top() - 30, 54, 20);
            box(chip, 6, withAlpha(status[i], 0.14), withAlpha(status[i], 0.4));
            text(chip, names[i], status[i], 9, QFont::DemiBold, Qt::AlignCenter);
            x += 60;
        }
        text(QRectF(card.left() + 12, ny + nfm.height() + 4, card.width() - 24, 14), "Muted hint text", m.text3, 10);
        // A menu, the first item under the pointer
        const QRectF menu(card.right() - 118, card.top() + 40, 106, 62);
        if (menu.left() > field.right() + 60 || (menu.left() > card.left() + 220)) {
            if (glass) g.paintSample(p, menu, 9 * m.radius, rect(), m_p, m.menu, Layer::Floating);
            box(menu, 9, glass ? QColor() : m.menu, m.borderStrong);
            box(QRectF(menu.left() + 4, menu.top() + 5, menu.width() - 8, 24), 6, m.hover);
            text(QRectF(menu.left() + 12, menu.top() + 5, 90, 24), "Menu item", m.text, 10);
            text(QRectF(menu.left() + 12, menu.top() + 31, 90, 24), "Another", m.text2, 10);
        }
        p.restore();
        if (m_saved) {   // which one is shown
            const QRectF badge(r.right() - 74, r.top() + 8, 64, 18);
            box(badge, 6, withAlpha(m.panel, 0.95), m.borderStrong);
            text(badge, "SAVED", m.text2, 9, QFont::DemiBold, Qt::AlignCenter);
        }
    }
private:
    Palette m_p;
    QHash<int, QColor> m_notes;
    bool m_saved = false;
};

} // namespace ThemeEditorParts

using namespace ThemeEditorParts;

namespace {
QString noteKey(int role) { return QStringLiteral("note:%1").arg(role); }
bool sameColor(const QColor& a, const QColor& b) { return a.rgb() == b.rgb(); }
QLabel* caption(const QString& text) { return makeLabel(text.toUpper(), 11, QFont::DemiBold, "3", false, false, 0.6); }
}

// ================================================================ ThemeEditor
ThemeEditor::ThemeEditor(QWidget* parent) : QWidget(parent) {
    setObjectName("themeCreator");
    m_liveTimer.setSingleShot(true);
    m_liveTimer.setInterval(15);   // edits in quick succession (a drag in the picker) reach the app together
    connect(&m_liveTimer, &QTimer::timeout, this, [this] { if (m_live) Theme::instance().preview(m_draft, true); });
    m_contrastTimer.setSingleShot(true);
    m_contrastTimer.setInterval(200);
    connect(&m_contrastTimer, &QTimer::timeout, this, [this] {
        if (QGuiApplication::mouseButtons() != Qt::NoButton) m_contrastTimer.start();   // still held
        else showReadability(true);
    });
    m_restTimer.setSingleShot(true);
    m_restTimer.setInterval(220);
    connect(&m_restTimer, &QTimer::timeout, this, [this] {
        if (!m_live) return;
        if (QGuiApplication::mouseButtons() != Qt::NoButton) { m_restTimer.start(); return; }   // still held: a drag at rest isn't over
        Theme::instance().preview(m_draft);
    });
    confirmLowContrast = [this](int issues) {
        return Library::confirm(this, "Low contrast", "Some text in this theme is hard to read.",
                                QStringLiteral("%1 check%2 fail. Use Fix contrast to adjust the text colors, or save it as it is.")
                                    .arg(issues).arg(issues == 1 ? "" : "s"),
                                "Save anyway", false);
    };
    askSaveAsName = [this](const QString& suggestion) {
        return Library::askText(this, "Save as a new theme", "Name of the new theme", suggestion, "Save");
    };
    build();
}

ThemeEditor::~ThemeEditor() { stopLivePreview(); }

void ThemeEditor::build() {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    // ------------------------------------------------------------- header
    auto* header = new Card(QMargins(16, 14, 16, 14), false, 8);
    header->setObjectName("themeEditorHeader");
    auto* top = new QHBoxLayout;
    top->setSpacing(10);
    auto* back = new IconButton("chevron-left", "Back to the themes", 32, 18);
    back->setObjectName("themeEditorBack");
    connect(back, &QAbstractButton::clicked, this, &ThemeEditor::closeRequested);
    top->addWidget(back);
    m_name = new QLineEdit;
    m_name->setObjectName("themeName");
    m_name->setPlaceholderText("Theme name");
    m_name->setMaxLength(40);
    m_name->setFont(uiFont(17, QFont::DemiBold));
    m_name->setMinimumWidth(180);
    m_name->setToolTip("The theme's name — every theme has its own");
    connect(m_name, &QLineEdit::textEdited, this, [this](const QString& n) { m_draft.name = n; changed("name"); });
    top->addWidget(m_name, 1);
    m_status = new Tag("Saved", Tag::Neutral, true);
    m_status->setObjectName("themeStatus");
    top->addWidget(m_status, 0, Qt::AlignVCenter);
    header->body()->addLayout(top);
    // What this theme is, then the actions on a line of their own.
    m_subtitle = makeLabel("", 12, QFont::Normal, "3", true);
    m_subtitle->setContentsMargins(42, 0, 0, 0);
    header->body()->addWidget(m_subtitle);
    header->body()->addSpacing(2);
    auto* actionRow = new EndsRow(8);   // (the buttons go under the switch in a narrow window)
    actionRow->layout()->setContentsMargins(42, 0, 0, 0);
    QHBoxLayout* actions = actionRow->right();
    auto* liveBox = new QHBoxLayout;
    liveBox->setSpacing(8);
    auto* liveLabel = makeLabel("Live in app", 12, QFont::Medium, "2");
    liveLabel->setToolTip("Show the theme on the whole app while you edit, before it's saved. Discarding goes back to the saved look.");
    liveBox->addWidget(liveLabel);
    m_liveToggle = new Toggle(false);
    m_liveToggle->setObjectName("livePreview");
    m_liveToggle->setToolTip(liveLabel->toolTip());
    connect(m_liveToggle, &QAbstractButton::toggled, this, [this](bool on) { setLivePreview(on); });
    liveBox->addWidget(m_liveToggle);
    actionRow->left()->addLayout(liveBox);
    m_more = new IconButton("more", "Theme actions: duplicate, rename, export, delete", 32, 18);
    m_more->setObjectName("themeEditorMenu");
    connect(m_more, &QAbstractButton::clicked, this, [this] {
        Menu m(this);
        const bool saved = !m_editingId.isEmpty();
        QAction* dup = m.add("Duplicate", "copy", {}, [this] { emit duplicateRequested(m_editingId); });
        dup->setEnabled(saved);
        QAction* ren = m.add("Rename…", "pen", {}, [this] { emit renameRequested(m_editingId); });
        ren->setEnabled(saved);
        QAction* exp = m.add("Export…", "download", {}, [this] { emit exportRequested(m_editingId); });
        exp->setEnabled(saved);
        m.addSeparator();
        QAction* reset = m.add("Discard unsaved changes", "undo", {}, [this] { discardChanges(); });
        reset->setEnabled(dirty());
        QAction* del = m.add("Delete theme…", "trash", {}, [this] { emit deleteRequested(m_editingId); }, true);
        del->setEnabled(saved);
        if (!saved) for (QAction* a : {dup, ren, exp, del}) a->setToolTip("Save the theme first");
        m.popupBelow(m_more, true);
    });
    actions->addWidget(m_more);
    m_discard = new Button("Discard", "undo", Button::Ghost, true);
    m_discard->setObjectName("discardTheme");
    m_discard->setToolTip("Throw away every unsaved change");
    connect(m_discard, &QAbstractButton::clicked, this, [this] {
        if (!dirty()) return;
        if (!Library::confirm(this, "Discard changes", "Discard your unsaved changes to this theme?",
                              "Every color and setting goes back to how it was saved.", "Discard"))
            return;
        discardChanges();
        toast("Changes discarded", "undo");
    });
    actions->addWidget(m_discard);
    auto* saveAsButton = new Button("Save as…", "copy", Button::Secondary, true);
    saveAsButton->setObjectName("saveThemeAs");
    saveAsButton->setToolTip("Keep these colors as a new theme of your own; the theme you opened stays as it was");
    connect(saveAsButton, &QAbstractButton::clicked, this, [this] {
        const auto name = askSaveAsName ? askSaveAsName(Theme::instance().uniqueName(m_draft.name.simplified().isEmpty()
                                                                                      ? QStringLiteral("My theme") : m_draft.name + QStringLiteral(" copy")))
                                        : std::nullopt;
        if (!name) return;
        QString err;
        if (!saveAs(*name, &err) && !err.isEmpty()) notifyError(err);
    });
    actions->addWidget(saveAsButton);
    m_saveButton = new Button("Save", "save", Button::Primary, true);
    m_saveButton->setObjectName("saveTheme");
    connect(m_saveButton, &QAbstractButton::clicked, this, [this] {
        QString err;
        if (!save(false, &err) && !err.isEmpty()) notifyError(err);
    });
    actions->addWidget(m_saveButton);
    header->body()->addWidget(actionRow);
    v->addWidget(header);

    // --------------------------------------------------------------- body
    auto* split = new ResponsiveRow(860, 20);
    auto* left = new QWidget;
    auto* lv = new QVBoxLayout(left);
    lv->setContentsMargins(0, 0, 0, 0);
    lv->setSpacing(12);
    auto* sectionBar = new QHBoxLayout;
    m_sections = new SegmentedControl({"Colors", "Interface", "Note colors", "Glass"}, 0);
    m_sections->setObjectName("themeSections");
    connect(m_sections, &SegmentedControl::changed, this, [this](int i) { showSection(i); });
    sectionBar->addWidget(m_sections);
    sectionBar->addStretch();
    lv->addLayout(sectionBar);
    m_pages = new QStackedWidget;
    lv->addWidget(m_pages);
    lv->addStretch(1);

    auto addRow = [this](QVBoxLayout* box, const QString& key, const QString& label, const QString& desc) {
        auto* row = new ColorRow(key, label, desc);
        box->addWidget(row);
        m_rows.insert(key, row);
        return row;
    };
    // Colors: the basic ones in groups, the rest under Advanced.
    {
        auto* page = new QWidget;
        auto* pv = new QVBoxLayout(page);
        pv->setContentsMargins(0, 0, 0, 0);
        pv->setSpacing(12);
        QHash<QString, QVBoxLayout*> groups;
        QStringList order;
        for (const ThemeToken& t : Theme::tokens()) if (!t.advanced && !order.contains(QLatin1String(t.group))) order << QLatin1String(t.group);
        for (const QString& g : order) {
            auto* card = new Card(QMargins(8, 12, 8, 8), false, 2);
            card->body()->addWidget(caption(g));
            card->body()->itemAt(0)->widget()->setContentsMargins(12, 0, 0, 4);
            groups.insert(g, card->body());
            pv->addWidget(card);
        }
        auto* advanced = new ::Panel("settings", "Advanced colors", "Muted text, menus, selection, control borders and status colors.");
        advanced->setObjectName("advancedColors");
        advanced->addHeaderWidget(new Tag("Advanced", Tag::Neutral));
        advanced->setExpanded(false, false);
        for (const ThemeToken& t : Theme::tokens()) {
            const QString key = QLatin1String(t.key);
            auto* row = addRow(t.advanced ? advanced->body() : groups.value(QLatin1String(t.group)), key, QString::fromUtf8(t.label),
                               QString::fromUtf8(t.description));
            Q_UNUSED(row);
        }
        m_derived = makeLabel("", 11, QFont::Normal, "3", true);
        m_derived->setObjectName("derivedColors");
        m_derived->setContentsMargins(12, 6, 12, 2);
        advanced->body()->addWidget(m_derived);
        pv->addWidget(advanced);
        pv->addStretch(1);
        m_pages->addWidget(page);
    }
    // Interface: dark or light, corner roundness, card edge highlight.
    {
        auto* page = new QWidget;
        auto* pv = new QVBoxLayout(page);
        pv->setContentsMargins(0, 0, 0, 0);
        pv->setSpacing(12);
        auto settingRow = [](QVBoxLayout* box, const QString& title, const QString& desc, QWidget* control, IconButton* revert) {
            auto* row = new QWidget;
            auto* h = new QHBoxLayout(row);
            h->setContentsMargins(12, 8, 8, 8);
            h->setSpacing(14);
            auto* texts = new QVBoxLayout;
            texts->setSpacing(2);
            texts->addWidget(makeLabel(title, 13, QFont::Medium, "1"));
            texts->addWidget(makeLabel(desc, 11, QFont::Normal, "3", true));
            h->addLayout(texts, 1);
            h->addWidget(control, 0, Qt::AlignVCenter);
            h->addWidget(revert, 0, Qt::AlignVCenter);
            box->addWidget(row);
        };
        auto* modeCard = new Card(QMargins(8, 12, 8, 8), false, 2);
        modeCard->body()->addWidget(caption("Mode"));
        m_dark = new SegmentedControl({"Dark", "Light"}, 0);
        m_dark->setObjectName("themeBase");
        connect(m_dark, &SegmentedControl::changed, this, [this](int i) { setDark(i == 0); });
        m_revertDark = new IconButton("undo", "Back to the saved mode", 28, 14);
        connect(m_revertDark, &QAbstractButton::clicked, this, [this] { revert("dark"); });
        settingRow(modeCard->body(), "Dark or light", "Sets the window caption and the default note colors; your colors stay as you chose them.",
                   m_dark, m_revertDark);
        pv->addWidget(modeCard);

        auto* shapeCard = new Card(QMargins(8, 12, 8, 8), false, 2);
        shapeCard->body()->addWidget(caption("Shape and depth"));
        m_radius = new ValueControl(40, 160, 100, 100, "%", 40, 160, 5);
        m_radius->setObjectName("themeRadius");
        m_radius->field()->spin()->setObjectName("themeRadiusValue");
        m_radius->setToolTip("How round corners are: cards, buttons, fields, menus, chips. 100% is shhh's own.");
        connect(m_radius, &ValueControl::valueChanged, this, [this](int v) { setRadius(v / 100.0); });
        m_revertRadius = new IconButton("undo", "Back to the saved roundness", 28, 14);
        connect(m_revertRadius, &QAbstractButton::clicked, this, [this] { revert("radius"); });
        settingRow(shapeCard->body(), "Corner roundness", "From square-ish (40%) to soft (160%) — every card, button, field and menu.",
                   m_radius, m_revertRadius);
        m_edge = new ValueControl(0, 120, 45, 45, "", 0, 120, 5);
        m_edge->setObjectName("themeEdge");
        m_edge->setSpecialValueText("None");
        m_edge->setToolTip("A faint light line along the top edge of cards and panels, for depth. 45 is shhh's dark default; light themes use none.");
        connect(m_edge, &ValueControl::valueChanged, this, [this](int v) { setEdgeLight(v / 1000.0); });
        m_revertEdge = new IconButton("undo", "Back to the saved highlight", 28, 14);
        connect(m_revertEdge, &QAbstractButton::clicked, this, [this] { revert("edgeLight"); });
        settingRow(shapeCard->body(), "Card edge highlight", "A soft light line along the top of cards and panels — depth on dark themes.",
                   m_edge, m_revertEdge);
        pv->addWidget(shapeCard);
        auto* note = makeLabel("Hover borders and the text on the accent are worked out from your colors, so they always read well. "
                               "Animations follow Reduce motion (Motion and layout).", 11, QFont::Normal, "3", true);
        note->setContentsMargins(4, 0, 4, 0);
        pv->addWidget(note);
        pv->addStretch(1);
        m_pages->addWidget(page);
    }
    // Note colors: how sheet notation looks in this theme.
    {
        auto* page = new QWidget;
        auto* pv = new QVBoxLayout(page);
        pv->setContentsMargins(0, 0, 0, 0);
        pv->setSpacing(12);
        auto* card = new Card(QMargins(8, 12, 8, 8), false, 2);
        auto* head = new QHBoxLayout;
        head->setContentsMargins(12, 0, 4, 4);
        head->addWidget(caption("Notation"), 1);
        auto* resetNotes = new Button("Theme defaults", "undo", Button::Ghost, true);
        resetNotes->setObjectName("resetNoteColors");
        resetNotes->setToolTip("Every note color back to the default for this theme's colors");
        connect(resetNotes, &QAbstractButton::clicked, this, [this] {
            if (m_draftNotes.isEmpty()) return;
            m_draftNotes.clear();
            changed("notes");
        });
        head->addWidget(resetNotes);
        card->body()->addLayout(head);
        for (int r = 0; r < int(SyntaxRole::Count); ++r) {
            const auto role = SyntaxRole(r);
            if (role == SyntaxRole::Unsupported || role == SyntaxRole::Invalid) continue;
            auto* row = addRow(card->body(), noteKey(r), SyntaxColors::name(role), {});
            row->findChild<ColorSwatch*>()->setObjectName("note-" + SyntaxColors::key(role));
        }
        pv->addWidget(card);
        pv->addWidget(makeLabel("Used in every editor, the Autoplayer and the Visual Viewer while this theme is in use. "
                                "A color you don't change follows the theme's dark or light defaults.", 11, QFont::Normal, "3", true));
        pv->addStretch(1);
        m_pages->addWidget(page);
    }
    // Glass: the same settings as under the themes, here beside the preview they change.
    {
        auto* page = new QWidget;
        auto* pv = new QVBoxLayout(page);
        pv->setContentsMargins(0, 0, 0, 0);
        m_glass = new GlassSection(GlassSection::Place::Editor);
        pv->addWidget(m_glass);
        pv->addStretch(1);
        m_pages->addWidget(page);
        showSection(0);
        connect(&Glass::instance(), &Glass::changed, this, [this] { if (isVisible()) m_preview->update(); });
        connect(&Glass::instance(), &Glass::frameChanged, this, [this] { if (isVisible()) m_preview->update(); });
    }
    for (auto it = m_rows.begin(); it != m_rows.end(); ++it) {
        const QString key = it.key();
        it.value()->picked = [this, key](const QColor& c) {
            if (key.startsWith("note:")) setNoteColor(key.mid(5).toInt(), c);
            else setColor(key, c);
        };
        it.value()->reverted = [this, key] { revert(key); };
    }
    split->box()->addWidget(left, 11);

    // ------------------------------------------------------------ preview
    auto* right = new QWidget;
    right->setMinimumWidth(340);
    auto* rv = new QVBoxLayout(right);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(12);
    auto* previewCard = new Card(QMargins(16, 14, 16, 16), false, 10);
    previewCard->setObjectName("themePreviewCard");
    auto* ph = new QHBoxLayout;
    ph->addWidget(caption("Preview"), 1);
    m_compare = new SegmentedControl({"Edited", "Saved"}, 0);
    m_compare->setObjectName("previewCompare");
    m_compare->setToolTip("Compare: the theme as you've changed it, or as it was saved");
    connect(m_compare, &SegmentedControl::changed, this, [this](int i) { setCompareSaved(i == 1); });
    ph->addWidget(m_compare);
    previewCard->body()->addLayout(ph);
    m_preview = new Preview;
    m_preview->setObjectName("themePreview");
    previewCard->body()->addWidget(m_preview);
    previewCard->body()->addWidget(makeLabel("Turn on Live in app (top) to see it on shhh itself — every page, while you edit.",
                                             11, QFont::Normal, "3", true));
    rv->addWidget(previewCard);
    auto* readCard = new Card(QMargins(16, 14, 16, 14), false, 6);
    auto* rh = new QHBoxLayout;
    rh->addWidget(caption("Readability"), 1);
    m_fix = new Button("Fix contrast", "sparkle", Button::Ghost, true);
    m_fix->setObjectName("fixContrast");
    m_fix->setToolTip("Adjust text colors just enough to be easy to read");
    connect(m_fix, &QAbstractButton::clicked, this, [this] { fixContrast(); toast("Text colors adjusted for contrast", "sparkle"); });
    rh->addWidget(m_fix);
    readCard->body()->addLayout(rh);
    auto* contrastBox = new QWidget;
    m_contrast = new QVBoxLayout(contrastBox);
    m_contrast->setContentsMargins(0, 0, 0, 0);
    m_contrast->setSpacing(4);
    readCard->body()->addWidget(contrastBox);
    rv->addWidget(readCard);
    rv->addStretch(1);
    split->box()->addWidget(right, 9);
    // Stacked (a narrow window): the preview comes first, so it stays in view while editing.
    connect(split, &ResponsiveRow::directionChanged, this, [split, left, right](bool horizontal) {
        split->box()->removeWidget(left);
        split->box()->removeWidget(right);
        split->box()->addWidget(horizontal ? left : right, horizontal ? 11 : 0);
        split->box()->addWidget(horizontal ? right : left, horizontal ? 9 : 0);
    });
    v->addWidget(split);
}

// ------------------------------------------------------------- state
void ThemeEditor::open(const QString& id) {
    stopLivePreview();
    m_liveToggle->setCheckedSilently(false);
    m_live = false;
    const Palette* existing = Theme::instance().find(id);
    if (existing && existing->custom()) {
        m_editingId = id;
        m_basedOn.clear();
        m_draft = *existing;
        m_draftNotes = SyntaxColors::instance().overridesFor(id);
    } else {
        // Built-in and extension themes stay as they are: a new theme of your own starts from it.
        const Palette from = existing ? *existing : Theme::p();
        m_editingId.clear();
        m_basedOn = from.name;
        m_draft = from;
        m_draft.id.clear();
        m_draft.source = QStringLiteral("custom");
        m_draft.name = Theme::instance().uniqueName(existing ? from.name + QStringLiteral(" (mine)") : QStringLiteral("My theme"));
        m_draftNotes = SyntaxColors::instance().overridesFor(existing ? existing->id : Theme::instance().currentId());
    }
    m_saved = m_draft;
    m_savedNotes = m_draftNotes;
    m_compare->setIndex(0, false);
    m_name->setText(m_draft.name);
    sync();
}

bool ThemeEditor::dirty() const {
    for (const ThemeToken& t : Theme::tokens()) if (!sameColor(m_draft.*(t.member), m_saved.*(t.member))) return true;
    if (m_draft.dark != m_saved.dark || m_draft.name.simplified() != m_saved.name.simplified()) return true;
    if (std::abs(m_draft.radius - m_saved.radius) > 0.004 || std::abs(m_draft.edgeLight - m_saved.edgeLight) > 0.0004) return true;
    if (m_draftNotes.size() != m_savedNotes.size()) return true;
    for (auto it = m_draftNotes.begin(); it != m_draftNotes.end(); ++it)
        if (!m_savedNotes.contains(it.key()) || !sameColor(m_savedNotes.value(it.key()), it.value())) return true;
    return false;
}

bool ThemeEditor::modified(const QString& property) const {
    if (property == "name") return m_draft.name.simplified() != m_saved.name.simplified();
    if (property == "dark") return m_draft.dark != m_saved.dark;
    if (property == "radius") return std::abs(m_draft.radius - m_saved.radius) > 0.004;
    if (property == "edgeLight") return std::abs(m_draft.edgeLight - m_saved.edgeLight) > 0.0004;
    if (property.startsWith("note:")) {
        const int r = property.mid(5).toInt();
        return !sameColor(m_draftNotes.value(r, noteDefault(r, m_draft)), m_savedNotes.value(r, noteDefault(r, m_saved)));
    }
    for (const ThemeToken& t : Theme::tokens())
        if (property == QLatin1String(t.key)) return !sameColor(m_draft.*(t.member), m_saved.*(t.member));
    return false;
}

QColor ThemeEditor::noteDefault(int role, const Palette& p) const { return SyntaxColors::defaultFor(SyntaxRole(role), p); }

Palette ThemeEditor::savedPalette() const { return m_saved; }

void ThemeEditor::setName(const QString& name) {
    m_draft.name = name;
    m_name->setText(name);
    changed("name");
}

void ThemeEditor::setColor(const QString& token, const QColor& c) {
    if (!c.isValid()) return;
    for (const ThemeToken& t : Theme::tokens())
        if (token == QLatin1String(t.key)) m_draft.*(t.member) = c;
    m_draft = Theme::finish(m_draft);
    changed(token);
}

void ThemeEditor::setNoteColor(int role, const QColor& c) {
    const QColor def = noteDefault(role, m_draft);
    if (!c.isValid() || sameColor(c, def)) m_draftNotes.remove(role);   // the theme's default
    else m_draftNotes.insert(role, c);
    changed(noteKey(role));
}

void ThemeEditor::setDark(bool dark) {
    if (dark == m_draft.dark) return;
    m_draft.dark = dark;
    m_draft = Theme::finish(m_draft);
    changed("dark");
}

void ThemeEditor::setRadius(double radius) {
    m_draft.radius = std::clamp(radius, 0.4, 1.6);
    changed("radius");
}

void ThemeEditor::setEdgeLight(double strength) {
    m_draft.edgeLight = std::clamp(strength, 0.0, 0.12);
    changed("edgeLight");
}

void ThemeEditor::revert(const QString& property) {
    if (property == "name") { m_draft.name = m_saved.name; m_name->setText(m_saved.name); }
    else if (property == "dark") m_draft.dark = m_saved.dark;
    else if (property == "radius") m_draft.radius = m_saved.radius;
    else if (property == "edgeLight") m_draft.edgeLight = m_saved.edgeLight;
    else if (property.startsWith("note:")) {
        const int r = property.mid(5).toInt();
        if (m_savedNotes.contains(r)) m_draftNotes.insert(r, m_savedNotes.value(r));
        else m_draftNotes.remove(r);
    } else
        for (const ThemeToken& t : Theme::tokens())
            if (property == QLatin1String(t.key)) m_draft.*(t.member) = m_saved.*(t.member);
    m_draft = Theme::finish(m_draft);
    changed(property);
}

void ThemeEditor::discardChanges() {
    m_draft = m_saved;
    m_draftNotes = m_savedNotes;
    m_name->setText(m_draft.name);
    changed({});
}

void ThemeEditor::fixContrast() {
    m_draft = Theme::fixContrast(m_draft);
    changed("contrast");
}

void ThemeEditor::changed(const QString& property) {
    Q_UNUSED(property);
    sync();
    showLive();
    emit stateChanged();
}

void ThemeEditor::showLive() {
    if (!m_live) return;
    if (!m_liveTimer.isActive()) m_liveTimer.start();   // (not put off by the next change: steps keep coming through a drag)
    m_restTimer.start();
}

void ThemeEditor::sync() {
    const bool isDirty = dirty();
    auto say = [](auto* w, const QString& text) { if (w->text() != text) w->setText(text); };   // (the same words: no new layout)
    // Header: what this is, and whether it's saved.
    m_status->setText(isNew() ? (isDirty ? QStringLiteral("New · unsaved changes") : QStringLiteral("New · not saved yet"))
                              : isDirty ? QStringLiteral("Unsaved changes") : QStringLiteral("Saved"));
    m_status->setTone(isDirty ? Tag::Warning : isNew() ? Tag::Info : Tag::Success);
    say(m_subtitle, isNew() ? QStringLiteral("A new theme of your own, starting from %1. The original isn't changed.")
                                  .arg(m_basedOn.isEmpty() ? QStringLiteral("the theme in use") : QStringLiteral("“%1”").arg(m_basedOn))
                            : QStringLiteral("Your theme. Changes are kept here until you save them%1.")
                                  .arg(Theme::instance().currentId() == m_editingId ? QStringLiteral(" — it's the theme in use") : QString()));
    m_discard->setEnabled(isDirty);
    m_saveButton->setEnabled(isDirty || isNew());
    say(m_saveButton, isNew() ? QStringLiteral("Save theme") : QStringLiteral("Save"));
    m_saveButton->setToolTip(isNew() ? QStringLiteral("Save it as a theme of your own") : QStringLiteral("Save the changes into this theme"));
    // Controls
    for (const ThemeToken& t : Theme::tokens())
        if (ColorRow* row = m_rows.value(QLatin1String(t.key))) row->setState(m_draft.*(t.member), m_saved.*(t.member), modified(QLatin1String(t.key)));
    for (int r = 0; r < int(SyntaxRole::Count); ++r)
        if (ColorRow* row = m_rows.value(noteKey(r)))
            row->setState(m_draftNotes.value(r, noteDefault(r, m_draft)), m_savedNotes.value(r, noteDefault(r, m_saved)), modified(noteKey(r)));
    m_dark->setIndex(m_draft.dark ? 0 : 1, false);
    m_revertDark->setVisible(modified("dark"));
    m_radius->setValue(int(std::lround(m_draft.radius * 100)), false);
    m_revertRadius->setVisible(modified("radius"));
    m_edge->setValue(int(std::lround(m_draft.edgeLight * 1000)), false);
    m_revertEdge->setVisible(modified("edgeLight"));
    say(m_derived, QStringLiteral("Worked out for you: text on the accent %1, control borders on hover %2.")
                       .arg(m_draft.onAccent.name().toUpper(), m_draft.borderHover.name().toUpper()));
    syncPreview();
    showReadability();
}

// The list is built again only when it says something else, and once changes pause: a drag changes
// the figures at every step, and a new list has the whole page laid out again.
void ThemeEditor::showReadability(bool atRest) {
    const auto issues = Theme::contrastIssues(m_draft);
    QString saying;
    for (const auto& i : issues) saying += QStringLiteral("%1|%2|%3\n").arg(i.what).arg(i.ratio, 0, 'f', 1).arg(i.needed, 0, 'f', 1);
    if (m_contrastBuilt && saying == m_contrastShown) return;
    if (m_contrastBuilt && !atRest) { m_contrastTimer.start(); return; }
    m_contrastTimer.stop();
    m_contrastBuilt = true;
    m_contrastShown = saying;
    Library::clearLayout(m_contrast);
    m_fix->setVisible(!issues.isEmpty());
    if (issues.isEmpty()) {
        auto* ok = new QHBoxLayout;
        ok->setSpacing(8);
        ok->addWidget(new IconView("check-circle", 15, "2"));
        ok->addWidget(makeLabel("Text is easy to read on every surface.", 12, QFont::Normal, "2"), 1);
        m_contrast->addLayout(ok);
    }
    for (const auto& i : issues) {
        auto* line = new QHBoxLayout;
        line->setSpacing(8);
        line->addWidget(new IconView("info", 15, "1"));
        line->addWidget(makeLabel(QStringLiteral("%1: contrast %2:1, needs %3:1").arg(i.what).arg(i.ratio, 0, 'f', 1).arg(i.needed, 0, 'f', 1),
                                  12, QFont::Normal, "1", true), 1);
        m_contrast->addLayout(line);
    }
}

void ThemeEditor::syncPreview() {
    const bool showSaved = m_compare->index() == 1;
    const Palette& shown = showSaved ? m_saved : m_draft;
    const QHash<int, QColor>& ownNotes = showSaved ? m_savedNotes : m_draftNotes;
    QHash<int, QColor> notes;
    for (int r = 0; r < int(SyntaxRole::Count); ++r) notes.insert(r, ownNotes.value(r, noteDefault(r, shown)));
    m_preview->set(shown, notes, showSaved);
}

void ThemeEditor::showSection(int index) {
    index = std::clamp(index, 0, 3);
    m_sections->setIndex(index, false);
    // Only the section shown sets the height: a short one isn't followed by a long one's empty room.
    for (int i = 0; i < m_pages->count(); ++i)
        m_pages->widget(i)->setSizePolicy(QSizePolicy::Preferred, i == index ? QSizePolicy::Preferred : QSizePolicy::Ignored);
    m_pages->setCurrentIndex(index);
    m_pages->updateGeometry();
}

void ThemeEditor::setCompareSaved(bool saved) {
    m_compare->setIndex(saved ? 1 : 0, false);
    sync();
}

// ------------------------------------------------------------ saving
bool ThemeEditor::save(bool use, QString* error) {
    m_draft.name = m_name->text().simplified();
    const auto issues = Theme::contrastIssues(m_draft);
    // Hard-to-read themes can still be saved, but only after the user says so.
    if (!issues.isEmpty() && confirmLowContrast && !confirmLowContrast(int(issues.size()))) return false;
    stopLivePreview();   // the saved theme takes over from the preview
    Palette p = m_draft;
    p.id = m_editingId;
    QString err;
    const QString id = Theme::instance().saveCustom(p, &err);
    if (id.isEmpty()) {
        if (error) *error = err;
        showLive();
        return false;
    }
    SyntaxColors::instance().setOverridesFor(id, m_draftNotes);   // the note colors are saved with the theme
    const bool wasNew = isNew();
    m_editingId = id;
    m_basedOn.clear();
    m_draft = *Theme::instance().find(id);
    m_saved = m_draft;
    m_savedNotes = m_draftNotes;
    if (use) Theme::instance().setTheme(id);
    showLive();
    sync();
    emit stateChanged();
    emit saved(id);
    toast(use ? QStringLiteral("Using “%1”").arg(m_draft.name)
              : wasNew ? QStringLiteral("“%1” saved as a theme of your own").arg(m_draft.name) : QStringLiteral("Saved “%1”").arg(m_draft.name),
          "appearance");
    return true;
}

bool ThemeEditor::saveAs(const QString& name, QString* error) {
    const QString keepId = m_editingId, keepBase = m_basedOn;
    const Palette keepSaved = m_saved;
    const QHash<int, QColor> keepNotes = m_savedNotes;
    const QString from = m_editingId.isEmpty() ? m_basedOn : m_saved.name;
    m_editingId.clear();   // always a new theme
    m_name->setText(name);
    m_draft.name = name;
    if (save(false, error)) {
        if (!from.isEmpty()) m_subtitle->setText(QStringLiteral("Your theme, saved from “%1” — which stays as it was.").arg(from));
        return true;
    }
    m_editingId = keepId;   // nothing changed: still editing what was open
    m_basedOn = keepBase;
    m_saved = keepSaved;
    m_savedNotes = keepNotes;
    sync();
    return false;
}

// ------------------------------------------------------- live preview
void ThemeEditor::setLivePreview(bool on) {
    m_live = on;
    m_liveToggle->setCheckedSilently(on);
    if (on) {
        Theme::instance().preview(m_draft);
        toast("Live in app: shhh shows this theme until you save, discard or turn it off", "appearance");
    } else stopLivePreview();
}

void ThemeEditor::stopLivePreview() {
    m_liveTimer.stop();
    m_restTimer.stop();
    if (Theme::instance().previewing()) Theme::instance().endPreview();
}
