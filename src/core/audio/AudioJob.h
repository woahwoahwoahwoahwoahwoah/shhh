#pragma once
#include "Reading.h"

namespace Audio {

enum class Step { Open, Listen, Notes, Beat, Check, Midi, Sheet };
constexpr int kSteps = 7;
QString stepTitle(Step s);

class Job : public Reading {
    Q_OBJECT
public:
    explicit Job(QObject* parent = nullptr);
    ~Job() override;
    bool start(const QString& path, const Settings& settings, QString* error, const QString& again = {});
    using Reading::state;
    using Reading::detail;
    Transcribe::StageState state(Step s) const { return Reading::state(int(s)); }
    QString detail(Step s) const { return Reading::detail(int(s)); }
    Engine engine() const { return m_settings.engine; }

protected:
    void work() override;
};

}
