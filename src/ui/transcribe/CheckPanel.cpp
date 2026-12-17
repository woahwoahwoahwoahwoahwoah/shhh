#include "CheckPanel.h"
#include "TranscribeWidgets.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

#include <QEvent>
#include <QResizeEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollBar>
#include <QVBoxLayout>
#include <algorithm>

namespace TranscribeUi {

namespace {
constexpr int kPage = 40;            // suggestions made into rows at a time
constexpr int kListHeight = 360;     // then the list scrolls

// As tall as what it holds, up to kListHeight.
class ListScroll : public SteadyScroll {
public:
    ListScroll() {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        viewport()->setAutoFillBackground(false);
        setAutoFillBackground(false);
        verticalScrollBar()->setSingleStep(24);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override {
        if (!widget()) return {0, 0};
        const int w = std::max(200, viewport()->width());
        const int h = widget()->layout() && widget()->layout()->hasHeightForWidth() ? widget()->layout()->totalHeightForWidth(w) : widget()->sizeHint().height();
        return {w, std::min(kListHeight, h)};
    }
    QSize minimumSizeHint() const override { return {160, sizeHint().height()}; }
protected:
    void resizeEvent(QResizeEvent* e) override {
        SteadyScroll::resizeEvent(e);
        if (e->size().width() != e->oldSize().width()) updateGeometry();
    }
    bool eventFilter(QObject* o, QEvent* e) override {
        if (o == widget() && e->type() == QEvent::LayoutRequest) updateGeometry();
        return SteadyScroll::eventFilter(o, e);
    }
};
} // namespace

CheckPanel::CheckPanel(const QString& name, const QString& about, QWidget* parent) : QWidget(parent), m_name(name) {
    setObjectName(name + QStringLiteral("Check"));
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* card = new Card(QMargins(18, 14, 18, 14), false, 10);
    outer->addWidget(card);

    auto* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(new IconTile("check-circle", 32, 17), 0, Qt::AlignTop);
    auto* words = new QVBoxLayout;
    words->setSpacing(3);
    words->addWidget(label(QStringLiteral("Advanced Auto-Check Notes"), 14, QFont::DemiBold));
    words->addWidget(label(about, 12, QFont::Normal, "2", true));
    head->addLayout(words, 1);
    card->body()->addLayout(head);

    auto* actions = new ChipFlow;
    actions->setSpacing(10, 8);
    m_check = new Button(QStringLiteral("Check notes"), "search", Button::Secondary, true);
    m_check->setObjectName(name + QStringLiteral("CheckNotes"));
    m_cancel = new Button(QStringLiteral("Cancel"), "x", Button::Ghost, true);
    m_cancel->setObjectName(name + QStringLiteral("CheckCancel"));
    m_applyLikely = new Button({}, "check", Button::Primary, true);
    m_applyLikely->setObjectName(name + QStringLiteral("CheckApplyLikely"));
    m_applyLikely->setToolTip(QStringLiteral("Makes every change marked Likely, in one step: Undo brings the notes back"));
    actions->add(m_check);
    actions->add(m_cancel);
    actions->add(m_applyLikely);
    auto* after = new QWidget;
    auto* ah = new QHBoxLayout(after);
    ah->setContentsMargins(4, 0, 0, 0);
    ah->setSpacing(8);
    m_automatic = new Toggle(false);
    m_automatic->setObjectName(name + QStringLiteral("CheckAutomatic"));
    m_automatic->setAccessibleName(QStringLiteral("Check after each reading"));
    ah->addWidget(m_automatic);
    ah->addWidget(label(QStringLiteral("Check after each reading"), 12, QFont::Medium, "2"));
    after->setToolTip(QStringLiteral("Looks the notes over as soon as they're read. It only suggests: nothing is changed until you apply it"));
    actions->add(after);
    card->body()->addWidget(actions);

    m_progress = new ProgressLine;
    m_progress->setObjectName(name + QStringLiteral("CheckProgress"));
    card->body()->addWidget(m_progress);
    m_summary = label({}, 12, QFont::Medium, "2", true);
    m_summary->setObjectName(name + QStringLiteral("CheckSummary"));
    card->body()->addWidget(m_summary);

    m_results = new QWidget;
    auto* rv = new QVBoxLayout(m_results);
    rv->setContentsMargins(0, 0, 0, 0);
    rv->setSpacing(8);
    m_filter = new SegmentedControl({"All", "Likely", "Possible"}, 0);
    m_filter->setObjectName(name + QStringLiteral("CheckFilter"));
    m_filter->setOptionTips({QStringLiteral("Everything found"), QStringLiteral("Backed by clear evidence"), QStringLiteral("Worth a look: the evidence is weaker")});
    rv->addWidget(m_filter, 0, Qt::AlignLeft);
    auto* scroll = new ListScroll;
    m_scroll = scroll;
    m_list = new QWidget;
    m_rows = new QVBoxLayout(m_list);
    m_rows->setContentsMargins(0, 0, 8, 0);
    m_rows->setSpacing(0);
    scroll->setWidget(m_list);
    rv->addWidget(scroll);
    card->body()->addWidget(m_results);

    connect(m_check, &QAbstractButton::clicked, this, &CheckPanel::check);
    connect(m_cancel, &QAbstractButton::clicked, this, &CheckPanel::cancel);
    connect(m_applyLikely, &QAbstractButton::clicked, this, &CheckPanel::applyLikely);
    connect(m_automatic, &QAbstractButton::toggled, this, &CheckPanel::automaticChanged);
    connect(m_filter, &SegmentedControl::changed, this, [this] { m_shown = 0; rebuildList(); });
    refresh();
}

void CheckPanel::setAutomatic(bool on) { m_automatic->setCheckedSilently(on); }
bool CheckPanel::automatic() const { return m_automatic->isChecked(); }
QString CheckPanel::summary() const { return m_summary->text(); }

void CheckPanel::reset() {
    m_state = State::Idle;
    m_all.clear();
    m_shown = 0;
    m_filter->setIndex(0, false);
    m_summary->clear();
    refresh();
}

void CheckPanel::setChecking(double progress) {
    if (m_state != State::Checking) {
        m_state = State::Checking;
        m_summary->setText(QStringLiteral("Looking the notes over…"));
        refresh();
    }
    m_progress->setValue(std::clamp(progress, 0.0, 1.0));
}

void CheckPanel::setProblem(const QString& text) {
    m_state = State::Problem;
    m_all.clear();
    m_summary->setText(text);
    refresh();
}

void CheckPanel::setResults(const QVector<Suggestion>& all) {
    const bool first = m_state != State::Results;
    m_state = State::Results;
    m_all = all;
    const int likely = int(std::count_if(all.begin(), all.end(), [](const Suggestion& s) { return s.likely; })), possible = int(all.size()) - likely;
    if (all.isEmpty())
        m_summary->setText(first ? QStringLiteral("Nothing to suggest: what could be compared agrees with the notes. Worth a listen all the same; a check can't catch everything.")
                                 : QStringLiteral("All suggestions are dealt with."));
    else
        m_summary->setText(QStringLiteral("%1 suggestion%2: %3 likely, %4 possible. Nothing changes until you apply it.")
                               .arg(all.size()).arg(all.size() == 1 ? "" : "s").arg(likely).arg(possible));
    m_applyLikely->setText(likely == 1 ? QStringLiteral("Apply the likely one") : QStringLiteral("Apply all %1 likely").arg(likely));
    m_applyLikely->updateGeometry();
    if (first) { m_shown = 0; m_filter->setIndex(0, false); }
    refresh();
    rebuildList();
}

void CheckPanel::refresh() {
    const bool checking = m_state == State::Checking, results = m_state == State::Results;
    m_check->setVisible(!checking);
    m_check->setText(m_state == State::Idle || m_state == State::Problem ? QStringLiteral("Check notes") : QStringLiteral("Check again"));
    m_check->updateGeometry();
    m_cancel->setVisible(checking);
    m_progress->setVisible(checking);
    m_applyLikely->setVisible(results && std::any_of(m_all.cbegin(), m_all.cend(), [](const Suggestion& s) { return s.likely; }));
    m_summary->setVisible(!m_summary->text().isEmpty());
    m_results->setVisible(results && !m_all.isEmpty());
}

QWidget* CheckPanel::row(const Suggestion& s) {
    auto* w = new QWidget;
    w->setObjectName(QStringLiteral("%1Suggestion").arg(m_name));
    w->setProperty("suggestion", s.id);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 10, 0, 10);
    v->setSpacing(5);
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    auto* tag = new Tag(s.likely ? QStringLiteral("Likely") : QStringLiteral("Possible"), s.likely ? Tag::Success : Tag::Warning, true);
    top->addWidget(tag, 0, Qt::AlignTop);
    // (Level with the tag, whatever room there is: height to spare goes below the row, not into its lines.)
    auto* title = label(s.title, 13, QFont::DemiBold, nullptr, true);
    auto* where = label(s.where, 12, QFont::Medium, "3");
    for (QLabel* l : {title, where}) { l->setAlignment(Qt::AlignLeft | Qt::AlignTop); l->setContentsMargins(0, 2, 0, 0); }
    top->addWidget(title, 1);
    top->addWidget(where, 0, Qt::AlignTop);
    v->addLayout(top);
    v->addWidget(label(s.why, 12, QFont::Normal, "2", true));
    auto* buttons = new ChipFlow;
    buttons->setSpacing(6, 6);
    auto* apply = new Button(s.fix, "check", Button::Secondary, true);
    apply->setObjectName(m_name + QStringLiteral("SuggestionApply"));
    auto* show = new Button(QStringLiteral("Show"), "eye", Button::Ghost, true);
    show->setObjectName(m_name + QStringLiteral("SuggestionShow"));
    auto* skip = new Button(QStringLiteral("Skip"), "x", Button::Ghost, true);
    skip->setObjectName(m_name + QStringLiteral("SuggestionSkip"));
    skip->setToolTip(QStringLiteral("Leave the notes as they are and take this off the list"));
    for (Button* b : {apply, show, skip}) buttons->add(b);
    v->addWidget(buttons);
    v->addStretch(1);
    // (Later: what they do takes this very row away.)
    const int id = s.id;
    connect(apply, &QAbstractButton::clicked, this, [this, id] { emit this->apply(id); }, Qt::QueuedConnection);
    connect(show, &QAbstractButton::clicked, this, [this, id] { emit lookAt(id); }, Qt::QueuedConnection);
    connect(skip, &QAbstractButton::clicked, this, [this, id] { emit this->skip(id); }, Qt::QueuedConnection);
    return w;
}

void CheckPanel::rebuildList() {
    auto* bar = static_cast<QScrollArea*>(m_scroll)->verticalScrollBar();
    const int at = bar->value();
    m_more = nullptr;
    while (QLayoutItem* i = m_rows->takeAt(0)) {
        if (QWidget* w = i->widget()) { w->hide(); w->deleteLater(); }
        delete i;
    }
    QVector<const Suggestion*> chosen;
    for (const Suggestion& s : m_all) if (m_filter->index() == 0 || s.likely == (m_filter->index() == 1)) chosen << &s;
    m_shown = std::min(int(chosen.size()), std::max(kPage, m_shown));
    for (int i = 0; i < m_shown; ++i) {
        if (i) m_rows->addWidget(new Divider);
        m_rows->addWidget(row(*chosen[i]));
    }
    if (chosen.isEmpty()) {
        auto* none = label(m_filter->index() == 1 ? QStringLiteral("None of these is likely: look at the possible ones.") : QStringLiteral("None of these is only possible: they're all likely."), 12, QFont::Normal, "3", true);
        none->setContentsMargins(0, 8, 0, 8);
        m_rows->addWidget(none);
    }
    if (m_shown < chosen.size()) {
        m_more = new Button(QStringLiteral("Show more (%1 left)").arg(chosen.size() - m_shown), "chevron-down", Button::Ghost, true);
        m_more->setObjectName(m_name + QStringLiteral("CheckMore"));
        connect(m_more, &QAbstractButton::clicked, this, [this] { m_shown += kPage; rebuildList(); }, Qt::QueuedConnection);
        m_rows->addWidget(m_more, 0, Qt::AlignLeft);
    }
    m_rows->addStretch(1);
    m_list->updateGeometry();
    m_scroll->updateGeometry();
    m_rows->activate();
    bar->setValue(std::min(at, bar->maximum()));
}

} // namespace TranscribeUi
