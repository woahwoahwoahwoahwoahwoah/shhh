#include "core/Http.h"
#include "core/library/LibrarySources.h"
#include "core/library/SheetExtract.h"
#include "core/library/SheetLibrary.h"
#include "core/transcribe/Pdf.h"
#include "ui/library/PreviewChoice.h"
#include <QScrollArea>
#include <QScrollBar>
#include <QBuffer>
#include <QMutex>
#include <QTextStream>

static void testLibraryCorpus(const QString& dir, const QString& outPath) {
    section("Sheet Library: real Trello cards");
    QFile out(outPath);
    CHECK(out.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QHash<QString, int> counts;
    QElapsedTimer timer;
    timer.start();
    int cards = 0, mismatches = 0;
    QStringList files = QDir(dir).entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name);
    for (const QString& name : files) {
        if (name.startsWith(QLatin1Char('_'))) continue;
        QFile f(QDir(dir).filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QJsonObject b = QJsonDocument::fromJson(f.readAll()).object();
        QHash<QString, QString> lists;
        for (const QJsonValue& l : b.value("lists").toArray()) lists.insert(l.toObject().value("id").toString(), l.toObject().value("name").toString());
        for (const QJsonValue& v : b.value("cards").toArray()) {
            const QJsonObject c = v.toObject();
            const SheetExtract::Result r = SheetExtract::extract(c.value("desc").toString());
            bool image = false;
            for (const QJsonValue& a : c.value("attachments").toArray()) image |= a.toObject().value("mimeType").toString().startsWith("image");
            const SheetExtract::Format format = SheetExtract::formatOf(r, image);
            static const char* names[] = {"Text", "Problem", "Image", "Info", "Empty"};
            QStringList labels;
            for (const QJsonValue& l : c.value("labels").toArray()) labels << l.toObject().value("name").toString();
            const int category = SheetExtract::categorize(c.value("name").toString(), lists.value(c.value("idList").toString()), labels,
                                                          b.value("name").toString(), r.prose);
            ++counts[names[int(format)]];
            ++cards;
            if (!r.sheet.isEmpty()) {
                const Notation::Sheet full = Notation::parse(r.sheet);
                if (full.noteCount != r.notes || full.errorCount() != r.errors) {
                    ++mismatches;
                    if (mismatches <= 5)
                        std::printf("  counts differ on %s/%s: %d/%d notes, %d/%d errors\n", qPrintable(name), qPrintable(c.value("shortLink").toString()),
                                    r.notes, full.noteCount, r.errors, full.errorCount());
                }
            }
            out.write(QStringLiteral("%1\t%2\t%3\t%4\t%5\t%6\t%7\n")
                          .arg(name.chopped(5), c.value("shortLink").toString(), names[int(format)])
                          .arg(r.notes)
                          .arg(r.errors)
                          .arg(SheetExtract::categories().value(category),
                               r.transpose == SheetExtract::kNoTranspose ? QStringLiteral("NA") : QString::number(r.transpose))
                          .toUtf8());
        }
    }
    std::printf("  %d cards in %lld ms:", cards, timer.elapsed());
    {
        QStringList descs;
        for (const QString& name : files) {
            if (name.startsWith(QLatin1Char('_'))) continue;
            QFile f(QDir(dir).filePath(name));
            if (!f.open(QIODevice::ReadOnly)) continue;
            for (const QJsonValue& v : QJsonDocument::fromJson(f.readAll()).object().value("cards").toArray()) descs << v.toObject().value("desc").toString();
            if (descs.size() > 6000) break;
        }
        QElapsedTimer t;
        t.start();
        for (const QString& d : std::as_const(descs)) SheetExtract::extract(d);
        const qint64 extractMs = t.restart();
        QStringList sheets;
        for (const QString& d : std::as_const(descs)) sheets << SheetExtract::extract(d).sheet;
        t.restart();
        for (const QString& s : std::as_const(sheets)) Notation::parse(s);
        const qint64 parseMs = t.restart();
        for (const QString& d : std::as_const(descs)) SheetExtract::categorize(d.left(60), d.mid(60, 30), {}, d.mid(90, 30), d.left(300));
        const qint64 catMs = t.restart();
        for (const QString& d : std::as_const(descs)) SheetExtract::fold(d.left(300));
        std::printf("\n  %lld cards: extract %lld ms (parse %lld ms), categorize %lld ms, fold %lld ms\n", qint64(descs.size()), extractMs, parseMs, catMs, t.elapsed());
    }
    for (auto it = counts.begin(); it != counts.end(); ++it) std::printf(" %s %d,", qPrintable(it.key()), it.value());
    std::printf("\n");
    CHECK(cards > 40000);
    CHECK_EQ(mismatches, 0);
}

namespace {
QString sheetOf(int bars, const QString& seed) {
    QStringList lines;
    const QString keys = QStringLiteral("tyuiopasdfghjklzxcvbnm") + seed;
    for (int b = 0; b < bars; ++b) {
        QString line;
        for (int k = 0; k < 6; ++k) {
            const QChar a = keys[(b * 7 + k * 3) % keys.size()], c = keys[(b * 5 + k * 2 + 1) % keys.size()];
            line += k % 3 == 0 ? QStringLiteral("[%1%2] ").arg(a).arg(c) : QString(a) + QLatin1Char(' ');
        }
        lines << line.trimmed();
    }
    return lines.join(QLatin1Char('\n'));
}

QJsonObject trelloCard(const QString& id, const QString& name, const QString& desc, const QString& list, const QString& activity,
                       const QJsonArray& attachments = {}, const QStringList& labels = {}) {
    QJsonArray l;
    for (const QString& n : labels) l << QJsonObject{{"name", n}};
    static int pos = 0;
    return QJsonObject{{"id", id + "x"}, {"shortLink", id}, {"name", name}, {"desc", desc}, {"idList", list}, {"dateLastActivity", activity},
                       {"labels", l}, {"pos", double(++pos)}, {"attachments", attachments}};
}

QJsonObject trelloBoard(const QString& id, const QString& name, const QString& author, const QVector<QPair<QString, QString>>& lists,
                        const QJsonArray& cards, const QString& activity) {
    QJsonArray ls;
    double pos = 0;
    for (const auto& l : lists) ls << QJsonObject{{"id", l.first}, {"name", l.second}, {"pos", pos += 100}};
    return QJsonObject{{"id", id + "id"}, {"name", name}, {"desc", ""}, {"url", "https://trello.com/b/" + id + "/" + name.toLower().replace(' ', '-')},
                       {"shortLink", id}, {"closed", false}, {"dateLastActivity", activity},
                       {"members", QJsonArray{QJsonObject{{"fullName", author}, {"username", author.toLower().remove(' ')}}}},
                       {"lists", ls}, {"cards", cards}};
}

struct FakeTrello {
    QMutex lock;
    QHash<QString, QJsonObject> boards;
    QHash<QString, int> status;
    QHash<QString, int> fullStatus;
    QHash<QString, QByteArray> files;
    int requests = 0, batches = 0, fullFetches = 0, throttle = 0, delayMs = 0;
    bool offline = false;
    QStringList fetched;

    Http::Response answer(const Http::Request& r) {
        int delay = 0;
        {
            QMutexLocker l(&lock);
            delay = delayMs;
        }
        if (delay > 0) {
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < delay && !(r.cancel && r.cancel->cancelled())) QThread::msleep(5);
        }
        QMutexLocker l(&lock);
        ++requests;
        Http::Response out;
        if (r.cancel && r.cancel->cancelled()) {
            out.error = "Cancelled";
            return out;
        }
        if (offline) {
            out.error = QStringLiteral("No connection to %1: check the internet connection").arg(r.host);
            return out;
        }
        if (throttle > 0) {
            --throttle;
            out.status = 429;
            out.retryAfterSeconds = 1;
            return out;
        }
        if (r.host != "api.trello.com") {
            const QString key = r.host + r.pathAndQuery;
            if (status.contains(key)) {
                out.status = status.value(key);
            } else if (files.contains(key)) {
                out.status = 200;
                out.body = files.value(key);
            } else {
                out.status = 404;
            }
            return out;
        }
        if (r.pathAndQuery.startsWith("/1/batch?urls=")) {
            ++batches;
            QJsonArray answers;
            for (const QString& url : QUrl::fromPercentEncoding(r.pathAndQuery.mid(14).toUtf8()).split(',')) {
                const QString id = url.section('/', 2, 2).section('?', 0, 0);
                const int code = status.value(id, boards.contains(id) ? 200 : 404);
                if (code == 200)
                    answers << QJsonObject{{"200", QJsonObject{{"id", id + "id"}, {"dateLastActivity", boards.value(id).value("dateLastActivity")}}}};
                else if (code == 401)
                    answers << QJsonObject{{"name", "UnauthorizedError"}, {"message", "unauthorized permission requested"}, {"statusCode", 401}};
                else
                    answers << QJsonObject{{"name", "NotFoundError"}, {"message", "Board not found"}, {"statusCode", code}};
            }
            out.status = 200;
            out.body = QJsonDocument(answers).toJson(QJsonDocument::Compact);
            return out;
        }
        if (r.pathAndQuery.startsWith("/1/boards/")) {
            ++fullFetches;
            const QString id = r.pathAndQuery.section('/', 3, 3).section('?', 0, 0);
            fetched << id;
            const int code = fullStatus.value(id, status.value(id, boards.contains(id) ? 200 : 404));
            out.status = code;
            if (code == 200) out.body = QJsonDocument(boards.value(id)).toJson(QJsonDocument::Compact);
            return out;
        }
        out.status = 400;
        return out;
    }
};

FakeTrello* g_fake = nullptr;

void useFake(FakeTrello* fake) {
    g_fake = fake;
    SheetLibrary::fetch = [](const Http::Request& r) { return g_fake->answer(r); };
}

void noNetwork() {
    g_fake = nullptr;
    SheetLibrary::fetch = [](const Http::Request&) {
        Http::Response r;
        r.error = QStringLiteral("No network in tests");
        return r;
    };
}

FakeTrello& sharedFake() {
    static FakeTrello* fake = new FakeTrello;
    return *fake;
}
}

static void testSheetExtract() {
    section("Sheet Library: reading Trello cards");
    using namespace SheetExtract;
    const QString sheet = sheetOf(4, "qwe");
    {
        const Result r = extract("**Transpose: +4**\nThanks for playing!\n\n```\n" + sheet + "\n```\n---\nMade by me");
        CHECK(r.playable() && r.transpose == 4 && r.sheet == sheet);
        CHECK(r.prose.contains("Thanks for playing!") && r.prose.contains("Made by me") && r.prose.contains("Transpose: +4"));
        CHECK_EQ(r.notationLines, 4);
        CHECK(formatOf(r, false) == Format::Text);
    }
    {
        const Result r = extract("*Transposition: -7*\n" + sheet);
        CHECK_EQ(r.transpose, -7);
        CHECK_EQ(extract("No transpose\n" + sheet).transpose, 0);
        CHECK_EQ(extract("transpose by +12 semitones\n" + sheet).transpose, 12);
        CHECK_EQ(extract(sheet).transpose, kNoTranspose);
    }
    {
        const Result r = extract("\\[tu\\] y \\* i o p a s d f g h j k l z x c v b n m");
        CHECK(r.sheet == "[tu] y * i o p a s d f g h j k l z x c v b n m" && r.playable());
    }
    {
        const Result r = extract("t y u \u2731 i o p a s d f g h j k l z x c v");
        CHECK(r.sheet.contains('*') && r.playable());
    }
    {
        const Result r = extract("(tu) y (io) p (as) d f g h j k l z x c v b n m Q W");
        CHECK(r.parentheses && r.sheet.startsWith("[tu] y [io] p [as]") && !r.sheet.contains(')') && r.playable());
    }
    {
        const Result r = extract("@yta ] t y u i o p a s d f g h j k l z x c v");
        CHECK(r.sheet.startsWith("[@yta]") && r.repaired == 1 && r.playable());
    }
    {
        const Result r = extract("![sheet](https://i.example.com/sheet.png)\nHere's the sheet as a picture, enjoy\nhttps://example.com/video");
        CHECK(r.images == QStringList{"https://i.example.com/sheet.png"} && r.links == QStringList{"https://example.com/video"});
        CHECK(r.sheet.isEmpty() && formatOf(r, false) == Format::Image);
    }
    {
        const Result r = extract("Welcome to my board, requests are open\nCheck the other lists for sheets");
        CHECK(r.sheet.isEmpty() && r.notes == 0 && formatOf(r, false) == Format::Info);
        CHECK(formatOf(extract(""), false) == Format::Empty && formatOf(extract("---\n***"), false) == Format::Empty);
        CHECK(formatOf(extract(""), true) == Format::Image);
    }
    {
        const Result r = extract("[tu y u i o p a s d f g h\nj k l z x c v b n m ] ]");
        CHECK(r.errors > 0 && !r.firstError.isEmpty() && formatOf(r, false) == Format::Problem);
        CHECK(r.firstError == "Line 2: Unmatched ']'");
    }
    {
        const Result r = extract("t y u i");
        CHECK(!r.playable() && r.notes == 4 && formatOf(r, false) == Format::Info);
    }
    {
        const QString odd = "{ab]c d e} f ]] {[tu]yo} [a{b] {x\n# note\n  #also\n" + QString(260, QLatin1Char('~')) + " ] t";
        const QStringList cases = {"{ab]c", "[ab{", "]]", "{[tu]yo}", "[]{}", "{ [ab] ]c }", "# c\nt y", odd, sheet, "{abc", "a [b c", "[@yta] t"};
        bool same = true;
        for (const QString& c : cases) {
            int notes = 0, errors = 0;
            count(c, &notes, &errors);
            const Notation::Sheet full = Notation::parse(c);
            same &= notes == full.noteCount && errors == full.errorCount();
            if (notes != full.noteCount || errors != full.errorCount())
                std::printf("  FAILINFO count(%s): %d/%d notes %d/%d errors\n", qPrintable(c.left(30)), notes, full.noteCount, errors, full.errorCount());
        }
        CHECK(same);
    }
    CHECK_EQ(cleanTitle("**Unravel**", {}), QString("Unravel"));
    {
        Result r;
        r.prose = "Opening theme\nmore";
        CHECK_EQ(cleanTitle("-----", r), QString("Opening theme"));
    }
    CHECK(transposeText(3) == "Transpose +3" && transposeText(-2) == QString("Transpose \u22122") && transposeText(0) == "No transpose" &&
          transposeText(kNoTranspose).isEmpty());
    CHECK_EQ(categories().size(), 8);
    CHECK_EQ(categories().value(uncategorized()), QString("Uncategorized"));
    CHECK_EQ(categorize("Unravel", "Anime", {}, "My sheets", {}), 1);
    CHECK_EQ(categorize("Megalovania", "Misc", {}, "My sheets", {}), 2);
    CHECK_EQ(categorize("Cupid", "Pop/Modern/Rock", {}, "VP", {}), 4);
    CHECK_EQ(categorize("Nocturne Op. 9 No. 2", "", {}, "", {}), 0);
    CHECK_EQ(categorize("Song", "Requests", {}, "My sheets", {}), uncategorized());
    CHECK_EQ(categorize("Song", "Anime", {"Video Games"}, "", {}), uncategorized());
    CHECK_EQ(categorize("Feather", "\U0001D4D2\U0001D4F1\U0001D4F2\U0001D4F5\U0001D4F5/Lofi songs", {}, "", {}), 6);
    CHECK_EQ(categorize("Howl's Moving Castle", "", {}, "", {}), 1);
    CHECK(fold("Pokémon/Zelda") == " pokemon zelda ");
    const QString spaced = sheet;
    QString packed = sheet;
    packed.replace(' ', "").replace('\n', "  |  ");
    CHECK(fingerprint(spaced, 2) == fingerprint(packed, 2) && fingerprint(spaced, 2) != 0);
    CHECK(fingerprint(spaced, 2) != fingerprint(spaced, 3) && fingerprint(spaced, 2) != fingerprint(sheetOf(4, "zzz"), 2));
    CHECK_EQ(fingerprint("t y u", 0), quint64(0));
    CHECK(titleKey("Megalovania (Undertale) [Easy]") == titleKey("megalovania - easy version") && titleKey("Megalovania") != titleKey("Spear of Justice"));
    CHECK(LibrarySources::trelloBoards().size() == 227 && LibrarySources::shortLinkOf("https://trello.com/b/04dwBNv7/x-sheets") == "04dwBNv7");
    QSet<QString> unique;
    for (const QString& u : LibrarySources::trelloBoards()) unique.insert(LibrarySources::shortLinkOf(u));
    CHECK(unique.size() == 227 && !unique.contains(QString()));
}

static void testSheetLibraryCore(const QString& tmp) {
    section("Sheet Library: fetching, caching, refreshing");
    Q_UNUSED(tmp);
    using SheetExtract::Format;
    auto& lib = SheetLibrary::instance();
    auto& store = SheetStore::instance();
    lib.forget();
    QDir(lib.folder()).removeRecursively();
    SheetLibrary::boardList = {"https://trello.com/b/AAAAAAAA/alpha", "https://trello.com/b/BBBBBBBB/beta", "https://trello.com/b/CCCCCCCC/private",
                               "https://trello.com/b/DDDDDDDD/gone", "https://trello.com/b/EEEEEEEE/broken"};
    SheetLibrary::retryDelayMs = 5;
    FakeTrello& fake = sharedFake();
    useFake(&fake);
    const QString sheetA = sheetOf(4, "qwe");
    QString sheetA2 = sheetA;
    sheetA2.replace(" ", "  ");
    const QString sheetB = sheetOf(5, "rty");
    const QString broken = "[tu y u i o p a s d f g h\nj k l z x c v b n m ] ]";
    const QJsonArray pic{QJsonObject{{"name", "sheet.png"}, {"url", "https://trello.com/1/cards/a2/attachments/1/download/sheet.png"},
                                     {"mimeType", "image/png"}, {"isUpload", true},
                                     {"previews", QJsonArray{QJsonObject{{"url", "https://trello.com/1/cards/a2/attachments/1/previews/2/download/sheet.png"},
                                                                         {"width", 360}, {"height", 200}}}}},
                        QJsonObject{{"name", "megalovania.mid"}, {"url", "https://trello.com/1/cards/a2/attachments/2/download/megalovania.mid"},
                                    {"mimeType", "audio/mid"}, {"isUpload", true}}};
    const QJsonArray picOnly{QJsonObject{{"name", "page.jpg"}, {"url", "https://trello.com/1/cards/a9/attachments/1/download/page.jpg"},
                                         {"mimeType", "image/jpeg"}, {"isUpload", true}}};
    fake.boards.insert("AAAAAAAA", trelloBoard("AAAAAAAA", "Alpha's Sheets", "Alpha Arranger", {{"la1", "Anime"}, {"la2", "Video Games"}, {"la3", "Info"}},
        QJsonArray{trelloCard("a1", "Unravel", "**Transpose: +2**\nGreat song!\n\n" + sheetA, "la1", "2026-11-01T10:00:00.000Z"),
                   trelloCard("a2", "Megalovania", "The sheet is in the picture", "la2", "2026-11-02T10:00:00.000Z", pic),
                   trelloCard("a3", "Read me", "Welcome to my board! Requests: https://example.com/form", "la3", "2026-11-03T10:00:00.000Z"),
                   trelloCard("a4", "Broken one", broken, "la1", "2026-11-04T10:00:00.000Z"),
                   trelloCard("a5", "-----", "", "la3", "2026-11-05T10:00:00.000Z"),
                   trelloCard("a9", "Only a picture", "", "la2", "2026-11-05T09:00:00.000Z", picOnly)},
        "2026-11-05T10:00:00.000Z"));
    fake.boards.insert("BBBBBBBB", trelloBoard("BBBBBBBB", "Beta VP", "Beta Player", {{"lb1", "Anime Songs"}, {"lb2", "Pop/Rock"}},
        QJsonArray{trelloCard("b1", "Unravel - Tokyo Ghoul", "Transpose +2\n" + sheetA2, "lb1", "2026-11-06T10:00:00.000Z"),
                   trelloCard("b2", "Unravel (easy)", sheetB, "lb1", "2026-11-07T10:00:00.000Z"),
                   trelloCard("b3", "Cupid", sheetOf(3, "uio"), "lb2", "2026-11-08T10:00:00.000Z", {}, {"Medium"})},
        "2026-11-08T10:00:00.000Z"));
    fake.status.insert("CCCCCCCC", 401);
    fake.boards.insert("EEEEEEEE", trelloBoard("EEEEEEEE", "Broken", "Nobody", {}, {}, "2026-11-09T10:00:00.000Z"));
    fake.fullStatus.insert("EEEEEEEE", 500);
    QByteArray png;
    {
        QImage img(120, 60, QImage::Format_RGB32);
        img.fill(Qt::white);
        QBuffer b(&png);
        b.open(QIODevice::WriteOnly);
        img.save(&b, "PNG");
    }
    fake.files.insert("trello.com/1/cards/a2/attachments/1/previews/2/download/sheet.png", png);
    fake.files.insert("trello.com/1/cards/a2/attachments/1/download/sheet.png", png);
    fake.files.insert("trello.com/1/cards/a2/attachments/1/previews/3/download/sheet.webp",
                      QByteArray::fromBase64("UklGRhoAAABXRUJQVlA4TA0AAAAvAAAAEAcQERGIiP4HAA=="));

    lib.load();
    CHECK(lib.loaded() && lib.sources().size() == 5 && lib.sources()[0].status == LibrarySource::Status::NotChecked);
    const int packs = int(lib.entries().size());
    CHECK_EQ(packs, 0);
    CHECK(std::all_of(lib.sources().begin(), lib.sources().end(), [](const LibrarySource& s) { return s.kind == LibrarySource::Kind::Trello; }));
    fake.delayMs = 300;
    CHECK(lib.refresh());
    lib.cancel();
    CHECK(lib.waitIdle(5000) && lib.lastSummary().cancelled && !lib.lastSummary().at.isValid() && int(lib.entries().size()) == packs);
    lib.setAutoRefresh(true);
    lib.maybeRefresh();
    CHECK(!lib.busy());
    lib.setAutoRefresh(false);
    fake.delayMs = 0;
    fake.requests = fake.batches = fake.fullFetches = 0;
    fake.fetched.clear();
    int finished = 0;
    QObject ctx;
    QObject::connect(&lib, &SheetLibrary::refreshFinished, &ctx, [&] { ++finished; });
    QElapsedTimer timer;
    timer.start();
    CHECK(lib.refresh());
    CHECK(lib.busy() && !lib.refresh());
    CHECK(lib.waitIdle(20000));
    CHECK_EQ(finished, 1);
    const auto first = lib.lastSummary();
    CHECK(first.first && !first.offline && !first.cancelled && first.at.isValid());
    CHECK_EQ(first.downloaded, 2);
    CHECK_EQ(first.unavailable, 2);
    CHECK_EQ(first.failed, 1);
    CHECK_EQ(fake.batches, 1);
    CHECK_EQ(fake.fetched.count("EEEEEEEE"), 5);
    auto source = [&](const QString& id) { return lib.sources().value(lib.sourceIndex(id)); };
    CHECK(source("AAAAAAAA").status == LibrarySource::Status::Available && source("AAAAAAAA").name == "Alpha's Sheets" &&
          source("AAAAAAAA").author == "Alpha Arranger" && source("AAAAAAAA").cards == 6 && source("AAAAAAAA").sheets == 4 &&
          source("AAAAAAAA").playable == 1);
    CHECK(source("CCCCCCCC").status == LibrarySource::Status::Private && source("DDDDDDDD").status == LibrarySource::Status::Missing);
    CHECK(source("EEEEEEEE").status == LibrarySource::Status::Failed && source("EEEEEEEE").error.contains("500"));
    CHECK_EQ(int(lib.entries().size()), packs + 7);
    const LibraryEntry* a1 = lib.find("AAAAAAAA/a1");
    const LibraryEntry* a2 = lib.find("AAAAAAAA/a2");
    const LibraryEntry* a3 = lib.find("AAAAAAAA/a3");
    const LibraryEntry* a4 = lib.find("AAAAAAAA/a4");
    const LibraryEntry* b1 = lib.find("BBBBBBBB/b1");
    const LibraryEntry* b3 = lib.find("BBBBBBBB/b3");
    CHECK(a1 && a2 && a3 && a4 && b1 && b3 && !lib.find("AAAAAAAA/a5") && !lib.find("AAAAAAAA/a9"));
    if (!(a1 && a2 && a3 && a4 && b1 && b3)) {
        noNetwork();
        return;
    }
    CHECK(a1->format == Format::Text && a1->transpose == 2 && a1->category == 1 && a1->list == "Anime" && a1->excerpt == "Great song!");
    CHECK(a2->format == Format::Image && a2->image && a2->category == 2 && a2->midi && !a1->midi && !a3->midi);
    CHECK(a3->format == Format::Info && a4->format == Format::Problem && b3->category == 4);
    CHECK(b1->primary == lib.indexOf("AAAAAAAA/a1") && a1->copies == 1 && lib.duplicateCount() == 1);
    CHECK(lib.copiesOf("AAAAAAAA/a1").size() == 2 && lib.versionsOf("AAAAAAAA/a1").contains(lib.indexOf("BBBBBBBB/b2")));
    CHECK(!lib.versionsOf("AAAAAAAA/a1").contains(lib.indexOf("BBBBBBBB/b1")));
    {
        SheetLibrary::Query q;
        const QVector<int> all = lib.query(q);
        CHECK(!all.contains(lib.indexOf("BBBBBBBB/b1")) && all.contains(lib.indexOf("AAAAAAAA/a1")) && all.size() == packs + 6);
        q.source = lib.sourceIndex("BBBBBBBB");
        CHECK_EQ(lib.query(q).size(), 3);
        q = {};
        q.text = "UNRAV";
        QVector<int> hits = lib.query(q);
        CHECK(hits.size() == 2 && hits.first() == lib.indexOf("AAAAAAAA/a1"));
        q.text = "alpha arranger";
        CHECK_EQ(lib.query(q).size(), 4);
        q.text = "tokyo ghoul";
        q.copies = true;
        CHECK(lib.query(q) == QVector<int>{lib.indexOf("BBBBBBBB/b1")});
        q = {};
        q.format = int(Format::Image);
        CHECK(lib.query(q) == QVector<int>{lib.indexOf("AAAAAAAA/a2")});
        q = {};
        q.category = 1;
        q.sort = SheetLibrary::Sort::Title;
        hits = lib.query(q);
        CHECK(hits.size() >= 3 && lib.entries()[hits.first()].title.compare(lib.entries()[hits.last()].title, Qt::CaseInsensitive) <= 0);
        q = {};
        CHECK_EQ(lib.categoryCounts(q).value(4), int(lib.query([] { SheetLibrary::Query x; x.category = 4; return x; }()).size()));
    }
    {
        const LibraryContent c = lib.content("AAAAAAAA/a1");
        CHECK(c.ok && c.extracted.sheet == sheetA && c.board == "Alpha's Sheets" && c.author == "Alpha Arranger" &&
              c.cardUrl == "https://trello.com/c/a1" && c.format == Format::Text);
        const LibraryContent img = lib.content("AAAAAAAA/a2");
        CHECK(img.ok && img.images.size() == 1 && img.images.first().preview.contains("previews"));
        CHECK(img.midi == QStringList{"https://trello.com/1/cards/a2/attachments/2/download/megalovania.mid"} && lib.content("AAAAAAAA/a1").midi.isEmpty());
        CHECK(!lib.content("AAAAAAAA/zz").ok);
    }
    CHECK(QFile::exists(QDir(lib.folder()).filePath("boards/AAAAAAAA.bin")) && QFile::exists(QDir(lib.folder()).filePath("index.bin")));

    section("Sheet Library: refresh finds new, changed and removed cards");
    const int requestsBefore = fake.requests;
    CHECK(lib.refresh() && lib.waitIdle(20000));
    auto second = lib.lastSummary();
    CHECK(!second.first && second.downloaded == 0 && second.added == 0 && second.changed == 0 && second.removed == 0);
    CHECK_EQ(fake.requests - requestsBefore, 1 + 5);
    {
        QJsonObject a = fake.boards.value("AAAAAAAA");
        QJsonArray cards = a.value("cards").toArray();
        QJsonObject c0 = cards[0].toObject();
        c0.insert("desc", "**Transpose: +2**\nGreat song! Fixed a bar.\n\n" + sheetA);
        cards[0] = c0;
        cards.removeAt(2);
        cards.append(trelloCard("a6", "Bad Apple", sheetOf(3, "bad"), "la1", "2026-12-01T10:00:00.000Z"));
        a.insert("cards", cards);
        a.insert("dateLastActivity", "2026-12-01T10:00:00.000Z");
        QMutexLocker l(&fake.lock);
        fake.boards.insert("AAAAAAAA", a);
    }
    CHECK(lib.refresh() && lib.waitIdle(20000));
    second = lib.lastSummary();
    CHECK(second.downloaded == 1 && second.added == 1 && second.changed == 1 && second.removed == 1);
    CHECK(lib.find("AAAAAAAA/a6") && !lib.find("AAAAAAAA/a3") && lib.content("AAAAAAAA/a1").extracted.prose.contains("Fixed a bar"));
    CHECK(lib.duplicateCount() == 1 && lib.find("BBBBBBBB/b1")->primary == lib.indexOf("AAAAAAAA/a1"));

    section("Sheet Library: favorites, recents, adding and loading");
    lib.setFavorite("AAAAAAAA/a6", true);
    lib.setFavorite("BBBBBBBB/b3", true);
    CHECK(lib.isFavorite("BBBBBBBB/b3") && lib.favorites().first() == "BBBBBBBB/b3");
    {
        SheetLibrary::Query q;
        q.view = SheetLibrary::View::Favorites;
        CHECK_EQ(lib.query(q).size(), 2);
        q.text = "bad apple";
        CHECK(lib.query(q) == QVector<int>{lib.indexOf("AAAAAAAA/a6")});
    }
    lib.setFavorite("AAAAAAAA/a6", false);
    CHECK(!lib.isFavorite("AAAAAAAA/a6") && lib.favorites() == QStringList{"BBBBBBBB/b3"});
    const int sheetsBefore = int(store.all().size());
    QString err;
    const QString mine = lib.addToMySheets("BBBBBBBB/b1", &err);
    CHECK(!mine.isEmpty() && int(store.all().size()) == sheetsBefore + 1);
    if (const SheetEntry* e = store.find(mine)) {
        CHECK(e->name == "Unravel - Tokyo Ghoul" && e->author == "Beta Player" && e->tags.contains("Sheet Library") && e->tags.contains("Anime"));
        CHECK(e->description.contains("https://trello.com/c/b1") && e->description.contains("Transpose +2") && e->description.contains("Beta VP"));
        CHECK(Notation::parse(e->text).noteCount == lib.find("BBBBBBBB/b1")->notes && e->text == lib.content("BBBBBBBB/b1").extracted.sheet);
    }
    CHECK(lib.addToMySheets("BBBBBBBB/b1", &err) == mine && int(store.all().size()) == sheetsBefore + 1);
    CHECK_EQ(lib.mySheetFor("BBBBBBBB/b1"), mine);
    CHECK(lib.addToMySheets("AAAAAAAA/a2", &err).isEmpty() && err.contains("picture"));
    const QString fixMe = lib.addToMySheets("AAAAAAAA/a4", &err);
    CHECK(!fixMe.isEmpty() && store.find(fixMe) && Notation::parse(store.find(fixMe)->text).errorCount() > 0);
    CHECK(store.find(fixMe) && store.find(fixMe)->author == "Alpha Arranger" && store.find(fixMe)->description.contains("https://trello.com/c/a4") &&
          store.find(fixMe)->text == lib.content("AAAAAAAA/a4").extracted.sheet);
    {
        const int sheetsNow = int(store.all().size());
        CHECK(lib.addToMySheets("AAAAAAAA/a4", &err) == fixMe && int(store.all().size()) == sheetsNow);
    }
    lib.noteLoaded("BBBBBBBB/b1");
    lib.noteLoaded("AAAAAAAA/a6");
    lib.noteLoaded("BBBBBBBB/b1");
    CHECK(lib.recent() == (QStringList{"BBBBBBBB/b1", "AAAAAAAA/a6"}));
    {
        SheetLibrary::Query q;
        q.view = SheetLibrary::View::Mine;
        CHECK_EQ(lib.query(q).size(), 2);
        q.view = SheetLibrary::View::Recent;
        CHECK(lib.query(q) == (QVector<int>{lib.indexOf("BBBBBBBB/b1"), lib.indexOf("AAAAAAAA/a6")}));
    }
    {
        auto& ap = Autoplayer::instance();
        CHECK(Library::loadIntoAutoplayer(mine, nullptr, false) && ap.sheetId() == mine);
        auto& prefs = Preferences::instance();
        ap.setMode(Autoplayer::Mode::Manual);
        CHECK(ap.start(&err) && ap.active() && ap.position() == 0);
        ap.stop();
        prefs.setPauseKeyStarts(true);
        ap.setMode(Autoplayer::Mode::Automatic);
        CHECK(ap.start(&err) && ap.armed() && ap.position() == 0);
        ap.stop();
        prefs.setPauseKeyStarts(false);
        ap.setMode(Autoplayer::Mode::Manual);
    }
    {
        QString pathGot, errorGot;
        bool done = false;
        QObject owner;
        lib.fetchImage("https://trello.com/1/cards/a2/attachments/1/download/sheet.png", &owner, [&](const QString& p, const QString& e) {
            pathGot = p;
            errorGot = e;
            done = true;
        });
        CHECK(waitUntil([&] { return done; }, 5000));
        CHECK(!pathGot.isEmpty() && errorGot.isEmpty() && QImage(pathGot).width() == 120);
        CHECK_EQ(lib.cachedImage("https://trello.com/1/cards/a2/attachments/1/download/sheet.png"), pathGot);
        done = false;
        lib.fetchImage("https://trello.com/1/cards/a2/attachments/1/previews/3/download/sheet.webp", &owner, [&](const QString& p, const QString& e) {
            pathGot = p;
            errorGot = e;
            done = true;
        });
        CHECK(waitUntil([&] { return done; }, 5000));
        if (pathGot.isEmpty()) std::printf("  (WebP: %s)\n", qPrintable(errorGot));
        CHECK((pathGot.endsWith(".png") && !QImage(pathGot).isNull()) || errorGot.contains("WebP"));
        CHECK(QDir(QDir(lib.folder()).filePath("images")).entryList({"*.download"}, QDir::Files).isEmpty());
        done = false;
        lib.fetchImage("https://trello.com/missing.png", &owner, [&](const QString& p, const QString& e) {
            pathGot = p;
            errorGot = e;
            done = true;
        });
        CHECK(waitUntil([&] { return done; }, 5000) && pathGot.isEmpty() && errorGot.contains("isn't there"));
        done = false;
        lib.fetchImage("http://insecure.example.com/a.png", &owner, [&](const QString& p, const QString& e) {
            pathGot = p;
            errorGot = e;
            done = true;
        });
        CHECK(waitUntil([&] { return done; }, 5000) && pathGot.isEmpty() && errorGot.contains("https"));
    }

    section("Sheet Library: offline, private boards, cancelling, rate limits, the cache");
    {
        QMutexLocker l(&fake.lock);
        fake.offline = true;
    }
    const int entriesOnline = int(lib.entries().size());
    const QDateTime lastCheck = lib.lastSummary().at;
    CHECK(lib.refresh() && lib.waitIdle(20000));
    CHECK(lib.lastSummary().offline && lib.lastSummary().error.contains("No connection") && lib.lastSummary().at == lastCheck);
    CHECK(int(lib.entries().size()) == entriesOnline && source("AAAAAAAA").status == LibrarySource::Status::Available);
    CHECK(lib.content("AAAAAAAA/a1").ok);
    {
        QMutexLocker l(&fake.lock);
        fake.offline = false;
        fake.status.insert("BBBBBBBB", 401);
    }
    CHECK(lib.refresh() && lib.waitIdle(20000));
    CHECK(source("BBBBBBBB").status == LibrarySource::Status::Private && !lib.find("BBBBBBBB/b1") && lib.lastSummary().removed == 3);
    CHECK(!QFile::exists(QDir(lib.folder()).filePath("boards/BBBBBBBB.bin")));
    CHECK(store.find(mine) && lib.isFavorite("BBBBBBBB/b3"));
    {
        QMutexLocker l(&fake.lock);
        fake.status.remove("BBBBBBBB");
        fake.delayMs = 400;
    }
    QElapsedTimer cancelTimer;
    cancelTimer.start();
    CHECK(lib.refresh(true));
    wait(100);
    lib.cancel();
    CHECK(lib.waitIdle(5000) && cancelTimer.elapsed() < 3000);
    CHECK(lib.lastSummary().cancelled && lib.find("AAAAAAAA/a1"));
    {
        QMutexLocker l(&fake.lock);
        fake.delayMs = 0;
        fake.throttle = 1;
    }
    QElapsedTimer throttled;
    throttled.start();
    CHECK(lib.refresh() && lib.waitIdle(20000));
    CHECK(throttled.elapsed() >= 900 && source("BBBBBBBB").status == LibrarySource::Status::Available && lib.find("BBBBBBBB/b1"));
    CHECK(!lib.lastSummary().cancelled && !lib.lastSummary().offline);

    const int total = int(lib.entries().size());
    const QStringList favs = lib.favorites();
    lib.forget();
    CHECK(!lib.loaded() && lib.entries().isEmpty());
    lib.load();
    CHECK(int(lib.entries().size()) == total && lib.favorites() == favs && lib.recent().size() == 2 && lib.mySheetFor("BBBBBBBB/b1") == mine);
    CHECK(source("AAAAAAAA").name == "Alpha's Sheets" && source("CCCCCCCC").status == LibrarySource::Status::Private);
    CHECK(lib.content("AAAAAAAA/a1").ok && lib.find("BBBBBBBB/b1")->primary == lib.indexOf("AAAAAAAA/a1"));
    {
        section("Sheet Library: read at startup on a thread of its own, from what's saved, nothing downloaded");
        lib.forget();
        const int requestsBefore = fake.requests;
        int done = 0, changes = 0;
        QObject ctx;
        QObject::connect(&lib, &SheetLibrary::changed, &ctx, [&] { ++changes; });
        lib.loadAsync([&] { ++done; });
        lib.loadAsync([&] { ++done; });
        CHECK(lib.loading() && !lib.loaded());
        CHECK(waitUntil([&] { return done == 2; }, 5000));
        CHECK(lib.loaded() && !lib.loading() && int(lib.entries().size()) == total && lib.favorites() == favs && changes >= 1);
        CHECK(lib.content("AAAAAAAA/a1").ok && fake.requests == requestsBefore && !lib.busy());
        lib.loadAsync([&] { ++done; });
        CHECK(done == 3);
        lib.forget();
        lib.loadAsync();
        lib.load();
        CHECK(lib.loaded() && !lib.loading() && int(lib.entries().size()) == total);
        lib.forget();
        lib.loadAsync();
        lib.forget();
        CHECK(!lib.loaded() && !lib.loading() && lib.entries().isEmpty());
        wait(50);
        CHECK(!lib.loaded() && lib.entries().isEmpty());
        lib.load();
        CHECK(lib.loaded() && int(lib.entries().size()) == total);
    }
    {
        section("Sheet Library: the first start reads the Trello boards before shhh opens, and later starts download nothing");
        const QString folder = lib.folder(), aside = folder + "-aside";
        lib.forget();
        CHECK(QDir().rename(folder, aside));
        lib.setAutoRefresh(true);
        SplashWindow splash;
        splash.show();
        int before = fake.requests;
        CHECK(splash.waitForLibrary(8000, 8000));
        CHECK(lib.loaded() && !lib.busy() && !lib.needsFirstRead() && lib.find("AAAAAAAA/a1") && fake.requests > before);
        before = fake.requests;
        CHECK(splash.waitForLibrary(8000, 8000) && fake.requests == before);
        lib.forget();
        CHECK(splash.waitForLibrary(8000, 8000) && fake.requests == before && lib.find("AAAAAAAA/a1"));
        lib.forget();
        QDir(folder).removeRecursively();
        SheetLibrary::fetch = [](const Http::Request&) {
            Http::Response r;
            r.error = QStringLiteral("No connection");
            return r;
        };
        CHECK(!splash.waitForLibrary(8000, 8000));
        CHECK(lib.loaded() && !lib.busy() && lib.lastSummary().offline && lib.needsFirstRead());
        useFake(&fake);
        fake.delayMs = 1200;
        CHECK(!splash.waitForLibrary(200, 200) && lib.busy() && splash.isVisible());
        fake.delayMs = 0;
        CHECK(lib.waitIdle(20000) && !lib.needsFirstRead() && lib.find("AAAAAAAA/a1"));
        lib.forget();
        QDir(folder).removeRecursively();
        lib.setAutoRefresh(false);
        before = fake.requests;
        CHECK(splash.waitForLibrary(8000, 8000) && fake.requests == before && !lib.busy());
        splash.setStatus("Getting the Sheet Library. The first time takes a few minutes");
        splash.setProgress("Getting sheets from Trello", 96, 227);
        splash.wait(1200);
        shootWidget(&splash, "splash_library");
        splash.close();
        lib.forget();
        QDir(folder).removeRecursively();
        CHECK(QDir().rename(aside, folder));
        lib.load();
        CHECK(int(lib.entries().size()) == total && lib.favorites() == favs);
    }
    QFile::remove(QDir(lib.folder()).filePath("boards/AAAAAAAA.bin"));
    CHECK(lib.content("BBBBBBBB/b3").ok && !lib.content("AAAAAAAA/a6").ok);
    const int fullBefore = fake.fullFetches;
    CHECK(lib.refresh() && lib.waitIdle(20000));
    CHECK(fake.fetched.mid(fullBefore).contains("AAAAAAAA") && lib.content("AAAAAAAA/a6").ok);
    {
        QFile f(QDir(lib.folder()).filePath("index.bin"));
        CHECK(f.open(QIODevice::WriteOnly));
        f.write("damaged");
    }
    lib.forget();
    lib.load();
    CHECK(lib.loaded() && int(lib.entries().size()) == packs && lib.favorites() == favs);
    CHECK(lib.refresh() && lib.waitIdle(20000) && lib.find("AAAAAAAA/a1"));
    store.remove(mine);
    store.remove(fixMe);
    CHECK(lib.mySheetFor("BBBBBBBB/b1").isEmpty());
}

static void testSheetLibraryUi(const QString& tmp) {
    section("Sheet Library: the page");
    Q_UNUSED(tmp);
    using SheetExtract::Format;
    auto& lib = SheetLibrary::instance();
    useFake(&sharedFake());
    LibraryPage page;
    page.resize(1300, 900);
    page.show();
    page.activated();
    wait(60);
    auto* status = page.findChild<QLabel*>("libraryStatusTitle");
    CHECK(status && status->text().contains("sheets from 2 boards") && !page.findChild<QWidget*>("libraryStatus")->isVisible());
    CHECK(page.findChild<QWidget*>("libraryRefresh")->toolTip().contains("sheets from 2 boards"));
    {
        auto* tabBar = page.findChild<SegmentedControl*>("libraryTabs");
        CHECK(tabBar && tabBar->options() == (QStringList{"All sheets", "Favorites", "Recently loaded", "In my Sheets", "Sources"}));
        CHECK(tabBar && tabBar->width() >= page.viewport()->width() - 120);
        QVector<QWidget*> cats;
        for (QWidget* w : page.findChildren<QWidget*>())
            if (w->objectName().startsWith("category-") && w->isVisible()) cats << w;
        bool even = cats.size() >= 3;
        for (QWidget* w : cats) even &= std::abs(w->width() - cats.first()->width()) <= 2 && w->height() == cats.first()->height();
        CHECK(even);
        int spanLeft = INT_MAX, spanRight = 0;
        for (QWidget* w : cats) {
            spanLeft = std::min(spanLeft, w->mapTo(&page, QPoint(0, 0)).x());
            spanRight = std::max(spanRight, w->mapTo(&page, QPoint(w->width(), 0)).x());
        }
        CHECK(tabBar && spanRight - spanLeft >= tabBar->width() - 4);
        CHECK(page.findChild<QWidget*>("packs") && !page.findChild<QWidget*>("packs")->isVisible());
        CHECK(page.findChild<QAbstractButton*>("addSource") && page.findChild<QAbstractButton*>("addSource")->text().startsWith("Add source"));
        bool essentials = false;
        for (QLabel* l : page.findChildren<QLabel*>()) essentials |= l->isVisible() && (l->text().contains("Essentials") || l->text().contains("pack"));
        CHECK(!essentials);
    }
    CHECK(page.resultCount() == lib.shownCount() && page.visibleIds().size() == page.resultCount());
    int cards = 0;
    for (QWidget* w : page.findChildren<QWidget*>()) cards += w->objectName().startsWith("sheet-") && w->isVisible();
    CHECK_EQ(cards, std::min(page.resultCount(), page.pager()->pageSize()));
    auto* search = page.findChild<QLineEdit*>("librarySearch");
    CHECK(search && search->placeholderText().contains(QString::number(lib.shownCount())));
    QElapsedTimer typing;
    typing.start();
    search->setText("unravel");
    CHECK(waitUntil([&] { return page.resultCount() == 2; }, 2000));
    CHECK(typing.elapsed() < 1500 && page.visibleIds().value(0) == "AAAAAAAA/a1");
    auto* anime = page.findChild<QAbstractButton*>("category-1");
    CHECK(anime && anime->text().contains("Anime") && anime->text().endsWith(" 2"));
    page.setQuery("no such sheet anywhere");
    CHECK(page.resultCount() == 0 && page.findChild<QWidget*>("libraryEmpty")->isVisible());
    auto* clear = page.findChild<QAbstractButton*>("libraryEmptyAction");
    CHECK(clear && clear->isVisible() && clear->text() == "Clear filters");
    if (clear) clear->click();
    CHECK(page.resultCount() == lib.shownCount() && search->text().isEmpty());
    page.setCategory(1);
    for (const QString& id : page.visibleIds()) CHECK_EQ(int(lib.find(id)->category), 1);
    page.setCategory(-1);
    page.setFormatFilter(int(Format::Image));
    CHECK(page.visibleIds().contains("AAAAAAAA/a2") && page.findChild<Dropdown*>("libraryFormat")->current() == "MIDI");
    CHECK(page.findChild<Dropdown*>("libraryFormat")->options() == QStringList({"Any format", "QWERTY", "MIDI"}));
    for (const QString& id : page.visibleIds()) CHECK(lib.find(id)->midi);
    page.setFormatFilter(int(Format::Problem));
    CHECK(page.findChild<Dropdown*>("libraryFormat")->current() == "QWERTY");
    CHECK(page.visibleIds().contains("AAAAAAAA/a4") && page.visibleIds().contains("AAAAAAAA/a1") && !page.visibleIds().contains("AAAAAAAA/a2"));
    for (const QString& id : page.visibleIds()) CHECK(lib.find(id)->format == Format::Text || lib.find(id)->format == Format::Problem);
    for (auto* t : page.findChildren<Tag*>()) CHECK(!t->text().contains("mistake") && t->text() != "No sheet" && t->text() != "Ready to play");
    page.setFormatFilter(-1);
    page.setTab(LibraryPage::FavoritesTab);
    CHECK(page.visibleIds() == lib.favorites());
    page.setTab(LibraryPage::RecentTab);
    CHECK(page.visibleIds() == lib.recent());
    page.setTab(LibraryPage::SourcesTab);
    CHECK(page.findChild<QWidget*>("source-AAAAAAAA") && page.findChild<QWidget*>("source-CCCCCCCC"));
    CHECK(!page.visibleIds().isEmpty() && !page.visibleIds().value(0).startsWith("pack:") && page.visibleIds().contains("DDDDDDDD"));
    if (auto* row = page.findChild<QWidget*>("source-CCCCCCCC")) {
        auto* tag = row->findChild<Tag*>("status");
        CHECK(tag && tag->text() == "Private" && !row->findChild<QAbstractButton*>("browse"));
    }
    if (auto* row = page.findChild<QWidget*>("source-BBBBBBBB"))
        if (auto* browse = row->findChild<QAbstractButton*>("browse")) browse->click();
    CHECK(page.tab() == LibraryPage::AllTab && page.sourceFilter() == lib.sourceIndex("BBBBBBBB") && page.resultCount() == 3);
    auto* chip = page.findChild<QAbstractButton*>("librarySourceFilter");
    CHECK(chip && chip->isVisible() && chip->text().contains("Beta VP"));
    if (chip) chip->click();
    CHECK(page.sourceFilter() == -1 && page.resultCount() == lib.shownCount());
    page.setGridView(false);
    wait(30);
    if (auto* card = page.findChild<QWidget*>("sheet-AAAAAAAA/a1")) {
        CHECK(card->isVisible() && card->height() < 90);
        auto* star = card->findChild<QAbstractButton*>("favorite");
        if (star) star->click();
        wait(120);
        CHECK(lib.isFavorite("AAAAAAAA/a1"));
    } else {
        CHECK(false);
    }
    page.setGridView(true);
    wait(30);
    {
        int tallest = 0, shortest = 1 << 20;
        for (QWidget* w : page.findChildren<QWidget*>())
            if (w->objectName().startsWith("sheet-") && w->isVisible()) {
                tallest = std::max(tallest, w->height());
                shortest = std::min(shortest, w->height());
            }
        CHECK(tallest <= 230 && tallest - shortest <= 2);
    }
    lib.setFavorite("AAAAAAAA/a1", false);
    shootWidget(&page, "sheet_library");
    answerModal([](QWidget* m) {
        if (m->objectName() != "libraryPreview") return false;
        const bool ok = m->findChild<QWidget*>("previewSheet") && m->findChild<QWidget*>("previewPlay") && m->findChild<QWidget*>("previewCopies") &&
                        m->findChild<QWidget*>("previewVersions") && m->findChild<QWidget*>("openTrello");
        std::printf("  preview of a1 complete: %s\n", ok ? "yes" : "no");
        g_failed += !ok;
        g_passed += ok;
        auto expect = [](bool good, const char* what) {
            g_failed += !good;
            g_passed += good;
            if (!good) std::printf("  FAIL %s\n", what);
        };
        for (const char* row : {"previewCopies", "previewVersions"}) {
            auto* area = m->findChild<QScrollArea*>(row);
            QList<PreviewChoice*> tiles = area ? area->findChildren<PreviewChoice*>() : QList<PreviewChoice*>{};
            std::sort(tiles.begin(), tiles.end(), [](QWidget* a, QWidget* b) { return a->x() < b->x(); });
            bool square = !tiles.isEmpty();
            for (PreviewChoice* t : tiles) square &= t->width() == PreviewChoice::kWidth && t->height() == PreviewChoice::kHeight;
            expect(area && area->verticalScrollBarPolicy() == Qt::ScrollBarAlwaysOff && area->horizontalScrollBarPolicy() != Qt::ScrollBarAlwaysOff,
                   "the preview's rows scroll sideways only");
            expect(square && tiles.first()->current() && std::count_if(tiles.begin(), tiles.end(), [](PreviewChoice* t) { return t->current(); }) == 1,
                   "the preview's rows are compact tiles with the shown sheet first and alone outlined");
            expect(tiles.size() >= 2 && tiles[0]->y() == tiles[1]->y(), "the preview's tiles sit in one row");
        }
        auto* scroller = m->findChild<QScrollArea*>("previewScroll");
        auto* notation = m->findChild<QPlainTextEdit*>("previewSheet");
        const QRect avail = m->screen() ? m->screen()->availableGeometry() : QRect(0, 0, 1280, 800);
        expect(scroller && notation && scroller->isAncestorOf(notation) && notation->verticalScrollBarPolicy() == Qt::ScrollBarAlwaysOff,
               "the preview scrolls as one, the notation at its full height");
        expect(m->maximumHeight() <= avail.height() && m->maximumWidth() <= avail.width() && m->height() <= avail.height(),
               "the preview stays within the screen");
        shootWidget(m, "sheet_library_preview");
        static_cast<QDialog*>(m)->reject();
        return true;
    });
    page.preview("AAAAAAAA/a1");
    answerModal([](QWidget* m) {
        if (m->objectName() != "libraryPreview") return false;
        auto* image = m->findChild<QLabel*>("previewImage");
        waitUntil([&] { return (image = m->findChild<QLabel*>("previewImage")) != nullptr; }, 5000);
        const bool ok = image && !m->findChild<QWidget*>("previewTranscribe") && !m->findChild<QWidget*>("previewOpenImage") && !m->findChild<QWidget*>("previewPlay")
                        && m->findChild<QWidget*>("previewImportMidi");
        g_failed += !ok;
        g_passed += ok;
        if (!ok) std::printf("  FAIL image preview is missing parts\n");
        waitUntil([image] { return image && !image->pixmap().isNull(); }, 3000);
        const bool shown = image && !image->pixmap().isNull();
        g_failed += !shown;
        g_passed += shown;
        if (!shown) std::printf("  FAIL the image preview didn't load the picture\n");
        static_cast<QDialog*>(m)->reject();
        return true;
    });
    page.preview("AAAAAAAA/a2");
    answerModal([](QWidget* m) {
        if (m->objectName() != "libraryPreview") return false;
        auto* notation = m->findChild<QPlainTextEdit*>("previewSheet");
        auto* note = m->findChild<QLabel*>("previewMistakes");
        int waves = 0;
        if (notation)
            for (const QTextEdit::ExtraSelection& s : notation->extraSelections())
                waves += s.format.underlineStyle() == QTextCharFormat::WaveUnderline && !s.format.toolTip().isEmpty();
        const bool ok = notation && notation->isReadOnly() && note && note->isVisible() && note->text().contains("Fix in Sheets") &&
                        note->text().contains("stays as it is") && waves > 0 && m->findChild<QWidget*>("previewFix") && !m->findChild<QWidget*>("previewPlay");
        g_failed += !ok;
        g_passed += ok;
        if (!ok) std::printf("  FAIL the preview of a sheet with mistakes doesn't mark them (%d marks)\n", waves);
        shootWidget(m, "sheet_library_mistakes");
        static_cast<QDialog*>(m)->reject();
        return true;
    });
    page.preview("AAAAAAAA/a4");
    {
        auto& ap = Autoplayer::instance();
        CHECK(page.playNow("AAAAAAAA/a6"));
        const QString loaded = lib.mySheetFor("AAAAAAAA/a6");
        CHECK(!loaded.isEmpty() && ap.sheetId() == loaded && lib.recent().first() == "AAAAAAAA/a6");
        SheetStore::instance().remove(loaded);
    }
    page.setTab(LibraryPage::AllTab);
    auto* refresh = page.findChild<QAbstractButton*>("libraryRefresh");
    FakeTrello slow;
    slow.boards = sharedFake().boards;
    slow.delayMs = 300;
    useFake(&slow);
    CHECK(refresh && refresh->isEnabled());
    if (refresh) refresh->click();
    wait(80);
    CHECK(lib.busy() && !refresh->isEnabled() && page.findChild<QWidget*>("libraryProgress")->isVisible() &&
          page.findChild<QWidget*>("libraryCancel")->isVisible());
    if (auto* cancel = page.findChild<QAbstractButton*>("libraryCancel")) cancel->click();
    CHECK(lib.waitIdle(5000) && refresh->isEnabled());
    wait(50);
    CHECK(page.findChild<QLabel*>("libraryStatusText")->text().contains("cancelled"));
    noNetwork();
    auto* tabs = page.findChild<SegmentedControl*>("libraryTabs");
    const int wideTabs = tabs->width();
    page.resize(660, 800);
    wait(60);
    CHECK(tabs->width() < wideTabs && page.widget()->width() <= page.viewport()->width());
    page.resize(1300, 900);
    wait(60);
    CHECK_EQ(tabs->width(), wideTabs);
    page.hide();
}

static void testSheetLibraryFloater() {
    section("The Sheet Library floater: searched, starred and played over the game");
    auto& lib = SheetLibrary::instance();
    auto& ap = Autoplayer::instance();
    useFake(&sharedFake());
    ap.stop();
    const QStringList favoritesBefore = lib.favorites();
    for (const QString& id : favoritesBefore) lib.setFavorite(id, false);
    auto& floaters = FloaterManager::instance();
    CHECK(floaters.kind("library") && floaters.kind("library")->title == "Sheet Library" && floaters.kind("library")->resizable);
    FloaterWindow* w = floaters.open("library");
    CHECK(w != nullptr);
    if (!w) return;
    wait(120);
    auto* search = w->findChild<QLineEdit*>("floaterLibrarySearch");
    auto* view = w->findChild<SegmentedControl*>("floaterLibraryView");
    auto* count = w->findChild<QLabel*>("floaterLibraryCount");
    auto rows = [w] {
        QStringList ids;
        for (QAbstractButton* b : w->findChildren<QAbstractButton*>())
            if (b->objectName().startsWith("floaterLibrary-") && b->isVisible()) ids << b->objectName().mid(15);
        return ids;
    };
    auto row = [w](const QString& id) { return w->findChild<QAbstractButton*>("floaterLibrary-" + id); };
    CHECK(search && view && count);
    if (!search || !view || !count) { w->close(); return; }
    CHECK(rows().size() == lib.shownCount() && count->text().startsWith(QString::number(lib.shownCount())));
    shootWidget(w, "library_floater");
    search->setText("unravel");
    CHECK(waitUntil([&] { return rows().size() == 2; }, 2000) && rows().first() == "AAAAAAAA/a1");
    search->setText("no such sheet anywhere");
    CHECK(waitUntil([&] { return rows().isEmpty(); }, 2000));
    auto* none = w->findChild<QLabel*>("floaterLibraryEmpty");
    CHECK(none && none->text().contains("no such sheet anywhere") && !count->isVisible());
    search->clear();
    CHECK(waitUntil([&] { return rows().size() == lib.shownCount(); }, 2000));
    if (auto* star = w->findChild<QAbstractButton*>("floaterLibraryStar-AAAAAAAA/a1")) star->click();
    CHECK(lib.isFavorite("AAAAAAAA/a1"));
    view->setIndex(1);
    wait(60);
    CHECK(rows() == QStringList{"AAAAAAAA/a1"});
    if (auto* play = row("AAAAAAAA/a1")) play->click();
    wait(80);
    const QString mine = lib.mySheetFor("AAAAAAAA/a1");
    CHECK(!mine.isEmpty() && ap.sheetId() == mine && lib.recent().value(0) == "AAAAAAAA/a1");
    view->setIndex(2);
    wait(60);
    CHECK(rows().value(0) == "AAAAAAAA/a1");
    view->setIndex(0);
    wait(60);
    QString asked;
    const auto c = QObject::connect(&Bus::instance(), &Bus::openLibraryCard, [&](const QString& id) { asked = id; });
    const QString loaded = ap.sheetId();
    {
        FakeTrello& fake = sharedFake();
        useFake(&fake);
        const QString text = "t [tu] y o p", file = "trello.com/1/cards/a2/attachments/2/download/megalovania.mid";
        {
            QMutexLocker l(&fake.lock);
            fake.files.insert(file, Midi::write(Notation::parse(text), planFor(text, HumanizerStore::builtinManual().first(), HumanizerStore::builtinAuto().first()),
                                                "Megalovania", 30));
        }
        const auto before = SheetStore::instance().all().size();
        if (auto* midi = row("AAAAAAAA/a2")) midi->click();
        CHECK(waitUntil([&] { return ap.sheetId() != loaded; }, 5000));
        const QString made = lib.mySheetFor("AAAAAAAA/a2");
        const SheetEntry* e = SheetStore::instance().find(made);
        CHECK(asked.isEmpty() && !made.isEmpty() && ap.sheetId() == made && ap.total() == 5 && lib.recent().value(0) == "AAAAAAAA/a2");
        CHECK(e && e->name.startsWith("Megalovania") && e->author == "Alpha Arranger" && !e->timing.isEmpty() && e->description.contains("megalovania.mid"));
        if (auto* play = row("AAAAAAAA/a1")) play->click();
        CHECK(ap.sheetId() == loaded);
        if (auto* midi = row("AAAAAAAA/a2")) midi->click();
        CHECK(ap.sheetId() == made && SheetStore::instance().all().size() == before + 1 && asked.isEmpty());
        answerModal([](QWidget* m) {
            if (m->objectName() != "libraryPreview") return false;
            auto* roll = m->findChild<RollView*>("previewRoll");
            auto* info = m->findChild<QLabel*>("previewMidiInfo");
            CHECK(roll && info && waitUntil([&] { return roll->isVisible(); }, 5000));
            if (roll && info) {
                CHECK(roll->document()->plan().notes.size() == 5 && !roll->playbackShown() && info->text().startsWith("6 notes"));
                CHECK(m->findChild<QWidget*>("previewImportMidi") && !m->findChild<QWidget*>("previewImage") && !m->findChild<QWidget*>("previewOpenImage") &&
                      !m->findChild<QWidget*>("previewTranscribe"));
                wait(80);
                auto* area = m->findChild<QScrollArea*>("previewScroll");
                CHECK(area && roll->mapTo(area, QPoint(0, 0)).y() >= 0 && roll->mapTo(area, QPoint(0, roll->height())).y() <= area->height());
                shootWidget(m, "065_midi_preview");
            }
            static_cast<QDialog*>(m)->reject();
            return true;
        });
        LibraryPage previewer;
        previewer.preview("AAAAAAAA/a2");
        ap.unload();
        SheetStore::instance().remove(made);
        {
            QMutexLocker l(&fake.lock);
            fake.files.remove(file);
        }
        QDir(QDir(lib.folder()).filePath("midi")).removeRecursively();
        noNetwork();
        if (auto* play = row("AAAAAAAA/a1")) play->click();
        CHECK(ap.sheetId() == loaded);
    }
    if (auto* fix = row("AAAAAAAA/a4")) fix->click();
    CHECK(asked == "AAAAAAAA/a4" && ap.sheetId() == loaded);
    QObject::disconnect(c);
    w->resize(220, 260);
    wait(60);
    for (const QString& id : rows()) CHECK(row(id)->mapTo(w, QPoint(row(id)->width(), 0)).x() <= w->width());
    w->close();
    ap.unload();
    SheetStore::instance().remove(mine);
    lib.setFavorite("AAAAAAAA/a1", false);
    for (int i = int(favoritesBefore.size()) - 1; i >= 0; --i) lib.setFavorite(favoritesBefore[i], true);
}

static void testSheetLibrarySources(const QString& tmp) {
    section("Sheet Library: adding a source");
    Q_UNUSED(tmp);
    auto& lib = SheetLibrary::instance();
    FakeTrello& fake = sharedFake();
    useFake(&fake);
    lib.load();
    QStringList notices;
    QObject listen;
    QObject::connect(&Bus::instance(), &Bus::notify, &listen, [&](int, const QString& m, const QString&) { notices << m; });
    QString err;
    CHECK(SheetLibrary::boardLink("  trello.com/b/FFFFFFFF/fresh-sheets ", &err) == "https://trello.com/b/FFFFFFFF/fresh-sheets" && err.isEmpty());
    CHECK_EQ(SheetLibrary::boardLink("https://www.trello.com/b/FFFFFFFF", &err), QString("https://trello.com/b/FFFFFFFF"));
    CHECK(SheetLibrary::boardLink("", &err).isEmpty() && err.contains("Paste"));
    CHECK(SheetLibrary::boardLink("https://example.com/b/FFFFFFFF/x", &err).isEmpty() && err.contains("only Trello boards"));
    CHECK(SheetLibrary::boardLink("https://trello.com.example.com/b/FFFFFFFF", &err).isEmpty() && err.contains("only Trello boards"));
    CHECK(SheetLibrary::boardLink("ftp://trello.com/b/FFFFFFFF", &err).isEmpty() && err.contains("only Trello boards"));
    CHECK(SheetLibrary::boardLink("https://trello.com/c/abcd1234/12-a-card", &err).isEmpty() && err.contains("card"));
    CHECK(SheetLibrary::boardLink("https://trello.com/b/short", &err).isEmpty() && err.contains("trello.com/b/"));
    CHECK(SheetLibrary::boardLink("https://trello.com/u/someone", &err).isEmpty() && err.contains("trello.com/b/"));
    const QJsonArray freshPic{QJsonObject{{"name", "page.png"}, {"url", "https://trello.com/1/cards/f2/attachments/1/download/page.png"},
                                          {"mimeType", "image/png"}, {"isUpload", true}}};
    QJsonObject closed = trelloBoard("GGGGGGGG", "Old Sheets", "Someone", {{"lg1", "Anime"}}, {}, "2026-01-01T10:00:00.000Z");
    closed.insert("closed", true);
    {
        QMutexLocker l(&fake.lock);
        fake.boards.insert("FFFFFFFF", trelloBoard("FFFFFFFF", "Fresh Sheets", "Fresh Arranger", {{"lf1", "Anime"}},
                                                   {trelloCard("f1", "Fresh Tune", "Arranged for VP\n" + sheetOf(4, "fresh"), "lf1", "2026-12-01T10:00:00.000Z"),
                                                    trelloCard("f2", "Only a picture", "", "lf1", "2026-12-01T10:00:00.000Z", freshPic)},
                                                   "2026-12-01T10:00:00.000Z"));
        fake.boards.insert("GGGGGGGG", closed);
    }
    struct Check {
        int status = -1;
        QString name, error;
    };
    auto checkBoard = [&](const QString& link) {
        Check out;
        QObject ctx;
        lib.checkBoard(link, &ctx, [&](int s, const QString& n, const QString& e) {
            out.status = s;
            out.name = n;
            out.error = e;
        });
        waitUntil([&] { return out.status != -1; }, 5000);
        return out;
    };
    const Check fresh = checkBoard("https://trello.com/b/FFFFFFFF/fresh-sheets");
    CHECK(fresh.status == 200 && fresh.name == "Fresh Sheets" && fresh.error.isEmpty());
    const Check old = checkBoard("https://trello.com/b/GGGGGGGG");
    CHECK(old.status == 410 && old.error.contains("closed") && old.error.contains("Old Sheets"));
    const Check hidden = checkBoard("https://trello.com/b/CCCCCCCC");
    CHECK(hidden.status == 401 && hidden.error.contains("private"));
    const Check gone = checkBoard("https://trello.com/b/ZZZZZZZZ");
    CHECK(gone.status == 404 && gone.error.contains("doesn't exist"));
    fake.offline = true;
    const Check off = checkBoard("https://trello.com/b/FFFFFFFF");
    CHECK(off.status == 0 && off.error.contains("couldn't be reached"));
    fake.offline = false;
    const int sourcesBefore = int(lib.sources().size());
    CHECK(lib.addedBoards().isEmpty());
    CHECK(!lib.addSource("https://trello.com/b/AAAAAAAA/alpha", &err) && err.contains("already a source"));
    CHECK(!lib.addSource("https://example.com/b/FFFFFFFF", &err) && err.contains("only Trello boards"));
    CHECK(!lib.removeSource("AAAAAAAA"));
    CHECK(lib.addSource("https://trello.com/b/FFFFFFFF/fresh-sheets", &err));
    CHECK(lib.addedBoards() == QStringList{"https://trello.com/b/FFFFFFFF/fresh-sheets"} && lib.isAddedBoard("FFFFFFFF") && !lib.isAddedBoard("AAAAAAAA"));
    CHECK(lib.waitIdle(20000));
    CHECK(int(lib.sources().size()) == sourcesBefore + 1 && lib.find("FFFFFFFF/f1") && !lib.find("FFFFFFFF/f2"));
    CHECK(lib.sources().value(lib.sourceIndex("FFFFFFFF")).name == "Fresh Sheets" &&
          lib.sources().value(lib.sourceIndex("FFFFFFFF")).status == LibrarySource::Status::Available);
    CHECK(!lib.addSource("trello.com/b/FFFFFFFF", &err) && err.contains("already a source"));
    CHECK_EQ(lib.addedBoards().size(), 1);
    lib.shutdown();
    lib.forget();
    lib.load();
    CHECK(lib.sourceIndex("FFFFFFFF") >= 0 && lib.find("FFFFFFFF/f1") && lib.content("FFFFFFFF/f1").ok);
    {
        LibraryPage page;
        page.resize(1300, 900);
        page.show();
        page.activated();
        wait(60);
        notices.clear();
        CHECK(!page.addSource("https://example.com/whatever"));
        CHECK(!notices.isEmpty() && notices.last().contains("only Trello boards"));
        CHECK(!page.addSource("https://trello.com/b/AAAAAAAA"));
        CHECK(!notices.isEmpty() && notices.last().contains("already a source"));
        notices.clear();
        CHECK(page.addSource("https://trello.com/b/GGGGGGGG/old-sheets"));
        CHECK(waitUntil([&] { return notices.size() >= 2; }, 5000) && notices.last().contains("closed") && !lib.isAddedBoard("GGGGGGGG"));
        page.setTab(LibraryPage::SourcesTab);
        wait(60);
        auto* row = page.findChild<QWidget*>("source-FFFFFFFF");
        CHECK(row && row->findChild<QWidget*>("removeSource") && !page.findChild<QWidget*>("source-AAAAAAAA")->findChild<QWidget*>("removeSource"));
        page.hide();
    }
    CHECK(lib.removeSource("FFFFFFFF"));
    CHECK(lib.sourceIndex("FFFFFFFF") < 0 && !lib.find("FFFFFFFF/f1") && lib.addedBoards().isEmpty() && int(lib.sources().size()) == sourcesBefore);
    CHECK(!QFile::exists(QDir(lib.folder()).filePath("boards/FFFFFFFF.bin")) && lib.find("AAAAAAAA/a1"));
    lib.shutdown();
    lib.forget();
    lib.load();
    CHECK(lib.sourceIndex("FFFFFFFF") < 0 && lib.find("AAAAAAAA/a1"));

    section("Sheet Library: MIDI files on cards");
    const QString midUrl = "https://trello.com/1/cards/a2/attachments/2/download/megalovania.mid";
    const QByteArray midBytes = Midi::write(Notation::parse("t [tu] y o p"),
                                            planFor("t [tu] y o p", HumanizerStore::builtinManual().first(), HumanizerStore::builtinAuto().first()),
                                            "Megalovania", 30);
    {
        QMutexLocker l(&fake.lock);
        fake.files.insert("trello.com/1/cards/a2/attachments/2/download/megalovania.mid", midBytes);
        fake.files.insert("trello.com/1/cards/zz/attachments/1/download/fake.mid", "this is not a MIDI file");
        fake.status.insert("trello.com/1/cards/zz/attachments/2/download/locked.mid", 401);
    }
    auto fetchMidi = [&](const QString& url) {
        Check out;
        QObject ctx;
        lib.fetchMidi(url, &ctx, [&](const QString& p, const QString& e) {
            out.status = 1;
            out.name = p;
            out.error = e;
        });
        waitUntil([&] { return out.status != -1; }, 5000);
        return out;
    };
    QDir(QDir(lib.folder()).filePath("midi")).removeRecursively();
    const Check got = fetchMidi(midUrl);
    CHECK(!got.name.isEmpty() && got.error.isEmpty() && got.name.startsWith(QDir(lib.folder()).filePath("midi")));
    {
        QFile f(got.name);
        CHECK(f.open(QIODevice::ReadOnly) && f.readAll() == midBytes);
    }
    const int requestsBefore = fake.requests;
    const Check again = fetchMidi(midUrl);
    CHECK(again.name == got.name && fake.requests == requestsBefore);
    const Check notMidi = fetchMidi("https://trello.com/1/cards/zz/attachments/1/download/fake.mid");
    CHECK(notMidi.name.isEmpty() && notMidi.error.contains("isn't a MIDI file"));
    CHECK(!QFile::exists(QDir(lib.folder()).filePath("midi/" + QString::number(SheetExtract::hash("https://trello.com/1/cards/zz/attachments/1/download/fake.mid"), 16) + ".mid")));
    const Check locked = fetchMidi("https://trello.com/1/cards/zz/attachments/2/download/locked.mid");
    CHECK(locked.name.isEmpty() && locked.error.contains("signed-in members"));
    const Check missing = fetchMidi("https://trello.com/1/cards/zz/attachments/3/download/gone.mid");
    CHECK(missing.name.isEmpty() && missing.error.contains("isn't on the card"));
    const Check plain = fetchMidi("http://trello.com/1/cards/zz/attachments/4/download/plain.mid");
    CHECK(plain.name.isEmpty() && plain.error.contains("https"));
    {
        auto& store = SheetStore::instance();
        LibraryPage page;
        int dialogs = 0;
        bool sized = false, named = false;
        QString made;
        page.runMidiImport = [&](MidiImportDialog& dlg) {
            ++dialogs;
            const QRect avail = dlg.screen() ? dlg.screen()->availableGeometry() : QRect(0, 0, 1280, 800);
            sized = dlg.width() <= 900 && dlg.height() <= 680 && dlg.width() <= avail.width() && dlg.height() <= avail.height() &&
                    dlg.minimumWidth() <= 720 && dlg.minimumHeight() <= 520 && dlg.width() >= dlg.minimumWidth() && dlg.height() >= dlg.minimumHeight();
            auto* name = dlg.findChild<QLineEdit*>("midiSheetName");
            named = name && name->text().startsWith("Megalovania");
            made = dlg.importSheet();
            return made;
        };
        const int sheetsBefore = int(store.all().size());
        CHECK(page.importMidi("AAAAAAAA/a2"));
        CHECK(waitUntil([&] { return !made.isEmpty(); }, 5000));
        CHECK(dialogs == 1 && sized && named);
        const SheetEntry* e = store.find(made);
        CHECK(e && e->name.startsWith("Megalovania") && e->author == "Alpha Arranger" && e->description.contains("Alpha's Sheets") &&
              e->description.contains("https://trello.com/c/a2") && e->description.contains("megalovania.mid") && e->tags.contains("Sheet Library") &&
              Notation::parse(e->text).noteCount > 0);
        CHECK(lib.importedFrom("AAAAAAAA/a2", midUrl) == made && lib.mySheetFor("AAAAAAAA/a2") == made && lib.recent().value(0) == "AAAAAAAA/a2");
        CHECK(lib.importedFrom("AAAAAAAA/a2", "https://trello.com/1/cards/a2/attachments/9/download/other.mid").isEmpty());
        CHECK_EQ(int(store.all().size()), sheetsBefore + 1);
        notices.clear();
        CHECK(page.importMidi("AAAAAAAA/a2"));
        wait(150);
        CHECK(dialogs == 1 && int(store.all().size()) == sheetsBefore + 1);
        CHECK(!notices.isEmpty() && notices.last().contains("already in your Sheets"));
        notices.clear();
        CHECK(!page.importMidi("AAAAAAAA/a1"));
        CHECK(!notices.isEmpty() && notices.last().contains("no MIDI file"));
        store.remove(made);
        CHECK(lib.importedFrom("AAAAAAAA/a2", midUrl).isEmpty());
    }
    noNetwork();
}

static void testSheetLibraryScale(const QString& tmp) {
    section("Sheet Library: thousands of sheets");
    Q_UNUSED(tmp);
    auto& lib = SheetLibrary::instance();
    lib.forget();
    QDir(lib.folder()).removeRecursively();
    FakeTrello big;
    SheetLibrary::boardList.clear();
    const int boards = 8, perBoard = 2500;
    const int packs = 0;
    const QStringList words = {"Moonlight", "Sonata", "Unravel", "Megalovania", "River", "Flows", "Gymnopedie", "Bad", "Apple", "Zelda",
                               "Lullaby", "Merry", "Go", "Round", "Life", "Spirited", "Away", "Nocturne", "Clair", "Lune"};
    for (int b = 0; b < boards; ++b) {
        const QString id = QStringLiteral("SCALE%1").arg(b, 3, 10, QLatin1Char('0'));
        SheetLibrary::boardList << QStringLiteral("https://trello.com/b/%1/scale").arg(id);
        QJsonArray cards;
        for (int c = 0; c < perBoard; ++c) {
            const QString title = QStringLiteral("%1 %2 %3").arg(words[(c * 7 + b) % words.size()], words[(c * 3 + 1) % words.size()]).arg(c);
            const QString desc = QStringLiteral("Transpose +%1\nArranged for VP\n").arg(c % 12) + sheetOf(6 + c % 10, QString::number(c % 97));
            cards << trelloCard(QStringLiteral("c%1x%2").arg(b).arg(c), title, desc, "l1", "2026-10-01T10:00:00.000Z");
        }
        big.boards.insert(id, trelloBoard(id, QStringLiteral("Scale board %1").arg(b), "Scaler", {{"l1", b % 2 ? "Classical" : "Anime"}}, cards,
                                          "2026-10-01T10:00:00.000Z"));
    }
    useFake(&big);
    lib.load();
    QElapsedTimer t;
    t.start();
    CHECK(lib.refresh() && lib.waitIdle(600000));
    const qint64 fetchMs = t.elapsed();
    const int n = int(lib.entries().size());
    CHECK_EQ(n, boards * perBoard + packs);
    QElapsedTimer q;
    qint64 worst = 0;
    int found = 0;
    for (const QString& text : {QStringLiteral("moon"), QStringLiteral("unravel apple"), QStringLiteral("scale board 3"), QStringLiteral("zz no match"),
                                QStringLiteral("e"), QStringLiteral("transpose +3")}) {
        SheetLibrary::Query query;
        query.text = text;
        q.start();
        found += int(lib.query(query).size());
        worst = std::max(worst, q.elapsed());
    }
    SheetLibrary::Query sorted;
    sorted.sort = SheetLibrary::Sort::Title;
    q.start();
    CHECK_EQ(lib.query(sorted).size(), lib.shownCount());
    const qint64 sortMs = q.elapsed();
    const qint64 indexBytes = QFileInfo(QDir(lib.folder()).filePath("index.bin")).size();
    lib.forget();
    q.start();
    lib.load();
    const qint64 loadMs = q.elapsed();
    CHECK_EQ(int(lib.entries().size()), n);
    std::printf("  %d sheets: read in %lld ms, search %lld ms at most, sorted by title in %lld ms, index %lld KB loaded in %lld ms\n", n, fetchMs, worst,
                sortMs, indexBytes / 1024, loadMs);
    CHECK(found > 0 && worst < 250 && sortMs < 600 && loadMs < 3000);
    LibraryPage page;
    page.resize(1300, 900);
    page.show();
    page.activated();
    wait(30);
    auto* search = page.findChild<QLineEdit*>("librarySearch");
    q.start();
    search->setText("megalovania");
    CHECK(waitUntil([&] { return page.resultCount() > 0 && page.resultCount() < n; }, 3000));
    std::printf("  search as you type on the page: %lld ms (with a %d ms typing pause)\n", q.elapsed(), 140);
    CHECK(q.elapsed() < 1500);
    page.hide();
    noNetwork();
    lib.forget();
    QDir(lib.folder()).removeRecursively();
    SheetLibrary::boardList.clear();
    SheetLibrary::retryDelayMs = 1500;
}

static void testSheetLibraryLive(const QString& reportPath) {
    section("Sheet Library: the real Trello boards");
    auto& lib = SheetLibrary::instance();
    lib.forget();
    SheetLibrary::boardList.clear();
    SheetLibrary::fetch = [](const Http::Request& r) { return Http::get(r); };
    lib.load();
    QElapsedTimer t;
    t.start();
    int lastDone = -1;
    QObject ctx;
    QObject::connect(&lib, &SheetLibrary::progressChanged, &ctx, [&] {
        const auto p = lib.progress();
        if (p.done != lastDone && (p.done % 20 == 0 || p.done == p.total)) {
            lastDone = p.done;
            std::printf("  %s: %d of %d (%lld s)\n", qPrintable(p.stage), p.done, p.total, t.elapsed() / 1000);
        }
    });
    CHECK(lib.refresh());
    CHECK(lib.waitIdle(3600000));
    const qint64 firstMs = t.elapsed();
    const auto s = lib.lastSummary();
    int available = 0, priv = 0, missing = 0, failed = 0, cards = 0, indexed = 0, playable = 0, cats[8] = {};
    int formats[5] = {};
    QStringList unavailable;
    for (const LibrarySource& src : lib.sources()) {
        if (src.kind != LibrarySource::Kind::Trello) continue;
        if (src.status == LibrarySource::Status::Available) ++available;
        else if (src.status == LibrarySource::Status::Private) { ++priv; unavailable << QStringLiteral("private  %1").arg(src.url); }
        else if (src.status == LibrarySource::Status::Missing) { ++missing; unavailable << QStringLiteral("deleted  %1").arg(src.url); }
        else { ++failed; unavailable << QStringLiteral("failed   %1 (%2)").arg(src.url, src.error); }
        cards += src.cards;
        indexed += src.sheets;
        playable += src.playable;
    }
    for (const LibraryEntry& e : lib.entries()) {
        if (lib.sources()[e.source].kind != LibrarySource::Kind::Trello) continue;
        ++formats[int(e.format)];
        if (e.primary < 0) ++cats[e.category];
    }
    QElapsedTimer again;
    again.start();
    CHECK(lib.refresh() && lib.waitIdle(600000));
    const qint64 secondMs = again.elapsed();
    const int requestsAfter = lib.requests();
    const int secondDownloaded = lib.lastSummary().downloaded;
    int groups = 0, packCopies = 0, versions = 0;
    qint64 bytes = 0;
    for (const LibraryEntry& e : lib.entries()) {
        groups += e.primary < 0 && e.copies > 0;
        packCopies += e.primary >= 0 && lib.sources()[e.source].kind != LibrarySource::Kind::Trello;
        bytes += qint64(sizeof(LibraryEntry)) + 2 * (e.id.size() + e.title.size() + e.list.size() + e.excerpt.size()) + e.haystack.size();
    }
    for (int i = 0; i < 400 && i < lib.entries().size(); ++i) versions += lib.versionsOf(lib.entries()[i * (lib.entries().size() / 400)].id).isEmpty() ? 0 : 1;
    QStringList searches;
    qint64 worstSearch = 0;
    for (const QString& text : {QStringLiteral("megalovania"), QStringLiteral("moonlight sonata"), QStringLiteral("unravel"), QStringLiteral("a"),
                                QStringLiteral("rush e"), QStringLiteral("zz no match")}) {
        SheetLibrary::Query q;
        q.text = text;
        QElapsedTimer s;
        s.start();
        const int n = int(lib.query(q).size());
        worstSearch = std::max(worstSearch, s.elapsed());
        searches << QStringLiteral("%1: %2").arg(text).arg(n);
    }
    lib.forget();
    QElapsedTimer loadTimer;
    loadTimer.start();
    lib.load();
    const qint64 loadMs = loadTimer.elapsed();
    QFile out(reportPath);
    if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QTextStream o(&out);
        o << "boards listed " << LibrarySources::trelloBoards().size() << "\n";
        o << "boards read " << available << "\nprivate " << priv << "\ndeleted " << missing << "\nfailed " << failed << "\n";
        o << "cards " << cards << "\nindexed " << indexed << "\nready to play " << playable << "\n";
        o << "text " << formats[0] << "\nmistakes " << formats[1] << "\nimages " << formats[2] << "\ninfo " << formats[3] << "\n";
        o << "duplicates collapsed " << lib.duplicateCount() << "\nduplicate groups " << groups << "\npack sheets also on Trello " << packCopies
          << "\nshown " << lib.shownCount() << "\n";
        o << "sampled 400 sheets with other versions " << versions << "\n";
        o << "index in memory KB " << bytes / 1024 << "\nindex load ms " << loadMs << "\nslowest search ms " << worstSearch << "\n";
        for (const QString& s : searches) o << "search " << s << "\n";
        for (int i = 0; i < 8; ++i) o << "category " << SheetExtract::categories()[i] << " " << cats[i] << "\n";
        o << "first read ms " << firstMs << "\nsecond check ms " << secondMs << "\nrequests " << requestsAfter << "\n";
        o << "second check downloaded " << secondDownloaded << "\n";
        o << "index KB " << QFileInfo(QDir(lib.folder()).filePath("index.bin")).size() / 1024 << "\n";
        qint64 cache = 0;
        for (const QFileInfo& f : QDir(QDir(lib.folder()).filePath("boards")).entryInfoList(QDir::Files)) cache += f.size();
        o << "boards cache KB " << cache / 1024 << "\n";
        for (const QString& u : unavailable) o << u << "\n";
    }
    std::printf("  %d boards read, %d private, %d deleted, %d failed; %d cards, %d indexed, %d ready to play, %d duplicates; %lld s, then %lld s\n",
                available, priv, missing, failed, cards, indexed, playable, lib.duplicateCount(), firstMs / 1000, secondMs / 1000);
    CHECK(available > 150 && s.first);
    if (qEnvironmentVariable("SHHH_SHOTS").isEmpty()) return;
    MainWindow window;
    window.askRecover = [](const RecoveryDraft&) { return 1; };
    window.resize(1440, 900);
    window.show();
    window.go("library", false);
    wait(1500);
    shootWidget(&window, "sheet_library_real");
    auto* page = window.findChild<LibraryPage*>();
    if (!page) return;
    page->setQuery("megalovania");
    wait(600);
    shootWidget(&window, "sheet_library_real_search");
    const QString first = page->visibleIds().value(0);
    answerModal([](QWidget* m) {
        if (m->objectName() != "libraryPreview") return false;
        wait(400);
        shootWidget(m, "sheet_library_real_preview");
        static_cast<QDialog*>(m)->reject();
        return true;
    });
    if (!first.isEmpty()) page->preview(first);
    page->setQuery({});
    page->setFormatFilter(int(SheetExtract::Format::Image));
    wait(600);
    QString picture;
    for (const QString& id : page->visibleIds())
        if (SheetLibrary::instance().find(id) && SheetLibrary::instance().find(id)->format == SheetExtract::Format::Image) {
            picture = id;
            break;
        }
    answerModal([](QWidget* m) {
        if (m->objectName() != "libraryPreview") return false;
        auto* image = m->findChild<QLabel*>("previewImage");
        waitUntil([image] { return image && !image->pixmap().isNull(); }, 15000);
        shootWidget(m, "sheet_library_real_picture");
        static_cast<QDialog*>(m)->reject();
        return true;
    });
    if (!picture.isEmpty()) page->preview(picture);
    page->setFormatFilter(-1);
    page->setTab(LibraryPage::SourcesTab);
    wait(600);
    shootWidget(&window, "sheet_library_real_sources");
    window.resize(900, 640);
    page->setTab(LibraryPage::AllTab);
    wait(800);
    shootWidget(&window, "sheet_library_real_narrow");
}
