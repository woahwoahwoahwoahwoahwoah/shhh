#pragma once
#include "core/audio/Transcription.h"
#include "ui/components/Containers.h"

#include <functional>

class Button;
class QLabel;
class SegmentedControl;
class Tag;

class EngineChoice : public Card {
    Q_OBJECT
public:
    EngineChoice(const QString& name, bool forVideo, Audio::Engine engine);
    Audio::Engine engine() const { return m_engine; }
    void setEngine(Audio::Engine e);
    void refresh();
    bool ready(QString* why = nullptr) const;
    void setReadBy(const QString& engine);
    static void remember(double speed);

signals:
    void changed(Audio::Engine e);
    void readAgain();

protected:
    void resizeEvent(QResizeEvent* e) override;
private:
    std::function<void()> m_place;
    Audio::Engine m_engine;
    bool m_forVideo;
    SegmentedControl* m_pick = nullptr;
    QLabel* m_about = nullptr;
    QWidget* m_trouble = nullptr;
    QLabel* m_troubleText = nullptr;
    Button* m_vc = nullptr;
    Button* m_other = nullptr;
    QWidget* m_again = nullptr;
    QLabel* m_againText = nullptr;
    QString m_readBy;
};
