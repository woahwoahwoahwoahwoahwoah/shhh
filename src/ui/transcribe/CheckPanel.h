#pragma once
#include <QTimer>
#include <QVector>
#include <QWidget>

class Button;
class QLabel;
class QVBoxLayout;
class SegmentedControl;
class Toggle;

namespace TranscribeUi {

class ProgressLine;

struct Suggestion {
    int id = 0;
    bool likely = false;
    QString kind;
    QString title, why, fix;
    QString where;
};

class CheckPanel : public QWidget {
    Q_OBJECT
public:
    CheckPanel(const QString& name, const QString& about, QWidget* parent = nullptr);
    void reset();
    void setChecking(double progress);
    void setResults(const QVector<Suggestion>& all);
    void setProblem(const QString& text);
    void setAutomatic(bool on);
    bool automatic() const;
    enum class State { Idle, Checking, Results, Problem };
    State state() const { return m_state; }
    int count() const { return int(m_all.size()); }
    QString summary() const;
signals:
    void check();
    void cancel();
    void lookAt(int id);
    void apply(int id);
    void skip(int id);
    void applyLikely();
    void automaticChanged(bool on);
private:
    void refresh();
    void rebuildList();
    QWidget* row(const Suggestion& s);
    QString m_name;
    State m_state = State::Idle;
    QVector<Suggestion> m_all;
    int m_shown = 0;
    Button *m_check = nullptr, *m_cancel = nullptr, *m_applyLikely = nullptr, *m_more = nullptr;
    Toggle* m_automatic = nullptr;
    QLabel* m_summary = nullptr;
    ProgressLine* m_progress = nullptr;
    QWidget *m_results = nullptr, *m_list = nullptr, *m_scroll = nullptr;
    SegmentedControl* m_filter = nullptr;
    QVBoxLayout* m_rows = nullptr;
};

}
