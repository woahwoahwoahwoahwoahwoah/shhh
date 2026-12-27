#include "core/audio/LiveListener.h"
#include "core/audio/NoteModel.h"
#include "core/audio/PianoCheck.h"
#include "ui/viewer/ListeningFloater.h"
#include <QInputDialog>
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
    section("Listening: which notes are a piano's");
    {
        QVector<Vote> piano, voice, mixed;
        for (int i = 0; i < 24; ++i) {
            piano << Vote{i * 0.4, 60 + i % 12, i % 9 == 4 ? -1.2 : 0.8, 0.4};
            voice << Vote{i * 0.4, 55 + i % 7, i % 8 == 3 ? 0.4 : -1.6, 0.4};
            mixed << Vote{i * 0.4, 60 + i % 12, 0.8, 0.5} << Vote{i * 0.4 + 0.2, 55, -2.2, 0.12};
        }
        const auto kept = [](const QVector<Vote>& v) { const QVector<bool> k = Audio::PianoCheck::keep(v); return int(k.count(true)); };
        CHECK_EQ(kept(piano), 24);
        CHECK_EQ(kept(voice), 0);
        CHECK_EQ(kept(mixed), 24);
        CHECK_EQ(kept({}), 0);
        CHECK_EQ(kept({Vote{1, 60, 1.5, 0.05}}), 0);
        QVector<Vote> later = voice;
        for (Vote v : piano) { v.start += 30; later << v; }
        CHECK_EQ(kept(later), 24);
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
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 15000));
        CHECK(states.first() == State::Starting && states.contains(State::Listening) && states.last() == State::Done);
        l.skipCheck();
        CHECK(!l.checking() && l.unsaved());
        const Audio::Transcription t = l.transcription();
        double shift = 1e9;
        for (const auto& n : t.notes) if (n.midi == 72) { shift = n.start - 0.3; break; }
        int found = 0, right = 0, twice = 0;
        for (const Struck& s : piece) for (const auto& n : t.notes) if (n.midi == s.midi && std::abs(n.start - shift - s.at) < 0.07) { ++found; break; }
        for (const auto& n : t.notes) for (const Struck& s : piece) if (n.midi == s.midi && std::abs(n.start - shift - s.at) < 0.07) { ++right; break; }
        for (int i = 0; i < t.notes.size(); ++i)
            for (int k = i + 1; k < t.notes.size(); ++k) twice += t.notes[i].midi == t.notes[k].midi && std::abs(t.notes[i].start - t.notes[k].start) < 0.08;
        std::printf("  %d of %d notes found, %d of %d right\n", found, int(piece.size()), right, int(t.notes.size()));
        CHECK(found >= int(piece.size()) * 8 / 10 && right >= int(t.notes.size()) * 9 / 10 && twice == 0);
        CHECK(l.seconds() > 11 && l.seconds() < 13.5);
        const auto saved = l.save(QStringLiteral("Heard piece"));
        CHECK(saved.ok && saved.name == "Heard piece" && l.savedSheet() == saved.sheetId && !l.unsaved());
        const SheetEntry* e = SheetStore::instance().find(saved.sheetId);
        CHECK(e && e->text == l.text() && !e->timing.isEmpty());
        l.clear();
        CHECK(l.state() == State::Idle && l.text().isEmpty() && l.notes() == 0);
        SheetStore::instance().remove(saved.sheetId);
    }

    section("Listening: singing adds nothing, a pause cuts the time, a lost device ends the take");
    {
        LiveListener l;
        auto over = play(voiceSound);
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return *over && l.hearing() == LiveListener::Hearing::Other; }, 20000));
        l.stop();
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 15000));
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
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 15000));
        l.skipCheck();
        CHECK(l.seconds() < at + 1);

        play(pianoSound, 7.0);
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return l.state() == State::Done; }, 25000));
        CHECK(l.remark() == "The sound device is gone." && l.notes() > 8);
        l.clear();

        LiveListener::source = [] { return std::unique_ptr<Audio::SoundSource>(); };
        CHECK(l.start(nullptr));
        CHECK(waitUntil([&] { return l.state() == State::Failed; }, 10000) && !l.error().isEmpty());
    }

    section("Listening floater: its controls, saving under a name, asking before notes are lost");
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
        for (const char* name : {"listeningStart", "listeningPause", "listeningStop", "listeningSave", "listeningPlay", "listeningHear", "listeningAgain"})
            CHECK(button(name) && button(name)->focusPolicy() == Qt::NoFocus);
        auto over = play(pianoSound);
        button("listeningStart")->click();
        CHECK(shown("listeningStop") && !shown("listeningStart"));
        CHECK(waitUntil([&] { return *over && l->notes() >= 20; }, 30000));
        CHECK(shown("listeningPause") && button("listeningPause")->text() == "Pause" && button("listeningPause")->isEnabled());
        button("listeningPause")->click();
        CHECK(button("listeningPause")->text() == "Resume" && status->text() == "Paused");
        auto* sheet = f->findChild<SheetEditor*>("listeningSheet");
        CHECK(sheet && !sheet->toPlainText().isEmpty());
        button("listeningStop")->click();
        CHECK(waitUntil([&] { return l->state() == State::Done; }, 15000));
        wait(60);
        CHECK(shown("listeningSave") && shown("listeningHear") && shown("listeningAgain") && !shown("listeningStop") && !shown("listeningPlay"));
        CHECK(l->checking() == shown("listeningSkip"));
        if (shown("listeningSkip")) button("listeningSkip")->click();
        CHECK(!shown("listeningSkip") && sheet->toPlainText() == l->text());
        CHECK(listeningFloatersHaveUnsavedNotes());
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
        CHECK(e && e->name == "From the floater" && shown("listeningPlay") && !shown("listeningSave") && !listeningFloatersHaveUnsavedNotes());
        button("listeningPlay")->click();
        CHECK(Autoplayer::instance().sheetId() == id);

        over = play(pianoSound);
        button("listeningAgain")->click();
        CHECK(waitUntil([&] { return l->notes() >= 10; }, 30000));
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
        CHECK(waitUntil([&] { return l->state() == State::Done; }, 15000));
        l->skipCheck();
        CHECK_EQ(shown(), QString("Save to library, Listen again"));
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
        CHECK_EQ(shown(), QString("Play, Listen again"));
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
    LiveListener::source = {};
}
