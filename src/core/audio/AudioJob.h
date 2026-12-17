#pragma once
#include "Reading.h"

// Reading one recording, in order:
//
//   1 Opening the recording     the file, and the engine that listens
//   2 Listening for notes       the sound decoded piece by piece and heard by the Shhh Audio Engine
//                               (the Legacy one beside it, for a second opinion) or the Legacy engine
//   3 Finding the notes         where notes start, how long they sound
//   4 Finding the beat          tempo, beats and bars
//   5 Checking what's unsure    how sure each note is, and what made the recording hard
//   6 Making MIDI               written and read back
//   7 Making the shhh sheet     afterwards, when you've checked the notes (Transcribe)
namespace Audio {

enum class Step { Open, Listen, Notes, Beat, Check, Midi, Sheet };
constexpr int kSteps = 7;
QString stepTitle(Step s);

class Job : public Reading {
    Q_OBJECT
public:
    explicit Job(QObject* parent = nullptr);
    ~Job() override;
    // `again`: a reading in the history to read anew (its corrections are replaced when it's done).
    bool start(const QString& path, const Settings& settings, QString* error, const QString& again = {});
    using Reading::state;
    using Reading::detail;
    Transcribe::StageState state(Step s) const { return Reading::state(int(s)); }
    QString detail(Step s) const { return Reading::detail(int(s)); }
    Engine engine() const { return m_settings.engine; }

protected:
    void work() override;
};

} // namespace Audio
