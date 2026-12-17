#include "PdfPageView.h"
#include "core/transcribe/Pdf.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QThread>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

// ------------------------------------------------------------------ Canvas
class PdfPageView::Canvas : public QWidget {
public:
    explicit Canvas(PdfPageView* view) : QWidget(nullptr), m_view(view) {
        setMouseTracking(true);
        setCursor(Qt::ArrowCursor);
    }
    QRectF pageRect() const { return QRectF(rect()).adjusted(kMargin, kMargin, -kMargin, -kMargin); }
    QRectF markRect(const Mark& m) const {
        const QRectF r = pageRect();
        return QRectF(r.left() + m.box.left() * r.width(), r.top() + m.box.top() * r.height(),
                      m.box.width() * r.width(), m.box.height() * r.height()).adjusted(-2, -2, 2, 2);
    }
    int markAt(const QPointF& p) const {
        int best = 0;
        double area = 1e18;
        for (const Mark& m : m_view->m_marks) {
            if (m.page != m_view->m_page || m.box.isNull()) continue;
            const QRectF r = markRect(m).adjusted(-3, -3, 3, 3);
            if (!r.contains(p)) continue;
            const double a = r.width() * r.height();
            if (a < area) { area = a; best = m.id; }
        }
        return best;
    }
    static constexpr int kMargin = 12;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const Palette& t = Theme::p();
        p.fillRect(rect(), t.sheet);
        const QRectF page = pageRect();
        if (!m_view->m_pdf) {
            p.setPen(t.text3);
            p.setFont(uiFont(13));
            p.drawText(rect().adjusted(24, 24, -24, -24), Qt::AlignCenter | Qt::TextWordWrap,
                       m_view->m_message.isEmpty() ? QStringLiteral("No PDF open") : m_view->m_message);
            return;
        }
        // The paper, a soft shadow under it.
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, t.dark ? 90 : 30));
        p.drawRoundedRect(page.translated(0, 2).adjusted(-1, -1, 1, 1), 3, 3);
        p.setBrush(Qt::white);
        p.drawRect(page);
        if (!m_view->m_image.isNull() && m_view->m_imagePage == m_view->m_page) {
            p.drawImage(page, m_view->m_image);
        } else {
            p.setPen(QColor(120, 120, 120));
            p.setFont(uiFont(12));
            p.drawText(page, Qt::AlignCenter, QStringLiteral("Drawing page %1…").arg(m_view->m_page + 1));
        }
        if (!m_view->m_showMarks) return;
        for (const Mark& m : m_view->m_marks) {
            if (m.page != m_view->m_page || m.box.isNull()) continue;
            const QRectF r = markRect(m);
            QColor fill = m.color;
            fill.setAlphaF(m.doubtful ? 0.26 : 0.14);
            QColor edge = m.color;
            edge.setAlphaF(m.doubtful ? 0.95 : 0.55);
            p.setBrush(fill);
            p.setPen(QPen(edge, m.doubtful ? 1.8 : 1.0));
            p.drawRoundedRect(r, 2.5, 2.5);
        }
        for (const Mark& m : m_view->m_marks) {
            if (m.id != m_view->m_selected || m.page != m_view->m_page || m.box.isNull()) continue;
            const QRectF r = markRect(m).adjusted(-3, -3, 3, 3);
            p.setBrush(Qt::NoBrush);
            QColor glow = t.accent;
            glow.setAlphaF(0.35);
            p.setPen(QPen(glow, 6));
            p.drawRoundedRect(r, 4, 4);
            p.setPen(QPen(t.accent, 2.2));
            p.drawRoundedRect(r, 4, 4);
        }
        if (m_hover && m_hover != m_view->m_selected) {
            for (const Mark& m : m_view->m_marks) {
                if (m.id != m_hover || m.page != m_view->m_page) continue;
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(t.accent, 1.2, Qt::DashLine));
                p.drawRoundedRect(markRect(m).adjusted(-2, -2, 2, 2), 3, 3);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        const int id = m_view->m_showMarks ? markAt(e->position()) : 0;
        if (id != m_hover) {
            m_hover = id;
            setCursor(id ? Qt::PointingHandCursor : Qt::ArrowCursor);
            update();
        }
    }
    void leaveEvent(QEvent*) override {
        if (m_hover) { m_hover = 0; update(); }
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !m_view->m_showMarks) return;
        if (const int id = markAt(e->position())) emit m_view->markClicked(id);
    }

private:
    PdfPageView* m_view;
    int m_hover = 0;
};

// -------------------------------------------------------------- PdfPageView
PdfPageView::PdfPageView(QWidget* parent) : QWidget(parent) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    auto* bar = new QHBoxLayout;
    bar->setSpacing(6);
    m_prev = new IconButton("chevron-left", "Previous page", 30, 16);
    m_next = new IconButton("chevron-right", "Next page", 30, 16);
    m_pageLabel = new QLabel;
    m_pageLabel->setObjectName("pdfPageLabel");
    m_pageLabel->setMinimumWidth(92);
    m_pageLabel->setAlignment(Qt::AlignCenter);
    m_zoomOut = new IconButton("minus", "Zoom out", 30, 16);
    m_zoomIn = new IconButton("plus", "Zoom in", 30, 16);
    m_fit = new IconButton("focus", "Fit the page's width", 30, 16);
    m_zoomLabel = new QLabel;
    m_zoomLabel->setMinimumWidth(48);
    m_zoomLabel->setAlignment(Qt::AlignCenter);
    m_marksToggle = new Toggle(true);
    m_marksToggle->setToolTip(QStringLiteral("Show a box around each note that was recognized, colored by how sure the reading is"));
    auto* marksLabel = new QLabel(QStringLiteral("Recognized notes"));
    marksLabel->setToolTip(m_marksToggle->toolTip());
    bar->addWidget(m_prev);
    bar->addWidget(m_pageLabel);
    bar->addWidget(m_next);
    bar->addSpacing(10);
    bar->addWidget(m_zoomOut);
    bar->addWidget(m_zoomLabel);
    bar->addWidget(m_zoomIn);
    bar->addWidget(m_fit);
    bar->addStretch(1);
    bar->addWidget(marksLabel);
    bar->addWidget(m_marksToggle);
    v->addLayout(bar);

    m_scroll = new QScrollArea;
    m_scroll->setObjectName("pdfScroll");
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(false);
    m_scroll->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_canvas = new Canvas(this);
    m_scroll->setWidget(m_canvas);
    v->addWidget(m_scroll, 1);

    m_debounce.setSingleShot(true);
    m_debounce.setInterval(120);
    connect(&m_debounce, &QTimer::timeout, this, &PdfPageView::render);
    connect(m_prev, &QAbstractButton::clicked, this, [this] { setPage(m_page - 1); });
    connect(m_next, &QAbstractButton::clicked, this, [this] { setPage(m_page + 1); });
    connect(m_zoomIn, &QAbstractButton::clicked, this, [this] { setZoom(m_zoom * 1.25); });
    connect(m_zoomOut, &QAbstractButton::clicked, this, [this] { setZoom(m_zoom / 1.25); });
    connect(m_fit, &QAbstractButton::clicked, this, [this] { setZoom(1.0); });
    connect(m_marksToggle, &QAbstractButton::toggled, this, [this](bool on) { setMarksVisible(on); });
    connect(&Theme::instance(), &Theme::changed, this, [this] { m_canvas->update(); });
    updateBar();
}

PdfPageView::~PdfPageView() {
    // A page still being drawn finishes first (it holds the file, not this view).
    for (QThread* t : findChildren<QThread*>()) t->wait();
}

bool PdfPageView::openPdf(const QString& path, QString* error) {
    auto pdf = std::make_shared<Transcribe::PdfFile>();
    if (!pdf->open(path, error)) return false;
    m_pdf = pdf;
    m_path = path;
    m_message.clear();
    m_page = 0;
    m_image = QImage();
    m_imagePage = -1;
    ++m_generation;
    layoutCanvas();
    requestRender();
    updateBar();
    emit pageChanged(m_page, pageCount());
    return true;
}

void PdfPageView::closePdf() {
    m_pdf.reset();
    m_path.clear();
    m_image = QImage();
    m_imagePage = -1;
    ++m_generation;
    layoutCanvas();
    updateBar();
    m_canvas->update();
}

bool PdfPageView::isOpen() const { return m_pdf != nullptr; }
int PdfPageView::pageCount() const { return m_pdf ? m_pdf->pageCount() : 0; }

void PdfPageView::setMessage(const QString& text) {
    m_message = text;
    m_canvas->update();
}

void PdfPageView::setPage(int page) {
    if (!m_pdf) return;
    page = std::clamp(page, 0, std::max(0, pageCount() - 1));
    if (page == m_page) return;
    m_page = page;
    layoutCanvas();
    requestRender();
    updateBar();
    m_scroll->verticalScrollBar()->setValue(0);
    m_canvas->update();
    emit pageChanged(m_page, pageCount());
}

void PdfPageView::setZoom(double zoom) {
    zoom = std::clamp(zoom, 0.4, 4.0);
    if (std::abs(zoom - m_zoom) < 1e-6) return;
    // Keep the middle of what's shown in the middle.
    const double fx = m_canvas->width() > 0 ? (m_scroll->horizontalScrollBar()->value() + m_scroll->viewport()->width() / 2.0) / m_canvas->width() : 0.5;
    const double fy = m_canvas->height() > 0 ? (m_scroll->verticalScrollBar()->value() + m_scroll->viewport()->height() / 2.0) / m_canvas->height() : 0;
    m_zoom = zoom;
    layoutCanvas();
    m_scroll->horizontalScrollBar()->setValue(int(fx * m_canvas->width() - m_scroll->viewport()->width() / 2.0));
    m_scroll->verticalScrollBar()->setValue(int(fy * m_canvas->height() - m_scroll->viewport()->height() / 2.0));
    requestRender();
    updateBar();
}

void PdfPageView::setMarks(const QVector<Mark>& marks) {
    m_marks = marks;
    m_canvas->update();
}

void PdfPageView::setSelected(int id) {
    m_selected = id;
    showSelected();
    m_canvas->update();
}

void PdfPageView::setMarksVisible(bool on) {
    m_showMarks = on;
    if (m_marksToggle->isChecked() != on) m_marksToggle->setCheckedSilently(on);
    m_canvas->update();
}

void PdfPageView::showSelected() {
    if (!m_selected || !m_pdf) return;
    for (const Mark& m : m_marks) {
        if (m.id != m_selected || m.page < 0 || m.box.isNull()) continue;
        if (m.page != m_page) setPage(m.page);
        const QRectF r = m_canvas->markRect(m);
        m_scroll->ensureVisible(int(r.center().x()), int(r.center().y()), 80, 120);
        return;
    }
}

void PdfPageView::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    layoutCanvas();
    requestRender();
}

void PdfPageView::layoutCanvas() {
    const int viewW = std::max(200, m_scroll->viewport()->width());
    QSizeF pts = m_pdf ? m_pdf->pageSize(m_page) : QSizeF();
    if (pts.isEmpty()) {
        m_canvas->resize(viewW, std::max(240, m_scroll->viewport()->height()));
        return;
    }
    const double w = (viewW - 2.0 * Canvas::kMargin) * m_zoom;
    const double h = w * pts.height() / pts.width();
    m_canvas->resize(int(w) + 2 * Canvas::kMargin, int(h) + 2 * Canvas::kMargin);
    m_canvas->update();
}

void PdfPageView::updateBar() {
    const int count = pageCount();
    m_pageLabel->setText(count ? QStringLiteral("Page %1 of %2").arg(m_page + 1).arg(count) : QStringLiteral("No pages"));
    m_prev->setEnabled(count && m_page > 0);
    m_next->setEnabled(count && m_page + 1 < count);
    m_zoomLabel->setText(std::abs(m_zoom - 1.0) < 1e-6 ? QStringLiteral("Fit") : QStringLiteral("%1%").arg(int(std::lround(m_zoom * 100))));
    m_zoomIn->setEnabled(count && m_zoom < 4.0 - 1e-6);
    m_zoomOut->setEnabled(count && m_zoom > 0.4 + 1e-6);
    m_fit->setEnabled(count && std::abs(m_zoom - 1.0) > 1e-6);
}

void PdfPageView::requestRender() {
    if (!m_pdf) return;
    m_debounce.start();
}

void PdfPageView::render() {
    if (!m_pdf) return;
    if (m_rendering) { m_again = true; return; }
    const QSizeF pts = m_pdf->pageSize(m_page);
    if (pts.isEmpty()) return;
    const double px = (m_canvas->width() - 2.0 * Canvas::kMargin) * devicePixelRatioF();
    double dpi = std::clamp(px * 72.0 / pts.width(), 20.0, 600.0);
    // No more than about 40 million pixels.
    const double pixels = (pts.width() * dpi / 72.0) * (pts.height() * dpi / 72.0);
    if (pixels > 40e6) dpi *= std::sqrt(40e6 / pixels);
    m_rendering = true;
    const int generation = ++m_generation;
    const int page = m_page;
    auto pdf = m_pdf;
    QPointer<PdfPageView> self(this);
    QThread* worker = QThread::create([self, pdf, page, dpi, generation] {
        QString err;
        QImage img = pdf->render(page, dpi, &err);
        QMetaObject::invokeMethod(qApp, [self, img, page, generation, err] {
            if (!self) return;
            self->m_rendering = false;
            if (generation == self->m_generation || self->m_imagePage != self->m_page) {
                if (!img.isNull() && page == self->m_page) {
                    self->m_image = img;
                    self->m_imagePage = page;
                } else if (img.isNull()) {
                    self->m_message = err;
                }
                self->m_canvas->update();
            }
            if (self->m_again || generation != self->m_generation) { self->m_again = false; self->render(); }
        }, Qt::QueuedConnection);
    });
    worker->setParent(this);
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}
