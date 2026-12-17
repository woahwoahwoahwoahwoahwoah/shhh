#include "Pager.h"
#include "Controls.h"
#include "core/Paths.h"
#include "ui/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QToolTip>
#include <algorithm>

namespace {
// The page number, typed in place: as wide as its digits, centered, Enter to go. No outline: a
// soft pill like the size beside it, ringed in the accent only while you type in it.
class PageField : public QLineEdit {
public:
    PageField() {
        setAlignment(Qt::AlignCenter);
        setValidator(new QIntValidator(1, 99999, this));
        setFixedHeight(kRowHeight);
        setFrame(false);
        setTextMargins(0, 0, 0, 0);
        setToolTip("Type a page number and press Enter");
        setAccessibleName("Page number");
        restyle();
        connect(&Theme::instance(), &Theme::changed, this, [this] { restyle(); });
    }
    static constexpr int kRowHeight = 28;
    void restyle() {
        const Palette& t = Theme::p();
        const QColor fill = withAlpha(t.text, t.dark ? 0.06 : 0.05);
        setStyleSheet(QStringLiteral("QLineEdit { background: %1; color: %2; border: 1px solid transparent; border-radius: 7px; padding: 0 4px;"
                                     " min-height: 0; font-weight: 600; }"
                                     "QLineEdit:hover { background: %3; }"
                                     "QLineEdit:focus { border-color: %4; background: %3; }"
                                     "QLineEdit:disabled { color: %2; background: transparent; }")
                          .arg(fill.name(QColor::HexArgb), t.text.name(), t.hover.name(QColor::HexArgb), t.accent.name()));
    }
    void fitTo(int pages) {
        const QFontMetrics fm(font());
        setFixedWidth(std::max(32, fm.horizontalAdvance(QString(QString::number(pages).size(), QLatin1Char('8'))) + 20));
    }
};
}

const QList<int>& Pager::sizeChoices() {
    static const QList<int> choices = {5, 7, 10, 15, 20, 25, 50, 100};
    return choices;
}

Pager::Pager(const QString& settingsKey, bool compact, QWidget* parent) : QWidget(parent), m_key(settingsKey), m_compact(compact) {
    m_size = std::clamp(Paths::settings().value(m_key, kDefaultSize).toInt(), 1, kMaxSize);
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    if (compact) {
        m_prev = new IconButton("chevron-left", "The page before", 28, 15);
        m_next = new IconButton("chevron-right", "The page after", 28, 15);
    } else {
        m_prev = new Button("Previous", "chevron-left", Button::Ghost, true);
        m_next = new Button("Next", "chevron-right", Button::Ghost, true);
        m_prev->setToolTip("The page before");
        m_next->setToolTip("The page after");
    }
    m_prev->setObjectName("pagerPrevious");
    m_next->setObjectName("pagerNext");
    connect(m_prev, &QAbstractButton::clicked, this, [this] { setPage(m_page - 1); });
    connect(m_next, &QAbstractButton::clicked, this, [this] { setPage(m_page + 1); });
    m_pageWord = makeLabel("Page", 12, QFont::Medium, "2");
    auto* field = new PageField;
    m_field = field;
    m_field->setObjectName("pagerJump");
    connect(m_field, &QLineEdit::returnPressed, this, [this] { submitTypedPage(); });
    connect(m_field, &QLineEdit::editingFinished, this, [this] { if (!m_field->hasFocus()) submitTypedPage(); });
    m_of = makeLabel("", 12, QFont::Medium, "2");
    m_of->setObjectName("pagerLabel");
    m_none = makeLabel("No pages", 12, QFont::Medium, "3");
    auto* per = makeLabel("Per page", 12, QFont::Normal, "3");
    m_sizes = new Dropdown({}, {});
    m_sizes->setObjectName("pagerSize");
    m_sizes->setFlat(true);
    m_sizes->setFixedHeight(PageField::kRowHeight);
    m_sizes->setToolTip(QStringLiteral("How many a page shows (%1 by default)").arg(kDefaultSize));
    connect(m_sizes, &Dropdown::changed, this, [this](const QString& v) { setPageSize(v.toInt()); });
    m_actions = new QHBoxLayout;
    m_actions->setSpacing(4);
    // One line, centered, every part on one middle line and one height: the page and its
    // arrows, then — set apart — the page size.
    for (QWidget* w : {static_cast<QWidget*>(m_prev), static_cast<QWidget*>(m_next)}) w->setFixedHeight(PageField::kRowHeight);
    h->addStretch(1);
    h->addWidget(m_prev, 0, Qt::AlignVCenter);
    h->addSpacing(compact ? 2 : 6);
    h->addWidget(m_pageWord, 0, Qt::AlignVCenter);
    h->addWidget(m_field, 0, Qt::AlignVCenter);
    h->addWidget(m_of, 0, Qt::AlignVCenter);
    h->addWidget(m_none, 0, Qt::AlignVCenter);
    h->addSpacing(compact ? 2 : 6);
    h->addWidget(m_next, 0, Qt::AlignVCenter);
    h->addSpacing(compact ? 10 : 20);
    h->addWidget(per, 0, Qt::AlignVCenter);
    h->addWidget(m_sizes, 0, Qt::AlignVCenter);
    h->addLayout(m_actions);
    h->addStretch(1);
    syncSizes();
    sync();
}

int Pager::pageCount() const { return std::max(1, (m_count + m_size - 1) / m_size); }
int Pager::end() const { return std::min(m_count, first() + m_size); }

void Pager::setCount(int count) {
    m_count = std::max(0, count);
    m_page = std::clamp(m_page, 0, pageCount() - 1);
    sync();
}

void Pager::setPage(int page) {
    page = std::clamp(page, 0, pageCount() - 1);
    if (page == m_page) { sync(); return; }
    m_page = page;
    sync();
    emit changed();
}

bool Pager::submitTypedPage() {
    bool ok = false;
    const int typed = m_field->text().trimmed().toInt(&ok);
    const int pages = pageCount();
    if (!ok || typed < 1 || typed > pages) {
        // Not a page there is: back to the page shown, and why.
        if (!m_field->text().trimmed().isEmpty() && isVisible())
            QToolTip::showText(m_field->mapToGlobal(QPoint(0, m_field->height())),
                               pages == 1 ? QStringLiteral("There's only one page") : QStringLiteral("Pages go from 1 to %1").arg(pages), m_field);
        sync();
        return false;
    }
    setPage(typed - 1);
    return true;
}

void Pager::setPageSize(int size) {
    size = std::clamp(size, 1, kMaxSize);
    if (size == m_size) return;
    // The first item shown stays on the page shown.
    const int firstShown = first();
    m_size = size;
    Paths::settings().setValue(m_key, size);
    m_page = std::clamp(firstShown / m_size, 0, pageCount() - 1);
    syncSizes();
    sync();
    emit changed();
}

void Pager::addAction(QWidget* w) {
    if (m_actions->count() == 0) m_actions->addSpacing(m_compact ? 4 : 10);
    m_actions->addWidget(w);
}

// The size choices, with the size in use among them (one saved earlier stays a choice).
void Pager::syncSizes() {
    QList<int> sizes = sizeChoices();
    if (!sizes.contains(m_size)) {
        sizes << m_size;
        std::sort(sizes.begin(), sizes.end());
    }
    QStringList options;
    for (int s : sizes) options << QString::number(s);
    m_sizes->setOptions(options, QString::number(m_size));
}

void Pager::sync() {
    const int pages = pageCount();
    m_prev->setEnabled(m_page > 0);
    m_next->setEnabled(m_page < pages - 1);
    const bool any = m_count > 0;
    m_pageWord->setVisible(any);
    m_field->setVisible(any);
    m_of->setVisible(any);
    m_none->setVisible(!any);
    static_cast<PageField*>(m_field)->fitTo(pages);
    if (!m_field->hasFocus() || m_field->text().toInt() != m_page + 1) m_field->setText(QString::number(m_page + 1));
    m_field->setEnabled(pages > 1);
    m_of->setText(QStringLiteral("of %1").arg(pages));
    if (m_sizes->current() != QString::number(m_size)) syncSizes();
}
