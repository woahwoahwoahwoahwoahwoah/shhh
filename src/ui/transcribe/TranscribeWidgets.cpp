#include "TranscribeWidgets.h"
#include "core/Bus.h"
#include "ui/Icons.h"
#include "ui/components/Controls.h"
#include "ui/library/LibraryWidgets.h"
#include "ui/Theme.h"
#include "ui/Glass.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QVBoxLayout>
#include <algorithm>

namespace TranscribeUi {

using Transcribe::StageState;

QLabel* label(const QString& text, int px, QFont::Weight weight, const char* tone, bool wrap) {
    auto* l = new QLabel(text);
    l->setFont(uiFont(px, weight));
    if (tone) l->setProperty("tone", tone);
    l->setWordWrap(wrap);
    l->setTextInteractionFlags(Qt::NoTextInteraction);
    return l;
}

void addSheetButtons(QHBoxLayout* row, QWidget* owner, const std::function<QString()>& sheet, bool brief) {
    auto* play = new Button(QStringLiteral("Play in Autoplayer"), "play", Button::Secondary, true);
    auto* viewer = new Button(QStringLiteral("Visual Viewer"), "eye", Button::Secondary, true);
    auto* sheets = new Button(QStringLiteral("Open in Sheets"), "sheets", Button::Secondary, true);
    play->setToolTip(QStringLiteral("Load the sheet into the Autoplayer"));
    viewer->setToolTip(QStringLiteral("See and edit its notes in the Visual Viewer"));
    sheets->setToolTip(QStringLiteral("Open it in the Sheet Editor"));
    QObject::connect(play, &QAbstractButton::clicked, owner, [owner, sheet] { Library::loadIntoAutoplayer(sheet(), owner); });
    QObject::connect(viewer, &QAbstractButton::clicked, owner, [owner, sheet] { if (Library::loadIntoAutoplayer(sheet(), owner, false)) navigateTo("viewer"); });
    QObject::connect(sheets, &QAbstractButton::clicked, owner, [sheet] { const QString id = sheet(); navigateTo("sheets"); emit Bus::instance().openSheet(id); });
    if (brief) viewer->hide();
    row->addWidget(play);
    row->addWidget(viewer);
    row->addWidget(sheets);
}

ClickLabel::ClickLabel(const QString& text, std::function<void()> onClick) : m_onClick(std::move(onClick)) {
    setText(text);
    setWordWrap(true);
    setFont(uiFont(12));
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    showFocus(this, 5);
}
void ClickLabel::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && rect().contains(e->position().toPoint()) && m_onClick) m_onClick();
}
void ClickLabel::keyPressEvent(QKeyEvent* e) {
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter || e->key() == Qt::Key_Space) && m_onClick) m_onClick();
    else QLabel::keyPressEvent(e);
}
void ClickLabel::enterEvent(QEnterEvent*) { QFont f = font(); f.setUnderline(true); setFont(f); }
void ClickLabel::leaveEvent(QEvent*) { QFont f = font(); f.setUnderline(false); setFont(f); }

DropZone::DropZone(QWidget* parent) : QWidget(parent) { setMinimumHeight(210); }
void DropZone::setHot(bool on) {
    if (m_hot == on) return;
    m_hot = on;
    update();
}
void DropZone::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    p.setBrush(m_hot ? withAlpha(t.accent, 0.10) : Glass::instance().surface(t.panel, Glass::Layer::Card, this));
    QPen pen(m_hot ? t.accent : t.borderStrong, m_hot ? 2.0 : 1.4, Qt::DashLine);
    pen.setDashPattern({5, 4});
    p.setPen(pen);
    const double corner = cornerFor(this, Corner::Card, 14) * t.radius;
    p.drawRoundedRect(r, corner, corner);
}

ProgressLine::ProgressLine() { setFixedHeight(4); }
void ProgressLine::setValue(double v) { m_value = std::clamp(v, 0.0, 1.0); update(); }
void ProgressLine::setFailed(bool on) { m_failed = on; update(); }
void ProgressLine::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r(0, 0, width(), height());
    p.setPen(Qt::NoPen);
    p.setBrush(t.raised);
    const double corner = cornerFor(this, 1, 4);
    p.drawRoundedRect(r, corner, corner);
    if (m_value <= 0) return;
    p.setBrush(m_failed ? t.danger : t.accent);
    p.drawRoundedRect(QRectF(0, 0, std::max(r.height(), r.width() * m_value), r.height()), corner, corner);
}

StageRow::StageRow(const QString& title) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 4, 0, 4);
    h->setSpacing(12);
    m_icon = new QWidget;
    m_icon->setFixedSize(22, 22);
    m_icon->installEventFilter(this);
    h->addWidget(m_icon, 0, Qt::AlignTop);
    auto* v = new QVBoxLayout;
    v->setSpacing(1);
    m_title = label(title, 13, QFont::DemiBold);
    m_detail = label({}, 12, QFont::Normal, "3", true);
    v->addWidget(m_title);
    v->addWidget(m_detail);
    h->addLayout(v, 1);
    m_spin.setInterval(40);
    QObject::connect(&m_spin, &QTimer::timeout, m_icon, [this] { m_angle = (m_angle + 12) % 360; m_icon->update(); });
}

void StageRow::set(StageState s, const QString& detail) {
    m_state = s;
    m_detail->setText(detail);
    m_detail->setVisible(!detail.isEmpty());
    m_title->setProperty("tone", s == StageState::Pending ? "3" : QVariant());
    m_title->style()->unpolish(m_title);
    m_title->style()->polish(m_title);
    if (s == StageState::Running) m_spin.start(); else m_spin.stop();
    m_icon->update();
}

QString StageRow::detail() const { return m_detail->text(); }

bool StageRow::eventFilter(QObject* o, QEvent* e) {
    if (o != m_icon || e->type() != QEvent::Paint) return false;
    QPainter p(m_icon);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    const QRectF r(3, 3, 16, 16);
    switch (m_state) {
    case StageState::Pending:
        p.setPen(QPen(t.borderStrong, 1.6));
        p.drawEllipse(r);
        break;
    case StageState::Running:
        p.setPen(QPen(withAlpha(t.accent, 0.25), 2.2));
        p.drawEllipse(r);
        p.setPen(QPen(t.accent, 2.2, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(r, -m_angle * 16, 100 * 16);
        break;
    case StageState::Done:
        p.drawPixmap(2, 2, Icons::pixmap("check-circle", t.success, 18));
        break;
    case StageState::Failed:
        p.setPen(Qt::NoPen);
        p.setBrush(t.danger);
        p.drawEllipse(r);
        p.drawPixmap(5, 5, Icons::pixmap("x", t.onAccent, 12, 2.2));
        break;
    case StageState::Skipped:
        p.setPen(QPen(t.text3, 1.6));
        p.drawEllipse(r);
        p.drawLine(QPointF(7, 11), QPointF(15, 11));
        break;
    }
    return true;
}

}
