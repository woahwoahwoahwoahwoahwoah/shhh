#include "SheetLibrary.h"
#include "LibrarySources.h"
#include "core/Notation.h"
#include "core/Paths.h"
#include "core/Pictures.h"
#include "core/SheetCatalog.h"
#include "core/SheetStore.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QImage>
#include <QImageReader>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QThread>
#include <QUrl>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>
#include <vector>

using SheetExtract::Format;

std::function<Http::Response(const Http::Request&)> SheetLibrary::fetch = [](const Http::Request& r) { return Http::get(r); };
int SheetLibrary::workers = 2;
int SheetLibrary::retryDelayMs = 1500;
QStringList SheetLibrary::boardList;

namespace {
constexpr quint32 kMagic = 0x53484c42;
constexpr qint32 kIndexVersion = 2;
constexpr int kBatch = 10;
constexpr int kMaxRecent = 60;
constexpr qint64 kMaxBoardBytes = 96LL * 1024 * 1024;

QString host() { return QStringLiteral("api.trello.com"); }

QString boardPath(const QString& id) {
    return QStringLiteral("/1/boards/%1?fields=name,desc,url,shortLink,closed,dateLastActivity&members=admins&member_fields=fullName,username"
                          "&lists=open&list_fields=name,pos&cards=visible&card_fields=name,desc,idList,dateLastActivity,shortLink,labels,pos"
                          "&card_attachments=true&card_attachment_fields=name,url,mimeType,isUpload,previews")
        .arg(id);
}

QString batchPath(const QStringList& ids) {
    QStringList urls;
    for (const QString& id : ids) urls << QString::fromLatin1(QUrl::toPercentEncoding(QStringLiteral("/boards/%1?fields=dateLastActivity").arg(id)));
    return QStringLiteral("/1/batch?urls=") + urls.join(QLatin1Char(','));
}

QDateTime parseTime(const QString& s) {
    QDateTime t = QDateTime::fromString(s, Qt::ISODateWithMs);
    if (!t.isValid()) t = QDateTime::fromString(s, Qt::ISODate);
    return t;
}

bool isImage(const QJsonObject& a) {
    const QString mime = a.value(QStringLiteral("mimeType")).toString();
    if (mime.startsWith(QLatin1String("image/"))) return true;
    static const QStringList ext = {QStringLiteral(".png"), QStringLiteral(".jpg"), QStringLiteral(".jpeg"), QStringLiteral(".gif"),
                                    QStringLiteral(".webp"), QStringLiteral(".bmp")};
    const QString name = a.value(QStringLiteral("name")).toString().toLower();
    const QString url = a.value(QStringLiteral("url")).toString().toLower();
    for (const QString& e : ext)
        if (a.value(QStringLiteral("isUpload")).toBool() && (name.endsWith(e) || url.endsWith(e))) return true;
    return false;
}

bool isMidiLink(const QString& url) {
    static const QRegularExpression re(QStringLiteral("\\.midi?(?:$|[?#])"), QRegularExpression::CaseInsensitiveOption);
    return re.match(url).hasMatch();
}

QString previewOf(const QJsonObject& a) {
    QString best;
    int bestGap = 1 << 30;
    for (const QJsonValue& v : a.value(QStringLiteral("previews")).toArray()) {
        const QJsonObject p = v.toObject();
        const int w = p.value(QStringLiteral("width")).toInt();
        const int gap = std::abs(w - 360);
        if (!p.value(QStringLiteral("url")).toString().isEmpty() && gap < bestGap) {
            bestGap = gap;
            best = p.value(QStringLiteral("url")).toString();
        }
    }
    return best;
}

QString excerptOf(const QString& prose) {
    QStringList kept;
    for (const QString& line : prose.split(QLatin1Char('\n'))) {
        bool transpose = false;
        const QString l = line.simplified();
        if (l.isEmpty()) continue;
        transpose = l.contains(QLatin1String("transpos"), Qt::CaseInsensitive) && l.size() < 40;
        if (!transpose) kept << l;
        if (kept.join(QLatin1Char(' ')).size() > 200) break;
    }
    QString e = kept.join(QStringLiteral(" · "));
    if (e.size() > 180) e = e.left(179) + QChar(0x2026);
    return e;
}

QByteArray haystackOf(const LibraryEntry& e, const QString& board, const QString& author, const QStringList& labels) {
    const QString title = SheetExtract::fold(e.title);
    QString rest = QStringList{e.list, board, author, e.excerpt, labels.join(QLatin1Char(' ')),
                               SheetExtract::categories().value(e.category), SheetExtract::transposeText(e.transpose)}
                       .join(QLatin1Char(' '));
    return (title + QLatin1Char('|') + SheetExtract::fold(rest)).toUtf8();
}

void sleepFor(const Http::Cancel& cancel, int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms && !cancel.cancelled()) std::this_thread::sleep_for(std::chrono::milliseconds(std::min<qint64>(50, ms - t.elapsed() + 1)));
}

qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }
}

QString LibrarySource::shownName() const {
    if (!name.isEmpty()) return name;
    if (kind == Kind::Trello) {
        QString slug = url.section(QLatin1Char('/'), 5, 5);
        slug.replace(QLatin1Char('-'), QLatin1Char(' '));
        return slug.isEmpty() ? id : slug;
    }
    return id;
}

struct SheetLibrary::BoardResult {
    enum Kind { Downloaded, Unchanged, Unavailable, Failed };
    QString id;
    Kind kind = Failed;
    LibrarySource::Status status = LibrarySource::Status::Failed;
    QString error;
    QDateTime activity;
    QDateTime checked;
    QString name, author, url;
    bool archived = false;
    int cards = 0;
    QVector<LibraryEntry> entries;
};

struct SheetLibrary::Job {
    Http::Cancel cancel;
    bool everything = false;
    bool first = false;
    QString dir;
    struct Board {
        QString id;
        QDateTime activity;
        bool cached = false;
    };
    QVector<Board> boards;
    std::atomic<qint64> pauseUntil{0};
    std::atomic<int>* requests = nullptr;
    std::atomic<bool> offline{false};
    QString offlineError;
    std::mutex mutex;
    QThread* thread = nullptr;
    Summary summary;
};

SheetLibrary& SheetLibrary::instance() {
    static SheetLibrary* lib = new SheetLibrary;
    return *lib;
}

SheetLibrary::SheetLibrary() {
    m_save.setSingleShot(true);
    m_save.setInterval(4000);
    connect(&m_save, &QTimer::timeout, this, &SheetLibrary::saveNow);
    m_changed.setSingleShot(true);
    m_changed.setInterval(250);
    connect(&m_changed, &QTimer::timeout, this, [this] {
        linkCopies();
        emit changed();
    });
    connect(&SheetCatalog::instance(), &SheetCatalog::changed, this, [this] {
        if (!m_loaded) return;
        addPacks();
        rebuildLookup();
        linkCopies();
        emit changed();
    });
    if (qApp) connect(qApp, &QCoreApplication::aboutToQuit, this, &SheetLibrary::shutdown);
}

SheetLibrary::~SheetLibrary() = default;

QString SheetLibrary::folder() const { return QDir(Paths::dataDir()).filePath(QStringLiteral("sheet-library")); }

bool SheetLibrary::autoRefresh() const { return Paths::settings().value(QStringLiteral("library/autoRefresh"), true).toBool(); }

void SheetLibrary::setAutoRefresh(bool on) { Paths::settings().setValue(QStringLiteral("library/autoRefresh"), on); }

void SheetLibrary::setSources() {
    m_sources.clear();
    QStringList urls = boardList.isEmpty() ? LibrarySources::trelloBoards() : boardList;
    urls += addedBoards();
    QSet<QString> seen;
    for (const QString& url : std::as_const(urls)) {
        LibrarySource s;
        s.kind = LibrarySource::Kind::Trello;
        s.url = url;
        s.id = LibrarySources::shortLinkOf(url);
        if (s.id.isEmpty() || seen.contains(s.id)) continue;
        seen.insert(s.id);
        m_sources << s;
    }
    m_sourceById.clear();
    for (int i = 0; i < m_sources.size(); ++i) m_sourceById.insert(m_sources[i].id, i);
}

void SheetLibrary::addPacks() {
    QVector<LibraryEntry> kept;
    kept.reserve(m_entries.size());
    for (const LibraryEntry& e : std::as_const(m_entries))
        if (e.source >= 0 && e.source < m_sources.size() && m_sources[e.source].kind == LibrarySource::Kind::Trello) kept << e;
    m_entries = kept;
    while (!m_sources.isEmpty() && m_sources.last().kind != LibrarySource::Kind::Trello) m_sources.removeLast();
    const auto& cat = SheetCatalog::instance();
    for (const CatalogPack& p : cat.packs()) {
        if (p.builtin) continue;
        LibrarySource s;
        s.kind = LibrarySource::Kind::Pack;
        s.id = QStringLiteral("pack:") + p.id;
        s.name = p.name;
        s.author = p.author;
        s.status = LibrarySource::Status::Available;
        s.cached = true;
        s.cards = p.sheets;
        const int index = int(m_sources.size());
        int order = 0;
        for (const CatalogSheet& c : cat.sheets()) {
            if (c.packId != p.id) continue;
            LibraryEntry e;
            e.id = QStringLiteral("pack/") + c.id;
            e.title = c.title;
            e.list = c.genre;
            e.excerpt = c.description;
            e.source = index;
            e.order = order++;
            e.updated = c.added.isValid() ? c.added.startOfDay().toMSecsSinceEpoch() : 0;
            e.fingerprint = SheetExtract::fingerprint(c.notation, SheetExtract::kNoTranspose);
            e.content = SheetExtract::hash(c.notation);
            e.titleKey = SheetExtract::titleKey(c.title);
            e.notes = c.keys;
            e.format = Format::Text;
            static const QHash<QString, int> known = {{QStringLiteral("Classical"), 0}, {QStringLiteral("Anime"), 1},
                                                      {QStringLiteral("Video Game Music"), 2}, {QStringLiteral("Pop"), 4}};
            int category = known.value(c.category, -1);
            if (category < 0) {
                category = SheetExtract::categorize(c.title, c.genre, c.tags, QString(), c.composer + QLatin1Char(' ') + c.description);
                if (category == SheetExtract::uncategorized()) category = 6;
            }
            e.category = quint8(category);
            e.haystack = haystackOf(e, p.name, c.composer, c.tags);
            kept << e;
        }
        s.sheets = s.playable = order;
        m_sources << s;
    }
    m_entries = kept;
    m_sourceById.clear();
    for (int i = 0; i < m_sources.size(); ++i) m_sourceById.insert(m_sources[i].id, i);
}

struct SheetLibrary::IndexData {
    bool ok = false;
    bool migrated = false;
    QVector<LibrarySource> sources;
    QVector<LibraryEntry> entries;
    Summary summary;
};

struct SheetLibrary::Loader {
    QThread* thread = nullptr;
    IndexData data;
    bool applied = false;
    std::vector<std::function<void()>> done;
};

void SheetLibrary::load() {
    if (m_loaded) return;
    if (m_loader) {
        const auto l = m_loader;
        l->thread->wait();
        completeLoad(l);
        return;
    }
    setSources();
    readLists();
    applyIndex(readIndexFile(folder(), m_sources, m_sourceById));
}

void SheetLibrary::forget() {
    if (m_loader) {
        m_loader->thread->wait();
        m_loader->applied = true;
        m_loader->thread->deleteLater();
        m_loader.reset();
    }
    cancel();
    waitIdle(15000);
    m_save.stop();
    m_changed.stop();
    m_sources.clear();
    m_entries.clear();
    m_byId.clear();
    m_sourceById.clear();
    m_favorites.clear();
    m_recent.clear();
    m_mine.clear();
    m_summary = Summary{};
    m_progress = Progress{};
    m_cachedBoardId.clear();
    m_cachedBoard = QJsonObject();
    m_requests = 0;
    m_loaded = false;
}

SheetLibrary::IndexData SheetLibrary::readIndexFile(const QString& dir, QVector<LibrarySource> sources, const QHash<QString, int>& byId) {
    IndexData d;
    QFile f(QDir(dir).filePath(QStringLiteral("index.bin")));
    if (!f.open(QIODevice::ReadOnly)) return d;
    QDataStream in(&f);
    in.setVersion(QDataStream::Qt_6_5);
    quint32 magic = 0;
    qint32 version = 0;
    in >> magic >> version;
    if (magic != kMagic || (version != 1 && version != kIndexVersion)) return d;
    qint32 sourceCount = 0;
    in >> sourceCount;
    QVector<int> remap(std::max(0, sourceCount), -1);
    for (int i = 0; i < sourceCount && in.status() == QDataStream::Ok; ++i) {
        LibrarySource s;
        quint8 kind = 0, status = 0;
        in >> s.id >> kind >> s.url >> s.name >> s.author >> status >> s.error >> s.activity >> s.fetched >> s.checked >> s.cards >> s.sheets >>
            s.playable >> s.archived >> s.cached;
        s.kind = LibrarySource::Kind(kind);
        s.status = LibrarySource::Status(status);
        const int at = byId.value(s.id, -1);
        if (at < 0 || s.kind != LibrarySource::Kind::Trello) continue;
        s.url = sources[at].url;
        sources[at] = s;
        remap[i] = at;
    }
    qint32 entryCount = 0;
    in >> entryCount;
    QVector<LibraryEntry> entries;
    entries.reserve(std::max(0, entryCount));
    for (int i = 0; i < entryCount && in.status() == QDataStream::Ok; ++i) {
        LibraryEntry e;
        qint32 source = -1;
        quint8 format = 0;
        in >> e.id >> e.title >> e.list >> e.excerpt >> e.haystack >> source >> e.order >> e.updated >> e.fingerprint >> e.content >> e.titleKey >>
            e.notes >> e.transpose >> e.category >> format >> e.image;
        if (version >= 2) in >> e.midi;
        e.format = Format(format);
        if (source < 0 || source >= remap.size() || remap[source] < 0) continue;
        e.source = remap[source];
        entries << e;
    }
    qint64 at = 0;
    Summary& sum = d.summary;
    in >> at >> sum.checked >> sum.downloaded >> sum.added >> sum.changed >> sum.removed >> sum.unavailable >> sum.failed >> sum.offline >> sum.cancelled >>
        sum.error;
    if (in.status() != QDataStream::Ok) return IndexData{};
    if (at > 0) sum.at = QDateTime::fromMSecsSinceEpoch(at);
    if (version == 1) {
        QHash<int, QSet<QString>> wanted;
        for (const LibraryEntry& e : std::as_const(entries))
            if (e.format == Format::Image || e.format == Format::Info) wanted[e.source].insert(e.id.section(QLatin1Char('/'), 1));
        QSet<QString> withMidi;
        for (auto it = wanted.cbegin(); it != wanted.cend(); ++it) {
            const QString boardId = sources[it.key()].id;
            QFile bf(QDir(dir).filePath(QStringLiteral("boards/%1.bin").arg(boardId)));
            if (!bf.open(QIODevice::ReadOnly)) continue;
            const QJsonObject board = QJsonDocument::fromJson(qUncompress(bf.readAll())).object();
            for (const QJsonValue& v : board.value(QStringLiteral("cards")).toArray()) {
                const QJsonObject card = v.toObject();
                const QString cardId = card.value(QStringLiteral("id")).toString();
                if (!it.value().contains(cardId)) continue;
                bool midi = false;
                for (const QJsonValue& l : card.value(QStringLiteral("links")).toArray()) midi |= isMidiLink(l.toString());
                for (const QString& l : SheetExtract::extract(card.value(QStringLiteral("desc")).toString()).links) midi |= isMidiLink(l);
                if (midi) withMidi.insert(boardId + QLatin1Char('/') + cardId);
            }
        }
        for (LibraryEntry& e : entries) e.midi = withMidi.contains(e.id);
        d.migrated = true;
    }
    entries.removeIf([](const LibraryEntry& e) { return e.format == Format::Image && !e.midi; });
    d.ok = true;
    d.sources = sources;
    d.entries = entries;
    return d;
}

void SheetLibrary::applyIndex(const IndexData& d) {
    if (d.ok) {
        m_sources = d.sources;
        m_entries = d.entries;
        m_summary = d.summary;
        if (d.migrated) saveSoon();
    }
    addPacks();
    rebuildLookup();
    linkCopies();
    m_loaded = true;
    emit changed();
}

void SheetLibrary::loadAsync(std::function<void()> done) {
    if (m_loaded) {
        if (done) done();
        return;
    }
    if (!m_loader) {
        setSources();
        readLists();
        auto l = std::make_shared<Loader>();
        m_loader = l;
        const QString dir = folder();
        const QVector<LibrarySource> sources = m_sources;
        const QHash<QString, int> byId = m_sourceById;
        l->thread = QThread::create([l, dir, sources, byId] { l->data = readIndexFile(dir, sources, byId); });
        connect(l->thread, &QThread::finished, this, [this, l] { completeLoad(l); });
        l->thread->start(QThread::LowPriority);
    }
    if (done) m_loader->done.push_back(std::move(done));
}

void SheetLibrary::completeLoad(const std::shared_ptr<Loader>& l) {
    if (l->applied) return;
    l->applied = true;
    if (m_loader == l) m_loader.reset();
    l->thread->deleteLater();
    applyIndex(l->data);
    const auto done = l->done;
    l->done.clear();
    for (const auto& f : done) f();
}



void SheetLibrary::saveSoon() { m_save.start(); }

void SheetLibrary::saveNow() {
    m_save.stop();
    if (!m_loaded) return;
    QDir().mkpath(folder());
    QSaveFile f(QDir(folder()).filePath(QStringLiteral("index.bin")));
    if (!f.open(QIODevice::WriteOnly)) return;
    QDataStream out(&f);
    out.setVersion(QDataStream::Qt_6_5);
    out << kMagic << kIndexVersion;
    QVector<int> remap(m_sources.size(), -1);
    qint32 n = 0;
    for (int i = 0; i < m_sources.size(); ++i)
        if (m_sources[i].kind == LibrarySource::Kind::Trello) remap[i] = n++;
    out << n;
    for (const LibrarySource& s : std::as_const(m_sources)) {
        if (s.kind != LibrarySource::Kind::Trello) continue;
        out << s.id << quint8(s.kind) << s.url << s.name << s.author << quint8(s.status) << s.error << s.activity << s.fetched << s.checked << s.cards
            << s.sheets << s.playable << s.archived << s.cached;
    }
    qint32 count = 0;
    for (const LibraryEntry& e : std::as_const(m_entries)) count += remap.value(e.source, -1) >= 0;
    out << count;
    for (const LibraryEntry& e : std::as_const(m_entries)) {
        const qint32 source = remap.value(e.source, -1);
        if (source < 0) continue;
        out << e.id << e.title << e.list << e.excerpt << e.haystack << source << e.order << e.updated << e.fingerprint << e.content << e.titleKey
            << e.notes << e.transpose << e.category << quint8(e.format) << e.image << e.midi;
    }
    out << (m_summary.at.isValid() ? m_summary.at.toMSecsSinceEpoch() : qint64(0)) << m_summary.checked << m_summary.downloaded << m_summary.added
        << m_summary.changed << m_summary.removed << m_summary.unavailable << m_summary.failed << m_summary.offline << m_summary.cancelled
        << m_summary.error;
    if (out.status() == QDataStream::Ok) f.commit();
    else f.cancelWriting();
}

void SheetLibrary::readLists() {
    m_favorites.clear();
    m_recent.clear();
    m_mine.clear();
    QFile f(QDir(folder()).filePath(QStringLiteral("yours.json")));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    for (const QJsonValue& v : o.value(QStringLiteral("favorites")).toArray())
        if (!v.toString().isEmpty() && !m_favorites.contains(v.toString())) m_favorites << v.toString();
    for (const QJsonValue& v : o.value(QStringLiteral("recent")).toArray()) {
        const QJsonObject r = v.toObject();
        if (!r.value(QStringLiteral("id")).toString().isEmpty())
            m_recent << qMakePair(r.value(QStringLiteral("id")).toString(), qint64(r.value(QStringLiteral("at")).toDouble()));
    }
    const QJsonObject mine = o.value(QStringLiteral("mine")).toObject();
    for (auto it = mine.begin(); it != mine.end(); ++it) {
        const QJsonObject m = it.value().toObject();
        m_mine.insert(it.key(), qMakePair(m.value(QStringLiteral("sheet")).toString(), m.value(QStringLiteral("content")).toString().toULongLong(nullptr, 16)));
    }
}

void SheetLibrary::writeLists() {
    QDir().mkpath(folder());
    QJsonObject o;
    QJsonArray fav;
    for (const QString& id : std::as_const(m_favorites)) fav << id;
    o.insert(QStringLiteral("favorites"), fav);
    QJsonArray recent;
    for (const auto& r : std::as_const(m_recent)) recent << QJsonObject{{QStringLiteral("id"), r.first}, {QStringLiteral("at"), double(r.second)}};
    o.insert(QStringLiteral("recent"), recent);
    QJsonObject mine;
    for (auto it = m_mine.begin(); it != m_mine.end(); ++it)
        mine.insert(it.key(), QJsonObject{{QStringLiteral("sheet"), it.value().first}, {QStringLiteral("content"), QString::number(it.value().second, 16)}});
    o.insert(QStringLiteral("mine"), mine);
    QSaveFile f(QDir(folder()).filePath(QStringLiteral("yours.json")));
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

void SheetLibrary::rebuildLookup() {
    m_byId.clear();
    m_byId.reserve(m_entries.size());
    for (int i = 0; i < m_entries.size(); ++i) m_byId.insert(m_entries[i].id, i);
}

void SheetLibrary::linkCopies() {
    QHash<quint64, int> best;
    best.reserve(m_entries.size() / 4);
    auto before = [&](int a, int b) {
        const LibraryEntry &x = m_entries[a], &y = m_entries[b];
        return x.source != y.source ? x.source < y.source : x.order < y.order;
    };
    for (int i = 0; i < m_entries.size(); ++i) {
        LibraryEntry& e = m_entries[i];
        e.primary = -1;
        e.copies = 0;
        if (!e.fingerprint || e.format != Format::Text) continue;
        auto it = best.find(e.fingerprint);
        if (it == best.end()) best.insert(e.fingerprint, i);
        else if (before(i, it.value())) it.value() = i;
    }
    for (int i = 0; i < m_entries.size(); ++i) {
        LibraryEntry& e = m_entries[i];
        if (!e.fingerprint || e.format != Format::Text) continue;
        const int p = best.value(e.fingerprint, i);
        if (p != i) {
            e.primary = p;
            ++m_entries[p].copies;
        }
    }
}

void SheetLibrary::changedSoon() { m_changed.start(); }

int SheetLibrary::sourceIndex(const QString& id) const { return m_sourceById.value(id, -1); }

int SheetLibrary::indexOf(const QString& id) const { return m_byId.value(id, -1); }

const LibraryEntry* SheetLibrary::find(const QString& id) const {
    const int i = indexOf(id);
    return i >= 0 ? &m_entries[i] : nullptr;
}

const LibrarySource* SheetLibrary::sourceOf(const LibraryEntry& e) const {
    return e.source >= 0 && e.source < m_sources.size() ? &m_sources[e.source] : nullptr;
}

int SheetLibrary::shownCount() const {
    int n = 0;
    for (const LibraryEntry& e : m_entries) n += e.primary < 0;
    return n;
}

int SheetLibrary::duplicateCount() const { return int(m_entries.size()) - shownCount(); }

namespace {
struct Ranked {
    int index;
    int score;
};

int scoreOf(const QByteArray& hay, const QList<QByteArray>& tokens, const QList<QByteArray>& starts, const QByteArray& joined, bool* all) {
    qsizetype bar = hay.indexOf('|');
    if (bar < 0) bar = hay.size();
    int score = 0;
    for (int i = 0; i < tokens.size(); ++i) {
        const qsizetype at = hay.indexOf(tokens[i]);
        if (at < 0) {
            *all = false;
            return 0;
        }
        if (at >= bar) {
            score += hay.indexOf(starts[i], bar) >= 0 ? 6 : 4;
            continue;
        }
        const qsizetype word = hay.indexOf(starts[i]);
        if (word == 0) score += 40;
        else if (word >= 0 && word < bar) score += 30;
        else score += 18;
    }
    if (bar == joined.size() && hay.startsWith(joined)) score += 60;
    *all = true;
    return score;
}
}

QVector<int> SheetLibrary::query(const Query& q) const {
    QList<QByteArray> tokens, starts;
    QByteArray joined = " ";
    for (const QString& t : SheetExtract::fold(q.text).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        tokens << t.toUtf8();
        starts << ' ' + t.toUtf8();
        joined += t.toUtf8() + ' ';
    }
    QHash<QString, int> rank;
    if (q.view == View::Favorites)
        for (int i = 0; i < m_favorites.size(); ++i) rank.insert(m_favorites[i], i);
    if (q.view == View::Recent)
        for (int i = 0; i < m_recent.size(); ++i)
            if (!rank.contains(m_recent[i].first)) rank.insert(m_recent[i].first, i);
    const bool hideCopies = !q.copies && q.view == View::All && q.source < 0;
    QVector<Ranked> out;
    for (int i = 0; i < m_entries.size(); ++i) {
        const LibraryEntry& e = m_entries[i];
        if (hideCopies && e.primary >= 0) continue;
        if (q.category >= 0 && e.category != q.category) continue;
        if (q.format >= 0 && int(e.format) != q.format) continue;
        if (q.format == Query::kNoSheet && (e.format == Format::Text || e.format == Format::Problem)) continue;
        if (q.source >= 0 && e.source != q.source) continue;
        if ((q.view == View::Favorites || q.view == View::Recent) && !rank.contains(e.id)) continue;
        if (q.view == View::Mine && mySheetFor(e.id).isEmpty()) continue;
        int score = 0;
        if (!tokens.isEmpty()) {
            bool all = false;
            score = scoreOf(e.haystack, tokens, starts, joined, &all);
            if (!all) continue;
        }
        out.push_back({i, score});
    }
    auto formatRank = [](Format f) { return f == Format::Text ? 0 : f == Format::Image ? 1 : f == Format::Problem ? 2 : 3; };
    auto bySource = [this](const Ranked& a, const Ranked& b) {
        const LibraryEntry &x = m_entries[a.index], &y = m_entries[b.index];
        return x.source != y.source ? x.source < y.source : x.order < y.order;
    };
    auto byTitle = [this](const Ranked& a, const Ranked& b) {
        const int c = m_entries[a.index].title.compare(m_entries[b.index].title, Qt::CaseInsensitive);
        return c != 0 ? c < 0 : a.index < b.index;
    };
    switch (q.sort) {
    case Sort::Title:
        std::sort(out.begin(), out.end(), byTitle);
        break;
    case Sort::Newest:
        std::sort(out.begin(), out.end(), [this](const Ranked& a, const Ranked& b) {
            const qint64 x = m_entries[a.index].updated, y = m_entries[b.index].updated;
            return x != y ? x > y : a.index < b.index;
        });
        break;
    case Sort::Source:
        std::sort(out.begin(), out.end(), bySource);
        break;
    case Sort::Notes:
        std::sort(out.begin(), out.end(), [this](const Ranked& a, const Ranked& b) {
            const int x = m_entries[a.index].notes, y = m_entries[b.index].notes;
            return x != y ? x > y : a.index < b.index;
        });
        break;
    case Sort::Relevance:
        if (q.view == View::Favorites || q.view == View::Recent) {
            std::sort(out.begin(), out.end(), [&](const Ranked& a, const Ranked& b) {
                if (a.score != b.score) return a.score > b.score;
                return rank.value(m_entries[a.index].id) < rank.value(m_entries[b.index].id);
            });
        } else if (!tokens.isEmpty()) {
            std::sort(out.begin(), out.end(), [&](const Ranked& a, const Ranked& b) {
                if (a.score != b.score) return a.score > b.score;
                const int fa = formatRank(m_entries[a.index].format), fb = formatRank(m_entries[b.index].format);
                if (fa != fb) return fa < fb;
                if (m_entries[a.index].copies != m_entries[b.index].copies) return m_entries[a.index].copies > m_entries[b.index].copies;
                return byTitle(a, b);
            });
        } else if (q.source >= 0) {
            std::sort(out.begin(), out.end(), bySource);
        } else {
            std::sort(out.begin(), out.end(), [&](const Ranked& a, const Ranked& b) {
                const int fa = formatRank(m_entries[a.index].format), fb = formatRank(m_entries[b.index].format);
                if (fa != fb) return fa < fb;
                const int ca = m_entries[a.index].copies, cb = m_entries[b.index].copies;
                if (ca != cb) return ca > cb;
                const qint64 x = m_entries[a.index].updated, y = m_entries[b.index].updated;
                return x != y ? x > y : a.index < b.index;
            });
        }
        break;
    }
    QVector<int> ids;
    ids.reserve(out.size());
    for (const Ranked& r : out) ids << r.index;
    return ids;
}

QVector<int> SheetLibrary::categoryCounts(const Query& q) const {
    Query all = q;
    all.category = -1;
    all.sort = Sort::Source;
    QVector<int> counts(SheetExtract::categories().size(), 0);
    for (int i : query(all)) ++counts[m_entries[i].category];
    return counts;
}

LibraryContent SheetLibrary::content(const QString& id) const {
    LibraryContent c;
    c.id = id;
    const LibraryEntry* e = find(id);
    if (!e) {
        c.error = QStringLiteral("This sheet is no longer in the Sheet Library");
        return c;
    }
    const LibrarySource* src = sourceOf(*e);
    c.title = e->title;
    c.list = e->list;
    c.board = src ? src->shownName() : QString();
    c.author = src ? src->author : QString();
    if (src && src->kind != LibrarySource::Kind::Trello) {
        const CatalogSheet* s = SheetCatalog::instance().find(id.mid(5));
        if (!s) {
            c.error = QStringLiteral("This sheet is no longer in its pack");
            return c;
        }
        c.fromPack = true;
        c.author = s->composer;
        c.description = s->description;
        c.extracted.sheet = s->notation;
        c.extracted.prose = s->description;
        c.extracted.notes = s->keys;
        c.extracted.notationLines = int(s->notation.count(QLatin1Char('\n'))) + 1;
        c.labels = s->tags;
        c.format = Format::Text;
        c.ok = true;
        return c;
    }
    const QString boardId = src ? src->id : QString();
    if (m_cachedBoardId != boardId) {
        QFile f(QDir(folder()).filePath(QStringLiteral("boards/%1.bin").arg(boardId)));
        if (!f.open(QIODevice::ReadOnly)) {
            c.error = QStringLiteral("The saved copy of “%1” is missing — refresh the Sheet Library to get it again").arg(c.board);
            return c;
        }
        m_cachedBoard = QJsonDocument::fromJson(qUncompress(f.readAll())).object();
        m_cachedBoardId = m_cachedBoard.isEmpty() ? QString() : boardId;
        if (m_cachedBoard.isEmpty()) {
            c.error = QStringLiteral("The saved copy of “%1” is damaged — refresh the Sheet Library to get it again").arg(c.board);
            return c;
        }
    }
    const QJsonObject& board = m_cachedBoard;
    const QString card = id.section(QLatin1Char('/'), 1);
    c.boardUrl = board.value(QStringLiteral("url")).toString();
    for (const QJsonValue& v : board.value(QStringLiteral("cards")).toArray()) {
        const QJsonObject o = v.toObject();
        if (o.value(QStringLiteral("id")).toString() != card) continue;
        c.description = o.value(QStringLiteral("desc")).toString();
        c.cardUrl = QStringLiteral("https://trello.com/c/") + card;
        for (const QJsonValue& l : o.value(QStringLiteral("labels")).toArray()) c.labels << l.toString();
        for (const QJsonValue& im : o.value(QStringLiteral("images")).toArray()) {
            const QJsonObject i = im.toObject();
            c.images.push_back({i.value(QStringLiteral("name")).toString(), i.value(QStringLiteral("url")).toString(),
                                i.value(QStringLiteral("preview")).toString()});
        }
        c.extracted = SheetExtract::extract(c.description);
        for (const QJsonValue& l : o.value(QStringLiteral("links")).toArray())
            if (!c.extracted.links.contains(l.toString())) c.extracted.links << l.toString();
        for (const QString& u : std::as_const(c.extracted.images))
            if (std::none_of(c.images.begin(), c.images.end(), [&](const LibraryImage& i) { return i.url == u; })) c.images.push_back({QString(), u, QString()});
        c.format = SheetExtract::formatOf(c.extracted, !c.images.isEmpty());
        for (const QString& l : std::as_const(c.extracted.links))
            if (isMidiLink(l) && !c.midi.contains(l)) c.midi << l;
        c.ok = true;
        return c;
    }
    c.error = QStringLiteral("This card isn't in the saved copy of “%1” — refresh the Sheet Library").arg(c.board);
    return c;
}

QVector<int> SheetLibrary::copiesOf(const QString& id) const {
    QVector<int> out;
    const LibraryEntry* e = find(id);
    if (!e || !e->fingerprint || e->format != Format::Text) return out;
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].fingerprint == e->fingerprint && m_entries[i].format == Format::Text) out << i;
    std::sort(out.begin(), out.end(), [this](int a, int b) {
        const LibraryEntry &x = m_entries[a], &y = m_entries[b];
        return x.source != y.source ? x.source < y.source : x.order < y.order;
    });
    return out;
}

QVector<int> SheetLibrary::versionsOf(const QString& id) const {
    QVector<int> out;
    const LibraryEntry* e = find(id);
    if (!e || !e->titleKey) return out;
    for (int i = 0; i < m_entries.size() && out.size() < 24; ++i) {
        const LibraryEntry& x = m_entries[i];
        if (x.titleKey != e->titleKey || x.id == e->id || x.primary >= 0) continue;
        if (e->fingerprint && x.fingerprint == e->fingerprint) continue;
        out << i;
    }
    return out;
}

bool SheetLibrary::isFavorite(const QString& id) const { return m_favorites.contains(id); }

void SheetLibrary::setFavorite(const QString& id, bool on) {
    if (on == isFavorite(id)) return;
    if (on) m_favorites.prepend(id);
    else m_favorites.removeAll(id);
    writeLists();
    emit favoritesChanged();
}

QStringList SheetLibrary::recent() const {
    QStringList out;
    for (const auto& r : m_recent) out << r.first;
    return out;
}

void SheetLibrary::noteLoaded(const QString& id) {
    for (int i = int(m_recent.size()) - 1; i >= 0; --i)
        if (m_recent[i].first == id) m_recent.removeAt(i);
    m_recent.prepend(qMakePair(id, nowMs()));
    while (m_recent.size() > kMaxRecent) m_recent.removeLast();
    writeLists();
    emit favoritesChanged();
}

QString SheetLibrary::mySheetFor(const QString& id) const {
    const auto it = m_mine.find(id);
    if (it != m_mine.end() && SheetStore::instance().find(it.value().first)) return it.value().first;
    if (id.startsWith(QLatin1String("pack/"))) return SheetCatalog::instance().mySheetFor(id.mid(5));
    return {};
}

QString SheetLibrary::addToMySheets(const QString& id, QString* error) {
    auto fail = [&](const QString& m) {
        if (error) *error = m;
        return QString();
    };
    const LibraryContent c = content(id);
    if (!c.ok) return fail(c.error);
    if (c.format != Format::Text && c.format != Format::Problem)
        return fail(c.format == Format::Image ? QStringLiteral("“%1” is a picture of a sheet, not one shhh can play — open the image, or read it with the PDF Transcriber").arg(c.title)
                                              : QStringLiteral("“%1” has no sheet in it to add").arg(c.title));
    const quint64 now = SheetExtract::hash(c.extracted.sheet);
    const auto it = m_mine.find(id);
    if (it != m_mine.end() && it.value().second == now && SheetStore::instance().find(it.value().first)) return it.value().first;
    QString sheet;
    if (c.fromPack) {
        sheet = SheetCatalog::instance().addToMySheets(id.mid(5), error);
        if (sheet.isEmpty()) return {};
    } else {
        auto& store = SheetStore::instance();
        sheet = store.create(store.uniqueName(c.title.isEmpty() ? QStringLiteral("Sheet from Trello") : c.title), c.extracted.sheet, error);
        if (sheet.isEmpty()) return {};
        SheetMeta meta;
        meta.name = store.find(sheet)->name;
        meta.author = c.author;
        QStringList about;
        about << QStringLiteral("From “%1” on Trello%2: %3").arg(c.board, c.list.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(c.list), c.cardUrl);
        if (const QString t = SheetExtract::transposeText(c.extracted.transpose); !t.isEmpty())
            about << t + QStringLiteral(" — set your game's transpose to this; the keys are as written.");
        if (c.extracted.parentheses) about << QStringLiteral("Chords were written in ( ) on Trello and are in [ ] here.");
        if (!c.extracted.prose.isEmpty()) about << QString() << c.extracted.prose;
        meta.description = about.join(QLatin1Char('\n'));
        const LibraryEntry* e = find(id);
        meta.tags = {QStringLiteral("Sheet Library"), c.board.left(32)};
        if (e && e->category != SheetExtract::uncategorized()) meta.tags << SheetExtract::categories().value(e->category);
        store.setMeta(sheet, meta);
        store.markImported(sheet);
    }
    m_mine.insert(id, qMakePair(sheet, now));
    writeLists();
    emit favoritesChanged();
    return sheet;
}

QString SheetLibrary::cachedImage(const QString& url) const {
    const QDir dir(QDir(folder()).filePath(QStringLiteral("images")));
    const QString base = QString::number(SheetExtract::hash(url), 16);
    for (const QString& ext : {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("gif"), QStringLiteral("webp"), QStringLiteral("bmp")})
        if (QFile::exists(dir.filePath(base + QLatin1Char('.') + ext))) return dir.filePath(base + QLatin1Char('.') + ext);
    return {};
}

void SheetLibrary::fetchImage(const QString& url, QObject* context, std::function<void(const QString& path, const QString& error)> done) {
    const QString cached = cachedImage(url);
    QPointer<QObject> guard(context);
    if (!cached.isEmpty()) {
        QMetaObject::invokeMethod(context, [done, cached] { done(cached, QString()); }, Qt::QueuedConnection);
        return;
    }
    QString host, path;
    if (!Http::splitUrl(url, &host, &path)) {
        QMetaObject::invokeMethod(context, [done] { done(QString(), QStringLiteral("shhh only opens secure (https) image links — open it in your browser instead")); },
                                  Qt::QueuedConnection);
        return;
    }
    const QString dir = QDir(folder()).filePath(QStringLiteral("images"));
    const QString base = QString::number(SheetExtract::hash(url), 16);
    QThread* thread = QThread::create([guard, done, host, path, dir, base] {
        Http::Request req;
        req.host = host;
        req.pathAndQuery = path;
        req.maxBytes = 24LL * 1024 * 1024;
        req.timeoutMs = 30000;
        const Http::Response r = SheetLibrary::fetch(req);
        QString saved, error;
        if (r.status == 200 && !r.truncated && !r.body.isEmpty()) {
            QBuffer buffer;
            buffer.setData(r.body);
            QImageReader reader(&buffer);
            const QByteArray format = reader.format().toLower();
            QImage image = reader.read();
            QString decodeError;
            bool viaWindows = false;
            if (image.isNull() && r.body.size() > 12 && r.body.startsWith("RIFF") && r.body.mid(8, 4) == "WEBP") {
                QDir().mkpath(dir);
                const QString temp = QDir(dir).filePath(base + QStringLiteral(".download"));
                QFile f(temp);
                if (f.open(QIODevice::WriteOnly) && f.write(r.body) == r.body.size()) {
                    f.close();
                    image = Pictures::readWithWindows(temp, &decodeError);
                    viaWindows = !image.isNull();
                }
                f.close();
                QFile::remove(temp);
            }
            if (image.isNull()) {
                error = decodeError.isEmpty() ? QStringLiteral("That link isn't a picture shhh can show") : decodeError;
            } else {
                QDir().mkpath(dir);
                const QString ext = QString::fromLatin1(format == "jpeg" ? QByteArray("jpg") : format);
                const bool keep = !viaWindows && QStringList{QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("gif"), QStringLiteral("webp"),
                                                             QStringLiteral("bmp")}
                                                     .contains(ext);
                const QString target = QDir(dir).filePath(base + QLatin1Char('.') + (keep ? ext : QStringLiteral("png")));
                QSaveFile f(target);
                const bool ok = keep ? f.open(QIODevice::WriteOnly) && f.write(r.body) == r.body.size() && f.commit() : image.save(target, "PNG");
                if (ok) saved = target;
                else error = QStringLiteral("The picture couldn't be saved on this PC");
            }
        } else if (r.truncated) {
            error = QStringLiteral("The picture is larger than 24 MB");
        } else if (r.status == 401 || r.status == 403 || r.status == 404) {
            error = QStringLiteral("The picture isn't there any more (error %1)").arg(r.status);
        } else {
            error = r.status ? QStringLiteral("The picture couldn't be downloaded (error %1)").arg(r.status) : r.error;
        }
        QMetaObject::invokeMethod(&SheetLibrary::instance(), [guard, done, saved, error] {
            if (guard) done(saved, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

void SheetLibrary::fetchMidi(const QString& url, QObject* context, std::function<void(const QString& path, const QString& error)> done) {
    QPointer<QObject> guard(context);
    const QString dir = QDir(folder()).filePath(QStringLiteral("midi"));
    const QString target = QDir(dir).filePath(QString::number(SheetExtract::hash(url), 16) + QStringLiteral(".mid"));
    if (QFileInfo(target).size() > 14) {
        QMetaObject::invokeMethod(context, [done, target] { done(target, QString()); }, Qt::QueuedConnection);
        return;
    }
    QString host, path;
    if (!Http::splitUrl(url, &host, &path)) {
        QMetaObject::invokeMethod(context, [done] { done(QString(), QStringLiteral("shhh only downloads from secure (https) links — open the card in your browser instead")); },
                                  Qt::QueuedConnection);
        return;
    }
    QThread* thread = QThread::create([guard, done, host, path, dir, target] {
        Http::Request req;
        req.host = host;
        req.pathAndQuery = path;
        req.maxBytes = 8LL * 1024 * 1024;
        req.timeoutMs = 30000;
        const Http::Response r = SheetLibrary::fetch(req);
        QString saved, error;
        if (r.status == 200 && !r.truncated && r.body.startsWith("MThd")) {
            QDir().mkpath(dir);
            QSaveFile f(target);
            if (f.open(QIODevice::WriteOnly) && f.write(r.body) == r.body.size() && f.commit()) saved = target;
            else error = QStringLiteral("The MIDI file couldn't be saved on this PC");
        } else if (r.status == 200 && !r.truncated) {
            error = QStringLiteral("That attachment isn't a MIDI file shhh can read");
        } else if (r.truncated) {
            error = QStringLiteral("The MIDI file is larger than 8 MB");
        } else if (r.status == 401 || r.status == 403) {
            error = QStringLiteral("Trello only lets signed-in members download this file. Open the card on Trello, download the MIDI file, "
                                   "then drop it on shhh to import it");
        } else if (r.status == 404) {
            error = QStringLiteral("The MIDI file isn't on the card any more");
        } else {
            error = r.status ? QStringLiteral("The MIDI file couldn't be downloaded (error %1)").arg(r.status) : r.error;
        }
        QMetaObject::invokeMethod(&SheetLibrary::instance(), [guard, done, saved, error] {
            if (guard) done(saved, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

void SheetLibrary::noteImported(const QString& id, const QString& sheetId, const QString& url) {
    if (id.isEmpty() || sheetId.isEmpty()) return;
    m_mine.insert(id, qMakePair(sheetId, SheetExtract::hash(url)));
    writeLists();
    emit favoritesChanged();
}

QString SheetLibrary::importedFrom(const QString& id, const QString& url) const {
    const auto it = m_mine.find(id);
    if (it == m_mine.end() || it.value().second != SheetExtract::hash(url) || !SheetStore::instance().find(it.value().first)) return {};
    return it.value().first;
}

QString SheetLibrary::imagePdf(const QString& imagePath, QString* error) const {
    const QImage image(imagePath);
    if (image.isNull()) {
        if (error) *error = QStringLiteral("The picture couldn't be read");
        return {};
    }
    const QString target = QFileInfo(imagePath).absolutePath() + QLatin1Char('/') + QFileInfo(imagePath).completeBaseName() + QStringLiteral(".pdf");
    if (QFileInfo(target).isFile() && QFileInfo(target).lastModified() >= QFileInfo(imagePath).lastModified()) return target;
    QPdfWriter writer(target);
    writer.setResolution(150);
    writer.setPageMargins(QMarginsF(0, 0, 0, 0));
    writer.setPageSize(QPageSize(QSizeF(image.width() * 72.0 / 150.0, image.height() * 72.0 / 150.0), QPageSize::Point));
    QPainter painter;
    if (!painter.begin(&writer)) {
        if (error) *error = QStringLiteral("The picture couldn't be turned into a PDF");
        return {};
    }
    painter.drawImage(QRectF(0, 0, writer.width(), writer.height()), image);
    painter.end();
    return target;
}

bool SheetLibrary::refresh(bool everything) {
    load();
    if (m_job) return false;
    m_userCancelled = false;
    auto job = std::make_shared<Job>();
    job->everything = everything;
    job->dir = folder();
    job->requests = &m_requests;
    bool any = false;
    for (const LibrarySource& s : std::as_const(m_sources)) {
        if (s.kind != LibrarySource::Kind::Trello) continue;
        const bool saved = s.cached && QFile::exists(QDir(job->dir).filePath(QStringLiteral("boards/%1.bin").arg(s.id)));
        job->boards.push_back({s.id, s.activity, saved});
        any |= s.fetched.isValid();
    }
    job->first = !any;
    job->summary.first = !any;
    QDir().mkpath(QDir(job->dir).filePath(QStringLiteral("boards")));
    m_job = job;
    m_progress = Progress{QStringLiteral("Checking the Trello boards"), 0, int((job->boards.size() + kBatch - 1) / kBatch)};
    emit progressChanged();
    job->thread = QThread::create([job] { runJob(job); });
    connect(job->thread, &QThread::finished, job->thread, &QObject::deleteLater);
    job->thread->start(QThread::LowestPriority);
    return true;
}

void SheetLibrary::cancel() {
    if (!m_job) return;
    m_job->cancel.cancel();
    m_userCancelled = true;
}

void SheetLibrary::maybeRefresh() {
    load();
    if (m_job || !autoRefresh() || m_userCancelled) return;
    const bool never = !m_summary.at.isValid();
    if (never || m_summary.at.secsTo(QDateTime::currentDateTime()) > 24 * 3600) refresh();
}

bool SheetLibrary::waitIdle(int ms) {
    QElapsedTimer t;
    t.start();
    while (m_job && t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        if (m_job) QThread::msleep(5);
    }
    QCoreApplication::processEvents();
    return !m_job;
}

void SheetLibrary::shutdown() {
    if (m_job) {
        m_job->cancel.cancel();
        QThread* thread = m_job->thread;
        if (thread) thread->wait(15000);
        QCoreApplication::processEvents();
    }
    if (m_save.isActive()) saveNow();
}

void SheetLibrary::runJob(std::shared_ptr<Job> job) {
    auto post = [](std::function<void()> f) { QMetaObject::invokeMethod(&SheetLibrary::instance(), std::move(f), Qt::QueuedConnection); };
    auto request = [job](const QString& path, qint64 maxBytes, int timeoutMs) {
        Http::Response r;
        for (int attempt = 0; attempt < 6; ++attempt) {
            if (job->cancel.cancelled()) {
                r = Http::Response{};
                r.error = QStringLiteral("Cancelled");
                return r;
            }
            const qint64 wait = job->pauseUntil.load() - nowMs();
            if (wait > 0) sleepFor(job->cancel, int(std::min<qint64>(wait, 120000)));
            if (job->cancel.cancelled()) continue;
            Http::Request req;
            req.host = host();
            req.pathAndQuery = path;
            req.maxBytes = maxBytes;
            req.timeoutMs = timeoutMs;
            req.cancel = &job->cancel;
            ++*job->requests;
            r = SheetLibrary::fetch(req);
            if (r.status == 429) {
                const int seconds = r.retryAfterSeconds > 0 ? std::min(r.retryAfterSeconds, 120) : 10 * (attempt + 1);
                qint64 until = nowMs() + qint64(seconds) * 1000;
                qint64 was = job->pauseUntil.load();
                while (until > was && !job->pauseUntil.compare_exchange_weak(was, until)) {}
                continue;
            }
            if ((r.status >= 500 && attempt < 4) || (r.status == 0 && attempt < 2 && !job->cancel.cancelled())) {
                sleepFor(job->cancel, SheetLibrary::retryDelayMs * (attempt + 1));
                continue;
            }
            return r;
        }
        return r;
    };

    QVector<Job::Board> toFetch;
    const int batches = int((job->boards.size() + kBatch - 1) / kBatch);
    for (int b = 0; b < batches && !job->cancel.cancelled(); ++b) {
        QStringList ids;
        for (int i = b * kBatch; i < std::min<int>(int(job->boards.size()), (b + 1) * kBatch); ++i) ids << job->boards[i].id;
        const Http::Response r = request(batchPath(ids), 4 * 1024 * 1024, 20000);
        QJsonArray answers;
        if (r.status == 200) answers = QJsonDocument::fromJson(r.body).array();
        if (r.status != 200 || answers.size() != ids.size()) {
            if (job->cancel.cancelled()) break;
            if (r.status == 0) {
                job->offline = true;
                job->offlineError = r.error;
                break;
            }
            for (int i = b * kBatch; i < b * kBatch + ids.size(); ++i) toFetch << job->boards[i];
        } else {
            for (int k = 0; k < ids.size(); ++k) {
                const Job::Board& board = job->boards[b * kBatch + k];
                const QJsonObject a = answers[k].toObject();
                auto result = std::make_shared<BoardResult>();
                result->id = board.id;
                result->checked = QDateTime::currentDateTime();
                if (a.contains(QStringLiteral("200"))) {
                    const QDateTime activity = parseTime(a.value(QStringLiteral("200")).toObject().value(QStringLiteral("dateLastActivity")).toString());
                    if (!board.cached || job->everything || !activity.isValid() || activity != board.activity) {
                        toFetch << board;
                        continue;
                    }
                    result->kind = BoardResult::Unchanged;
                    result->status = LibrarySource::Status::Available;
                    result->activity = activity;
                } else {
                    const int code = a.value(QStringLiteral("statusCode")).toInt();
                    if (code == 401 || code == 403 || code == 404) {
                        result->kind = BoardResult::Unavailable;
                        result->status = code == 404 ? LibrarySource::Status::Missing : LibrarySource::Status::Private;
                        result->error = code == 404 ? QStringLiteral("Trello says this board doesn't exist (it was deleted, or the link is wrong)")
                                                    : QStringLiteral("This board is private: only its members can see it");
                    } else {
                        toFetch << board;
                        continue;
                    }
                }
                post([result] { SheetLibrary::instance().apply(result); });
            }
        }
        const int done = b + 1;
        post([done, batches] {
            auto& lib = SheetLibrary::instance();
            if (!lib.m_job) return;
            lib.m_progress = Progress{QStringLiteral("Checking the Trello boards"), done, batches};
            emit lib.progressChanged();
        });
    }

    if (!job->offline && !job->cancel.cancelled() && !toFetch.isEmpty()) {
        const int total = int(toFetch.size());
        post([total] {
            auto& lib = SheetLibrary::instance();
            if (!lib.m_job) return;
            lib.m_progress = Progress{QStringLiteral("Getting sheets from Trello"), 0, total};
            emit lib.progressChanged();
        });
        std::atomic<int> next{0}, done{0};
        auto work = [&] {
            for (;;) {
                const int i = next++;
                if (i >= total || job->cancel.cancelled()) return;
                const Job::Board board = toFetch[i];
                auto result = std::make_shared<BoardResult>();
                result->id = board.id;
                result->checked = QDateTime::currentDateTime();
                const Http::Response r = request(boardPath(board.id), kMaxBoardBytes, 90000);
                if (job->cancel.cancelled() && r.status != 200) return;
                if (r.status == 200 && !r.truncated) {
                    QJsonParseError pe{};
                    const QJsonObject b = QJsonDocument::fromJson(r.body, &pe).object();
                    if (pe.error != QJsonParseError::NoError || b.isEmpty()) {
                        result->kind = BoardResult::Failed;
                        result->error = QStringLiteral("Trello's answer couldn't be read");
                    } else {
                        result->kind = BoardResult::Downloaded;
                        result->status = LibrarySource::Status::Available;
                        result->name = SheetExtract::cleanText(b.value(QStringLiteral("name")).toString());
                        result->url = b.value(QStringLiteral("url")).toString();
                        result->archived = b.value(QStringLiteral("closed")).toBool();
                        result->activity = parseTime(b.value(QStringLiteral("dateLastActivity")).toString());
                        QStringList authors;
                        for (const QJsonValue& m : b.value(QStringLiteral("members")).toArray()) {
                            const QJsonObject o = m.toObject();
                            const QString n = SheetExtract::cleanText(o.value(QStringLiteral("fullName")).toString());
                            const QString shown = n.isEmpty() ? o.value(QStringLiteral("username")).toString() : n;
                            if (!shown.isEmpty() && !authors.contains(shown)) authors << shown;
                        }
                        result->author = authors.mid(0, 3).join(QStringLiteral(", "));
                        struct ListInfo {
                            QString name;
                            double pos = 0;
                        };
                        QHash<QString, ListInfo> lists;
                        QJsonArray listsOut;
                        for (const QJsonValue& l : b.value(QStringLiteral("lists")).toArray()) {
                            const QJsonObject o = l.toObject();
                            lists.insert(o.value(QStringLiteral("id")).toString(),
                                         {SheetExtract::cleanText(o.value(QStringLiteral("name")).toString()), o.value(QStringLiteral("pos")).toDouble()});
                        }
                        QJsonArray cards = b.value(QStringLiteral("cards")).toArray();
                        QVector<QJsonObject> sorted;
                        sorted.reserve(cards.size());
                        for (const QJsonValue& c : cards) sorted << c.toObject();
                        std::stable_sort(sorted.begin(), sorted.end(), [&](const QJsonObject& x, const QJsonObject& y) {
                            const double lx = lists.value(x.value(QStringLiteral("idList")).toString()).pos;
                            const double ly = lists.value(y.value(QStringLiteral("idList")).toString()).pos;
                            if (lx != ly) return lx < ly;
                            return x.value(QStringLiteral("pos")).toDouble() < y.value(QStringLiteral("pos")).toDouble();
                        });
                        result->cards = int(sorted.size());
                        QJsonArray saved;
                        int order = 0;
                        for (const QJsonObject& c : std::as_const(sorted)) {
                            const QString cardId = c.value(QStringLiteral("shortLink")).toString();
                            if (cardId.isEmpty()) continue;
                            const QString desc = c.value(QStringLiteral("desc")).toString();
                            const QString name = c.value(QStringLiteral("name")).toString();
                            const QString list = lists.value(c.value(QStringLiteral("idList")).toString()).name;
                            QStringList labels;
                            for (const QJsonValue& l : c.value(QStringLiteral("labels")).toArray()) {
                                const QString n = SheetExtract::cleanText(l.toObject().value(QStringLiteral("name")).toString());
                                if (!n.isEmpty()) labels << n;
                            }
                            QJsonArray images, links;
                            QString contentKey = name + QChar(0x1f) + desc;
                            for (const QJsonValue& av : c.value(QStringLiteral("attachments")).toArray()) {
                                const QJsonObject a = av.toObject();
                                const QString url = a.value(QStringLiteral("url")).toString();
                                if (url.isEmpty()) continue;
                                contentKey += QChar(0x1f) + url;
                                if (isImage(a))
                                    images << QJsonObject{{QStringLiteral("name"), a.value(QStringLiteral("name")).toString()},
                                                          {QStringLiteral("url"), url},
                                                          {QStringLiteral("preview"), previewOf(a)}};
                                else links << url;
                            }
                            SheetExtract::Result ex = SheetExtract::extract(desc);
                            for (const QJsonValue& l : std::as_const(links))
                                if (!ex.links.contains(l.toString())) ex.links << l.toString();
                            const Format format = SheetExtract::formatOf(ex, !images.isEmpty());
                            QJsonObject keep{{QStringLiteral("id"), cardId},
                                             {QStringLiteral("name"), name},
                                             {QStringLiteral("desc"), desc},
                                             {QStringLiteral("list"), list},
                                             {QStringLiteral("activity"), c.value(QStringLiteral("dateLastActivity")).toString()}};
                            if (!labels.isEmpty()) keep.insert(QStringLiteral("labels"), QJsonArray::fromStringList(labels));
                            if (!images.isEmpty()) keep.insert(QStringLiteral("images"), images);
                            if (!links.isEmpty()) keep.insert(QStringLiteral("links"), links);
                            saved << keep;
                            bool midi = false;
                            for (const QString& l : std::as_const(ex.links)) midi |= isMidiLink(l);
                            if (format == Format::Empty || (format == Format::Image && !midi)) continue;
                            LibraryEntry e;
                            e.id = board.id + QLatin1Char('/') + cardId;
                            e.title = SheetExtract::cleanTitle(name, ex);
                            if (e.title.isEmpty()) e.title = QStringLiteral("Untitled card");
                            e.list = list;
                            e.excerpt = excerptOf(ex.prose);
                            e.order = order++;
                            e.updated = parseTime(c.value(QStringLiteral("dateLastActivity")).toString()).toMSecsSinceEpoch();
                            e.format = format;
                            e.notes = ex.notes;
                            e.transpose = qint8(ex.transpose);
                            e.fingerprint = format == Format::Text ? SheetExtract::fingerprint(ex.sheet, ex.transpose) : 0;
                            e.content = SheetExtract::hash(contentKey);
                            e.titleKey = SheetExtract::titleKey(e.title);
                            e.image = !images.isEmpty() || !ex.images.isEmpty();
                            e.midi = midi;
                            e.category = quint8(SheetExtract::categorize(e.title, list, labels, result->name, ex.prose));
                            e.haystack = haystackOf(e, result->name, result->author, labels);
                            result->entries << e;
                        }
                        QJsonObject file{{QStringLiteral("id"), board.id},
                                         {QStringLiteral("name"), result->name},
                                         {QStringLiteral("url"), result->url},
                                         {QStringLiteral("author"), result->author},
                                         {QStringLiteral("activity"), b.value(QStringLiteral("dateLastActivity")).toString()},
                                         {QStringLiteral("cards"), saved}};
                        QSaveFile out(QDir(job->dir).filePath(QStringLiteral("boards/%1.bin").arg(board.id)));
                        if (out.open(QIODevice::WriteOnly) && out.write(qCompress(QJsonDocument(file).toJson(QJsonDocument::Compact), 6)) >= 0 && out.commit()) {
                        } else {
                            result->kind = BoardResult::Failed;
                            result->entries.clear();
                            result->error = QStringLiteral("The board's sheets couldn't be saved on this PC");
                        }
                    }
                } else if (r.status == 401 || r.status == 403 || r.status == 404) {
                    result->kind = BoardResult::Unavailable;
                    result->status = r.status == 404 ? LibrarySource::Status::Missing : LibrarySource::Status::Private;
                    result->error = r.status == 404 ? QStringLiteral("Trello says this board doesn't exist (it was deleted, or the link is wrong)")
                                                    : QStringLiteral("This board is private: only its members can see it");
                } else {
                    result->kind = BoardResult::Failed;
                    result->error = r.truncated ? QStringLiteral("The board is larger than shhh takes")
                                    : r.status ? QStringLiteral("Trello answered with error %1").arg(r.status)
                                               : r.error;
                }
                post([result] { SheetLibrary::instance().apply(result); });
                const int d = ++done;
                post([d, total] {
                    auto& lib = SheetLibrary::instance();
                    if (!lib.m_job) return;
                    lib.m_progress = Progress{QStringLiteral("Getting sheets from Trello"), d, total};
                    emit lib.progressChanged();
                });
            }
        };
        std::vector<QThread*> pool;
        const int n = std::clamp(SheetLibrary::workers, 1, 6);
        for (int i = 0; i < n; ++i) {
            pool.push_back(QThread::create(work));
            pool.back()->start(QThread::LowestPriority);
        }
        for (QThread* t : pool) {
            t->wait();
            delete t;
        }
    }
    post([job] { SheetLibrary::instance().finish(job); });
}

void SheetLibrary::apply(const std::shared_ptr<BoardResult>& r) {
    const int s = sourceIndex(r->id);
    if (s < 0) return;
    LibrarySource& src = m_sources[s];
    Summary& sum = m_job ? m_job->summary : m_summary;
    src.checked = r->checked;
    ++sum.checked;
    auto removeEntries = [&](QHash<QString, quint64>* before) {
        m_entries.removeIf([&](const LibraryEntry& e) {
            if (e.source != s) return false;
            before->insert(e.id, e.content);
            return true;
        });
    };
    switch (r->kind) {
    case BoardResult::Downloaded: {
        QHash<QString, quint64> before;
        removeEntries(&before);
        int playable = 0;
        for (LibraryEntry e : std::as_const(r->entries)) {
            e.source = s;
            playable += e.format == Format::Text;
            const auto it = before.find(e.id);
            if (it == before.end()) {
                if (src.fetched.isValid()) ++sum.added;
            } else {
                if (it.value() != e.content) ++sum.changed;
                before.erase(it);
            }
            m_entries << e;
        }
        if (src.fetched.isValid()) sum.removed += int(before.size());
        if (!src.fetched.isValid()) sum.added += int(r->entries.size());
        src.status = LibrarySource::Status::Available;
        src.error.clear();
        src.name = r->name;
        src.author = r->author;
        if (!r->url.isEmpty()) src.url = r->url;
        src.activity = r->activity;
        src.archived = r->archived;
        src.cards = r->cards;
        src.sheets = int(r->entries.size());
        src.playable = playable;
        src.fetched = QDateTime::currentDateTime();
        src.cached = true;
        ++sum.downloaded;
        if (m_cachedBoardId == src.id) {
            m_cachedBoardId.clear();
            m_cachedBoard = QJsonObject();
        }
        break;
    }
    case BoardResult::Unchanged:
        src.status = LibrarySource::Status::Available;
        src.error.clear();
        break;
    case BoardResult::Unavailable: {
        QHash<QString, quint64> before;
        removeEntries(&before);
        sum.removed += int(before.size());
        ++sum.unavailable;
        src.status = r->status;
        src.error = r->error;
        src.cards = src.sheets = src.playable = 0;
        src.cached = false;
        src.fetched = QDateTime();
        src.activity = QDateTime();
        QFile::remove(QDir(folder()).filePath(QStringLiteral("boards/%1.bin").arg(src.id)));
        if (m_cachedBoardId == src.id) {
            m_cachedBoardId.clear();
            m_cachedBoard = QJsonObject();
        }
        break;
    }
    case BoardResult::Failed:
        ++sum.failed;
        src.error = r->error;
        if (!src.cached) src.status = LibrarySource::Status::Failed;
        break;
    }
    rebuildLookup();
    changedSoon();
}

void SheetLibrary::finish(const std::shared_ptr<Job>& job) {
    if (m_job != job) return;
    if (job->thread) job->thread->wait(5000);
    Summary sum = job->summary;
    sum.at = QDateTime::currentDateTime();
    sum.cancelled = job->cancel.cancelled();
    sum.offline = job->offline.load();
    if (sum.offline) sum.error = job->offlineError;
    if (sum.cancelled || sum.offline) {
        if (m_summary.at.isValid() && !sum.first) sum.at = m_summary.at;
        else if (sum.offline || sum.cancelled) sum.at = QDateTime();
    }
    m_summary = sum;
    m_job.reset();
    m_progress = Progress{};
    linkCopies();
    m_changed.stop();
    saveNow();
    emit progressChanged();
    emit changed();
    emit refreshFinished();
    if (m_refreshAgain && !sum.cancelled && !sum.offline) {
        m_refreshAgain = false;
        refresh();
    }
    m_refreshAgain = false;
}

QString SheetLibrary::boardLink(const QString& text, QString* error) {
    auto fail = [&](const QString& m) {
        if (error) *error = m;
        return QString();
    };
    QString t = text.trimmed();
    if (t.isEmpty()) return fail(QStringLiteral("Paste the link of a Trello board"));
    if (!t.contains(QLatin1String("://"))) t.prepend(QStringLiteral("https://"));
    const QUrl url(t, QUrl::StrictMode);
    const QString host = url.host().toLower();
    if (!url.isValid() || (host != QLatin1String("trello.com") && host != QLatin1String("www.trello.com")))
        return fail(QStringLiteral("That isn't a Trello link: only Trello boards can be added as sources"));
    if (url.scheme() != QLatin1String("https") && url.scheme() != QLatin1String("http"))
        return fail(QStringLiteral("That isn't a Trello link: only Trello boards can be added as sources"));
    const QStringList parts = url.path().split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.value(0) == QLatin1String("c")) return fail(QStringLiteral("That's the link of a card. Open its board and paste the board's link (trello.com/b/…)"));
    static const QRegularExpression id(QStringLiteral("^[A-Za-z0-9]{8}$"));
    if (parts.value(0) != QLatin1String("b") || !id.match(parts.value(1)).hasMatch())
        return fail(QStringLiteral("That isn't the link of a Trello board. A board's link looks like trello.com/b/AbCd1234/its-name"));
    QString out = QStringLiteral("https://trello.com/b/") + parts.value(1);
    if (parts.size() > 2) out += QLatin1Char('/') + parts.value(2);
    if (error) error->clear();
    return out;
}

QStringList SheetLibrary::addedBoards() const { return Paths::settings().value(QStringLiteral("library/addedBoards")).toStringList(); }

bool SheetLibrary::isAddedBoard(const QString& sourceId) const {
    for (const QString& url : addedBoards())
        if (LibrarySources::shortLinkOf(url) == sourceId) return true;
    return false;
}

void SheetLibrary::checkBoard(const QString& link, QObject* context, std::function<void(int status, const QString& name, const QString& error)> done) {
    const QString id = LibrarySources::shortLinkOf(link);
    QPointer<QObject> guard(context);
    QThread* thread = QThread::create([guard, done, id] {
        Http::Request req;
        req.host = host();
        req.pathAndQuery = QStringLiteral("/1/boards/%1?fields=name,closed").arg(id);
        req.maxBytes = 256 * 1024;
        req.timeoutMs = 20000;
        const Http::Response r = SheetLibrary::fetch(req);
        QString name, error;
        int status = r.status;
        if (r.status == 200) {
            const QJsonObject board = QJsonDocument::fromJson(r.body).object();
            name = SheetExtract::cleanText(board.value(QStringLiteral("name")).toString());
            if (board.value(QStringLiteral("closed")).toBool()) {
                status = 410;
                error = QStringLiteral("“%1” is closed on Trello, so it has no sheets to read").arg(name.isEmpty() ? id : name);
            }
        } else if (r.status == 401 || r.status == 403) {
            error = QStringLiteral("That board is private: only its members can see it, so shhh can't read it");
        } else if (r.status == 404) {
            error = QStringLiteral("Trello says that board doesn't exist. Check the link: the board may have been deleted");
        } else if (r.status == 0) {
            error = QStringLiteral("Trello couldn't be reached: %1").arg(r.error.isEmpty() ? QStringLiteral("no connection") : r.error);
        } else {
            error = QStringLiteral("Trello answered with error %1. Try again later").arg(r.status);
        }
        QMetaObject::invokeMethod(&SheetLibrary::instance(), [guard, done, status, name, error] {
            if (guard) done(status, name, error);
        }, Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    thread->start(QThread::LowPriority);
}

bool SheetLibrary::addSource(const QString& link, QString* error) {
    load();
    const QString url = boardLink(link, error);
    if (url.isEmpty()) return false;
    const QString id = LibrarySources::shortLinkOf(url);
    if (const int at = sourceIndex(id); at >= 0) {
        if (error) *error = QStringLiteral("“%1” is already a source").arg(m_sources[at].shownName());
        return false;
    }
    QStringList added = addedBoards();
    added << url;
    Paths::settings().setValue(QStringLiteral("library/addedBoards"), added);
    LibrarySource s;
    s.kind = LibrarySource::Kind::Trello;
    s.url = url;
    s.id = id;
    int at = 0;
    while (at < m_sources.size() && m_sources[at].kind == LibrarySource::Kind::Trello) ++at;
    m_sources.insert(at, s);
    for (LibraryEntry& e : m_entries)
        if (e.source >= at) ++e.source;
    m_sourceById.clear();
    for (int i = 0; i < m_sources.size(); ++i) m_sourceById.insert(m_sources[i].id, i);
    rebuildLookup();
    linkCopies();
    saveSoon();
    emit changed();
    if (m_job) m_refreshAgain = true;
    else refresh();
    return true;
}

bool SheetLibrary::removeSource(const QString& sourceId) {
    if (!isAddedBoard(sourceId)) return false;
    const int at = sourceIndex(sourceId);
    QStringList added = addedBoards();
    added.removeIf([&](const QString& url) { return LibrarySources::shortLinkOf(url) == sourceId; });
    Paths::settings().setValue(QStringLiteral("library/addedBoards"), added);
    if (at < 0) return true;
    QVector<LibraryEntry> kept;
    kept.reserve(m_entries.size());
    for (LibraryEntry e : std::as_const(m_entries)) {
        if (e.source == at) continue;
        if (e.source > at) --e.source;
        kept << e;
    }
    m_entries = kept;
    m_sources.remove(at);
    m_sourceById.clear();
    for (int i = 0; i < m_sources.size(); ++i) m_sourceById.insert(m_sources[i].id, i);
    if (m_cachedBoardId == sourceId) {
        m_cachedBoardId.clear();
        m_cachedBoard = QJsonObject();
    }
    QFile::remove(QDir(folder()).filePath(QStringLiteral("boards/%1.bin").arg(sourceId)));
    rebuildLookup();
    linkCopies();
    saveSoon();
    emit changed();
    return true;
}
