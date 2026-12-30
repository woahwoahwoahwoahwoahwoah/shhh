#include "NoteWorkspace.h"
#include "ui/Pacer.h"
#include "ui/components/SheetPitch.h"
#include "ui/pages/Pages.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/DelayProfiles.h"
#include "core/Humanizer.h"
#include "core/NoteEdit.h"
#include "core/PlaybackHistory.h"
#include "core/SheetDocument.h"
#include "core/SheetStore.h"
#include "ui/AppShortcuts.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/viewer/ActivityTimeline.h"
#include "ui/viewer/PianoKeyboard.h"
#include "ui/viewer/RollView.h"
#include "ui/viewer/ViewerStyle.h"
#include "ui/components/VelocityPanel.h"

#include "core/Preferences.h"
#include "core/Recovery.h"
#include "core/Paths.h"
#include <QDialog>
#include <QSignalBlocker>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QPushButton>
#include <QStyle>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QPlainTextEdit>
#include <QClipboard>
#include <QGuiApplication>
#include <QHash>
#include <QPainter>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QTextEdit>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTextDocument>
#include <QUndoStack>
#include <cmath>
#include <QUuid>
#include <algorithm>
#include <numeric>
#include <optional>

namespace {
constexpr int kSideWidth = 332;
constexpr double kZoomLow = 8, kZoomHigh = 2400;

double zoomAt(int step) { return kZoomLow * std::pow(kZoomHigh / kZoomLow, step / 100.0); }
int zoomStep(double pxPerSec) { return int(std::lround(100 * std::log(pxPerSec / kZoomLow) / std::log(kZoomHigh / kZoomLow))); }

QString clock(qint64 ms) {
    ms = std::max<qint64>(0, ms);
    return QStringLiteral("%1:%2.%3").arg(ms / 60000).arg((ms / 1000) % 60, 2, 10, QLatin1Char('0')).arg((ms % 1000) / 10, 2, 10, QLatin1Char('0'));
}

class DocChange : public QUndoCommand {
public:
    DocChange(SheetDocument* doc, const DocState& before, const DocState& after, const QString& what)
        : QUndoCommand(what), m_doc(doc), m_before(before), m_after(after) {}
    void undo() override { apply(m_before); }
    void redo() override {
        if (m_first) { m_first = false; return; }
        apply(m_after);
    }
    int id() const override { return 7; }
    bool mergeWith(const QUndoCommand* other) override {
        auto* o = static_cast<const DocChange*>(other);
        if (o->text() != text() || o->m_doc != m_doc || m_stamp.msecsTo(o->m_stamp) > 1500 || o->m_after.text != m_after.text) return false;
        m_after = o->m_after;
        m_stamp = o->m_stamp;
        return true;
    }
private:
    void apply(const DocState& s) {
        QString err;
        if (!m_doc->commit(s, &err)) notifyError(err);
    }
    SheetDocument* m_doc;
    DocState m_before, m_after;
    bool m_first = true;
    QDateTime m_stamp = QDateTime::currentDateTime();
};

QList<int> sortedSelection(const QSet<int>& s) {
    QList<int> l(s.begin(), s.end());
    std::sort(l.begin(), l.end());
    return l;
}

QSpinBox* msSpin(int min, int max, int value, const QString& special = {}) {
    auto* s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setSuffix(" ms");
    if (!special.isEmpty()) s->setSpecialValueText(special);
    s->setButtonSymbols(QAbstractSpinBox::NoButtons);
    s->setFixedWidth(104);
    s->setAlignment(Qt::AlignRight);
    s->setKeyboardTracking(false);
    return s;
}

QLabel* small(const QString& text, const char* tone = "3") { return makeLabel(text, 12, QFont::Normal, tone, true); }

bool sameState(const DocState& a, const DocState& b) {
    return a.text == b.text && a.timing == b.timing && a.manual.toJson() == b.manual.toJson() && a.automatic.toJson() == b.automatic.toJson()
        && a.state.toJson() == b.state.toJson();
}

}

struct NoteWorkspace::Impl {
    NoteWorkspace* q;
    bool embedded = false;
    SheetDocument* doc = nullptr;
    SheetDocument* live = nullptr;
    SheetDocument* draft = nullptr;
    DocState editStart;
    QList<QMetaObject::Connection> docConns;
    QWidget* saveBar = nullptr;
    QLabel* saveStatus = nullptr;
    Button* saveBtn = nullptr;
    Button* saveAsBtn = nullptr;
    Button* revertBtn = nullptr;
    RollView* roll = nullptr;
    ActivityTimeline* activity = nullptr;
    Button* keyboardBtn = nullptr;
    QString keyboardKey() const { return embedded ? QStringLiteral("viewer/keyboardEditor") : QStringLiteral("viewer/keyboard"); }
    SegmentedControl* mode = nullptr;
    SegmentedControl* viewEdit = nullptr;
    TabBar* tabs = nullptr;
    QWidget* editStrip = nullptr;
    QLabel* timeNow = nullptr;
    QLabel* timeAll = nullptr;
    Slider* zoom = nullptr;
    QWidget* sideHost = nullptr;
    QWidget* tabNote = nullptr;
    QWidget* tabMarks = nullptr;
    QWidget* tabDiag = nullptr;
    QVBoxLayout* noteBox = nullptr;
    QVBoxLayout* markBox = nullptr;
    QVBoxLayout* diagBox = nullptr;
    QLineEdit* search = nullptr;
    QLabel* searchCount = nullptr;
    QLabel* position = nullptr;
    QPointer<QLabel> timingInfo;
    QPointer<QLabel> facts;
    QLabel* modeNote = nullptr;
    Button* play = nullptr;
    Button* pause = nullptr;
    Button* follow = nullptr;
    Button* delays = nullptr;
    IconButton* sideBtn = nullptr;
    IconButton* undoBtn = nullptr;
    IconButton* redoBtn = nullptr;
    QUndoStack undo;
    NoteOverride clipboard;
    bool hasClipboard = false;
    QString noteClipboard;
    bool pasteIsNotes = false;
    QWidget* toolBar = nullptr;
    SheetPitchButton* pitchBtn = nullptr;
    QHash<int, IconButton*> toolButtons;
    bool editing = false;
    QString editGroup;
    bool moreOpen = false;
    int builtLevel = -1;
    QTimer rebuildMarks, rebuildNote;
    QStringList findings;
    bool diagStale = true;

    bool usingDraft() const { return draft && doc == draft; }
    void bindDocument(SheetDocument* next);
    void refreshSaveBar();
    bool automatic() const { return Autoplayer::instance().automatic(); }
    QString modeName() const { return automatic() ? QStringLiteral("Automatic") : QStringLiteral("Manual"); }
    const SheetState& state() const { return doc->state().state; }
    const DelayProfile& profile() const { return automatic() ? doc->state().automatic : doc->state().manual; }
    const Timing::Plan& plan() const { return doc->plan(); }

    bool requireEditing() {
        if (!editing) { notifyInfo(QStringLiteral("Turn on Edit (top of the page) to change notes"), "pen"); return false; }
        QString why;
        if (!doc->editable(&why)) { notifyInfo(why); return false; }
        return true;
    }
    bool commit(const DocState& after, const QString& what, bool undoable = true) {
        const DocState before = doc->state();
        QString err;
        if (!doc->commit(after, &err)) { notifyError(err); return false; }
        if (undoable) undo.push(new DocChange(doc, before, doc->state(), what));
        emit q->edited();
        rebuildNote.start();
        rebuildMarks.start();
        return true;
    }
    bool editProfile(const std::function<void(DelayProfile&)>& change, const QString& what) { return editProfileFor(automatic(), change, what); }
    bool editProfileFor(bool automaticProfile, const std::function<void(DelayProfile&)>& change, const QString& what) {
        if (!requireEditing()) return false;
        DelayProfile p = automaticProfile ? doc->state().automatic : doc->state().manual;
        const QJsonObject before = p.toJson();
        change(p);
        for (auto it = p.notes.begin(); it != p.notes.end();) it = it.value().isEmpty() ? p.notes.erase(it) : std::next(it);
        if (p.toJson() == before) return false;
        return commit(doc->withProfile(automaticProfile, p), what);
    }
    bool structural(const NoteEdit::Result& r, const QString& what, int selectFirst, int selectCount,
                    const std::function<void(DocState&)>& also = {}) {
        if (!requireEditing()) return false;
        if (!r.ok) { notifyError(r.error); return false; }
        if (doc->state().text != r.oldText) { notifyError("The sheet changed meanwhile. Try again"); return false; }
        DocState after = SheetDocument::remapped(doc->state(), r);
        if (also) also(after);
        auto& ap = Autoplayer::instance();
        const int position = doc->isLive() ? ap.position() : -1;
        if (!commit(after, what)) return false;
        if (position > 0) {
            const int to = NoteEdit::mapForward(r.map, position, ap.total());
            if (to < ap.total() && to != ap.position()) ap.seek(to);
        }
        QSet<int> sel;
        for (int i = selectFirst; i < selectFirst + selectCount && i < int(plan().notes.size()); ++i) if (i >= 0) sel.insert(i);
        roll->setSelection(sel, sel.isEmpty() ? -1 : selectFirst);
        return true;
    }
    void assign(const QString& id) {
        DocState s = doc->state();
        DelayProfile p;
        if (const DelayProfile* stored = DelayStore::instance().find(id)) p = *stored;
        (automatic() ? s.automatic : s.manual) = p;
        (automatic() ? s.state.autoDelays : s.state.manualDelays) = p.id;
        QString why;
        if (!doc->editable(&why)) { notifyInfo(why); return; }
        commit(s, "note settings profile");
    }
    void refreshEditing() {
        roll->setTimelineEditing(editing);
        roll->setTimeEditable(automatic());
        roll->setClickNavigates(!editing);
        viewEdit->setIndex(editing ? 1 : 0, false);
        undoBtn->setVisible(editing);
        redoBtn->setVisible(editing);
        if (toolBar) toolBar->setVisible(editing);
        if (pitchBtn) pitchBtn->setVisible(editing);
        modeNote->setText(usingDraft() ? QStringLiteral("You're editing a working copy. Save keeps your changes, Save as makes a new sheet.")
                                       : QStringLiteral("Auto-save is on: changes go into the sheet as you make them."));
        editStrip->setVisible(editing && !embedded);
        refreshSaveBar();
    }
    void buildNote();
    void buildSelection();
    void buildProfile();
    void refreshInfo();
    void buildMarks();
    void buildDiagnostics();
    void refreshTransport();
    void settle(QVBoxLayout* box) { if (q->isVisible()) layOutNow(sideHost, {box}); }
    void showTool() { for (auto it = toolButtons.begin(); it != toolButtons.end(); ++it) it.value()->setChecked(it.key() == int(roll->tool())); }
    void noteMenu(int i, const QPoint& g);
    void askSpeedCurve();
    void askVelocityCurve();
};

namespace {
class EditToolBox : public QWidget {
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Trough, withAlpha(t.raised, 0.6), t.border);
    }
};

class Strip : public QWidget {
public:
    enum Place { Top, Middle, Bottom };
    explicit Strip(Place place) : m_place(place) {}
    QSize minimumSizeHint() const override {
        const QSize least = QWidget::minimumSizeHint();
        return {least.width(), layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(std::max(width(), least.width())) : least.height()};
    }
protected:
    void resizeEvent(QResizeEvent* e) override {
        QWidget::resizeEvent(e);
        if (e->size().width() != e->oldSize().width()) updateGeometry();
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        if (m_place != Bottom) { headStrip(p, this, rect(), m_place == Top ? Corner::Card - 1 : 0); return; }
        p.translate(0, height());
        p.scale(1, -1);
        headStrip(p, this, rect(), Corner::Card - 1);
    }
private:
    Place m_place;
};

class PanelHead : public QWidget {
public:
    PanelHead(const QString& title, bool first, bool clean) : m_first(first), m_clean(clean) {
        const int above = clean ? (first ? 10 : 18) : (first ? 0 : 1);
        setFixedHeight(clean ? above + 28 : 35);
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(16, above, 8, clean ? 0 : 1);
        h->setSpacing(4);
        h->addWidget(makeLabel(title, clean ? 14 : 13, QFont::DemiBold), 1);
    }
    QHBoxLayout* extras() const { return static_cast<QHBoxLayout*>(layout()); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        if (m_clean) {
            if (!m_first) p.fillRect(QRectF(16, 4, width() - 32, 1), Theme::p().borderStrong);
            return;
        }
        headStrip(p, this, rect());
        if (!m_first) p.fillRect(QRectF(0, 0, width(), 1), Theme::p().border);
    }
private:
    bool m_first, m_clean;
};

class SidePanel : public QWidget {
public:
    explicit SidePanel(bool clean) : m_inner(new QWidget(this)) {
        setObjectName("noteSidePanel");
        setProperty("cleanPanel", clean);
        m_slide = new Tween(this, [this](double v) { m_open = v; fit(); }, 240);
        connect(m_slide, &Tween::finished, this, [this] { if (m_open < 0.01) hide(); });
    }
    QWidget* inner() const { return m_inner; }
    void setBeside(bool on) { m_beside = on; fit(); }
    void setOpen(bool on, bool slide) {
        if (on) show();
        if (slide && Theme::motion()) { m_slide->to(m_open, on ? 1.0 : 0.0); return; }
        m_slide->stop();
        m_open = on ? 1.0 : 0.0;
        fit();
        setVisible(on);
    }
    bool hasHeightForWidth() const override { return !m_beside; }
    int heightForWidth(int w) const override { return 1 + (m_inner->layout()->hasHeightForWidth() ? m_inner->layout()->totalHeightForWidth(w) : m_inner->sizeHint().height()); }
    QSize sizeHint() const override { return m_inner->sizeHint() + QSize(m_beside ? 1 : 0, m_beside ? 0 : 1); }
    QSize minimumSizeHint() const override { return {m_beside ? 0 : m_inner->minimumSizeHint().width(), m_open < 1 ? 0 : m_inner->minimumSizeHint().height()}; }
protected:
    void resizeEvent(QResizeEvent* e) override { QWidget::resizeEvent(e); place(); }
    bool event(QEvent* e) override {
        if (e->type() == QEvent::LayoutRequest) { updateGeometry(); place(); }
        return QWidget::event(e);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(m_beside ? QRectF(0, 0, 1, height()) : QRectF(0, 0, width(), 1), Theme::p().border);
    }
private:
    void place() {
        if (m_beside) m_inner->setGeometry(1, 0, kSideWidth - 1, height());
        else m_inner->setGeometry(0, 1, width(), std::max(height() - 1, m_open < 1 ? heightForWidth(width()) - 1 : 0));
    }
    void fit() {
        setMinimumSize(0, 0);
        setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        if (m_beside) setFixedWidth(std::max(1, qRound(kSideWidth * m_open)));
        else if (m_open < 1) setFixedHeight(std::max(1, qRound(heightForWidth(std::max(1, width())) * m_open)));
        QSizePolicy sp(m_beside ? QSizePolicy::Fixed : QSizePolicy::Preferred, m_beside ? QSizePolicy::Ignored : QSizePolicy::Preferred);
        sp.setHeightForWidth(!m_beside);
        setSizePolicy(sp);
        updateGeometry();
        place();
    }
    QWidget* m_inner;
    Tween* m_slide;
    double m_open = 1.0;
    bool m_beside = true;
};

class OutlineCard : public Card {
public:
    using Card::Card;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        roundRect(p, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Corner::Card, QColor(), Theme::p().border);
    }
};

bool cleanPanel(const QWidget* w) {
    for (; w; w = w->parentWidget()) if (w->property("cleanPanel").toBool()) return true;
    return false;
}

class NoteKeys : public QWidget {
public:
    explicit NoteKeys(const Notation::Event& note) {
        for (const auto& step : note.steps) {
            if (!m_keys.isEmpty()) m_keys << QChar();
            for (QChar c : step.keys) m_keys << c;
        }
        setFixedHeight(52);
        setObjectName("noteKeys");
        setAccessibleName(note.display());
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const int breaks = int(m_keys.count(QChar())), keys = int(m_keys.size()) - breaks;
        const double gap = 5, turn = 14, wide = std::clamp((width() - breaks * turn - (keys - 1) * gap) / std::max(1, keys), 14.0, 34.0);
        double x = 0;
        for (QChar c : m_keys) {
            if (c.isNull()) {
                Icons::draw(p, "chevron-right", t.text3, x - 1, 11, 11, 1.8);
                x += turn;
                continue;
            }
            const QRectF cap(x + 0.5, 0.5, wide - 1, 33);
            keyCap(p, cap);
            QFont f = sheetFont(wide > 24 ? 16 : 12);
            f.setWeight(QFont::DemiBold);
            p.setFont(f);
            p.setPen(t.text);
            p.drawText(cap.adjusted(0, -1, 0, -2), Qt::AlignCenter, QString(c));
            if (wide >= 22) {
                p.setFont(uiFont(11));
                p.setPen(t.text2);
                p.drawText(QRectF(x - 3, 36, wide + 6, 16), Qt::AlignCenter, Notation::noteName(Notation::pitchOf(c)));
            }
            x += wide + gap;
        }
    }
private:
    QVector<QChar> m_keys;
};

class OctaveBars : public QWidget {
public:
    explicit OctaveBars(const QVector<int>& octaves) : m_octaves(octaves) { setFixedHeight(88); }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        const Palette& t = Theme::p();
        const int most = std::max(1, *std::max_element(m_octaves.begin(), m_octaves.end())), n = int(m_octaves.size());
        const int all = std::max(1, std::accumulate(m_octaves.begin(), m_octaves.end(), 0));
        const double gap = 6, wide = (width() - gap * (n - 1)) / n, base = height() - 18;
        p.setFont(uiFont(11));
        for (int i = 0; i < n; ++i) {
            const double x = i * (wide + gap), tall = m_octaves[i] ? std::max(2.0, (base - 17) * m_octaves[i] / most) : 0;
            p.fillRect(QRectF(x, base, wide, 1), t.borderStrong);
            p.fillRect(QRectF(x, base - tall, wide, tall), m_octaves[i] == most ? t.accent : withAlpha(t.text, 0.42));
            p.setPen(t.text2);
            p.drawText(QRectF(x, base + 3, wide, 15), Qt::AlignCenter, QStringLiteral("C%1").arg(i + 2));
            p.setPen(m_octaves[i] == most ? t.text : t.text2);
            p.drawText(QRectF(x, base - tall - 17, wide, 15), Qt::AlignCenter, m_octaves[i] ? QStringLiteral("%1%").arg(qRound(100.0 * m_octaves[i] / all)) : QString());
        }
    }
private:
    QVector<int> m_octaves;
};

QVBoxLayout* block(QVBoxLayout* into, const QString& title = {}, QHBoxLayout** extras = nullptr) {
    if (!title.isEmpty()) {
        auto* head = new PanelHead(title, into->isEmpty(), cleanPanel(into->parentWidget()));
        if (extras) *extras = head->extras();
        into->addWidget(head);
    }
    auto* part = new QWidget;
    auto* v = new QVBoxLayout(part);
    v->setContentsMargins(16, title.isEmpty() ? 16 : 12, 16, 16);
    v->setSpacing(8);
    into->addWidget(part);
    return v;
}

constexpr int kStackedPanelMaxHeight = 520;

class FitScroll : public SteadyScroll {
public:
    FitScroll() {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setAutoFillBackground(false);
        setAutoFillBackground(false);
        verticalScrollBar()->setSingleStep(24);
        new OverlayScrollBar(this);
    }
    QSize sizeHint() const override {
        const QSize content = widget() ? widget()->sizeHint() : QSize(0, 0);
        return {content.width() + 2 * frameWidth(), content.height() + 2 * frameWidth()};
    }
    QSize minimumSizeHint() const override { return {QScrollArea::minimumSizeHint().width(), 96}; }
protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        if (o == widget() && e->type() == QEvent::LayoutRequest) updateGeometry();
        return SteadyScroll::eventFilter(o, e);
    }
};
}

NoteWorkspace::NoteWorkspace(SheetDocument* doc, bool embedded, QWidget* parent) : QWidget(parent), d(std::make_unique<Impl>()) {
    d->q = this;
    d->embedded = embedded;
    d->doc = doc;
    d->live = doc;
    d->editing = embedded;
    auto& ap = Autoplayer::instance();
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    setProperty("deepBoxes", !embedded);
    Card* frame = embedded ? new Card(QMargins(1, 1, 1, 1), false, 0) : new OutlineCard(QMargins(1, 1, 1, 1), false, 0);
    frame->setObjectName("viewerFrame");
    root->addWidget(frame, 1);

    auto* top = new Strip(Strip::Top);
    auto* topBox = new QVBoxLayout(top);
    topBox->setContentsMargins(10, 8, 10, 9);
    auto* barRow = new ResponsiveRow(960, 8);
    barRow->setObjectName("workspaceToolbar");
    topBox->addWidget(barRow);
    frame->body()->addWidget(top);
    auto* tools = new ChipFlow;
    tools->setSpacing(10, 8);
    auto* finder = new ChipFlow;
    finder->setOneRowHint(true);
    finder->setSpacing(10, 8);
    barRow->box()->addWidget(tools, 1);
    barRow->box()->addWidget(finder, 0);

    d->viewEdit = new SegmentedControl({"View", "Edit"}, 0);
    d->viewEdit->setBare(!embedded);
    d->viewEdit->setObjectName("editMode");
    d->viewEdit->setAccessibleName("View or edit");
    d->viewEdit->setToolTip("View: look and navigate, nothing changes. Edit: change notes.");
    connect(d->viewEdit, &SegmentedControl::changed, this, [this](int i) { setEditing(i == 1); });
    tools->add(d->viewEdit);
    {
        auto* box = new EditToolBox;
        box->setObjectName("editTools");
        auto* h = new QHBoxLayout(box);
        h->setContentsMargins(3, 3, 3, 3);
        h->setSpacing(1);
        struct Def { RollView::Tool tool; const char* icon; const char* name; const char* tip; };
        const Def defs[] = {
            {RollView::Tool::Select, "cursor", "toolSelect", "Select: click notes, or drag over an empty area. Drag selected notes to move them  (Esc)"},
            {RollView::Tool::Add, "plus", "toolAdd", "Add: click among the notes to put a note there, on the row you click"},
            {RollView::Tool::Cut, "scissors", "toolCut",
             "Cut: click a note to take it out, or one of the selected notes to take them all. Ctrl+V pastes them after the selection"},
            {RollView::Tool::Delete, "trash", "toolDelete", "Delete: click a note to remove it, or one of the selected notes to remove them all"},
        };
        for (const Def& def : defs) {
            auto* b = new IconButton(def.icon, def.tip, 28, 15);
            b->setObjectName(def.name);
            b->setCheckable(true);
            b->setChecked(def.tool == RollView::Tool::Select);
            const int tool = int(def.tool);
            connect(b, &QAbstractButton::clicked, this, [this, tool] {
                setTool(this->tool() == tool ? int(RollView::Tool::Select) : tool);
                d->showTool();
            });
            d->toolButtons.insert(tool, b);
            h->addWidget(b);
        }
        d->toolBar = box;
        tools->add(box);
        box->setVisible(false);
    }
    d->undoBtn = new IconButton("undo", "Undo  (Ctrl+Z)", 32, 16);
    d->redoBtn = new IconButton("redo", "Redo  (Ctrl+Y)", 32, 16);
    connect(d->undoBtn, &QAbstractButton::clicked, this, [this] { undo(); });
    connect(d->redoBtn, &QAbstractButton::clicked, this, [this] { redo(); });
    tools->add(d->undoBtn);
    tools->add(d->redoBtn);
    if (!embedded) {
        d->pitchBtn = new SheetPitchButton;
        d->pitchBtn->sheetText = [this] { return d->doc->state().text; };
        d->pitchBtn->shift = [this](int semitones) { return shiftSheet(semitones); };
        d->pitchBtn->setVisible(false);
        tools->add(d->pitchBtn);
    }

    d->mode = new SegmentedControl({"Automatic", "Manual", "Natural"}, Preferences::modeIndex(ap.mode()));
    d->mode->setBare(!embedded);
    d->mode->setObjectName("workspaceMode");
    d->mode->setAccessibleName("Play mode");
    d->mode->setOptionTips({"shhh plays the sheet", "You press a key for every note. Each has its own note settings",
                            "You play the sheet yourself and shhh follows: the notes turn as you play them"});
    connect(d->mode, &SegmentedControl::changed, this, [](int i) {
        Autoplayer::instance().setMode(Preferences::modeAt(i));
    });
    finder->add(d->mode);
    d->search = new QLineEdit;
    d->search->setPlaceholderText("Find notes, e.g. [tu] or y");
    d->search->setAccessibleName("Find notes");
    d->search->setClearButtonEnabled(true);
    d->search->addAction(Icons::icon("search", Theme::p().text3), QLineEdit::LeadingPosition);
    d->search->setFixedWidth(200);
    finder->add(d->search);
    d->searchCount = makeLabel("", 12, QFont::Medium, "2");
    d->searchCount->setMinimumHeight(32);
    d->searchCount->hide();
    finder->add(d->searchCount);
    d->sideBtn = new IconButton("layout-side", "Show or hide the note panel", 32, 16);
    d->sideBtn->setObjectName("viewerSide");
    d->sideBtn->setCheckable(true);
    finder->add(d->sideBtn);

    d->editStrip = new Strip(Strip::Middle);
    d->editStrip->setObjectName("viewerEditStrip");
    auto* editRow = new QHBoxLayout(d->editStrip);
    editRow->setContentsMargins(16, 5, 10, 6);
    editRow->setSpacing(10);
    editRow->addWidget(new IconView("pen", 14, "2"));
    d->modeNote = makeLabel("", 12, QFont::Normal, "2", true);
    d->modeNote->setObjectName("editModeNote");
    editRow->addWidget(d->modeNote, 1);
    frame->body()->addWidget(d->editStrip);
    if (!embedded) {
        d->saveBar = new QWidget;
        d->saveBar->setObjectName("viewerSaveBar");
        auto* sb = new QHBoxLayout(d->saveBar);
        sb->setContentsMargins(0, 0, 0, 0);
        sb->setSpacing(6);
        d->saveStatus = makeLabel("", 12, QFont::Medium, "2");
        d->saveStatus->setObjectName("viewerSaveStatus");
        sb->addWidget(d->saveStatus);
        sb->addSpacing(4);
        d->revertBtn = new Button("Revert", "undo", Button::Ghost, true);
        d->revertBtn->setObjectName("viewerRevert");
        d->saveAsBtn = new Button("Save as…", "copy", Button::Secondary, true);
        d->saveAsBtn->setObjectName("viewerSaveAs");
        d->saveAsBtn->setToolTip("Save the notes as they are now as a new sheet, and play and edit that one");
        d->saveBtn = new Button("Save", "save", Button::Primary, true);
        d->saveBtn->setObjectName("viewerSave");
        sb->addWidget(d->revertBtn);
        sb->addWidget(d->saveAsBtn);
        sb->addWidget(d->saveBtn);
        editRow->addWidget(d->saveBar, 0, Qt::AlignVCenter);
        connect(d->saveBtn, &QAbstractButton::clicked, this, [this] { save(); });
        connect(d->revertBtn, &QAbstractButton::clicked, this, [this] {
            if (!hasChangesSinceEditing()) return;
            if (!Library::confirm(this, d->usingDraft() ? "Discard changes" : "Revert changes",
                                  d->usingDraft() ? QStringLiteral("Discard the changes made since you started editing?")
                                                  : QStringLiteral("Put “%1” back as it was when you started editing?").arg(d->doc->name()),
                                  d->usingDraft() ? QStringLiteral("The sheet itself hasn't changed.")
                                                  : QStringLiteral("This is one step: Undo brings the changes back."),
                                  d->usingDraft() ? "Discard" : "Revert"))
                return;
            revert();
        });
        connect(d->saveAsBtn, &QAbstractButton::clicked, this, [this] {
            SheetMeta m;
            m.name = SheetStore::instance().uniqueName(d->doc->name().isEmpty() ? QStringLiteral("Untitled sheet") : d->doc->name() + QStringLiteral(" copy"));
            if (const SheetEntry* e = SheetStore::instance().find(d->doc->sheetId())) { m.author = e->author; m.tags = e->tags; m.description = e->description; }
            if (const auto meta = Library::askSheetMeta(this, m)) saveAs(*meta);
        });
        d->saveBar->setVisible(false);
    }
    d->viewEdit->setVisible(!embedded);
    d->editStrip->setVisible(false);

    auto* row = new ResponsiveRow(860, 0);
    auto* canvas = new QWidget;
    canvas->setObjectName("viewerCanvas");
    auto* cv = new QVBoxLayout(canvas);
    cv->setContentsMargins(0, 0, 0, 4);
    cv->setSpacing(0);
    d->activity = new ActivityTimeline(false);
    d->activity->setDocument(d->doc);
    cv->addWidget(d->activity);
    d->activity->setVisible(ViewerStyle::current().waveform);
    d->roll = new RollView(false);
    d->roll->setObjectName("rollView");
    d->roll->setDocument(d->doc);
    d->roll->setMinimumHeight(embedded ? 400 : 340);
    d->roll->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    d->activity->setRoll(d->roll);
    cv->addWidget(d->roll, 1);
    row->box()->addWidget(canvas, 1);
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, [this] { d->activity->setVisible(ViewerStyle::current().waveform); });

    auto* side = new SidePanel(!embedded);
    auto* sv = new QVBoxLayout(side->inner());
    sv->setContentsMargins(0, 0, 0, 0);
    sv->setSpacing(0);
    QWidget* tabStrip = embedded ? new Strip(Strip::Middle) : new QWidget;
    auto* ts = new QHBoxLayout(tabStrip);
    ts->setContentsMargins(6, 0, 6, 0);
    d->tabs = new TabBar({"Note", "Sections & marks", "Diagnostics"}, 0);
    d->tabs->setObjectName("viewerTabs");
    d->tabs->setAccessibleName("Side panel");
    d->tabs->setDense(true);
    d->tabs->setFill(true);
    connect(d->tabs, &TabBar::changed, this, &NoteWorkspace::showTab);
    ts->addWidget(d->tabs, 1);
    sv->addWidget(tabStrip);
    auto* panel = new QWidget;
    panel->setObjectName("noteSettingsPanel");
    auto* pv = new QVBoxLayout(panel);
    pv->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new FitScroll;
    scroll->setObjectName("noteSettingsScroll");
    auto* host = d->sideHost = new QWidget;
    auto* hostBox = new QVBoxLayout(host);
    hostBox->setContentsMargins(0, 0, 0, 0);
    hostBox->setSpacing(0);
    scroll->setWidget(host);
    pv->addWidget(scroll);
    auto makeTab = [&](QWidget** tab, QVBoxLayout** box) {
        *tab = new QWidget;
        *box = new QVBoxLayout(*tab);
        (*box)->setContentsMargins(0, 0, 0, 0);
        (*box)->setSpacing(0);
        hostBox->addWidget(*tab);
    };
    makeTab(&d->tabNote, &d->noteBox);
    makeTab(&d->tabMarks, &d->markBox);
    makeTab(&d->tabDiag, &d->diagBox);
    hostBox->addStretch(1);
    sv->addWidget(panel, 1);
    auto fitSide = [side, scroll](bool horizontal) {
        scroll->setMaximumHeight(horizontal ? QWIDGETSIZE_MAX : kStackedPanelMaxHeight);
        side->setBeside(horizontal);
    };
    fitSide(row->horizontal());
    connect(row, &ResponsiveRow::directionChanged, side, fitSide);
    row->box()->addWidget(side, 0);
    frame->body()->addWidget(row, 1);
    const QString sideKey = embedded ? QStringLiteral("viewer/sideEditor") : QStringLiteral("viewer/side");
    d->sideBtn->setChecked(Paths::settings().value(sideKey, true).toBool());
    side->setOpen(d->sideBtn->isChecked(), false);
    connect(d->sideBtn, &QAbstractButton::toggled, this, [side, sideKey](bool on) {
        Paths::settings().setValue(sideKey, on);
        side->setOpen(on, true);
    });

    auto* bottom = new Strip(Strip::Bottom);
    auto* bottomBox = new QVBoxLayout(bottom);
    bottomBox->setContentsMargins(10, 9, 10, 8);
    auto* transportRow = new ResponsiveRow(820, 10);
    transportRow->setObjectName("viewerTransport");
    bottomBox->addWidget(transportRow);
    frame->body()->addWidget(bottom);
    auto* transport = new ChipFlow;
    transport->setOneRowHint(true);
    transport->setSpacing(6, 6);
    if (!embedded) {
        d->play = new Button("Start", "play", Button::Primary, true);
        d->play->setObjectName("viewerPlay");
        connect(d->play, &QAbstractButton::clicked, this, [] {
            auto& a = Autoplayer::instance();
            if (a.inSession()) { a.stop(); return; }
            QString err;
            if (!a.start(&err)) notifyError(err);
        });
        d->pause = new Button("Pause", "pause", Button::Secondary, true);
        connect(d->pause, &QAbstractButton::clicked, this, [] {
            auto& a = Autoplayer::instance();
            if (a.active()) a.pause(); else a.resume();
        });
        auto* prev = new IconButton("skip-back", "Previous note", 30, 15);
        connect(prev, &QAbstractButton::clicked, this, [] { Autoplayer::instance().stepBack(); });
        auto* next = new IconButton("skip-forward", "Next note", 30, 15);
        connect(next, &QAbstractButton::clicked, this, [] {
            auto& a = Autoplayer::instance();
            a.seek(std::min(a.position() + 1, a.total() - 1));
        });
        transport->add(d->play);
        transport->add(d->pause);
        transport->add(prev);
        transport->add(next);
    }
    auto* clockBox = new QWidget;
    auto* ch = new QHBoxLayout(clockBox);
    ch->setContentsMargins(6, 0, 4, 4);
    ch->setSpacing(5);
    d->timeNow = makeLabel("0:00", 16, QFont::DemiBold);
    d->timeNow->setObjectName("viewerTime");
    d->timeAll = makeLabel("", 12, QFont::Normal, "3");
    d->timeAll->setContentsMargins(0, 0, 0, 2);
    ch->addWidget(d->timeNow, 0, Qt::AlignBottom);
    ch->addWidget(d->timeAll, 0, Qt::AlignBottom);
    clockBox->setMinimumHeight(30);
    transport->add(clockBox);
    d->position = makeLabel("", 12, QFont::Medium, "2");
    d->position->setObjectName("viewerPosition");
    d->position->setMinimumHeight(30);
    transport->add(d->position);
    transportRow->box()->addWidget(transport, 1);
    auto* look = new ChipFlow;
    look->setOneRowHint(true);
    look->setSpacing(4, 6);
    d->delays = new Button("Delays", "activity", Button::Ghost, true);
    d->delays->setCheckable(true);
    d->delays->setChecked(true);
    d->delays->setToolTip("Show how long each note waits below the notes: the taller, the longer. Long waits stand out in color");
    look->add(d->delays);
    d->keyboardBtn = new Button("Piano", "piano", Button::Ghost, true);
    d->keyboardBtn->setObjectName("viewerKeyboard");
    d->keyboardBtn->setCheckable(true);
    d->keyboardBtn->setChecked(Paths::settings().value(d->keyboardKey(), false).toBool());
    d->keyboardBtn->setToolTip("A piano along the side of the notes: a key for each row, lit as it sounds. Which side, its width and "
                               "labels: Settings › Visual Viewer › Visual Viewer piano");
    look->add(d->keyboardBtn);
    if (!embedded) {
        d->follow = new Button("Follow", "playhead", Button::Ghost, true);
        d->follow->setCheckable(true);
        d->follow->setChecked(true);
        d->follow->setToolTip("Keep the next note in view while playing");
        look->add(d->follow);
    }
    auto* zoomOut = new IconButton("minus", "Zoom out  (−, or Ctrl+wheel)", 28, 14);
    auto* zoomIn = new IconButton("plus", "Zoom in  (+, or Ctrl+wheel)", 28, 14);
    auto* fit = new IconButton("fit", "Fit the whole sheet", 30, 16);
    d->zoom = new Slider(0, 100, zoomStep(d->roll->zoom()), 100);
    d->zoom->setObjectName("viewerZoom");
    d->zoom->setAccessibleName("Zoom");
    d->zoom->setFixedWidth(120);
    auto* zoomBox = new QWidget;
    auto* zh = new QHBoxLayout(zoomBox);
    zh->setContentsMargins(6, 0, 0, 0);
    zh->setSpacing(2);
    for (QWidget* w : std::initializer_list<QWidget*>{zoomOut, d->zoom, zoomIn, fit}) zh->addWidget(w);
    look->add(zoomBox);
    transportRow->box()->addWidget(look, 0);
    connect(d->zoom, &Slider::valueChanged, this, [this](int v) { d->roll->setZoom(zoomAt(v)); });
    connect(d->roll, &RollView::zoomChanged, this, [this](double px) { d->zoom->setValue(zoomStep(px), false); });

    auto applyKeyboard = [this] { d->roll->setKeyboard(d->keyboardBtn->isChecked()); };
    applyKeyboard();
    connect(d->keyboardBtn, &QAbstractButton::toggled, this, [this, applyKeyboard](bool on) {
        Paths::settings().setValue(d->keyboardKey(), on);
        applyKeyboard();
    });
    connect(&Bus::instance(), &Bus::viewerStyleChanged, this, [this, applyKeyboard] {
        const QSignalBlocker b(d->keyboardBtn);
        d->keyboardBtn->setChecked(Paths::settings().value(d->keyboardKey(), false).toBool());
        applyKeyboard();
    });

    connect(zoomIn, &QAbstractButton::clicked, d->roll, [this] { d->roll->zoomBy(1.25); });
    connect(zoomOut, &QAbstractButton::clicked, d->roll, [this] { d->roll->zoomBy(0.8); });
    connect(fit, &QAbstractButton::clicked, d->roll, &RollView::fit);
    if (d->follow) connect(d->follow, &QAbstractButton::toggled, d->roll, &RollView::setFollow);
    connect(d->delays, &QAbstractButton::toggled, d->roll, &RollView::setShowDelays);
    connect(d->roll, &RollView::jumpRequested, this, [this](int i) {
        if (!d->roll->playbackShown()) {
            notifyInfo(d->doc->dirty() ? QStringLiteral("Save your changes to play from here") : QStringLiteral("Load this sheet in the Autoplayer to play it"));
            return;
        }
        Autoplayer::instance().seek(i);
    });
    connect(d->roll, &RollView::selectionChanged, this, [this] {
        d->editGroup.clear();
        d->rebuildNote.start();
    });
    connect(d->roll, &RollView::editBlocked, this, [] { notifyInfo("Turn on Edit (top of the page) to move notes", "pen"); });
    connect(d->roll, &RollView::contextMenuRequested, this, [this](int i, const QPoint& g) { d->noteMenu(i, g); });
    connect(d->roll, &RollView::moveRequested, this, [this](int ms, int semis) { moveSelection(ms, semis); });
    connect(d->roll, &RollView::reorderRequested, this, [this](int before) { moveNotesBefore(before); });
    connect(d->roll, &RollView::resizeRequested, this, [this](int i, int ms) { setSelectionLength(i, ms); });
    connect(d->roll, &RollView::deleteRequested, this, [this] { deleteSelection(); });
    connect(d->roll, &RollView::toolUsed, this, [this](RollView::Tool tool, int, const QPointF& at) {
        if (tool == RollView::Tool::Add) insertNoteAtCursor(&at);
        else if (tool == RollView::Tool::Cut) cutSelection();
        else if (tool == RollView::Tool::Delete) deleteSelection();
    });
    connect(d->roll, &RollView::toolChanged, this, [this] { d->showTool(); });
    connect(d->roll, &RollView::insertRequested, this, [this] {
        const auto text = Library::askText(this, "Insert notes", "Notes, e.g. a  [tu]  {asd}", {}, "Insert");
        if (text && !text->trimmed().isEmpty()) insertNotes(*text);
    });
    connect(d->roll, &RollView::labelClicked, this, [this](int first, int last) {
        QSet<int> sel;
        for (int i = first; i <= last; ++i) sel.insert(i);
        d->roll->setSelection(sel, first);
    });
    connect(d->search, &QLineEdit::textChanged, this, [this](const QString& q) {
        const QString query = q.trimmed();
        QSet<int> hits;
        int first = -1;
        if (!query.isEmpty())
            for (const auto& n : d->plan().notes)
                if (n.display.contains(query) || n.id.startsWith(query)) { hits.insert(n.index); if (first < 0) first = n.index; }
        d->searchCount->setText(query.isEmpty() ? QString() : hits.isEmpty() ? QStringLiteral("No matches")
                                                         : QStringLiteral("%1 match%2").arg(hits.size()).arg(hits.size() == 1 ? "" : "es"));
        d->searchCount->setVisible(!query.isEmpty());
        if (!query.isEmpty()) d->roll->setSelection(hits, first);
    });
    connect(d->search, &QLineEdit::returnPressed, this, [this] {
        const QSet<int> sel = d->roll->selection();
        if (sel.isEmpty()) return;
        QList<int> sorted = sortedSelection(sel);
        auto it = std::upper_bound(sorted.begin(), sorted.end(), d->roll->primary());
        d->roll->setSelection(sel, it == sorted.end() ? sorted.first() : *it);
    });
    auto shortcut = [this](const QKeySequence& k, std::function<void()> fn) {
        auto* s = new QShortcut(k, this);
        s->setContext(Qt::WidgetWithChildrenShortcut);
        connect(s, &QShortcut::activated, this, fn);
    };
    auto& keys = AppShortcuts::instance();
    auto own = [this, &keys](const char* id, std::function<void()> fn) {
        return keys.bind(QString::fromLatin1(id), this, Qt::WidgetWithChildrenShortcut, std::move(fn));
    };
    own("viewer.undo", [this] { undo(); });
    own("viewer.redo", [this] { redo(); });
    own("viewer.redoAlt", [this] { redo(); });
    shortcut(QKeySequence::Copy, [this] { if (!d->search->hasFocus()) copySettings(); });
    shortcut(QKeySequence::Paste, [this] {
        if (d->search->hasFocus()) return;
        if (d->pasteIsNotes) pasteNotes(); else pasteSettings();
    });
    shortcut(QKeySequence::Cut, [this] { if (!d->search->hasFocus() && d->editing) cutSelection(); });
    own("viewer.edit", [this] { setEditing(!d->editing); });
    own("viewer.earlier", [this] { if (d->editing) shiftSelection(-1); });
    own("viewer.later", [this] { if (d->editing) shiftSelection(1); });
    own("viewer.duplicate", [this] { if (d->editing) duplicateSelection(); });
    own("viewer.chord", [this] { if (d->editing) combineSelection(false); });
    {
        auto* insertHere = own("viewer.insert", [this] {
            QWidget* f = window()->focusWidget();
            if (qobject_cast<QLineEdit*>(f) || qobject_cast<QAbstractSpinBox*>(f) || qobject_cast<QPlainTextEdit*>(f) || qobject_cast<QTextEdit*>(f)) return;
            insertNoteAtCursor();
        });
        insertHere->setAutoRepeat(false);
    }
    connect(&d->undo, &QUndoStack::canUndoChanged, d->undoBtn, &QWidget::setEnabled);
    connect(&d->undo, &QUndoStack::canRedoChanged, d->redoBtn, &QWidget::setEnabled);
    d->undoBtn->setEnabled(false);
    d->redoBtn->setEnabled(false);
    d->undo.setUndoLimit(200);

    d->rebuildNote.setSingleShot(true);
    d->rebuildNote.setInterval(0);
    connect(&d->rebuildNote, &QTimer::timeout, this, [this] { d->buildNote(); });
    d->rebuildMarks.setSingleShot(true);
    d->rebuildMarks.setInterval(0);
    connect(&d->rebuildMarks, &QTimer::timeout, this, [this] {
        d->diagStale = true;
        if (!isVisible()) return;
        if (d->tabs->index() == 1) d->buildMarks();
        else if (d->tabs->index() == 2) d->buildDiagnostics();
    });
    d->bindDocument(nullptr);
    connect(d->live, &SheetDocument::reloaded, this, [this] {
        if (!d->usingDraft()) return;
        if (!d->draft->dirty() && d->draft->sheetId() != d->live->sheetId()) {
            d->draft->load();
            d->editStart = d->draft->state();
        }
        d->refreshSaveBar();
    });
    connect(&Preferences::instance(), &Preferences::changed, this, [this] { d->refreshSaveBar(); });
    connect(&ap, &Autoplayer::modeChanged, this, [this](Autoplayer::Mode m) {
        d->mode->setIndex(Preferences::modeIndex(m), false);
        d->editGroup.clear();
        d->refreshEditing();
        d->rebuildNote.start();
        d->refreshTransport();
    });
    connect(&ap, &Autoplayer::stateChanged, this, [this] { d->refreshTransport(); });
    Pacer::onNotes(this, [this] { if (isVisible()) d->refreshTransport(); });
    connect(&ap, &Autoplayer::loopChanged, this, [this] { d->rebuildMarks.start(); });
    d->builtLevel = int(Preferences::instance().detailLevel());
    connect(&Preferences::instance(), &Preferences::changed, this, [this] {
        const int level = int(Preferences::instance().detailLevel());
        if (level == d->builtLevel) return;
        d->builtLevel = level;
        d->rebuildNote.start();
        d->rebuildMarks.start();
    });
    showTab(0);
    d->refreshEditing();
    d->buildNote();
    d->refreshTransport();
}

NoteWorkspace::~NoteWorkspace() = default;
RollView* NoteWorkspace::roll() const { return d->roll; }
SheetDocument* NoteWorkspace::document() const { return d->doc; }
bool NoteWorkspace::editing() const { return d->editing; }

void NoteWorkspace::setEditing(bool on) {
    if (d->embedded) on = true;
    if (on) {
        QString why;
        if (!d->live->editable(&why)) {
            if (!d->embedded) notifyInfo(why);
            d->viewEdit->setIndex(0, false);
            return;
        }
    }
    if (on == d->editing) { d->refreshEditing(); return; }
    if (!on && hasUnsavedChanges()) {
        int answer = 2;
        if (askLeave) answer = askLeave();
        else {
            QMessageBox box(QMessageBox::Question, "Unsaved changes", QStringLiteral("Save your changes to “%1”?").arg(d->doc->name()),
                            QMessageBox::NoButton, window());
            box.setInformativeText("They're only in the Visual Viewer's working copy until you save them.");
            QPushButton* saveButton = box.addButton("Save", QMessageBox::AcceptRole);
            QPushButton* discardButton = box.addButton("Discard", QMessageBox::DestructiveRole);
            box.addButton("Keep editing", QMessageBox::RejectRole);
            box.setDefaultButton(saveButton);
            applyNativeTitleBar(&box);
            box.exec();
            answer = box.clickedButton() == saveButton ? 0 : box.clickedButton() == discardButton ? 1 : 2;
        }
        if (answer == 2 || (answer == 0 && !save())) { d->viewEdit->setIndex(1, false); return; }
        if (answer == 1) d->draft->load();
    }
    d->editing = on;
    d->editGroup.clear();
    if (d->pitchBtn) d->pitchBtn->resetMoved();
    if (!d->embedded) {
        if (on) {
            if (!Preferences::instance().autoSave()) {
                if (!d->draft) d->draft = new SheetDocument(this);
                else d->draft->load();
                d->bindDocument(d->draft);
            }
            d->editStart = d->doc->state();
        } else {
            d->bindDocument(d->live);
            Recovery::instance().drop(QStringLiteral("viewer"));
        }
    }
    d->refreshEditing();
    d->rebuildNote.start();
}

bool NoteWorkspace::hasUnsavedChanges() const { return d->editing && !d->embedded && d->usingDraft() && d->draft->dirty(); }

bool NoteWorkspace::hasChangesSinceEditing() const {
    if (!d->editing || d->embedded) return false;
    return d->usingDraft() ? d->draft->dirty() : !sameState(d->doc->state(), d->editStart);
}

bool NoteWorkspace::save() {
    if (d->embedded || !d->editing) return false;
    if (!d->usingDraft()) {
        d->refreshSaveBar();
        return true;
    }
    if (!d->draft->dirty()) return true;
    QString err;
    if (!d->draft->save(&err)) { notifyError(err); return false; }
    d->editStart = d->draft->state();
    Recovery::instance().drop(QStringLiteral("viewer"));
    toast(QStringLiteral("Saved “%1”").arg(d->draft->name()), "save");
    d->refreshSaveBar();
    return true;
}

QString NoteWorkspace::saveAs(const SheetMeta& meta) {
    if (d->embedded) return {};
    std::unique_ptr<SheetDocument> copy;
    SheetDocument* source = d->usingDraft() ? d->draft : nullptr;
    if (!source) {
        copy = std::make_unique<SheetDocument>();
        source = copy.get();
    }
    if (source->plan().notes.isEmpty()) { notifyInfo("Add some notes first"); return {}; }
    QString err;
    const QString id = source->saveAs(meta, &err);
    if (id.isEmpty()) { notifyError(err.isEmpty() ? QStringLiteral("Couldn't save the sheet") : err); return {}; }
    Recovery::instance().drop(QStringLiteral("viewer"));
    const SheetEntry* e = SheetStore::instance().find(id);
    const QString name = e ? e->name : meta.name;
    if (Library::loadIntoAutoplayer(id, this, false)) {
        if (d->usingDraft()) d->draft->load();
        d->editStart = d->doc->state();
    }
    d->refreshSaveBar();
    toast(QStringLiteral("Saved as “%1”").arg(name), "copy");
    return id;
}

bool NoteWorkspace::revert() {
    if (!hasChangesSinceEditing()) return false;
    if (d->usingDraft()) {
        d->draft->load();
        d->editStart = d->draft->state();
        Recovery::instance().drop(QStringLiteral("viewer"));
        d->refreshSaveBar();
        toast("Changes discarded", "undo");
        return true;
    }
    if (!d->commit(d->editStart, "revert")) return false;
    toast("Back to how it was when you started editing", "undo");
    return true;
}

void NoteWorkspace::Impl::bindDocument(SheetDocument* next) {
    if (next && next == doc && !docConns.isEmpty()) return;
    if (next) {
        const QSet<int> sel = roll->selection();
        const int primary = roll->primary();
        doc = next;
        activity->setDocument(doc);
        roll->setDocument(doc);
        QSet<int> keep;
        for (int i : sel) if (i < int(doc->plan().notes.size())) keep.insert(i);
        if (!keep.isEmpty()) roll->setSelection(keep, keep.contains(primary) ? primary : *keep.begin(), false);
    }
    for (const auto& c : docConns) QObject::disconnect(c);
    docConns.clear();
    docConns << QObject::connect(doc, &SheetDocument::changed, q, [this] {
        diagStale = true;
        refreshInfo();
        rebuildMarks.start();
        refreshTransport();
        refreshSaveBar();
        if (usingDraft() && draft->dirty() && !draft->sheetId().isEmpty())
            Recovery::instance().stash({QStringLiteral("viewer"), draft->sheetId(), draft->name(), draft->state().text,
                                        SheetStore::instance().find(draft->sheetId()) ? SheetStore::instance().find(draft->sheetId())->text : QString(),
                                        QStringLiteral("the Visual Viewer"), QDateTime::currentDateTime()});
    });
    docConns << QObject::connect(doc, &SheetDocument::reloaded, q, [this] {
        undo.clear();
        diagStale = true;
        search->clear();
        rebuildNote.start();
        rebuildMarks.start();
        refreshSaveBar();
    });
    docConns << QObject::connect(doc, &SheetDocument::dirtyChanged, q, [this] { refreshSaveBar(); });
    undo.clear();
    rebuildNote.start();
    rebuildMarks.start();
    if (next) { refreshInfo(); refreshTransport(); }
}

void NoteWorkspace::Impl::refreshSaveBar() {
    if (!saveBar) return;
    const bool show = editing && !embedded;
    saveBar->setVisible(show);
    if (!show) return;
    const bool working = usingDraft();
    const bool changed = q->hasChangesSinceEditing();
    saveStatus->setText(working ? (changed ? QStringLiteral("Unsaved changes") : QStringLiteral("No unsaved changes"))
                                : (changed ? QStringLiteral("All changes saved") : QStringLiteral("Auto-save on")));
    saveStatus->setProperty("tone", working && changed ? "1" : "3");
    saveStatus->style()->unpolish(saveStatus);
    saveStatus->style()->polish(saveStatus);
    saveBtn->setEnabled(working && changed);
    saveBtn->setText(working ? QStringLiteral("Save") : QStringLiteral("Saved"));
    saveBtn->setToolTip(working ? QStringLiteral("Save the changes into “%1”  (Ctrl+S)").arg(doc->name())
                                : QStringLiteral("Auto-save is on (Settings → Sheet Editing): every change is already saved"));
    revertBtn->setText(working ? QStringLiteral("Discard") : QStringLiteral("Revert"));
    revertBtn->setToolTip(working ? QStringLiteral("Drop the changes made since you started editing")
                                  : QStringLiteral("Put the sheet back as it was when you started editing"));
    revertBtn->setEnabled(changed);
    saveAsBtn->setEnabled(!doc->plan().notes.isEmpty());
}

void NoteWorkspace::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    d->refreshTransport();
}

void NoteWorkspace::refresh() {
    d->buildNote();
    d->buildMarks();
    d->buildDiagnostics();
    d->refreshTransport();
}

void NoteWorkspace::selectNotes(const QSet<int>& notes, int primary) { d->roll->setSelection(notes, primary); }

void NoteWorkspace::showTab(int tab) {
    tab = std::clamp(tab, 0, 2);
    d->tabs->setIndex(tab, false);
    d->tabNote->setVisible(tab == 0);
    d->tabMarks->setVisible(tab == 1);
    d->tabDiag->setVisible(tab == 2);
    if (tab == 1) d->buildMarks();
    if (tab == 2) d->buildDiagnostics();
}

int NoteWorkspace::currentTab() const { return d->tabs->index(); }
QString NoteWorkspace::assignedDelays() const { return d->profile().id; }
QStringList NoteWorkspace::diagnostics() const {
    if (d->diagStale) d->buildDiagnostics();
    return d->findings;
}

void NoteWorkspace::Impl::refreshTransport() {
    auto& ap = Autoplayer::instance();
    if (play) {
        play->setText(ap.inSession() ? "Stop" : ap.automatic() ? "Play" : "Start");
        play->setIconName(ap.inSession() ? "stop" : "play");
        pause->setEnabled(ap.inSession());
        pause->setText(ap.paused() ? "Resume" : "Pause");
    }
    const auto& pl = plan();
    if (roll->playbackShown()) {
        const int pos = std::min(ap.position(), ap.total());
        const qint64 at = pos < pl.notes.size() ? pl.notes[pos].startMs : pl.totalMs;
        position->setText(ap.total() ? QStringLiteral("Note %1 of %2").arg(std::min(pos + 1, ap.total())).arg(ap.total()) : QStringLiteral("No sheet loaded"));
        timeNow->setText(clock(at).section('.', 0, 0));
        timeAll->setText(QStringLiteral("of %1").arg(clock(pl.totalMs).section('.', 0, 0)));
    } else {
        position->setText(pl.notes.isEmpty() ? QStringLiteral("No notes") : QStringLiteral("%1 notes").arg(pl.notes.size()));
        timeNow->setText(clock(pl.totalMs).section('.', 0, 0));
        timeAll->clear();
    }
    if (timingInfo) timingInfo->setText(pl.original ? QStringLiteral("Original timing (Note Configuration off)")
                        : pl.sourceTiming ? (doc->state().timing.contains("humanized") ? QStringLiteral("Timing from Smart Humanization") : QStringLiteral("Timing from the MIDI file"))
                                          : QStringLiteral("Timing from the Automatic Configuration"));
}

void NoteWorkspace::Impl::noteMenu(int i, const QPoint& g) {
    Menu m(q);
    const QSet<int> sel = roll->selection();
    auto sub = [&](const QString& title, const QString& icon) {
        auto* menu = new Menu(&m);
        menu->setTitle(title);
        menu->setIcon(Icons::icon(icon, Theme::p().text2));
        return menu;
    };
    if (i >= 0) {
        m.add(QStringLiteral("Play from note %1").arg(i + 1), "play", roll->playbackShown() ? "Click" : QString(), [this, i] {
            if (roll->playbackShown()) Autoplayer::instance().seek(i);
            else notifyInfo("Save your changes (or load this sheet in the Autoplayer) to play from here");
        });
        auto* select = sub("Select", "check");
        select->add("Only this note", {}, {}, [this, i] { roll->setSelection({i}, i); });
        select->add("The whole line", {}, {}, [this, i] { q->selectLine(i); });
        QStringList displays;
        for (const auto& n : plan().notes) displays << n.display;
        for (const Timing::Pattern& p : Timing::findPatterns(displays)) {
            bool inside = false;
            for (int s0 : p.starts) inside |= i >= s0 && i < s0 + p.notes.size();
            if (!inside) continue;
            select->add(QStringLiteral("Every “%1” (×%2)").arg(p.notes.join(' ').left(24)).arg(p.starts.size()), {}, {}, [this, i] { q->selectPhrase(i); });
            break;
        }
        const QString group = profile().notes.value(plan().notes.value(i).id).group;
        if (!group.isEmpty()) select->add(QStringLiteral("Group “%1”").arg(group.left(24)), {}, {}, [this, i] { q->selectGroupOf(i); });
        select->add("All", {}, "Ctrl+A", [this] { roll->selectAll(); });
        m.addMenu(select);
        auto* mark = sub("Bookmark and loop", "flag");
        mark->add("Bookmark this note", {}, {}, [this] { q->addBookmark(); });
        if (roll->playbackShown()) {
            mark->add("Loop from here", {}, {}, [i] { Autoplayer::instance().setLoopStart(i); });
            mark->add("Loop up to here", {}, {}, [i] { Autoplayer::instance().setLoopEnd(i); });
            if (sel.size() > 1) mark->add("Loop the selection", {}, {}, [this] { q->loopSelection(); });
        }
        m.addMenu(mark);
        m.addSeparator();
        if (!editing) {
            m.add("Edit this note…", "pen", AppShortcuts::instance().hint("viewer.edit"), [this, i] {
                q->setEditing(true);
                if (editing) roll->setSelection(roll->selection().contains(i) ? roll->selection() : QSet<int>{i}, i);
            });
            m.exec(g);
            return;
        }
        const QList<int> sorted = sortedSelection(sel);
        const bool together = sel.size() == 1 || (sel.size() > 1 && sorted.last() - sorted.first() + 1 == sorted.size());
        auto* note = sub(sel.size() > 1 ? QStringLiteral("Notes") : QStringLiteral("Note"), "pen");
        if (sel.size() == 1) note->add("Change…", "pen", {}, [this, i] {
            const auto text = Library::askText(q, "Change note", "Notation, e.g. a  [tu]  {asd}",
                                               doc->state().text.mid(doc->sheet().events[i].start, doc->sheet().events[i].length), "Change");
            if (text) q->replaceNote(*text);
        });
        note->add("Insert after…", "plus", "Insert", [this] {
            const auto text = Library::askText(q, "Insert notes", "Notes, e.g. a  [tu]  {asd}", {}, "Insert");
            if (text && !text->trimmed().isEmpty()) q->insertNotes(*text);
        });
        {
            const QPointF at = roll->mapFromGlobal(g);
            note->add("Insert a note here", "plus", AppShortcuts::instance().hint("viewer.insert"), [this, at] { q->insertNoteAtCursor(&at); });
        }
        if (together) {
            note->add("Duplicate", "copy", AppShortcuts::instance().hint("viewer.duplicate"), [this] { q->duplicateSelection(); });
            note->addSeparator();
            note->add("Move earlier", "chevron-left", AppShortcuts::instance().hint("viewer.earlier"), [this] { q->shiftSelection(-1); });
            note->add("Move later", "chevron-right", AppShortcuts::instance().hint("viewer.later"), [this] { q->shiftSelection(1); });
        }
        m.addMenu(note);
        auto* pitch = sub("Pitch", "sound");
        pitch->add("Up a semitone", "arrow-up", "Up", [this] { q->transposeSelection(1); });
        pitch->add("Down a semitone", "arrow-down", "Down", [this] { q->transposeSelection(-1); });
        pitch->add("Up an octave", "arrow-up", "Shift+Up", [this] { q->transposeSelection(12); });
        pitch->add("Down an octave", "arrow-down", "Shift+Down", [this] { q->transposeSelection(-12); });
        m.addMenu(pitch);
        auto* shape = sub("Chords and runs", "layers");
        if (sel.size() > 1) {
            QAction* chord = shape->add("Make a chord  [ ]", {}, AppShortcuts::instance().hint("viewer.chord"), [this] { q->combineSelection(false); });
            QAction* run = shape->add("Make a run  { }", {}, {}, [this] { q->combineSelection(true); });
            chord->setEnabled(together);
            run->setEnabled(together);
            if (!together) {
                chord->setToolTip("Only notes next to each other can be combined");
                run->setToolTip("Only notes next to each other can be combined");
            }
        }
        const Notation::Event& ev = doc->sheet().events.value(i);
        int keys = 0;
        for (const auto& st : ev.steps) keys += int(st.keys.size());
        if (sel.size() == 1 && keys > 1) {
            shape->add(ev.run ? "Split the run" : "Split the chord", {}, {}, [this] { q->splitNote(); });
            shape->add(ev.run ? "Turn into a chord  [ ]" : "Turn into a run  { }", {}, {}, [this, run = ev.run] { q->convertNote(!run); });
        }
        if (sel.size() == 1) {
            const int total = int(plan().notes.size());
            if (i + 1 < total)
                shape->add("Join with the next note", {}, {}, [this, i, run = ev.run] {
                    roll->setSelection({i, i + 1}, i);
                    q->combineSelection(run);
                });
            if (i > 0)
                shape->add("Join with the previous note", {}, {}, [this, i, run = ev.run] {
                    roll->setSelection({i - 1, i}, i - 1);
                    q->combineSelection(run);
                });
            if (!ev.run && keys > 1) {
                auto* out = new Menu(shape);
                out->setTitle("Remove a key");
                const QString written = doc->state().text.mid(ev.start, ev.length);
                for (QChar c : written) {
                    if (!Notation::isNote(c)) continue;
                    QString rest;
                    for (QChar k : written) if (Notation::isNote(k) && k != c) rest += k;
                    out->add(QStringLiteral("%1  (%2)").arg(c).arg(Notation::noteName(Notation::pitchOf(c))), {}, {}, [this, rest] {
                        q->replaceNote(rest.size() > 1 ? QStringLiteral("[") + rest + QStringLiteral("]") : rest);
                    });
                }
                shape->addMenu(out);
            }
        }
        if (!shape->isEmpty()) m.addMenu(shape);
        auto* human = sub("Configuration", "sparkle");
        human->add(sel.size() > 1 ? "Customize for these notes…" : "Customize for this note…", {}, {}, [this] {
            q->showTab(0);
            moreOpen = true;
            rebuildNote.start();
        });
        auto* speed = new Menu(human);
        speed->setTitle("Speed");
        for (int pct : {50, 75, 125, 150, 200})
            speed->add(QStringLiteral("%1%").arg(pct), {}, {}, [this, pct] { q->setSelectionSpeed(pct); });
        speed->add("Back to 100%", "undo", {}, [this] { q->setSelectionSpeed(100); });
        speed->addSeparator();
        speed->add("Exact speed…", "pen", {}, [this] {
            const auto v = Library::askText(q, "Note speed", "Speed in % (100 = as the rest, 200 = twice as fast)", "100", "Set");
            bool ok = false;
            const int pct = v ? v->trimmed().remove('%').toInt(&ok) : 0;
            if (v && (!ok || pct < 10 || pct > 1000)) { notifyError("Enter a speed from 10 to 1000%"); return; }
            if (v) q->setSelectionSpeed(pct);
        });
        if (sel.size() > 1) speed->add("Speed curve…", "activity", {}, [this] { askSpeedCurve(); });
        human->addMenu(speed);
        auto* loud = new Menu(human);
        loud->setTitle("Velocity");
        for (const auto& [name, v] : {std::pair{"Soft (40)", 40}, std::pair{"Medium (72)", 72}, std::pair{"Strong (100)", 100}, std::pair{"Hardest (127)", 127}})
            loud->add(QString::fromUtf8(name), {}, {}, [this, v = v] { q->setSelectionVelocity(v); });
        loud->add("Back to default", "undo", {}, [this] { q->setSelectionVelocity(0); });
        loud->addSeparator();
        loud->add("Exact velocity…", "pen", {}, [this] {
            const auto v = Library::askText(q, "Note velocity", "Velocity from 1 (softest) to 127 (hardest)", "100", "Set");
            bool ok = false;
            const int vel = v ? v->trimmed().toInt(&ok) : 0;
            if (v && (!ok || vel < 1 || vel > 127)) { notifyError("Enter a velocity from 1 to 127"); return; }
            if (v) q->setSelectionVelocity(vel);
        });
        if (sel.size() > 1) loud->add("Velocity curve…", "activity", {}, [this] { askVelocityCurve(); });
        human->addMenu(loud);
        if (sel.size() > 1) {
            auto* closer = new Menu(human);
            closer->setTitle("Closer together");
            for (int pct : {75, 50, 25})
                closer->add(QStringLiteral("Gaps at %1%").arg(pct), {}, {}, [this, pct] { q->closerTogether(pct); });
            closer->add("Custom…", "pen", {}, [this] {
                const auto v = Library::askText(q, "Closer together", "The gaps between them, in % of now (50 = half)", "50", "Apply");
                bool ok = false;
                const int pct = v ? v->trimmed().remove('%').toInt(&ok) : 0;
                if (v && (!ok || pct < 5 || pct > 400)) { notifyError("Enter a percentage from 5 to 400"); return; }
                if (v) q->closerTogether(pct);
            });
            human->addMenu(closer);
        }
        human->addSeparator();
        human->add("Copy settings", {}, "Ctrl+C", [this] { q->copySettings(); });
        QAction* paste = human->add("Paste settings", {}, "Ctrl+V", [this] { q->pasteSettings(); });
        paste->setEnabled(hasClipboard);
        human->add("Group…", {}, {}, [this] {
            const auto name = Library::askText(q, "Group notes", "Group name", "Group", "Group");
            if (name && !name->trimmed().isEmpty()) q->groupSelection(*name);
        });
        human->addSeparator();
        human->add("Back to Note Configuration", "undo", {}, [this] { q->resetSelection(); });
        m.addMenu(human);
        auto* section = sub(sel.size() > 1 ? "Section" : "Label", "tag");
        for (const QString& kind : NoteLabel::kinds())
            section->add(kind, {}, {}, [this, kind] { q->setLabel(kind, kind); });
        section->addSeparator();
        section->add("Custom label…", "pen", {}, [this] {
            const auto text = Library::askText(q, "Label", "Label", {}, "Label");
            if (text) q->setLabel(*text);
        });
        m.addMenu(section);
        m.addSeparator();
        m.add(sel.size() > 1 ? QStringLiteral("Delete %1 notes").arg(sel.size()) : QStringLiteral("Delete"), "trash", "Del",
              [this] { q->deleteSelection(); }, true);
        m.add("Done editing", "check", AppShortcuts::instance().hint("viewer.edit"), [this] { q->setEditing(false); });
        m.exec(g);
        return;
    }
    m.add("Select all", "check", "Ctrl+A", [this] { roll->selectAll(); });
    if (!editing) m.add("Edit notes", "pen", AppShortcuts::instance().hint("viewer.edit"), [this] { q->setEditing(true); });
    else {
        const QPointF at = roll->mapFromGlobal(g);
        if (roll->spotAt(at, nullptr, nullptr)) m.add("Insert a note here", "plus", AppShortcuts::instance().hint("viewer.insert"), [this, at] { q->insertNoteAtCursor(&at); });
        m.add("Done editing", "check", AppShortcuts::instance().hint("viewer.edit"), [this] { q->setEditing(false); });
    }
    m.exec(g);
}

void NoteWorkspace::Impl::askSpeedCurve() {
    QDialog dlg(q->window());
    dlg.setWindowTitle("Speed curve");
    auto* v = new QVBoxLayout(&dlg);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    v->addWidget(makeLabel("Speed curve", 16, QFont::DemiBold));
    v->addWidget(makeLabel("The selected notes go from one speed to another, speeding up, or slowing down to the end.",
                           12, QFont::Normal, "3", true));
    auto spin = [](int value) {
        auto* s = new QSpinBox;
        s->setRange(10, 1000);
        s->setSuffix("%");
        s->setValue(value);
        s->setFixedWidth(96);
        return s;
    };
    auto* from = spin(100);
    from->setObjectName("curveFrom");
    auto* to = spin(150);
    to->setObjectName("curveTo");
    auto* shape = new Dropdown(NoteWorkspace::curveShapes(), NoteWorkspace::curveShapes().first(), "activity");
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    grid->addWidget(makeLabel("First note", 12, QFont::Medium, "2"), 0, 0);
    grid->addWidget(from, 0, 1);
    grid->addWidget(makeLabel("Last note", 12, QFont::Medium, "2"), 1, 0);
    grid->addWidget(to, 1, 1);
    grid->addWidget(makeLabel("Shape", 12, QFont::Medium, "2"), 2, 0);
    grid->addWidget(shape, 2, 1);
    v->addLayout(grid);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* cancel = new Button("Cancel", {}, Button::Ghost);
    auto* apply = new Button("Apply", "check", Button::Primary);
    QObject::connect(cancel, &QAbstractButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(apply, &QAbstractButton::clicked, &dlg, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(apply);
    v->addLayout(buttons);
    applyNativeTitleBar(&dlg);
    if (dlg.exec() == QDialog::Accepted) q->speedCurve(from->value(), to->value(), std::max(0, shape->currentIndex()));
}

void NoteWorkspace::Impl::askVelocityCurve() {
    QDialog dlg(q->window());
    dlg.setWindowTitle("Velocity curve");
    auto* v = new QVBoxLayout(&dlg);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(10);
    v->addWidget(makeLabel("Velocity curve", 16, QFont::DemiBold));
    v->addWidget(makeLabel("How hard the selected notes play on a MIDI output, from the first to the last: a crescendo, a fade, or a "
                           "curve you draw. Each note keeps its velocity through later edits.", 12, QFont::Normal, "3", true));
    auto spin = [](int value) {
        auto* s = new QSpinBox;
        s->setRange(1, 127);
        s->setValue(value);
        s->setFixedWidth(96);
        return s;
    };
    auto* from = spin(50);
    from->setObjectName("velocityCurveFrom");
    auto* to = spin(110);
    to->setObjectName("velocityCurveTo");
    auto* shape = new Dropdown(NoteWorkspace::velocityShapes(), NoteWorkspace::velocityShapes().first(), "activity");
    shape->setObjectName("velocityCurveShape");
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(8);
    auto* fromLabel = makeLabel("First note", 12, QFont::Medium, "2");
    auto* toLabel = makeLabel("Last note", 12, QFont::Medium, "2");
    grid->addWidget(makeLabel("Shape", 12, QFont::Medium, "2"), 0, 0);
    grid->addWidget(shape, 0, 1);
    grid->addWidget(fromLabel, 1, 0);
    grid->addWidget(from, 1, 1);
    grid->addWidget(toLabel, 2, 0);
    grid->addWidget(to, 2, 1);
    v->addLayout(grid);
    auto* drawn = new VelocityCurve(true);
    drawn->setObjectName("velocityCurveDrawn");
    drawn->setPoints(Velocity::current().curve);
    drawn->setMinimumHeight(200);
    auto* drawnNote = makeLabel("Drag the points. Double-click to add one, right-click to remove it. Left is the first selected note, right the last.",
                                11, QFont::Normal, "3", true);
    v->addWidget(drawn);
    v->addWidget(drawnNote);
    const int drawnIndex = int(NoteWorkspace::velocityShapes().size()) - 1;
    QDialog* const box = &dlg;
    auto sync = [=] {
        const bool own = shape->currentIndex() == drawnIndex;
        drawn->setVisible(own);
        drawnNote->setVisible(own);
        for (QWidget* w : {static_cast<QWidget*>(from), static_cast<QWidget*>(to), static_cast<QWidget*>(fromLabel), static_cast<QWidget*>(toLabel)})
            w->setVisible(!own);
        box->adjustSize();
    };
    QObject::connect(shape, &Dropdown::changed, &dlg, sync);
    sync();
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* cancel = new Button("Cancel", {}, Button::Ghost);
    auto* apply = new Button("Apply", "check", Button::Primary);
    apply->setObjectName("velocityCurveApply");
    QObject::connect(cancel, &QAbstractButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(apply, &QAbstractButton::clicked, &dlg, &QDialog::accept);
    buttons->addWidget(cancel);
    buttons->addWidget(apply);
    v->addLayout(buttons);
    applyNativeTitleBar(&dlg);
    if (dlg.exec() != QDialog::Accepted) return;
    const int s = std::max(0, shape->currentIndex());
    q->velocityCurve(from->value(), to->value(), s, s == drawnIndex ? drawn->points() : QVector<Velocity::Point>{});
}

void NoteWorkspace::Impl::buildNote() {
    facts.clear();
    timingInfo.clear();
    Library::clearLayout(noteBox);
    if (doc->state().text.trimmed().isEmpty()) {
        block(noteBox)->addWidget(small("Load a sheet to see its notes here."));
        return;
    }
    buildSelection();
    buildProfile();
    refreshInfo();
    refreshTransport();
    settle(noteBox);
}

void NoteWorkspace::Impl::buildProfile() {
    const DelayProfile& prof = profile();
    QHBoxLayout* extras = nullptr;
    QVBoxLayout* box = block(noteBox, QStringLiteral("%1 note settings").arg(modeName()), &extras);
    IconButton* menuBtn = nullptr;
    if (editing && doc->isLive()) {
        menuBtn = new IconButton("more", "Note settings profiles", 26, 15);
        extras->addWidget(menuBtn);
    }
    if (editing) {
        QStringList names = {"None: Configuration only"};
        QStringList ids = {QString()};
        for (const DelayProfile& p : DelayStore::instance().all()) { names << p.name; ids << p.id; }
        if (!prof.id.isEmpty() && !ids.contains(prof.id)) { names << prof.name; ids << prof.id; }
        if (prof.id.isEmpty() && (!prof.notes.isEmpty() || !prof.groups.isEmpty())) { names << "This sheet's (not saved yet)"; ids << QStringLiteral("\x01"); }
        const int cur = std::max(0, int(ids.indexOf(prof.id.isEmpty() && (!prof.notes.isEmpty() || !prof.groups.isEmpty()) ? QStringLiteral("\x01") : prof.id)));
        auto* pick = new Dropdown(names, names[cur], "layers");
        pick->setObjectName("delayProfile");
        pick->setAccessibleName("Note settings profile");
        pick->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        pick->setToolTip(QStringLiteral("The per-note settings %1 playback uses for this sheet").arg(modeName()));
        QObject::connect(pick, &Dropdown::changed, q, [this, pick, ids] {
            const QString id = ids.value(pick->currentIndex());
            if (id == QStringLiteral("\x01")) return;
            assign(id);
            if (const DelayProfile* p = DelayStore::instance().find(id)) {
                const int matched = DelayStore::matching(*p, doc->noteIds());
                if (matched < p->notes.size())
                    notifyInfo(QStringLiteral("%1 of %2 note settings match notes in this sheet").arg(matched).arg(p->notes.size()), "layers");
            }
        });
        box->addWidget(pick);
    }
    if (menuBtn) {
        QObject::connect(menuBtn, &QAbstractButton::clicked, q, [this, menuBtn] {
            Menu m(q);
            const QString id = profile().id;
            const DelayProfile* p = DelayStore::instance().find(id);
            m.add("New profile for this sheet", "plus", {}, [this] {
                assign(DelayStore::instance().create(QStringLiteral("%1 (%2)").arg(doc->name(), modeName())));
            });
            if (p) {
                m.add("Rename…", "pen", {}, [this, id] {
                    const auto name = Library::askText(q, "Rename note settings", "Name", DelayStore::instance().find(id)->name, "Rename");
                    QString err;
                    if (name && !DelayStore::instance().rename(id, *name, &err)) notifyError(err);
                });
                m.add("Duplicate", "copy", {}, [this, id] { assign(DelayStore::instance().duplicate(id)); });
                m.add("Export…", "download", {}, [this, id] {
                    const QString path = QFileDialog::getSaveFileName(q->window(), "Export note settings",
                        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/" + DelayStore::instance().find(id)->name + ".json",
                        "shhh note settings (*.json)");
                    QString err;
                    if (!path.isEmpty()) { if (DelayStore::instance().exportProfile(id, path, &err)) toast("Note settings exported", "download"); else notifyError(err); }
                });
            }
            m.add("Import…", "upload", {}, [this] {
                const QString path = QFileDialog::getOpenFileName(q->window(), "Import note settings",
                    QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), "shhh note settings (*.json)");
                if (path.isEmpty()) return;
                QString err;
                const QString nid = DelayStore::instance().importProfile(path, &err);
                if (nid.isEmpty()) { notifyError(err); return; }
                assign(nid);
                const DelayProfile* np = DelayStore::instance().find(nid);
                toast(QStringLiteral("Imported: %1 of %2 note settings match this sheet")
                          .arg(DelayStore::matching(*np, doc->noteIds())).arg(np->notes.size()), "upload");
            });
            if (p) {
                m.addSeparator();
                m.add("Delete…", "trash", {}, [this, id] {
                    if (!Library::confirm(q, "Delete note settings", QStringLiteral("Delete “%1”?").arg(DelayStore::instance().find(id)->name),
                                          "Sheets using it go back to Note Configuration's timing.", "Delete"))
                        return;
                    DelayStore::instance().remove(id);
                    undo.clear();
                });
            }
            m.popupBelow(menuBtn, true);
        });
    }
    box->addWidget(small(QStringLiteral("%1 note%2 with their own settings · %3 group%4")
                                 .arg(prof.notes.size()).arg(prof.notes.size() == 1 ? "" : "s").arg(prof.groups.size()).arg(prof.groups.size() == 1 ? "" : "s")));
    timingInfo = small({});
    timingInfo->setObjectName("viewerTiming");
    box->addWidget(timingInfo);
}

void NoteWorkspace::Impl::buildSelection() {
    const auto& pl = plan();
    const auto level = Preferences::instance().detailLevel();
    const DelayProfile& prof = profile();
    QVBoxLayout* box = block(noteBox);
    const QSet<int> sel = roll->selection();
    const int primary = roll->primary();
    if (sel.isEmpty() || primary < 0 || primary >= pl.notes.size() || primary >= doc->sheet().events.size()) {
        box->addWidget(makeLabel("Nothing selected", 15, QFont::DemiBold));
        box->addWidget(small(editing ? "Click a note to change it. Ctrl-click or drag an empty area to select several, Ctrl+A for all. "
                                       "Drag selected notes to move them (up or down changes the pitch), or a note's end to change its length."
                                     : "Click a note to see its timing and play from it. Ctrl-click or drag to select several. "
                                       "Turn on Edit to change notes."));
        box->addSpacing(4);
        auto* all = new Button("Select all notes", "check", Button::Secondary, true);
        QObject::connect(all, &QAbstractButton::clicked, q, [this] { roll->selectAll(); });
        box->addWidget(all, 0, Qt::AlignLeft);
        return;
    }
    const Timing::NotePlan& n = pl.notes[primary];
    const Notation::Event& ev = doc->sheet().events[primary];
    const QList<int> sorted = sortedSelection(sel);
    box->addWidget(makeLabel(sel.size() == 1 ? QStringLiteral("Note %1").arg(primary + 1) : QStringLiteral("%1 notes selected").arg(sel.size()), 15, QFont::DemiBold));
    if (sel.size() > 1) box->addWidget(small(QStringLiteral("Showing note %1. %2").arg(primary + 1).arg(editing ? "Changes apply to every selected note." : "").trimmed()));
    box->addSpacing(2);
    box->addWidget(new NoteKeys(ev));
    facts = new QLabel;
    facts->setObjectName("noteFacts");
    facts->setTextFormat(Qt::RichText);
    facts->setWordWrap(true);
    box->addWidget(facts);
    auto* actions = new QHBoxLayout;
    actions->setSpacing(4);
    if (roll->playbackShown()) {
        auto* jump = new Button("Play from here", "play", Button::Secondary, true);
        QObject::connect(jump, &QAbstractButton::clicked, q, [primary] { Autoplayer::instance().seek(primary); });
        actions->addWidget(jump);
    }
    auto* mark = new Button("Bookmark", "flag", Button::Ghost, true);
    QObject::connect(mark, &QAbstractButton::clicked, q, [this] { q->addBookmark(); });
    actions->addWidget(mark);
    if (sel.size() > 1 && roll->playbackShown()) {
        auto* loop = new Button("Loop", "repeat", Button::Ghost, true);
        loop->setToolTip("Loop the selected notes");
        QObject::connect(loop, &QAbstractButton::clicked, q, [this] { q->loopSelection(); });
        actions->addWidget(loop);
    }
    actions->addStretch();
    box->addLayout(actions);

    if (!editing) {
        auto* edit = new Button(sel.size() > 1 ? "Edit these notes" : "Edit this note", "pen", Button::Secondary, true);
        edit->setObjectName("startEditing");
        const QString editKey = AppShortcuts::instance().hint("viewer.edit");
        edit->setToolTip(editKey.isEmpty() ? QStringLiteral("Turn on Edit") : QStringLiteral("Turn on Edit  (%1)").arg(editKey));
        QObject::connect(edit, &QAbstractButton::clicked, q, [this] { q->setEditing(true); });
        box->addWidget(edit, 0, Qt::AlignLeft);
        return;
    }
    box = block(noteBox, sel.size() > 1 ? QStringLiteral("Edit the notes") : QStringLiteral("Edit the note"));
    if (sel.size() == 1) {
        auto* text = new QLineEdit(doc->state().text.mid(ev.start, ev.length));
        text->setObjectName("noteText");
        text->setAccessibleName("Notation");
        text->setToolTip("This note's notation: a key, a [chord] or a {run}. Press Enter to change it.");
        QObject::connect(text, &QLineEdit::returnPressed, q, [this, text] { q->replaceNote(text->text()); });
        auto* line = new QHBoxLayout;
        line->addWidget(makeLabel("Notation", 12, QFont::Medium, "2"), 1);
        text->setFixedWidth(170);
        line->addWidget(text);
        box->addLayout(line);
    }
    auto* pitchRow = new QHBoxLayout;
    pitchRow->setSpacing(4);
    pitchRow->addWidget(makeLabel("Pitch", 12, QFont::Medium, "2"), 1);
    auto addPitch = [&](const QString& icon, const QString& tip, int semis, const char* name) {
        auto* b = new IconButton(icon, tip, 28, 14);
        b->setObjectName(name);
        QObject::connect(b, &QAbstractButton::clicked, q, [this, semis] { q->transposeSelection(semis); });
        pitchRow->addWidget(b);
    };
    addPitch("arrow-down", "Down an octave", -12, "octaveDown");
    addPitch("minus", "Down a semitone  (Down)", -1, "pitchDown");
    addPitch("plus", "Up a semitone  (Up)", 1, "pitchUp");
    addPitch("arrow-up", "Up an octave", 12, "octaveUp");
    box->addLayout(pitchRow);
    auto* edits = new QHBoxLayout;
    edits->setSpacing(4);
    auto* ins = new Button("Insert…", "plus", Button::Ghost, true);
    ins->setObjectName("insertNotes");
    ins->setToolTip("Insert notes after the selection  (Insert), or press Ctrl+Q to put one note where the pointer is");
    QObject::connect(ins, &QAbstractButton::clicked, q, [this] {
        const auto text = Library::askText(q, "Insert notes", "Notes, e.g. a  [tu]  {asd}", {}, "Insert");
        if (text && !text->trimmed().isEmpty()) q->insertNotes(*text);
    });
    auto* del = new Button(sel.size() > 1 ? QStringLiteral("Delete %1").arg(sel.size()) : QStringLiteral("Delete"), "trash", Button::Ghost, true);
    del->setObjectName("deleteNotes");
    del->setToolTip("Delete the selected notes from the sheet  (Del). Undo brings them back");
    QObject::connect(del, &QAbstractButton::clicked, q, [this] { q->deleteSelection(); });
    auto* cut = new Button("Cut", "scissors", Button::Ghost, true);
    cut->setObjectName("cutNotes");
    cut->setToolTip("Cut the selected notes out of the sheet  (Ctrl+X). Paste notes (Ctrl+V) puts them back after the selection");
    QObject::connect(cut, &QAbstractButton::clicked, q, [this] { q->cutSelection(); });
    edits->addWidget(ins);
    edits->addWidget(cut);
    edits->addWidget(del);
    if (!noteClipboard.isEmpty()) {
        auto* paste = new Button("Paste", "copy", Button::Ghost, true);
        paste->setObjectName("pasteNotes");
        paste->setToolTip(QStringLiteral("Put the notes you cut (%1) after the selection").arg(noteClipboard.left(40)));
        QObject::connect(paste, &QAbstractButton::clicked, q, [this] { q->pasteNotes(); });
        edits->addWidget(paste);
    }
    edits->addStretch();
    box->addLayout(edits);
    {
        QString current, currentKind;
        for (const NoteLabel& l : state().labels)
            if (l.index == sorted.first() && l.noteId == pl.notes[sorted.first()].id) { current = l.text; currentKind = l.kind; }
        auto* label = new QLineEdit(current);
        label->setObjectName("noteLabel");
        label->setAccessibleName("Label");
        label->setPlaceholderText(sel.size() > 1 ? QStringLiteral("Label notes %1 to %2").arg(sorted.first() + 1).arg(sorted.last() + 1)
                                                 : QStringLiteral("Label this note"));
        label->setMaxLength(60);
        label->setToolTip("A name shown above the notes, e.g. Chorus. Empty removes it.");
        QObject::connect(label, &QLineEdit::editingFinished, q, [this, label, current, currentKind] {
            if (label->text().simplified() != current) q->setLabel(label->text(), currentKind);
        });
        auto* line = new QHBoxLayout;
        line->addWidget(makeLabel("Label", 12, QFont::Medium, "2"), 1);
        label->setFixedWidth(170);
        line->addWidget(label);
        box->addLayout(line);
        QStringList kinds = {"Not a section"};
        kinds << NoteLabel::kinds();
        auto* kind = new Dropdown(kinds, currentKind.isEmpty() ? kinds.first() : currentKind, "tag");
        kind->setObjectName("sectionKind");
        kind->setToolTip("Mark the selected notes as a section of the sheet");
        QObject::connect(kind, &Dropdown::changed, q, [this, kind, current] {
            const QString k = kind->currentIndex() <= 0 ? QString() : kind->current();
            q->setLabel(current.isEmpty() || NoteLabel::kinds().contains(current) ? (k.isEmpty() ? current : k) : current, k);
        });
        auto* kline = new QHBoxLayout;
        kline->addWidget(makeLabel("Section", 12, QFont::Medium, "2"), 1);
        kline->addWidget(kind);
        box->addLayout(kline);
    }

    bool fromGroup = false;
    const NoteOverride own = prof.notes.value(n.id);
    prof.effective(n.id, &fromGroup);
    const bool groupMode = !editGroup.isEmpty() && prof.groups.contains(editGroup);
    const NoteOverride shown = groupMode ? prof.groups.value(editGroup).settings : own;
    box = block(noteBox, groupMode ? QStringLiteral("Group “%1”").arg(editGroup) : QStringLiteral("Timing in %1 playback").arg(modeName()));
    if (groupMode) box->addWidget(small("Every note in the group uses these, unless it sets its own."));
    else box->addWidget(small("● marks what this note sets itself. Everything else comes from Note Configuration, "
                              "and changes here never touch its profiles."));
    if (!groupMode && fromGroup) box->addWidget(small(QStringLiteral("Also in group “%1”, which sets what this note leaves to inherit.").arg(own.group)));

    auto setter = [this, groupMode](std::function<void(NoteOverride&)> fn, const QString& what) {
        if (groupMode) {
            const QString g = editGroup;
            editProfile([&](DelayProfile& p) { fn(p.groups[g].settings); p.groups[g].name = g; }, what);
        } else {
            q->editSelection(fn, what);
        }
    };
    auto field = [this, setter, box](const QString& label, QWidget* w, const QString& tip, bool own = false,
                                std::function<void(NoteOverride&)> clear = {}) {
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        auto* l = makeLabel(own ? QStringLiteral("● ") + label : label, 12, own ? QFont::DemiBold : QFont::Medium, own ? "1" : "2");
        l->setToolTip(own ? tip + QStringLiteral("\nSet for this note.") : tip + QStringLiteral("\nInherited: not set for this note."));
        if (own) l->setProperty("own", true);
        w->setToolTip(tip);
        line->addWidget(l, 1);
        if (own && clear) {
            auto* back = new IconButton("undo", QStringLiteral("Back to the inherited value"), 24, 13);
            back->setObjectName("resetField");
            QObject::connect(back, &QAbstractButton::clicked, q, [setter, clear, label] { setter(clear, label.toLower()); });
            line->addWidget(back);
        }
        line->addWidget(w);
        box->addLayout(line);
    };
    const bool anyChord = std::any_of(sel.begin(), sel.end(), [&](int i) {
        const auto& e = doc->sheet().events.value(i);
        return std::any_of(e.steps.begin(), e.steps.end(), [](const Notation::Step& s) { return s.keys.size() > 1; });
    });
    const bool anyRun = std::any_of(sel.begin(), sel.end(), [&](int i) { return doc->sheet().events.value(i).run; });

    if (automatic()) {
        auto* how = new SegmentedControl({"Configuration", "Add", "Exactly"}, int(shown.gapMode));
        how->setObjectName("gapMode");
        auto* gap = msSpin(-5000, 60000, shown.gapMode == NoteOverride::Gap::Inherit ? 0 : shown.gapMs);
        gap->setObjectName("gapMs");
        gap->setEnabled(shown.gapMode != NoteOverride::Gap::Inherit);
        const bool ownGap = shown.gapMode != NoteOverride::Gap::Inherit;
        auto* head = makeLabel(ownGap ? QStringLiteral("● Delay before the note") : QStringLiteral("Delay before the note"), 12,
                               ownGap ? QFont::DemiBold : QFont::Medium, ownGap ? "1" : "2");
        box->addWidget(head);
        box->addWidget(how, 0, Qt::AlignLeft);
        field("Milliseconds", gap, "Added to Note Configuration's delay (Add), or the whole delay (Exactly).");
        box->addWidget(small("Configuration: as the Automatic Configuration decides · Add: its delay plus this · Exactly: this delay."));
        QObject::connect(how, &SegmentedControl::changed, q, [setter, gap](int i) {
            gap->setEnabled(i != 0);
            const int v = gap->value();
            setter([i, v](NoteOverride& o) { o.gapMode = NoteOverride::Gap(i); o.gapMs = i ? v : 0; }, "delay mode");
        });
        QObject::connect(gap, &QSpinBox::valueChanged, q, [setter, how](int v) {
            setter([v, how](NoteOverride& o) { o.gapMode = NoteOverride::Gap(std::max(1, how->index())); o.gapMs = v; }, "delay");
        });
    } else {
        auto* press = msSpin(-1, DelayPattern::kMaxMs, shown.pressMs, "Configuration");
        press->setObjectName("pressMs");
        field("Delay after the press", press, "Time between your key press and this note sounding. Configuration: the Manual Configuration's press delay.",
              shown.pressMs >= 0, [](NoteOverride& o) { o.pressMs = -1; });
        QObject::connect(press, &QSpinBox::valueChanged, q, [setter](int v) { setter([v](NoteOverride& o) { o.pressMs = v; }, "press delay"); });
    }
    {
        auto* hold = msSpin(-1, 5000, shown.holdMs, QStringLiteral("Default"));
        hold->setObjectName("holdMs");
        const QString tip = QStringLiteral("How long the note's keys stay down. Default: the playback profile's %1 ms.").arg(Preferences::instance().holdMs());
        field("Length (key hold)", hold, tip, shown.holdMs >= 0, [](NoteOverride& o) { o.holdMs = -1; });
        QObject::connect(hold, &QSpinBox::valueChanged, q, [setter](int v) {
            setter([v](NoteOverride& o) { o.holdMs = v < 0 ? -1 : std::max(5, v); }, "length");
        });
        auto* speed = new QSpinBox;
        speed->setObjectName("noteSpeed");
        speed->setRange(0, 1000);
        speed->setSpecialValueText(QStringLiteral("As the rest"));
        speed->setSuffix("%");
        speed->setValue(std::max(0, shown.speedPercent));
        speed->setButtonSymbols(QAbstractSpinBox::NoButtons);
        speed->setFixedWidth(104);
        speed->setAlignment(Qt::AlignRight);
        speed->setKeyboardTracking(false);
        field("Speed", speed, "This note's own speed: 200% plays its gap and the times inside it twice as fast.",
              shown.speedPercent > 0, [](NoteOverride& o) { o.speedPercent = -1; });
        QObject::connect(speed, &QSpinBox::valueChanged, q, [setter](int v) {
            setter([v](NoteOverride& o) { o.speedPercent = v <= 0 || v == 100 ? -1 : std::clamp(v, 10, 1000); }, "speed");
        });
        if (sel.size() > 1 && !groupMode) {
            auto* curve = new Button("Speed curve…", "activity", Button::Ghost, true);
            curve->setObjectName("speedCurve");
            curve->setToolTip("From one speed to another across the selected notes");
            QObject::connect(curve, &QAbstractButton::clicked, q, [this] { askSpeedCurve(); });
            box->addWidget(curve, 0, Qt::AlignRight);
        }
        auto* strikes = new QSpinBox;
        strikes->setObjectName("strikes");
        strikes->setRange(0, 10);
        strikes->setSpecialValueText(QStringLiteral("Default (%1×)").arg(std::max(1, Preferences::instance().repeat())));
        strikes->setSuffix("×");
        strikes->setValue(std::max(0, shown.strikes));
        strikes->setButtonSymbols(QAbstractSpinBox::NoButtons);
        strikes->setFixedWidth(104);
        strikes->setAlignment(Qt::AlignRight);
        strikes->setKeyboardTracking(false);
        field("Struck", strikes, "How many times the note's keys are struck, one after another. Default: the playback profile's.",
              shown.strikes >= 1, [](NoteOverride& o) { o.strikes = -1; });
        QObject::connect(strikes, &QSpinBox::valueChanged, q, [setter](int v) {
            setter([v](NoteOverride& o) { o.strikes = v <= 0 ? -1 : v; }, "strikes");
        });
        auto* velocity = new QSpinBox;
        velocity->setObjectName("noteVelocity");
        velocity->setRange(0, 127);
        velocity->setSpecialValueText(QStringLiteral("Default"));
        velocity->setValue(std::max(0, shown.velocity));
        velocity->setButtonSymbols(QAbstractSpinBox::NoButtons);
        velocity->setFixedWidth(104);
        velocity->setAlignment(Qt::AlignRight);
        velocity->setKeyboardTracking(false);
        field("Velocity", velocity,
              "How hard the note plays on a MIDI output: 1 is the softest, 127 the hardest. It comes before everything else: the "
              "Session box's velocity and a MIDI sheet's own. Default: as those decide. Not used while Velocity is off in the Session box.",
              shown.velocity >= 1, [](NoteOverride& o) { o.velocity = -1; });
        QObject::connect(velocity, &QSpinBox::valueChanged, q, [setter](int v) {
            setter([v](NoteOverride& o) { o.velocity = v <= 0 ? -1 : std::min(v, 127); }, "velocity");
        });
        if (sel.size() > 1 && !groupMode) {
            auto* vcurve = new Button("Velocity curve…", "activity", Button::Ghost, true);
            vcurve->setObjectName("velocityCurveOpen");
            vcurve->setToolTip("From one velocity to another across the selected notes, or a curve you draw");
            QObject::connect(vcurve, &QAbstractButton::clicked, q, [this] { askVelocityCurve(); });
            box->addWidget(vcurve, 0, Qt::AlignRight);
        }
    }

    const bool showMore = level != Preferences::DetailLevel::Basic || moreOpen;
    if (level == Preferences::DetailLevel::Basic) {
        auto* more = new Button(moreOpen ? "Fewer settings" : "More settings", moreOpen ? "chevron-down" : "chevron-right", Button::Ghost, true);
        QObject::connect(more, &QAbstractButton::clicked, q, [this] { moreOpen = !moreOpen; rebuildNote.start(); });
        box->addWidget(more, 0, Qt::AlignLeft);
    }
    if (showMore) {
        if (anyChord) {
            auto* spread = msSpin(-1, 2000, shown.rollMs, "Configuration");
            spread->setObjectName("rollMs");
            field("Chord spread", spread, "Time between the keys of a chord (0 = all together)", shown.rollMs >= 0, [](NoteOverride& o) { o.rollMs = -1; });
            QObject::connect(spread, &QSpinBox::valueChanged, q, [setter](int v) { setter([v](NoteOverride& o) { o.rollMs = v; }, "chord spread"); });
        }
        if (anyRun) {
            auto* run = msSpin(-1, 5000, shown.runMs, "Configuration");
            run->setObjectName("runMs");
            field("Run spacing", run, "Time between the notes of a {run}", shown.runMs >= 0, [](NoteOverride& o) { o.runMs = -1; });
            QObject::connect(run, &QSpinBox::valueChanged, q, [setter](int v) { setter([v](NoteOverride& o) { o.runMs = v; }, "run spacing"); });
        }
        auto* var = msSpin(-1, 1000, shown.variationMs, "Configuration");
        var->setObjectName("variationMs");
        field("Variation ±", var, "± random variation for this note. 0 = always exactly the same.", shown.variationMs >= 0,
              [](NoteOverride& o) { o.variationMs = -1; });
        QObject::connect(var, &QSpinBox::valueChanged, q, [setter](int v) { setter([v](NoteOverride& o) { o.variationMs = v; }, "variation"); });
        if (automatic()) {
            auto* lo = msSpin(-1, 60000, shown.minMs, "Configuration");
            auto* hi = msSpin(-1, 60000, shown.maxMs, "Configuration");
            lo->setObjectName("minMs");
            hi->setObjectName("maxMs");
            field("Shortest delay", lo, "Never wait less than this before the note", shown.minMs >= 0, [](NoteOverride& o) { o.minMs = -1; });
            field("Longest delay", hi, "Never wait longer than this before the note", shown.maxMs >= 0, [](NoteOverride& o) { o.maxMs = -1; });
            QObject::connect(lo, &QSpinBox::valueChanged, q, [setter](int v) { setter([v](NoteOverride& o) { o.minMs = v; }, "minimum"); });
            QObject::connect(hi, &QSpinBox::valueChanged, q, [setter](int v) { setter([v](NoteOverride& o) { o.maxMs = v; }, "maximum"); });
        }
        if (!groupMode) {
            QStringList groups = {"No group"};
            for (const auto& g : prof.groups) groups << g.name;
            groups << "New group…";
            auto* grp = new Dropdown(groups, own.group.isEmpty() ? groups.first() : own.group, "layers");
            grp->setObjectName("group");
            field("Group", grp, "Notes in a group share its settings. A note's own settings come first");
            QObject::connect(grp, &Dropdown::changed, q, [this, grp, groups] {
                if (grp->currentIndex() == groups.size() - 1) {
                    const auto asked = Library::askText(q, "New group", "Name", "Group", "Create");
                    if (!asked || asked->isEmpty()) { rebuildNote.start(); return; }
                    q->groupSelection(*asked);
                    return;
                }
                const QString g = grp->currentIndex() == 0 ? QString() : grp->current();
                q->editSelection([g](NoteOverride& o) { o.group = g; }, "group");
            });
            if (!own.group.isEmpty()) {
                auto* edit = new Button(QStringLiteral("Edit group “%1”").arg(own.group), "layers", Button::Ghost, true);
                QObject::connect(edit, &QAbstractButton::clicked, q, [this, g = own.group] { editGroup = g; rebuildNote.start(); });
                box->addWidget(edit, 0, Qt::AlignLeft);
            }
        } else {
            auto* groupTools = new QHBoxLayout;
            groupTools->setSpacing(4);
            auto* back = new Button("Back to the note", "chevron-right", Button::Ghost, true);
            QObject::connect(back, &QAbstractButton::clicked, q, [this] { editGroup.clear(); rebuildNote.start(); });
            auto* ren = new Button("Rename", "pen", Button::Ghost, true);
            ren->setObjectName("renameGroup");
            QObject::connect(ren, &QAbstractButton::clicked, q, [this] {
                const auto name = Library::askText(q, "Rename group", "Name", editGroup, "Rename");
                if (name && !name->trimmed().isEmpty()) q->renameGroup(editGroup, *name);
            });
            auto* ungroup = new Button("Ungroup", "x", Button::Ghost, true);
            ungroup->setObjectName("ungroup");
            ungroup->setToolTip("Remove the group. Its notes keep their own settings");
            QObject::connect(ungroup, &QAbstractButton::clicked, q, [this] { q->ungroup(editGroup); });
            groupTools->addWidget(back);
            groupTools->addWidget(ren);
            groupTools->addWidget(ungroup);
            groupTools->addStretch();
            box->addLayout(groupTools);
            int members = 0;
            for (const auto& o : prof.notes) members += o.group == editGroup;
            box->addWidget(small(QStringLiteral("%1 note%2 in this group").arg(members).arg(members == 1 ? "" : "s")));
        }
    }

    box->addSpacing(4);
    auto* tools = new QHBoxLayout;
    tools->setSpacing(4);
    auto* copy = new Button("Copy", "copy", Button::Ghost, true);
    copy->setToolTip("Copy this note's settings  (Ctrl+C)");
    QObject::connect(copy, &QAbstractButton::clicked, q, [this] { q->copySettings(); });
    auto* paste = new Button("Paste", "copy", Button::Ghost, true);
    paste->setToolTip(hasClipboard ? "Paste onto the selected notes  (Ctrl+V)" : "Copy a note's settings first");
    paste->setEnabled(hasClipboard);
    QObject::connect(paste, &QAbstractButton::clicked, q, [this] { q->pasteSettings(); });
    auto* reset = new Button("Reset", "undo", Button::Ghost, true);
    reset->setToolTip("Back to Note Configuration's timing for the selected notes");
    reset->setEnabled(std::any_of(sel.begin(), sel.end(), [&](int i) { return prof.notes.contains(pl.notes.value(i).id); }));
    QObject::connect(reset, &QAbstractButton::clicked, q, [this] { q->resetSelection(); });
    tools->addWidget(copy);
    tools->addWidget(paste);
    tools->addWidget(reset);
    tools->addStretch();
    box->addLayout(tools);
}

void NoteWorkspace::Impl::refreshInfo() {
    if (!facts) return;
    const auto& pl = plan();
    const int i = roll->primary();
    if (i < 0 || i >= pl.notes.size()) return;
    const Timing::NotePlan& n = pl.notes[i];
    const auto level = Preferences::instance().detailLevel();
    const Palette& t = Theme::p();
    auto row = [&](const QString& k, const QString& v) {
        return QStringLiteral("<tr><td style='color:%1;padding:4px 12px 4px 0;border-bottom:1px solid %5'>%2</td>"
                              "<td align=right style='color:%3;padding:4px 0;border-bottom:1px solid %5'>%4</td></tr>")
            .arg(t.text2.name(), k, t.text.name(), v.toHtmlEscaped(), t.border.name());
    };
    QString html = QStringLiteral("<table width='100%' cellspacing=0 cellpadding=0 style='border-collapse:collapse'>");
    html += row("Plays at", clock(n.startMs));
    html += row(!pl.sourceTiming ? "Before humanizing" : doc->state().timing.contains("humanized") ? "In the sheet" : "In the MIDI file", clock(n.originalStartMs));
    html += row("Delay before", QStringLiteral("%1 ms").arg(n.gapMs) + (n.baseGapMs != n.gapMs ? QStringLiteral("  (was %1)").arg(n.baseGapMs) : QString()));
    html += row("Length", QStringLiteral("%1 ms").arg(n.durationMs) + (n.customHold ? QStringLiteral("  (its own)") : QString()));
    if (i < doc->sheet().events.size()) {
        QStringList keys;
        QSet<int> lengths;
        const auto& steps = doc->sheet().events[i].steps;
        for (int s = 0; s < steps.size() && s < n.keyDurationMs.size(); ++s)
            for (int k = 0; k < steps[s].keys.size() && k < n.keyDurationMs[s].size(); ++k) {
                keys << QStringLiteral("%1 %2").arg(steps[s].keys[k]).arg(n.keyDurationMs[s][k]);
                lengths.insert(n.keyDurationMs[s][k]);
            }
        if (lengths.size() > 1) html += row("Each key", keys.join(QStringLiteral(" · ")) + QStringLiteral(" ms"));
    }
    if (n.velocity >= 0) html += row("Velocity", QString::number(n.velocity));
    html += row("Manual press", QStringLiteral("%1 ms after the key").arg(n.manual.pressMs));
    for (const NoteLabel& l : state().labels)
        if (l.section() && i >= l.index && i <= l.endIndex) { html += row("Section", l.text + (l.kind.isEmpty() || l.kind == l.text ? QString() : QStringLiteral(" (%1)").arg(l.kind))); break; }
    if (level != Preferences::DetailLevel::Basic) html += row("Identifier", n.id);
    html += QStringLiteral("</table>");
    const QStringList why = automatic() ? n.gapWhy : n.manual.why;
    if (level != Preferences::DetailLevel::Basic && !why.isEmpty())
        html += QStringLiteral("<p style='color:%1;margin-top:6px'>%2</p>").arg(t.text3.name(), why.join(QStringLiteral(" · ")).toHtmlEscaped());
    facts->setText(html);
    QTextDocument measure;
    measure.setDefaultFont(facts->font());
    measure.setHtml(html);
    measure.setTextWidth(std::max(200, facts->contentsRect().width() > 0 ? facts->contentsRect().width() : 300));
    facts->setMinimumHeight(int(std::ceil(measure.size().height())) + 2);
}

void NoteWorkspace::editSelection(const std::function<void(NoteOverride&)>& change, const QString& what) {
    const QSet<int> sel = d->roll->selection();
    if (sel.isEmpty()) { notifyInfo("Select notes first"); return; }
    const auto& pl = d->plan();
    d->editProfile([&](DelayProfile& p) {
        for (int i : sel) {
            if (i >= pl.notes.size()) continue;
            NoteOverride o = p.notes.value(pl.notes[i].id);
            change(o);
            if (o.isEmpty()) p.notes.remove(pl.notes[i].id);
            else p.notes.insert(pl.notes[i].id, o);
        }
    }, what);
}

void NoteWorkspace::resetSelection() {
    const auto& pl = d->plan();
    int n = 0;
    for (int i : d->roll->selection()) n += d->profile().notes.contains(pl.notes.value(i).id);
    if (!n) return;
    if (!d->editProfile([&](DelayProfile& p) { for (int i : d->roll->selection()) p.notes.remove(pl.notes.value(i).id); }, "reset")) return;
    toast(QStringLiteral("Reset %1 note%2").arg(n).arg(n == 1 ? "" : "s"), "undo");
}

void NoteWorkspace::copySettings() {
    const int i = d->roll->primary();
    if (i < 0) { notifyInfo("Select a note to copy its settings"); return; }
    d->clipboard = d->profile().notes.value(d->plan().notes[i].id);
    d->hasClipboard = true;
    d->pasteIsNotes = false;
    toast(QStringLiteral("Copied note %1's settings").arg(i + 1), "copy");
    d->rebuildNote.start();
}

void NoteWorkspace::pasteSettings() {
    if (!d->hasClipboard) { notifyInfo("Copy a note's settings first"); return; }
    if (!d->editing) { notifyInfo("Turn on Edit (top of the page) to change notes", "pen"); return; }
    const NoteOverride c = d->clipboard;
    const int n = int(d->roll->selection().size());
    editSelection([c](NoteOverride& o) { o = c; }, "paste");
    if (n) toast(QStringLiteral("Pasted onto %1 note%2").arg(n).arg(n == 1 ? "" : "s"), "copy");
}

bool NoteWorkspace::undo() {
    if (!d->undo.canUndo()) return false;
    d->undo.undo();
    emit edited();
    d->rebuildNote.start();
    return true;
}

bool NoteWorkspace::redo() {
    if (!d->undo.canRedo()) return false;
    d->undo.redo();
    emit edited();
    d->rebuildNote.start();
    return true;
}

int NoteWorkspace::undoSteps() const { return d->undo.index(); }

bool NoteWorkspace::moveSelection(int deltaMs, int semitones) {
    if (!d->requireEditing()) return false;
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.isEmpty() || (deltaMs == 0 && semitones == 0)) return false;
    if (deltaMs != 0 && !d->automatic()) {
        if (semitones == 0) { notifyInfo("Switch to Automatic to move notes in time: the time line shows Automatic playback's timing"); return false; }
        deltaMs = 0;
    }
    const auto& pl = d->plan();
    QVector<QPair<int, int>> blocks;
    int delta = 0;
    if (deltaMs != 0) {
        for (int i : sel) {
            if (i <= 0 || i >= pl.notes.size()) continue;
            if (!blocks.isEmpty() && blocks.last().second == i - 1) blocks.last().second = i;
            else blocks.push_back({i, i});
        }
        if (blocks.isEmpty() && semitones == 0) { notifyInfo("The first note always starts the sheet: move the notes after it instead"); return false; }
        int lo = INT_MIN, hi = INT_MAX;
        for (const auto& b : blocks) {
            lo = std::max(lo, -pl.notes[b.first].gapMs);
            if (b.second + 1 < pl.notes.size()) hi = std::min(hi, pl.notes[b.second + 1].gapMs);
        }
        delta = blocks.isEmpty() ? 0 : std::clamp(deltaMs, lo, std::max(lo, hi));
        if (delta == 0 && semitones == 0) { notifyInfo("The notes can't move further that way"); return false; }
    }
    const int raw = int(qint64(delta) * Autoplayer::instance().speedPercent() / 100);
    auto shift = [](NoteOverride& o, int by) {
        if (o.gapMode == NoteOverride::Gap::Inherit) { o.gapMode = NoteOverride::Gap::Offset; o.gapMs = by; }
        else o.gapMs += by;
        if (o.gapMode == NoteOverride::Gap::Offset && o.gapMs == 0) o.gapMode = NoteOverride::Gap::Inherit;
    };
    const QStringList ids = d->doc->noteIds();
    auto timeEdit = [&](DelayProfile& p, const QStringList& noteIds) {
        for (const auto& b : blocks) {
            shift(p.notes[noteIds[b.first]], raw);
            if (b.second + 1 < noteIds.size()) shift(p.notes[noteIds[b.second + 1]], -raw);
        }
        for (auto it = p.notes.begin(); it != p.notes.end();) it = it.value().isEmpty() ? p.notes.erase(it) : std::next(it);
    };
    bool done;
    if (semitones != 0) {
        const NoteEdit::Result r = NoteEdit::transposeNotes(d->doc->state().text, Preferences::instance().pitchShift(),
                                                            QVector<int>(sel.begin(), sel.end()), semitones);
        done = d->structural(r, "move", sel.first(), 0, [&](DocState& s) {
            if (raw) timeEdit(d->automatic() ? s.automatic : s.manual, NoteEdit::idsFor(r.text, r.shift));
        });
        if (done) d->roll->setSelection(QSet<int>(sel.begin(), sel.end()), sel.first(), false);
    } else {
        done = d->editProfile([&](DelayProfile& p) { timeEdit(p, ids); }, "move");
    }
    if (done) {
        QStringList parts;
        if (delta) parts << QStringLiteral("%1 ms %2").arg(std::abs(delta)).arg(delta > 0 ? "later" : "earlier");
        if (semitones) parts << QStringLiteral("%1 semitone%2 %3").arg(std::abs(semitones)).arg(std::abs(semitones) == 1 ? "" : "s", semitones > 0 ? "up" : "down");
        toast(QStringLiteral("Moved %1").arg(parts.join(QStringLiteral(", "))), "clock");
    }
    return done;
}

bool NoteWorkspace::transposeSelection(int semitones) { return moveSelection(0, semitones); }

bool NoteWorkspace::shiftSheet(int semitones) {
    if (!d->requireEditing()) return false;
    int folded = 0, merged = 0;
    const NoteEdit::Result r = NoteEdit::shiftSheet(d->doc->state().text, Preferences::instance().pitchShift(), semitones,
                                                    Preferences::instance().keepInRange(), &folded, &merged);
    if (!r.ok) { notifyInfo(r.error, "sound"); return false; }
    const QList<int> sel = sortedSelection(d->roll->selection());
    const int primary = d->roll->primary();
    const QString what = std::abs(semitones) % 12 == 0
        ? QStringLiteral("%1 octave%2 %3").arg(std::abs(semitones) / 12).arg(std::abs(semitones) == 12 ? "" : "s", semitones > 0 ? "up" : "down")
        : QStringLiteral("%1 semitone%2 %3").arg(std::abs(semitones)).arg(std::abs(semitones) == 1 ? "" : "s", semitones > 0 ? "up" : "down");
    if (!d->structural(r, QStringLiteral("transpose sheet"), -1, 0)) return false;
    if (!sel.isEmpty()) d->roll->setSelection(QSet<int>(sel.begin(), sel.end()), primary, false);
    QString extra;
    if (folded) extra = QStringLiteral(", %1 key%2 moved by octaves to stay on the keyboard").arg(folded).arg(folded == 1 ? "" : "s");
    if (merged) extra += QStringLiteral(" (%1 now the same key as another in its chord, played once)").arg(merged);
    toast(QStringLiteral("The whole sheet %1%2").arg(what, extra), "sound");
    return true;
}

bool NoteWorkspace::setSelectionLength(int index, int durationMs) {
    const auto& pl = d->plan();
    if (index < 0 || index >= pl.notes.size()) return false;
    const int hold = std::clamp(durationMs - pl.notes[index].automatic.lengthMs(), 5, 5000);
    if (!d->roll->selection().contains(index)) d->roll->setSelection({index}, index, false);
    if (!d->requireEditing()) return false;
    editSelection([hold](NoteOverride& o) { o.holdMs = hold; }, "length");
    return true;
}

bool NoteWorkspace::deleteSelection() {
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.isEmpty()) { notifyInfo("Select the notes to delete"); return false; }
    const int total = int(d->plan().notes.size());
    if (sel.size() >= total) { notifyInfo("A sheet needs at least one note"); return false; }
    const NoteEdit::Result r = NoteEdit::remove(d->doc->state().text, Preferences::instance().pitchShift(), QVector<int>(sel.begin(), sel.end()));
    const int next = std::min(sel.first(), total - int(sel.size()) - 1);
    if (!d->structural(r, sel.size() == 1 ? QStringLiteral("delete note") : QStringLiteral("delete notes"), next, 1)) return false;
    toast(QStringLiteral("Deleted %1 note%2. Ctrl+Z brings %3 back").arg(sel.size()).arg(sel.size() == 1 ? "" : "s", sel.size() == 1 ? "it" : "them"), "trash");
    return true;
}

bool NoteWorkspace::cutSelection() {
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.isEmpty()) { notifyInfo("Select the notes to cut"); return false; }
    if (!d->requireEditing()) return false;
    const int total = int(d->plan().notes.size());
    if (sel.size() >= total) { notifyInfo("A sheet needs at least one note"); return false; }
    const auto& events = d->doc->sheet().events;
    const QString text = d->doc->state().text;
    QStringList parts;
    for (int i : sel)
        if (i >= 0 && i < events.size()) parts << text.mid(events[i].start, events[i].length).simplified();
    const QString notes = parts.join(QLatin1Char(' '));
    const NoteEdit::Result r = NoteEdit::remove(text, Preferences::instance().pitchShift(), QVector<int>(sel.begin(), sel.end()));
    const int next = std::min(sel.first(), total - int(sel.size()) - 1);
    if (!d->structural(r, sel.size() == 1 ? QStringLiteral("cut note") : QStringLiteral("cut notes"), next, 1)) return false;
    d->noteClipboard = notes;
    d->pasteIsNotes = true;
    if (QClipboard* cb = QGuiApplication::clipboard()) cb->setText(notes);
    toast(QStringLiteral("Cut %1 note%2. Ctrl+V puts %3 after the selected note, Ctrl+Z brings %3 back")
              .arg(sel.size()).arg(sel.size() == 1 ? "" : "s", sel.size() == 1 ? "it" : "them"), "scissors");
    d->rebuildNote.start();
    return true;
}

bool NoteWorkspace::pasteNotes() {
    if (d->noteClipboard.isEmpty()) { notifyInfo("Cut notes first: they're pasted after the selected note"); return false; }
    return insertNotes(d->noteClipboard);
}

QString NoteWorkspace::notesClipboard() const { return d->noteClipboard; }

int NoteWorkspace::tool() const { return int(d->roll->tool()); }

void NoteWorkspace::setTool(int tool) {
    const auto t = RollView::Tool(std::clamp(tool, 0, 3));
    if (t != RollView::Tool::Select && !d->editing) { notifyInfo("Turn on Edit (top of the page) to use the tools", "pen"); return; }
    d->roll->setTool(t);
    for (auto it = d->toolButtons.begin(); it != d->toolButtons.end(); ++it) it.value()->setChecked(it.key() == int(t));
    if (t != RollView::Tool::Select) d->roll->setFocus(Qt::OtherFocusReason);
}

bool NoteWorkspace::insertNotes(const QString& notation, int after) {
    if (after == -2) {
        const QList<int> sel = sortedSelection(d->roll->selection());
        after = sel.isEmpty() ? int(d->plan().notes.size()) - 1 : sel.last();
    }
    const NoteEdit::Result r = NoteEdit::insert(d->doc->state().text, Preferences::instance().pitchShift(), after, notation);
    if (!d->structural(r, "insert notes", r.firstNew, r.added)) return false;
    toast(QStringLiteral("Inserted %1 note%2").arg(r.added).arg(r.added == 1 ? "" : "s"), "plus");
    return true;
}

bool NoteWorkspace::insertNoteAtCursor(const QPointF* at) {
    if (!d->requireEditing()) return false;
    int after = -1, pitch = -1;
    const bool overNotes = at ? d->roll->spotAt(*at, &after, &pitch) : d->roll->spotUnderCursor(&after, &pitch);
    if (!overNotes) {
        const QList<int> sel = sortedSelection(d->roll->selection());
        if (sel.isEmpty()) {
            notifyInfo("Point at the place among the notes where the new note goes, then press Ctrl+Q", "plus");
            return false;
        }
        after = sel.last();
        const int primary = d->roll->primary() >= 0 ? d->roll->primary() : sel.first();
        for (const auto& st : d->doc->sheet().events.value(primary).steps)
            for (QChar c : st.keys) {
                const int p = Notation::pitchOf(c);
                if (p >= 0 && (pitch < 0 || p < pitch)) pitch = p;
            }
        if (pitch < 0) { notifyInfo("Point at the place among the notes where the new note goes, then press Ctrl+Q", "plus"); return false; }
    }
    const int shift = Preferences::instance().pitchShift();
    const QChar key = Notation::keyAt(Notation::foldIntoRange(pitch - shift));
    if (key.isNull()) return false;
    const NoteEdit::Result r = NoteEdit::insert(d->doc->state().text, shift, after, QString(key));
    if (!d->structural(r, "insert a note", r.firstNew, r.added)) return false;
    toast(QStringLiteral("Inserted %1 (%2) after note %3. Ctrl+Z takes it out").arg(key).arg(Notation::noteName(pitch)).arg(after + 1), "plus");
    return true;
}

bool NoteWorkspace::replaceNote(const QString& notation) {
    const int i = d->roll->primary();
    if (i < 0) { notifyInfo("Select the note to change"); return false; }
    const NoteEdit::Result r = NoteEdit::replace(d->doc->state().text, Preferences::instance().pitchShift(), i, notation);
    return d->structural(r, "change note", r.map.value(i, i), 1);
}

namespace {
std::optional<std::pair<int, int>> block(const QList<int>& sel) {
    if (sel.isEmpty() || sel.last() - sel.first() + 1 != sel.size()) return std::nullopt;
    return std::make_pair(sel.first(), sel.last());
}
}

bool NoteWorkspace::combineSelection(bool run) {
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.size() < 2) { notifyInfo("Select two or more notes next to each other"); return false; }
    const NoteEdit::Result r = NoteEdit::combine(d->doc->state().text, Preferences::instance().pitchShift(),
                                                 QVector<int>(sel.begin(), sel.end()), run ? NoteEdit::Group::Run : NoteEdit::Group::Chord);
    if (!d->structural(r, run ? "make a run" : "make a chord", r.map.value(sel.first(), sel.first()), 1)) return false;
    toast(QStringLiteral("%1 notes are now one %2").arg(sel.size()).arg(run ? "run" : "chord"), "layers");
    return true;
}

bool NoteWorkspace::splitNote() {
    const int i = d->roll->primary();
    if (i < 0) { notifyInfo("Select the chord or run to split"); return false; }
    const NoteEdit::Result r = NoteEdit::split(d->doc->state().text, Preferences::instance().pitchShift(), i);
    if (!d->structural(r, "split", r.map.value(i, i), r.added + 1)) return false;
    toast(QStringLiteral("Split into %1 notes").arg(r.added + 1), "layers");
    return true;
}

bool NoteWorkspace::convertNote(bool run) {
    const int i = d->roll->primary();
    if (i < 0) { notifyInfo("Select the chord or run to change"); return false; }
    const NoteEdit::Result r = NoteEdit::convert(d->doc->state().text, Preferences::instance().pitchShift(), i,
                                                 run ? NoteEdit::Group::Run : NoteEdit::Group::Chord);
    return d->structural(r, run ? "chord to run" : "run to chord", r.map.value(i, i), 1);
}

bool NoteWorkspace::moveNotesBefore(int before) {
    const QList<int> sel = sortedSelection(d->roll->selection());
    const auto b = block(sel);
    if (!b) { notifyInfo("Select notes next to each other to move them together"); return false; }
    const NoteEdit::Result r = NoteEdit::move(d->doc->state().text, Preferences::instance().pitchShift(), b->first, b->second, before);
    const int count = b->second - b->first + 1;
    return d->structural(r, "move notes", r.ok ? r.map.value(b->first) : b->first, count);
}

bool NoteWorkspace::shiftSelection(int steps) {
    const QList<int> sel = sortedSelection(d->roll->selection());
    const auto b = block(sel);
    if (!b || steps == 0) { notifyInfo("Select notes next to each other to move them together"); return false; }
    const int total = int(d->plan().notes.size());
    const int before = steps < 0 ? std::max(0, b->first + steps) : std::min(total, b->second + 1 + steps);
    if ((steps < 0 && b->first == 0) || (steps > 0 && b->second == total - 1)) {
        notifyInfo(steps < 0 ? "Those notes are at the start already" : "Those notes are at the end already");
        return false;
    }
    return moveNotesBefore(before);
}

bool NoteWorkspace::duplicateSelection() {
    const QList<int> sel = sortedSelection(d->roll->selection());
    const auto b = block(sel);
    if (!b) { notifyInfo("Select notes next to each other to duplicate them"); return false; }
    const auto& events = d->doc->sheet().events;
    if (b->second >= events.size()) return false;
    const QString text = d->doc->state().text;
    const int a = events[b->first].start, e = events[b->second].start + events[b->second].length;
    const QString copy = text.mid(a, e - a).simplified();
    const NoteEdit::Result r = NoteEdit::insert(text, Preferences::instance().pitchShift(), b->second, copy);
    if (!d->structural(r, "duplicate", r.firstNew, r.added)) return false;
    toast(QStringLiteral("Duplicated %1 note%2").arg(r.added).arg(r.added == 1 ? "" : "s"), "copy");
    return true;
}

bool NoteWorkspace::selectLine(int index) {
    const auto& events = d->doc->sheet().events;
    if (index < 0 || index >= events.size()) return false;
    const QString text = d->doc->state().text;
    const int start = int(text.lastIndexOf(u'\n', std::max(0, events[index].start - 1))) + 1;
    int end = int(text.indexOf(u'\n', events[index].start));
    if (end < 0) end = int(text.size());
    QSet<int> sel;
    for (int i = 0; i < events.size(); ++i) if (events[i].start >= start && events[i].start < end) sel.insert(i);
    d->roll->setSelection(sel, index);
    return !sel.isEmpty();
}

bool NoteWorkspace::selectGroupOf(int index) {
    const auto& pl = d->plan();
    if (index < 0 || index >= pl.notes.size()) return false;
    const DelayProfile& prof = d->profile();
    const QString group = prof.notes.value(pl.notes[index].id).group;
    if (group.isEmpty()) { notifyInfo("That note isn't in a group"); return false; }
    QSet<int> sel;
    for (int i = 0; i < pl.notes.size(); ++i) if (prof.notes.value(pl.notes[i].id).group == group) sel.insert(i);
    d->roll->setSelection(sel, index);
    return true;
}

QStringList NoteWorkspace::curveShapes() { return {"Even", "Slow, then quick", "Quick, then slow", "Eased at both ends"}; }

bool NoteWorkspace::setSelectionSpeed(int percent) {
    if (d->roll->selection().isEmpty()) { notifyInfo("Select notes first"); return false; }
    const int v = percent <= 0 || percent == 100 ? -1 : std::clamp(percent, 10, 1000);
    if (!d->requireEditing()) return false;
    editSelection([v](NoteOverride& o) { o.speedPercent = v; }, "speed");
    return true;
}

bool NoteWorkspace::speedCurve(int fromPercent, int toPercent, int shape) {
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.size() < 2) { notifyInfo("Select two or more notes for a speed curve"); return false; }
    const auto& pl = d->plan();
    const int a = std::clamp(fromPercent, 10, 1000), b = std::clamp(toPercent, 10, 1000);
    return d->editProfile([&](DelayProfile& p) {
        for (int k = 0; k < sel.size(); ++k) {
            const int i = sel[k];
            if (i >= pl.notes.size()) continue;
            const double t = double(k) / (sel.size() - 1);
            const double f = shape == 1 ? t * t : shape == 2 ? 1 - (1 - t) * (1 - t) : shape == 3 ? t * t * (3 - 2 * t) : t;
            const int v = int(std::lround(a + (b - a) * f));
            NoteOverride o = p.notes.value(pl.notes[i].id);
            o.speedPercent = v == 100 ? -1 : v;
            if (o.isEmpty()) p.notes.remove(pl.notes[i].id);
            else p.notes.insert(pl.notes[i].id, o);
        }
    }, "speed curve");
}

QStringList NoteWorkspace::velocityShapes() { return {"Even", "Gentle, then steep", "Steep, then gentle", "Eased at both ends", "Drawn curve"}; }

bool NoteWorkspace::setSelectionVelocity(int velocity) {
    if (d->roll->selection().isEmpty()) { notifyInfo("Select notes first"); return false; }
    const int v = velocity <= 0 ? -1 : std::min(velocity, 127);
    if (!d->requireEditing()) return false;
    editSelection([v](NoteOverride& o) { o.velocity = v; }, "velocity");
    return true;
}

bool NoteWorkspace::velocityCurve(int fromVelocity, int toVelocity, int shape, const QVector<Velocity::Point>& drawn) {
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.size() < 2) { notifyInfo("Select two or more notes for a velocity curve"); return false; }
    if (!d->requireEditing()) return false;
    const auto& pl = d->plan();
    const int a = std::clamp(fromVelocity, 1, 127), b = std::clamp(toVelocity, 1, 127);
    const bool useDrawn = drawn.size() >= 2;
    const bool done = d->editProfile([&](DelayProfile& p) {
        for (int k = 0; k < sel.size(); ++k) {
            const int i = sel[k];
            if (i >= pl.notes.size()) continue;
            const double t = double(k) / (sel.size() - 1);
            const double f = shape == 1 ? t * t : shape == 2 ? 1 - (1 - t) * (1 - t) : shape == 3 ? t * t * (3 - 2 * t) : t;
            const int v = useDrawn ? int(std::lround(Velocity::curveAt(drawn, t))) : int(std::lround(a + (b - a) * f));
            NoteOverride o = p.notes.value(pl.notes[i].id);
            o.velocity = std::clamp(v, 1, 127);
            p.notes.insert(pl.notes[i].id, o);
        }
    }, "velocity curve");
    if (done) toast(QStringLiteral("Velocity curve across %1 notes").arg(sel.size()), "sound");
    return done;
}

bool NoteWorkspace::closerTogether(int percent) {
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.size() < 2) { notifyInfo("Select two or more notes to bring together"); return false; }
    const auto& pl = d->plan();
    const int pct = std::clamp(percent, 5, 400);
    const int global = std::max(1, Preferences::instance().speedPercent());
    const DelayProfile& autoProfile = d->doc->state().automatic;
    const bool done = d->editProfileFor(true, [&](DelayProfile& p) {
        for (int k = 1; k < sel.size(); ++k) {
            const int i = sel[k];
            if (i >= pl.notes.size()) continue;
            NoteOverride o = p.notes.value(pl.notes[i].id);
            const int noteSpeed = autoProfile.effective(pl.notes[i].id).speedPercent;
            const qint64 now = qint64(pl.notes[i].gapMs) * global / 100;
            const qint64 target = now * pct / 100 * (noteSpeed > 0 ? noteSpeed : 100) / 100;
            o.gapMode = NoteOverride::Gap::Fixed;
            o.gapMs = int(std::clamp<qint64>(target, 0, 60000));
            p.notes.insert(pl.notes[i].id, o);
        }
    }, pct < 100 ? "closer together" : "further apart");
    if (done) toast(QStringLiteral("%1 notes %2 in Automatic playback").arg(sel.size()).arg(pct < 100 ? "closer together" : "further apart"), "clock");
    return done;
}

bool NoteWorkspace::setLabel(const QString& text, const QString& kind) {
    if (!d->requireEditing()) return false;
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.isEmpty()) { notifyInfo("Select the notes to label"); return false; }
    const auto& pl = d->plan();
    const int first = sel.first(), last = sel.last();
    DocState s = d->doc->state();
    const int before = int(s.state.labels.size());
    NoteLabel previous;
    for (const NoteLabel& l : s.state.labels) if (l.index == first || l.noteId == pl.notes[first].id) previous = l;
    s.state.labels.erase(std::remove_if(s.state.labels.begin(), s.state.labels.end(), [&](const NoteLabel& l) {
        return l.index == first || l.noteId == pl.notes[first].id;
    }), s.state.labels.end());
    const QString clean = text.simplified().left(60);
    if (!clean.isEmpty()) {
        NoteLabel l;
        l.noteId = pl.notes[first].id;
        l.text = clean;
        l.index = first;
        l.kind = NoteLabel::kinds().contains(kind) ? kind : QString();
        l.manualHumanizer = previous.manualHumanizer;
        l.autoHumanizer = previous.autoHumanizer;
        if (last > first) { l.endNoteId = pl.notes[last].id; l.endIndex = last; }
        s.state.labels << l;
        std::sort(s.state.labels.begin(), s.state.labels.end(), [](const NoteLabel& a, const NoteLabel& b) { return a.index < b.index; });
    }
    if (clean.isEmpty() && int(s.state.labels.size()) == before) return false;
    return d->commit(s, "label");
}

bool NoteWorkspace::groupSelection(const QString& name) {
    const QString clean = name.simplified().left(40);
    const QSet<int> sel = d->roll->selection();
    if (clean.isEmpty() || sel.isEmpty()) return false;
    const auto& pl = d->plan();
    const bool done = d->editProfile([&](DelayProfile& p) {
        if (!p.groups.contains(clean)) p.groups[clean] = DelayGroup{clean, {}};
        for (int i : sel) if (i < pl.notes.size()) p.notes[pl.notes[i].id].group = clean;
    }, "group");
    if (done) toast(QStringLiteral("%1 note%2 in group “%3”").arg(sel.size()).arg(sel.size() == 1 ? "" : "s", clean), "layers");
    return done;
}

bool NoteWorkspace::renameGroup(const QString& from, const QString& to) {
    const QString clean = to.simplified().left(40);
    const DelayProfile& p = d->profile();
    if (!p.groups.contains(from) || clean.isEmpty() || clean == from) return false;
    if (p.groups.contains(clean)) { notifyError(QStringLiteral("There's already a group called “%1”").arg(clean)); return false; }
    const bool done = d->editProfile([&](DelayProfile& pr) {
        DelayGroup g = pr.groups.take(from);
        g.name = clean;
        pr.groups.insert(clean, g);
        for (auto& o : pr.notes) if (o.group == from) o.group = clean;
    }, "rename group");
    if (done && d->editGroup == from) d->editGroup = clean;
    return done;
}

bool NoteWorkspace::ungroup(const QString& name) {
    if (!d->profile().groups.contains(name)) return false;
    const bool done = d->editProfile([&](DelayProfile& pr) {
        pr.groups.remove(name);
        for (auto& o : pr.notes) if (o.group == name) o.group.clear();
    }, "ungroup");
    if (done) { d->editGroup.clear(); toast(QStringLiteral("Group “%1” removed").arg(name), "layers"); }
    return done;
}

void NoteWorkspace::loopSelection() {
    const QList<int> sel = sortedSelection(d->roll->selection());
    if (sel.isEmpty() || !d->roll->playbackShown()) return;
    Autoplayer::instance().setLoop(sel.first(), sel.last());
    toast(QStringLiteral("Looping notes %1 to %2").arg(sel.first() + 1).arg(sel.last() + 1), "repeat");
}

bool NoteWorkspace::selectPhrase(int index) {
    QStringList displays;
    for (const auto& n : d->plan().notes) displays << n.display;
    for (const Timing::Pattern& p : Timing::findPatterns(displays)) {
        int offset = -1;
        for (int s : p.starts) if (index >= s && index < s + p.notes.size()) offset = index - s;
        if (offset < 0) continue;
        QSet<int> sel;
        for (int s : p.starts) for (int k = 0; k < p.notes.size(); ++k) sel.insert(s + k);
        d->roll->setSelection(sel, index);
        toast(QStringLiteral("%1 notes: every “%2”").arg(sel.size()).arg(p.notes.join(' ')), "layers");
        return true;
    }
    notifyInfo("That note isn't part of a repeated phrase");
    return false;
}

QString NoteWorkspace::addBookmark(const QString& name) {
    const auto& pl = d->plan();
    QString why;
    if (!d->doc->editable(&why) || pl.notes.isEmpty()) { notifyInfo("Load a saved sheet to bookmark it"); return {}; }
    auto& ap = Autoplayer::instance();
    const int i = d->roll->primary() >= 0 ? d->roll->primary() : (d->roll->playbackShown() ? std::min(ap.position(), int(pl.notes.size()) - 1) : 0);
    DocState s = d->doc->state();
    Bookmark b{QUuid::createUuid().toString(QUuid::Id128).left(8),
               name.isEmpty() ? QStringLiteral("Note %1").arg(i + 1) : name.simplified().left(60), pl.notes[i].id, i};
    s.state.bookmarks << b;
    std::sort(s.state.bookmarks.begin(), s.state.bookmarks.end(), [](const Bookmark& a, const Bookmark& c) { return a.index < c.index; });
    if (!d->commit(s, "bookmark", false)) return {};
    toast(QStringLiteral("Bookmarked note %1").arg(i + 1), "flag");
    return b.id;
}

void NoteWorkspace::Impl::buildMarks() {
    Library::clearLayout(markBox);
    QString why;
    if (!doc->editable(&why) && !doc->isLive()) { block(markBox)->addWidget(small("Load a sheet to see its sections and bookmarks.")); return; }
    if (doc->isLive() && Autoplayer::instance().sheetId().isEmpty()) { block(markBox)->addWidget(small("Load a saved sheet to bookmark it.")); return; }
    const SheetState s = state();
    const QStringList ids = doc->noteIds();
    auto commitState = [this](const std::function<void(SheetState&)>& fn, const QString& what, bool undoable) {
        DocState st = doc->state();
        fn(st.state);
        QString err;
        if (!doc->editable(&err)) { notifyInfo(err); return; }
        commit(st, what, undoable);
    };

    QVBoxLayout* box = block(markBox, QStringLiteral("Sections and labels"));
    if (s.labels.isEmpty())
        box->addWidget(small(editing ? "None yet. Select notes, then pick a Section (Intro, Verse, Chorus…) or type a Label in the Note tab."
                                         : "None yet. Turn on Edit, select notes and mark them as a section (Intro, Verse, Chorus…)."));
    for (int k = 0; k < s.labels.size(); ++k) {
        const NoteLabel l = s.labels[k];
        int first = int(ids.indexOf(l.noteId));
        if (first < 0) first = std::min(l.index, int(ids.size()) - 1);
        int last = first;
        if (!l.endNoteId.isEmpty()) { last = int(ids.indexOf(l.endNoteId)); if (last < first) last = std::max(first, std::min(l.endIndex, int(ids.size()) - 1)); }
        if (first < 0) continue;
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        auto* chip = new QLabel;
        chip->setFixedSize(16, 10);
        chip->setStyleSheet(QStringLiteral("background:%1;border-radius:2px").arg(sectionColor(l.kind).name()));
        line->addWidget(chip);
        auto* go = new Button(l.text, {}, Button::Ghost, true);
        go->setToolTip(QStringLiteral("Select the labelled notes"));
        QObject::connect(go, &QAbstractButton::clicked, q, [this, first, last] {
            QSet<int> sel;
            for (int i = first; i <= last; ++i) sel.insert(i);
            roll->setSelection(sel, first);
        });
        line->addWidget(go, 1, Qt::AlignLeft);
        QString meta = last > first ? QStringLiteral("notes %1 to %2").arg(first + 1).arg(last + 1) : QStringLiteral("note %1").arg(first + 1);
        if (!l.manualHumanizer.isEmpty() || !l.autoHumanizer.isEmpty()) meta += QStringLiteral(" · own Configuration");
        line->addWidget(makeLabel(meta, 12, QFont::Normal, "3"));
        if (editing) {
            auto* del = new IconButton("x", "Remove label", 26, 13);
            QObject::connect(del, &QAbstractButton::clicked, q, [commitState, k] {
                commitState([k](SheetState& st) { if (k < st.labels.size()) st.labels.removeAt(k); }, "label", true);
            });
            line->addWidget(del);
        }
        box->addLayout(line);
    }

    QHBoxLayout* extras = nullptr;
    box = block(markBox, QStringLiteral("Bookmarks"), &extras);
    auto* add = new Button("Add", "flag", Button::Ghost, true);
    add->setToolTip("Bookmark the selected note (or the next one)");
    QObject::connect(add, &QAbstractButton::clicked, q, [this] { q->addBookmark(); });
    extras->addWidget(add);
    if (s.bookmarks.isEmpty()) box->addWidget(small("No bookmarks yet. Bookmark notes you want to come back to."));
    for (const Bookmark& b : s.bookmarks) {
        int index = int(ids.indexOf(b.noteId));
        if (index < 0) index = std::min(b.index, int(ids.size()) - 1);
        auto* line = new QHBoxLayout;
        line->setSpacing(4);
        auto* go = new Button(b.name, "flag", Button::Ghost, true);
        go->setToolTip(roll->playbackShown() ? QStringLiteral("Play from note %1").arg(index + 1) : QStringLiteral("Show note %1").arg(index + 1));
        QObject::connect(go, &QAbstractButton::clicked, q, [this, index] {
            if (roll->playbackShown()) Autoplayer::instance().seek(index);
            roll->setSelection({index}, index);
        });
        line->addWidget(go, 1, Qt::AlignLeft);
        line->addWidget(makeLabel(QStringLiteral("note %1").arg(index + 1), 12, QFont::Normal, "3"));
        auto* ren = new IconButton("pen", "Rename bookmark", 26, 13);
        QObject::connect(ren, &QAbstractButton::clicked, q, [this, commitState, id = b.id, name = b.name] {
            const auto n = Library::askText(q, "Rename bookmark", "Name", name, "Rename");
            if (!n || n->isEmpty()) return;
            commitState([&](SheetState& st) { for (auto& x : st.bookmarks) if (x.id == id) x.name = n->left(60); }, "bookmark", false);
        });
        auto* del = new IconButton("x", "Delete bookmark", 26, 13);
        QObject::connect(del, &QAbstractButton::clicked, q, [commitState, id = b.id] {
            commitState([&](SheetState& st) {
                st.bookmarks.erase(std::remove_if(st.bookmarks.begin(), st.bookmarks.end(), [&](const Bookmark& x) { return x.id == id; }), st.bookmarks.end());
            }, "bookmark", false);
        });
        line->addWidget(ren);
        line->addWidget(del);
        box->addLayout(line);
    }

    if (!doc->isLive()) { settle(markBox); return; }
    auto& ap = Autoplayer::instance();
    box = block(markBox, QStringLiteral("Loops"), &extras);
    auto* save = new Button("Save current", "save", Button::Ghost, true);
    save->setEnabled(ap.hasLoop());
    save->setToolTip(ap.hasLoop() ? "Keep this loop to use again" : "Set a loop in the Autoplayer or by right-clicking notes first");
    QObject::connect(save, &QAbstractButton::clicked, q, [this, commitState] {
        auto& a = Autoplayer::instance();
        const auto name = Library::askText(q, "Save loop", "Name", QStringLiteral("Notes %1 to %2").arg(a.loopFirst() + 1).arg(a.loopLast() + 1), "Save");
        if (!name || name->isEmpty()) return;
        commitState([&](SheetState& st) { st.loops << SavedLoop{name->left(60), a.loopFirst(), a.loopLast(), a.loopCount()}; }, "loop", false);
        toast("Loop saved", "repeat");
    });
    extras->addWidget(save);
    auto* countLine = new QHBoxLayout;
    countLine->addWidget(makeLabel("Play the loop", 12, QFont::Medium, "2"), 1);
    auto* count = new QSpinBox;
    count->setObjectName("loopCount");
    count->setAccessibleName("Play the loop");
    count->setRange(0, 99);
    count->setValue(ap.loopCount());
    count->setSpecialValueText("Endlessly");
    count->setSuffix(" times");
    count->setButtonSymbols(QAbstractSpinBox::NoButtons);
    count->setFixedWidth(104);
    count->setAlignment(Qt::AlignRight);
    count->setToolTip("How many times the section plays before playback carries on. Endlessly: until you stop or turn the loop off.");
    QObject::connect(count, &QSpinBox::valueChanged, q, [](int v) { Autoplayer::instance().setLoopCount(v); });
    countLine->addWidget(count);
    box->addLayout(countLine);
    if (s.loops.isEmpty()) box->addWidget(small("No saved loops."));
    for (int k = 0; k < s.loops.size(); ++k) {
        const SavedLoop l = s.loops[k];
        auto* line = new QHBoxLayout;
        auto* use = new Button(l.name, "repeat", Button::Ghost, true);
        use->setToolTip("Use this loop");
        QObject::connect(use, &QAbstractButton::clicked, q, [l] {
            auto& a = Autoplayer::instance();
            a.setLoop(l.first, l.last);
            a.setLoopCount(l.count);
            toast(QStringLiteral("Looping notes %1 to %2").arg(l.first + 1).arg(l.last + 1), "repeat");
        });
        line->addWidget(use, 1, Qt::AlignLeft);
        line->addWidget(makeLabel(QStringLiteral("%1 to %2%3").arg(l.first + 1).arg(l.last + 1).arg(l.count ? QStringLiteral(" · ×%1").arg(l.count) : QString()),
                                  12, QFont::Normal, "3"));
        auto* del = new IconButton("x", "Delete saved loop", 26, 13);
        QObject::connect(del, &QAbstractButton::clicked, q, [commitState, k] {
            commitState([k](SheetState& st) { if (k < st.loops.size()) st.loops.removeAt(k); }, "loop", false);
        });
        line->addWidget(del);
        box->addLayout(line);
    }
    settle(markBox);
}

void NoteWorkspace::Impl::buildDiagnostics() {
    diagStale = false;
    Library::clearLayout(diagBox);
    findings.clear();
    const auto& pl = plan();
    const auto& sheet = doc->sheet();
    if (pl.notes.isEmpty()) { block(diagBox)->addWidget(small("Load a sheet to analyse it.")); return; }
    auto finding = [this](const QString& title, const QString& detail, int jumpTo = -1, QWidget* picture = nullptr) {
        findings << title + ": " + detail;
        QHBoxLayout* extras = nullptr;
        QVBoxLayout* box = block(diagBox, title, &extras);
        box->setContentsMargins(16, 10, 16, 14);
        if (jumpTo >= 0) {
            auto* show = new Button(QStringLiteral("Show note %1").arg(jumpTo + 1), "arrow-up-right", Button::Ghost, true);
            QObject::connect(show, &QAbstractButton::clicked, q, [this, jumpTo] { roll->setSelection({jumpTo}, jumpTo); });
            extras->addWidget(show);
        }
        box->addWidget(picture ? picture : small(detail, "2"));
    };
    int chords = 0, runs = 0, keys = 0;
    QVector<int> octaves(6, 0);
    for (const auto& e : sheet.events) {
        runs += e.run;
        chords += !e.run && !e.steps.isEmpty() && e.steps.first().keys.size() > 1;
        for (const auto& s : e.steps)
            for (QChar c : s.keys) {
                ++keys;
                const int p = Notation::pitchOf(c);
                if (p >= 0) ++octaves[std::min(5, p / 12)];
            }
    }
    finding("Notes", QStringLiteral("%1 notes: %2 single, %3 chords, %4 runs · %5 keys in all")
                         .arg(sheet.events.size()).arg(sheet.events.size() - chords - runs).arg(chords).arg(runs).arg(keys));
    QStringList dist;
    for (int o = 0; o < 6; ++o) if (octaves[o]) dist << QStringLiteral("C%1: %2%").arg(o + 2).arg(qRound(100.0 * octaves[o] / std::max(1, keys)));
    finding("Range", dist.join(QStringLiteral(" · ")), -1, new OctaveBars(octaves));
    QVector<int> gaps;
    for (const auto& n : pl.notes) if (n.index > 0) gaps << n.gapMs;
    if (!gaps.isEmpty()) {
        QVector<int> sorted = gaps;
        std::sort(sorted.begin(), sorted.end());
        const int median = std::max(1, sorted[sorted.size() / 2]);
        int longest = 1;
        for (int i = 1; i < pl.notes.size(); ++i) if (pl.notes[i].gapMs > pl.notes[longest].gapMs) longest = i;
        int odd = 0;
        for (int g : gaps) odd += g > median * 3 || g * 3 < median;
        finding("Timing", QStringLiteral("Typically %1 ms between notes. The longest wait is %2 ms, before note %3. %4")
                              .arg(median).arg(pl.notes[longest].gapMs).arg(longest + 1)
                              .arg(odd ? QStringLiteral("%1 gap%2 are far from the usual.").arg(odd).arg(odd == 1 ? "" : "s")
                                       : QStringLiteral("No unusual gaps.")), longest);
        int best = 0, bestAt = 0;
        for (int i = 0, j = 0; i < pl.notes.size(); ++i) {
            while (pl.notes[i].startMs - pl.notes[j].startMs > 2000) ++j;
            if (i - j + 1 > best) { best = i - j + 1; bestAt = j; }
        }
        finding("Busiest moment", QStringLiteral("%1 notes within two seconds, from note %2").arg(best).arg(bestAt + 1), bestAt);
    }
    QStringList displays;
    for (const auto& n : pl.notes) displays << n.display;
    const QVector<Timing::Pattern> patterns = Timing::findPatterns(displays);
    if (!patterns.isEmpty()) {
        const Timing::Pattern& top = patterns.first();
        finding("Repeated phrases", QStringLiteral("%1 found. The most common is “%2”, %3 times").arg(patterns.size()).arg(top.notes.join(' ')).arg(top.starts.size()),
                top.starts.first());
    } else {
        finding("Repeated phrases", "No phrase of three or more notes repeats");
    }
    finding("Settings", QStringLiteral("Manual: %1, %2 note setting%3 · Automatic: %4, %5 note setting%6")
                            .arg(HumanizerStore::instance().manual().name).arg(doc->state().manual.notes.size()).arg(doc->state().manual.notes.size() == 1 ? "" : "s")
                            .arg(HumanizerStore::instance().automatic().name).arg(doc->state().automatic.notes.size())
                            .arg(doc->state().automatic.notes.size() == 1 ? "" : "s"));
    if (sheet.issues.isEmpty()) finding("Notation", "No problems found");
    else finding("Notation", QStringLiteral("%1 error%2, %3 warning%4 · first: %5").arg(sheet.errorCount()).arg(sheet.errorCount() == 1 ? "" : "s")
                                 .arg(sheet.warningCount()).arg(sheet.warningCount() == 1 ? "" : "s").arg(Notation::describe(sheet.issues.first())));
    settle(diagBox);
}
