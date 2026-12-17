#include "Pages.h"
#include "core/Notation.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/components/Controls.h"

#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QToolTip>

namespace {
// Fixed piano colors so naturals and sharps read the same in every theme.
const QColor kNatural(0xF7, 0xF7, 0xF8), kNaturalText(0x14, 0x15, 0x18);
const QColor kSharp(0x1C, 0x1D, 0x21), kSharpText(0xF4, 0xF4, 0xF5);

QFont mono(int px, QFont::Weight w = QFont::DemiBold) {
    QFont f;
    f.setFamilies({"Cascadia Mono", "Consolas", "Courier New"});
    f.setPixelSize(px);
    f.setWeight(w);
    return f;
}

// One octave of the layout (C7 alone for the last), labelled straight from Notation::layout().
class OctaveBoard : public QWidget {
public:
    static constexpr int W = 44, H = 120, BW = 28, BH = 68;
    explicit OctaveBoard(int octave) : m_base((octave - 2) * 12), m_count(octave == 7 ? 1 : 12) {
        setFixedSize(whiteCount() * W + 1, H + 1);
        setMouseTracking(true);
    }

protected:
    bool event(QEvent* e) override {
        if (e->type() == QEvent::ToolTip) {
            const int pitch = pitchAt(static_cast<QHelpEvent*>(e)->pos());
            if (pitch >= 0) {
                QString tip = QStringLiteral("%1  →  %2").arg(Notation::keyAt(pitch)).arg(Notation::noteName(pitch));
                if (Notation::isSharp(pitch)) tip += QStringLiteral("  (sharp, sent with Shift)");
                if (pitch == 24) tip += QStringLiteral("  (middle C)");
                QToolTip::showText(static_cast<QHelpEvent*>(e)->globalPos(), tip, this);
            } else {
                QToolTip::hideText();
            }
            return true;
        }
        return QWidget::event(e);
    }

    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        // naturals
        int wi = 0;
        for (int i = 0; i < m_count; ++i) {
            const int pitch = m_base + i;
            if (Notation::isSharp(pitch)) continue;
            const QRectF r(wi * W + 0.5, 0.5, W - 1, H);
            roundRect(p, r, 6, kNatural, t.dark ? QColor(0x3A, 0x3D, 0x44) : t.borderHover);
            p.setPen(kNaturalText);
            p.setFont(mono(17));
            p.drawText(QRectF(r.left(), r.bottom() - 46, r.width(), 24), Qt::AlignCenter, QString(Notation::keyAt(pitch)));
            p.setFont(uiFont(11, pitch == 24 ? QFont::Bold : QFont::Medium));
            p.setPen(QColor(0x5A, 0x5D, 0x64));
            p.drawText(QRectF(r.left(), r.bottom() - 24, r.width(), 18), Qt::AlignCenter, Notation::noteName(pitch));
            if (pitch == 24) { // middle C marker
                p.setPen(Qt::NoPen);
                p.setBrush(kNaturalText);
                p.drawEllipse(QPointF(r.center().x(), r.bottom() - 52), 2.2, 2.2);
            }
            ++wi;
        }
        // sharps on top
        wi = 0;
        for (int i = 0; i < m_count; ++i) {
            const int pitch = m_base + i;
            if (!Notation::isSharp(pitch)) { ++wi; continue; }
            const QRectF r(wi * W - BW / 2.0, 0.5, BW, BH);
            roundRect(p, r, 5, kSharp, QColor(0, 0, 0));
            p.setPen(kSharpText);
            p.setFont(mono(14));
            p.drawText(QRectF(r.left(), r.bottom() - 40, r.width(), 20), Qt::AlignCenter, QString(Notation::keyAt(pitch)));
            p.setFont(uiFont(9, QFont::Medium));
            p.setPen(QColor(0xA9, 0xAC, 0xB3));
            p.drawText(QRectF(r.left() - 4, r.bottom() - 20, r.width() + 8, 14), Qt::AlignCenter, Notation::noteName(pitch));
        }
    }

private:
    int whiteCount() const {
        int n = 0;
        for (int i = 0; i < m_count; ++i) n += !Notation::isSharp(m_base + i);
        return n;
    }
    int pitchAt(QPoint pos) const {
        int wi = 0;
        for (int i = 0; i < m_count; ++i) { // sharps first: they sit on top
            const int pitch = m_base + i;
            if (!Notation::isSharp(pitch)) { ++wi; continue; }
            if (QRectF(wi * W - BW / 2.0, 0, BW, BH).contains(pos)) return pitch;
        }
        wi = 0;
        for (int i = 0; i < m_count; ++i) {
            const int pitch = m_base + i;
            if (Notation::isSharp(pitch)) continue;
            if (QRectF(wi * W, 0, W, H).contains(pos)) return pitch;
            ++wi;
        }
        return -1;
    }
    int m_base, m_count;
};

QWidget* legendChip(const QColor& fill, const QColor& text, const QString& sample, const QString& label) {
    auto* w = new QWidget;
    auto* h = new QHBoxLayout(w);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    auto* swatch = new QLabel(sample);
    swatch->setFont(mono(13));
    swatch->setAlignment(Qt::AlignCenter);
    swatch->setFixedSize(30, 24);
    swatch->setStyleSheet(QStringLiteral("background:%1; color:%2; border:1px solid #3A3D44; border-radius:5px;")
                              .arg(fill.name(), text.name()));
    h->addWidget(swatch);
    h->addWidget(makeLabel(label, 12, QFont::Normal, "2"));
    return w;
}
} // namespace

KeyMapDialog::KeyMapDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle("Piano key map");
    setModal(true);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto* content = new QWidget;
    auto* v = new QVBoxLayout(content);
    v->setContentsMargins(28, 24, 28, 24);
    v->setSpacing(0);
    v->addWidget(makeLabel("Piano key map", 20, QFont::DemiBold, "1", false, true));
    v->addSpacing(6);
    v->addWidget(makeLabel(QStringLiteral("Every character in a sheet presses one key of a %1-key piano, from 1 (C2) to m (C7). "
                                          "This map is read directly from shhh's player.").arg(Notation::keyCount()),
                           13, QFont::Normal, "2", true));
    v->addSpacing(14);
    auto* legend = new QHBoxLayout;
    legend->setSpacing(22);
    legend->addWidget(legendChip(kNatural, kNaturalText, "t", "Natural note — lowercase letters and digits"));
    legend->addWidget(legendChip(kSharp, kSharpText, "T", "Sharp — uppercase or shifted digit, sent with Shift"));
    legend->addStretch();
    v->addLayout(legend);
    v->addSpacing(18);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(36);
    grid->setVerticalSpacing(18);
    for (int octave = 2; octave <= 7; ++octave) {
        auto* box = new QVBoxLayout;
        box->setSpacing(8);
        auto* head = new QHBoxLayout;
        head->addWidget(makeLabel(QStringLiteral("Octave %1").arg(octave), 13, QFont::DemiBold));
        head->addSpacing(8);
        const int first = (octave - 2) * 12;
        const int last = octave == 7 ? first : first + 11;
        const QString range = first == last
            ? QStringLiteral("%1   ·   %2").arg(Notation::noteName(first)).arg(Notation::keyAt(first))
            : QStringLiteral("%1 – %2   ·   %3 … %4").arg(Notation::noteName(first), Notation::noteName(last))
                  .arg(Notation::keyAt(first)).arg(Notation::keyAt(last));
        head->addWidget(makeLabel(range, 12, QFont::Normal, "3"));
        if (octave == 4) head->addWidget(makeLabel("  ·  t is middle C", 12, QFont::Normal, "3"));
        head->addStretch();
        box->addLayout(head);
        box->addWidget(new OctaveBoard(octave), 0, Qt::AlignLeft);
        grid->addLayout(box, (octave - 2) / 2, (octave - 2) % 2, Qt::AlignTop | Qt::AlignLeft);
    }
    v->addLayout(grid);
    v->addSpacing(18);
    v->addWidget(makeLabel("Hover a key for its full name. Transpose and Octave shift these notes before they're sent; "
                           "anything pushed past C2 or C7 is skipped.", 12, QFont::Normal, "3", true));
    v->addSpacing(18);
    auto* foot = new QHBoxLayout;
    foot->addStretch();
    auto* close = new Button("Close", {}, Button::Primary);
    connect(close, &QAbstractButton::clicked, this, &QDialog::accept);
    foot->addWidget(close);
    v->addLayout(foot);
    scroll->setWidget(content);
    outer->addWidget(scroll);

    const QRect avail = (parent ? parent->screen() : screen())->availableGeometry();
    resize(std::min(760, int(avail.width() * 0.95)), std::min(content->sizeHint().height() + 4, int(avail.height() * 0.9)));
}

void KeyMapDialog::showFor(QWidget* parent) {
    KeyMapDialog dlg(parent ? parent->window() : nullptr);
    applyNativeTitleBar(&dlg);
    dlg.exec();
}
