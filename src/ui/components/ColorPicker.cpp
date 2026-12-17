#include "ColorPicker.h"
#include "ui/Glass.h"
#include "ui/Theme.h"

#include <QColorDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QRegularExpressionValidator>
#include <QScreen>

namespace {
// Curated presets: neutrals, then the families shhh's syntax colors come from.
const char* const kPresets[] = {
    "#FFFFFF", "#D4D6DB", "#8B8D94", "#4D5058", "#111113", "#F0B866",
    "#6EE7A0", "#3FB774", "#B9E769", "#86B83E", "#7EB6F2", "#4C8DF0",
    "#FF8F87", "#DB4A41", "#8F241E", "#CDB4FF", "#8F66E6", "#5631A3",
};

class PresetDot : public Interactive {
public:
    PresetDot(const QColor& c, bool selected) : m_c(c), m_selected(selected) {
        setFixedSize(26, 26);
        setToolTip(c.name().toUpper());
        setAccessibleName(c.name());
    }
    QColor color() const { return m_c; }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        begin(p);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(3, 3, -3, -3);
        roundRect(p, r, 6, m_c, mix(t.borderStrong, t.text2, m_hover));
        if (m_selected) roundRect(p, QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75), 8, QColor(), t.accent);
    }
private:
    QColor m_c;
    bool m_selected;
};
} // namespace

// --------------------------------------------------------------- swatch
ColorSwatch::ColorSwatch(const QColor& color, QWidget* parent) : Interactive(parent), m_color(color) {
    setFixedSize(30, 30);
    setFocusPolicy(Qt::StrongFocus);
    connect(this, &QAbstractButton::clicked, this, &ColorSwatch::openPopover);
}

void ColorSwatch::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    buttonBody(p, r, 8, t.raised, mix(t.borderStrong, t.borderHover, m_hover), m_hover);
    roundRect(p, r.adjusted(4, 4, -4, -4), 5, m_color, withAlpha(t.dark ? QColor(Qt::white) : QColor(Qt::black), 0.12));
    drawFocus(p, r, 8);
}

void ColorSwatch::openPopover() {
    auto* pop = new ColorPopover(m_color, m_default, this);
    connect(pop, &ColorPopover::picked, this, [this](const QColor& c) { setColor(c); emit picked(c); });
    connect(pop, &ColorPopover::resetRequested, this, &ColorSwatch::resetRequested);
    pop->adjustSize();
    QPoint pos = mapToGlobal(QPoint(0, height() + 6));
    const QRect avail = screen()->availableGeometry();
    pos.setX(std::min(pos.x(), avail.right() - pop->width()));
    if (pos.y() + pop->height() > avail.bottom()) pos.setY(mapToGlobal(QPoint(0, 0)).y() - pop->height() - 6);
    pop->move(pos);
    pop->show();
}

// -------------------------------------------------------------- popover
ColorPopover::ColorPopover(const QColor& current, const QColor& fallback, QWidget* parent) : QWidget(parent) {
    setWindowFlags(Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(14, 14, 14, 12);
    v->setSpacing(10);

    auto* grid = new QGridLayout;
    grid->setSpacing(4);
    int i = 0;
    for (const char* hex : kPresets) {
        const QColor c = QColor::fromString(QLatin1StringView(hex));
        auto* dot = new PresetDot(c, c == current);
        connect(dot, &QAbstractButton::clicked, this, [this, c] { emit picked(c); close(); });
        grid->addWidget(dot, i / 6, i % 6);
        ++i;
    }
    v->addLayout(grid);

    auto* row = new QHBoxLayout;
    row->setSpacing(6);
    m_hex = new QLineEdit(current.name().toUpper());
    m_hex->setValidator(new QRegularExpressionValidator(QRegularExpression("#?[0-9A-Fa-f]{0,6}"), m_hex));
    m_hex->setFixedWidth(96);
    m_hex->setFont(uiFont(13, QFont::Medium));
    m_hex->setToolTip("Hex color, e.g. #6EE7A0 — press Enter to apply");
    connect(m_hex, &QLineEdit::returnPressed, this, [this] {
        QString t = m_hex->text().trimmed();
        if (!t.startsWith('#')) t.prepend('#');
        const QColor c = QColor::fromString(t);
        if (t.size() == 7 && c.isValid()) { emit picked(c); close(); }
    });
    row->addWidget(m_hex);
    auto* more = new Button("More…", {}, Button::Ghost, true);
    more->setToolTip("Pick any color");
    connect(more, &QAbstractButton::clicked, this, [this, current] {
        // Keep the popover alive behind the dialog; close it after.
        QPointer<ColorPopover> self(this);
        hide();
        QColorDialog dlg(current, parentWidget() ? parentWidget()->window() : nullptr);
        dlg.setWindowTitle("Syntax color");
        dlg.setOption(QColorDialog::DontUseNativeDialog, true);
        applyNativeTitleBar(&dlg);
        const bool ok = dlg.exec() == QDialog::Accepted;
        if (!self) return;
        if (ok && dlg.selectedColor().isValid()) emit picked(dlg.selectedColor());
        close();
    });
    row->addWidget(more);
    v->addLayout(row);

    auto* reset = new Button(QStringLiteral("Use default  %1").arg(fallback.name().toUpper()), "undo", Button::Ghost, true);
    connect(reset, &QAbstractButton::clicked, this, [this] { emit resetRequested(); close(); });
    v->addWidget(reset, 0, Qt::AlignLeft);
}

void ColorPopover::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const Palette& t = Theme::p();
    Glass::instance().paint(p, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, t.menu, t.borderStrong, Glass::Layer::Floating);
}
