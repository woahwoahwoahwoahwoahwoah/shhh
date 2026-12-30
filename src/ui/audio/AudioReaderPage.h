#pragma once
#include "ReaderPage.h"
#include "core/audio/AudioJob.h"

class EngineChoice;

class AudioReaderPage : public ReaderPage {
    Q_OBJECT
public:
    AudioReaderPage();
    bool startFile(const QString& path, QString* error = nullptr) override;
    void chooseFile() override;
    void chooseFileFrom(QWidget* host);
    static QString formatsLine();
    bool readAgain(QString* error = nullptr);
    EngineChoice* engineChoice() const { return m_engines; }
    void setEngine(Audio::Engine e);
    Audio::Job* job() const { return static_cast<Audio::Job*>(reading()); }

protected:
    QWidget* buildStart() override;
    void addFinding(QVBoxLayout* v) override;
    void refreshReady() override;
    bool retry(QString* error) override;
    bool finishedEmpty() override;
    bool canStart(QString* why) const override;
    bool canFindAgain() const override;
    Audio::Transcription findAgain() const override;
    void loaded() override;
    void closing() override;

private:
    bool begin(const QString& path, const QString& again, QString* error);
    void refreshFinding();
    EngineChoice* m_engines = nullptr;
    QLabel* m_engineLine = nullptr;
    Button* m_choose = nullptr;
    Audio::Heard m_heardNotes;
    QVector<QWidget*> m_legacyRows, m_advancedRows;
    Slider* m_detection = nullptr;
    Slider* m_certainty = nullptr;
};
