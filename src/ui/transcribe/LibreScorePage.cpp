#include "LibreScorePage.h"
#include "ImportHistory.h"
#include "TranscribeWidgets.h"
#include "core/Autoplayer.h"
#include "core/Bus.h"
#include "core/Notation.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "ui/Glass.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/library/LibraryWidgets.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QStandardPaths>
#include <QVBoxLayout>

using TranscribeUi::label;

namespace {
QString scoreIn(const QMimeData* m) {
    if (!m || !m->hasUrls()) return {};
    for (const QUrl& u : m->urls())
        if (u.isLocalFile() && Transcribe::isScoreFile(u.toLocalFile())) return u.toLocalFile();
    return {};
}

class StaffZone : public TranscribeUi::DropZone {
public:
    StaffZone() { setMinimumHeight(kTop + 4 * kGap + 104); }
    static constexpr int kTop = 40, kGap = 11;
    static constexpr int kArt = kTop + 4 * kGap + 34;
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const Palette& t = Theme::p();
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        roundRect(p, r, Corner::Card, Glass::instance().surface(hot() ? mix(t.panel, t.accent, 0.06) : t.panel, Glass::Layer::Card, this),
                  hot() ? t.accent : t.border);
        const double left = 24, right = width() - 24;
        const QColor ink = hot() ? t.accent : t.text;
        for (int i = 0; i < 5; ++i) p.fillRect(QRectF(left, kTop + i * kGap, right - left, 1), withAlpha(ink, 0.20));
        Icons::draw(p, "clef", withAlpha(ink, 0.72), left + 2, kTop - 17, 78, 1.25);
        const double sharp = left + 84;
        p.setPen(QPen(withAlpha(ink, 0.6), 1.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(sharp, kTop - 9), QPointF(sharp, kTop + 10));
        p.drawLine(QPointF(sharp + 4.5, kTop - 10), QPointF(sharp + 4.5, kTop + 9));
        p.setPen(QPen(withAlpha(ink, 0.6), 2.6, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(sharp - 3, kTop - 2), QPointF(sharp + 7.5, kTop - 4.5));
        p.drawLine(QPointF(sharp - 3, kTop + 5), QPointF(sharp + 7.5, kTop + 2.5));
        static const int tune[] = {0, 0, 1, 2, 2, 1, 0, -1, -2, -2, -1, 0, 0, -1, -1, 99,
                                   0, 0, 1, 2, 2, 1, 0, -1, -2, -2, -1, 0, -1, -2, -2, 99};
        const double first = sharp + 34, step = 40;
        const double middle = kTop + 2 * kGap;
        for (int i = 0; i < int(std::size(tune)); ++i) {
            const double x = first + i * step + (i / 4) * 14;
            if (x > right - 24) break;
            const double fade = 0.62 * std::clamp((right - x) / 260.0, 0.0, 1.0);
            if (i && i % 4 == 0) p.fillRect(QRectF(x - 25, kTop, 1, 4 * kGap + 1), withAlpha(ink, std::min(0.3, fade)));
            if (tune[i] == 99) continue;
            const double y = middle - tune[i] * kGap / 2.0;
            const bool half = tune[i + 1 < int(std::size(tune)) ? i + 1 : i] == 99;
            p.save();
            p.translate(x, y);
            p.rotate(-20);
            if (half) {
                p.setPen(QPen(withAlpha(ink, fade), 1.7));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(QPointF(0, 0), 5.4, 3.9);
            } else {
                p.setPen(Qt::NoPen);
                p.setBrush(withAlpha(ink, fade));
                p.drawEllipse(QPointF(0, 0), 6.1, 4.5);
            }
            p.restore();
            p.setPen(QPen(withAlpha(ink, fade), 1.4, Qt::SolidLine, Qt::FlatCap));
            if (tune[i] >= 0) p.drawLine(QPointF(x - 5.4, y + 1.5), QPointF(x - 5.4, y + 34));
            else p.drawLine(QPointF(x + 5.4, y - 1.5), QPointF(x + 5.4, y - 34));
        }
    }
};

class PairList : public QWidget {
public:
    explicit PairList(const QVector<QPair<QString, QString>>& rows) {
        m_grid = new QGridLayout(this);
        m_grid->setContentsMargins(0, 0, 0, 0);
        m_grid->setHorizontalSpacing(28);
        m_grid->setVerticalSpacing(0);
        m_grid->setColumnStretch(0, 5);
        m_grid->setColumnStretch(1, 6);
        for (int i = 0; i < rows.size(); ++i) {
            auto* from = label(rows[i].first, 13, QFont::Medium, nullptr, true);
            auto* to = label(rows[i].second, 13, QFont::Normal, "2", true);
            for (QLabel* l : {from, to}) l->setContentsMargins(0, 9, 0, 9);
            m_grid->addWidget(from, i, 0, Qt::AlignTop);
            m_grid->addWidget(to, i, 1, Qt::AlignTop);
        }
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        for (int i = 1; i < m_grid->rowCount(); ++i)
            p.fillRect(QRectF(0, m_grid->itemAtPosition(i, 0)->geometry().top(), width(), 1), Theme::p().border);
    }
private:
    QGridLayout* m_grid;
};
}

LibreScorePage::LibreScorePage()
    : Page("librescore", "LibreScore", "MuseScore and MusicXML scores into sheets shhh can play.") {
    setAcceptDrops(true);
    viewport()->setAcceptDrops(true);
    m_start = buildStart();
    body()->addWidget(m_start);
    m_file = new QWidget;
    auto* v = new QVBoxLayout(m_file);
    v->setContentsMargins(0, 0, 0, 0);
    m_import = new ScoreImportView;
    m_import->setObjectName("scoreImportView");
    v->addWidget(m_import);
    connect(m_import, &ScoreImportView::saved, this, &LibreScorePage::saved);
    connect(m_import, &ScoreImportView::closeRequested, this, &LibreScorePage::closeFile);
    connect(m_import, &ScoreImportView::settled, this, [this](bool ok) {
        m_import->setCloseText(ok ? QStringLiteral("Close") : QStringLiteral("Back"));
    });
    body()->addWidget(m_file);
    body()->addStretch(1);
    finish();
    connect(&SheetStore::instance(), &SheetStore::changed, this, [this] {
        refreshResult();
        if (isVisible()) m_history->refresh();
    });
    m_history->refresh();
    showView(View::Start);
}

void LibreScorePage::activated() {
    refreshResult();
    m_history->refresh();
}

QWidget* LibreScorePage::buildStart() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(16);

    m_result = new Card(QMargins(16, 10, 10, 10), false, 8);
    m_result->setObjectName("scoreResult");
    {
        auto* row = new QHBoxLayout;
        row->setSpacing(10);
        row->addWidget(new IconView("check", 16, "1"));
        m_resultText = label({}, 13, QFont::Normal, nullptr, true);
        m_resultText->setObjectName("scoreResultText");
        m_resultText->setTextFormat(Qt::RichText);
        row->addWidget(m_resultText, 1);
        TranscribeUi::addSheetButtons(row, this, [this] { return m_lastSheet; });
        auto* close = new IconButton("x", QStringLiteral("Dismiss"), 28, 14);
        connect(close, &QAbstractButton::clicked, this, [this] { m_lastSheet.clear(); refreshResult(); });
        row->addWidget(close);
        m_result->body()->addLayout(row);
    }
    m_result->hide();
    v->addWidget(m_result);

    auto* zone = new StaffZone;
    zone->setObjectName("scoreDropZone");
    m_drop = zone;
    {
        auto* z = new QVBoxLayout(zone);
        z->setContentsMargins(24, StaffZone::kArt, 24, 20);
        auto* row = new ResponsiveRow(620, 14);
        auto* words = new QWidget;
        auto* t = new QVBoxLayout(words);
        t->setContentsMargins(0, 0, 0, 0);
        t->setSpacing(3);
        t->addWidget(label(QStringLiteral("Drop a score here"), 17, QFont::DemiBold));
        t->addWidget(label(QStringLiteral("Files from MuseScore 2, 3 and 4 (.mscz, .mscx) and MusicXML from other programs (.mxl, .musicxml). "
                                          "shhh reads them itself, on this computer. Neither MuseScore nor LibreScore has to be installed."),
                           12, QFont::Normal, "2", true));
        row->box()->addWidget(words, 1);
        auto* buttons = new QWidget;
        auto* b = new QHBoxLayout(buttons);
        b->setContentsMargins(0, 0, 0, 0);
        b->setSpacing(8);
        auto* find = new Button(QStringLiteral("Find a score"), "search", Button::Secondary);
        find->setObjectName("scoreFind");
        find->setToolTip(QStringLiteral("Search the open score collections in the Library"));
        connect(find, &QAbstractButton::clicked, this, [] { emit Bus::instance().searchScores({}); });
        auto* choose = new Button(QStringLiteral("Choose a file…"), "upload", Button::Primary);
        choose->setObjectName("scoreChoose");
        connect(choose, &QAbstractButton::clicked, this, &LibreScorePage::chooseFile);
        b->addWidget(find);
        b->addWidget(choose);
        row->addSide(buttons, 0, Qt::AlignVCenter);
        z->addWidget(row);
    }
    v->addWidget(zone);

    auto* how = new Card(QMargins(20, 4, 20, 8), false, 0);
    how->setObjectName("scoreHow");
    how->addHead(QStringLiteral("What a score becomes"));
    how->body()->addWidget(new PairList({
        {QStringLiteral("Both hands, chords, ties, tuplets, rests"), QStringLiteral("Every note with its own start and length")},
        {QStringLiteral("Repeats, endings, D.C., D.S. and codas"), QStringLiteral("Written out in the order they are played")},
        {QStringLiteral("Tempo marks, ritardandi, fermatas, swing"), QStringLiteral("The timing of the sheet")},
        {QStringLiteral("Dynamics, hairpins and accents"), QStringLiteral("How hard each key is struck")},
        {QStringLiteral("Trills, turns, grace notes, rolled chords"), QStringLiteral("The notes they stand for")},
        {QStringLiteral("Voice and other instruments"), QStringLiteral("Left out when there is a piano part, unless you tick them")},
    }));
    v->addWidget(how);

    m_history = new ImportHistory({QStringLiteral("score/history"), QStringLiteral("scoreHistory"), QStringLiteral("Converted here"),
                                   QStringLiteral("The sheets scores became, to play or open again"),
                                   QStringLiteral("Nothing converted yet. Sheets made from scores are listed here, also the ones you find in the Library.")});
    v->addWidget(m_history);
    return w;
}

void LibreScorePage::showView(View view) {
    m_view = view;
    m_start->setVisible(view == View::Start);
    m_file->setVisible(view == View::File);
}

void LibreScorePage::chooseFile() {
    const QString start = Paths::settings().value("score/lastFolder", QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).toString();
    const QString path = QFileDialog::getOpenFileName(window(), QStringLiteral("Choose a score"), start, Transcribe::scoreFileFilter());
    if (path.isEmpty()) return;
    Paths::settings().setValue("score/lastFolder", QFileInfo(path).absolutePath());
    openFile(path);
}

void LibreScorePage::openFile(const QString& path) {
    m_lastFile = QFileInfo(path).fileName();
    m_import->setCloseText(QStringLiteral("Cancel"));
    showView(View::File);
    m_import->open({path, {}, {}, {}, {}, {}});
    ensureVisible(0, 0);
}

void LibreScorePage::closeFile() {
    m_import->clear();
    showView(View::Start);
}

QStringList LibreScorePage::historySheets() const { return m_history->sheets(); }

void LibreScorePage::saved(const QString& id, bool play) {
    m_lastSheet = id;
    m_history->note(id, m_lastFile);
    closeFile();
    refreshResult();
    if (!play) return;
    Autoplayer::instance().setMode(Autoplayer::Mode::Automatic);
    Library::loadIntoAutoplayer(id, this);
}

void LibreScorePage::refreshResult() {
    const SheetEntry* e = m_lastSheet.isEmpty() ? nullptr : SheetStore::instance().find(m_lastSheet);
    if (!e) {
        m_lastSheet.clear();
        m_result->hide();
        return;
    }
    const qint64 ms = Autoplayer::instance().estimateMs(e->id);
    m_resultText->setText(QStringLiteral("<b>%1</b> is in your library: %2%3").arg(e->name.toHtmlEscaped(), Library::noteCount(*e),
                                                                                    ms > 0 ? QStringLiteral(", ") + Autoplayer::formatEstimate(ms) : QString()));
    m_result->show();
}

void LibreScorePage::dragEnterEvent(QDragEnterEvent* e) {
    if (!scoreIn(e->mimeData()).isEmpty()) {
        e->acceptProposedAction();
        static_cast<StaffZone*>(m_drop)->setHot(true);
        return;
    }
    Page::dragEnterEvent(e);
}

void LibreScorePage::dragLeaveEvent(QDragLeaveEvent* e) {
    static_cast<StaffZone*>(m_drop)->setHot(false);
    Page::dragLeaveEvent(e);
}

void LibreScorePage::dropEvent(QDropEvent* e) {
    static_cast<StaffZone*>(m_drop)->setHot(false);
    const QString path = scoreIn(e->mimeData());
    if (path.isEmpty()) { Page::dropEvent(e); return; }
    e->acceptProposedAction();
    openFile(path);
}
