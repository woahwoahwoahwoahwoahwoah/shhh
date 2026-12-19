#pragma once
#include "core/Recorder.h"

#include <QDialog>
#include <QPointer>
#include <QWidget>

class QLabel;
class QLineEdit;
class QVBoxLayout;
class Button;
class Dropdown;
namespace Transcribe { class Preview; }

class RecordingPreview : public QWidget {
    Q_OBJECT
public:
    explicit RecordingPreview(QWidget* parent = nullptr);
    void setRecording(const Recording& r);
    void setTrimmable(bool on) { m_trimmable = on; update(); }
    void setTrim(qint64 from, qint64 to);
    qint64 trimFrom() const { return m_from; }
    qint64 trimTo() const { return m_to; }
    void setPlayhead(qint64 ms) { m_playhead = ms; update(); }
signals:
    void trimChanged(qint64 from, qint64 to);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
private:
    double xOf(qint64 ms) const;
    qint64 msAt(double x) const;
    Recording m_rec;
    qint64 m_from = 0, m_to = 0, m_playhead = -1;
    bool m_trimmable = false;
    int m_drag = 0;
};

class RecordingReview : public QDialog {
    Q_OBJECT
public:
    RecordingReview(const Recording& recording, bool isNew, QWidget* parent = nullptr);
    ~RecordingReview() override;
    static RecordingReview* showFor(QWidget* parent, const Recording& recording, bool isNew);

    void setName(const QString& name);
    void setTrim(qint64 from, qint64 to);
    Recording result() const;
    bool save(QString* error = nullptr);
    RecordingSheet saveAsSheet(bool openIt);
    void discard();
    bool kept() const { return m_kept; }
    QString keptId() const { return m_rec.id; }
    QString sheetId() const { return m_sheetId; }

protected:
    void closeEvent(QCloseEvent* e) override;
    void reject() override;

private:
    void refresh();
    void listen(bool on);
    Recording m_rec;
    bool m_isNew = true;
    void keepIfUnchosen(bool quiet = false);
    bool m_kept = false;
    bool m_done = false;
    QString m_sheetId;
    QLineEdit* m_name = nullptr;
    QLabel* m_stats = nullptr;
    QLabel* m_range = nullptr;
    RecordingPreview* m_preview = nullptr;
    Dropdown* m_chords = nullptr;
    Button* m_listen = nullptr;
    Transcribe::Preview* m_player = nullptr;
};

class RecordingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit RecordingsDialog(QWidget* parent = nullptr);
    static RecordingsDialog* showFor(QWidget* parent);
private:
    void rebuild();
    void refreshRecorder();
    QVBoxLayout* m_list = nullptr;
    QLabel* m_state = nullptr;
    Button* m_record = nullptr;
    Button* m_pause = nullptr;
    Transcribe::Preview* m_player = nullptr;
    QString m_playing;
};

namespace Recordings {
QString stateText();
QString clock(qint64 ms);
QString preciseClock(qint64 ms);
void toggle(QWidget* from);
void pauseOrResume();
void stopAndReview(QWidget* from);
bool unsaved(const Recording& r);
const Recording* latestUnsaved();
bool saveSheet(QWidget* from, const QString& recordingId);
bool showFloaterOnStart();
void setShowFloaterOnStart(bool on);
void showFloater();
}
