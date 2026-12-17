#include "SheetCatalog.h"
#include "Humanizer.h"
#include "Notation.h"
#include "Paths.h"
#include "SheetStore.h"
#include "Timing.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSet>
#include <algorithm>

SheetCatalog& SheetCatalog::instance() {
    static SheetCatalog c;
    return c;
}

SheetCatalog::SheetCatalog() { reload(); }

QStringList SheetCatalog::categories() { return {"Classical", "Video Game Music", "Anime", "Pop", "Other"}; }
QStringList SheetCatalog::levels() { return {"Beginner", "Easy", "Intermediate", "Advanced"}; }

QString SheetCatalog::folder() const { return QDir(Paths::dataDir()).filePath(QStringLiteral("library")); }

namespace {
// What the notation says about a sheet: its notes, how long it plays, how hard it is.
void measure(CatalogSheet& s) {
    static const ManualProfile manual = HumanizerStore::builtinManual().first();
    static const AutoProfile automatic = HumanizerStore::builtinAuto().first();
    const Notation::Sheet sheet = Notation::parse(s.notation);
    s.notes = int(sheet.events.size());
    s.keys = sheet.noteCount;
    Timing::Input in;
    in.text = s.notation;
    in.sheet = &sheet;
    in.manual = manual;
    in.automatic = automatic;
    in.seed = 1;
    in.holdMs = 30;
    s.durationMs = Timing::resolve(in).totalMs;
    // How hard: pace, chords and runs, black keys and range.
    int chords = 0, runs = 0, sharps = 0, lo = 99, hi = -1;
    for (const auto& e : sheet.events) {
        runs += e.run;
        chords += !e.run && !e.steps.isEmpty() && e.steps.first().keys.size() > 1;
        for (const auto& st : e.steps)
            for (QChar c : st.keys) {
                const int p = Notation::pitchOf(c);
                if (p < 0) continue;
                sharps += Notation::isSharp(p);
                lo = std::min(lo, p);
                hi = std::max(hi, p);
            }
    }
    const double n = std::max(1, s.notes), keys = std::max(1, s.keys);
    const double pace = s.notes / std::max(1.0, s.durationMs / 1000.0);
    const double score = pace * 0.6 + 3.0 * chords / n + 3.0 * runs / n + 3.0 * sharps / keys + (hi >= lo ? (hi - lo) / 24.0 : 0) + s.notes / 120.0;
    const int computed = score < 2.2 ? 0 : score < 3.0 ? 1 : score < 3.9 ? 2 : 3;
    const int given = int(SheetCatalog::levels().indexOf(s.difficulty));
    s.level = given >= 0 ? given : computed;
    s.difficulty = SheetCatalog::levels()[s.level];
}
} // namespace

bool SheetCatalog::parsePack(const QJsonObject& root, bool builtin, CatalogPack* pack, QVector<CatalogSheet>* sheets, QString* error) {
    auto fail = [&](const QString& m) { if (error) *error = m; return false; };
    if (root.value("format").toString() != QLatin1String("shhh-library")) return fail(QStringLiteral("That file isn't a shhh library pack"));
    const int version = root.value("version").toInt(0);
    if (version < 1 || version > kVersion) return fail(QStringLiteral("This pack needs a newer shhh (pack version %1)").arg(version));
    CatalogPack p;
    p.id = root.value("id").toString().simplified().toLower();
    p.id.replace(' ', '-');
    p.name = root.value("name").toString().simplified().left(60);
    p.author = root.value("author").toString().simplified().left(80);
    p.description = root.value("description").toString().simplified().left(400);
    p.version = version;
    p.builtin = builtin;
    if (p.id.isEmpty() || p.id.contains('/') || p.name.isEmpty()) return fail(QStringLiteral("The pack needs an id and a name"));
    QSet<QString> seen;
    for (const QJsonValue& v : root.value("sheets").toArray()) {
        const QJsonObject o = v.toObject();
        CatalogSheet s;
        const QString sid = o.value("id").toString().simplified();
        s.title = o.value("title").toString().simplified().left(80);
        auto skip = [&](const QString& why) { p.problems << QStringLiteral("%1: %2").arg(s.title.isEmpty() ? (sid.isEmpty() ? QStringLiteral("(untitled)") : sid) : s.title, why); };
        if (sid.isEmpty() || s.title.isEmpty()) { skip("no id or title"); continue; }
        if (seen.contains(sid)) { skip("the same id twice"); continue; }
        const QString raw = o.value("notation").toString();
        if (raw.size() > SheetStore::kMaxBytes) { skip("too long"); continue; }
        int removed = 0;
        s.notation = Notation::sanitize(raw, &removed).trimmed();
        if (removed) { skip(QStringLiteral("%1 character%2 that aren't notation").arg(removed).arg(removed == 1 ? "" : "s")); continue; }
        const Notation::Sheet parsed = Notation::parse(s.notation);
        if (parsed.errorCount()) { skip(Notation::describe(parsed.issues.first())); continue; }
        if (parsed.events.isEmpty()) { skip("no notes"); continue; }
        seen.insert(sid);
        s.id = p.id + "/" + sid;
        s.composer = o.value("composer").toString().simplified().left(80);
        s.category = o.value("category").toString().simplified();
        if (!categories().contains(s.category)) s.category = QStringLiteral("Other");
        s.genre = o.value("genre").toString().simplified().left(40);
        s.difficulty = o.value("difficulty").toString().simplified();
        s.description = o.value("description").toString().simplified().left(400);
        s.license = o.value("license").toString().simplified().left(80);
        for (const QJsonValue& t : o.value("tags").toArray()) if (!t.toString().simplified().isEmpty()) s.tags << t.toString().simplified().left(30);
        s.added = QDate::fromString(o.value("added").toString(), Qt::ISODate);
        s.popularity = std::clamp(o.value("popularity").toInt(0), 0, 100);
        s.packId = p.id;
        s.packName = p.name;
        measure(s);
        sheets->push_back(s);
        ++p.sheets;
    }
    if (!p.sheets) return fail(p.problems.isEmpty() ? QStringLiteral("The pack has no sheets")
                                                    : QStringLiteral("None of the pack's sheets could be read — %1").arg(p.problems.first()));
    *pack = p;
    return true;
}

void SheetCatalog::reload() {
    m_sheets.clear();
    m_packs.clear();
    auto load = [this](const QJsonObject& root, bool builtin, const QString& path) {
        CatalogPack p;
        QVector<CatalogSheet> s;
        QString err;
        if (!parsePack(root, builtin, &p, &s, &err)) return;
        if (std::any_of(m_packs.begin(), m_packs.end(), [&](const CatalogPack& x) { return x.id == p.id; })) return;   // first one wins
        p.path = path;
        m_packs << p;
        m_sheets << s;
    };
    load(QJsonDocument::fromJson(builtinPackJson().toUtf8()).object(), true, {});
    const QDir dir(folder());
    for (const QString& f : dir.entryList({"*.json"}, QDir::Files, QDir::Name)) {
        QFile file(dir.filePath(f));
        if (file.open(QIODevice::ReadOnly)) load(QJsonDocument::fromJson(file.readAll()).object(), false, file.fileName());
    }
    emit changed();
}

const CatalogSheet* SheetCatalog::find(const QString& id) const {
    for (const auto& s : m_sheets) if (s.id == id) return &s;
    return nullptr;
}

bool SheetCatalog::isPopular(const CatalogSheet& s) const { return s.popularity >= 70; }

bool SheetCatalog::isRecent(const CatalogSheet& s) const {
    // Within two months of the newest addition, so there's always something "recent".
    QDate newest;
    for (const auto& x : m_sheets) if (x.added.isValid() && (!newest.isValid() || x.added > newest)) newest = x.added;
    return s.added.isValid() && newest.isValid() && s.added.daysTo(newest) <= 60;
}

QString SheetCatalog::importPack(const QString& path, QString* error) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QStringLiteral("Couldn't open %1").arg(QFileInfo(path).fileName()); return {}; }
    if (f.size() > 16 * 1024 * 1024) { if (error) *error = QStringLiteral("That file is too large for a library pack"); return {}; }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError) { if (error) *error = QStringLiteral("That file isn't valid JSON: %1").arg(pe.errorString()); return {}; }
    CatalogPack p;
    QVector<CatalogSheet> s;
    if (!parsePack(doc.object(), false, &p, &s, error)) return {};
    for (const auto& x : m_packs)
        if (x.id == p.id && x.builtin) { if (error) *error = QStringLiteral("“%1” is built into shhh").arg(x.name); return {}; }
    QDir().mkpath(folder());
    QSaveFile out(QDir(folder()).filePath(p.id + ".json"));
    if (!out.open(QIODevice::WriteOnly)) { if (error) *error = QStringLiteral("Couldn't save the pack"); return {}; }
    out.write(doc.toJson(QJsonDocument::Indented));
    if (!out.commit()) { if (error) *error = QStringLiteral("Couldn't save the pack"); return {}; }
    reload();
    return p.id;
}

bool SheetCatalog::removePack(const QString& packId) {
    for (const auto& p : m_packs) {
        if (p.id != packId || p.builtin) continue;
        if (!QFile::remove(p.path)) return false;
        reload();
        return true;
    }
    return false;
}

QString SheetCatalog::mySheetFor(const QString& catalogId) const {
    const CatalogSheet* s = find(catalogId);
    if (!s) return {};
    for (const auto& e : SheetStore::instance().all())
        if (e.text.trimmed() == s->notation && e.name.startsWith(s->title)) return e.id;
    return {};
}

QString SheetCatalog::addToMySheets(const QString& catalogId, QString* error) {
    const CatalogSheet* s = find(catalogId);
    if (!s) { if (error) *error = QStringLiteral("That sheet is no longer in the library"); return {}; }
    if (const QString existing = mySheetFor(catalogId); !existing.isEmpty()) return existing;
    const QString id = SheetStore::instance().create(SheetStore::instance().uniqueName(s->title), s->notation, error);
    if (id.isEmpty()) return {};
    SheetMeta meta;
    meta.name = SheetStore::instance().find(id)->name;
    meta.author = s->composer;
    meta.description = s->description;
    meta.tags = QStringList{s->category};
    if (!s->genre.isEmpty() && s->genre != s->category) meta.tags << s->genre;
    meta.tags << s->difficulty;
    SheetStore::instance().setMeta(id, meta);
    SheetStore::instance().markImported(id);
    return id;
}

// ------------------------------------------------------------ the built-in pack
// Public-domain and traditional pieces, arranged for the 61-key layout, and originals
// written for shhh. Short and recognisable, as starting points.
QString SheetCatalog::builtinPackJson() {
    return QStringLiteral(R"json({
 "format": "shhh-library", "version": 1, "id": "shhh-essentials", "name": "shhh Essentials", "author": "shhh",
 "description": "Public-domain classics, traditional tunes and originals written for shhh.",
 "sheets": [
  {"id": "ode-to-joy", "title": "Ode to Joy", "composer": "Ludwig van Beethoven", "category": "Classical", "genre": "Symphony",
   "added": "2026-10-02", "popularity": 95, "license": "Public domain", "tags": ["melody", "famous"],
   "description": "The main theme of the finale of the Ninth Symphony.",
   "notation": "u u i o | o i u y | t t y u | u - y y |\nu u i o | o i u y | t t y u | y - t t |\ny y u t | y u i u t | y u i u y | t y w - |\nu u i o | o i u y | t t y u | y - t t"},
  {"id": "fur-elise", "title": "Für Elise (opening)", "composer": "Ludwig van Beethoven", "category": "Classical", "genre": "Bagatelle",
   "added": "2026-10-02", "popularity": 98, "license": "Public domain", "tags": ["famous"],
   "description": "The opening of Bagatelle No. 25 in A minor.",
   "notation": "f D f D f a d s p | t u p a | u O a s |\nu f D f D f a d s p | t u p a | u s a p"},
  {"id": "minuet-in-g", "title": "Minuet in G", "composer": "Christian Petzold", "category": "Classical", "genre": "Baroque",
   "added": "2026-10-09", "popularity": 80, "license": "Public domain", "tags": ["baroque"],
   "description": "Long attributed to J. S. Bach, from the Notebook for Anna Magdalena Bach.",
   "notation": "d o p a s | d o o | f s d f G | h o o |\ns d s a p | a s a p o | I o p a o | p - - |\nd o p a s | d o o | f s d f G | h o o |\ns d s a p | a s a p o | p a p o I | o - -"},
  {"id": "canon-in-d", "title": "Canon in D", "composer": "Johann Pachelbel", "category": "Classical", "genre": "Baroque",
   "added": "2026-10-09", "popularity": 92, "license": "Public domain", "tags": ["wedding", "chords"],
   "description": "The descending melody over the famous eight-chord bass.",
   "notation": "[9G] [6f] [7d] [$S] | [5a] [2p] [5a] [6S] |\n[9d] S a p | o I o u | I o p a | s a p o |\n[9G] [6f] [7d] [$S] | [5a] [2p] [5a] [6S]"},
  {"id": "prelude-in-c", "title": "Prelude in C", "composer": "Johann Sebastian Bach", "category": "Classical", "genre": "Baroque",
   "added": "2026-10-16", "popularity": 72, "license": "Public domain", "tags": ["arpeggios"],
   "description": "The opening bars of BWV 846, from The Well-Tempered Clavier.",
   "notation": "t u o s f o s f | t u o s f o s f |\nt y p d g p d g | t y p d g p d g |\nr y o d g o d g | r y o d g o d g |\nt u o s f o s f | t u o s f o s f"},
  {"id": "turkish-march", "title": "Rondo alla Turca (opening)", "composer": "Wolfgang Amadeus Mozart", "category": "Classical", "genre": "Sonata",
   "added": "2026-10-16", "popularity": 82, "license": "Public domain", "tags": ["fast"],
   "description": "The theme of the last movement of the Piano Sonata No. 11.",
   "notation": "a p O p s - | d s a s f - | g f D f a p O p | a p O p [ps] - |\na p O p s - | d s a s f - | g f D f a p O p | [ua] - [up] -"},
  {"id": "eine-kleine", "title": "Eine kleine Nachtmusik", "composer": "Wolfgang Amadeus Mozart", "category": "Classical", "genre": "Serenade",
   "added": "2026-11-06", "popularity": 75, "license": "Public domain",
   "description": "The opening of the Serenade No. 13.",
   "notation": "o - y o - y | o y o a d - |\ns - p s - p | s p I p y - |\no a p o o I | I p I y I p | o I o - -"},
  {"id": "morning-mood", "title": "Morning Mood", "composer": "Edvard Grieg", "category": "Classical", "genre": "Suite",
   "added": "2026-11-06", "popularity": 62, "license": "Public domain",
   "description": "From the Peer Gynt Suite No. 1.",
   "notation": "o u y t y u | o u y t y u |\ny u o u o p | u p o u y t -"},
  {"id": "brahms-lullaby", "title": "Lullaby (Wiegenlied)", "composer": "Johannes Brahms", "category": "Classical", "genre": "Song",
   "added": "2026-11-20", "popularity": 65, "license": "Public domain", "tags": ["calm"],
   "notation": "u u o - | u u o - | u o s a p p o - |\ny u i y y u i - | y i a p o a s -"},
  {"id": "twinkle", "title": "Twinkle, Twinkle, Little Star", "composer": "Traditional", "category": "Other", "genre": "Children's song",
   "added": "2026-10-02", "popularity": 85, "license": "Traditional", "tags": ["first song"],
   "notation": "t t o o p p o - | i i u u y y t - |\no o i i u u y - | o o i i u u y - |\nt t o o p p o - | i i u u y y t -"},
  {"id": "mary-lamb", "title": "Mary Had a Little Lamb", "composer": "Traditional", "category": "Other", "genre": "Children's song",
   "added": "2026-10-02", "popularity": 60, "license": "Traditional",
   "notation": "u y t y u u u - | y y y - u o o - |\nu y t y u u u u | y y u y t - - -"},
  {"id": "frere-jacques", "title": "Frère Jacques", "composer": "Traditional", "category": "Other", "genre": "Round",
   "added": "2026-10-09", "popularity": 55, "license": "Traditional",
   "notation": "t y u t | t y u t | u i o - | u i o - |\no p o i u t | o p o i u t | t w t - | t w t -"},
  {"id": "happy-birthday", "title": "Happy Birthday to You", "composer": "Mildred & Patty Hill", "category": "Other", "genre": "Celebration",
   "added": "2026-11-13", "popularity": 90, "license": "Public domain",
   "notation": "o o p o s a - | o o p o d s - |\no o h f s a p - | g g f s d s -"},
  {"id": "jingle-bells", "title": "Jingle Bells", "composer": "James Lord Pierpont", "category": "Other", "genre": "Holiday",
   "added": "2026-11-27", "popularity": 88, "license": "Public domain", "tags": ["winter"],
   "notation": "u u u - | u u u - | u o t y | u - - - |\ni i i i | i u u u | u y y u | y - o - |\nu u u - | u u u - | u o t y | u - - - |\ni i i i | i u u u | o o i y | t - - -"},
  {"id": "amazing-grace", "title": "Amazing Grace", "composer": "Traditional (words: John Newton)", "category": "Other", "genre": "Hymn",
   "added": "2026-11-13", "popularity": 70, "license": "Public domain",
   "notation": "o | s - f s | f - d | s - p | o - o |\ns - f s | f - d | h - - | h - f |\nh - f h | f - s | o - p | s - p | o - o |\ns - f s | f - d | s - -"},
  {"id": "greensleeves", "title": "Greensleeves", "composer": "Traditional", "category": "Other", "genre": "Folk",
   "added": "2026-11-20", "popularity": 68, "license": "Traditional",
   "notation": "p | s - d f - g f | d - a o - p a | s - p p - O p | a - O u - p |\ns - d f - g f | d - a o - p a | s a p O I O | p - - p"},
  {"id": "pixel-meadow", "title": "Pixel Meadow", "composer": "shhh originals", "category": "Video Game Music", "genre": "Chiptune",
   "added": "2026-12-01", "popularity": 50, "license": "Original for shhh (free to use)", "tags": ["upbeat"],
   "notation": "t u o s o u | y i p d p i | u o s f s o | {tuo} s - - |\nt u o s o u | y i p d p i | o a d h d a | [ts] - - -"},
  {"id": "lantern-festival", "title": "Lantern Festival", "composer": "shhh originals", "category": "Video Game Music", "genre": "Adventure",
   "added": "2026-12-01", "popularity": 45, "license": "Original for shhh (free to use)",
   "notation": "p s d f d s | p o p s p o | u o p s - | {pas} d - - |\n[ep] s d f h f | d s a p o | p a s d s a | [ep] - - -"},
  {"id": "cherry-blossom-road", "title": "Cherry Blossom Road", "composer": "shhh originals", "category": "Anime", "genre": "Opening",
   "added": "2026-12-03", "popularity": 52, "license": "Original for shhh (free to use)",
   "notation": "y u o p o u | y u y t - | p s d s p o | u o p - - |\n[9y] u o p [6s] d | f d s p o | u y u o p | [tp] - - -"},
  {"id": "sunset-platform", "title": "Sunset Platform", "composer": "shhh originals", "category": "Anime", "genre": "Ending",
   "added": "2026-12-03", "popularity": 40, "license": "Original for shhh (free to use)", "tags": ["calm"],
   "notation": "o p s - s d s p | o u o - - |\no p s d f d s | p - - - |\no p s - s d s p | o u y - t"},
  {"id": "summer-lights", "title": "Summer Lights", "composer": "shhh originals", "category": "Pop", "genre": "Pop",
   "added": "2026-12-04", "popularity": 48, "license": "Original for shhh (free to use)", "tags": ["chords"],
   "notation": "[8u] u u y t | [5y] y y u o | [6p] p p o u | [4y] u y t - |\n[8u] u u y t | [5y] y y u o | [6p] s a p o | [5o] - - -"},
  {"id": "paper-planes", "title": "Paper Planes", "composer": "shhh originals", "category": "Pop", "genre": "Pop ballad",
   "added": "2026-12-04", "popularity": 42, "license": "Original for shhh (free to use)",
   "notation": "t t u o | p o u - | i i u y | t - - - |\nt t u o | p s p o | i u y y | t - - -"}
 ]
})json");
}
