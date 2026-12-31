#include "Updater.h"
#include "core/Paths.h"
#include "core/Preferences.h"

#include <QCoreApplication>
#include <QThread>
#include <algorithm>
#include <cmath>
#include <utility>

using namespace Update;

namespace {
constexpr int kHour = 60 * 60 * 1000;
constexpr qint64 kSpeedOver = 10000, kSpeedAfter = 2500;

QString whole(qint64 bytes) { return QString::number(std::max<qint64>(0, bytes / 1000000)); }
}

const Installer* Updater::installer = nullptr;

Updater& Updater::instance() {
    static Updater u;
    return u;
}

Updater::Updater() : folder(QCoreApplication::applicationDirPath()) {
    if (qApp) connect(qApp, &QCoreApplication::aboutToQuit, this, &Updater::stop);
    connect(&m_hourly, &QTimer::timeout, this, [this] { if (Preferences::instance().checkUpdates()) look(Updates::Ask::WhenDue); });
    if (const Plan plan = Plan::read(folder); installer && plan.stage == Plan::Stage::Ready && Updates::compareVersions(plan.to, QStringLiteral(SHHH_VERSION)) > 0) {
        m_release.version = plan.to;
        m_release.tag = QLatin1Char('v') + plan.to;
        m_release.name = QStringLiteral("shhh ") + plan.to;
        m_release.url = Updates::releasesPage();
        m_state = State::Ready;
    }
}

Updater::~Updater() { stop(); }

void Updater::stop() {
    if (m_cancel) m_cancel->cancel();
    if (!m_thread) return;
    m_thread->disconnect(this);
    m_thread->wait();
    delete m_thread;
}

QString Updater::zipPath() const { return QDir(Paths::sub(QStringLiteral("updates"))).filePath(m_release.asset.name); }

void Updater::set(State s) {
    m_state = s;
    emit changed();
}

bool Updater::able(QString* why) {
    QString reason;
    const bool ok = installer && installer->able(folder, &reason);
    if (why) *why = reason;
    return ok;
}

void Updater::watch() {
    m_hourly.start(kHour);
    if (Preferences::instance().checkUpdates()) look(Updates::Ask::AtLaunch);
}

void Updater::look(Updates::Ask how) {
    m_byHand |= how == Updates::Ask::Now;
    if (m_looking) return;
    m_looking = true;
    emit changed();
    Updates::check(this, [this](const Updates::Result& r) {
        m_looking = false;
        take(r);
    }, how);
}

void Updater::take(const Updates::Result& r) {
    const bool told = m_answered && m_answer.kind == Updates::Result::Newer && m_answer.release.version == r.release.version;
    const bool byHand = std::exchange(m_byHand, false), beginNext = std::exchange(m_beginNext, false);
    auto& prefs = Preferences::instance();
    m_answer = r;
    m_answered = true;
    if (byHand && r.kind == Updates::Result::Newer && r.release.version == prefs.skippedUpdate()) prefs.setSkippedUpdate({});
    if (r.kind == Updates::Result::Newer && !busy()) {
        const bool later = m_state != State::Ready || Updates::compareVersions(r.release.version, m_release.version) > 0;
        if (m_state == State::Ready && !later) m_release = r.release;
        if (later && r.release.version != prefs.skippedUpdate()) {
            const bool again = m_state == State::Failed && r.release.version == m_release.version;
            m_release = r.release;
            if (!again) {
                m_problem.clear();
                m_state = State::Available;
            }
            if (!told) emit found();
            const bool byItself = installer && !again && prefs.installUpdates() && m_release.asset.valid() && Paths::settings().value("updates/failed").toString() != m_release.version;
            if (beginNext || (byItself && able())) begin();
        }
    } else if (r.kind == Updates::Result::Current && m_state == State::Available) {
        m_state = State::None;
    } else if (beginNext) {
        m_problem = r.kind == Updates::Result::Failed ? r.error : QStringLiteral("There is no newer release on GitHub anymore");
    }
    emit changed();
}

void Updater::retry() {
    Paths::settings().remove("updates/failed");
    if (m_release.asset.valid()) { begin(); return; }
    m_beginNext = true;
    look(Updates::Ask::Now);
}

void Updater::skip() {
    if (busy()) return;
    Preferences::instance().setSkippedUpdate(m_release.version);
    if (m_state == State::Ready) clear(folder);
    set(State::None);
}

double Updater::part() const { return m_all > 0 ? std::clamp(double(m_done) / double(m_all), 0.0, 1.0) : 0.0; }

QString Updater::progress() const {
    if (m_state == State::Unpacking) return QStringLiteral("Checking and unpacking, %1%").arg(int(part() * 100));
    if (m_state != State::Downloading) return {};
    QString text = QStringLiteral("%1 of %2 MB").arg(whole(m_done), whole(m_all));
    if (m_marks.size() < 2) return text;
    const qint64 over = m_marks.last().at - m_marks.first().at, got = m_marks.last().done - m_marks.first().done;
    if (over < kSpeedAfter || got <= 0) return text;
    const double seconds = double(m_all - m_done) * over / got / 1000.0;
    if (seconds < 50) return text + QStringLiteral(" · less than a minute left");
    const int minutes = int(std::ceil(seconds / 60));
    return text + (minutes == 1 ? QStringLiteral(" · about a minute left") : QStringLiteral(" · about %1 minutes left").arg(minutes));
}

void Updater::moved(State during, qint64 done, qint64 all) {
    if (!busy()) return;
    if (m_state != during) {
        m_state = during;
        m_marks.clear();
    }
    m_done = done;
    m_all = all;
    const qint64 now = m_clock.elapsed();
    if (m_marks.isEmpty() || now - m_marks.last().at >= 400) m_marks.append({now, done});
    while (m_marks.size() > 2 && now - m_marks.first().at > kSpeedOver) m_marks.removeFirst();
    emit changed();
}

void Updater::begin() {
    if (!installer || busy() || m_state == State::Ready) return;
    QString why;
    if (!m_release.asset.valid()) why = QStringLiteral("This release has no download shhh can check, so it can't install it by itself");
    else able(&why);
    if (!why.isEmpty()) {
        m_problem = why;
        set(State::Failed);
        return;
    }
    if (m_thread) return;
    m_problem.clear();
    m_done = downloadedSoFar(m_release.asset, zipPath());
    m_all = m_release.asset.size;
    m_marks.clear();
    m_clock.start();
    m_cancel = std::make_unique<Http::Cancel>();
    set(State::Downloading);
    const Updates::Release release = m_release;
    const QString zip = zipPath(), install = folder;
    const Http::Cancel cancel = *m_cancel;
    auto* thread = QThread::create([this, release, zip, install, cancel] {
        QElapsedTimer shown;
        const auto tell = [&](State during) {
            return [&, during](qint64 done, qint64 all) {
                if (shown.isValid() && shown.elapsed() < 120 && done < all) return;
                shown.start();
                QMetaObject::invokeMethod(this, [this, during, done, all] { moved(during, done, all); }, Qt::QueuedConnection);
            };
        };
        QString error;
        bool ok = download(release.asset, zip, cancel, tell(State::Downloading), &error);
        if (ok) {
            Plan plan;
            ok = installer->unpack(zip, release.version, install, cancel, tell(State::Unpacking), &plan, &error);
            if (ok || !cancel.cancelled()) forgetDownload(zip);
        }
        QMetaObject::invokeMethod(this, [this, ok, error] { finished(ok, error); }, Qt::QueuedConnection);
    });
    m_thread = thread;
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

void Updater::finished(bool ok, const QString& why) {
    const bool cancelled = m_cancel && m_cancel->cancelled();
    m_cancel.reset();
    if (m_thread) m_thread->wait();
    delete m_thread;
    if (ok) {
        set(State::Ready);
        emit ready();
        return;
    }
    m_problem = cancelled ? QString() : why;
    set(cancelled ? State::Available : State::Failed);
    if (!cancelled) emit failed();
}

void Updater::cancel() {
    if (busy() && m_cancel) m_cancel->cancel();
}

void Updater::setArrived(const Update::Arrived& a) {
    m_arrived = a;
    if (a.kind == Update::Arrived::Failed) {
        m_release.version = a.to;
        m_release.url = Updates::releasesPage();
        Paths::settings().setValue("updates/failed", a.to);
        m_problem = QStringLiteral("shhh %1 wasn't installed: %2. You still have %3, and nothing of yours was changed").arg(a.to, a.problem, QStringLiteral(SHHH_VERSION));
        m_state = State::Failed;
    }
    emit changed();
    if (a.kind == Update::Arrived::Failed) emit failed();
}
