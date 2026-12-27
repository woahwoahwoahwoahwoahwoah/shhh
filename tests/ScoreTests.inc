#include "core/library/DownloadWatch.h"
#include "core/library/ScoreCatalog.h"
#include "core/library/ScoreLists.h"
#include "core/transcribe/ScoreFile.h"
#include "core/transcribe/ScoreJob.h"
#include "ui/library/ScoreSearch.h"
#include "ui/transcribe/LibreScorePage.h"
#include "ui/transcribe/ScoreImportView.h"
#include <QMutex>
#include <optional>

namespace {
QByteArray museNote(int pitch, const char* type = "quarter") {
    return QByteArrayLiteral("<Chord><durationType>") + type + "</durationType><Note><pitch>" + QByteArray::number(pitch) + "</pitch><tpc>14</tpc></Note></Chord>";
}

QByteArray museScore(int generation, const QVector<QByteArray>& bars, const QByteArray& title = "Small tune", const QByteArray& instrument = "Piano") {
    const bool voices = generation >= 3;
    QByteArray x = QByteArrayLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?><museScore version=\"") + (generation == 2 ? "2.06" : generation == 3 ? "3.02" : "4.20")
                   + "\"><Score><Division>480</Division><metaTag name=\"workTitle\">" + title + "</metaTag><metaTag name=\"composer\">Test Composer</metaTag>"
                     "<Part><Staff id=\"1\"><StaffType group=\"pitched\"></StaffType></Staff><trackName>" + instrument + "</trackName><Instrument><longName>" + instrument
                   + "</longName><trackName>" + instrument + "</trackName><instrumentId>keyboard.piano</instrumentId><Channel><program value=\"0\"/></Channel></Instrument></Part><Staff id=\"1\">";
    for (int i = 0; i < bars.size(); ++i) {
        QByteArray before, inside = bars[i], after;
        if (inside.startsWith("|:")) { before = "<startRepeat/>"; inside = inside.mid(2); }
        if (inside.endsWith(":|")) { after = "<endRepeat>2</endRepeat>"; inside.chop(2); }
        const QByteArray start = i ? QByteArray() : QByteArrayLiteral("<TimeSig><sigN>4</sigN><sigD>4</sigD></TimeSig><Tempo><tempo>2</tempo></Tempo>");
        x += "<Measure number=\"" + QByteArray::number(i + 1) + "\">" + (voices ? before : before + after) + (voices ? "<voice>" : "") + start + inside + (voices ? "</voice>" + after : QByteArray()) + "</Measure>";
    }
    return x + "</Staff></Score></museScore>";
}

QByteArray xmlNote(const char* step, int octave, int duration, const char* extra = "") {
    return QByteArrayLiteral("<note>") + extra + "<pitch><step>" + step + "</step><octave>" + QByteArray::number(octave) + "</octave></pitch><duration>" + QByteArray::number(duration)
           + "</duration><voice>1</voice><type>" + (duration == 4 ? "whole" : duration == 2 ? "half" : "quarter") + "</type></note>";
}

QByteArray musicXml() {
    const QByteArray four = xmlNote("C", 4, 1) + xmlNote("E", 4, 1) + xmlNote("G", 4, 1) + xmlNote("C", 5, 1);
    return QByteArrayLiteral("<?xml version=\"1.0\"?><score-partwise version=\"4.0\"><work><work-title>Two endings</work-title></work>"
                             "<part-list><score-part id=\"P1\"><part-name>Piano</part-name></score-part></part-list><part id=\"P1\">"
                             "<measure number=\"1\"><attributes><divisions>1</divisions><key><fifths>0</fifths></key><time><beats>4</beats><beat-type>4</beat-type></time>"
                             "<clef><sign>G</sign><line>2</line></clef></attributes><barline location=\"left\"><repeat direction=\"forward\"/></barline>"
                             "<direction><direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>120</per-minute></metronome></direction-type><sound tempo=\"120\"/></direction>")
           + four + "</measure><measure number=\"2\"><barline location=\"left\"><ending number=\"1\" type=\"start\"/></barline>" + xmlNote("D", 4, 4)
           + "<barline location=\"right\"><ending number=\"1\" type=\"stop\"/><repeat direction=\"backward\"/></barline></measure>"
             "<measure number=\"3\"><barline location=\"left\"><ending number=\"2\" type=\"start\"/></barline>" + xmlNote("F", 4, 2) + xmlNote("A", 4, 2) + xmlNote("C", 5, 2, "<chord/>")
           + "<barline location=\"right\"><ending number=\"2\" type=\"stop\"/></barline></measure></part></score-partwise>";
}

QStringList playedNames(const Transcribe::Performance& p) {
    QStringList out;
    for (const auto& n : p.notes) out << QString::number(n.midi);
    return out;
}

Http::Response answered(const QByteArray& body) {
    Http::Response r;
    r.status = 200;
    r.body = body;
    return r;
}

void writeTo(const QString& path, const QByteArray& data) {
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly) && f.write(data) == data.size());
}
}

static void testScoreReading(const QString& tmp) {
    using namespace Transcribe;
    section("Scores: MuseScore files of three generations and MusicXML, with their repeats");
    const QVector<QByteArray> bars = {QByteArrayLiteral("|:") + museNote(60) + museNote(64) + museNote(67) + museNote(72),
                                      museNote(65, "half") + "<Chord><durationType>half</durationType><Note><pitch>62</pitch><tpc>16</tpc></Note><Note><pitch>69</pitch><tpc>17</tpc></Note></Chord>:|",
                                      QByteArrayLiteral("<Rest><durationType>half</durationType></Rest>") + museNote(60, "half")};
    ReadOptions how;
    how.asPlayed = true;
    for (int generation : {2, 3, 4}) {
        Transcribe::Score s;
        ScoreFacts facts;
        QString why;
        const bool ok = readScoreData(museScore(generation, bars), how, &s, &facts, &why);
        CHECK(ok && why.isEmpty() && s.title == "Small tune" && facts.composer == "Test Composer" && facts.parts.size() == 1);
        if (!ok) { std::printf("  generation %d: %s\n", generation, qPrintable(why)); continue; }
        const Performance played = perform(s), once = perform(s, false);
        CHECK(playedNames(played) == QStringList({"60", "64", "67", "72", "65", "62", "69", "60", "64", "67", "72", "65", "62", "69", "60"}));
        CHECK_EQ(once.notes.size(), 8);
        CHECK(std::abs(played.totalSeconds() - 10) < 0.01 && std::abs(once.totalSeconds() - 6) < 0.01);
        const auto at = [&](int i) { return played.seconds(played.notes[i].start); };
        CHECK(std::abs(at(4) - 2) < 0.01 && std::abs(at(5) - at(6)) < 0.001 && std::abs(at(14) - 9) < 0.01);
    }
    {
        Transcribe::Score s;
        ScoreFacts facts;
        QString why;
        CHECK(readScoreData(musicXml(), how, &s, &facts, &why) && s.title == "Two endings");
        const Performance played = perform(s);
        CHECK(played.order == QVector<int>({0, 1, 0, 2}));
        CHECK(playedNames(played) == QStringList({"60", "64", "67", "72", "62", "60", "64", "67", "72", "65", "69", "72"}));
        CHECK(!readScoreData("nothing of a score", how, &s, &facts, &why) && !why.isEmpty());
        CHECK(!readScoreData(QByteArrayLiteral("<museScore version=\"3.02\"><Score></Score></museScore>"), how, &s, &facts, &why) && !why.isEmpty());
        CHECK(isScoreFile("a/B.MSCZ") && isScoreFile("x.mscx") && isScoreFile("x.mxl") && isScoreFile("x.musicxml") && !isScoreFile("x.mid") && !isScoreFile("x.pdf"));
    }

    section("Score conversion: in the background, changed again, downloads and errors");
    {
        QDir().mkpath(tmp + "/scores");
        const QString path = tmp + "/scores/small.mscx";
        writeTo(path, museScore(3, bars));
        ScoreJob job;
        QVector<ScoreStep> begun;
        QObject::connect(&job, &ScoreJob::stepStarted, [&](ScoreStep s) { begun << s; });
        std::optional<bool> ended;
        QObject::connect(&job, &ScoreJob::finished, [&](bool ok) { ended = ok; });
        const auto finish = [&] { CHECK(waitUntil([&] { return ended.has_value(); }, 15000)); return ended.value_or(false); };
        ScoreRequest r;
        r.path = path;
        job.start(r);
        CHECK(job.running() && finish() && !job.running());
        CHECK(begun.size() == kScoreSteps && begun.first() == ScoreStep::File && begun.last() == ScoreStep::Sheet);
        CHECK(job.result().sheet.text.contains("t u o s") && job.result().sheet.text.contains("[yp]") && job.result().played.notes.size() == 15);
        CHECK_EQ(job.result().sheet.notes, 15);
        ended.reset();
        job.change([](ScoreRequest& q) { q.repeats = false; });
        CHECK(finish() && job.result().played.notes.size() == 8);
        ended.reset();
        job.change([](ScoreRequest& q) { q.sheet.transpose = 12; });
        CHECK(finish() && job.result().sheet.text.contains("s f h l"));

        ended.reset();
        writeTo(tmp + "/scores/broken.mscz", "PK not really a zip");
        ScoreRequest broken;
        broken.path = tmp + "/scores/broken.mscz";
        job.start(broken);
        CHECK(!finish() && !job.result().ok && !job.result().error.isEmpty());

        QStringList asked;
        ScoreJob::fetch = [&](const Http::Request& q) {
            asked << q.host + q.pathAndQuery;
            if (q.pathAndQuery.contains("gone")) { Http::Response none; none.status = 404; return none; }
            return answered(museScore(4, bars));
        };
        ended.reset();
        ScoreRequest distant;
        distant.url = "https://example.test/tunes/small.mscx";
        job.start(distant);
        CHECK(finish() && job.result().ok && asked == QStringList("example.test/tunes/small.mscx"));
        ended.reset();
        distant.url = "https://example.test/gone.mscx";
        job.start(distant);
        CHECK(!finish() && !job.result().error.isEmpty());
        ScoreJob::fetch = {};
    }
}

static void testLibreScorePage(const QString& tmp) {
    section("LibreScore page: open a score, look at it, save it as a sheet");
    const QString path = tmp + "/scores/page.mscx";
    QDir().mkpath(tmp + "/scores");
    writeTo(path, museScore(3, {QByteArrayLiteral("|:") + museNote(60) + museNote(64) + museNote(67) + museNote(72) + ":|", museNote(72, "half") + museNote(60, "half")}, "Page tune"));
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1360, 900);
    window.show();
    wait(100);
    CHECK(MainWindow::pageOrder().contains("librescore"));
    window.go("librescore", false);
    auto* page = window.findChild<LibreScorePage*>();
    CHECK(page && page->view() == LibreScorePage::View::Start);
    if (!page) return;
    page->openFile(path);
    ScoreImportView* view = page->importView();
    CHECK(page->view() == LibreScorePage::View::File && view);
    CHECK(waitUntil([&] { return view->ready(); }, 15000) && view->problem().isEmpty());
    CHECK_EQ(view->result().sheet.notes, 10);
    auto* name = view->findChild<QLineEdit*>("scoreName");
    CHECK(name && name->text() == "Page tune");
    if (auto* repeats = view->findChild<QAbstractButton*>("scoreRepeats")) {
        repeats->click();
        CHECK(waitUntil([&] { return view->ready() && view->result().sheet.notes == 6; }, 15000));
        repeats->click();
        CHECK(waitUntil([&] { return view->ready() && view->result().sheet.notes == 10; }, 15000));
    }
    if (name) name->setText("From a score");
    auto* save = view->findChild<QAbstractButton*>("scoreSave");
    CHECK(save && save->isEnabled());
    if (save) save->click();
    CHECK(waitUntil([&] { return !page->lastSheet().isEmpty(); }, 5000));
    const SheetEntry* e = SheetStore::instance().find(page->lastSheet());
    CHECK(e && e->name == "From a score" && e->text.contains("t u o s") && !e->timing.isEmpty() && page->historySheets().contains(e->id));
    if (e) {
        QString err;
        CHECK(Autoplayer::instance().loadSheet(e->id, &err) && Autoplayer::instance().total() == 10 && Autoplayer::instance().hasSourceTiming());
        SheetStore::instance().remove(page->lastSheet());
    }
    page->openFile(tmp + "/scores/missing.mscz");
    CHECK(waitUntil([&] { return !view->busy(); }, 10000) && !view->ready() && !view->problem().isEmpty());
    page->closeFile();
    CHECK(page->view() == LibreScorePage::View::Start);
}

static void testScoreSearch(const QString& tmp) {
    section("Score lists: titles, composers and addresses from each collection's own list");
    const QByteArray trainer = "# Library\n\n- Air &middot; [Play](https://musetrainer.github.io/#/play?file=x) &middot; [Download](https://musetrainer.github.io/library/scores/J._S._Bach_-_Air_on_the_G_String_Piano_arrangement.mxl)\n"
                               "- Arabesque No. 1 in E Major &middot; [Play](https://musetrainer.github.io/#/play?file=y) &middot; [Download](https://musetrainer.github.io/library/scores/Arabesque_L._66_No._1_in_E_Major.mxl)\n";
    const QByteArray performed = "composer,title,folder,xml_score,midi_score\nBach,Fugue_bwv_846,Bach/Fugue/bwv_846,Bach/Fugue/bwv_846/xml_score.musicxml,x.mid\n"
                                 "Bach,Fugue_bwv_846,Bach/Fugue/bwv_846,Bach/Fugue/bwv_846/xml_score.musicxml,y.mid\nChopin,Etudes_op_10_3,Chopin/Etudes_op_10/3,Chopin/Etudes_op_10/3/xml_score.musicxml,z.mid\n";
    const QByteArray lieder = "6583477:\n  path: Abbott,_Jane_Bingham/_/Just_for_Today\n  lyricist: Samuel Wilberforce\n8835588:\n  path: Arne,_Thomas/_/Blow,_Blow,_Thou_Winter_Wind\n";
    const QByteArray quartets = QByteArrayLiteral("id\tpath\tname\tlink\n7313978\tAndr\xC3\xA9") + "e,_Elfrida/String_Quartet_in_A_major\tString Quartet in A major\thttps://musescore.com/openscore-string-quartets/scores/7313978\n";
    CHECK_EQ(ScoreLists::sources().size(), 5);
    const QVector<ScoreListing> pieces = ScoreLists::read(2, performed);
    CHECK_EQ(pieces.size(), 2);
    CHECK(!pieces.isEmpty() && pieces[0].composer == "Johann Sebastian Bach" && pieces[0].title.contains("Fugue") && pieces[0].url.startsWith("https://raw.githubusercontent.com/"));
    CHECK(ScoreLists::read(3, lieder).size() == 2 && ScoreLists::read(4, quartets).size() == 1 && ScoreLists::read(0, trainer).size() == 2);
    CHECK(ScoreLists::read(1, "not a list").isEmpty());

    section("Score catalogue: read once, kept, searched here, honest about what is missing");
    auto& catalog = ScoreCatalog::instance();
    QStringList asked;
    QMutex lock;
    ScoreCatalog::fetch = [&](const Http::Request& q) {
        QMutexLocker l(&lock);
        asked << q.pathAndQuery;
        if (q.pathAndQuery.contains("musetrainer")) return answered(trainer);
        if (q.pathAndQuery.contains("asap")) return answered(performed);
        if (q.pathAndQuery.contains("Lieder")) return answered(lieder);
        if (q.pathAndQuery.contains("StringQuartets")) return answered(quartets);
        Http::Response none;
        none.error = QStringLiteral("No connection");
        return none;
    };
    catalog.forget();
    catalog.open();
    CHECK(catalog.waitIdle(15000) && asked.isEmpty() && catalog.scores().isEmpty());
    catalog.refresh();
    CHECK(catalog.waitIdle(15000));
    wait(30);
    CHECK(catalog.loaded() && catalog.scores().size() == 7 && catalog.listsRead() >= 4);
    CHECK(!catalog.shelf(1).error.isEmpty() && catalog.shelf(0).error.isEmpty() && !catalog.trouble().isEmpty());
    const auto titles = [&](const ScoreCatalog::Query& q) {
        QStringList out;
        for (int i : catalog.query(q)) out << catalog.scores()[i].title;
        return out;
    };
    CHECK(titles({QStringLiteral("winter wind")}).size() == 1 && titles({QStringLiteral("bach")}).size() == 2 && titles({QStringLiteral("no such piece")}).isEmpty());
    ScoreCatalog::Query chopin;
    chopin.composer = QStringLiteral("Frédéric Chopin");
    CHECK(titles(chopin).size() == 1);
    asked.clear();
    catalog.open();
    CHECK(catalog.waitIdle(15000) && std::none_of(asked.begin(), asked.end(), [](const QString& a) { return a.contains("asap"); }));

    section("MuseScore search in the Library: results, conversion, saving, musescore.com in the browser");
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1360, 900);
    window.show();
    wait(100);
    window.go("library", false);
    auto* page = window.findChild<LibraryPage*>();
    CHECK(page && page->part() == LibraryPage::Community);
    if (!page) return;
    CHECK(window.palette()->runId("action:search-scores") && page->part() == LibraryPage::Scores);
    ScoreSearch* search = page->scores();
    CHECK(search && waitUntil([&] { return search->resultCount() == 7; }, 10000));
    if (!search) return;
    CHECK_EQ(search->findChildren<ScoreRow*>().size(), 7);
    search->setQuery("arabesque");
    CHECK(waitUntil([&] { return search->resultCount() == 1; }, 3000) && search->pageIds().size() == 1);
    QString opened;
    search->openLink = [&](const QString& url) { opened = url; };
    if (auto* ask = search->findChild<QAbstractButton*>("scoreWebAsk")) ask->click();
    CHECK(opened.startsWith("https://musescore.com/") && opened.contains("arabesque"));
    if (search->watch()->active()) search->watch()->stop();
    Transcribe::ScoreJob::fetch = [](const Http::Request& q) {
        if (q.pathAndQuery.contains("G_String")) { Http::Response none; none.status = 404; return none; }
        return answered(museScore(3, {museNote(60) + museNote(64) + museNote(67) + museNote(72)}, "Arabesque"));
    };
    const QString id = search->pageIds().value(0);
    search->openScore(id);
    CHECK(search->showingScore() && search->importView());
    CHECK(waitUntil([&] { return search->importView()->ready(); }, 15000));
    if (auto* save = search->importView()->findChild<QAbstractButton*>("scoreSave")) save->click();
    CHECK(waitUntil([&] { return !catalog.sheetFor(id).isEmpty(); }, 5000));
    const QString sheet = catalog.sheetFor(id);
    CHECK(SheetStore::instance().find(sheet) && SheetStore::instance().find(sheet)->text.contains("t u o s"));
    search->closeScore();
    wait(60);
    CHECK(!search->showingScore() && search->findChildren<ScoreRow*>().size() == 1 && search->findChildren<ScoreRow*>().first()->made());
    search->setQuery("air");
    CHECK(waitUntil([&] { return search->resultCount() == 1; }, 3000));
    search->openScore(search->pageIds().value(0));
    CHECK(waitUntil([&] { return !search->importView()->busy(); }, 15000) && !search->importView()->ready() && !search->importView()->problem().isEmpty());
    search->closeScore();
    search->setQuery("nothing has this name");
    CHECK(waitUntil([&] { return search->resultCount() == 0; }, 3000) && search->findChild<QWidget*>("scoreEmpty") && search->findChild<QWidget*>("scoreEmpty")->isVisible());
    SheetStore::instance().remove(sheet);

    section("Downloads: a score saved in the browser is noticed, everything else is left alone");
    {
        const QString folder = tmp + "/watched";
        QDir().mkpath(folder);
        writeTo(folder + "/before.mscz", "old");
        DownloadWatch watch;
        QStringList found;
        QObject::connect(&watch, &DownloadWatch::found, [&](const QString& p) { found << QFileInfo(p).fileName(); });
        CHECK(!watch.active() && watch.start(folder) && watch.active() && QDir(watch.folder()) == QDir(folder));
        CHECK(DownloadWatch::wanted("x/Tune.mscz") && !DownloadWatch::wanted("x/Tune.mscz.crdownload") && !DownloadWatch::wanted("x/photo.jpg"));
        writeTo(folder + "/photo.jpg", "not a score");
        writeTo(folder + "/Tune.mscz", museScore(3, {museNote(60)}));
        CHECK(waitUntil([&] { return !found.isEmpty(); }, 12000));
        CHECK(found == QStringList("Tune.mscz"));
        watch.stop();
        CHECK(!watch.active());
    }
    ScoreCatalog::fetch = {};
    Transcribe::ScoreJob::fetch = {};
}
