#pragma once
#include "core/audio/Transcription.h"
#include "ui/components/Containers.h"

#include <functional>

class Button;
class QLabel;
class SegmentedControl;
class Tag;

// Who hears the notes: the Shhh Audio Engine (the default) or the Legacy Audio Engine, what each is
// like, and, when the chosen one can't run, why and what to do. For a video also neither: its picture
// alone. One of these in Audio Reader (on its start, and beside the review) and one in Synthesia Video
// Reader.
class EngineChoice : public Card {
    Q_OBJECT
public:
    EngineChoice(const QString& name, bool forVideo, Audio::Engine engine);
    Audio::Engine engine() const { return m_engine; }
    void setEngine(Audio::Engine e);                  // (without `changed`)
    void refresh();                                   // whether it can run now
    bool ready(QString* why = nullptr) const;
    // In review: what read it, when that isn't the engine chosen here (empty: the same), and reading it
    // again with this one.
    void setReadBy(const QString& engine);
    // How fast the Shhh Audio Engine was on this PC (seconds of music a second), from the last reading.
    static void remember(double speed);

signals:
    void changed(Audio::Engine e);
    void readAgain();

protected:
    void resizeEvent(QResizeEvent* e) override;
private:
    std::function<void()> m_place;   // the engines beside or under each other, by the room there is
    Audio::Engine m_engine;
    bool m_forVideo;
    SegmentedControl* m_pick = nullptr;
    QLabel* m_about = nullptr;
    QWidget* m_trouble = nullptr;                     // why it can't run
    QLabel* m_troubleText = nullptr;
    Button* m_vc = nullptr;
    Button* m_other = nullptr;
    QWidget* m_again = nullptr;
    QLabel* m_againText = nullptr;
    QString m_readBy;
};
