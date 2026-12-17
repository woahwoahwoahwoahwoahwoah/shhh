#pragma once
#include "ReaderPage.h"
#include "core/audio/AudioJob.h"

class EngineChoice;
class YouTubeCard;

// Transcribe › Audio Reader: a recording (any audio file, or a video's soundtrack) read into
// notes on this computer, by the Shhh Audio Engine or the Legacy Audio Engine — then checked,
// corrected and made into MIDI and a shhh sheet (see ReaderPage).
//
//   Start     drop a recording, choose one or paste a YouTube link; who listens; how notes are found
//             (Finding notes, Beat, Output); the recordings read before.
class AudioReaderPage : public ReaderPage {
    Q_OBJECT
public:
    AudioReaderPage();
    // Starts reading a recording. False (and `error`) when it can't.
    bool startFile(const QString& path, QString* error = nullptr) override;
    void chooseFile() override;
    bool readAgain(QString* error = nullptr);       // the one open in review, with the engine chosen now
    YouTubeCard* youTube() const { return m_youTube; }
    EngineChoice* engineChoice() const { return m_engines; }
    void setEngine(Audio::Engine e);                // (as choosing it here does)
    Audio::Job* job() const { return static_cast<Audio::Job*>(reading()); }

protected:
    QWidget* buildStart() override;
    void addFinding(QVBoxLayout* v) override;
    void refreshReady() override;
    bool retry(QString* error) override;
    bool finishedEmpty() override;
    bool canFindAgain() const override;
    Audio::Transcription findAgain() const override;
    void loaded() override;
    void closing() override;
    bool takes(const QMimeData* m) const override;
    void drop(const QMimeData* m) override;

private:
    bool begin(const QString& path, const QString& again, QString* error);
    void refreshFinding();                          // the rows that suit who reads (or read) it
    EngineChoice* m_engines = nullptr;
    YouTubeCard* m_youTube = nullptr;
    bool m_fromLink = false;                        // the recording being read was heard from a YouTube video
    QLabel* m_engineLine = nullptr;
    Button* m_choose = nullptr;
    Audio::Heard m_heardNotes;                      // the Shhh Audio Engine's, of the reading open now
    QVector<QWidget*> m_legacyRows, m_advancedRows;
    Slider* m_detection = nullptr;                  // one setting, explained for each engine
    Slider* m_certainty = nullptr;
};
