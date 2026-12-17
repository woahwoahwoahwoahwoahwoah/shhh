#pragma once
#include <QTimer>
#include <QVector>
#include <QWidget>

class Button;
class QLabel;
class QVBoxLayout;
class SegmentedControl;
class Toggle;

// Advanced Auto-Check Notes, as it looks in both Transcribers: a button that looks over the notes
// found, then what it found as a list — what's wrong, why it thinks so, what it would do — each
// applied, looked at or skipped by you. Nothing changes on its own. What's checked and how is the
// page's (Audio::checkNotes, Transcribe::checkScore).
namespace TranscribeUi {

class ProgressLine;

struct Suggestion {
    int id = 0;
    bool likely = false;
    QString kind;                // "Missing note", "Pitch"…
    QString title, why, fix;     // what's wrong, how that was found, what applying it does
    QString where;               // "0:41.2", "Page 2"
};

class CheckPanel : public QWidget {
    Q_OBJECT
public:
    // `about`: what it compares the notes with. `name`: for the parts' object names ("audio", "pdf").
    CheckPanel(const QString& name, const QString& about, QWidget* parent = nullptr);
    void reset();                                        // nothing checked yet
    void setChecking(double progress);                   // 0–1
    void setResults(const QVector<Suggestion>& all);     // the list as it is now (the first time, or after a change)
    void setProblem(const QString& text);                // it couldn't be done: why
    void setAutomatic(bool on);
    bool automatic() const;
    enum class State { Idle, Checking, Results, Problem };
    State state() const { return m_state; }
    int count() const { return int(m_all.size()); }
    QString summary() const;
signals:
    void check();
    void cancel();
    void lookAt(int id);                                 // point at it, and play or open it there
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
    int m_shown = 0;                                     // rows made so far: more as asked
    Button *m_check = nullptr, *m_cancel = nullptr, *m_applyLikely = nullptr, *m_more = nullptr;
    Toggle* m_automatic = nullptr;
    QLabel* m_summary = nullptr;
    ProgressLine* m_progress = nullptr;
    QWidget *m_results = nullptr, *m_list = nullptr, *m_scroll = nullptr;
    SegmentedControl* m_filter = nullptr;
    QVBoxLayout* m_rows = nullptr;
};

} // namespace TranscribeUi
