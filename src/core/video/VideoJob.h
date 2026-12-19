#pragma once
#include "AutoAdjust.h"
#include "Keyboard.h"
#include "core/audio/Reading.h"

namespace Video {

enum class Step { Open, Watch, Listen, Combine, Beat, Check, Midi, Sheet };
constexpr int kSteps = 8;
QString stepTitle(Step s, Audio::Engine sound);

class Job : public Audio::Reading {
    Q_OBJECT
public:
    explicit Job(Audio::Engine sound, QObject* parent = nullptr);
    ~Job() override;
    bool start(const QString& path, const Keyboard& keyboard, const Audio::Settings& settings, QString* error, const QString& again = {});
    Audio::Engine sound() const { return m_sound; }
    Transcribe::StageState state(Step s) const { return Reading::state(int(s)); }
    QString detail(Step s) const { return Reading::detail(int(s)); }
    const Keyboard& keyboard() const { return m_keyboard; }
    bool heardBefore() const { return m_heardBefore; }

private:
    void work() override;
    const Audio::Engine m_sound;
    Keyboard m_keyboard;
    bool m_heardBefore = false;
    Audio::Heard m_before;
};

struct Details {
    Keyboard keyboard;
    QString sound;
    QString soundProblem;
    double agreement = -1, later = 0;
    int both = 0, seenOnly = 0, heardOnly = 0, unseen = 0;
    QJsonObject toJson() const;
    static Details fromJson(const QJsonObject& o);
};

}
