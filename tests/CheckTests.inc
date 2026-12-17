// Version 0.5.0: the logo at every size, YouTube links, listening to the PC, Advanced Auto-Check Notes
// in both Transcribers. Included by UpdateTests.inc (after AudioTests.inc and TranscribeTests.inc).
#include "core/audio/NoteCheck.h"
#include "core/audio/SoundListener.h"
#include "core/audio/SoundSink.h"
#include "core/audio/YouTube.h"
#include "core/transcribe/ScoreCheck.h"
#include "ui/Icons.h"
#include "ui/audio/YouTubeCard.h"
#include "ui/components/DesktopNotice.h"
#include "ui/transcribe/CheckPanel.h"

// ==================================================================== the logo
namespace {
// Where there's ink: the box of every pixel whose alpha is over `least`.
QRect inkOf(const QImage& img, int least) {
    QRect r;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(img.pixel(x, y)) > least) r |= QRect(x, y, 1, 1);
    return r;
}

// The pictures in a Windows .ico, by size (each a PNG, as shhh's is made).
QMap<int, QImage> picturesIn(const QString& path) {
    QMap<int, QImage> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QByteArray all = f.readAll();
    const auto u16 = [&](int at) { return qFromLittleEndian<quint16>(all.constData() + at); };
    const auto u32 = [&](int at) { return qFromLittleEndian<quint32>(all.constData() + at); };
    for (int i = 0; i < int(u16(4)); ++i) {
        const QImage img = QImage::fromData(all.mid(u32(6 + 16 * i + 12), u32(6 + 16 * i + 8)), "PNG").convertToFormat(QImage::Format_ARGB32);
        out.insert(img.width(), img);
    }
    return out;
}
} // namespace

static void testLogo() {
    section("logo: whole and in place at every size and display scaling, in notifications too");
    const QString shots = qEnvironmentVariable("SHHH_SHOTS");
    // What the whole mark covers, from a large drawing: as shares of its box.
    QImage big(960, 960, QImage::Format_ARGB32_Premultiplied);
    big.fill(Qt::transparent);
    { QPainter p(&big); Logo::paint(p, QRectF(0, 0, 960, 960), Qt::white); }
    const QRect whole = inkOf(big, 60);
    CHECK(whole.left() > 0 && whole.top() > 0 && whole.right() < 959 && whole.bottom() < 959);
    // It's the original logo, to the pixel: tests/data/logo/original.ico is the icon in shhh 2.1.0's exe.
    const QMap<int, QImage> original = picturesIn(QStringLiteral(SHHH_SOURCE_DIR "/tests/data/logo/original.ico"));
    CHECK_EQ(int(original.size()), 10);
    const QImage master = Logo::appIcon(256).toImage().convertToFormat(QImage::Format_ARGB32);
    for (auto it = original.cbegin(); it != original.cend(); ++it)
        CHECK((it.key() == 256 ? master : master.scaled(it.key(), it.key(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)) == it.value());
    const double L = whole.left() / 960.0, T = whole.top() / 960.0, R = (whole.right() + 1) / 960.0, B = (whole.bottom() + 1) / 960.0;
    for (const double dpr : {1.0, 1.25, 1.5, 1.75, 2.0, 2.25, 3.0})
        for (const double size : {12.0, 14.0, 16.0, 20.0, 26.0, 44.0})
            for (const QPointF at : {QPointF(10, 7), QPointF(10.4, 7.6)}) {
                QPixmap pm(QSize(int(80 * dpr), int(70 * dpr)));
                pm.setDevicePixelRatio(dpr);
                pm.fill(Qt::transparent);
                { QPainter p(&pm); p.setRenderHint(QPainter::Antialiasing); Logo::draw(p, QRectF(at, QSizeF(size, size)), Qt::white); }
                const QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32);
                const QRect ink = inkOf(img, 10);   // (drawn small, its thinnest ends are faint: they're there)
                const double s = size * dpr, x = at.x() * dpr, y = at.y() * dpr;
                // Every end of it is there (to a pixel and a bit), nothing outside its box.
                const bool ends = std::abs(ink.left() - (x + L * s)) <= 2 && std::abs(ink.top() - (y + T * s)) <= 2
                                  && std::abs(ink.right() + 1 - (x + R * s)) <= 2 && std::abs(ink.bottom() + 1 - (y + B * s)) <= 2;
                const bool inside = ink.left() >= std::floor(x) - 1 && ink.top() >= std::floor(y) - 1 && ink.right() <= std::ceil(x + s) && ink.bottom() <= std::ceil(y + s);
                CHECK(ends && inside);
                if (!(ends && inside))
                    std::printf("  FAILINFO %.0f px at %.2f: ink %d,%d–%d,%d; expected %.1f,%.1f–%.1f,%.1f\n", size, dpr, ink.left(), ink.top(), ink.right() + 1, ink.bottom() + 1,
                                x + L * s, y + T * s, x + R * s, y + B * s);
            }
    // shhh's windows carry it too.
    {
        SheetWindow w(QString{});
        CHECK(w.windowIcon().pixmap(QSize(256, 256), 1.0).toImage().convertToFormat(QImage::Format_ARGB32) == original.value(256));
    }
    // Notifications of every height, at every scaling: the mark whole, level with the line beside it.
    const QStringList messages{QStringLiteral("Paused"), QStringLiteral("Playing “Nocturne in E-flat major, Op. 9 No. 2” from the start"),
                               QStringLiteral("Roblox isn't in front, so playback paused. Click the game's window to go on, or turn off Pause when the window isn't in front under Target.")};
    for (const bool streamable : {true, false}) {
        for (int m = 0; m < messages.size(); ++m) {
            DesktopNotice n(Bus::Info, messages[m], "info", m == 2 ? QStringLiteral("A title long enough that it can't possibly fit in one line of a notification") : m ? QStringLiteral("Autoplayer") : QString());
            if (!streamable) { n.setAttribute(Qt::WA_TranslucentBackground, false); n.refit(); }
            n.resize(n.size());
            for (const double dpr : {1.0, 1.25, 1.5, 2.0}) {
                QPixmap pm(QSize(int(n.width() * dpr), int(n.height() * dpr)));
                pm.setDevicePixelRatio(dpr);
                pm.fill(Qt::transparent);
                n.render(&pm);
                const QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32);
                // Around the mark: what differs from the card there is its ink.
                const int left = n.margin() + 58 - 4, top = n.margin() + 14 - 3;
                const QImage spot = img.copy(QRect(int(left * dpr), int(top * dpr), int(17 * dpr), int(20 * dpr)));
                const QColor paper = spot.pixelColor(0, 0);
                QRect ink;
                for (int y = 0; y < spot.height(); ++y)
                    for (int x = 0; x < spot.width(); ++x) {
                        const QColor c = spot.pixelColor(x, y);
                        if (std::abs(c.red() - paper.red()) + std::abs(c.green() - paper.green()) + std::abs(c.blue() - paper.blue()) > 90) ink |= QRect(x, y, 1, 1);
                    }
                const double w = ink.width() / dpr, h = ink.height() / dpr;
                CHECK(w > 9.5 && w < 13.5 && h > 10 && h < 14.5);                       // all of it: 0.68 × 0.69 of 16 px
                CHECK(std::abs((ink.top() + ink.height() / 2.0) / dpr + top - (n.margin() + 14 + 7)) < 1.6);   // level with the line
                if (!(w > 9.5 && w < 13.5 && h > 10 && h < 14.5)) std::printf("  FAILINFO notice %d at %.2f: the mark is %.1f × %.1f\n", m, dpr, w, h);
                if (!shots.isEmpty()) img.save(QStringLiteral("%1/notice_%2_%3%4.png").arg(shots).arg(m).arg(int(dpr * 100)).arg(streamable ? "" : "_plain"));
            }
        }
    }
}

// ==================================================================== YouTube links
static void testYouTube(const QString& tmp) {
    section("YouTube links: read, looked up, heard; whatever goes wrong is said");
    struct Case { const char* text; const char* id; int start; };
    for (const Case& c : {Case{"https://www.youtube.com/watch?v=dQw4w9WgXcQ", "dQw4w9WgXcQ", 0}, Case{"youtube.com/watch?v=dQw4w9WgXcQ&list=PL123&index=4", "dQw4w9WgXcQ", 0},
                          Case{"https://youtu.be/dQw4w9WgXcQ?si=abcDEF&t=83", "dQw4w9WgXcQ", 83}, Case{"  https://m.youtube.com/watch?app=desktop&v=a-b_c1D2E3f&t=1h2m3s ", "a-b_c1D2E3f", 3723},
                          Case{"https://www.youtube.com/shorts/a-b_c1D2E3f", "a-b_c1D2E3f", 0}, Case{"https://www.youtube.com/live/a-b_c1D2E3f?feature=share", "a-b_c1D2E3f", 0},
                          Case{"https://www.youtube-nocookie.com/embed/a-b_c1D2E3f?start=12", "a-b_c1D2E3f", 12}, Case{"https://music.youtube.com/watch?v=a-b_c1D2E3f", "a-b_c1D2E3f", 0},
                          Case{"HTTPS://YOUTU.BE/a-b_c1D2E3f", "a-b_c1D2E3f", 0}}) {
        QString why = "x";
        const YouTube::Link l = YouTube::parse(QString::fromLatin1(c.text), &why);
        CHECK(l.isValid() && l.id == QLatin1String(c.id) && l.start == c.start && why.isEmpty());
        // Nothing else of the link goes on: no playlist, no tracking.
        CHECK(l.watchUrl().toString() == QStringLiteral("https://www.youtube.com/watch?v=%1%2").arg(QLatin1String(c.id), c.start ? QStringLiteral("&t=%1s").arg(c.start) : QString()));
    }
    QStringList reasons;
    for (const char* bad : {"", "hello", "https://vimeo.com/12345", "https://www.youtube.com/playlist?list=PL123", "https://www.youtube.com/@somebody", "https://www.youtube.com/",
                            "https://www.youtube.com/watch?list=PL1", "https://youtu.be/short", "ftp://youtube.com/watch?v=dQw4w9WgXcQ", "https://youtube.com.example.org/watch?v=dQw4w9WgXcQ"}) {
        QString why;
        CHECK(!YouTube::parse(QString::fromLatin1(bad), &why).isValid() && !why.isEmpty());
        reasons << why;
    }
    CHECK(reasons[2].contains("vimeo.com") && reasons[3].contains("playlist") && reasons[4].contains("channel") && reasons[7].contains("incomplete"));
    CHECK(YouTube::looksLikeLink("https://youtu.be/dQw4w9WgXcQ") && !YouTube::looksLikeLink("[tu] y p") && !YouTube::looksLikeLink("see https://youtu.be/dQw4w9WgXcQ now"));

    // What YouTube answers, and what's said about it.
    const YouTube::Link link = YouTube::parse("https://youtu.be/dQw4w9WgXcQ");
    using Status = YouTube::Info::Status;
    const YouTube::Info good = YouTube::interpret(link, 200, R"({"title":"A  Song: live?","author_name":"Somebody"})");
    CHECK(good.found() && good.title == "A Song: live?" && good.channel == "Somebody" && good.problem.isEmpty());
    for (const auto& [code, status] : {std::pair{404, Status::NotFound}, {400, Status::NotFound}, {401, Status::Private}, {403, Status::Private}, {0, Status::Offline}, {429, Status::Busy}, {503, Status::Busy}}) {
        const YouTube::Info i = YouTube::interpret(link, code, "Not Found");
        CHECK(i.status == status && !i.found() && i.problem.size() > 20);
    }
    CHECK(!YouTube::interpret(link, 200, "<html>").found());

    // What's heard: the quiet before and after left out, mixed to one channel, a WAV any player opens.
    {
        using Audio::SoundSink;
        const QString path = tmp + "/heard.wav";
        Audio::SoundFormat f;
        f.rate = 48000; f.channels = 2; f.bytes = 4; f.real = true;
        SoundSink sink(path, f, Audio::SoundListener::kThreshold);
        CHECK(sink.open());
        auto feed = [&](double seconds, double level) {   // in pieces of 10 ms, as Windows gives it
            for (int k = 0; k < int(seconds * 100); ++k) {
                std::vector<float> x(960);
                for (int i = 0; i < 480; ++i) x[size_t(2 * i)] = x[size_t(2 * i + 1)] = float(level * std::sin(i * 0.05759586531));
                sink.add(level > 0 ? x.data() : nullptr, 480);
            }
        };
        feed(3.0, 0);
        CHECK(!sink.started() && sink.seconds() == 0);
        feed(0.5, 0.0005);                                   // a hiss isn't music
        CHECK(!sink.started());
        feed(2.0, 0.3);
        CHECK(sink.started() && sink.takePeak() > 0.29 && std::abs(sink.heard() - 2.25) < 0.02);
        feed(4.0, 0);
        feed(1.0, 0.1);
        feed(9.0, 0);
        CHECK(sink.close());
        qint64 n = 0;
        double loudest = 0;
        QString err;
        std::atomic_bool cancel{false};
        CHECK(Audio::decode(path, [&](const float* p, qint64 c) { n += c; for (qint64 i = 0; i < c; ++i) loudest = std::max(loudest, double(std::abs(p[i]))); return true; }, &cancel, nullptr, &err));
        // 0.25 before, 2 + 4 + 1 of music and the rest in it, 0.75 after.
        CHECK(std::abs(n / double(Audio::kSampleRate) - 8.0) < 0.05 && std::abs(loudest - 0.3) < 0.02);
        // Started over: what was heard (an ad) is gone.
        SoundSink again(path, f, Audio::SoundListener::kThreshold);
        CHECK(again.open());
        std::vector<float> x(960, 0.2f);
        for (int i = 0; i < 100; ++i) again.add(x.data(), 480);
        again.startOver();
        CHECK(!again.started() && again.seconds() == 0);
        for (int i = 0; i < 50; ++i) again.add(x.data(), 480);
        CHECK(again.close() && std::abs(QFileInfo(path).size() - (44 + 24000 * 2)) < 4);
        // 16- and 24-bit outputs too.
        for (int bytes : {2, 3}) {
            Audio::SoundFormat g = f;
            g.real = false; g.bytes = bytes; g.channels = 1;
            SoundSink s(path, g, Audio::SoundListener::kThreshold);
            CHECK(s.open());
            QByteArray raw(bytes * 480, '\0');
            for (int i = 0; i < 480; ++i) raw[bytes * i + bytes - 1] = char(0x40);   // half of full scale
            CHECK(s.add(raw.constData(), 480) && std::abs(s.takePeak() - 0.5) < 0.01 && s.close());
        }
        QFile::remove(path);
    }

    // The card: every way it can go, with a pretended YouTube.
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1280, 860);
    window.show();
    window.go("audio", false);
    wait(200);
    auto* page = window.findChild<AudioReaderPage*>();
    CHECK(page);
    if (!page) return;
    page->setEngine(Audio::Engine::Legacy);
    YouTubeCard* card = page->youTube();
    CHECK(card && card->isVisible());
    if (!card) return;
    const auto realFetch = YouTube::fetch;
    QStringList asked, opened;
    int answer = 404;
    std::atomic_bool hold{false};
    YouTube::fetch = [&](const QString& host, const QString& path, QByteArray* body) {
        asked << host + path;
        while (hold) QThread::msleep(5);
        if (answer == 200) *body = R"({"title":"Clair de lune / Debussy?","author_name":"A pianist"})";
        return answer;
    };
    card->openLink = [&](const QUrl& u) { opened << u.toString(); return true; };
    auto* edit = card->findChild<QLineEdit*>("youTubeLink");
    auto* go = card->findChild<Button*>("youTubeGo");
    CHECK(edit && go);
    const QString shots = qEnvironmentVariable("SHHH_SHOTS");
    auto shoot = [&](const char* name) { if (shots.isEmpty()) return; QDir().mkpath(shots); wait(120); window.grab().save(shots + "/" + name + ".png"); };
    page->ensureWidgetVisible(card);
    shoot("youtube_start");
    edit->setText("https://vimeo.com/1");
    go->click();
    CHECK(card->message().contains("vimeo.com") && asked.isEmpty() && card->stage() == YouTubeCard::Stage::Entry);
    // Said by itself a moment after pasting, too.
    edit->setText("https://www.youtube.com/@somebody");
    wait(600);
    CHECK(card->message().contains("channel"));
    edit->setText("https://youtu.be/dQw4w9WgXcQ?si=tracking");
    CHECK(card->message().isEmpty());
    auto answered = [&] { for (int i = 0; i < 100 && card->stage() == YouTubeCard::Stage::LookingUp; ++i) wait(20); };
    go->click();
    CHECK(card->stage() == YouTubeCard::Stage::LookingUp && !edit->isEnabled());
    answered();
    CHECK(card->stage() == YouTubeCard::Stage::Entry && card->message().contains("no such video") && opened.isEmpty());
    // Only the video's id went to YouTube.
    CHECK(asked.size() == 1 && asked.first() == "www.youtube.com/oembed?format=json&url=https%3A%2F%2Fwww.youtube.com%2Fwatch%3Fv%3DdQw4w9WgXcQ");
    shoot("youtube_missing");
    answer = 0;
    card->begin();
    answered();
    CHECK(card->message().contains("couldn't be reached"));
    answer = 403;
    card->begin();
    answered();
    CHECK(card->message().contains("private") && card->findChild<Button*>("youTubeAnyway")->isVisible());
    // Cancelled while it's looking: a late answer changes nothing.
    answer = 200;
    hold = true;
    card->begin();
    wait(40);
    card->stop();
    hold = false;
    wait(200);
    CHECK(card->stage() == YouTubeCard::Stage::Entry && opened.isEmpty());
    // Found: the browser opens the plain video, and shhh listens (or says why it can't).
    card->begin();
    answered();
    if (card->stage() == YouTubeCard::Stage::Listening) {
        CHECK(opened == QStringList{"https://www.youtube.com/watch?v=dQw4w9WgXcQ"});
        CHECK(card->findChild<QLabel*>("youTubeTitle")->text() == "Clair de lune / Debussy? — A pianist");
        wait(300);
        shoot("youtube_listening");
        const QString heardTo = card->listener().path();
        if (card->listener().running()) {
            CHECK(QFileInfo(heardTo).dir().dirName() == "audio-heard" && QFileInfo(heardTo).fileName() == "Clair de lune Debussy.wav");
            card->stop();
            CHECK(card->stage() == YouTubeCard::Stage::Entry && !QFile::exists(heardTo) && !card->listener().running());
        }
    }
    for (int i = 0; i < 100 && card->stage() == YouTubeCard::Stage::Listening; ++i) wait(20);
    CHECK(card->stage() == YouTubeCard::Stage::Entry);
    card->stop();
    // Dropped on the page, a link lands in the card.
    {
        QMimeData mime;
        mime.setText("https://www.youtube.com/shorts/a-b_c1D2E3f");
        QDragEnterEvent enter(QPoint(60, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page->viewport(), &enter);
        CHECK(enter.isAccepted());
        QDropEvent drop(QPointF(60, 60), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(page->viewport(), &drop);
        CHECK(edit->text() == "https://www.youtube.com/shorts/a-b_c1D2E3f");
        edit->clear();
    }

    // What was heard goes on as any recording; a video with no piano in it is said to have none.
    if (Audio::NoteModel::available()) {
        page->settings().saveMidi = false;
        const int rate = 44100;
        const int before = int(Audio::Store::instance().all().size());
        std::vector<float> hush(size_t(rate * 4), 0.f);
        for (size_t i = 0; i < hush.size(); ++i) hush[i] = 0.004f * std::sin(float(i) * 0.011f);
        const QString quiet = YouTubeCard::folder() + "/Talk only.wav";
        CHECK(writeWav(quiet, hush, rate, 1));
        emit card->heard(quiet, "Talk only");
        for (int i = 0; i < 1500 && page->view() != AudioReaderPage::View::Start; ++i) wait(20);
        CHECK(page->view() == AudioReaderPage::View::Start && card->message().contains("no piano notes"));
        CHECK(int(Audio::Store::instance().all().size()) == before && !QFile::exists(quiet));
        std::vector<float> song(size_t(rate * 4), 0.f);
        for (int i = 0; i < 6; ++i) addTone(song, rate, 0.4 + i * 0.5, 0.4, 60 + 2 * i);
        const QString tune = YouTubeCard::folder() + "/A tune.wav";
        CHECK(writeWav(tune, song, rate, 1));
        emit card->heard(tune, "A tune");
        for (int i = 0; i < 1500 && page->view() == AudioReaderPage::View::Progress; ++i) wait(20);
        CHECK(page->view() == AudioReaderPage::View::Review && page->transcription().notes.size() >= 5 && page->record().title == "A tune");
        const QString id = page->recordId();
        page->closeReview();
        // Deleting the reading deletes the sound shhh recorded for it (never a file of yours).
        CHECK(QFile::exists(tune));
        Audio::Store::instance().remove(id);
        for (int i = 0; i < 100 && QFile::exists(tune); ++i) wait(40);       // (the player lets go of it first)
        CHECK(!QFile::exists(tune));
    }
    YouTube::fetch = realFetch;

    // The real thing, when asked for (SHHH_TEST_LISTEN=1): a tone too quiet to notice, played by this
    // PC, heard back.
    if (qEnvironmentVariableIsSet("SHHH_TEST_LISTEN")) {
        const int rate = 48000;
        std::vector<float> tone(size_t(rate * 3), 0.f);
        for (size_t i = 0; i < tone.size(); ++i) tone[i] = 0.006f * std::sin(float(i) * 0.0576f);
        const QString src = tmp + "/tone.wav", dst = tmp + "/loop.wav";
        CHECK(writeWav(src, tone, rate, 2));
        Audio::SoundListener l;
        bool done = false, ok = false;
        QObject::connect(&l, &Audio::SoundListener::finished, &l, [&](bool good) { done = true; ok = good; });
        CHECK(l.start(dst));
        wait(500);
        Audio::Playback player;
        player.open(src);
        for (int i = 0; i < 100 && !player.isReady(); ++i) wait(20);
        player.setVolume(1.0);
        player.play();
        double most = 0;
        for (int i = 0; i < 900 && !done; ++i) { wait(20); most = std::max(most, l.level()); }
        std::printf("  listening: %s, %.2f s, loudest %.4f%s\n", ok ? "heard" : "not heard", l.seconds(), most, ok ? "" : qPrintable(": " + l.error()));
        CHECK(done && ok && l.seconds() > 2.5);
    }
}

// ==================================================================== the note check: recordings
namespace {
struct Score2 { int found = 0, extra = 0; double f1 = 0; };
Score2 scoreOf(const QVector<Audio::Note>& notes, const QVector<Expected>& expected, double tolerance = 0.05) {
    Score2 s;
    s.found = matched(notes, expected, tolerance, &s.extra, nullptr);
    s.f1 = notes.isEmpty() && expected.isEmpty() ? 1 : 2.0 * s.found / std::max<double>(1, notes.size() + expected.size());
    return s;
}
QVector<qint16> soundOf(const QString& path) {
    QVector<qint16> out;
    std::atomic_bool cancel{false};
    QString err;
    Audio::decode(path, [&](const float* p, qint64 n) { for (qint64 i = 0; i < n; ++i) out << qint16(std::lround(std::clamp(p[i], -1.f, 1.f) * 32767)); return true; }, &cancel, nullptr, &err);
    return out;
}
} // namespace

namespace {
// A tone nearer a piano's than addTone: each overtone dies at its own pace, two strings a hair apart,
// the overtones stretched by register, a low string's fundamental weak, and the hammer's knock.
void addPiano(std::vector<float>& buf, int rate, double start, double length, int midi, double amp, std::mt19937& rng) {
    constexpr double pi = 3.14159265358979323846;
    const double f0 = 440.0 * std::pow(2.0, (midi - 69) / 12.0), stretch = 0.00012 * std::exp((midi - 45) * 0.055);
    const qint64 a = qint64(start * rate), held = qint64(length * rate), tail = qint64(0.35 * rate);
    auto any = [&rng] { return double(rng() % 1000000) / 1e6; };
    const double dark = 1.0 + 1.4 * (1 - amp) + 0.02 * std::max(0, midi - 60);
    const int overtones = midi < 55 ? 20 : 12;
    for (int h = 1; h <= overtones; ++h) {
        const double f = h * f0 * std::sqrt((1 + stretch * h * h) / (1 + stretch));
        if (f > rate / 2.0 - 1000) break;
        double g = std::pow(h, -dark) * (0.6 + 0.8 * any());
        if (midi < 45 && h == 1) g *= 0.35;
        g *= std::abs(std::sin(pi * h * 0.125)) * 0.8 + 0.2;                 // struck an eighth along the string
        const double fast = 1.2 + f / 900.0, slow = 0.25 + f / 6000.0, phase = 2 * pi * any(), apart = 0.15 + 0.35 * any();
        for (qint64 i = 0; i < held + tail && a + i < qint64(buf.size()); ++i) {
            const double t = double(i) / rate;
            double env = std::min(1.0, t / 0.004) * (0.7 * std::exp(-t * fast) + 0.3 * std::exp(-t * slow));
            if (i > 1000 && env < 1e-5) break;
            if (i > held) env *= std::exp(-double(i - held) / rate / 0.06);
            buf[size_t(a + i)] += float(0.16 * amp * g * env * (std::sin(2 * pi * f * t + phase) + 0.6 * std::sin(2 * pi * (f + apart) * t)));
        }
    }
    double knock = 0;
    for (qint64 i = 0; i < qint64(0.03 * rate) && a + i < qint64(buf.size()); ++i) {
        knock += 0.12 * ((2 * any() - 1) - knock);
        buf[size_t(a + i)] += float(0.25 * amp * knock * std::exp(-double(i) / rate / 0.008));
    }
}
void addRoom(std::vector<float>& x, int rate) {                               // its echoes
    const std::vector<float> dry = x;
    for (double d : {0.0297, 0.0371, 0.0411, 0.0533}) {
        const size_t n = size_t(d * rate);
        std::vector<float> z(x.size(), 0.f);
        for (size_t i = n; i < x.size(); ++i) z[i] = dry[i - n] + 0.72f * z[i - n];
        for (size_t i = 0; i < x.size(); ++i) x[i] += 0.045f * z[i];
    }
}
} // namespace

// What the check suggests for recordings with every note known, as they're read and with wrong keys,
// moved starts and left-out notes put in: nearly all of it right, and the notes better for it.
static void testAudioCheckPiano(const QString& tmp) {
    using namespace Audio;
    const int rate = 44100;
    int right = 0, wrong = 0;
    for (const bool octaves : {false, true}) {
        std::mt19937 rng(octaves ? 14 : 13);
        auto any = [&rng] { return double(rng() % 1000000) / 1e6; };
        std::vector<float> song(size_t(rate * 22), 0.f);
        QVector<Expected> expected;
        auto put = [&](double at, double len, int midi, double amp) {
            for (const Expected& e : expected) if (e.midi == midi && std::abs(e.start - at) < 0.04) return;   // (one key, once)
            addPiano(song, rate, at, len, midi, amp, rng);
            expected << Expected{at, len, midi};
        };
        for (int bar = 0; bar < 10; ++bar) {
            const double t = 0.5 + bar * 2.0;
            if (octaves) {                                                       // a melody in octaves over broken chords held on
                const int r = QVector<int>{45, 41, 48, 43}[bar % 4];
                const int up[] = {0, 7, 12, 16, 19, 16, 12, 7};
                for (int k = 0; k < 8; ++k) put(t + k * 0.25, 1.95 - k * 0.22, r + up[k], 0.3 + 0.2 * any());
                for (int k = 0; k < 3; ++k) {
                    const int m = r + 31 + int(any() * 3) * 2;
                    put(t + 0.75 * k, k == 1 ? 0.7 : 0.45, m, 0.8);
                    put(t + 0.75 * k, k == 1 ? 0.7 : 0.45, m - 12, 0.6);
                }
            } else {                                                             // octaves in the left hand, quick figures above
                const int r = QVector<int>{36, 41, 43, 38, 33, 40}[bar % 6];
                for (int k = 0; k < 2; ++k) { put(t + k, 0.9, r, 0.75); put(t + k, 0.9, r + 12, 0.6); }
                const int shape[] = {0, 4, 7, 12, 7, 4, 2, 7};
                for (int k = 0; k < 8; ++k) put(t + k * 0.25, 0.23, r + 36 + shape[(k + bar) % 8], 0.35 + 0.5 * any());
            }
        }
        addRoom(song, rate);
        const QString path = tmp + (octaves ? "/piano2.wav" : "/piano1.wav");
        CHECK(writeWav(path, song, rate, 1));
        const QVector<qint16> sound = soundOf(path);
        Settings set;
        set.saveMidi = false;
        set.engine = Engine::Legacy;
        Job job;
        QString err;
        CHECK(job.start(path, set, &err) && runJob(job, 180000) && job.succeeded());
        if (!job.succeeded()) return;
        const Activations act = job.activations();
        for (int round = 0; round < 3; ++round) {
            Settings how = set;
            if (round == 2) how.detection = 5;                                  // only the clearest starts
            Transcription t = round == 2 ? analyze(act, job.waveform(), how) : job.transcription();
            if (round == 1) {
                QSet<int> touched;
                auto pick = [&](int low) -> Note* {
                    for (int i = 0; i < 400; ++i) {
                        Note& n = t.notes[int(rng() % uint(t.notes.size()))];
                        bool real = n.midi >= low && !touched.contains(n.id), there = false;
                        for (const Expected& e : expected) there |= e.midi == n.midi && std::abs(e.start - n.start) < 0.04;
                        if (real && there) { touched.insert(n.id); return &n; }
                    }
                    return nullptr;
                };
                for (int i = 0; i < 6; ++i) if (Note* n = pick(60)) n->midi += QVector<int>{12, -12, 1, -1, 12, -1}[i];
                for (int i = 0; i < 2; ++i) if (Note* n = pick(40)) n->start += i ? 0.08 : -0.07;
                QVector<int> gone;
                for (int i = 0; i < 4; ++i) if (Note* n = pick(40)) gone << n->id;
                for (int id : gone) t.notes.removeAt(t.indexOf(id));
                t.sort();
            }
            const Score2 before = scoreOf(t.notes, expected);
            Transcription u = t;
            for (const Finding& f : checkNotes(t, act, sound, how)) {
                if (!f.likely()) continue;
                Transcription one = t;
                applyFinding(&one, f);
                const double after = scoreOf(one.notes, expected).f1;
                if (after > before.f1 + 1e-9) ++right; else if (after < before.f1 - 1e-9) ++wrong;
                applyFinding(&u, f);
            }
            const Score2 after = scoreOf(u.notes, expected);
            std::printf("  %-26s %-24s F1 %.3f (%d of %d, %d others) -> %.3f (%d, %d others)\n", octaves ? "a melody in octaves" : "octaves and quick figures",
                        round == 0 ? "as read" : round == 1 ? "with mistakes put in" : "only the clearest starts", before.f1, before.found, int(expected.size()), before.extra, after.f1, after.found, after.extra);
            CHECK(after.f1 > before.f1);
        }
        Store::instance().remove(job.record().id);
    }
    std::printf("  likely suggestions: %d right, %d wrong\n", right, wrong);
    CHECK(right >= 60 && wrong * 10 <= right);
}

static void testAudioCheck(const QString& tmp) {
    section("Advanced Auto-Check, recordings: finds what was done to a transcription, and what the note model missed");
    using namespace Audio;
    if (!NoteModel::available()) { CHECK(false); return; }
    testAudioCheckPiano(tmp);
    // A piece with chords, octaves, repeated and quiet notes.
    const int rate = 44100;
    std::vector<float> song(size_t(rate * 26), 0.f);
    QVector<Expected> expected;
    auto put = [&](double at, double len, int midi, double amp) { addTone(song, rate, at, len, midi, amp); expected << Expected{at, len, midi}; };
    const int tune[] = {72, 76, 79, 77, 76, 74, 72, 71, 72, 79, 84, 83, 81, 79, 77, 74};
    const int bass[][3] = {{48, 55, 64}, {43, 50, 59}, {45, 52, 60}, {41, 48, 57}};
    for (int bar = 0; bar < 12; ++bar) {
        const double t = 0.5 + bar * 2.0;
        for (int k = 0; k < 4; ++k) put(t + k * 0.5, 0.44, tune[(bar * 4 + k) % 16] - (bar % 3 == 2 ? 2 : 0), k % 2 ? 0.5 : 0.8);
        for (int m : bass[bar % 4]) put(t, 1.7, m, 0.6);
        if (bar % 3 == 1) put(t + 1.25, 0.2, 67, 0.3);
    }
    const QString path = tmp + "/check.wav";
    CHECK(writeWav(path, song, rate, 1));
    const QVector<qint16> sound = soundOf(path);
    Settings set;
    set.saveMidi = false;
    set.engine = Engine::Legacy;
    Job job;
    QString err;
    CHECK(job.start(path, set, &err) && runJob(job, 180000) && job.succeeded());
    if (!job.succeeded()) return;
    const Transcription read = job.transcription();
    const Activations act = job.activations();
    auto show = [](const char* what, const Score2& s, int of) { std::printf("  %-34s %3d of %d, %2d others, F1 %.3f\n", what, s.found, of, s.extra, s.f1); };
    const Score2 asRead = scoreOf(read.notes, expected);
    show("as read", asRead, int(expected.size()));

    auto applyLikely = [&](Transcription t, const QVector<Finding>& found, int* applied) {
        *applied = 0;
        for (const Finding& f : found) if (f.likely() && applyFinding(&t, f)) ++*applied;
        return t;
    };
    // ---- As read: it leaves good notes alone, and doesn't make things worse.
    {
        QElapsedTimer clock;
        clock.start();
        double last = 0;
        const QVector<Finding> f = checkNotes(read, act, sound, set, nullptr, [&](double v) { CHECK(v >= last - 1e-9); last = v; });
        const qint64 ms = clock.elapsed();
        int applied = 0;
        const Transcription t = applyLikely(read, f, &applied);
        const Score2 s = scoreOf(t.notes, expected);
        std::printf("  checked %d notes in %lld ms: %d suggestions, %d applied\n", int(read.notes.size()), ms, int(f.size()), applied);
        for (const Finding& x : f) std::printf("    %.2f %s — %s\n", x.sure, qPrintable(x.title), qPrintable(x.why));
        show("as read, likely ones applied", s, int(expected.size()));
        CHECK(s.f1 > asRead.f1 + 0.05);                              // better than the model alone made it
        CHECK(last == 1.0);
    }
    // ---- With things done to it: found and put right.
    {
        Transcription t = read;
        QStringList done;
        std::mt19937 rng(7);
        QSet<int> touched;
        auto pick = [&](auto ok) -> Note* {
            for (int tries = 0; tries < 400; ++tries) {
                Note& n = t.notes[int(rng() % uint(t.notes.size()))];
                if (touched.contains(n.id) || !ok(n)) continue;
                touched.insert(n.id);
                return &n;
            }
            return nullptr;
        };
        auto real = [&](const Note& n) { for (const Expected& e : expected) if (e.midi == n.midi && std::abs(e.start - n.start) < 0.04) return true; return false; };
        for (int i = 0; i < 3; ++i) if (Note* n = pick([&](const Note& x) { return real(x) && x.midi >= 70 && x.midi <= 84; })) { n->midi += i % 2 ? -12 : 12; done << "octave"; }
        for (int i = 0; i < 3; ++i) if (Note* n = pick([&](const Note& x) { return real(x) && x.midi >= 60; })) { n->midi += i % 2 ? 1 : -1; done << "semitone"; }
        for (int i = 0; i < 3; ++i) if (Note* n = pick([&](const Note& x) { return real(x) && x.length() > 0.3; })) { n->start += i % 2 ? 0.08 : -0.07; done << "start"; }
        for (int i = 0; i < 2; ++i)   // notes of a bass chord drifting apart
            for (int m : bass[i + 1]) if (Note* n = pick([&](const Note& x) { return x.midi == m && std::abs(x.start - (2.5 + i * 2.0)) < 0.05; })) n->start += 0.018 * (m % 3);
        QVector<int> removed;
        for (int i = 0; i < 4; ++i) if (Note* n = pick(real)) removed << n->id;
        for (int id : removed) { t.notes.removeAt(t.indexOf(id)); done << "removed"; }
        t.sort();
        const Score2 broken = scoreOf(t.notes, expected);
        show("with mistakes put in", broken, int(expected.size()));
        const QVector<Finding> f = checkNotes(t, act, sound, set);
        QHash<int, int> kinds;
        for (const Finding& x : f) ++kinds[int(x.kind)];
        std::printf("  %d suggestions: %d missing, %d pitch, %d extra, %d timing, %d chord, %d right\n", int(f.size()), kinds.value(0), kinds.value(1), kinds.value(2), kinds.value(3), kinds.value(4), kinds.value(5));
        int applied = 0;
        const Transcription fixed = applyLikely(t, f, &applied);
        const Score2 s = scoreOf(fixed.notes, expected);
        show("likely ones applied", s, int(expected.size()));
        CHECK(broken.f1 < asRead.f1 - 0.02);
        CHECK(s.f1 > broken.f1 + 0.6 * (asRead.f1 - broken.f1));     // most of the damage undone
        CHECK(kinds.value(int(Finding::Kind::Pitch)) >= 4);
        // (A note written an octave off is one wrong pitch, not a missing note and an extra one.)
        CHECK(kinds.value(int(Finding::Kind::Missing)) >= 2 && kinds.value(int(Finding::Kind::Missing)) + kinds.value(int(Finding::Kind::Pitch)) >= 8);
        CHECK(kinds.value(int(Finding::Kind::Chord)) >= 1);
        // Nothing but suggestions: the notes are as they were until one is applied.
        CHECK(scoreOf(t.notes, expected).f1 == broken.f1);
        for (const Finding& x : f) CHECK(!x.title.isEmpty() && !x.why.isEmpty() && !x.fix.isEmpty() && !x.changes.isEmpty() && x.sure > 0 && x.sure <= 1);
        // Applied once, it no longer applies; a note you've touched since is left alone.
        if (!f.isEmpty()) {
            Transcription u = t;
            CHECK(stillApplies(u, f.first()) && applyFinding(&u, f.first()) && !stillApplies(u, f.first()) && !applyFinding(&u, f.first()));
            for (const Finding& x : f)
                if (x.kind == Finding::Kind::Pitch) {
                    Transcription w = t;
                    w.find(x.changes.first().id)->edited = true;
                    CHECK(!stillApplies(w, x));
                    break;
                }
        }
    }
    // ---- Quiet notes the model wasn't let to find: heard by measuring the recording.
    {
        Settings shy = set;
        shy.detection = 5;
        const Transcription t = analyze(act, job.waveform(), shy);
        const Score2 before = scoreOf(t.notes, expected);
        int applied = 0;
        const QVector<Finding> f = checkNotes(t, act, sound, shy);
        const Score2 after = scoreOf(applyLikely(t, f, &applied).notes, expected);
        show("only the clearest starts", before, int(expected.size()));
        show("likely ones applied", after, int(expected.size()));
        CHECK(after.f1 >= before.f1 && after.extra <= before.extra + 2);
        if (before.found < int(expected.size()) - 3) CHECK(after.found > before.found);
    }
    // Cancelled: nothing comes of it.
    {
        std::atomic_bool cancel{true};
        CHECK(checkNotes(read, act, sound, set, &cancel).isEmpty());
        CHECK(checkNotes(Transcription{}, Activations{}, {}, set).isEmpty());
    }

    // ---- In the page: checked in the background, shown, skipped, applied, undone.
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1280, 900);
    window.show();
    window.go("audio", false);
    wait(150);
    auto* page = window.findChild<AudioReaderPage*>();
    page->settings() = set;
    const Record r = job.record();
    CHECK(page->openRecord(r.id, &err));
    CHECK(page->checkPanel()->state() == TranscribeUi::CheckPanel::State::Idle);
    // A wrong note to find: one that starts by itself (under a chord, an octave can hide among its overtones).
    int wrong = 0;
    for (const Note& n : page->transcription().notes) {
        bool alone = n.midi >= 70 && n.midi <= 80 && n.confidence == Transcribe::Confidence::High;
        for (const Note& o : page->transcription().notes) alone &= o.id == n.id || std::abs(o.start - n.start) > 0.1 || o.midi > n.midi + 12;
        for (const Note& o : page->transcription().notes) alone &= !(o.midi == n.midi + 12 && std::abs(o.start - n.start) < 0.1);
        if (alone && !wrong) wrong = n.id;
    }
    CHECK(wrong != 0);
    Transcription spoiled = page->transcription();
    spoiled.find(wrong)->midi += 12;
    page->edit("Spoil", [&](Transcription* t) { *t = spoiled; return true; });
    const int was = int(page->transcription().notes.size());
    auto* checkButton = page->findChild<Button*>("audioCheckNotes");
    CHECK(checkButton && checkButton->isVisible());
    checkButton->click();
    CHECK(page->checking() && page->checkPanel()->state() == TranscribeUi::CheckPanel::State::Checking);
    for (int i = 0; i < 3000 && page->checking(); ++i) wait(20);
    CHECK(!page->checking() && page->checkPanel()->state() == TranscribeUi::CheckPanel::State::Results);
    CHECK(int(page->transcription().notes.size()) == was && page->transcription().find(wrong)->midi == spoiled.find(wrong)->midi);   // nothing changed by itself
    int which = 0;
    for (const Finding& f : page->findings()) if (f.notes().contains(wrong)) which = f.id;
    if (!which) {
        const Note* w = page->transcription().find(wrong);
        std::printf("  FAILINFO the wrong note: %s at %.2f s for %.2f s, attack %.2f strength %.2f\n", qPrintable(w->name()), w->start, w->length(), w->attack, w->strength);
        for (const Note& n : page->transcription().notes) if (std::abs(n.start - w->start) < 0.6) std::printf("  FAILINFO   near: %s at %.2f-%.2f\n", qPrintable(n.name()), n.start, n.end);
        for (const Finding& f : page->findings()) if (std::abs(f.at - w->start) < 0.6) std::printf("  FAILINFO   said: %.2f %s\n", f.sure, qPrintable(f.title));
    }
    CHECK(which != 0);
    if (which) {
        page->showFinding(which);
        CHECK(page->roll()->selection().contains(wrong) && !page->roll()->ghosts().isEmpty());
        page->pause();
        const QString shots = qEnvironmentVariable("SHHH_SHOTS");
        if (!shots.isEmpty()) {
            QDir().mkpath(shots);
            wait(200);
            window.grab().save(shots + "/check_audio_roll.png");
            page->ensureWidgetVisible(page->checkPanel(), 0, 20);
            wait(200);
            window.grab().save(shots + "/check_audio.png");
        }
        for (const int width : {900, 1080}) {   // and it fits a small window, navigation open
            window.resize(width, 700);
            wait(250);
            CHECK_EQ(misfits(page, QStringLiteral("a recording's review at %1").arg(width)), 0);
            if (!shots.isEmpty()) {
                page->verticalScrollBar()->setValue(0);
                wait(100);
                window.grab().save(QStringLiteral("%1/review_audio_%2.png").arg(shots).arg(width));
                page->ensureWidgetVisible(page->roll(), 0, 60);
                wait(100);
                window.grab().save(QStringLiteral("%1/review_audio_roll_%2.png").arg(shots).arg(width));
            }
        }
        window.resize(1280, 900);
        wait(200);
        const int count = page->checkPanel()->count();
        CHECK(page->applyFindings({which}) && page->transcription().find(wrong)->midi == spoiled.find(wrong)->midi - 12 && page->transcription().find(wrong)->edited);
        CHECK(page->checkPanel()->count() == count - 1 && page->roll()->ghosts().isEmpty());
        page->undo();
        CHECK(page->transcription().find(wrong)->midi == spoiled.find(wrong)->midi && page->checkPanel()->count() == count);   // and it's offered again
        emit page->checkPanel()->skip(which);
        CHECK(page->checkPanel()->count() == count - 1 && page->transcription().find(wrong)->midi == spoiled.find(wrong)->midi);
    }
    // Cancelled, or closed, while it works.
    checkButton->click();
    CHECK(page->checking());
    page->findChild<Button*>("audioCheckCancel")->click();
    CHECK(!page->checking() && page->checkPanel()->state() == TranscribeUi::CheckPanel::State::Idle);
    checkButton->click();
    page->closeReview();
    CHECK(!page->checking());
    wait(300);
    // The recording gone: said.
    bool moved = false;
    for (int i = 0; i < 100 && !moved; ++i) { moved = QFile::rename(path, path + ".moved"); if (!moved) wait(40); }   // (the player lets go of it first)
    CHECK(moved && page->openRecord(r.id, &err));
    checkButton->click();
    CHECK(!page->checking() && page->checkPanel()->state() == TranscribeUi::CheckPanel::State::Problem && page->checkPanel()->summary().contains("isn't at"));
    QFile::rename(path + ".moved", path);
    page->closeReview();
    Store::instance().remove(r.id);
}

// ==================================================================== the note check: pages
static void testScoreCheck(const QString& tmp) {
    Q_UNUSED(tmp);
    section("Advanced Auto-Check, pages: the engine's own readings against the truth, and mistakes put in");
    using namespace Transcribe;
    const QString dir = corpusDir();
    CHECK(!dir.isEmpty());
    if (dir.isEmpty()) return;
    auto f1 = [](const Accuracy& a) { return 2.0 * a.matched / std::max(1, a.truth + a.read); };
    auto likely = [](Score s, const QVector<Finding>& found, int* applied) {
        *applied = 0;
        for (const Finding& f : found) if (f.likely() && applyFinding(&s, f)) ++*applied;
        return s;
    };
    double before = 0, after = 0;
    int pieces = 0;
    QHash<QString, Score> clean;
    QDir engineDir(qEnvironmentVariableIsSet("SHHH_TEST_ENGINE_DIR") ? qEnvironmentVariable("SHHH_TEST_ENGINE_DIR") : dir + "/engine");
    for (const QString& name : {QStringLiteral("grand-staff-basics"), QStringLiteral("simple-melody"), QStringLiteral("dense-chords"), QStringLiteral("separate-hands"),
                                QStringLiteral("rhythms"), QStringLiteral("meters-tempi"), QStringLiteral("repeats-pages"), QStringLiteral("small-print"), QStringLiteral("tempo-marks")}) {
        if (!QFile::exists(engineDir.filePath(name + ".xml"))) continue;
        Score s;
        QString err;
        CHECK(readMusicXmlFile(engineDir.filePath(name + ".xml"), ReadOptions{}, &s, &err));
        OmrBook book;
        CHECK(readOmrBook(engineDir.filePath(name + ".omr"), &book, &err));
        applyGeometry(&s, book);
        validate(&s);
        const QVector<TruthNote> truth = truthOf(dir + "/" + name + ".mid");
        const Accuracy a = compareToTruth(perform(s, true), truth);
        QElapsedTimer clock;
        clock.start();
        const QVector<Finding> found = checkScore(s);
        const qint64 ms = clock.elapsed();
        int applied = 0;
        Score t = likely(s, found, &applied);
        validate(&t);
        const Accuracy b = compareToTruth(perform(t, true), truth);
        int loose = 0;
        for (const Measure& m : s.measures) loose += int(m.loose.size());
        std::printf("  %-20s F1 %.4f → %.4f · %d suggestions, %d applied, %d heads left out, %lld ms\n", qPrintable(name), f1(a), f1(b), int(found.size()), applied, loose, ms);
        for (const Finding& f : found) std::printf("    %.2f %s — %s [%s]\n", f.sure, qPrintable(f.title), qPrintable(f.why), qPrintable(f.fix));
        CHECK(f1(b) >= f1(a) - 1e-9);                  // what it calls likely never makes it worse
        before += f1(a);
        after += f1(b);
        ++pieces;
        if (f1(a) > 0.9999) clean.insert(name, s);
        for (const Finding& f : found) CHECK(!f.title.isEmpty() && !f.why.isEmpty() && !f.fix.isEmpty() && !f.changes.isEmpty());
    }
    std::printf("  all %d: F1 %.4f → %.4f; %d read without a mistake\n", pieces, before / pieces, after / pieces, int(clean.size()));
    CHECK(clean.size() >= 5);
    CHECK(after > before + 0.05);                      // and where the engine did go wrong, it's put right

    // ---- The mistakes a recognizer makes, put into pages read right: found, and put right.
    struct Mistake { const char* what; std::function<bool(Score*)> make; };
    auto beside = [](const Score& s, const Note& n, int* count) {   // notes of the same moment on its staff
        *count = 0;
        for (const Note& o : s.notes) *count += o.measure == n.measure && o.offset == n.offset && o.staff == n.staff;
    };
    const QVector<Mistake> mistakes{
        {"a head left out of the rhythm", [&](Score* s) {
            for (int i = 0; i < s->notes.size(); ++i) {
                const Note n = s->notes[i];
                int count = 0;
                beside(*s, n, &count);
                if (n.measure < 1 || n.page < 0 || count < 2) continue;
                LooseHead h;
                h.staff = n.staff; h.step = n.step; h.octave = n.octave; h.page = n.page; h.box = n.box; h.grade = 0.8;
                h.kind = n.duration < Frac(2) ? 0 : n.duration < Frac(4) ? 1 : 2;
                s->measures[n.measure].loose << h;
                s->measures[n.measure].unplacedHeads = 1;
                s->notes.removeAt(i);
                return true;
            }
            return false;
        }},
        {"a chord split in two", [&](Score* s) {
            for (Note& n : s->notes) {
                int count = 0;
                beside(*s, n, &count);
                if (n.measure < 1 || n.page < 0 || count < 3 || !(Frac(1, 2) < n.duration) || n.accidental != kNoAccidental) continue;
                const Frac to = n.offset + Frac(1, 4);
                bool free = to < s->measures[n.measure].length;
                for (const Note& o : s->notes) free &= !(o.measure == n.measure && o.offset == to);
                if (!free) continue;
                n.offset = to;
                s->sort();
                return true;
            }
            return false;
        }},
        {"a dot read that isn't there", [&](Score* s) {
            // One voice of a measure pushed on by half a note.
            for (int i = 0; i < s->notes.size(); ++i) {
                const Note n = s->notes[i];
                if (n.measure < 1 || n.measure + 1 >= s->measures.size() || n.page < 0 || n.duration != Frac(1) || n.dots || s->measures[n.measure].length != s->measures[n.measure].expected) continue;
                int later = 0;
                Frac end;
                for (const Note& o : s->notes) if (o.measure == n.measure && o.staff == n.staff && o.voice == n.voice) { later += n.offset < o.offset; end = std::max(end, o.offset + o.duration); }
                if (later < 2 || end != s->measures[n.measure].length) continue;
                for (Note& o : s->notes) {
                    if (o.measure != n.measure || o.staff != n.staff || o.voice != n.voice) continue;
                    if (o.offset == n.offset) { o.duration = o.duration * Frac(3, 2); o.dots = 1; }
                    else if (n.offset < o.offset) o.offset = o.offset + Frac(1, 2);
                }
                s->measures[n.measure].length = s->measures[n.measure].length + Frac(1, 2);
                s->sort();
                return true;
            }
            return false;
        }},
        {"a chord left out, the one before in its place", [&](Score* s) {
            for (int m = 1; m < s->measures.size(); ++m) {
                QMap<double, QVector<int>> by;
                Frac fill;
                bool fits = !s->measures[m].implicit;
                for (int i = 0; i < s->notes.size(); ++i) if (s->notes[i].measure == m) { by[s->notes[i].offset.value()] << i; fits &= s->notes[i].page >= 0 && !s->notes[i].grace; }
                for (const auto& at : by) {
                    Frac least(1000);
                    for (int i : at) least = std::min(least, s->notes[i].duration);
                    fits &= !(least < Frac(1));
                    fill += least;
                }
                if (!fits || by.size() < 2 || fill != s->measures[m].expected) continue;
                const QVector<int> out = by.last(), held = std::prev(by.end(), 2).value();
                const Frac to = s->notes[out.first()].offset;
                bool room = true;
                for (int i : held) room &= !(s->measures[m].expected < to + s->notes[i].duration);
                if (!room) continue;
                for (int i : out) {
                    const Note n = s->notes[i];
                    LooseHead h;
                    h.staff = n.staff; h.step = n.step; h.octave = n.octave; h.page = n.page; h.box = n.box; h.grade = 0.8; h.accidental = n.accidental;
                    h.kind = n.duration < Frac(2) ? 0 : n.duration < Frac(4) ? 1 : 2;
                    s->measures[m].loose << h;
                }
                s->measures[m].unplacedHeads = int(out.size());
                for (int i : held) s->notes[i].offset = to;
                QVector<int> gone = out;
                std::sort(gone.begin(), gone.end(), std::greater<>());
                for (int i : gone) s->notes.removeAt(i);
                s->sort();
                return true;
            }
            return false;
        }},
        {"a second head where one is printed", [&](Score* s) {
            for (const Note& n : QVector<Note>(s->notes)) {
                int count = 0;
                beside(*s, n, &count);
                if (n.measure < 1 || n.page < 0 || count != 1) continue;
                Note m = n;
                m.id = s->nextId++;
                m.midi += 2;
                spell(m.midi, s->measures[m.measure].fifths, &m.step, &m.alter, &m.octave);
                m.engineScore = std::max(0.0, n.engineScore - 0.25);
                s->notes << m;
                s->sort();
                return true;
            }
            return false;
        }},
    };
    for (const Mistake& k : mistakes) {
        int made = 0, righted = 0, suggested = 0;
        for (auto it = clean.begin(); it != clean.end(); ++it) {
            Score s = it.value();
            const QVector<TruthNote> truth = truthOf(dir + "/" + it.key() + ".mid");
            if (!k.make(&s)) continue;
            validate(&s);
            const double broken = f1(compareToTruth(perform(s, true), truth));
            if (broken > 0.9999) continue;
            ++made;
            const QVector<Finding> found = checkScore(s);
            suggested += !found.isEmpty();
            Score t = s;
            for (const Finding& f : found) applyFinding(&t, f);
            validate(&t);
            const double fixed = f1(compareToTruth(perform(t, true), truth));
            righted += fixed > 0.9999;
            if (fixed < 0.9999) {
                std::printf("    %s, %s: %.4f → %.4f\n", qPrintable(it.key()), k.what, broken, fixed);
                for (const Finding& f : found) std::printf("      %.2f %s [%s]\n", f.sure, qPrintable(f.title), qPrintable(f.fix));
            }
        }
        std::printf("  %-36s put into %d pieces: noticed in %d, put right in %d\n", k.what, made, suggested, righted);
        CHECK(made >= 2 && righted * 10 >= made * 7);
    }
    // Kept with the transcription: the heads left out come back as they were.
    if (!clean.isEmpty()) {
        Score s = clean.begin().value();
        LooseHead h;
        h.staff = 2; h.step = 'E'; h.octave = 3; h.kind = 1; h.grade = 0.7; h.sureStaff = false; h.page = 0; h.box = QRectF(0.1, 0.2, 0.01, 0.02);
        s.measures[1].loose << h;
        const Score back = Score::fromJson(s.toJson());
        CHECK(back.measures[1].loose.size() == 1);
        const LooseHead& g = back.measures[1].loose.first();
        CHECK(g.staff == 2 && g.step == 'E' && g.octave == 3 && g.kind == 1 && !g.sureStaff && g.page == 0 && std::abs(g.box.x() - 0.1) < 1e-6);
    }

    // ---- In the page.
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1280, 900);
    window.show();
    window.go("transcribe", false);
    wait(150);
    auto* page = window.findChild<TranscribePage*>();
    CHECK(page);
    if (!page) return;
    Record r;
    r.id = TranscriptionStore::instance().newId();
    r.title = "Check me";
    r.pdfName = "dense-chords.pdf";
    r.pdfPath = dir + "/dense-chords.pdf";
    r.status = "recognized";
    r.pages = {0};
    r.sheetPages = {0};
    const QString engine = TranscriptionStore::instance().folderOf(r.id) + "/engine";
    QDir().mkpath(engine);
    QFile::copy(dir + "/engine/dense-chords.xml", engine + "/dense-chords.xml");
    QFile::copy(dir + "/engine/dense-chords.omr", engine + "/dense-chords.omr");
    Score s;
    QString err;
    CHECK(readAgain(r, TranscriptionStore::instance().folderOf(r.id), Settings{}, &s, &err));
    for (Measure& m : s.measures) m.loose.clear();      // as one kept by an earlier version: read from the book again
    r.notes = int(s.notes.size());
    TranscriptionStore::instance().put(r);
    CHECK(TranscriptionStore::instance().saveScore(r.id, s));
    CHECK(page->openRecord(r.id, &err));
    auto* checkButton = page->findChild<Button*>("pdfCheckNotes");
    CHECK(checkButton);
    const QByteArray wasNotes = QJsonDocument(s.toJson()).toJson();
    checkButton->click();
    CHECK(page->checking());
    for (int i = 0; i < 1500 && page->checking(); ++i) wait(20);
    CHECK(!page->checking() && page->checkPanel()->state() == TranscribeUi::CheckPanel::State::Results);
    const QVector<Finding> found = page->findings();
    std::printf("  in the page: %s\n", qPrintable(page->checkPanel()->summary()));
    CHECK(!found.isEmpty() && page->checkPanel()->count() == found.size());
    if (!found.isEmpty()) {
        page->showFinding(found.first().id);
        const QString shots = qEnvironmentVariable("SHHH_SHOTS");
        for (const int width : {900, 1080}) {   // it fits a small window, navigation open
            window.resize(width, 700);
            wait(250);
            CHECK_EQ(misfits(page, QStringLiteral("a transcription's review at %1").arg(width)), 0);
            if (!shots.isEmpty()) {
                QDir().mkpath(shots);
                page->verticalScrollBar()->setValue(0);
                wait(100);
                window.grab().save(QStringLiteral("%1/review_pdf_%2.png").arg(shots).arg(width));
            }
        }
        window.resize(1280, 900);
        wait(200);
        if (!shots.isEmpty()) {
            QDir().mkpath(shots);
            wait(700);
            window.grab().save(shots + "/check_pdf_page.png");
            page->ensureWidgetVisible(page->checkPanel(), 0, 20);
            wait(200);
            window.grab().save(shots + "/check_pdf.png");
            window.resize(900, 700);
            wait(300);
            page->ensureWidgetVisible(page->checkPanel(), 0, 20);
            wait(200);
            window.grab().save(shots + "/check_pdf_narrow.png");
            window.resize(1280, 900);
        }
        auto* row = page->checkPanel()->findChild<Button*>("pdfSuggestionApply");
        CHECK(row);
        const int count = page->checkPanel()->count();
        if (row) row->click();
        wait(80);
        CHECK(page->checkPanel()->count() < count && page->canUndo());
        page->undo();
        CHECK(page->checkPanel()->count() == count);
    }
    Q_UNUSED(wasNotes);
    page->closeReview();
    TranscriptionStore::instance().remove(r.id);
}
