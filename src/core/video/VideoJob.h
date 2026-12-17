#pragma once
#include "AutoAdjust.h"
#include "Keyboard.h"
#include "core/audio/Reading.h"

// Reading one piano video (Synthesia and the like) into notes: its keys watched by the video engine,
// its sound heard by the audio engine (if you want it), the two combined, then the beat, confidence
// and MIDI as Audio Reader makes them. On a thread of its own.
namespace Video {

enum class Step { Open, Watch, Listen, Combine, Beat, Check, Midi, Sheet };
constexpr int kSteps = 8;
QString stepTitle(Step s, Audio::Engine sound);

class Job : public Audio::Reading {
    Q_OBJECT
public:
    explicit Job(Audio::Engine sound, QObject* parent = nullptr);
    ~Job() override;
    // `keyboard`: where the keys are (found by itself or set by you; in this video's pixels).
    // `again`: the reading it replaces; what was heard then isn't listened to again when the sound is
    // to be heard by the same engine and the video is the same file.
    bool start(const QString& path, const Keyboard& keyboard, const Audio::Settings& settings, QString* error, const QString& again = {});
    Audio::Engine sound() const { return m_sound; }
    Transcribe::StageState state(Step s) const { return Reading::state(int(s)); }
    QString detail(Step s) const { return Reading::detail(int(s)); }
    const Keyboard& keyboard() const { return m_keyboard; }   // with the colors learned, and moved to the octave heard
    bool heardBefore() const { return m_heardBefore; }        // the sound was taken from the reading it replaces

private:
    void work() override;
    const Audio::Engine m_sound;
    Keyboard m_keyboard;
    bool m_heardBefore = false;
    Audio::Heard m_before;                                    // the sound's notes, from last time
};

// What's kept with a video's reading besides its notes (details.json).
struct Details {
    Keyboard keyboard;
    QString sound;                   // who heard it ("" nobody)
    QString soundProblem;            // why the sound wasn't used, though it was asked for
    double agreement = -1, later = 0;
    int both = 0, seenOnly = 0, heardOnly = 0, unseen = 0;
    QJsonObject toJson() const;
    static Details fromJson(const QJsonObject& o);
};

} // namespace Video
