#pragma once
#include "core/video/Viewer.h"
#include "core/video/VideoJob.h"
#include "ui/audio/ReaderPage.h"

#include <functional>

class ClockLabel;
class EngineChoice;
class KeyboardView;

// Where in a video it is: a track to scrub along, with the part that will be read on it.
class ScrubBar : public QWidget {
    Q_OBJECT
public:
    explicit ScrubBar(QWidget* parent = nullptr);
    void setLength(double seconds);
    void setPosition(double seconds);
    void setPart(double from, double to);            // to <= 0: to the end
    double position() const { return m_at; }
    bool dragging() const { return m_drag; }
    QSize sizeHint() const override { return {240, 28}; }
signals:
    void sought(double seconds);
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void leaveEvent(QEvent*) override;
    void keyPressEvent(QKeyEvent* e) override;
private:
    double at(double x) const;
    double xOf(double seconds) const;
    double m_length = 0, m_at = 0, m_from = 0, m_to = 0, m_hover = -1;
    bool m_drag = false;
};

// Transcribe › Synthesia Video Reader: a piano video (Synthesia and the like) read into notes by
// watching its keys light up (ShhhVideoEngine), checked and completed by its sound — then corrected
// and made into MIDI and a shhh sheet (see ReaderPage).
//
//   Start     drop a video or choose one; who listens to its sound; how notes are found; the videos
//             read before.
//   Setup     the keyboard: found by itself (Auto Adjustment), shown over the picture, and said when it
//             isn't sure; every point, edge and color adjustable, at any moment of the video.
//   Review    Audio Reader's workspace, with the video beside the notes, its keys lit by them.
class VideoReaderPage : public ReaderPage {
    Q_OBJECT
public:
    VideoReaderPage();
    ~VideoReaderPage() override;
    // Opens a video: its keyboard is looked for at once. Reading starts when you say so.
    bool startFile(const QString& path, QString* error = nullptr) override;
    void chooseFile() override;

    // Setup.
    enum class Looking { No, Opening, Finding, Sure, Unsure, Missing };
    Looking looking() const { return m_looking; }
    const Video::Keyboard& keyboard() const { return m_keyboard; }
    const Video::Adjustment& adjustment() const { return m_found; }
    bool confirmed() const { return m_confirmed; }
    void setKeyboard(const Video::Keyboard& k, bool remember = true);   // as changing it here does
    void autoAdjust();
    void confirm();                                  // "the points are on the right keys"
    bool canRead(QString* why = nullptr) const;
    bool read(QString* error = nullptr);             // reads the notes
    bool adjustAgain(QString* error = nullptr);      // from review: its keyboard, to change and read it again
    bool readAgain(QString* error = nullptr);        // from review: the same keyboard, the sound by the engine chosen now
    void leaveSetup();
    void undoSetup();
    void redoSetup();
    void seekSetup(double seconds);
    KeyboardView* canvas() const { return m_canvas; }
    KeyboardView* aside() const { return m_beside; }
    Video::Viewer* viewer() const { return m_viewer; }
    Video::Viewer* asideViewer() const { return m_besideViewer; }
    const Video::Details& details() const { return m_details; }
    EngineChoice* engineChoice() const { return m_engines; }
    void setEngine(Audio::Engine e);
    Video::Job* job() const { return static_cast<Video::Job*>(reading()); }

protected:
    void hideEvent(QHideEvent* e) override;
    QWidget* buildStart() override;
    QWidget* buildSetup() override;
    QWidget* buildAside() override;
    void addFinding(QVBoxLayout* v) override;
    void refreshReady() override;
    bool retry(QString* error) override;
    View comeBackTo() const override;
    bool finishedEmpty() override;
    bool canFindAgain() const override;
    Audio::Transcription findAgain() const override;
    void loaded() override;
    void closing() override;
    void moved(double seconds) override;
    QString foundText(const Audio::Note& n) const override;

private:
    QWidget* buildStage();                           // the picture, its playback and view controls
    QWidget* buildPanel();                           // the status, keys, colors and part beside it
    bool begin(const QString& again, QString* error);
    void enterSetup(const QString& path, const QString& again);
    void onOpened(bool ok, const QString& error);
    void onAdjusted(const Video::Adjustment& a, const QString& error);
    void refreshSetup();
    void refreshColors();
    void refreshLit();
    void refreshAside();
    void setLooking(Looking l);
    void pickColor(int midi, const QColor& color);
    void showTime(double seconds);

    EngineChoice* m_engines = nullptr;
    QLabel* m_engineLine = nullptr;
    Button* m_choose = nullptr;
    // Setup.
    Video::Viewer* m_viewer = nullptr;
    Audio::Playback* m_sound = nullptr;              // the video's own clock and sound while setting it up
    KeyboardView* m_canvas = nullptr;
    ScrubBar* m_scrub = nullptr;
    QString m_path, m_again;                         // what's being set up; the reading it will replace
    Video::Keyboard m_keyboard;
    Video::Adjustment m_found;
    QVector<Video::Keyboard> m_past, m_future;
    Looking m_looking = Looking::No;
    bool m_confirmed = false, m_filling = false;
    bool m_fromSetup = false;                        // the reading going on was started there
    QString m_emptyText;                             // why the last reading found nothing
    QLabel* m_setupTitle = nullptr;
    QLabel* m_setupMeta = nullptr;
    QLabel* m_setupTime = nullptr;
    QLabel* m_litNow = nullptr;
    IconButton* m_setupPlay = nullptr;
    IconButton* m_setupUndo = nullptr;
    IconButton* m_setupRedo = nullptr;
    Tag* m_stateTag = nullptr;
    QLabel* m_stateTitle = nullptr;
    QLabel* m_stateText = nullptr;
    QWidget* m_doubts = nullptr;
    QLabel* m_doubtText = nullptr;
    TranscribeUi::ProgressLine* m_findLine = nullptr;
    Button* m_auto = nullptr;
    Button* m_confirm = nullptr;
    Button* m_lastKeyboard = nullptr;
    Button* m_read = nullptr;
    QLabel* m_readHint = nullptr;
    Dropdown* m_first = nullptr;
    Dropdown* m_last = nullptr;
    QLabel* m_count = nullptr;
    Slider* m_blackPlace = nullptr;
    NumberField* m_turn = nullptr;
    Button* m_putBack = nullptr;
    QVBoxLayout* m_colorRows = nullptr;
    Button* m_pick = nullptr;
    Button* m_learn = nullptr;
    QLabel* m_part = nullptr;
    // Review.
    Video::Viewer* m_besideViewer = nullptr;
    KeyboardView* m_beside = nullptr;
    QLabel* m_besideText = nullptr;
    QLabel* m_besideLegend = nullptr;
    Button* m_adjustAgain = nullptr;
    Video::Details m_details;
    Audio::Heard m_all;                              // what the picture and sound came up with, of the reading open now
    Audio::Reading* m_watched = nullptr;
};
