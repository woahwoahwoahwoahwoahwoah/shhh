#pragma once
#include "core/video/Viewer.h"
#include "core/video/VideoJob.h"
#include "ui/audio/ReaderPage.h"

#include <functional>

class ClockLabel;
class EngineChoice;
class KeyboardView;

class ScrubBar : public QWidget {
    Q_OBJECT
public:
    explicit ScrubBar(QWidget* parent = nullptr);
    void setLength(double seconds);
    void setPosition(double seconds);
    void setPart(double from, double to);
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

class VideoReaderPage : public ReaderPage {
    Q_OBJECT
public:
    VideoReaderPage();
    ~VideoReaderPage() override;
    bool startFile(const QString& path, QString* error = nullptr) override;
    void chooseFile() override;

    enum class Looking { No, Opening, Finding, Sure, Unsure, Missing };
    Looking looking() const { return m_looking; }
    const Video::Keyboard& keyboard() const { return m_keyboard; }
    const Video::Adjustment& adjustment() const { return m_found; }
    bool confirmed() const { return m_confirmed; }
    void setKeyboard(const Video::Keyboard& k, bool remember = true);
    void autoAdjust();
    void confirm();
    bool canRead(QString* why = nullptr) const;
    bool read(QString* error = nullptr);
    bool adjustAgain(QString* error = nullptr);
    bool readAgain(QString* error = nullptr);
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
    void beforeFetch() override;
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
    QWidget* buildStage();
    QWidget* buildPanel();
    bool begin(const QString& again, QString* error);
    void enterSetup(const QString& path, const QString& again);
    void onOpened(bool ok, const QString& error);
    void onAdjusted(const Video::Adjustment& a, const QString& error);
    void refreshSetup();
    void refreshColors();
    void refreshLit();
    void refreshAside();
    void letGo(const QString& path);
    void setLooking(Looking l);
    void pickColor(int midi, const QColor& color);
    void showTime(double seconds);

    EngineChoice* m_engines = nullptr;
    Button* m_choose = nullptr;
    Video::Viewer* m_viewer = nullptr;
    Audio::Playback* m_sound = nullptr;
    KeyboardView* m_canvas = nullptr;
    ScrubBar* m_scrub = nullptr;
    QString m_path, m_again;
    YouTube::Shelf::Hold m_hold;
    Video::Keyboard m_keyboard;
    Video::Adjustment m_found;
    QVector<Video::Keyboard> m_past, m_future;
    Looking m_looking = Looking::No;
    bool m_confirmed = false, m_filling = false;
    bool m_fromSetup = false;
    QString m_emptyText;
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
    Video::Viewer* m_besideViewer = nullptr;
    KeyboardView* m_beside = nullptr;
    QLabel* m_besideText = nullptr;
    QLabel* m_besideLegend = nullptr;
    Button* m_adjustAgain = nullptr;
    Button* m_getAgain = nullptr;
    Button* m_closer = nullptr;
    Button* m_showKeys = nullptr;
    Video::Details m_details;
    Audio::Heard m_all;
    Audio::Reading* m_watched = nullptr;
};
