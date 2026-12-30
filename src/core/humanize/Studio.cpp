#include "Studio.h"
#include "core/Autoplayer.h"
#include "core/FullSpeed.h"
#include "core/Humanizer.h"
#include "core/MidiDevices.h"
#include "core/Paths.h"
#include "core/Preferences.h"
#include "core/SheetStore.h"
#include "core/Velocity.h"

#include <QCoreApplication>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <utility>

namespace Humanize {

namespace {
const QString kInEditor = QStringLiteral("This sheet is open in an editor. Save or close it there first");
const QString kSetBack = QStringLiteral("humanization/setBack");
}

Studio& Studio::instance() {
    static Studio s;
    return s;
}

Studio::Studio() : m_pianist(std::make_unique<Pianist>()) {
    auto& ap = Autoplayer::instance();
    connect(&ap, &Autoplayer::sheetChanged, this, &Studio::look);
    connect(&ap, &Autoplayer::planChanged, this, &Studio::look);
    connect(&ap, &Autoplayer::modeChanged, this, &Studio::changed);
    connect(&SheetStore::instance(), &SheetStore::changed, this, &Studio::look);
    connect(&SettingsStore::instance(), &SettingsStore::changed, this, [this] {
        const bool every = SettingsStore::instance().everySheet();
        if (every != std::exchange(m_every, every)) {
            m_due = every;
            if (every) setBack(m_seen.id, false);
            else if (m_thread && m_own) cancel();
        }
        byItself();
        emit changed();
    });
    connect(&ap, &Autoplayer::stateChanged, this, &Studio::byItself, Qt::QueuedConnection);
    connect(&ap, &Autoplayer::scheduleChanged, this, &Studio::byItself, Qt::QueuedConnection);
    const auto pace = [this] {
        look();
        emit changed();
    };
    connect(&Preferences::instance(), &Preferences::changed, this, pace);
    connect(&HumanizerStore::instance(), &HumanizerStore::changed, this, pace);
    connect(&MidiDevices::instance(), &MidiDevices::changed, this, &Studio::changed);
    if (qApp) connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (!m_thread) return;
        m_thread->disconnect(this);
        *m_cancel = true;
        m_thread->wait();
    });
    look();
    m_every = SettingsStore::instance().everySheet();
    QTimer::singleShot(0, this, &Studio::byItself);
}

Studio::~Studio() {
    if (!m_thread) return;
    m_thread->disconnect(this);
    *m_cancel = true;
    m_thread->wait();
}

Studio::Loaded Studio::loadedNow() {
    const auto& ap = Autoplayer::instance();
    Loaded l;
    l.name = ap.sheetName();
    l.text = ap.text();
    l.draft = ap.hasDraft();
    const SheetEntry* e = l.draft ? nullptr : SheetStore::instance().find(ap.sheetId());
    if (e) l.id = e->id;
    l.timing = e ? e->timing : ap.draftTiming();
    if (l.timing.value("textHash").toString() != Timing::textHash(l.text) && !Preferences::instance().originalTiming()) l.pace = paceOf(HumanizerStore::instance().automatic());
    return l;
}

void Studio::look() {
    if (m_putting) return;
    const Loaded now = loadedNow();
    if (m_thread) {
        if (now.id != m_work.id || now.text != m_work.text || now.draft != m_work.draft) cancel();
        return;
    }
    if (now == m_seen) return;
    Loaded was = m_seen;
    was.name = now.name;
    const bool renamed = was == now;
    const bool another = now.id != m_seen.id || now.draft != m_seen.draft || (now.draft && now.text != m_seen.text);
    if (another) {
        m_due = !now.text.isEmpty();
        m_problem.clear();
    }
    m_seen = now;
    if (!renamed) {
        m_read = false;
        m_person.reset();
        m_origin = Origin::of(now.timing, now.text, false);
    }
    emit sheetChanged();
    emit changed();
    if (another) byItself();
}

void Studio::byItself() {
    const auto& ap = Autoplayer::instance();
    if (!m_every || !m_due || m_thread || m_putting || ap.inSession() || ap.scheduled() || !loaded() || !canStart()) return;
    m_due = false;
    if (m_origin.humanized || setBack() || playedByPerson()) return;
    run(true, nullptr);
}

bool Studio::setBack() const { return !m_seen.id.isEmpty() && Paths::settings().value(kSetBack).toStringList().contains(m_seen.id); }

void Studio::setBack(const QString& id, bool on) {
    if (id.isEmpty()) return;
    QStringList all = Paths::settings().value(kSetBack).toStringList();
    if (all.contains(id) == on) return;
    all.removeAll(id);
    all.removeIf([](const QString& s) { return !SheetStore::instance().find(s); });
    if (on) all << id;
    Paths::settings().setValue(kSetBack, all);
}

bool Studio::playedByPerson() const {
    if (!m_person) m_person = performed(original());
    return *m_person;
}

void Studio::read() const {
    if (m_read) return;
    m_read = true;
    m_now = {};
    m_before = {};
    m_changes = {};
    m_original = {};
    const int plain = Velocity::current().constant;
    if (!Score::read(m_seen.text, m_seen.timing, plain, &m_now, nullptr, m_seen.pace) || !m_origin.humanized) return;
    const Origin whole = Origin::of(m_seen.timing, m_seen.text);
    if (!whole.humanized || !Score::read(m_seen.text, whole.before, plain, &m_before, nullptr, whole.pace) || m_before.notes.size() != m_now.notes.size()) {
        m_before = {};
        return;
    }
    m_original = whole.before;
    m_changes = Changes::between(m_before, m_now);
}

bool Studio::loaded() const { return Autoplayer::instance().total() > 0; }

const Score& Studio::current() const {
    read();
    return m_now;
}

const Score& Studio::original() const {
    read();
    return m_before.empty() ? m_now : m_before;
}

const Changes& Studio::changes() const {
    read();
    return m_changes;
}

bool Studio::upToDate() const { return m_origin.humanized && m_origin.settings == SettingsStore::instance().now(); }

QString Studio::statusText() const {
    if (running()) return stageName(m_stage);
    if (!loaded()) return QStringLiteral("No sheet loaded");
    if (m_origin.humanized) return QStringLiteral("Humanized: %1").arg(Settings::joined(m_origin.parts));
    if (!m_problem.isEmpty()) return m_problem;
    if (m_every && setBack()) return QStringLiteral("Set back to the original");
    if (m_every && playedByPerson()) return QStringLiteral("Played by a person, left as it is");
    return QStringLiteral("Not humanized yet");
}

bool Studio::canStart(QString* why) const {
    const auto fail = [&](const QString& m) { if (why) *why = m; return false; };
    if (running()) return fail(QStringLiteral("shhh is already humanizing this sheet"));
    if (!loaded()) return fail(QStringLiteral("Load a sheet first"));
    const Settings& s = SettingsStore::instance().now();
    if (!s.any()) return fail(QStringLiteral("Turn on Pedal, Velocity or MIDI Randomization first"));
    if (QString missing; s.ai() && !PianistModel::available(&missing)) return fail(missing);
    return true;
}

bool Studio::start(QString* why) {
    look();
    if (!canStart(why) || !run(false, why)) return false;
    setBack(m_work.id, false);
    return true;
}

bool Studio::run(bool own, QString* why) {
    m_read = false;
    const Score score = original();
    if (score.empty()) {
        if (why) *why = QStringLiteral("There are no notes in this sheet");
        return false;
    }
    const Loaded work = loadedNow();
    if (!work.id.isEmpty() && !SheetStore::instance().claimEdit(work.id, this)) {
        if (why) *why = kInEditor;
        return false;
    }
    m_work = work;
    m_own = own;
    m_due = false;
    m_problem.clear();
    auto& ap = Autoplayer::instance();
    if (ap.scheduled()) ap.cancelSchedule();
    if (ap.inSession()) ap.stop();
    const Settings settings = SettingsStore::instance().now();
    m_stages = stagesFor(settings);
    m_stage = Stage::Preparing;
    m_progress = -1;
    m_cancel = std::make_shared<std::atomic_bool>(false);
    auto result = std::make_shared<Result>();
    m_thread = QThread::create([this, score, settings, cancel = m_cancel, result] {
        const FullSpeed awake;
        double told = -1;
        *result = humanize(*m_pianist, score, settings, cancel.get(), [this, &told](Stage stage, double part) {
            if (part > 0 && part < 1 && part - told < 0.02) return;
            told = part;
            QMetaObject::invokeMethod(this, [this, stage, part] { moved(stage, part); }, Qt::QueuedConnection);
        });
    });
    connect(m_thread, &QThread::finished, this, [this, result] { done(*result); });
    ap.hold(QStringLiteral("shhh is humanizing this sheet. It can play again in a moment"), own);
    m_thread->start();
    emit changed();
    return true;
}

void Studio::cancel() {
    if (m_cancel) *m_cancel = true;
}

void Studio::moved(Stage stage, double part) {
    if (!m_thread || m_cancel->load()) return;
    m_stage = stage;
    m_progress = part;
    emit changed();
}

void Studio::letGo() {
    if (!m_work.id.isEmpty()) SheetStore::instance().releaseEdit(m_work.id, this);
    Autoplayer::instance().hold({});
}

bool Studio::put(const QJsonObject& timing, QString* why) {
    const auto fail = [&](const QString& m) { if (why) *why = m; return false; };
    const Loaded now = loadedNow();
    if (now.id != m_work.id || now.text != m_work.text || now.draft != m_work.draft || now.timing != m_work.timing)
        return fail(QStringLiteral("The sheet was changed in the meantime, so it stays as it is"));
    auto& ap = Autoplayer::instance();
    if (now.id.isEmpty()) {
        ap.keepTiming(timing);
        return true;
    }
    if (!SheetStore::instance().setTiming(now.id, timing))
        return fail(QStringLiteral("The sheet couldn't be saved: it's too large with its original kept beside it, or the drive is full. It stays as it was"));
    ap.reloadIfCurrent(now.id);
    return true;
}

void Studio::done(const Result& r) {
    m_thread->deleteLater();
    m_thread = nullptr;
    const bool cancelled = r.cancelled || m_cancel->load();
    bool ok = r.ok && !cancelled;
    QString message = cancelled ? QStringLiteral("Stopped. The sheet stays as it was") : r.error;
    if (ok) {
        m_putting = true;
        ok = put(r.timing, &message);
        m_putting = false;
    }
    const bool own = m_own;
    const QString name = m_work.name;
    if (own && !ok && !cancelled) m_problem = message;
    letGo();
    look();
    emit changed();
    if (own) return;
    if (ok) {
        message = QStringLiteral("“%1” is humanized").arg(name);
        if (m_origin.parts.contains(QLatin1String("pedal")) && pedalSilent() == Silent::SustainOff) message += QStringLiteral(". Turn on Sustain to hear the pedal");
    }
    emit finished(ok ? End::Done : cancelled ? End::Stopped : End::Failed, message);
}

bool Studio::restore(QString* why) {
    const auto fail = [&](const QString& m) { if (why) *why = m; return false; };
    if (running()) return fail(QStringLiteral("shhh is humanizing this sheet. Try again in a moment"));
    look();
    if (!m_origin.humanized) return fail(QStringLiteral("This sheet is still its original"));
    read();
    if (m_before.empty()) return fail(QStringLiteral("The original kept in this sheet can't be read"));
    m_work = loadedNow();
    if (!m_work.id.isEmpty() && !SheetStore::instance().claimEdit(m_work.id, this)) return fail(kInEditor);
    auto& ap = Autoplayer::instance();
    if (ap.scheduled()) ap.cancelSchedule();
    if (ap.inSession()) ap.stop();
    m_putting = true;
    const bool ok = put(m_original, why);
    m_putting = false;
    if (ok && m_every) setBack(m_work.id, true);
    letGo();
    look();
    emit changed();
    return ok;
}

Studio::Silent Studio::pedalSilent() {
    const auto& p = Preferences::instance();
    if (Autoplayer::instance().natural()) return Silent::NaturalMode;
    if (!p.simulateSustain()) return Silent::SustainOff;
    return p.sustainMode() == Preferences::SustainMode::Always ? Silent::SustainAlways : Silent::No;
}

Studio::Silent Studio::velocitySilent() {
    const Velocity::Settings v = Velocity::current();
    if (!v.on) return Silent::VelocityOff;
    if (v.mode != Velocity::Mode::Sheet) return Silent::VelocityElsewhere;
    const MidiDevices* const midi = MidiDevices::made();
    return midi && midi->outputConnected() ? Silent::No : Silent::NoOutput;
}

bool Studio::timingSilent() {
    return !Preferences::instance().originalTiming() && !HumanizerStore::instance().automatic().useSourceTiming;
}

}
