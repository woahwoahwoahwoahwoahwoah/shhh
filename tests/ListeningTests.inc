#include "core/FullSpeed.h"
#include "core/audio/LiveListener.h"
#include "core/audio/NoteModel.h"
#include "core/audio/PianoCheck.h"
#include "core/audio/SoundTape.h"
#include "ui/viewer/ListeningFloater.h"
#include <QInputDialog>
#include <QJsonDocument>
#include <QThread>

namespace {
struct Struck { double at, length; int midi; };

QVector<Struck> smallPiece(double from, int bars) {
    static const int tune[] = {72, 76, 79, 76, 74, 77, 81, 77, 71, 74, 79, 74, 72, 76, 84, 79};
    static const int bass[] = {48, 53, 55, 48};
    QVector<Struck> out;
    for (int bar = 0; bar < bars; ++bar) {
        out << Struck{from + bar * 2.0, 1.8, bass[bar % 4]} << Struck{from + bar * 2.0 + 0.01, 1.8, bass[bar % 4] + 7};
        for (int i = 0; i < 4; ++i) out << Struck{from + bar * 2.0 + i * 0.5, 0.46, tune[(bar * 4 + i) % 16]};
    }
    return out;
}

std::vector<float> struckSound(const QVector<Struck>& notes, double seconds) {
    constexpr double rate = Audio::SoundSource::kRate;
    std::vector<float> x(size_t(seconds * rate), 0.f);
    for (const Struck& n : notes) {
        const double hz = 440 * std::pow(2.0, (n.midi - 69) / 12.0), stiff = 0.0003;
        for (int h = 1; h <= 10; ++h) {
            const double f = hz * h * std::sqrt(1 + stiff * h * h);
            if (f > 11000) break;
            for (const double cents : {-1.3, 0.0, 1.1}) {
                const double turn = 2 * M_PI * f * std::pow(2.0, cents / 1200) / rate, level = 0.06 * std::pow(h, -1.25), fade = 1.4 + 0.5 * h + hz / 500;
                for (size_t i = size_t(n.at * rate); i < x.size(); ++i) {
                    const double t = i / rate - n.at, left = n.length + 0.08 - t;
                    if (left <= 0) break;
                    const double loud = std::min(1.0, t / 0.003) * (0.55 * std::exp(-t * fade * 3) + 0.45 * std::exp(-t * fade)) * std::min(1.0, left / 0.08);
                    x[i] += float(level * loud * std::sin(turn * double(i) + h + cents));
                }
            }
        }
    }
    return x;
}

std::vector<float> sungSound(double seconds) {
    constexpr double rate = Audio::SoundSource::kRate;
    std::vector<float> x(size_t(seconds * rate), 0.f);
    static const int tune[] = {57, 60, 62, 64, 62, 60, 59, 57};
    double phase = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const double t = i / rate, in = std::fmod(t, 0.8);
        const double hz = 440 * std::pow(2.0, (tune[int(t / 0.8) % 8] - 69 + 0.5 * std::sin(2 * M_PI * 5.5 * t) - 1.5 * std::exp(-in * 25)) / 12.0);
        phase += 2 * M_PI * hz / rate;
        double v = 0;
        for (int h = 1; h <= 14; ++h) v += std::sin(h * phase) / h * (1 / (1 + std::pow((h * hz - 700) / 200, 2)) + 1 / (1 + std::pow((h * hz - 1200) / 260, 2)) + 0.05);
        x[i] = float(0.25 * v * std::min({1.0, in / 0.09, (0.8 - in) / 0.09}));
    }
    return x;
}

class HeardSound : public Audio::SoundSource {
public:
    HeardSound(std::vector<float> mono, std::shared_ptr<std::atomic_bool> over, double breaksAt = -1)
        : m_mono(std::move(mono)), m_over(std::move(over)), m_breaksAt(breaksAt) {}
    bool open(QString*) override { return true; }
    bool read(std::vector<float>* stereo, int, QString* error) override {
        QThread::msleep(4);
        if (m_breaksAt >= 0 && m_at >= size_t(m_breaksAt * kRate)) { *error = QStringLiteral("The sound device is gone."); return false; }
        const size_t to = std::min(m_mono.size(), m_at + kRate / 20);
        for (; m_at < to; ++m_at) { stereo->push_back(m_mono[m_at]); stereo->push_back(m_mono[m_at]); }
        if (m_at >= m_mono.size()) *m_over = true;
        return true;
    }
    void close() override {}
private:
    std::vector<float> m_mono;
    std::shared_ptr<std::atomic_bool> m_over;
    double m_breaksAt;
    size_t m_at = 0;
};
}

static void testListening(const QString& tmp) {
    using Audio::LiveListener;
    using State = LiveListener::State;
    using Audio::PianoCheck::Vote;
    section("Listening: full speed doesn't take the exact timer away from playback");
    {
        CHECK(!FullSpeed::on() && !FullSpeed::exactTimer());
        auto listening = std::make_unique<FullSpeed>();
        CHECK(FullSpeed::on() && !FullSpeed::exactTimer());
        auto playing = std::make_unique<FullSpeed>(true);
        CHECK(FullSpeed::on() && FullSpeed::exactTimer());
        listening.reset();
        CHECK(FullSpeed::on() && FullSpeed::exactTimer());
        listening = std::make_unique<FullSpeed>();
        playing.reset();
        CHECK(FullSpeed::on() && !FullSpeed::exactTimer());
        listening.reset();
        CHECK(!FullSpeed::on());
    }
    section("Listening: which notes are a piano's");
    {
        QVector<Vote> piano, clipped, voice;
        for (int i = 0; i < 24; ++i) {
            piano << Vote{i * 0.4, i % 9 == 4 ? -1.0 : 1.2, 2.0};
            clipped << Vote{i * 0.15, i % 3 ? -0.8 : -0.1, 3.0};
            voice << Vote{i * 0.4, i % 8 == 3 ? 0.2 : -1.8, 1.0};
        }
        for (const auto& rule : {Audio::PianoCheck::kCareful, Audio::PianoCheck::kQuick}) {
            const auto kept = [&rule](const QVector<Vote>& v) { return int(Audio::PianoCheck::keep(v, rule).count(true)); };
            CHECK_EQ(kept(piano), 24);
            CHECK_EQ(kept(clipped), 24);
            CHECK_EQ(kept(voice), 0);
            CHECK_EQ(kept({}), 0);
            CHECK_EQ(kept({Vote{1, 0.5, 2.0}}), 1);
            CHECK_EQ(kept({Vote{1, 0.5, -2.0}}), 0);
            QVector<Vote> later = voice;
            for (Vote v : piano) { v.start += 30; later << v; }
            CHECK_EQ(kept(later), 24);
        }
        Audio::NoteTraits quick, held, chopped;
        quick.rise = 14; quick.rises = 0.8; quick.onset = 1.0; quick.slope = -40; quick.wander = 2; quick.heard = 0.08;
        held.rise = 25; held.rises = 0.8; held.onset = 2.0; held.slope = 0; held.wander = 1; held.heard = 0.5;
        chopped.rise = 4; chopped.rises = 0.2; chopped.onset = 0.8; chopped.wander = 10; chopped.heard = 0.05;
        CHECK(Audio::PianoCheck::struck(quick) > 0.5 && Audio::PianoCheck::struck(held) < -1 && Audio::PianoCheck::struck(chopped) < -1);
        CHECK(Audio::PianoCheck::overtoneOf(72, 60) && Audio::PianoCheck::overtoneOf(79, 60) && !Audio::PianoCheck::overtoneOf(67, 60) && !Audio::PianoCheck::overtoneOf(60, 72));
    }

    section("Listening: the sound is kept as it came, faint or loud, and let go of afterwards");
    {
        Audio::SoundTape tape;
        std::vector<float> in(2 * 5000), out(in.size());
        for (size_t i = 0; i < in.size(); ++i) in[i] = float((i < 4096 ? 0.0004 : 1.3) * std::sin(double(i) * 0.07));
        for (size_t at = 0; at < in.size(); at += 2 * 333) tape.add(in.data() + at, std::min<qint64>(333, qint64(in.size() - at) / 2));
        CHECK(tape.size() == 5000);
        tape.read(0, 5000, out.data());
        double worst = 0, worstFaint = 0;
        for (size_t i = 0; i < in.size(); ++i) (i < 4096 ? worstFaint : worst) = std::max(i < 4096 ? worstFaint : worst, double(std::abs(in[i] - out[i])));
        CHECK(worst < 1.3 / 30000 && worstFaint < 0.0004 / 30000);
        CHECK(std::abs(tape.loudest(2100, 2000) - 1.3f) < 0.01f && tape.loudest(0, 1000) < 0.0005f && tape.loudest(9000, 10) == 0);
        tape.read(-10, 30, out.data());
        CHECK(out[0] == 0 && out[19] == 0 && std::abs(out[40] - in[20]) < 1e-6);
        tape.read(4990, 30, out.data());
        CHECK(std::abs(out[0] - in[2 * 4990]) < 1e-4 && out[59] == 0);
        tape.forget(3000);
        CHECK(tape.size() == 5000 && tape.kept() == 5000 - 2048);
        tape.read(2040, 20, out.data());
        CHECK(out[0] == 0 && std::abs(out[2 * 10] - in[2 * 2050]) < 1e-4);
        tape.addSilence(100);
        CHECK(tape.size() == 5100);
    }
    if (!Audio::NoteModel::available()) { CHECK(false); return; }
    const auto play = [](std::vector<float> mono, double breaksAt = -1) {
        auto over = std::make_shared<std::atomic_bool>(false);
        LiveListener::source = [mono = std::move(mono), over, breaksAt] { return std::make_unique<HeardSound>(mono, over, breaksAt); };
        return over;
    };
    const QVector<Struck> piece = smallPiece(0.3, 6);
    const std::vector<float> pianoSound = struckSound(piece, 13), voiceSound = sungSound(9);

    section("Listening: a piano is written down while it plays, stopped, saved");
    {
        LiveListener l;
        QVector<State> states;
        QStringList texts;
        QObject::connect(&l, &LiveListener::stateChanged, [&] { states << l.state(); });
        QObject::connect(&l, &LiveListener::textChanged, [&] { texts << l.text(); });
        CHECK(l.state() == State::Idle && !l.unsaved() && l.notes() == 0 && l.text().isEmpty());
        const auto over = play(pianoSound);
        QString why;
        CHECK(l.start(&why) && l.state() == State::Starting && l.listening());
        CHECK(waitUntil([&] { return *over && l.notes() >= 24; }, 30000));
        CHECK(l.state() == State::Listening && !texts.isEmpty() && l.hearing() == LiveListener::Hearing::Piano);
        const LiveListener::Trace trace = l.trace(12);
        CHECK(trace.now > 12 && !trace.levels.isEmpty() && !trace.notes.isEmpty());
        l.stop();
        CHECK(l.state() == State::Finishing && !l.save(QStringLiteral("Too early")).ok && l.sheet().text.isEmpty());
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 60000));
        CHECK(states.first() == State::Starting && states.contains(State::Listening) && states.contains(State::Finishing) && states.last() == State::Done);
        CHECK(!l.checking() && l.unsaved() && (l.checked() || !Audio::AdvancedEngine::available()));
        const Audio::Transcription t = l.transcription();
        double shift = 1e9;
        for (const auto& n : t.notes) if (n.midi == 72) { shift = n.start - 0.3; break; }
        int found = 0, right = 0, twice = 0;
        for (const Struck& s : piece) for (const auto& n : t.notes) if (n.midi == s.midi && std::abs(n.start - shift - s.at) < 0.07) { ++found; break; }
        for (const auto& n : t.notes) for (const Struck& s : piece) if (n.midi == s.midi && std::abs(n.start - shift - s.at) < 0.07) { ++right; break; }
        for (int i = 0; i < t.notes.size(); ++i)
            for (int k = i + 1; k < t.notes.size(); ++k) twice += t.notes[i].midi == t.notes[k].midi && std::abs(t.notes[i].start - t.notes[k].start) < 0.08;
        std::printf("  %d of %d notes found, %d of %d right\n", found, int(piece.size()), right, int(t.notes.size()));
        CHECK(found >= int(piece.size()) * 8 / 10 && right >= int(t.notes.size()) * 95 / 100 && twice == 0);
        const LiveListener::Diagnostics facts = l.diagnostics();
        CHECK(facts.received > 12 * 44100 && facts.lost == 0 && facts.received == facts.kept + facts.silent + facts.paused);
        CHECK(facts.starts == t.notes.size() && facts.ends == facts.starts && facts.together > 0 && facts.mostAtOnce >= 3 && facts.quickPasses > 0 && facts.sure > 0.5);
        QFile noted(LiveListener::diagnosticsFile());
        CHECK(noted.open(QIODevice::ReadOnly) && QJsonDocument::fromJson(noted.readAll()).array().first().toObject().value("noteStarts").toInt() == facts.starts);
        noted.close();
        CHECK(l.seconds() > 11 && l.seconds() < 13.5);
        const auto saved = l.save(QStringLiteral("Heard piece"));
        CHECK(saved.ok && !saved.replaced && saved.name == "Heard piece" && l.savedSheet() == saved.sheetId && !l.unsaved());
        const SheetEntry* e = SheetStore::instance().find(saved.sheetId);
        CHECK(e && e->text == l.text() && e->text == l.sheet().text && e->description.contains(QString::number(t.notes.size())));
        if (e) {
            const Timing::SourceTiming kept = Timing::sourceFor(e->timing, e->text, int(Notation::parse(e->text).events.size()));
            int keys = 0;
            for (const auto& ev : Notation::parse(e->text).events) for (const auto& st : ev.steps) keys += int(st.keys.size());
            CHECK(kept.valid && keys == t.notes.size());
        }
        const auto sheets = SheetStore::instance().all().size();
        const auto again = l.save(QStringLiteral("Heard piece again"));
        CHECK(again.ok && again.replaced && again.sheetId == saved.sheetId && SheetStore::instance().all().size() == sheets);
        l.clear();
        CHECK(l.state() == State::Idle && l.text().isEmpty() && l.notes() == 0);
        SheetStore::instance().remove(saved.sheetId);
    }

    section("Listening: Piano Check is switched while it listens and afterwards, and nothing is lost");
    {
        LiveListener l;
        CHECK(l.pianoCheck());
        auto over = play(voiceSound);
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return l.state() == State::Listening && l.trace(5).now > 3; }, 20000));
        l.setPianoCheck(false);
        CHECK(!l.pianoCheck() && l.state() == State::Listening);
        CHECK(waitUntil([&] { return l.trace(5).now > 5; }, 20000));
        l.setPianoCheck(true);
        l.setPianoCheck(false);
        CHECK(waitUntil([&] { return bool(*over); }, 20000) && l.state() == State::Listening);
        l.stop();
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 60000));
        const int all = l.notes();
        const LiveListener::Diagnostics facts = l.diagnostics();
        std::printf("  sung: %d notes without Piano Check\n", all);
        CHECK(facts.lost == 0 && facts.received > 8 * 44100 && !facts.pianoCheck);
        if (Audio::AdvancedEngine::available()) CHECK(all >= 6 && !l.text().isEmpty() && l.unsaved());
        l.setPianoCheck(true);
        CHECK(waitUntil([&] { return l.notes() == 0 && l.text().isEmpty(); }, 10000) && l.state() == State::Done);
        l.setPianoCheck(false);
        CHECK(waitUntil([&] { return l.notes() == all && l.state() == State::Done && !l.sheet().text.isEmpty(); }, 10000));
        if (all) {
            const auto saved = l.save(QStringLiteral("Sung"));
            CHECK(saved.ok && !l.unsaved());
            l.setPianoCheck(true);
            CHECK(waitUntil([&] { return l.notes() == 0 && l.savedSheet().isEmpty(); }, 10000));
            SheetStore::instance().remove(saved.sheetId);
        }
        l.setPianoCheck(false);
        over = play(pianoSound);
        CHECK(l.start(nullptr) && !l.pianoCheck());
        CHECK(waitUntil([&] { return *over && l.notes() >= 24; }, 30000));
        l.stop();
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 60000));
        const Audio::Transcription open = l.transcription();
        l.setPianoCheck(true);
        wait(400);
        const Audio::Transcription checked = l.transcription();
        std::printf("  piano: %d notes without Piano Check, %d with it\n", int(open.notes.size()), int(checked.notes.size()));
        CHECK(checked.notes.size() >= 30 && open.notes.size() >= checked.notes.size() - 1 && open.notes.size() <= checked.notes.size() + 6 && l.diagnostics().lost == 0);
        int longer = 0;
        for (const auto& n : checked.notes) longer += n.length() > 2.1;
        CHECK(longer == 0);
    }

    section("Listening: singing adds nothing, a pause cuts the time, a lost device ends the take");
    {
        LiveListener l;
        auto over = play(voiceSound);
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return *over && l.hearing() == LiveListener::Hearing::Other; }, 20000));
        l.stop();
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 60000));
        CHECK(l.notes() == 0 && l.text().isEmpty() && !l.unsaved() && !l.checking());
        CHECK(!l.save(QStringLiteral("Nothing")).ok);

        over = play(pianoSound);
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return l.state() == State::Listening && l.trace(5).now > 1; }, 15000));
        l.pause();
        CHECK(l.state() == State::Paused);
        CHECK(waitUntil([&] { return bool(*over); }, 10000));
        const double at = l.trace(5).now;
        wait(150);
        CHECK(l.trace(5).now == at && at < 12);
        l.resume();
        CHECK(l.state() == State::Listening);
        l.stop();
        CHECK(waitUntil([&] { return l.checking() || l.state() == State::Done; }, 60000));
        l.skipCheck();
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 10000) && !l.checking() && !l.checked());
        CHECK(l.seconds() < at + 1 && l.diagnostics().paused > 0 && l.diagnostics().lost == 0);

        play(pianoSound, 7.0);
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 60000));
        CHECK(l.remark() == "The sound device is gone." && l.notes() > 8 && l.diagnostics().lost == 0);
        l.clear();

        LiveListener::source = [] { return std::unique_ptr<Audio::SoundSource>(); };
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return l.state() == State::Failed; }, 10000) && !l.error().isEmpty());
    }

    section("Listening floater: its controls, the two actions after listening, asking before notes are lost");
    {
        Q_UNUSED(tmp);
        auto& fm = FloaterManager::instance();
        CHECK(fm.kind("listening") && fm.kind("listening")->title == "Listening");
        FloaterWindow* f = fm.open("listening");
        CHECK(f && listenerOf(f));
        if (!f || !listenerOf(f)) return;
        wait(120);
        LiveListener* l = listenerOf(f);
        const auto button = [f](const char* name) { return f->findChild<QAbstractButton*>(QString::fromLatin1(name)); };
        const auto shown = [&](const char* name) { return button(name) && button(name)->isVisible(); };
        auto* status = f->findChild<QLabel*>("listeningStatus");
        CHECK(shown("listeningStart") && !shown("listeningStop") && !shown("listeningSave") && status && status->text() == "Ready to listen");
        {
            QAbstractButton *tick = button("listeningPianoCheck"), *begin = button("listeningStart");
            CHECK(tick && tick->isVisible() && std::abs(tick->geometry().center().y() - begin->geometry().center().y()) <= 1 && tick->x() > begin->geometry().right() && tick->x() - begin->geometry().right() < 24);
        }
        for (const char* name : {"listeningStart", "listeningPause", "listeningStop", "listeningSave", "listeningLoad", "listeningHear", "listeningAgain", "listeningSkip"})
            CHECK(button(name) && button(name)->focusPolicy() == Qt::NoFocus);
        auto over = play(pianoSound);
        button("listeningStart")->click();
        CHECK(shown("listeningStop") && !shown("listeningStart"));
        auto* piano = qobject_cast<CheckBox*>(button("listeningPianoCheck"));
        CHECK(piano && piano->isVisible() && piano->isChecked() && piano->text() == "Piano Check" && piano->focusPolicy() == Qt::NoFocus);
        if (!piano) return;
        const auto beside = [&](const char* name) { return std::abs(piano->geometry().center().y() - button(name)->geometry().center().y()) <= 1 && piano->x() > button(name)->geometry().right(); };
        wait(30);
        CHECK(beside("listeningStop"));
        piano->click();
        CHECK(!l->pianoCheck() && !piano->isChecked() && l->listening());
        piano->click();
        CHECK(l->pianoCheck() && piano->isChecked() && l->listening());
        CHECK(waitUntil([&] { return *over && l->notes() >= 20; }, 30000));
        CHECK(!shown("listeningSave") && !shown("listeningLoad") && !shown("listeningHear"));
        CHECK(shown("listeningPause") && button("listeningPause")->text() == "Pause" && button("listeningPause")->isEnabled());
        button("listeningPause")->click();
        CHECK(button("listeningPause")->text() == "Resume" && status->text() == "Paused");
        auto* sheet = f->findChild<SheetEditor*>("listeningSheet");
        CHECK(sheet && !sheet->toPlainText().isEmpty());
        button("listeningStop")->click();
        CHECK(l->state() == State::Finishing && status->text().startsWith("Finalizing transcription"));
        CHECK(!shown("listeningSave") && !shown("listeningLoad") && !shown("listeningAgain") && f->findChild<QWidget*>("listeningProgress")->isVisible());
        if (Audio::AdvancedEngine::available()) {
            CHECK(waitUntil([&] { return l->checking(); }, 30000));
            wait(30);
            CHECK(shown("listeningSkip") && !shown("listeningStop") && !shown("listeningSave") && !shown("listeningLoad"));
        }
        CHECK(waitUntil([&] { return l->state() == State::Done; }, 60000));
        wait(60);
        CHECK(shown("listeningSave") && shown("listeningLoad") && shown("listeningHear") && shown("listeningAgain") && !shown("listeningStop") && !shown("listeningSkip"));
        CHECK(button("listeningSave")->isEnabled() && button("listeningLoad")->isEnabled() && status->text() == "Transcription completed");
        CHECK(piano->isVisible() && piano->geometry().bottom() < button("listeningSave")->y());
        CHECK(sheet->toPlainText() == l->text() && listeningFloatersHaveUnsavedNotes());

        auto& ap = Autoplayer::instance();
        const auto sheets = SheetStore::instance().all().size();
        int opened = 0;
        const auto spy = QObject::connect(&Bus::instance(), &Bus::showAutoplayer, [&] { ++opened; });
        button("listeningLoad")->click();
        CHECK(opened == 1 && ap.hasDraft() && ap.sheetId().isEmpty() && ap.text() == l->text() && ap.hasSourceTiming() && ap.state() == Autoplayer::State::Stopped);
        CHECK(SheetStore::instance().all().size() == sheets && shown("listeningSave") && button("listeningSave")->isEnabled());
        CHECK(ap.plan().sourceTiming && int(ap.plan().notes.size()) == int(ap.sheet().events.size()) && ap.sheetName().startsWith("Heard on"));
        CHECK(std::abs(ap.plan().originalTotalMs / 1000.0 - (l->transcription().notes.last().start - l->transcription().notes.first().start)) < 2.5);
        for (const auto mode : {Autoplayer::Mode::Manual, Autoplayer::Mode::Natural, Autoplayer::Mode::Automatic}) {
            ap.setMode(mode);
            CHECK(ap.canStart() && ap.hasSourceTiming() && ap.state() == Autoplayer::State::Stopped);
        }
        button("listeningLoad")->click();
        CHECK(opened == 2 && ap.hasDraft());

        answerModal([](QWidget* m) {
            auto* ask = qobject_cast<QInputDialog*>(m);
            if (!ask) return false;
            ask->reject();
            return true;
        });
        button("listeningSave")->click();
        wait(80);
        CHECK(l->savedSheet().isEmpty() && l->notes() > 20 && SheetStore::instance().all().size() == sheets && listeningFloatersHaveUnsavedNotes());
        answerModal([](QWidget* m) {
            auto* ask = qobject_cast<QInputDialog*>(m);
            if (!ask) return false;
            ask->setTextValue("From the floater");
            ask->accept();
            return true;
        });
        button("listeningSave")->click();
        wait(80);
        const QString id = l->savedSheet();
        const SheetEntry* e = SheetStore::instance().find(id);
        CHECK(e && e->name == "From the floater" && !listeningFloatersHaveUnsavedNotes() && SheetStore::instance().all().size() == sheets + 1);
        CHECK(shown("listeningSave") && !button("listeningSave")->isEnabled() && button("listeningSave")->text() == "Saved" && shown("listeningLoad"));
        CHECK(!ap.hasDraft() && ap.sheetId() == id && ap.hasSourceTiming());
        button("listeningSave")->click();
        CHECK(SheetStore::instance().all().size() == sheets + 1);
        button("listeningLoad")->click();
        CHECK(opened == 3 && ap.sheetId() == id && !ap.hasDraft() && ap.state() == Autoplayer::State::Stopped);
        QObject::disconnect(spy);

        over = play(pianoSound);
        piano->click();
        CHECK(waitUntil([&] { return l->state() == State::Done && !l->pianoCheck(); }, 5000));
        wait(300);
        if (listeningFloatersHaveUnsavedNotes()) answerModal([](QWidget* m) {
            auto* away = m->findChild<QAbstractButton*>("choice1");
            if (away) away->click();
            return away != nullptr;
        });
        button("listeningAgain")->click();
        CHECK(waitUntil([&] { return l->notes() >= 10; }, 30000) && !l->pianoCheck() && !piano->isChecked());
        answerModal([](QWidget* m) {
            auto* keep = m->findChild<QAbstractButton*>("choice2");
            if (keep) keep->click();
            return keep != nullptr;
        });
        f->close();
        wait(60);
        CHECK(f->isVisible() && l->listening());
        answerModal([](QWidget* m) {
            auto* away = m->findChild<QAbstractButton*>("choice1");
            if (away) away->click();
            return away != nullptr;
        });
        QPointer<FloaterWindow> gone(f);
        f->close();
        CHECK(waitUntil([&] { return !gone; }, 5000));
        SheetStore::instance().remove(id);
    }

    section("Listening from the Audio Reader: the same floater, whichever side it's run from");
    {
        auto& fm = FloaterManager::instance();
        const auto floaters = [&] {
            QVector<FloaterWindow*> out;
            for (FloaterWindow* w : fm.openFloaters()) if (w->kindId() == "listening") out << w;
            return out;
        };
        CHECK(floaters().isEmpty() && !ListeningPanel::current());
        AudioReaderPage page;
        page.resize(1100, 820);
        page.show();
        wait(120);
        auto* box = page.findChild<QWidget*>("audioListen");
        auto* title = page.findChild<QLabel*>("audioListenTitle");
        auto* text = page.findChild<QLabel*>("audioListenText");
        const auto step = [&](int i) { return page.findChild<QAbstractButton*>(QStringLiteral("audioListenStep%1").arg(i)); };
        const auto shown = [&] {
            QStringList out;
            for (int i = 0; i < 6; ++i) if (step(i)->isVisible()) out << step(i)->text();
            return out.join(", ");
        };
        CHECK(box && title && text && step(5) && !step(6));
        if (!box || !title || !step(5)) return;
        CHECK(title->text() == "Listen to this PC");
        CHECK_EQ(shown(), QString("Start listening"));
        auto over = play(pianoSound);
        step(0)->click();
        CHECK(floaters().size() == 1);
        ListeningPanel* panel = ListeningPanel::current();
        CHECK(panel && panel->listener()->listening());
        if (!panel) return;
        LiveListener* l = panel->listener();
        CHECK(waitUntil([&] { return *over && l->notes() >= 20; }, 30000));
        wait(250);
        CHECK_EQ(shown(), QString("Pause, Stop"));
        CHECK_EQ(title->text(), panel->status());
        CHECK(text->text() == panel->count() && text->text().contains("notes"));
        step(1)->click();
        CHECK(l->state() == State::Paused && title->text() == "Paused");
        CHECK_EQ(shown(), QString("Resume, Stop"));
        floaters().first()->findChild<QAbstractButton*>("listeningPause")->click();
        CHECK(l->listening() && l->state() == State::Listening);
        CHECK_EQ(shown(), QString("Pause, Stop"));
        fm.hideAll();
        CHECK(!floaters().first()->isVisible() && l->listening());
        page.findChild<QAbstractButton*>("audioListenFloater")->click();
        CHECK(floaters().size() == 1 && floaters().first()->isVisible());
        step(2)->click();
        CHECK(l->state() == State::Finishing && !shown().contains("Save") && !shown().contains("Load"));
        CHECK(waitUntil([&] { return l->checking() || l->state() == State::Done; }, 60000));
        l->skipCheck();
        CHECK(waitUntil([&] { return l->state() == State::Done; }, 60000));
        CHECK_EQ(shown(), QString("Save to library, Load in Autoplayer, Listen again"));
        answerModal([](QWidget* m) {
            auto* ask = qobject_cast<QInputDialog*>(m);
            if (!ask) return false;
            ask->setTextValue("From the Audio Reader");
            ask->accept();
            return true;
        });
        step(3)->click();
        wait(80);
        const QString id = l->savedSheet();
        const SheetEntry* e = SheetStore::instance().find(id);
        CHECK(e && e->name == "From the Audio Reader" && title->text().contains("From the Audio Reader"));
        CHECK_EQ(shown(), QString("Saved, Load in Autoplayer, Listen again"));
        CHECK(!step(3)->isEnabled() && step(4)->isEnabled());
        step(4)->click();
        CHECK(Autoplayer::instance().sheetId() == id);
        l->clear();
        CHECK(title->text() == "Listen to this PC");
        QPointer<FloaterWindow> gone(floaters().first());
        gone->close();
        CHECK(waitUntil([&] { return !gone; }, 5000) && !ListeningPanel::current());
        CHECK_EQ(shown(), QString("Start listening"));
        SheetStore::instance().remove(id);
    }

    section("Listening: an unsaved transcription in the Autoplayer keeps its timing, also when it's saved there; long ones too");
    {
        const auto heard = [](int count, double step) {
            Audio::Transcription t;
            for (int i = 0; i < count; ++i) {
                Audio::Note n;
                n.midi = 48 + (i * 7) % 36;
                n.start = 0.5 + i / 3 * step + (i % 3) * 0.012;
                n.end = n.start + step * 0.9;
                n.velocity = 40 + i % 70;
                t.notes << n;
            }
            t.duration = t.notes.last().end;
            return t;
        };
        Audio::Settings settings;
        settings.togetherMs = 30;
        Audio::Record record;
        record.title = "Heard";
        const Midi::Conversion c = Audio::written(heard(60, 0.4), record, settings);
        CHECK(c.events == 20 && c.chords == 20 && c.notes == 60 && c.text.count('[') == 20);
        settings.togetherMs = 10;
        CHECK(Audio::written(heard(60, 0.4), record, settings).events == 60);

        auto& ap = Autoplayer::instance();
        auto& store = SheetStore::instance();
        ap.loadDraft("Heard live", c.text, c.timing);
        CHECK(ap.hasDraft() && ap.hasSourceTiming() && ap.sheetName() == "Heard live" && ap.position() == 0 && !ap.hasLoop());
        CHECK(ap.plan().sourceTiming && std::abs(ap.plan().originalTotalMs - 7600) < 600);
        CHECK(SheetDocument::live().state().timing == c.timing);
        const auto sheets = store.all().size();
        MainWindow window;
        window.resize(1200, 800);
        window.show();
        wait(200);
        CHECK(ap.hasDraft() && ap.sheetName() == "Heard live");
        emit Bus::instance().navigate("settings");
        emit Bus::instance().showAutoplayer();
        wait(100);
        auto* page = window.findChild<AutoplayerPage*>();
        CHECK(page && page->isVisible() && ap.state() == Autoplayer::State::Stopped);
        if (!page) return;
        page->openEditor();
        CHECK(!page->editorDirty());
        page->askSheetName = [](const QString& suggested) { return std::optional<QString>(suggested + " kept"); };
        CHECK(page->saveEditorToLibrary() && store.all().size() == sheets + 1);
        const SheetEntry* e = store.find(ap.sheetId());
        CHECK(e && e->name == "Heard live kept" && !ap.hasDraft() && ap.hasSourceTiming() && e->timing.value("events") == c.timing.value("events"));
        const QString id = ap.sheetId();
        page->finishEditing();

        ap.loadDraft("Heard live", c.text, c.timing);
        page->openEditor();
        ap.setDraft("Heard live", c.text + " t");
        CHECK(ap.hasDraft() && !ap.hasSourceTiming() && ap.total() == 21);
        ap.setDraft("Heard live", c.text);
        CHECK(ap.hasDraft() && ap.hasSourceTiming());
        CHECK(!ap.keepDraftAs("nothing") && ap.keepDraftAs(id) && !ap.hasDraft() && ap.sheetId() == id && ap.hasSourceTiming());
        page->finishEditing();
        store.remove(id);

        QString why;
        settings.togetherMs = 30;
        QElapsedTimer cost;
        cost.start();
        const auto big = Audio::toSheet(heard(18000, 0.3), record, settings);
        const SheetEntry* kept = store.find(big.sheetId);
        CHECK(big.ok && kept && Timing::sourceFor(kept->timing, kept->text, int(Notation::parse(kept->text).events.size())).valid);
        store.reload();
        kept = store.find(big.sheetId);
        CHECK(kept && !kept->timing.isEmpty());
        std::printf("  30 minutes of notes saved with their timing and read back in %lld ms\n", cost.elapsed());
        store.remove(big.sheetId);
        ap.unload();
    }
    LiveListener::source = {};
}
