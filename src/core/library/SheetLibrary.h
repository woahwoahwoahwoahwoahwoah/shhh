#pragma once
#include "SheetExtract.h"
#include "core/Http.h"

#include <QDateTime>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>

struct LibrarySource {
    enum class Kind : quint8 { Trello, BuiltIn, Pack };
    enum class Status : quint8 { NotChecked, Available, Private, Missing, Failed };
    QString id;
    Kind kind = Kind::Trello;
    QString url;
    QString name;
    QString author;
    Status status = Status::NotChecked;
    QString error;
    QDateTime activity;
    QDateTime fetched;
    QDateTime checked;
    int cards = 0;
    int sheets = 0;
    int playable = 0;
    bool archived = false;
    bool cached = false;
    QString shownName() const;
};

struct LibraryEntry {
    QString id;
    QString title;
    QString list;
    QString excerpt;
    QByteArray haystack;
    int source = -1;
    int order = 0;
    qint64 updated = 0;
    quint64 fingerprint = 0;
    quint64 content = 0;
    quint64 titleKey = 0;
    int notes = 0;
    qint8 transpose = qint8(SheetExtract::kNoTranspose);
    quint8 category = 0;
    SheetExtract::Format format = SheetExtract::Format::Info;
    bool image = false;
    bool midi = false;
    int primary = -1;
    int copies = 0;
};

struct LibraryImage {
    QString name;
    QString url;
    QString preview;
};

struct LibraryContent {
    bool ok = false;
    QString error;
    QString id, title, list, board, author, cardUrl, boardUrl, description;
    QStringList labels;
    QVector<LibraryImage> images;
    QStringList midi;
    SheetExtract::Result extracted;
    SheetExtract::Format format = SheetExtract::Format::Info;
    bool fromPack = false;
};

class SheetLibrary : public QObject {
    Q_OBJECT
public:
    static SheetLibrary& instance();

    enum class View { All, Favorites, Recent, Mine };
    enum class Sort { Relevance, Title, Newest, Source, Notes };
    struct Query {
        QString text;
        View view = View::All;
        int category = -1;
        int format = -1;
        static constexpr int kQwerty = -2;
        static constexpr int kMidi = -3;
        int source = -1;
        Sort sort = Sort::Relevance;
        bool copies = false;
    };

    void load();
    void loadAsync(std::function<void()> done = {});
    bool loaded() const { return m_loaded; }
    bool loading() const { return m_loader != nullptr; }
    bool needsFirstRead() const { return m_loaded && autoRefresh() && !m_summary.at.isValid(); }
    const QVector<LibrarySource>& sources() const { return m_sources; }
    const QVector<LibraryEntry>& entries() const { return m_entries; }
    int sourceIndex(const QString& id) const;
    int indexOf(const QString& id) const;
    const LibraryEntry* find(const QString& id) const;
    const LibrarySource* sourceOf(const LibraryEntry& e) const;
    QVector<int> query(const Query& q) const;
    QVector<int> categoryCounts(const Query& q) const;
    int shownCount() const;
    int duplicateCount() const;

    LibraryContent content(const QString& id) const;
    QVector<int> copiesOf(const QString& id) const;
    QVector<int> versionsOf(const QString& id) const;

    bool isFavorite(const QString& id) const;
    void setFavorite(const QString& id, bool on);
    QStringList favorites() const { return m_favorites; }
    QStringList recent() const;
    QString mySheetFor(const QString& id) const;
    QString addToMySheets(const QString& id, QString* error = nullptr);
    void noteLoaded(const QString& id);
    void clearRecent();

    bool busy() const { return m_job != nullptr; }
    struct Progress {
        QString stage;
        int done = 0;
        int total = 0;
    };
    Progress progress() const { return m_progress; }
    struct Summary {
        QDateTime at;
        int checked = 0;
        int downloaded = 0;
        int added = 0;
        int changed = 0;
        int removed = 0;
        int unavailable = 0;
        int failed = 0;
        bool cancelled = false;
        bool offline = false;
        bool first = false;
        QString error;
    };
    Summary lastSummary() const { return m_summary; }
    bool refresh(bool everything = false);
    void cancel();
    void maybeRefresh();
    bool autoRefresh() const;
    void setAutoRefresh(bool on);
    bool waitIdle(int ms);
    void shutdown();

    static QString boardLink(const QString& text, QString* error = nullptr);
    QStringList addedBoards() const;
    bool isAddedBoard(const QString& sourceId) const;
    void checkBoard(const QString& link, QObject* context, std::function<void(int status, const QString& name, const QString& error)> done);
    bool addSource(const QString& link, QString* error = nullptr);
    bool removeSource(const QString& sourceId);

    void fetchMidi(const QString& url, QObject* context, std::function<void(const QString& path, const QString& error)> done);
    void noteImported(const QString& id, const QString& sheetId, const QString& url);
    QString importedFrom(const QString& id, const QString& url) const;

    QString cachedImage(const QString& url) const;
    void fetchImage(const QString& url, QObject* context, std::function<void(const QString& path, const QString& error)> done);

    static std::function<Http::Response(const Http::Request&)> fetch;
    static int workers;
    static int retryDelayMs;
    static QStringList boardList;
    int requests() const { return m_requests.load(); }
    void forget();
    QString folder() const;

signals:
    void changed();
    void progressChanged();
    void refreshFinished();
    void favoritesChanged();

private:
    SheetLibrary();
    ~SheetLibrary() override;
    struct Job;
    struct BoardResult;
    void setSources();
    void addPacks();
    struct IndexData;
    struct Loader;
    static IndexData readIndexFile(const QString& dir, QVector<LibrarySource> sources, const QHash<QString, int>& byId);
    void applyIndex(const IndexData& d);
    void completeLoad(const std::shared_ptr<Loader>& l);
    void saveSoon();
    void saveNow();
    void readLists();
    void writeLists();
    void apply(const std::shared_ptr<BoardResult>& r);
    void finish(const std::shared_ptr<Job>& job);
    void rebuildLookup();
    void linkCopies();
    void changedSoon();
    static void runJob(std::shared_ptr<Job> job);

    QVector<LibrarySource> m_sources;
    QVector<LibraryEntry> m_entries;
    QHash<QString, int> m_byId;
    QHash<QString, int> m_sourceById;
    QStringList m_favorites;
    QVector<QPair<QString, qint64>> m_recent;
    QHash<QString, QPair<QString, quint64>> m_mine;
    bool m_loaded = false;
    bool m_userCancelled = false;
    bool m_refreshAgain = false;
    std::shared_ptr<Job> m_job;
    std::shared_ptr<Loader> m_loader;
    Progress m_progress;
    Summary m_summary;
    QTimer m_save, m_changed;
    std::atomic<int> m_requests{0};
    mutable QString m_cachedBoardId;
    mutable QJsonObject m_cachedBoard;
};
