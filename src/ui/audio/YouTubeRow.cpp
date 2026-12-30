#include "YouTubeRow.h"
#include "core/Bus.h"
#include "core/youtube/Fetch.h"
#include "ui/Icons.h"
#include "ui/SheetEditor.h"
#include "ui/Theme.h"
#include "ui/components/Controls.h"
#include "ui/components/Feedback.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QClipboard>
#include <QDialog>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QVBoxLayout>

using TranscribeUi::label;

YouTubeRow::YouTubeRow(const QString& prefix, const QString& action, const QString& icon, const QString& tip, QWidget* parent) : QWidget(parent), m_tip(tip) {
    setObjectName(prefix + QStringLiteral("YouTube"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    m_edit = new QLineEdit;
    m_edit->setObjectName(prefix + QStringLiteral("Link"));
    m_edit->setAccessibleName(QStringLiteral("YouTube link"));
    m_edit->setPlaceholderText(QStringLiteral("Paste a YouTube link"));
    m_edit->setClearButtonEnabled(true);
    m_edit->setMinimumHeight(34);
    m_edit->setMinimumWidth(120);
    m_edit->setFont(uiFont(13));
    m_edit->addAction(Icons::icon("link", Theme::p().text3), QLineEdit::LeadingPosition);
    row->addWidget(m_edit, 1);
    m_go = new Button(action, icon, Button::Secondary);
    m_go->setObjectName(prefix + QStringLiteral("LinkGo"));
    row->addWidget(m_go);
    v->addLayout(row);
    m_message = label({}, 11, QFont::Normal, "1", true);
    m_message->setObjectName(prefix + QStringLiteral("LinkMessage"));
    m_message->setAlignment(Qt::AlignCenter);
    m_message->hide();
    v->addWidget(m_message);
    m_typing.setSingleShot(true);
    m_typing.setInterval(500);
    connect(m_edit, &QLineEdit::textChanged, this, [this] {
        check(false);
        m_typing.start();
    });
    connect(&m_typing, &QTimer::timeout, this, [this] { check(true); });
    connect(m_edit, &QLineEdit::returnPressed, this, &YouTubeRow::ask);
    connect(m_go, &QAbstractButton::clicked, this, &YouTubeRow::ask);
    check(false);
}

QString YouTubeRow::text() const { return m_edit->text().trimmed(); }
void YouTubeRow::setText(const QString& text) { m_edit->setText(text); }
void YouTubeRow::takeFocus() { m_edit->setFocus(); m_edit->selectAll(); }

void YouTubeRow::setReady(bool on, const QString& why) {
    m_ready = on;
    m_why = why;
    check(true);
}

void YouTubeRow::check(bool said) {
    const YouTube::Link link = YouTube::Link::read(m_edit->text());
    m_go->setEnabled(m_ready && link.valid());
    m_go->setToolTip(m_ready ? m_tip : m_why);
    if (link.valid() || link.problem == YouTube::Link::Problem::Empty) say({});
    else if (said) say(link.why);
}

void YouTubeRow::ask() {
    m_typing.stop();
    check(true);
    if (m_go->isEnabled()) emit asked(text());
}

void YouTubeRow::say(const QString& problem) {
    if (m_message->text() == problem) return;
    m_message->setText(problem);
    m_message->setVisible(!problem.isEmpty());
}

void YouTubeRow::showReport(QWidget* parent) {
    QDialog d(parent ? parent->window() : nullptr);
    d.setObjectName(QStringLiteral("youTubeReport"));
    d.setWindowTitle(QStringLiteral("What happened"));
    applyNativeTitleBar(&d);
    d.resize(760, 460);
    auto* v = new QVBoxLayout(&d);
    v->setContentsMargins(22, 18, 22, 18);
    v->setSpacing(12);
    v->addWidget(label(QStringLiteral("The messages of the download, for finding out what went wrong or asking for help. Addresses and names of this PC are left out."),
                       12, QFont::Normal, "2", true));
    auto* text = new QPlainTextEdit(YouTube::Fetch::report());
    text->setObjectName(QStringLiteral("youTubeReportText"));
    text->setAccessibleName(QStringLiteral("Messages of the download"));
    text->setReadOnly(true);
    text->setFont(sheetFont(12));
    v->addWidget(text, 1);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    buttons->addStretch(1);
    auto* copy = new Button(QStringLiteral("Copy"), "copy", Button::Secondary);
    copy->setObjectName(QStringLiteral("youTubeReportCopy"));
    connect(copy, &QAbstractButton::clicked, &d, [text] {
        QGuiApplication::clipboard()->setText(text->toPlainText());
        toast(QStringLiteral("Copied"), "copy");
    });
    auto* close = new Button(QStringLiteral("Close"), {}, Button::Primary);
    close->setObjectName(QStringLiteral("youTubeReportClose"));
    connect(close, &QAbstractButton::clicked, &d, &QDialog::accept);
    buttons->addWidget(copy);
    buttons->addWidget(close);
    v->addLayout(buttons);
    d.exec();
}
