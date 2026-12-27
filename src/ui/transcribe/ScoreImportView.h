#pragma once
#include "core/transcribe/Preview.h"
#include "core/transcribe/ScoreJob.h"

#include <QTimer>
#include <QWidget>
#include <optional>

class QLabel;
class QLineEdit;
class QStackedWidget;
class BriefRow;
class Button;
class Card;
class CheckBox;
class FieldGroup;
class IconButton;
class NumberField;
class ResponsiveRow;
class ScoreRoll;
class SegmentedControl;
class SheetEditor;

class ScoreSteps : public QWidget {
    Q_OBJECT
public:
    enum class State { Waiting, Running, Done, Failed };
    explicit ScoreSteps(QWidget* parent = nullptr);
    void reset(bool download);
    void begin(Transcribe::ScoreStep step);
    void done(Transcribe::ScoreStep step, const QString& detail);
    void fail(Transcribe::ScoreStep step);
    void setReceived(qint64 bytes, qint64 total);
    State state(Transcribe::ScoreStep step) const { return m_cells[int(step)].state; }
    QString detail(Transcribe::ScoreStep step) const { return m_cells[int(step)].detail; }
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent* e) override;
private:
    struct Cell {
        State state = State::Waiting;
        QString detail;
        double fraction = -1;
    };
    void changed();
    Cell m_cells[Transcribe::kScoreSteps];
    QTimer m_move;
    int m_columns = 4;
    int m_phase = 0;
    bool m_download = false;
    static constexpr int kCell = 52;
};

class ScoreImportView : public QWidget {
    Q_OBJECT
public:
    struct Source {
        QString path, url;
        QString name, author;
        QString from, page;
    };
    explicit ScoreImportView(QWidget* parent = nullptr);
    ~ScoreImportView() override;

    static Transcribe::ScoreRequest defaultRequest();
    void open(const Source& source);
    void openLink(const QString& url);
    void clear();
    bool busy() const { return m_job.running(); }
    bool ready() const;
    const Transcribe::ScoreJob& job() const { return m_job; }
    const Transcribe::ScoreResult& result() const { return m_job.result(); }
    QString problem() const;
    void setCloseText(const QString& text);
    void setName(const QString& name);
    void setParts(const QList<int>& parts);
    void listen(bool on);
    bool listening() const { return m_preview.playing(); }
    QString save(const QString& name = {});
    void saveSoon(bool play);

signals:
    void settled(bool ok);
    void saved(const QString& sheetId, bool play);
    void closeRequested();

private:
    QWidget* buildPreview();
    QWidget* buildSettings();
    void change(const std::function<void(Transcribe::ScoreRequest&)>& edit);
    void refresh();
    void refreshParts();
    void refreshText();
    void begin(const Source& source, Transcribe::ScoreRequest request);
    bool fromLink() const { return !m_job.request().libreScoreInput.isEmpty(); }
    void showTime(double seconds);
    Transcribe::Performance heard() const;

    Source m_source;
    Transcribe::ScoreJob m_job;
    Transcribe::Preview m_preview;
    Transcribe::Score m_score;
    Transcribe::Performance m_heard;
    bool m_open = false;
    std::optional<bool> m_saveWaits;
    QString m_shownText;

    QLabel* m_title;
    QLabel* m_line;
    Button* m_page;
    ScoreSteps* m_steps;
    QWidget* m_problem;
    QLabel* m_problemText;
    ResponsiveRow* m_work;
    IconButton* m_listen;
    QLabel* m_time;
    QStackedWidget* m_views;
    ScoreRoll* m_roll;
    SheetEditor* m_text;
    FieldGroup* m_parts;
    QWidget* m_partList;
    QVector<CheckBox*> m_partBoxes;
    QLineEdit* m_name;
    BriefRow* m_repeats;
    NumberField* m_transpose;
    QLabel* m_notes;
    Button* m_close;
    Button* m_save;
    Button* m_savePlay;
};
