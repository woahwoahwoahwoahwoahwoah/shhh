#include "QueuePanel.h"
#include "Controls.h"
#include "Feedback.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/SheetStore.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QVBoxLayout>
#include <algorithm>

namespace {
// How far the playing sheet is: a thin rounded bar.
class ProgressStrip : public QWidget {
public:
    ProgressStrip() { setFixedHeight(4); }
    void setValue(double v) {
        v = std::clamp(v, 0.0, 1.0);
        if (std::abs(v - m_value) < 0.0005) return;
        m_value = v;
        update();
    }
    double value() const { return m_value; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF r(0, 0, width(), height());
        p.setPen(Qt::NoPen);
        p.setBrush(t.raised);
        p.drawRoundedRect(r, 2, 2);
        if (m_value > 0) {
            p.setBrush(t.accent);
            p.drawRoundedRect(QRectF(0, 0, std::max(4.0, width() * m_value), height()), 2, 2);
        }
    }
private:
    double m_value = 0;
};

// One sheet waiting: its grip (drag it to another place), its number, its name, and an x.
class QueueRow : public QWidget {
public:
    QueueRow(int index, const QString& name, int count) : m_index(index) {
        setObjectName(QStringLiteral("queue-%1").arg(index));
        setAttribute(Qt::WA_Hover);
        setMinimumHeight(30);
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(4, 0, 2, 0);
        h->setSpacing(6);
        m_grip = new QLabel;
        m_grip->setObjectName("queueGrip");
        m_grip->setPixmap(Icons::pixmap("grip", Theme::p().text3, 14));
        m_grip->setCursor(Qt::OpenHandCursor);
        m_grip->setToolTip("Drag to move it in the queue");
        h->addWidget(m_grip);
        auto* number = makeLabel(QString::number(index + 1), 12, QFont::Medium, "3");
        number->setMinimumWidth(16);
        number->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        h->addWidget(number);
        auto* title = makeLabel(name, 13, QFont::Normal, "1");
        title->setToolTip(name);
        title->setMinimumWidth(40);
        title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        h->addWidget(title, 1);
        auto* remove = new IconButton("x", "Take it out of the queue", 24, 12);
        remove->setObjectName("queueRemove");
        QObject::connect(remove, &QAbstractButton::clicked, this, [index] { Autoplayer::instance().removeFromQueue(index); });
        h->addWidget(remove);
        Q_UNUSED(count);
    }
    int index() const { return m_index; }
protected:
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) m_pressAt = e->position().toPoint();
        QWidget::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        // Dragged far enough (from anywhere on the row but its x): it moves.
        if (!(e->buttons() & Qt::LeftButton) || m_pressAt.isNull()
            || (e->position().toPoint() - m_pressAt).manhattanLength() < QApplication::startDragDistance())
            return;
        m_pressAt = {};
        auto* mime = new QMimeData;
        mime->setData(QueuePanel::kRowMime, QByteArray::number(m_index));
        auto* drag = new QDrag(this);
        drag->setMimeData(mime);
        drag->setPixmap(grab());
        drag->setHotSpot(e->position().toPoint());
        drag->exec(Qt::MoveAction);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        m_pressAt = {};
        QWidget::mouseReleaseEvent(e);
    }
    void enterEvent(QEnterEvent* e) override { setCursor(Qt::OpenHandCursor); QWidget::enterEvent(e); }
    void paintEvent(QPaintEvent*) override {
        if (!underMouse()) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::p().hover);
        p.drawRoundedRect(QRectF(rect()), 6, 6);
    }
private:
    int m_index;
    QPoint m_pressAt;
    QLabel* m_grip;
};

// The rows, taking drops: a line shows where the dragged sheet will go.
class QueueList : public QWidget {
public:
    explicit QueueList(QueuePanel* panel) : m_panel(panel) { setAcceptDrops(true); }
    QList<QueueRow*> queueRows() const {
        QList<QueueRow*> out;
        for (QObject* o : children()) if (auto* r = dynamic_cast<QueueRow*>(o)) out << r;
        return out;
    }
    int beforeAt(int y) const {
        const QList<QueueRow*> rows = queueRows();
        int before = 0;
        for (QueueRow* r : rows) if (y > r->geometry().center().y()) before = std::max(before, r->index() + 1);
        return before;
    }
protected:
    void dragEnterEvent(QDragEnterEvent* e) override {
        if (e->mimeData()->hasFormat(QueuePanel::kRowMime)) e->acceptProposedAction();
    }
    void dragMoveEvent(QDragMoveEvent* e) override {
        if (!e->mimeData()->hasFormat(QueuePanel::kRowMime)) return;
        e->acceptProposedAction();
        const int before = beforeAt(int(e->position().y()));
        if (before != m_before) { m_before = before; update(); }
    }
    void dragLeaveEvent(QDragLeaveEvent*) override { m_before = -1; update(); }
    void dropEvent(QDropEvent* e) override {
        const QByteArray data = e->mimeData()->data(QueuePanel::kRowMime);
        bool ok = false;
        const int from = data.toInt(&ok);
        const int before = beforeAt(int(e->position().y()));
        m_before = -1;
        update();
        if (!ok) return;
        e->acceptProposedAction();
        QPointer<QueuePanel> panel = m_panel;
        // After the drag has ended: the rows are rebuilt by the move.
        QMetaObject::invokeMethod(this, [panel, from, before] { if (panel) panel->dropRow(from, before); }, Qt::QueuedConnection);
    }
    void paintEvent(QPaintEvent*) override {
        if (m_before < 0) return;
        const QList<QueueRow*> rows = queueRows();
        double y = 0;
        for (QueueRow* r : rows) {
            if (r->index() == m_before) { y = r->geometry().top() - 1; break; }
            y = r->geometry().bottom() + 1;
        }
        QPainter p(this);
        p.fillRect(QRectF(4, y - 1, width() - 8, 2), Theme::p().accent);
    }
private:
    QueuePanel* m_panel;
    int m_before = -1;
};
}

QueuePanel::QueuePanel(QWidget* parent) : QWidget(parent) {
    setObjectName("queuePanel");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    // Header: Queue · its count, whether it moves on by itself, Add and Clear.
    auto* head = new QHBoxLayout;
    head->setSpacing(6);
    m_title = makeLabel("Queue", 12, QFont::Medium, "2");
    head->addWidget(m_title);
    m_count = makeLabel("", 12, QFont::Normal, "3");
    m_count->setObjectName("queueCount");
    head->addWidget(m_count);
    head->addStretch();
    m_advance = new Toggle(Autoplayer::instance().queueAdvances());
    m_advance->setObjectName("queueAdvance");
    m_advance->setToolTip("On: when a sheet finishes, the next one in the queue starts by itself · Off: the queue waits until you press Next");
    connect(m_advance, &QAbstractButton::toggled, this, [](bool on) {
        Autoplayer::instance().setQueueAdvances(on);
        toast(on ? "The queue moves on by itself" : "The queue waits for Next after each sheet", "list");
    });
    head->addWidget(makeLabel("Auto", 12, QFont::Normal, "3"));
    head->addWidget(m_advance);
    auto* add = new IconButton("plus", "Add a sheet to the queue", 28, 14);
    add->setObjectName("queueAdd");
    connect(add, &QAbstractButton::clicked, this, [this, add] {
        Menu m(this);
        const auto& sheets = SheetStore::instance().all();
        int shown = 0;
        for (const auto& s : sheets) {
            if (++shown > 40) break;
            m.add(s.name, "sheets", {}, [id = s.id, name = s.name] {
                Autoplayer::instance().enqueue(id);
                toast(QStringLiteral("“%1” added to the queue").arg(name), "list");
            });
        }
        if (sheets.isEmpty()) m.add("No sheets in your library yet", {}, {}, {})->setEnabled(false);
        if (sheets.size() > 40) {
            m.addSeparator();
            m.add(QStringLiteral("All %1 sheets… (Add to queue in a sheet's menu)").arg(sheets.size()), "sheets", {}, [] { navigateTo("sheets"); });
        }
        m.popupBelow(add, true);
    });
    head->addWidget(add);
    m_clear = new IconButton("trash", "Clear the queue", 28, 14);
    m_clear->setObjectName("queueClear");
    connect(m_clear, &QAbstractButton::clicked, this, [] {
        Autoplayer::instance().clearQueue();
        toast("Queue cleared", "trash");
    });
    head->addWidget(m_clear);
    v->addLayout(head);

    // Now playing: its name, where it is, and Previous / Next.
    m_now = new QWidget;
    m_now->setObjectName("queueNow");
    auto* nv = new QVBoxLayout(m_now);
    nv->setContentsMargins(10, 8, 6, 8);
    nv->setSpacing(5);
    auto* nh = new QHBoxLayout;
    nh->setSpacing(4);
    auto* names = new QVBoxLayout;
    names->setSpacing(1);
    auto* caption = makeLabel("NOW PLAYING", 10, QFont::DemiBold, "3", false, false, 0.8);
    names->addWidget(caption);
    m_nowName = makeLabel("", 13, QFont::Medium, "1");
    m_nowName->setObjectName("queueNowName");
    m_nowName->setMinimumWidth(40);
    m_nowName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    names->addWidget(m_nowName);
    nh->addLayout(names, 1);
    m_prev = new IconButton("skip-back", "Previous sheet in the queue", 28, 14);
    m_prev->setObjectName("queuePrevious");
    connect(m_prev, &QAbstractButton::clicked, this, [] {
        QString err;
        if (!Autoplayer::instance().playPreviousInQueue(&err)) notifyError(err);
    });
    m_next = new IconButton("skip-forward", "Next sheet in the queue", 28, 14);
    m_next->setObjectName("queuePlay");
    connect(m_next, &QAbstractButton::clicked, this, [] {
        QString err;
        if (!Autoplayer::instance().playNextInQueue(&err)) notifyError(err);
    });
    nh->addWidget(m_prev);
    nh->addWidget(m_next);
    nv->addLayout(nh);
    auto* strip = new ProgressStrip;
    strip->setObjectName("queueProgress");
    m_bar = strip;
    nv->addWidget(m_bar);
    m_nowState = makeLabel("", 11, QFont::Normal, "3");
    m_nowState->setObjectName("queueNowState");
    nv->addWidget(m_nowState);
    v->addWidget(m_now);

    // Up next.
    m_list = new QueueList(this);
    m_list->setObjectName("queue");
    m_rows = new QVBoxLayout(m_list);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(1);
    v->addWidget(m_list);
    m_empty = makeLabel("Queue sheets to play them one after another: when one finishes, the next starts by itself.", 12, QFont::Normal, "3", true);
    v->addWidget(m_empty);

    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::queueChanged, this, [this] { rebuild(); refreshNow(); });
    connect(&ap, &Autoplayer::sheetChanged, this, &QueuePanel::refreshNow);
    connect(&ap, &Autoplayer::stateChanged, this, &QueuePanel::refreshNow);
    connect(&ap, &Autoplayer::progressChanged, this, &QueuePanel::refreshNow);
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] { rebuild(); refreshNow(); });
    connect(&Theme::instance(), &Theme::changed, this, [this] { rebuild(); });
    rebuild();
    refreshNow();
}

bool QueuePanel::dropRow(int from, int before) {
    const int count = int(Autoplayer::instance().queue().size());
    if (from < 0 || from >= count) return false;
    before = std::clamp(before, 0, count);
    const int to = before > from ? before - 1 : before;
    if (to == from) return false;
    Autoplayer::instance().moveInQueue(from, to);
    return true;
}

void QueuePanel::rebuild() {
    auto& ap = Autoplayer::instance();
    while (QLayoutItem* it = m_rows->takeAt(0)) {
        if (QWidget* w = it->widget()) { w->hide(); w->deleteLater(); }
        delete it;
    }
    const QStringList q = ap.queue();
    int shown = 0;
    for (int i = 0; i < q.size(); ++i) {
        const SheetEntry* e = SheetStore::instance().find(q[i]);
        if (!e) continue;
        m_rows->addWidget(new QueueRow(i, e->name, int(q.size())));
        ++shown;
    }
    m_list->setVisible(shown > 0);
    m_empty->setVisible(q.isEmpty());
    m_count->setText(q.isEmpty() ? QString() : QStringLiteral("· %1 up next").arg(q.size()));
    m_clear->setEnabled(!q.isEmpty() || !ap.queuePlayed().isEmpty());
    if (m_advance->isChecked() != ap.queueAdvances()) m_advance->setCheckedSilently(ap.queueAdvances());
}

void QueuePanel::refreshNow() {
    auto& ap = Autoplayer::instance();
    const bool loaded = !ap.sheetId().isEmpty();
    const bool queueUsed = !ap.queue().isEmpty() || !ap.queuePlayed().isEmpty();
    m_now->setVisible(loaded && queueUsed);
    m_prev->setEnabled(!ap.queuePlayed().isEmpty());
    m_next->setEnabled(!ap.queue().isEmpty());
    if (!loaded) return;
    m_nowName->setText(ap.sheetName());
    m_nowName->setToolTip(ap.sheetName());
    const int total = ap.total(), pos = std::clamp(ap.position(), 0, std::max(0, total));
    const bool finished = ap.state() == Autoplayer::State::Finished;
    static_cast<ProgressStrip*>(m_bar)->setValue(total > 0 ? (finished ? 1.0 : double(pos) / total) : 0.0);
    QString state;
    switch (ap.state()) {
    case Autoplayer::State::Active: state = QStringLiteral("Playing"); break;
    case Autoplayer::State::Paused: state = QStringLiteral("Paused"); break;
    case Autoplayer::State::Finished: state = QStringLiteral("Finished"); break;
    case Autoplayer::State::Stopped: state = QStringLiteral("Ready"); break;
    }
    m_nowState->setText(finished ? state : QStringLiteral("%1 · note %2 of %3").arg(state).arg(std::min(pos + 1, total)).arg(total));
}
