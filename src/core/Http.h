#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>

#include <functional>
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

struct Response {
    int status = 0;
    QByteArray body;
    int retryAfterSeconds = -1;
    bool truncated = false;
    QString error;
    QString location;
    QString etag;
};

struct Request {
    QString host;
    QString pathAndQuery;
    qint64 maxBytes = 256 * 1024;
    int timeoutMs = 8000;
    const Cancel* cancel = nullptr;
    std::function<void(qint64 received, qint64 total)> progress;
    QStringList headers;
    bool follow = true;
    std::function<bool(int status, const char* data, qint64 size)> sink;
};

Response get(const Request& request);
bool splitUrl(const QString& url, QString* host, QString* pathAndQuery);
QString userAgent();

}
