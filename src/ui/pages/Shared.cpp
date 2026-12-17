#include "Pages.h"
#include "core/Notation.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

#include <QHBoxLayout>
#include <QPainter>

SettingRow::SettingRow(const QString& title, const QString& description, QWidget* control, QWidget* parent)
    : QWidget(parent), m_control(control) {
    auto* h = new QBoxLayout(QBoxLayout::LeftToRight, this);
    m_row = h;
    h->setContentsMargins(20, 16, 20, 16);
    h->setSpacing(24);
    h->setSizeConstraint(QLayout::SetNoConstraint);   // minimumSizeHint says how narrow it gets
    auto* text = new QVBoxLayout;
    text->setSpacing(3);
    m_title = makeLabel(title, 13, QFont::Medium);
    text->addWidget(m_title);
    m_description = makeLabel(description, 12, QFont::Normal, "3", true);
    text->addWidget(m_description);
    h->addLayout(text, 1);
    h->addWidget(control, 0, Qt::AlignVCenter);
    m_tween = new Tween(this, [this](double v) { m_glow = v; update(); }, 220);
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, [this] { m_tween->to(m_glow, 0.0, 700); });
}

QSize SettingRow::minimumSizeHint() const { return narrowestRow(m_row, m_control, m_title->minimumSizeHint().width()); }

void SettingRow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    if (placeBeside(m_row, m_control, width(), std::max(200, m_title->minimumSizeHint().width()), 24)) updateGeometry();
}

void SettingRow::flash() {
    // Visible at once (a busy first paint can hold the animation back), then brightening.
    if (m_glow < 0.25) {
        m_glow = 0.25;
        update();
    }
    m_tween->to(m_glow, 1.0);
    m_hold.start(1600);
}

void SettingRow::paintEvent(QPaintEvent*) {
    if (m_glow <= 0.0) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    roundRect(p, QRectF(rect()).adjusted(6.5, 4.5, -6.5, -4.5), 9, withAlpha(t.accent, 0.07 * m_glow),
              withAlpha(t.accent, 0.7 * m_glow));
}

SettingsGroup::SettingsGroup(const QString& title, QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    v->addWidget(new SectionLabel(title));
    m_card = new Card(QMargins(0, 4, 0, 4), false, 0);
    v->addWidget(m_card);
}

void SettingsGroup::add(QWidget* row) {
    if (m_count++) m_card->body()->addWidget(new Divider(false, 20));
    m_card->body()->addWidget(row);
}

QString sheetSummary(const QString& text, bool* hasErrors) {
    const Notation::Sheet sheet = Notation::parse(text);
    if (hasErrors) *hasErrors = sheet.errorCount() > 0;
    if (text.trimmed().isEmpty()) return QStringLiteral("Paste a sheet to get started.");
    const Notation::Issue* first = nullptr;
    for (const auto& i : sheet.issues)
        if (i.severity == Notation::Issue::Error) { first = &i; break; }
    if (!first && !sheet.issues.isEmpty()) first = &sheet.issues.first();
    if (sheet.errorCount())
        return QStringLiteral("%1 error%2 · %3").arg(sheet.errorCount()).arg(sheet.errorCount() == 1 ? "" : "s", Notation::describe(*first));
    if (sheet.events.isEmpty()) return QStringLiteral("No piano notes found. Notes use keys like  t y u  [tu]  {tuo}.");
    QString s = QStringLiteral("%1 notes · %2 keys").arg(sheet.events.size()).arg(sheet.noteCount);
    if (sheet.warningCount())
        s += QStringLiteral(" · %1 warning%2 · %3").arg(sheet.warningCount()).arg(sheet.warningCount() == 1 ? "" : "s", Notation::describe(*first));
    return s;
}

// ------------------------------------------------------------ SaveIndicator
SaveIndicator::SaveIndicator(QWidget* parent) : QWidget(parent) {
    m_tween = new Tween(this, [this](double v) { m_opacity = v; update(); }, 180);
    m_fade.setSingleShot(true);
    connect(&m_fade, &QTimer::timeout, this, [this] { m_tween->to(m_opacity, 0.55, 600); });
    setFixedHeight(22);
}

QSize SaveIndicator::sizeHint() const { return {120, 22}; }

void SaveIndicator::setState(State s) {
    const bool changed = s != m_state;
    m_state = s;
    setAccessibleName(s == Saving ? "Saving" : s == Saved ? "Saved" : s == Unsaved ? "Unsaved changes" : s == Failed ? "Not saved" : "");
    m_fade.stop();
    if (s == Hidden) { m_tween->to(m_opacity, 0.0); return; }
    if (changed || m_opacity < 1.0) m_tween->to(m_opacity, 1.0);
    if (s == Saved) m_fade.start(2200);   // "Saved" settles back quietly
    update();
}

void SaveIndicator::paintEvent(QPaintEvent*) {
    if (m_opacity <= 0.01 || m_state == Hidden) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(m_opacity);
    const Palette& t = Theme::p();
    const QColor c = m_state == Unsaved ? t.warning : m_state == Failed ? t.danger : t.text3;
    const QString text = m_state == Saving ? QStringLiteral("Saving…") : m_state == Saved ? QStringLiteral("Saved")
                       : m_state == Unsaved ? QStringLiteral("Unsaved changes") : QStringLiteral("Not saved");
    double x = 0;
    if (m_state == Saved) {
        Icons::draw(p, "check", c, 0, (height() - 14) / 2.0, 14, 2.0);
        x = 18;
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(c);
        p.drawEllipse(QPointF(4, height() / 2.0), 3, 3);
        x = 13;
    }
    p.setFont(uiFont(12, QFont::Medium));
    p.setPen(c);
    p.drawText(QRectF(x, 0, width() - x, height()), Qt::AlignVCenter | Qt::AlignLeft, text);
}
