#include "ReadingPane.h"
#include "ui/Glass.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"

#include <QPainter>
#include <QTextBrowser>
#include <QVBoxLayout>

QString readingCss() {
    const Palette& t = Theme::p();
    return QStringLiteral("body { color: %1; font-size: 13px; } h2 { font-size: 17px; margin: 18px 0 4px 0; color: %2; } "
                          "h3 { font-size: 14px; margin: 14px 0 2px 0; color: %2; } p { margin: 4px 0 8px 0; } "
                          "li { margin: 2px 0; } .muted { color: %3; } .cat { color: %4; font-size: 11px; font-weight: 600; }")
        .arg(t.text2.name(), t.text.name(), t.text3.name(), t.accent.name());
}

QTextBrowser* readingView(const char* name) {
    auto* v = new QTextBrowser;
    v->setObjectName(QString::fromLatin1(name));
    v->setFrameShape(QFrame::NoFrame);
    v->setOpenExternalLinks(true);
    v->setAttribute(Qt::WA_TranslucentBackground);
    v->viewport()->setAutoFillBackground(false);
    v->setStyleSheet(QStringLiteral("QTextBrowser { background: transparent; }"));
    v->document()->setDefaultStyleSheet(readingCss());
    v->document()->setDocumentMargin(4);
    showFocus(v);
    return v;
}

namespace {
class Pane : public QWidget {
public:
    explicit Pane(QWidget* parent = nullptr) : QWidget(parent) {}
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        Glass::instance().paint(p, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, t.panel, t.border, Glass::Layer::Card);
    }
};

}

QWidget* readingPane(QWidget* content, QMargins margins) {
    auto* pane = new Pane;
    auto* v = new QVBoxLayout(pane);
    v->setContentsMargins(margins);
    v->addWidget(content);
    return pane;
}
