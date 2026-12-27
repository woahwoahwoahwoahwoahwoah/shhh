#include "ImportHistory.h"
#include "TranscribeWidgets.h"
#include "core/Bus.h"
#include "core/Paths.h"
#include "core/SheetStore.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/library/LibraryWidgets.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>

using TranscribeUi::label;

namespace {
constexpr int kMost = 30;
}

ImportHistory::ImportHistory(const Words& words, QWidget* parent) : Panel("history", words.title, words.subtitle, parent), m_words(words) {
    setObjectName(words.name);
    setAiry();
    m_clear = new Button(QStringLiteral("Clear list"), "trash", Button::Ghost, true);
    m_clear->setObjectName(words.name + QStringLiteral("Clear"));
    m_clear->setToolTip(QStringLiteral("Empty this list. The sheets stay in your library"));
    connect(m_clear, &QAbstractButton::clicked, this, [this] {
        setEntries(m_words.key, {});
        refresh();
        toast(QStringLiteral("%1 is empty. Your sheets are still in your library").arg(m_words.title), "trash");
    });
    addHeaderWidget(m_clear);
    m_list = new QVBoxLayout;
    m_list->setSpacing(2);
    body()->addLayout(m_list);
}

QJsonArray ImportHistory::entries(const QString& key) {
    return QJsonDocument::fromJson(Paths::settings().value(key).toString().toUtf8()).array();
}

void ImportHistory::setEntries(const QString& key, const QJsonArray& entries) {
    Paths::settings().setValue(key, QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact)));
}

void ImportHistory::note(const QString& sheet, const QString& source) {
    note(m_words.key, sheet, source);
    refresh();
}

void ImportHistory::note(const QString& key, const QString& sheet, const QString& source) {
    QJsonArray kept;
    kept.append(QJsonObject{{"sheet", sheet}, {"file", source}, {"at", QDateTime::currentDateTime().toString(Qt::ISODate)}});
    for (const QJsonValue& e : entries(key))
        if (e.toObject().value("sheet").toString() != sheet && kept.size() < kMost) kept.append(e);
    setEntries(key, kept);
}

QStringList ImportHistory::sheets(const QString& key) {
    QStringList out;
    for (const QJsonValue& e : entries(key))
        if (const QString id = e.toObject().value("sheet").toString(); SheetStore::instance().find(id)) out << id;
    return out;
}

void ImportHistory::refresh() {
    Library::clearLayout(m_list);
    int shown = 0;
    for (const QJsonValue& v : entries(m_words.key)) {
        const QJsonObject o = v.toObject();
        const QString id = o.value("sheet").toString();
        const SheetEntry* e = SheetStore::instance().find(id);
        if (!e) continue;
        ++shown;
        auto* row = new ResponsiveRow(560, 10);
        row->setObjectName(m_words.name + QStringLiteral("Row"));
        auto* lead = new QWidget;
        auto* h = new QHBoxLayout(lead);
        h->setContentsMargins(4, 4, 0, 4);
        h->setSpacing(10);
        h->addWidget(new IconView("sheets", 15, "2"));
        auto* t = new QVBoxLayout;
        t->setSpacing(0);
        t->addWidget(label(e->name, 13, QFont::Medium));
        const QDateTime at = QDateTime::fromString(o.value("at").toString(), Qt::ISODate);
        t->addWidget(label(QStringLiteral("%1 · %2 · %3").arg(o.value("file").toString(), Library::noteCount(*e), Library::relativeTime(at)), 11, QFont::Normal, "3"));
        h->addLayout(t, 1);
        row->box()->addWidget(lead, 1);
        auto* buttons = new QWidget;
        auto* bh = new QHBoxLayout(buttons);
        bh->setContentsMargins(0, 0, 0, 0);
        bh->setSpacing(10);
        TranscribeUi::addSheetButtons(bh, this, [id] { return id; }, true);
        row->addSide(buttons, 0, Qt::AlignVCenter, 29);
        m_list->addWidget(row);
    }
    m_clear->setVisible(shown > 0);
    if (!shown) m_list->addWidget(label(m_words.empty, 12, QFont::Normal, "3", true));
}
