#include "UpdateDialog.h"
#include "AboutDialog.h"
#include "ReadingPane.h"
#include "core/Bus.h"
#include "core/Preferences.h"
#include "core/update/Updater.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/components/Containers.h"
#include "ui/transcribe/TranscribeWidgets.h"

#include <QDesktopServices>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPointer>
#include <QStyle>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

using State = Updater::State;

namespace {
QString dated(const QDateTime& d) {
    return d.isValid() ? QLocale(QLocale::English, QLocale::UnitedStates).toString(d.toLocalTime().date(), QStringLiteral("MMMM d, yyyy")) : QString();
}

QString today(const QDateTime& d) {
    if (!d.isValid()) return {};
    const qint64 days = d.date().daysTo(QDate::currentDate());
    const QString time = d.time().toString(QStringLiteral("H:mm"));
    return days == 0 ? QStringLiteral("today at %1").arg(time) : days == 1 ? QStringLiteral("yesterday at %1").arg(time) : dated(d);
}

void openPage() {
    const QString url = Updater::instance().release().url;
    UpdateDialog::visit(url.isEmpty() ? Updates::releasesPage() : url);
}

void tone(QLabel* l, const char* t) {
    l->setProperty("tone", t);
    l->style()->unpolish(l);
    l->style()->polish(l);
}
}

std::function<void(const QString&)> UpdateDialog::visit = [](const QString& url) { QDesktopServices::openUrl(QUrl(url)); };

QString UpdateDialog::summary() {
    const Updater& u = Updater::instance();
    const QString have = QStringLiteral(SHHH_VERSION), next = u.release().version;
    switch (u.state()) {
    case State::Available: return QStringLiteral("shhh %1 is out. You have %2.").arg(next, have);
    case State::Downloading:
    case State::Unpacking: return QStringLiteral("shhh %1: %2").arg(next, u.progress());
    case State::Ready: return QStringLiteral("shhh %1 is ready. It's installed when shhh starts again.").arg(next);
    case State::Failed: return u.problem() + QLatin1Char('.');
    case State::None: break;
    }
    if (u.looking()) return QStringLiteral("Asking GitHub…");
    if (!u.answered()) return QStringLiteral("shhh %1. Not checked for a newer release yet.").arg(have);
    switch (u.answer().kind) {
    case Updates::Result::Newer: return QStringLiteral("shhh %1. You skipped %2.").arg(have, u.answer().release.version);
    case Updates::Result::NoRelease: return QStringLiteral("shhh %1. GitHub has no published release at the moment.").arg(have);
    case Updates::Result::Failed: return QStringLiteral("shhh %1. The check didn't work: %2.").arg(have, u.answer().error);
    case Updates::Result::Current: break;
    }
    const QString when = today(Updates::lastAnswer());
    return QStringLiteral("shhh %1 is the latest release%2.").arg(have, when.isEmpty() ? QString() : QStringLiteral(", checked %1").arg(when));
}

QString UpdateDialog::action() {
    switch (Updater::instance().state()) {
    case State::None: return QStringLiteral("Check for updates");
    case State::Available: return QStringLiteral("Update…");
    case State::Ready: return QStringLiteral("Install…");
    default: return QStringLiteral("Show the update…");
    }
}

void UpdateDialog::showFor(QWidget* parent) {
    static QPointer<UpdateDialog> open;
    if (open) {
        open->raise();
        open->activateWindow();
        return;
    }
    open = new UpdateDialog(parent ? parent->window() : nullptr);
    open->setAttribute(Qt::WA_DeleteOnClose);
    open->show();
}

UpdateDialog::UpdateDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Update shhh"));
    setObjectName(QStringLiteral("updateDialog"));
    applyNativeTitleBar(this);
    resize(620, 520);
    setMinimumSize(560, 380);
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(22, 20, 22, 18);
    v->setSpacing(12);
    auto* head = new QHBoxLayout;
    head->setSpacing(12);
    head->addWidget(new LogoMark(32), 0, Qt::AlignVCenter);
    auto* names = new QVBoxLayout;
    names->setSpacing(0);
    m_title = makeLabel({}, 18, QFont::DemiBold, "1", false, true);
    m_title->setObjectName(QStringLiteral("updateTitle"));
    names->addWidget(m_title);
    m_sub = makeLabel({}, 12, QFont::Normal, "3");
    m_sub->setObjectName(QStringLiteral("updateSub"));
    names->addWidget(m_sub);
    head->addLayout(names, 1);
    v->addLayout(head);
    m_notes = readingView("updateNotes");
    v->addWidget(readingPane(m_notes), 1);
    m_work = new QWidget;
    auto* w = new QVBoxLayout(m_work);
    w->setContentsMargins(0, 0, 0, 0);
    w->setSpacing(8);
    m_line = new TranscribeUi::ProgressLine;
    m_line->setObjectName(QStringLiteral("updateProgress"));
    m_line->setAccessibleName(QStringLiteral("Progress of the update"));
    w->addWidget(m_line);
    m_say = makeLabel({}, 12, QFont::Normal, "2", true);
    m_say->setObjectName(QStringLiteral("updateSay"));
    w->addWidget(m_say);
    v->addWidget(m_work);
    auto* foot = new QHBoxLayout;
    foot->setSpacing(8);
    m_skip = new Button({}, {}, Button::Ghost);
    m_skip->setObjectName(QStringLiteral("updateSkip"));
    connect(m_skip, &QAbstractButton::clicked, this, [this] {
        auto& u = Updater::instance();
        if (u.busy()) { u.cancel(); return; }
        u.skip();
        close();
    });
    foot->addWidget(m_skip);
    m_view = new Button(QStringLiteral("On GitHub"), "arrow-up-right", Button::Ghost);
    m_view->setObjectName(QStringLiteral("updateView"));
    m_view->setToolTip(QStringLiteral("The release's page, in your browser"));
    connect(m_view, &QAbstractButton::clicked, this, &openPage);
    foot->addWidget(m_view);
    foot->addStretch();
    m_later = new Button({}, {}, Button::Secondary);
    m_later->setObjectName(QStringLiteral("updateLater"));
    connect(m_later, &QAbstractButton::clicked, this, &QWidget::close);
    foot->addWidget(m_later);
    m_go = new Button({}, {}, Button::Primary);
    m_go->setObjectName(QStringLiteral("updateGo"));
    connect(m_go, &QAbstractButton::clicked, this, [this] {
        auto& u = Updater::instance();
        if (!Updater::installs()) openPage();
        else if (u.state() == State::Available) u.begin();
        else if (u.state() == State::Failed) u.retry();
        else if (u.state() == State::Ready) emit Bus::instance().requestRestart(true);
        else close();
    });
    foot->addWidget(m_go);
    v->addLayout(foot);
    connect(&Updater::instance(), &Updater::changed, this, &UpdateDialog::refresh);
    refresh();
}

void UpdateDialog::refresh() {
    auto& u = Updater::instance();
    const State s = u.state();
    const Updates::Release& r = u.release();
    const bool busy = u.busy(), ready = s == State::Ready, failed = s == State::Failed, installs = Updater::installs();
    if (s == State::None) { close(); return; }
    m_title->setText(ready ? QStringLiteral("shhh %1 is ready").arg(r.version) : busy ? QStringLiteral("Getting shhh %1").arg(r.version)
                     : failed ? QStringLiteral("The update didn't work") : QStringLiteral("shhh %1 is out").arg(r.version));
    QStringList facts{QStringLiteral("You have %1").arg(QStringLiteral(SHHH_VERSION))};
    if (const QString date = dated(r.published); !date.isEmpty()) facts << QStringLiteral("released %1").arg(date);
    if (r.asset.size > 0 && !ready) facts << QStringLiteral("%1 MB").arg(r.asset.size / 1000000);
    m_sub->setText(facts.join(QStringLiteral(" · ")));
    if (const QString notes = r.version + r.notes; notes != m_shown) {
        m_shown = notes;
        m_notes->setMarkdown(r.notes.isEmpty() ? QStringLiteral("What is new in shhh %1 is on its page on GitHub.").arg(r.version) : r.notes);
    }
    QString why;
    const bool able = !installs || s != State::Available || (r.asset.valid() ? u.able(&why) : (why = QStringLiteral("This release has no download shhh can check"), false));
    m_line->setVisible(busy);
    m_line->setValue(u.part());
    const QString say = !installs ? QStringLiteral("The page has the new version as a zip. Unpack it into a new folder and use that one. Your sheets, settings and themes are kept, because they are stored in another place.")
                      : busy ? u.progress() : failed ? u.problem() + QLatin1Char('.')
                      : ready ? QStringLiteral("It is downloaded and checked. shhh closes, installs it and opens again as you left it. Your sheets and settings stay where they are.")
                      : able ? QString() : why + QStringLiteral(". You can still get it from GitHub.");
    m_say->setText(say);
    tone(m_say, failed ? "1" : "2");
    m_work->setVisible(!say.isEmpty());
    m_skip->setText(busy ? QStringLiteral("Cancel") : QStringLiteral("Skip this version"));
    m_skip->setToolTip(busy ? QStringLiteral("What is downloaded so far is kept") : QStringLiteral("shhh %1 isn't offered again. A later release is").arg(r.version));
    m_skip->setVisible(!failed);
    m_later->setText(busy ? QStringLiteral("Keep going in the background") : ready ? QStringLiteral("Next time shhh starts") : failed ? QStringLiteral("Close") : QStringLiteral("Later"));
    m_view->setVisible(installs);
    m_go->setVisible(!busy && able);
    m_go->setIconName(installs ? QString() : QStringLiteral("arrow-up-right"));
    m_go->setToolTip(installs ? QString() : QStringLiteral("The release's page on GitHub, in your browser"));
    m_go->setText(!installs ? QStringLiteral("Open the download page") : ready ? QStringLiteral("Restart and install") : failed ? QStringLiteral("Try again") : QStringLiteral("Update now"));
    m_go->setEnabled(!u.looking());
}

UpdateButton::UpdateButton(QWidget* parent) : Interactive(parent) {
    setObjectName(QStringLiteral("updateButton"));
    setFixedHeight(28);
    setCursor(Qt::PointingHandCursor);
    connect(this, &QAbstractButton::clicked, this, [this] {
        if (Updater::instance().state() == State::None) AboutDialog::showFor(this, AboutDialog::WhatsNew);
        else UpdateDialog::showFor(this);
    });
    connect(&Updater::instance(), &Updater::changed, this, &UpdateButton::refresh);
    refresh();
}

void UpdateButton::setBrief(bool on) {
    if (on == m_brief) return;
    m_brief = on;
    updateGeometry();
    update();
}

void UpdateButton::refresh() {
    const Updater& u = Updater::instance();
    const bool arrived = u.arrived().kind == Update::Arrived::Updated;
    QString text, tip;
    switch (u.state()) {
    case State::None:
        text = arrived ? QStringLiteral("What's New") : QString();
        tip = QStringLiteral("shhh was updated from %1 to %2").arg(u.arrived().from, u.arrived().to);
        break;
    case State::Available: text = QStringLiteral("Update"); tip = QStringLiteral("shhh %1 is out").arg(u.release().version); break;
    case State::Downloading:
    case State::Unpacking: text = QStringLiteral("%1%").arg(int(u.part() * 100)); tip = QStringLiteral("shhh %1: %2").arg(u.release().version, u.progress()); break;
    case State::Ready: text = QStringLiteral("Restart to update"); tip = QStringLiteral("shhh %1 is downloaded and checked").arg(u.release().version); break;
    case State::Failed: text = QStringLiteral("Update"); tip = QStringLiteral("The update didn't work. Click to see why"); break;
    }
    setToolTip(tip);
    setAccessibleName(text.isEmpty() ? QStringLiteral("Update") : text);
    if (text != m_text) {
        m_text = text;
        updateGeometry();
    }
    setVisible(!text.isEmpty());
    update();
}

QSize UpdateButton::sizeHint() const {
    return {m_brief ? 28 : 34 + QFontMetrics(uiFont(12, QFont::DemiBold)).horizontalAdvance(m_text), 28};
}

void UpdateButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    begin(p);
    const Palette& t = Theme::p();
    const Updater& u = Updater::instance();
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const QColor line = u.state() == State::Failed ? withAlpha(t.danger, 0.55) : mix(t.borderStrong, t.accent, 0.35 + 0.35 * m_hover);
    roundRect(p, r, Corner::Button, mix(t.raised, t.hover, m_hover), line);
    if (u.busy() && u.part() > 0) {
        p.save();
        p.setClipRect(QRectF(0, 0, width() * u.part(), height()));
        roundRect(p, r, Corner::Button, withAlpha(t.accent, 0.20));
        p.restore();
    }
    const char* icon = u.state() == State::None ? "sparkle" : u.state() == State::Ready ? "refresh" : u.state() == State::Failed ? "info" : "download";
    const QColor ink = u.state() == State::Failed ? t.danger : t.text;
    Icons::draw(p, icon, ink, m_brief ? 7 : 9, 7, 14, 1.8);
    if (!m_brief) {
        p.setFont(uiFont(12, QFont::DemiBold));
        p.setPen(ink);
        p.drawText(QRectF(27, 0, width() - 30, height()), Qt::AlignVCenter | Qt::AlignLeft, m_text);
    }
    drawFocus(p, r, Corner::Button);
}
