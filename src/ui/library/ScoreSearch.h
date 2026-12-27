#pragma once
#include "core/library/DownloadWatch.h"
#include "core/library/ScoreCatalog.h"
#include "ui/components/Controls.h"

#include <QTimer>

class QLineEdit;
class QVBoxLayout;
class Card;
class Pager;
class ScoreImportView;

class ScoreRow : public Interactive {
    Q_OBJECT
public:
    ScoreRow(const ScoreListing& score, bool showComposer, bool made, QWidget* parent = nullptr);
    QString scoreId() const { return m_score.id; }
    bool made() const { return m_made; }
    QSize sizeHint() const override { return {420, kHeight}; }
    QSize minimumSizeHint() const override { return {220, kHeight}; }
    static constexpr int kHeight = 52;
protected:
    void paintEvent(QPaintEvent*) override;
private:
    ScoreListing m_score;
    bool m_showComposer, m_made;
};

class ComposerRow : public Interactive {
    Q_OBJECT
public:
    ComposerRow(const QString& name, int scores, bool current, QWidget* parent = nullptr);
    QSize sizeHint() const override { return {200, 28}; }
    QSize minimumSizeHint() const override { return {120, 28}; }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    int m_scores;
};

class ScoreSearch : public QWidget {
    Q_OBJECT
public:
    explicit ScoreSearch(QWidget* parent = nullptr);
    ~ScoreSearch() override;
    void activated();
    void setQuery(const QString& text);
    void focusSearch();
    QString query() const { return m_query.text; }
    void setComposer(const QString& name);
    QString composer() const { return m_query.composer; }
    QStringList pageIds() const;
    int resultCount() const { return int(m_results.size()); }
    void openScore(const QString& id);
    void openFile(const QString& path);
    void closeScore();
    bool showingScore() const;
    ScoreImportView* importView() const { return m_import; }
    DownloadWatch* watch() { return &m_watch; }
    std::function<int(const QString&)> communityMatches;
    std::function<void(const QString&)> openLink;

signals:
    void communityWanted(const QString& query);

protected:
    void resizeEvent(QResizeEvent* e) override;

private:
    void search();
    void rebuild();
    void refreshState();
    void refreshComposers();
    void refreshSources();
    void refreshWeb();
    void showComposers();
    void showScore();
    void askWeb();
    void saved(const QString& sheet, bool play);

    ScoreCatalog::Query m_query;
    QVector<int> m_results;
    QTimer m_typing, m_later;
    DownloadWatch m_watch;
    QString m_arrived, m_open, m_openName;
    int m_listAt = 0;
    bool m_everyComposer = false;
    bool m_wide = true;

    QWidget* m_browse;
    QWidget* m_score;
    ScoreImportView* m_import;
    QLineEdit* m_search;
    Dropdown* m_players;
    Dropdown* m_source;
    Dropdown* m_sort;
    QLabel* m_count;
    Card* m_state;
    QLabel* m_stateTitle;
    QLabel* m_stateText;
    QWidget* m_stateBar;
    Button* m_stateStop;
    Button* m_stateRetry;
    QWidget* m_side;
    QVBoxLayout* m_composers;
    Card* m_listCard;
    QVBoxLayout* m_list;
    Card* m_empty;
    QLabel* m_emptyTitle;
    Button* m_emptyCommunity;
    Pager* m_pager;
    Card* m_web;
    QLabel* m_webTitle;
    QLabel* m_webText;
    Button* m_webAsk;
    Button* m_webConvert;
    Button* m_webStop;
    QVBoxLayout* m_sources;
    QLabel* m_checked;
    Button* m_check;
};
