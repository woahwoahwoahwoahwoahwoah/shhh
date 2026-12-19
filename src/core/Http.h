#pragma once
#include <QByteArray>
#include <QString>

#include <memory>

namespace Http {

class Cancel {
public:
    void cancel();
    bool cancelled() const;
    struct State;
    std::shared_ptr<State> state() const { return m_state; }
    Cancel();
private:
    std::shared_ptr<State> m_state;
};

struct Request {
    QString host;
    QString pathAndQuery;
    qint64 maxBytes = 256 * 1024;
    int timeoutMs = 8000;
    const Cancel* cancel = nullptr;
};

struct Response {
    int status = 0;
    QByteArray body;
    int retryAfterSeconds = -1;
    bool truncated = false;
    QString error;
};

Response get(const Request& request);
bool splitUrl(const QString& url, QString* host, QString* pathAndQuery);
QString userAgent();

}
