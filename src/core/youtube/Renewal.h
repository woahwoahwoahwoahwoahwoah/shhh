#pragma once
#include "core/Http.h"
#include "core/Updates.h"
#include "core/update/Download.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <functional>
#include <memory>

class QThread;

namespace YouTube {

struct Renewed { QString version, program; };
Renewed renewed();
void forgetRenewed();
void forgetOutdated();

struct Newest {
    QString version;
    Updates::Asset asset;
    QString error;
    bool newerThan(const QString& current) const { return asset.valid() && !version.isEmpty() && Updates::compareVersions(version, current) > 0; }
};
Newest newest(int status, const QByteArray& body);
Newest askNewest(const Http::Cancel* cancel = nullptr);
bool install(const Newest& newest, const Http::Cancel& cancel, const Update::Step& step, QString* error);
extern std::function<Http::Response(const Http::Request&)> fetch;

class Renewal : public QObject {
    Q_OBJECT
public:
    static Renewal& instance();
    ~Renewal() override;

    enum class State { Idle, Looking, Current, Newer, Getting, Done, Failed };
    State state() const { return m_state; }
    bool busy() const { return m_state == State::Looking || m_state == State::Getting; }
    QString version() const;
    QString newerVersion() const { return m_newest.version; }
    QString problem() const { return m_problem; }
    double part() const { return m_part; }

    void look();
    void get();
    void cancel();
    void found(const Newest& newest);

signals:
    void changed();

private:
    Renewal() = default;
    void set(State s, const QString& problem = {});
    void run(const std::function<void()>& work);
    State m_state = State::Idle;
    Newest m_newest;
    QString m_problem;
    double m_part = 0;
    std::shared_ptr<Http::Cancel> m_cancel;
    QPointer<QThread> m_thread;
};

}
