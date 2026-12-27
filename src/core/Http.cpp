#include "Http.h"

#include <QUrl>

#include <algorithm>
#include <mutex>
#include <vector>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winhttp.h>
#endif

namespace Http {

struct Cancel::State {
    std::mutex mutex;
    bool cancelled = false;
    std::vector<void*> open;
};

Cancel::Cancel() : m_state(std::make_shared<State>()) {}

void Cancel::cancel() {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    m_state->cancelled = true;
#ifdef Q_OS_WIN
    for (void* h : m_state->open) WinHttpCloseHandle(h);
#endif
    m_state->open.clear();
}

bool Cancel::cancelled() const {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    return m_state->cancelled;
}

QString userAgent() {
#ifdef SHHH_VERSION
    return QStringLiteral("shhh/") + QStringLiteral(SHHH_VERSION);
#else
    return QStringLiteral("shhh");
#endif
}

bool splitUrl(const QString& url, QString* host, QString* pathAndQuery) {
    const QUrl u(url);
    if (!u.isValid() || u.scheme() != QLatin1String("https") || u.host().isEmpty()) return false;
    *host = u.host();
    *pathAndQuery = u.path(QUrl::FullyEncoded);
    if (pathAndQuery->isEmpty()) *pathAndQuery = QStringLiteral("/");
    if (u.hasQuery()) *pathAndQuery += QLatin1Char('?') + u.query(QUrl::FullyEncoded);
    return true;
}

#ifdef Q_OS_WIN
namespace {
QString describe(DWORD code, const QString& host) {
    switch (code) {
    case ERROR_WINHTTP_TIMEOUT: return QStringLiteral("%1 didn't answer in time").arg(host);
    case ERROR_WINHTTP_NAME_NOT_RESOLVED:
    case ERROR_WINHTTP_CANNOT_CONNECT:
    case ERROR_WINHTTP_CONNECTION_ERROR: return QStringLiteral("No connection to %1: check the internet connection").arg(host);
    case ERROR_WINHTTP_OPERATION_CANCELLED:
    case ERROR_INVALID_HANDLE: return QStringLiteral("Cancelled");
    case ERROR_WINHTTP_SECURE_FAILURE: return QStringLiteral("%1's secure connection couldn't be checked").arg(host);
    default: return QStringLiteral("Network error %1 talking to %2").arg(code).arg(host);
    }
}

QString header(HINTERNET req, DWORD which) {
    DWORD size = 0;
    WinHttpQueryHeaders(req, which, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || !size) return {};
    std::vector<wchar_t> text(size / sizeof(wchar_t) + 1, L'\0');
    if (!WinHttpQueryHeaders(req, which, WINHTTP_HEADER_NAME_BY_INDEX, text.data(), &size, WINHTTP_NO_HEADER_INDEX)) return {};
    return QString::fromWCharArray(text.data()).trimmed();
}
}

Response get(const Request& request) {
    Response r;
    const std::shared_ptr<Cancel::State> st = request.cancel ? request.cancel->state() : nullptr;
    if (st && request.cancel->cancelled()) { r.error = QStringLiteral("Cancelled"); return r; }
    const QString agent = userAgent();
    HINTERNET session = WinHttpOpen(reinterpret_cast<LPCWSTR>(agent.utf16()), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                    WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) { r.error = describe(GetLastError(), request.host); return r; }
    const int t = std::max(1000, request.timeoutMs);
    WinHttpSetTimeouts(session, t, t, t, t);
    if (!request.sink) {
        DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(session, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof(decompress));
    }
    HINTERNET connection = WinHttpConnect(session, reinterpret_cast<LPCWSTR>(request.host.utf16()), INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET req = connection ? WinHttpOpenRequest(connection, L"GET", reinterpret_cast<LPCWSTR>(request.pathAndQuery.utf16()), nullptr,
                                                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                               : nullptr;
    if (req && !request.follow) {
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));
    }
    if (req)
        for (const QString& h : request.headers)
            WinHttpAddRequestHeaders(req, reinterpret_cast<LPCWSTR>(h.utf16()), DWORD(h.size()), WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    bool registered = false;
    if (req && st) {
        std::lock_guard<std::mutex> lock(st->mutex);
        if (st->cancelled) {
            WinHttpCloseHandle(req);
            req = nullptr;
            r.error = QStringLiteral("Cancelled");
        } else {
            st->open.push_back(req);
            registered = true;
        }
    }
    if (req) {
        if (WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(req, nullptr)) {
            DWORD code = 0, size = sizeof(code);
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &size,
                                    WINHTTP_NO_HEADER_INDEX))
                r.status = int(code);
            wchar_t after[64] = {};
            DWORD afterSize = sizeof(after);
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, after, &afterSize, WINHTTP_NO_HEADER_INDEX)) {
                bool ok = false;
                const int seconds = QString::fromWCharArray(after).trimmed().toInt(&ok);
                if (ok && seconds >= 0) r.retryAfterSeconds = seconds;
            }
            r.location = header(req, WINHTTP_QUERY_LOCATION);
            r.etag = header(req, WINHTTP_QUERY_ETAG);
            qint64 total = -1;
            wchar_t length[32] = {};
            DWORD lengthSize = sizeof(length);
            if (WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, length, &lengthSize, WINHTTP_NO_HEADER_INDEX))
                total = QString::fromWCharArray(length).trimmed().toLongLong();
            std::vector<char> buffer(64 * 1024);
            const bool poured = request.sink && (r.status == 200 || r.status == 206);
            for (;;) {
                DWORD got = 0;
                if (!WinHttpReadData(req, buffer.data(), DWORD(buffer.size()), &got)) {
                    r.error = describe(GetLastError(), request.host);
                    r.status = 0;
                    break;
                }
                if (got == 0) break;
                if (poured) {
                    if (request.sink(r.status, buffer.data(), got)) continue;
                    r.truncated = true;
                    break;
                }
                if (r.body.size() + qint64(got) > request.maxBytes) {
                    r.body.append(buffer.data(), int(request.maxBytes - r.body.size()));
                    r.truncated = true;
                    break;
                }
                r.body.append(buffer.data(), int(got));
                if (request.progress) request.progress(r.body.size(), total);
            }
        } else {
            r.error = describe(GetLastError(), request.host);
        }
    } else if (r.error.isEmpty()) {
        r.error = describe(GetLastError(), request.host);
    }
    bool closedByCancel = false;
    if (registered) {
        std::lock_guard<std::mutex> lock(st->mutex);
        auto it = std::find(st->open.begin(), st->open.end(), static_cast<void*>(req));
        if (it != st->open.end()) st->open.erase(it);
        else closedByCancel = true;
    }
    if (closedByCancel) {
        r.status = 0;
        r.error = QStringLiteral("Cancelled");
    } else if (req) {
        WinHttpCloseHandle(req);
    }
    if (connection) WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    return r;
}
#else
Response get(const Request& request) {
    Response r;
    r.error = QStringLiteral("No network support on this system for %1").arg(request.host);
    return r;
}
#endif

}
