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

// A recording's notes drawn small, time across and pitch up (shhh's notes in the accent color,
// your own keys in another). With trimming on, two handles mark the part kept: drag them.
class RecordingPreview : public QWidget {
    Q_OBJECT
public:
    explicit RecordingPreview(QWidget* parent = nullptr);
    void setRecording(const Recording& r);
    void setTrimmable(bool on) { m_trimmable = on; update(); }
    void setTrim(qint64 from, qint64 to);
    qint64 trimFrom() const { return m_from; }
    qint64 trimTo() const { return m_to; }
    void setPlayhead(qint64 ms) { m_playhead = ms; update(); }   // < 0: none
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
    int m_drag = 0;   // 1: start handle, 2: end handle
};

// What was recorded, before it's kept: its notes, the part to keep, a name; then Discard, Save
// (to Recordings), Save as sheet (and Recordings), or Edit as sheet (the sheet opens in Sheets).
// For a recording kept already, the same: Save updates it, Delete removes it. Closing a new one
// without choosing keeps it in Recordings — nothing played is lost by a stray click.
class RecordingReview : public QDialog {
    Q_OBJECT
public:
    RecordingReview(const Recording& recording, bool isNew, QWidget* parent = nullptr);
    ~RecordingReview() override;
    static RecordingReview* showFor(QWidget* parent, const Recording& recording, bool isNew);

    // What the buttons do (public for tests).
    void setName(const QString& name);
    void setTrim(qint64 from, qint64 to);
    Recording result() const;            // as it would be kept now (name, trimmed)
    bool save(QString* error = nullptr);
    RecordingSheet saveAsSheet(bool openIt);
    void discard();                      // a new one: dropped; a kept one: deleted (asked first)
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

// Every recording kept: listen, open (review, trim, rename), make a sheet of it or open the
// sheet made, export MIDI, delete. The recorder's own controls are at the top.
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

// The recorder's controls wherever they're offered (floater, Control Panel, command palette):
// one behavior everywhere.
namespace Recordings {
QString stateText();                              // "Recording · 0:42 · 120 notes", "Not recording"
QString clock(qint64 ms);                         // "0:42", "12:03"
QString preciseClock(qint64 ms);                  // "0:04.2"
// Starts recording (a notice says so), or, while one is going, stops it and opens its review —
// owned by `from` (a floater keeps its dialogs over the game, the main window stays put).
void toggle(QWidget* from);
void pauseOrResume();
void stopAndReview(QWidget* from);
// A kept recording with no sheet made from it yet (none, or its sheet was deleted).
bool unsaved(const Recording& r);
// The newest recording made since shhh started, if it isn't a sheet yet (else null).
const Recording* latestUnsaved();
// Makes a kept recording a sheet, asking its name first (the recording's, by default); false:
// cancelled, or it couldn't be made (a notice says why).
bool saveSheet(QWidget* from, const QString& recordingId);
// Recording starts: the Recorder floater comes up (one, never a second) — Settings › General.
bool showFloaterOnStart();
void setShowFloaterOnStart(bool on);
void showFloater();
}
