#pragma once
#include "ScoreLists.h"
#include "core/Http.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <functional>
#include <memory>

class QThread;

class ScoreCatalog : public QObject {
    Q_OBJECT
public:
    static ScoreCatalog& instance();

    enum class Sort { Best, Title, Composer };
    struct Query {
        QString text, composer;
        int source = -1;
        int players = -1;
        Sort sort = Sort::Best;
    };
    struct Shelf {
        int scores = 0;
        QDateTime fetched;
        QString error;
    };

    void open(bool download = true);
    void refresh();
    void cancel();
    bool busy() const { return m_run != nullptr; }
    bool fetching() const { return m_fetching; }
    bool loaded() const { return m_loaded; }
    int listsRead() const { return m_read; }

    const QVector<ScoreListing>& scores() const { return m_scores; }
    const ScoreListing* find(const QString& id) const;
    QVector<int> query(const Query& q) const;
    QVector<QPair<QString, int>> composers(const Query& q) const;
    const Shelf& shelf(int source) const { return m_shelves[source]; }
    QDateTime checked() const;
    QString trouble() const;

    QString sheetFor(const QString& id) const;
    void noteSheet(const QString& id, const QString& sheet);

    QString folder() const;
    bool waitIdle(int ms);
    void shutdown();
    void forget();

    static std::function<Http::Response(const Http::Request&)> fetch;
    static constexpr int kFreshDays = 7;

signals:
    void changed();
    void progressChanged();
    void finished(bool ok);

private:
    ScoreCatalog();
    struct Run;
    struct Saved;
    void launch(bool everything, bool download);
    void work(const std::shared_ptr<Run>& run);
    void post(const std::shared_ptr<Run>& run, const std::function<void()>& what);
    void adopt();
    static bool load(const QString& file, Saved* out);
    static bool save(const QString& file, const Saved& data);

    QVector<QVector<ScoreListing>> m_lists;
    QVector<Shelf> m_shelves;
    QVector<ScoreListing> m_scores;
    QHash<QString, int> m_byId;
    QHash<QString, QString> m_sheets;
    std::shared_ptr<Run> m_run;
    QThread* m_thread = nullptr;
    int m_read = 0;
    bool m_loaded = false;
    bool m_fetching = false;
    bool m_stopped = false;
    bool m_wanted = false;
};
